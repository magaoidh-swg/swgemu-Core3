---
name: swg-build-test
description: Build Core3 and test a change in game for the magaoidh-swg SWG project - the build in Docker (dev.sh), Lua syntax checks and tests, the local test server, and the headless client (core3client) driven by qa.py. Use before claiming any server or Lua change works, and whenever a build, test server or in-game test is needed.
---

# Building and testing

Editing happens in the checkout (on Windows `C:\Projects\swg\swgemu-Core3`, or a worktree
of it); building and running happen in Docker, driven by
`MMOCoreORB/utils/local_test_server/dev.sh` (below: `dev.sh`). It works from Git Bash, WSL
and Linux and needs no compiler, library or sudo on the machine. Inside its containers the
checkout is `~/magaoidh-swg/swgemu-Core3` and the test data is `~/swg-test`; both are Docker
volumes. Full build notes: `docs/building.md`.

## Build

```sh
cd MMOCoreORB/utils/local_test_server
./dev.sh image                 # once, and after docker/Dockerfile changes
git commit ...                 # only committed work is built; a WIP commit will do
./dev.sh sync && ./dev.sh build
```

- `sync` puts one commit (default `HEAD`) of this checkout into the build volume; no push
  is needed, and a worktree works. `build` runs `ninja core3 core3client`
  (`JOBS=8 ./dev.sh build` for more jobs; each clang job can hold 1 to 2 GB).
- Files added or removed are picked up: `build` runs `cmake .` first.
- A command in the build container: `./dev.sh sh <command>`; a shell: `./dev.sh sh`.
- Lua only: `./dev.sh sh luac5.3 -p <file>` (the path is relative to the checkout, after
  a `sync`).
- Companions: `lua5.3 companions.test.lua` in
  `MMOCoreORB/bin/scripts/custom_scripts/screenplays/companions/`
  (`./dev.sh sh sh -c 'cd <that folder> && lua5.3 companions.test.lua'`).
- swg-gamemaster: its own checks and CI; see its `AGENTS.md`.
- From Git Bash, do not write container paths as arguments of your own `docker` calls
  without `MSYS_NO_PATHCONV=1`: Git Bash rewrites `/paths`. `dev.sh` does this itself.

## Local test server

`dev.sh server` (README beside it) starts MariaDB and the server in two containers; the
server runs `run.sh` of the commit in the build volume, so a rebuild applies at the next
start and a synced Lua edit at the next start or `reloadscreenplays`.

- Start: `SWG_TRE=<folder with the client's .tre files> ./dev.sh server` (add `--reset` to
  wipe the test world first). In the Windows workspace the folder is `/c/Projects/swg/tre`.
- Ready when `./dev.sh log` shows a line `READY`, about 3 minutes on a 12-CPU machine (7 on
  a small one). Screenplays keep
  starting after READY: wait until the `Started N of M screenplays` count stops
  changing before logging in, or the first login times out ("Zone scene timeout").
- Stop it with `./dev.sh stop`: it sends `save`, waits for `backup finished` (about 5
  seconds) and kills the server. `core3` writes the world only on a timer, on `save` and
  on a graceful shutdown (`shutdown 0` takes 15 to 20 minutes): after `stop --now` or a
  crash, a character made a minute earlier is gone while its name stays taken.
- Console: `./dev.sh console "<command>"`, output in `./dev.sh log [<lines>]`.
  `reloadscreenplays` reloads Lua; `runLuaFunction Module:fn:arg` calls Lua and says
  `not defined` when the function is missing.
- Logs, inside the containers (`docker exec core3-dev-server <command>`, or
  `./dev.sh sh <command>`): `~/swg-test/console.log` (console),
  `~/swg-test/bin/log/core3.log` (everything, including logins),
  `~/swg-test/bin/log/player.log` (per player, JSON; **C++ exceptions during a
  command or a login are only here**).
- After every start, grep `console.log` for `failed to parse` (a broken
  `config-local.lua` silently runs the server on defaults) and `attempt to` (Lua
  errors): `./dev.sh sh grep -c "failed to parse\|attempt to" /home/dev/swg-test/console.log`.
- Server settings for a test: put a config block in `~/swg-test/config-extra.lua`
  (`./dev.sh sh`); `run.sh` appends it to `config-local.lua` (the hyper profile block
  lives in the deployment's entrypoint; copy it from there).
- The database: `./dev.sh sql "<statement>"`.
- Agent chat and server events need the REST server: the build is configured
  with `-DENABLE_REST_SERVER=ON`. In `config-extra.lua` set `Core3.RESTServerPort`,
  `Core3.RESTServer.APIToken` (15+ characters; optionally `AgentChatToken`, the chat-only key), `SSLKeyFile`/`SSLCertFile` (a
  self-signed pair is fine) and `Core3.AgentChat.Name`, then long-poll
  `GET /v1/chat/agent/inbox/?after=N&wait=15` with `curl -k`. Events are queued only
  while something polls. The headless client files a help ticket with
  `{"cmd":"ticket","text":"..."}`.
- The REST port is not published to the machine: `curl` it from inside
  (`docker exec core3-dev-server curl -k ...`).
- Measure, don't assume: a throwaway console function can generate loot into a test
  character's inventory and count tiers, read a skill's training cost, or print a
  screenplay field (skill `swg-tuning`, "Traps").
- A header change (`Skill.h`, `ServerRates.h`) rebuilds most of the server: about
  10 to 15 minutes.

## Headless client (in-game tests)

`MMOCoreORB/utils/local_test_server/qa.py`, run with `./dev.sh qa`, drives `core3client`
on the QA account on the local test server, or on the live server's test account (below).
Never use a real player's or the owner's account or characters.

```sh
./dev.sh qa session Lisset < steps.txt > run.log 2>&1
```

A new test world has no account. The first `./dev.sh qa create <name> <profession>` makes
the account and a character that is not staff (a character's staff level is fixed when it
is made). Then `./dev.sh sql "UPDATE accounts SET admin_level=15 WHERE username='qa'"`, and
make the characters the tests use (Lisset `combat_brawler`, Varek `combat_marksman`): they
are staff and the one-character-an-hour limit no longer applies. `create` prints
`getTemplate` errors (noise); it worked when the last line is `exit 0`.

Steps, one per line: a control command as JSON (`{"cmd":"command","name":"peace"}`,
`{"cmd":"radial","item":"Varek","entry":44}`, `{"cmd":"radial","target":"<oid>","entry":76}`),
`wait N`, `until TEXT N`, `find NAME` (sets FOUND to a nearby object's id),
`talk NAME`, `choose TEXT` (conversation option by substring). See
`docs/tooling/headless-client.md`.

- Filter output to `systemMessage`, `conversation*`, `"ok":false` and the step lines;
  the raw log is large.
- Command targets by name are not resolved: pass the object id.
- The client does not report another character's container contents. To get item
  ids, add a throwaway Lua function to the volume's checkout (`./dev.sh sh`, in
  `custom_scripts`), include it, `reloadscreenplays`, and print ids from the console;
  remove it afterwards (`./dev.sh sync` puts the commit back).
- The session logs out at the end (30 s countdown). Outside a safe area the character
  then stays link dead for 3 minutes.
- Two sessions at once: start the first in the background, sleep, start the second.

## The live server's test account

Both game servers are private, single-user development servers, and the live Pre-CU
server has its own test account (account admin level 15) with two test characters, an
owner and a companion. Live verification uses them, with the headless client and the
live server's log: a Pre-CU issue is verified on the live server with a test character,
the same standard as on the NGE server.

- Its settings are on this machine only, untracked, beside the QA account's in the test
  volume: `~/swg-test/live-precu.env` (login host, account name, `QA_TAG`, the password
  file's path) and `~/swg-test/.live-precu-password`. The account, the characters and how
  they were made are in the private ops notes. Never write the password into a repository,
  issue or log.
- `qa.py` reads `QA_LOGIN_HOST`, `QA_LOGIN_PORT`, `QA_USERNAME`, `QA_PWFILE` and `QA_TAG`
  (defaults: the local test server and the QA account). `QA_ENV` names a file in
  `~/swg-test` that sets them; it is read inside the container, and the headless client
  then runs in a container of its own (no local test server needed):

  ```sh
  QA_ENV=live-precu.env ./dev.sh qa session <character> < steps.txt > live-run.log 2>&1
  ```

- The session ends with a logout; wait for `loggedOut`. Log out in a starting town, clean up what you spawned, and keep the character
  there.
- The live server's console and log, read and written the way skill `swg-deploy` describes;
  the server is never restarted for a test.
- Never use a real player's or the owner's account or characters, never try a destructive
  command on the live server to see it refuse, and quote its log lines with addresses and
  real players' names redacted.

## Report honestly

Say in the PR what was tried in game and what was only built. A step the harness
could not exercise is "not tested", not "works".

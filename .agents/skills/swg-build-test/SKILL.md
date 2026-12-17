---
name: swg-build-test
description: Build Core3 and test a change in game for the magaoidh-swg SWG project - the WSL build, Lua syntax checks and tests, the local test server, and the headless client (core3client) driven by ~/swg-test/qa.py. Use before claiming any server or Lua change works, and whenever a build, test server or in-game test is needed.
---

# Building and testing

Editing happens on Windows (`C:\Projects\swg\swgemu-Core3`); building and running
happen in the Ubuntu WSL distro, in-distro (fast): checkout `~/magaoidh-swg/swgemu-Core3`,
test data `~/swg-test`. Push a branch, then fetch it in WSL. Full build notes:
`docs/building.md`.

## Calling WSL from Git Bash

Git Bash rewrites `/paths` and eats `$VARS` inside `wsl.exe ... bash -c '...'`. Put
the commands in a script file and run it with path conversion off:

```sh
MSYS_NO_PATHCONV=1 wsl.exe -d Ubuntu -- bash /mnt/c/<path>/script.sh
```

Never `pkill -f <pattern>` with a pattern that also matches your own command line.

## Build

```sh
cd ~/magaoidh-swg/swgemu-Core3 && git fetch -q origin && git checkout -q -B qa/integration origin/<branch>
cd MMOCoreORB/build/unix/ninja && ninja -j6 core3 core3client
```

- Files added or removed: run `cmake .` in the build dir first, or the link fails with
  undefined references.
- Lua only: `luac5.3 -p <file>` (run from a writable directory, e.g. `cd /tmp`).
- Companions: `lua5.3 companions.test.lua` in
  `MMOCoreORB/bin/scripts/custom_scripts/screenplays/companions/`.
- openclaw-swg: `npm run typecheck && npm test` in WSL. On Windows 55 docker/socket
  tests fail by design. There is no CI.

## Local test server

`MMOCoreORB/utils/local_test_server/run.sh` (README beside it). Scripts and binary are
linked from the WSL checkout, so a rebuild or Lua edit applies at the next start.

- Start it in the background with a console pipe, so you can send console commands:
  `mkfifo ~/swg-test/console.in; setsid nohup bash -c 'tail -f ~/swg-test/console.in | MMOCoreORB/utils/local_test_server/run.sh' > ~/swg-test/console.log 2>&1 &`
- Ready when `console.log` has a line `READY`, about 7 minutes. Screenplays keep
  starting after READY: wait until the `Started N of M screenplays` count stops
  changing before logging in, or the first login times out ("Zone scene timeout").
- Stop it with `pkill -9 -x core3`. It is throwaway; a graceful `shutdown 0` takes
  15 to 20 minutes.
- Console: `echo "<command>" > ~/swg-test/console.in`, output in `console.log`.
  `reloadscreenplays` reloads Lua; `runLuaFunction Module:fn:arg` calls Lua and says
  `not defined` when the function is missing.
- Logs: `console.log` (console), `~/swg-test/bin/log/core3.log` (everything, including
  logins), `~/swg-test/bin/log/player.log` (per player, JSON; **C++ exceptions during a
  command or a login are only here**).
- After every start, grep `console.log` for `failed to parse` (a broken
  `config-local.lua` silently runs the server on defaults) and `attempt to` (Lua
  errors).
- Server settings for a test: put a config block in `~/swg-test/config-extra.lua`;
  `run.sh` appends it to `config-local.lua` (the hyper profile block lives in the
  deployment's entrypoint; copy it from there).
- Agent chat and server events need the REST server: the WSL build is configured
  with `-DENABLE_REST_SERVER=ON`. In `config-extra.lua` set `Core3.RESTServerPort`,
  `Core3.RESTServer.APIToken` (15+ characters; optionally `AgentChatToken`, the chat-only key), `SSLKeyFile`/`SSLCertFile` (a
  self-signed pair is fine) and `Core3.AgentChat.Name`, then long-poll
  `GET /v1/chat/agent/inbox/?after=N&wait=15` with `curl -k`. Events are queued only
  while something polls. The headless client files a help ticket with
  `{"cmd":"ticket","text":"..."}`.
- Writing to the console fifo blocks forever when the server is down: check
  `pgrep -x core3` first, or use `timeout 5`.
- Measure, don't assume: a throwaway console function can generate loot into a test
  character's inventory and count tiers, read a skill's training cost, or print a
  screenplay field (skill `swg-tuning`, "Traps").
- A header change (`Skill.h`, `ServerRates.h`) rebuilds most of the server: about
  10 to 15 minutes.

## Headless client (in-game tests)

`MMOCoreORB/utils/local_test_server/qa.py` (copied to `~/swg-test/qa.py`) drives
`core3client` on the QA account (admin, characters Lisset
and Varek) on the local test server, or on the live server's test account (below). Never
use a real player's or the owner's account or characters.

```sh
python3 qa.py session Lisset < steps.txt > run.log 2>&1
```

Steps, one per line: a control command as JSON (`{"cmd":"command","name":"peace"}`,
`{"cmd":"radial","item":"Varek","entry":44}`, `{"cmd":"radial","target":"<oid>","entry":76}`),
`wait N`, `until TEXT N`, `find NAME` (sets FOUND to a nearby object's id),
`talk NAME`, `choose TEXT` (conversation option by substring). See
`docs/tooling/headless-client.md`.

- Filter output to `systemMessage`, `conversation*`, `"ok":false` and the step lines;
  the raw log is large.
- Command targets by name are not resolved: pass the object id.
- The client does not report another character's container contents. To get item
  ids, add a throwaway Lua function in the WSL checkout's `custom_scripts`, include it,
  `reloadscreenplays`, and print ids from the console; remove it afterwards
  (`git checkout -- <screenplays.lua>`).
- The session logs out at the end (30 s countdown). Outside a safe area the character
  then stays link dead for 3 minutes.
- Two sessions at once: start the first in the background, sleep, start the second.

## The live server's test account

Both game servers are private, single-user development servers, and the live Pre-CU
server has its own test account (account admin level 15) with two test characters, an
owner and a companion. Live verification uses them, with the headless client and the
live server's log: a Pre-CU issue is verified on the live server with a test character,
the same standard as on the NGE server.

- Its settings are on this machine only, untracked, beside the QA account's:
  `~/swg-test/live-precu.env` (login host, account name, `QA_TAG`) and
  `~/swg-test/.live-precu-password`. The account, the characters and how they were made
  are in the private ops notes. Never write the password into a repository, issue or log.
- `qa.py` reads `QA_LOGIN_HOST`, `QA_LOGIN_PORT`, `QA_USERNAME`, `QA_PWFILE` and `QA_TAG`
  (defaults: the local test server and the QA account):

  ```sh
  cd ~/swg-test && . ./live-precu.env
  python3 qa.py session <character> < steps.txt > live-run.log 2>&1
  ```

- The session ends with a logout; wait for `loggedOut` and check that `pgrep core3client`
  is empty. Log out in a starting town, clean up what you spawned, and keep the character
  there.
- The live server's console and log, read and written the way skill `swg-deploy` describes;
  the server is never restarted for a test.
- Never use a real player's or the owner's account or characters, never try a destructive
  command on the live server to see it refuse, and quote its log lines with addresses and
  real players' names redacted.

## Report honestly

Say in the PR what was tried in game and what was only built. A step the harness
could not exercise is "not tested", not "works".

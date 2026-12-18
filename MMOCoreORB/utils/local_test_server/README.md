# Local test server

A throwaway Core3 server for trying changes before they reach Tower: the `core3`
built from this checkout, its own MariaDB, and its own databases and logs. Nothing
here touches the live galaxy.

It runs in Docker, driven by `dev.sh` in this folder, from Git Bash on Windows, from
WSL or from Linux. No compiler, library or sudo is needed on the machine.

## Set up once

- Docker (Docker Desktop on Windows).
- The client's `.tre` files in a folder on the machine (2.8 GB, 53 files). They are
  not redistributable and not in git: copy them from a client installation or from
  the live server's `tre` folder (the private ops notes say where).
- `./dev.sh image`, then `./dev.sh sync` and `./dev.sh build` (see `docs/building.md`).

## Run

```sh
export SWG_TRE=<the folder with the .tre files>
./dev.sh server            # start the database and the server in the background
./dev.sh server --reset    # wipe the test world and database first
./dev.sh log               # the end of the console log; ready when it shows READY
./dev.sh console "<cmd>"   # a console command, for example: reloadscreenplays
./dev.sh qa session <character> < steps.txt   # the headless client (below)
./dev.sh sql "<statement>" # a statement on the test database
./dev.sh stop              # save the world, then stop the server and the database
```

- **What runs:** two containers on their own Docker network, `core3-dev-db` (MariaDB)
  and `core3-dev-server` (`run.sh` of the commit in the build volume). The world, the
  logs and the secrets are in the volume `core3-dev-test`, at `~/swg-test` inside the
  containers; `./dev.sh sh` opens a shell that sees it.
- **Startup:** the first start imports `sql/swgemu.sql` and names the galaxy `Test` at
  `127.0.0.1:44463`. `READY` comes after about 3 minutes on a 12-CPU machine (7 on a
  small one). `core3` uses about 1.8 GB with the default zones.
- **Stopping:** `./dev.sh stop` sends `save` to the console, waits for
  `backup finished` (about 5 seconds) and then kills the server. `core3` writes the
  world only on a timer, on `save` and on a graceful shutdown: after
  `./dev.sh stop --now`, or a crash, a character made a minute earlier is gone while
  its name stays taken in the database.
- **Zones:** only `tutorial` and `tatooine` load by default. Set
  `SWG_TEST_ZONES="tutorial tatooine naboo"` for more.
- **Changes:** the server runs the commit that `./dev.sh sync` put into the build
  volume. A changed script: commit, `./dev.sh sync`, then `reloadscreenplays` on the
  console or a new start. A changed C++ file: also `./dev.sh build` and a new start.
- **Ports:** the login and zone ports are published on `127.0.0.1` only, so a game
  client on this machine can log in and nothing else can.
- **Secrets:** the database password and the account salt are random, made once in
  the volume (`~/swg-test/.db-password` and `.db-secret`), and never in git.
- **Settings for one test:** `./dev.sh sh` and write a config block to
  `~/swg-test/config-extra.lua`; `run.sh` appends it to `config-local.lua`.

## Scenarios

`scenarios/` holds headless-client step files for in-game regressions, run with
`./dev.sh qa session <character> < scenarios/<file>.txt`. Each file says at the
top what it needs and what pass and fail look like.

| File | Checks |
|---|---|
| `companion-combat-exit.txt` | The owner and the companion leave combat after the last kill, also when the companion lands the killing blow (#87, #109) |
| `companion-combat-exit-live.txt` | The same on the live server with its test account's level-1 characters (kreetles, the owner stands first) |

## Accounts and characters

Accounts are created on first login with whatever password is typed (`AutoReg`).
`./dev.sh qa create <name> <profession>` makes a character on the `qa` account with
the headless client (for example `combat_brawler`, `combat_marksman`); its password
is made once in `~/swg-test/.qa-password`. A game client on this machine can log in
too: point its `login.cfg` at `127.0.0.1` port `44453`. To try companions, make
several characters on one account, then log in with one of them and call the others
from the datapad.

A character's staff level is fixed when it is made, and an account that is not an
admin may make one character an hour. So on a new world: make one character (this
creates the account; that character is not staff), make the account an admin, then
make the characters the tests use:

```sh
./dev.sh qa create Firstone combat_brawler
./dev.sh sql "UPDATE accounts SET admin_level=15 WHERE username='qa'"
./dev.sh qa create Lisset combat_brawler
./dev.sh qa create Varek combat_marksman
```

`create` prints many `getTemplate` errors from the client: they are noise. It worked
when the last line is `exit 0`.

## Against another server

With `QA_LOGIN_HOST` set, `./dev.sh qa` runs the headless client in a container of
its own, so no local server is needed. `qa.py` also reads `QA_LOGIN_PORT`,
`QA_USERNAME`, `QA_PWFILE` (a path inside the volume, under `~/swg-test`) and
`QA_TAG`. Test accounts only.

## Without Docker

On a Linux machine that built `core3` in the checkout itself, `run.sh` runs the
server directly, with the `.tre` files in `~/swg-test/tre` and its own MariaDB
container (`swg-test-db`, on `127.0.0.1:3307`):

```sh
MMOCoreORB/utils/local_test_server/run.sh            # start; this terminal is the console
MMOCoreORB/utils/local_test_server/run.sh --reset    # wipe the test world and database first
MMOCoreORB/utils/local_test_server/run.sh --stop     # stop the database container
```

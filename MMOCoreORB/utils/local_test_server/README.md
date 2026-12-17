# Local test server

A throwaway Core3 server in WSL for trying changes before they reach Tower:
the `core3` built in this checkout, its own MariaDB container, and its own
databases and logs under `~/swg-test`. Nothing here touches the live galaxy.

## Set up once

- Build `core3` in this checkout (see `docs/building.md`).
- Docker in the WSL distro.
- The client's `.tre` files in `~/swg-test/tre`. They are not redistributable
  and not in git. From Tower: `tar -C /mnt/cache/appdata/swgprecu/tre -cf - .`
  piped over ssh into `tar -C ~/swg-test/tre -xf -` (2.8 GB, 53 files).

## Run

```sh
MMOCoreORB/utils/local_test_server/run.sh            # start; this terminal is the console
MMOCoreORB/utils/local_test_server/run.sh --reset    # wipe the test world and database first
MMOCoreORB/utils/local_test_server/run.sh --stop     # stop the database container
```

- **Startup:** the first start imports `sql/swgemu.sql` and names the galaxy `Test` at
  `127.0.0.1:44463`.
- **Console:** type `shutdown 0` to save and stop. Startup takes about 7 minutes and shutdown a few more (measured 2026-12-12). Let it finish, or the test world is not saved. `core3` uses about 1.9 GB with the default zones.
- **Zones:** only `tutorial` and `tatooine` load by default, so the server fits in WSL's
  memory. Set `SWG_TEST_ZONES="tutorial tatooine naboo"` for more.
- **Changes:** scripts and the binary are linked from the checkout, so rebuilding or
  editing Lua takes effect on the next start.
- **Secrets:** the database password and the account salt are random, made once in
  `~/swg-test/.db-password` and `.db-secret`, and never in git.

## Scenarios

`scenarios/` holds headless-client step files for in-game regressions, run with
`python3 qa.py session <character> < scenarios/<file>.txt`. Each file says at the
top what it needs and what pass and fail look like.

| File | Checks |
|---|---|
| `companion-combat-exit.txt` | The owner and the companion leave combat after the last kill, also when the companion lands the killing blow (#87, #109) |
| `companion-combat-exit-live.txt` | The same on the live server with its test account's level-1 characters (kreetles, the owner stands first) |

## Accounts and characters

Point a game client's `login.cfg` at `127.0.0.1` port `44453`. Accounts are
created on first login with whatever password is typed (`AutoReg`). Characters
are made with the client. To try companions, make several characters on one
account, then log in with one of them and call the others from the datapad.

To make an account an admin, from WSL (MariaDB listens on `127.0.0.1:3307`):

```sh
docker exec -i -e MYSQL_PWD="$(cat ~/swg-test/.db-password)" swg-test-db \
  mariadb -u swgemu swgemu -e "UPDATE accounts SET admin_level=15 WHERE username='you'"
```

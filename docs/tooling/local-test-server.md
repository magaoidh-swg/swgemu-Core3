# Local test server

`MMOCoreORB/utils/local_test_server/` (setup and commands: its `README.md`).

`dev.sh server` runs the `core3` built from this checkout in a Docker container,
against its own MariaDB container, with two zones and throwaway data in a Docker
volume (`~/swg-test` inside the containers), so changes can be tried without the live
galaxy. Startup takes about 3 minutes on a 12-CPU machine.

- **Admin test account.** Make the test account an admin (the README has the SQL)
  before creating its characters, so GM commands such as `/setexperience`,
  `/createcreature` and `/credits` work and the one-character-an-hour limit does not
  apply. A character made before the change has no GM rights.
- **Testing a branch.** Commit, `dev.sh sync` and `dev.sh build` (`core3` and
  `core3client`), start the server, then drive a test character with the
  [headless client](headless-client.md) (`dev.sh qa`). Read `~/swg-test/console.log`
  and `~/swg-test/bin/log/player.log` afterwards (`dev.sh sh <command>`): an exception
  during a command or a login is logged there, not on the console.
- **A changed C++ file list** (files added or removed) needs `cmake .` in the build
  directory before `ninja`, or the link fails with undefined references. `dev.sh build`
  runs it every time.

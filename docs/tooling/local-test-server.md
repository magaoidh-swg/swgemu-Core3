# Local test server

`MMOCoreORB/utils/local_test_server/` (setup and commands: its `README.md`).

`run.sh` runs the `core3` built in this checkout against its own MariaDB container
in WSL, with two zones and throwaway data under `~/swg-test`, so changes can be
tried without the live galaxy. Startup takes about 7 minutes.

- **Admin test account.** Make the test account an admin (the README has the SQL)
  before creating its characters, so GM commands such as `/setexperience`,
  `/createcreature` and `/credits` work and the one-character-an-hour limit does not
  apply. A character made before the change has no GM rights.
- **Testing a branch.** Build `core3` and `core3client` from the branch, start the
  server, then drive a test character with the [headless client](headless-client.md).
  Read `~/swg-test/console.log` and `~/swg-test/bin/log/player.log` afterwards: an
  exception during a command or a login is logged there, not on the console.
- **A changed C++ file list** (files added or removed) needs `cmake .` in the build
  directory before `ninja`, or the link fails with undefined references.

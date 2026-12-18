# Building

Core3 builds in a Docker container: no compiler, no library and no sudo on the machine.
The same commands work from Git Bash on Windows, from WSL and from Linux. The toolchain
image (`MMOCoreORB/utils/local_test_server/docker/Dockerfile`) is debian bookworm with
clang 19, the same base and compiler as the server image.

```sh
cd MMOCoreORB/utils/local_test_server
./dev.sh image     # once, and after the Dockerfile changes
./dev.sh sync      # put HEAD of this checkout into the build volume
./dev.sh build     # configure once, then ninja core3 core3client
```

- **Only committed work is built.** `sync` fetches one commit (default `HEAD`, or
  `dev.sh sync <commit>`) from this checkout's git directory into the volume, and
  engine3 at the commit that revision records. Commit first; a WIP commit will do. It
  works from a git worktree too.
- **Where things are.** Three Docker volumes: `core3-dev-src` (the checkout and the
  build tree), `core3-dev-ccache` (the compiler cache) and `core3-dev-test` (the local
  test server's world). Inside the container the paths are the ones the skills name:
  `~/magaoidh-swg/swgemu-Core3` and `~/swg-test`. The source is in a volume and not a
  mounted Windows folder because a build over a mounted folder is many times slower.
- **Jobs.** `JOBS=8 ./dev.sh build` sets `ninja -j` (default 6). Each clang job can
  hold 1 to 2 GB: keep it under the memory Docker has.
- **Other targets and commands.** `./dev.sh build core3` builds one target;
  `./dev.sh sh` opens a shell in the build container, `./dev.sh sh <command>` runs one
  command there, in the checkout.
- **Files added or removed** are picked up: `build` runs `cmake .` before `ninja`.
- **Lua only:** `./dev.sh sh luac5.3 -p <file>` checks syntax; the companion tests run
  with `./dev.sh sh sh -c 'cd MMOCoreORB/bin/scripts/custom_scripts/screenplays/companions && lua5.3 companions.test.lua'`.
- **Start again:** `./dev.sh clean --build` removes the containers, the checkout, the
  build and the compiler cache. The test world goes only with `clean --world`.

Measured on a 12-CPU machine with 14.5 GB for Docker (2026-12-18): the image builds in
3 minutes, a `sync` takes about 1 minute (also for a small change: git reads the
checkout's object store through the mount), the first full build with `JOBS=8` takes
10 minutes (1,548 steps), and a build with nothing changed takes 2 seconds.

The local test server and the headless client run from the same script:
[tooling/local-test-server.md](tooling/local-test-server.md).

## What the build is

```sh
cd MMOCoreORB && mkdir -p build/unix/ninja && cd build/unix/ninja
cmake -G Ninja ../../.. \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DENABLE_NATIVE=OFF \
  -DENABLE_ERROR_ON_WARNINGS=OFF -DENABLE_REST_SERVER=ON -DENABLE_BUILD_CLIENT=ON \
  -DCOMPILE_TESTS=OFF -DRUN_GIT=OFF -DENABLE_CCACHE=ON
ninja core3 core3client
```

- Compiler: clang from PATH. Do not pass `-DCMAKE_CXX_COMPILER`; Core3's CMakeLists
  finds clang++ itself and mangles an explicit one.
- No `src/` may appear in the checkout path above `MMOCoreORB`: the IDL autogen paths
  are derived by replacing `src/` in the absolute path.

## Without Docker

On a Linux machine with the packages installed, the commands above build in the
checkout itself. Packages: clang, cmake, ninja, ccache, gdb, a headless Java runtime
(for the IDL generator), BerkeleyDB 5.3, Lua 5.3, MariaDB client libraries, Boost,
jemalloc, cpprest and git-lfs. On Ubuntu 26.04 also `libstdc++-16-dev` (clang links
against the newest GCC's standard library) and `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`
(its CMake 4 rejects engine3's old `cmake_minimum_required`).

## The server image

The server image is built on Tower (debian bookworm, clang 19, Release) from
`pjmagee/unraid`, `stacks/swgprecu/core3/Dockerfile`, at the commit pinned by
`CORE3_REF` in `stacks/swgprecu/docker-compose.yml`. Moving the server means bumping
that ref.

# Building

Core3 builds in the Ubuntu 26.04 WSL distro (`~/magaoidh-swg/swgemu-Core3`).

Packages: clang, cmake, ninja, ccache, gdb, a headless Java runtime (for the IDL
generator), BerkeleyDB 5.3, Lua 5.3, MariaDB client libraries, Boost, jemalloc,
cpprest and git-lfs. `libstdc++-16-dev` is needed because clang links against the
newest GCC's standard library.

Ubuntu 26.04 ships CMake 4, which rejects engine3's old `cmake_minimum_required`, so
configure with `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`:

```sh
cd MMOCoreORB && mkdir -p build/unix/ninja && cd build/unix/ninja
cmake -G Ninja ../../.. -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DENABLE_NATIVE=OFF \
  -DENABLE_ERROR_ON_WARNINGS=OFF -DENABLE_REST_SERVER=ON -DENABLE_BUILD_CLIENT=ON \
  -DCOMPILE_TESTS=OFF -DRUN_GIT=OFF
ninja core3 core3client
```

- Compiler: clang from PATH. Do not pass `-DCMAKE_CXX_COMPILER`; Core3's CMakeLists
  finds clang++ itself and mangles an explicit one.
- No `src/` may appear in the checkout path above `MMOCoreORB`: the IDL autogen paths
  are derived by replacing `src/` in the absolute path.
- Each clang job can hold 1 to 2 GB; limit `ninja -j` on small machines.
- Lua only: `luac5.3 -p <file>` checks syntax; the companion tests run with
  `lua5.3 companions.test.lua` in their folder.

The server image is built on Tower (debian bookworm, clang 19, Release) from
`pjmagee/unraid`, `stacks/swgprecu/core3/Dockerfile`, at the commit pinned by
`CORE3_REF` in `stacks/swgprecu/docker-compose.yml`. Moving the server means bumping
that ref.

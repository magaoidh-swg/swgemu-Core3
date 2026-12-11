# What this fork adds

This repository is a fork of [swgemu/Core3](https://github.com/swgemu/Core3) for one
private Pre-CU server.

- **`unstable`** is upstream's branch and is kept identical to it. Nothing of ours is
  committed there.
- **`magaoidh`** is the default branch and holds every change of ours on top of
  `unstable`. The server image is built from a pinned commit of this branch.
- The `engine3` submodule points at our fork of engine3, branch `magaoidh`, which
  differs from upstream by one build fix (`#include <sstream>` in `String.cpp`).

Pull requests go to `magaoidh`. Nothing from here is proposed upstream.

Keep this file current: every change that adds or removes a feature updates the list
below in the same pull request.

## Features on top of upstream

### Server

| Feature | What it does | Where |
|---|---|---|
| Item stat setters for screenplays | Lua can set and read weapon stats (damage, speed, wound chance, costs, ranges, slicing, damage over time), armour stats (resists, effectiveness, encumbrance, slicing), pharmaceutical stats (power, charges, range, area, skill required), lightsaber blade colour and crystal damage, crafter name and id, skill mods on wearables, and create an item's child objects. Used to issue gear with exact stats. | `server/zone/objects/tangible/**/Lua*Object.*`, `managers/director/DirectorManager.cpp` |
| Group join without an invite | Lua globals `forceGroupJoin(pLeader, pMember)` and `forceGroupLeave(pMember)`: put a player in another player's group, or take them out, with no invite window. | `managers/director/DirectorManager.cpp` |
| Screenplay entries on a player's radial | `PlayerObjectMenuComponent` calls the Lua table `CompanionPlayerMenu`, when one is defined, to add entries to the radial of a player character and to handle radial ids 68 to 77. Stock entries are unchanged. | `objects/player/components/PlayerObjectMenuComponent.cpp` |
| Dungeon master screenplay | One Lua module an agent calls from the console or from a script: spawn, move, combat, group, tagged objects in shared memory, an event runner that survives reload, and `DungeonMaster:call` with an instruction budget and checked object wrappers. The deployed image must keep the include line in the custom `screenplays.lua`. | `MMOCoreORB/bin/scripts/custom_scripts/screenplays/dungeon_master/` |
| Lua API reference generator | Walks the C++ bindings and `@lua` IDL classes and writes JSON and Markdown under `bin/doc/lua-api/` (image path `/core3/bin/doc/lua-api/`). The image build runs it and fails if a `Register[]` table or `registerFunction` call cannot be parsed. Generated output is not committed. | `MMOCoreORB/utils/lua_api_reference/` |
| Server-driven companions | A player calls another character of their own account as a companion. The server puts the real character in the world with no client connection and drives it: follow, stay, join the owner's group, assist or passive, a rotation of special attacks, healing, performances, trade with its owner only, put away when the owner mounts and returned on dismount, death without cloning and revive by the owner. Dismissed and saved when the owner logs out, disconnects or changes planet. Cap per owner: `Core3.CompanionManager.MaxCompanionsPerOwner` (default 3). Lua: `getAccountCharacters`, `spawnCompanion`, `dismissCompanion`, `getCompanions`, `getCompanionOwner`, `getCompanionState`, `setCompanionMode`, `setCompanionStance`, `setCompanionRotation`, `setCompanionHeals`, `companionPerform`, `reviveCompanion`. | `managers/companion/`, with small guards in `PlayerObjectImplementation.cpp`, `PlayerManagerImplementation.cpp`, `SelectCharacterCallback.h`, `ItemDropTradeCallback.h`, `MountCommand.h`, `DismountCommand.h`, the zone components and `ServerCore.cpp` |
| Companion screenplay | Datapad entry for every other character of the account (Call, Dismiss). Radial on the companion for its owner: Follow, Stay, Dismiss; Assist and Passive for combat professions; Dance, Play music, Stop performing for entertainers; Revive when it is down. Rotation and heal list are built from the character's abilities and equipped weapon. Profession trainers offer "Train <name>" for a called companion in the player's group. | `bin/scripts/screenplays/companions/`, `bin/scripts/screenplays/trainers/trainerConvHandler.lua` |

### Headless client (`core3client`, `MMOCoreORB/src/client`)

Upstream's client can log in, select a character and exit. Ours can stay in the world
and be driven by another program. Built with `-DENABLE_BUILD_CLIENT=ON`.

| Feature | What it does |
|---|---|
| Long-running session | `stayConnected` keeps the character in the world, with reconnect and a clean logout. |
| World state | Tracks its own character, nearby creatures, the group and a named leader from baselines and deltas. |
| JSON events and control | `--json-events` writes state changes to stdout; `--control-stdin` reads commands (protocol v3): command queue, chat, target, movement, group, equip, assist, attack, vehicle, mount, logout. |
| Group | Accepts an invite from its leader and leaves on request. |
| Movement and follow | Moves its own character at a believable pace and follows the leader along the leader's trail, indoors and out. |
| Gear, performance, assist | Equips items, reports entertainer performance state, attacks the leader's target. |
| Vehicles | Calls, mounts and rides a vehicle, and mounts when the leader does. |

The client was built to run companion characters. Server-driven companions (above)
replace that use, and these client changes are due to be removed once that is live.

## Building in WSL (Ubuntu 26.04)

Packages: clang, cmake, ninja, ccache, gdb, a headless Java runtime (for the IDL
generator), BerkeleyDB 5.3, Lua 5.3, MariaDB client libraries, Boost, jemalloc,
cpprest and git-lfs. `libstdc++-16-dev` is needed because clang links against the
newest GCC's standard library.

Ubuntu 26.04 ships CMake 4, which rejects engine3's old `cmake_minimum_required`, so
configure with `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`:

```bash
cd MMOCoreORB/build/unix/ninja
cmake -G Ninja ../../.. -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DENABLE_NATIVE=OFF \
  -DENABLE_ERROR_ON_WARNINGS=OFF -DENABLE_BUILD_CLIENT=ON \
  -DCOMPILE_TESTS=OFF -DRUN_GIT=OFF
ninja core3 core3client
```

Do not check the repository out under a path containing `src/` above `MMOCoreORB`:
CMake derives autogen paths by replacing `src/` in the absolute path. The server image
on Tower builds with clang 19 on Debian bookworm.

## Issues and planning

Issues for game features, companions and the server live in this repository. Issues
for the dungeon master live in `magaoidh-swg/openclaw-swg`. Both are on the org board
[SWG](https://github.com/orgs/magaoidh-swg/projects/1).

## Not in this repository

- Deployment, server configuration (for example the character limits) and the image
  build: `pjmagee/unraid`, `stacks/swgprecu`.
- The dungeon master (OpenClaw plugin, provisioning Lua, build and gear research):
  `magaoidh-swg/openclaw-swg`.

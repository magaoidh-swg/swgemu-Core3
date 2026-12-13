# What this fork adds

This repository is a fork of [swgemu/Core3](https://github.com/swgemu/Core3) for one
private Pre-CU server.

| Branch | Holds |
|---|---|
| `unstable` | Upstream's branch, kept identical to it. Nothing of ours is committed there. |
| `magaoidh` | The default branch: every change of ours on top of `unstable`. Pull requests go here. |

The `engine3` submodule points at our fork of engine3, branch `magaoidh`, which
differs from upstream by one build fix (`#include <sstream>` in `String.cpp`).
Nothing from either fork is proposed upstream.

Every pull request that adds or removes a feature updates the list below.

## Features on top of upstream

Paths are relative to `MMOCoreORB/src/server/zone/` unless they start with `MMOCoreORB/`.

### Companions

**Server-driven companions** (`managers/companion/`). A player calls another character
of their own account as a companion. The server puts the real character in the world
with no client connection and drives it:

- follow or stay, join the owner's group, assist (only while the owner is fighting) or
  passive. It fights only enemies within the engage range of the owner that still have
  the owner, the companion or a group member on their defender list, and leaves combat
  by itself (as a player's `/peace`) 3 s after nothing near is fighting the party;
- a rotation of special attacks, healing, and entertainer performances;
- trade with its owner only, and its inventory opens for its owner from its radial;
- a Creature Handler calls its best creature pet, which fights what the companion fights;
- each profession's other abilities: revive and drag the owner, openers, combat and
  peace buffs, Squad Leader group commands, doctor buffs on request, flourishes;
- equips weapons and armour the owner puts in its inventory;
- put away when the owner mounts and returned on dismount;
- death without cloning, revived by the owner;
- dismissed and saved when the owner logs out, disconnects or changes planet, and when
  it leaves the owner's group (a disband, a kick, or the owner leaving);
- never duels, and cannot be challenged;
- items in its inventory get "Equip on <name>", "Use for <name>" (when the item has a
  Use for the companion: generate a vehicle from a deed, eat...) and "Take" on the
  owner's radial;
- can be called right after its own logout: a character still link dead in the world
  (logged off outside a safe area) has its logout finished by the call.

Cap per owner: `Core3.CompanionManager.MaxCompanionsPerOwner` (default 3). Engage
range: `Core3.CompanionManager.EngageRange`, metres from the owner (default 64).

Lua: `getAccountCharacters`, `spawnCompanion`, `dismissCompanion`, `getCompanions`,
`getCompanionOwner`, `getCompanionState`, `setCompanionMode`, `setCompanionStance`,
`setCompanionRotation`, `setCompanionHeals`, `companionPerform`, `reviveCompanion`,
`openCompanionInventory`, `setCompanionActions`, `companionBuffOwner`,
`getCompanionEquippable`, `companionEquip`.

Small guards outside the manager: `PlayerObjectImplementation.cpp`,
`PlayerManagerImplementation.cpp`, `SelectCharacterCallback.h`,
`ItemDropTradeCallback.h`, `MountCommand.h`, `DismountCommand.h`, the zone components
and `ServerCore.cpp`. `ContainerComponent::checkContainerPermission` lets the owner open
and move items in and out of a called companion's inventory.
`RadialManagerImplementation.cpp` adds and handles the item entries (radial ids 75 to 77).
`DuelCommand.h` and `CombatManager::requestDuel` refuse duels with a companion.
`SquadLeaderCommand::checkGroupLeader` accepts a companion whose owner leads the group.

**Companion screenplay** (`MMOCoreORB/bin/scripts/screenplays/companions/`,
`MMOCoreORB/bin/scripts/screenplays/trainers/trainerConvHandler.lua`).

- Datapad entry for every other character of the account: Call, Dismiss.
- Radial on the companion, for its owner: Follow, Stay, Dismiss; Assist and Passive for
  combat professions; Dance, Play music and Stop performing for entertainers; Open
  inventory; Equip...; Buff me for doctors; Revive when it is down.
- Mounts: `Core3.CompanionManager.MountMode`. `immersive` (default): companions ride
  beside a mounted owner on their own vehicle, or a "Loaner swoop" that is destroyed
  when they dismount. `simple`: as in SWTOR, they vanish while the owner rides and come
  back on dismount.
- Voice orders: saying a pet's word aloud (follow, stay, attack or guard, stop) orders
  the owner's companions within 40 m, with no training (`handleOwnerSpeech`).
- The profile follows the item in hand (weapon: combat, instrument: entertainer). The
  rotation lists every special of the weapon line, ranked by damage per time, plus
  Force attacks; the heal list comes from the character's abilities.
- Profession trainers offer "Train <name>" for a called companion in the player's group.

**Screenplay entries on a player's radial**
(`objects/player/components/PlayerObjectMenuComponent.cpp`). Calls the Lua table
`CompanionPlayerMenu`, when one is defined, to add entries to a player character's
radial and to handle radial ids 68 to 77. Stock entries are unchanged.

### Portable trainer droid

`MMOCoreORB/bin/scripts/screenplays/portable_trainer/`. Every character gets a
"Trainer Droid" datapad entry at login (`object/intangible/pet/trainer_droid_entry.iff`,
the protocol droid's control icon). Call (radial 44) puts a protocol droid
(`mobile/trainer/portable_trainer_droid.lua`) beside the player for 10 minutes;
Store (59) sends it away sooner, and a second Call replaces the first droid. Droids
are not saved.

Anyone can talk to a droid. Its conversation (`portableTrainerConvoTemplate`) asks
which profession first, listing those the player qualifies for and has not finished,
then runs the stock trainer flow for it, "Train <companion>" included. Jedi and
Force sensitive are not offered. The stock trainer code learned this in
`SkillTrainer` (`PORTABLE_TYPES`, `getPortableProfessions`; the choice is shared
memory per player and droid) and `trainerConvHandler` (screens `choose_profession`
and `pick_profession`).

### Dungeon master

**Dungeon master screenplay**
(`MMOCoreORB/bin/scripts/custom_scripts/screenplays/dungeon_master/`). One Lua module
an agent calls from the console or from a script: spawn, move, combat, group, tagged
objects in shared memory, an event runner that survives reload, and
`DungeonMaster:call` with an instruction budget and checked object wrappers. The
deployed image must keep the include line in the custom `screenplays.lua`. The agent
that calls it lives in `magaoidh-swg/openclaw-swg`.

**Item stat setters** (`objects/tangible/**/Lua*Object.*`,
`managers/director/DirectorManager.cpp`). Lua can set and read:

- weapons: damage, speed, wound chance, costs, ranges, slicing, damage over time;
- armour: resists, effectiveness, encumbrance, slicing;
- pharmaceuticals: power, charges, range, area, skill required;
- lightsabers: blade colour and crystal damage;
- any item: crafter name and id, skill mods on wearables, child objects.

Used to issue gear with exact stats.

**Tells to the agent** (`server/chat/AgentChat.*`, `ChatManagerImplementation.cpp`,
`NameManager.cpp`, `web/RESTServer.cpp`).
- **Config:** `Core3.AgentChat` with `Name` (empty: off), `MinAdminLevel` (default 1) and
  `ConnectedSeconds` (default 60).
- **Tells:** staff `/tell <Name>` to reach the agent. The name is not a character; a
  real character with that name still gets its tells.
  - Staff get "sent", or "offline" when the agent has not polled within `ConnectedSeconds`.
  - Everyone else gets "no person by that name".
- **Name reserved:** new characters, renames and pets cannot take it.
- **REST API** (needs `ENABLE_REST_SERVER`):
  - `GET /v1/chat/agent/inbox/?after=<id>&wait=<s>` is a long poll of at most 25 s.
    - It drops messages up to `after` and keeps at most 200.
    - A newer poll ends an older one's wait.
    - An `after` the server never issued, as after a restart, counts as 0.
  - `POST /v1/chat/agent/reply/ {to, body}` sends the UTF-8 body as tells from that name.
    - Short lines are packed together and long ones cut at spaces, into tells of at most 240.
    - A body that needs more than 16 tells is refused and nothing is sent.
    - It answers `delivered: false` when the character is offline.
- **The agent's side** is the `swg-chat` channel in `magaoidh-swg/openclaw-swg`.

**Group join without an invite** (`managers/director/DirectorManager.cpp`). Lua
`forceGroupJoin(pLeader, pMember)` and `forceGroupLeave(pMember)` put a player in
another player's group, or take them out, with no invite window.

### Tooling

**Local test server** (`MMOCoreORB/utils/local_test_server/`). `run.sh` runs the `core3`
built in this checkout against its own MariaDB container in WSL, with two zones and
throwaway data under `~/swg-test`, so changes can be tried without the live galaxy.

**Lua API reference generator** (`MMOCoreORB/utils/lua_api_reference/`). Walks the C++
bindings and `@lua` IDL classes and writes JSON and Markdown to `bin/doc/lua-api/`
(`/core3/bin/doc/lua-api/` in the image). The image build runs it with `--check` and
fails if a `Register[]` table or `registerFunction` call cannot be parsed. Output is
not committed.

### Headless client (`core3client`, `MMOCoreORB/src/client`)

Upstream's client can log in, select a character and exit. Ours stays in the world and
is driven by another program. Built with `-DENABLE_BUILD_CLIENT=ON`.

| Feature | What it does |
|---|---|
| Long-running session | `stayConnected` keeps the character in the world, with reconnect and a clean logout. |
| World state | Tracks its own character, nearby creatures, the group and a named leader from baselines and deltas. |
| JSON events and control | `--json-events` writes state changes to stdout; `--control-stdin` reads commands (protocol v3): command queue, chat, target, movement, group, equip, assist, attack, vehicle, mount, logout. |
| Group | Accepts an invite from its leader and leaves on request. |
| Movement and follow | Moves its own character at a believable pace and follows the leader along the leader's trail, indoors and out. |
| Gear, performance, assist | Equips items, reports entertainer performance state, attacks the leader's target. |
| Vehicles | Calls, mounts and rides a vehicle, and mounts when the leader does. |

**Test tool.** The client was built to run companion characters; server-driven
companions replaced it for that (#48). It is kept so a coding agent can log a test
character in and check a change in game: call a companion, fight, read system
messages, talk to a trainer. Use a dedicated test account, never a player's own
account or characters, and on the live server only with nobody else online.
Nothing deploys it.

For testing it also has:
- a `radial` command, which picks a server radial entry on an object (entry 44 calls a
  companion from its datapad entry);
- conversation events (`conversationStarted`, `conversationMessage`,
  `conversationOptions`, `conversationEnded`); choose an option with the
  `npcconversationselect` command and the option's index;
- `combatSpam` events, which name the ability used (`cbt_spam:bodyshot_hit`).

Known gaps:
- It does not acknowledge a teleport within the same zone, so the server ignores its
  commands after one. Walk instead, or teleport across zones.
- Choosing a conversation option checks the distance in 3D: stand within 5 m,
  at the NPC's height.

On the local test server (`utils/local_test_server`), make the test account an admin
(its README has the SQL) before creating its characters, so GM commands such as
`/setexperience`, `/createcreature` and `/credits` work and the one-character-an-hour
limit does not apply. A character made before the change has no GM rights.

## Building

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

The server image is built on Tower (debian bookworm, clang 19, Release) from
`pjmagee/unraid`, `stacks/swgprecu/core3/Dockerfile`, at the commit pinned by
`CORE3_REF` in `stacks/swgprecu/docker-compose.yml`. Moving the server means bumping
that ref.

## Not in this repository

- Deployment, server configuration (for example the character limits) and the image
  build: `pjmagee/unraid`, `stacks/swgprecu`.
- The dungeon master agent and its provisioning Lua: `magaoidh-swg/openclaw-swg`.
- Planning: the [org board](https://github.com/orgs/magaoidh-swg/projects/1). Game,
  companion, server and deploy issues are filed here; dungeon master issues in
  `magaoidh-swg/openclaw-swg`.

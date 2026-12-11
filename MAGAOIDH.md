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

The client was built to run companion characters. That use is being replaced by
server-driven companions (below); the client remains useful for creating characters
and for automated tests against a server.

## In progress

| Feature | State |
|---|---|
| Server-driven companions | A player calls another character of their own account as a companion. The server puts the real character in the world with no client and drives it: follow, group, assist or passive, a rotation from profession and weapon, healing, performances, trade with its owner, put away on mount and returned on dismount, revive by the owner. Being implemented on `server/companion-controller`. |
| Companion screenplay | Datapad entries for the account's other characters, profession-dependent radial entries, rotation and heal lists built from the character's abilities, and training a companion at a profession trainer. Being implemented on `server/companion-screenplay-v2`. |

## Not in this repository

- Deployment, server configuration (for example the character limits) and the image
  build: `pjmagee/unraid`, `stacks/swgprecu`.
- Issues and planning: `magaoidh-swg/swg-bots`.

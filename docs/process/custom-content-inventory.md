# Custom content inventory

Everything this fork changes on top of upstream Core3 (`unstable`), with where it
lives and whether that follows the [placement rules](feature-template.md#placement).
Audited for #96 on 2026-12-13. Update this file in the PR that adds, moves or
removes custom content.

Status: **ok** (custom_scripts, or C++ with no Lua path), **flagged** (a stock
edit kept on purpose, with the reason), **moved in #96**.

## Lua and templates

| Item | Location | Status |
|---|---|---|
| Companion screenplay, tests, README | `bin/scripts/custom_scripts/screenplays/companions/` | moved in #96 (was `screenplays/companions/`) |
| Companion trainer hooks | `custom_scripts/screenplays/companions/companion_trainer.lua` | moved in #96: a wrapper replaces the edit to stock `screenplays/trainers/trainerConvHandler.lua`, now back to upstream |
| Companion datapad entry template | `custom_scripts/object/intangible/pet/companion_entry.lua` | moved in #96 (was `object/intangible/pet/`, with an include line in its stock `serverobjects.lua`, now back to upstream) |
| Companion trainer screens | `mobile/conversations/trainer/trainer_conv.lua` (stock) | **flagged**: six empty `companion_*` screens in every trainer conversation. Templates are built before `custom_scripts` loads and cannot be registered twice (`DUPLICATE_CONVO`), so there is no override path. Kept; 50 lines, screens only |
| Portable trainer droid | `custom_scripts/screenplays/portable_trainer/`, `custom_scripts/mobile/portable_trainer/`, `custom_scripts/object/intangible/pet/trainer_droid_entry.lua` | ok (built there for #96; no stock file edited) |
| Dungeon master | `custom_scripts/screenplays/dungeon_master/` | ok |
| Fork includes | `custom_scripts/screenplays/screenplays.lua`, `custom_scripts/object/serverobjects.lua`, `custom_scripts/mobile/serverobjects.lua` | ok. The deployed image replaces the screenplays one with its own copy (`pjmagee/unraid`) |

## C++

C++ cannot move to `custom_scripts`. Each item says why Lua was not enough.

| System | Files | Why C++ |
|---|---|---|
| [Companions](../systems/companions.md) | `managers/companion/*`, guards in `PlayerObjectImplementation.cpp`, `PlayerObject.idl`, `PlayerManagerImplementation.cpp`, `SelectCharacterCallback.h`, `ItemDropTradeCallback.h`, `MountCommand.h`, `DismountCommand.h`, `GroundZoneComponent.cpp`, `SpaceZoneComponent.cpp`, `ServerCore.cpp`, `ContainerComponent.cpp`, `RadialManagerImplementation.cpp`, `DuelCommand.h`, `CombatManager.cpp`, `SquadLeaderCommand.h`, `PlayerObjectMenuComponent.cpp`, `ComponentManager.cpp`, `CompanionEntryAttributeListComponent.h` | Driving a character with no client (movement, combat, trades, logout) needs engine access; the guards are hooks at the points the engine assumes a client |
| [Dungeon master](../systems/dungeon-master.md) | `DungeonMasterBindings.cpp`, `DirectorManager.cpp`/`.h`, `WeatherManager.idl`, `WeatherManagerImplementation.cpp` | New Lua bindings (group join, fixed weather, checked wrappers) |
| Item stat setters | `objects/tangible/**/Lua*Object.*` and the matching `.idl` | New Lua bindings for item stats |
| [Agent chat](../systems/agent-chat.md) | `server/chat/AgentChat*`, `ChatManagerImplementation.cpp`, `NameManager.cpp`, `server/web/RESTServer.cpp` | Chat routing and the REST API |
| Login and console robustness | `SelectCharacterCallback.h` (select logging), `CompanionManager::dismissForLogin` (bounded wait), `LuaSceneObject::getContainerObject` (nil past the end), `ServerCore.cpp` `runLuaFunction` (undefined function check) | Fixes in engine code (#93, openclaw-swg#18) |
| Upstream bug fix | `PetManagerImplementation.cpp`: `command == (FOLLOW \|\| FOLLOWOTHER)` | A one-line fix; could be offered upstream |
| [Headless client](../tooling/headless-client.md) | `MMOCoreORB/src/client/` | A separate program |

## Tooling

| Item | Location | Status |
|---|---|---|
| Local test server | `MMOCoreORB/utils/local_test_server/` | ok |
| Lua API reference generator | `MMOCoreORB/utils/lua_api_reference/` | ok |
| Dungeon master tests | `MMOCoreORB/utils/dungeon_master_tests/` | ok |
| engine3 submodule | `MMOCoreORB/utils/engine3` → our fork, branch `magaoidh` | ok (one build fix) |

## Open follow-ups

- None of the stock-file edits above can move without an engine change. If a second
  feature needs screens in stock conversations, a small C++ hook (a custom
  conversations file loaded before the stock ones) would let both move.

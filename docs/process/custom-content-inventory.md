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
| Game master | `custom_scripts/screenplays/game_master/` | ok |
| Server events to the agent | `custom_scripts/screenplays/gm_events/` | ok: wraps `PlayerTriggers` and `CityControlLanding:spawnCityLanding`, one badge and one death observer per player (#125); tests `utils/game_master_tests/test_gm_events.lua` |
| Agent overrides | `custom_scripts/agent/managers/*.lua` (the agent's volume, not in git) | ok: loaded by `ServerRates::runCustomManagerConfig` after the profile |
| Server profile (managers) | `custom_scripts/managers/*.lua` | ok: loaded after the stock manager configs by `ServerRates::runCustomManagerConfig` (FactionManager: Core3's own hook) |
| Server profile (screenplay) | `custom_scripts/screenplays/server_profile/` | ok: village phase length and theme park credits, by changing stock tables after they load |
| Fork includes | `custom_scripts/screenplays/screenplays.lua`, `custom_scripts/object/serverobjects.lua`, `custom_scripts/mobile/serverobjects.lua` | ok. The deployed image replaces the screenplays one with its own copy (`pjmagee/unraid`) |

## C++

C++ cannot move to `custom_scripts`. Each item says why Lua was not enough.

| System | Files | Why C++ |
|---|---|---|
| [Companions](../systems/companions.md) | `managers/companion/*`, `CompanionSheet.cpp` and `RequestBiographyCommand.h` (examining your own companion, #106), guards in `PlayerObjectImplementation.cpp`, `PlayerObject.idl`, `PlayerManagerImplementation.cpp`, `SelectCharacterCallback.h`, `ItemDropTradeCallback.h`, `MountCommand.h`, `DismountCommand.h`, `GroundZoneComponent.cpp`, `SpaceZoneComponent.cpp`, `ServerCore.cpp`, `ContainerComponent.cpp`, `RadialManagerImplementation.cpp`, `DuelCommand.h`, `CombatManager.cpp`, `SquadLeaderCommand.h`, `PlayerObjectMenuComponent.cpp`, `ComponentManager.cpp`, `CompanionEntryAttributeListComponent.h` | Driving a character with no client (movement, combat, trades, logout) needs engine access; the guards are hooks at the points the engine assumes a client |
| [Game master](../systems/game-master.md) | `GameMasterBindings.cpp`, `DirectorManager.cpp`/`.h`, `WeatherManager.idl`, `WeatherManagerImplementation.cpp` | New Lua bindings (group join, fixed weather, checked wrappers, client datatable reads, agent events) |
| Item stat setters | `objects/tangible/**/Lua*Object.*` and the matching `.idl` | New Lua bindings for item stats |
| [Agent chat](../systems/agent-chat.md) | `server/chat/AgentChat*`, `ChatManagerImplementation.cpp`, `NameManager.cpp`, `server/web/RESTServer.cpp`, `CreateTicketMessageCallback.h` (help tickets to the agent), `ChatPersistentMessageToServerCallback.h` (mail to the agent) | Chat and mail routing and the REST API; `AgentChat::postEvent` for server events; the agent chat key `Core3.RESTServer.AgentChatToken` (#120), checked in `RESTServer::checkAuth` |
| Login and console robustness | `SelectCharacterCallback.h` (select logging), `CompanionManager::dismissForLogin` (bounded wait), `LuaSceneObject::getContainerObject` (nil past the end), `ServerCore.cpp` `runLuaFunction` (undefined function check) | Fixes in engine code (#93, swg-gamemaster#18) |
| [Server rates](../systems/server-rates.md) | `server/zone/managers/ServerRates.h` and one line each in the managers and objects listed in the rates doc (loot, missions, crafting, factories, resources, harvesters, respawns, vehicle repair, death decay, battle fatigue, cloning, digestion, `Skill::getMoneyRequired`), plus a `runCustomManagerConfig` call after seven manager configs (the fork's `custom_scripts/managers/` file, then the agent's `custom_scripts/agent/managers/` file) | The rates have no Lua setting upstream. Every call site defaults to the stock value, so with no `Core3.Rates` keys the server is upstream |
| Upstream bug fix | `PetManagerImplementation.cpp`: `command == (FOLLOW \|\| FOLLOWOTHER)` became `command == FOLLOW \|\| command == FOLLOWOTHER` | `FOLLOW` is 1 and `FOLLOWOTHER` 6, so `(FOLLOW \|\| FOLLOWOTHER)` is `true`, which compares as 1: stock code cleared a pet's formation offset on `FOLLOW` but never on `FOLLOWOTHER`. Still in upstream `unstable`; could be offered upstream |
| [Headless client](../tooling/headless-client.md) | `MMOCoreORB/src/client/` | A separate program |

## Tooling

| Item | Location | Status |
|---|---|---|
| Local test server | `MMOCoreORB/utils/local_test_server/` | ok |
| Lua API reference generator | `MMOCoreORB/utils/lua_api_reference/` | ok |
| Game master tests | `MMOCoreORB/utils/game_master_tests/` | ok |
| engine3 submodule | `MMOCoreORB/utils/engine3` → our fork, branch `magaoidh` | ok (one build fix) |

## Isolation of the C++ hooks

Audited 2026-12-13. The hooks outside `managers/companion/` are guards: each acts only
when a companion is involved (`PlayerObject::isServerControlled()`, or
`CompanionManager::getOwnerOid`) and is otherwise a no-op. `serverControlled` is a
`transient` field, so no saved object changed format; the IDL changes elsewhere add
methods only. C++ and Lua are coupled only by name, and each side checks the other is
there: `PlayerObjectMenuComponent` calls `CompanionPlayerMenu` only when it is
defined, and the screenplay checks each binding (`Companions.binding`) before use.
If the custom scripts fail to load, the server runs without companion radials; if
the C++ is missing, the screenplay makes no datapad entries.

Changes that do reach every player:

| Change | Effect on everyone |
|---|---|
| `ContainerComponent::canAddObject` | A no-trade item cannot move from one character's containers to another's. Players cannot reach another character's containers anyway, so in practice this only stops a GM moving a no-trade item between characters. Not gated on a companion |
| `ChatManagerImplementation.cpp` | Each spoken line of 32 characters or fewer from a player starts a small task that checks for voice orders to that player's companions; it returns at once when there are none |
| `RadialManagerImplementation.cpp` | Every radial request and selection checks whether the item sits in one of the player's companions' inventories (a parent lookup) |
| `LuaSceneObject::getContainerObject` | An index past the end returns nil instead of throwing, for every script |
| `ServerCore.cpp` `runLuaFunction` | An undefined function is reported instead of panicking |
| `SelectCharacterCallback.h` | One console line per character select |
| `CreateTicketMessageCallback.h` | A help ticket is also posted to the agent inbox (nothing happens when agent chat is off or the agent is not polling), and Mantis is skipped when no `MantisHost` is set: stock code dereferences a null Mantis database and crashes |
| `ChatPersistentMessageToServerCallback.h` | Every mail to a name no character has asks AgentChat whether it is the agent's name (a string compare; nothing when agent chat is off) |
| `RESTServer.cpp` `checkAuth` | One more string compare per REST request whose key is not the master key, only when `Core3.RESTServer.AgentChatToken` is set; unset, the check is the stock one |
| `RequestBiographyCommand.h` | Examining a player character also asks the companion manager whether the examiner owns it; one map lookup, then nothing for anyone but the owner |

## Where customisations go

SWGEmu publishes no guide for customising the C++. What upstream does document is
in the code: `bin/scripts/screenplays/screenplays.lua` loads
`../custom_scripts/screenplays/screenplays.lua` last "to allow for overrides", the
object, mobile and loot loaders do the same, and `bin/custom_scripts/README.md`
says the real location is `bin/scripts/custom_scripts` (`bin/custom_scripts` is a
legacy folder). Some managers also read a custom config from
`custom_scripts/managers/` (`FactionManager`, `SchematicMap`). This fork follows
that for Lua. For C++ it follows Core3's own layout: a new manager under
`managers/`, Lua bindings in `DirectorManager` or the `Lua*Object` wrappers,
components registered in `ComponentManager`, and small guards at the points the
engine assumes a client.

## Open follow-ups

- None of the stock-file edits above can move without an engine change. If a second
  feature needs screens in stock conversations, a small C++ hook (a custom
  conversations file loaded before the stock ones) would let both move.

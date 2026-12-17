# Game master

## Why

An agent (the game master in `magaoidh-swg/swg-gamemaster`) runs events, gears
characters and helps players on a server with no human staff online. It needs a
safe, scriptable control surface.

## What

- **Game master screenplay.** One Lua module an agent calls from the console or
  from a script: spawn, move, combat, group, tagged objects in shared memory, an
  event runner that survives reload, and `GameMaster:call` with an instruction
  budget and checked object wrappers.

  `move` takes an optional zone (#118): a player who is online goes to another
  planet with the engine's `switchZone`, as stock screenplays move players; `undo`
  brings them back to the planet they left. A zone that is not loaded on this server
  is refused (`zone_not_loaded`), an NPC is refused a zone change (`players_only`),
  and so is a character that is offline or link dead (`player_not_online`). Without
  a zone, or with the character's own, the move stays on the planet with `teleport`
  and its reply is unchanged.

  A despawn (`despawn`, `sweep`, `spawn action=clear`) first takes an AI out of its
  fights with Core3's `forcePeace`, so whoever it was fighting leaves combat and can
  log out (#126).

  The module was called `DungeonMaster` until #112. `DungeonMaster` stays an alias
  of the same table for one release, so a driver that still calls
  `runLuaFunction DungeonMaster:...` keeps working. Names that are data or protocol
  keep their `dm` form: the C++ bindings (`dmKill`, `dmObjectKinds`, ...), the
  shared-memory keys (`dm:tags`, ...), the `dm_tag` object slot and the `DM ` prefix
  of each result line.
- **Item stat setters.** Lua can set and read:
  - weapons: damage, speed, wound chance, costs, ranges, slicing, damage over time;
  - armour: resists, effectiveness, encumbrance, slicing;
  - pharmaceuticals: power, charges, range, area, skill required;
  - lightsabers: blade colour and crystal damage;
  - any item: crafter name and id, skill mods on wearables, child objects.

  Used to issue gear with exact stats.
- **Group join without an invite.** `forceGroupJoin(pLeader, pMember)` and
  `forceGroupLeave(pMember)` put a player in another player's group, or take them
  out, with no invite window.
- **Fixed weather.** `WeatherManager::setFixedWeather` holds a planet's weather at
  one value (0 clear to 4 worst) with no automatic changes.
- **Game master eval (swg-gamemaster #22).** `GameMaster:eval:<id>:<options>` runs the
  Lua snippet in `/tmp/gm-eval/<id>.lua` in the module's sandbox and writes the
  return values, as JSON, to `<id>.json`, so the agent gets real results instead of
  log lines. Pointers come back as object descriptions. Modes: `mode=read` refuses
  every state-changing method and global; `dangerous=1` adds `os` and `io`;
  `destructive=1` allows database deletes. `protect=A,B` names characters that can
  only be read unless `allow_protected=1`. An instruction budget stops runaway
  loops. Helpers in the snippet: `inspect(target, depth)`, `find(target)`,
  `datatable(path, first, count)` (client datatables, through the C++ binding
  `dmReadDataTable`) and `str("@file:key")`.
- **Server events to the agent (swg-gamemaster #24).** `custom_scripts/screenplays/gm_events/`
  posts logins, logouts, badges, deaths, city landings and a "dm turn" every two
  hours while someone is online, and `CreateTicketMessageCallback` posts help
  tickets, as AgentChat messages from `Server` (`dmAgentEvent`, AgentChat
  `postEvent`). Each player carries one badge and one death observer however many
  times it logs in (#125): a login drops the screenplay's own observers before
  creating them again. Nothing is queued while the agent is not polling. Which events start
  an agent's turn depends on the inbox's reader; see [agent-chat.md](agent-chat.md).
- **Agent overrides (swg-gamemaster #23).** After a manager's stock config and the fork's profile,
  `ServerRates::runCustomManagerConfig` also runs
  `custom_scripts/agent/managers/<file>`, the agent's own lasting overrides on its
  volume.

## How

| Part | File |
|---|---|
| The module, and its full reference | `MMOCoreORB/bin/scripts/custom_scripts/screenplays/game_master/` (`game_master.lua`, `README.md`) |
| Tests | `MMOCoreORB/utils/game_master_tests/test_game_master.lua`, `test_gm_events.lua` (`lua5.3 <file>`) |
| Bindings (C++, no Lua equivalent) | `MMOCoreORB/src/server/zone/managers/director/GameMasterBindings.cpp`, `DirectorManager.cpp`/`.h` |
| Item stat setters (C++) | `objects/tangible/**/Lua*Object.*` and the matching `.idl` getters and setters |
| Fixed weather (C++) | `managers/weather/WeatherManager.idl`, `WeatherManagerImplementation.cpp` |
| Eval (Lua) | `game_master.lua`, section "Game master eval" |
| Datatable reads and events (C++) | `dmReadDataTable`, `dmAgentEvent` in `GameMasterBindings.cpp`; `AgentChat::postEvent`; `CreateTicketMessageCallback.h` |
| Server events (Lua) | `MMOCoreORB/bin/scripts/custom_scripts/screenplays/gm_events/gm_events.lua` |
| Agent overrides | `ServerRates::runCustomManagerConfig` in `server/zone/managers/ServerRates.h` |

The module loads from `custom_scripts/screenplays/screenplays.lua`. The deployed
image replaces that file and must keep the include line. The agent that calls it
is in `magaoidh-swg/swg-gamemaster`.

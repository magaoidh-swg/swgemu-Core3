# Dungeon master

## Why

An agent (the dungeon master in `magaoidh-swg/openclaw-swg`) runs events, gears
characters and helps players on a server with no human staff online. It needs a
safe, scriptable control surface.

## What

- **Dungeon master screenplay.** One Lua module an agent calls from the console or
  from a script: spawn, move, combat, group, tagged objects in shared memory, an
  event runner that survives reload, and `DungeonMaster:call` with an instruction
  budget and checked object wrappers.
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

## How

| Part | File |
|---|---|
| The module, and its full reference | `MMOCoreORB/bin/scripts/custom_scripts/screenplays/dungeon_master/` (`dungeon_master.lua`, `README.md`) |
| Tests | `MMOCoreORB/utils/dungeon_master_tests/test_dungeon_master.lua` |
| Bindings (C++, no Lua equivalent) | `MMOCoreORB/src/server/zone/managers/director/DungeonMasterBindings.cpp`, `DirectorManager.cpp`/`.h` |
| Item stat setters (C++) | `objects/tangible/**/Lua*Object.*` and the matching `.idl` getters and setters |
| Fixed weather (C++) | `managers/weather/WeatherManager.idl`, `WeatherManagerImplementation.cpp` |

The module loads from `custom_scripts/screenplays/screenplays.lua`. The deployed
image replaces that file and must keep the include line. The agent that calls it
is in `magaoidh-swg/openclaw-swg`.

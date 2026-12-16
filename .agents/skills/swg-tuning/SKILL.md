---
name: swg-tuning
description: Where this magaoidh-swg Core3 fork tunes the game, on top of the shared core3-tuning skill - Core3.Rates (ServerRates) for loot credits, missions, crafting, resources, respawns, upkeep and training, LootFlatChances, manager overrides through runCustomManagerConfig, the game master agent overrides, the Jedi village phase, and which stock knobs have no effect. Use before changing how the game plays on this server, or when asked what can be tuned, after core3-tuning.
---

# Tuning the game (this fork)

Where stock Core3 keeps each rate, how manager Lua globals and `Core3.*` keys are read, how loot
rolls really work, and the `config-local.lua` trap are in the shared skill **`core3-tuning`**
(plugin `core3` of [magaoidh-swg/swg-server-skills](https://github.com/magaoidh-swg/swg-server-skills),
enabled for this repository in `.claude/settings.json`). Read it first.

The current values on this server and every key: `docs/systems/server-rates.md`. What follows is
what this fork adds on top of stock Core3.

## What the fork adds

1. **`Core3.Rates.<key>`** (fork, C++): read with `ServerRates::get("<key>", stock)`
   (`server/zone/managers/ServerRates.h`). The default at every call site is the stock value.
   Set in the deployment's `config-local.lua` block. To add one: one line at the single place
   the value is used, the stock value as default, a row in the rates doc.
2. **Manager overrides from `custom_scripts`.** `ServerRates::runCustomManagerConfig` runs
   `custom_scripts/managers/<same path>` after the stock manager file. Wired for player, loot,
   resource, mission, player_creation, planet and frs; stock Core3 itself does faction. A
   manager not in that list needs the one-line hook first. FactionManager runs the custom file
   in a fresh Lua state: `dofile` the stock file, then adjust.
3. **The game master's lasting overrides** go after that, in
   `custom_scripts/agent/managers/<same path>` on the agent's volume (the agent's override
   tool), and its `Core3.*` lines in `custom_scripts/agent/config/config-gm.lua`, which the
   image's entrypoint appends to `config-local.lua` after checking it runs on an empty `Core3`
   table.

## Where the fork's settings live

| Area | Setting | Kind | Notes |
|---|---|---|---|
| XP | `globalExpMultiplier` (player_manager) | Lua | The deployment rewrites it (env `SWGPRECU_XP_MULTIPLIER`). Screenplay and vendor XP skip it |
| Loot tiers | `LootFlatChances` | Rate | With it on, the level-based chance is 0, so each tier's odds are 1 in (N+1). Legendary rolls first, exceptional on the rest, yellow per stat roll on non-exceptional items. If yellow fails, `baseChance` decides between a normal roll and **no stat roll** (set it to 0) |
| Skill mods on loot | `skillModChance`, `levelChance` (loot_manager) | Lua | `levelChance` 0 gives exactly one mod and fewer DoTs: keep 100 |
| Loot credits | `LootCredits` | Rate | Formula hardcoded in `calculateLootCredits` |
| Mission pay, faction | `MissionCredits`, `MissionFactionPoints` | Rate | Every type's formula is C++; the destroy factor is also Lua. Player bounties are player-funded |
| Faction per kill | `adjustFactor` (faction_manager) | Lua | Loss on kill is 2x gain, so it scales too |
| Theme park credits | `ThemeParkLogic:giveCredits` | Screenplay wrapper | `custom_scripts/screenplays/server_profile/` |
| Training cost | `TrainingCost` | Rate | `Skill::getMoneyRequired`, so the Lua trainer flow follows |
| Crafting | `CraftingResourceQuantity`, `CraftingTime`, `FactoryTime`, `CraftingLuckBonus` | Rate | Quantity applies to resource slots (type 0) when schematics load; existing manufacture schematics keep old quantities. The luck roll is 0 to 100, above 95 amazing |
| Resources | `ResourceQualityFloor`, `SamplingAmount`, `HarvesterOutput` | Rate | `maxSpawnQuantity` (resource_manager) is read (`ResourceManagerImplementation.cpp:112`) into `ResourceSpawner::maxSpawnAmount`, which nothing uses: changing it has no effect |
| Respawns | `LairRespawnTime`, `NpcRespawnTime` | Rate | Lair constants are in `LairObserver.idl`; static respawn per `spawnMobile` call |
| Upkeep | `VehicleRepairCost`, `DeathDecayInsured/Uninsured`, `BattleFatigueChance`, `ClonePenalty`, `DigestionInterval` | Rate | Prefer slowing a timer to raising a cap the client displays (food capacity) |
| Jedi village | `VillageJediManagerTownship.VILLAGE_PHASE_DURATION` | Screenplay | Set in `server_profile`. One village quest per player per phase, so the phase length paces Force Sensitive. An existing scheduled change keeps its old time at startup (`setCurrentPhaseInit` returns early): reschedule it. Glow badges: `intro/glowing.lua`; waits: `intro/fs_intro.lua`. Progression type: `jedi_manager.lua` (already the village) |
| FRS | `managers/jedi/frs_manager.lua` | Lua | Intervals are in days |
| Features | `Core3.AccountManager.HolocronTicketsEnabled` | Config | Help tickets go to the game master agent; Mantis only when `MantisHost` is set. The other switches this server turns on are in `docs/systems/server-rates.md` |
| `features.lua` | `bin/conf/features.lua` | none | `Features::loadFeatures` runs it (`src/server/features/Features.cpp:16`), but nothing calls `loadFeatures` (`ServerCore` never creates its `features`): editing it has no effect |

## Traps

- Test a `config-extra.lua` or deployment block on the local test server and grep the log for
  `failed to parse` (skill `swg-build-test`).
- Measure before claiming: generate loot from the console (`createLoot` into a test
  character's inventory, count "(Legendary)" and "(Exceptional)" suffixes), read
  `LuaSkill:getMoneyRequired`, and so on, on the local test server with the QA account.

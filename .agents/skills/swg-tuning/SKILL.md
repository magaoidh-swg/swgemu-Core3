---
name: swg-tuning
description: Where every gameplay rate and feature switch lives in Core3 for the magaoidh-swg server, and how to change one - XP, loot odds and credits, crafting and resources, missions and factions, spawns and respawns, upkeep (decay, battle fatigue, cloning, food), the Jedi village and FRS, and the Core3 feature toggles. Use before changing how the game plays, or when asked what can be tuned.
---

# Tuning the game

The current values and every key: `docs/systems/server-rates.md`. This skill is the
map behind it: which kind of setting each thing is, and the traps.

## Three kinds of setting

1. **`Core3.Rates.<key>`** (fork, C++): read with `ServerRates::get("<key>", stock)`
   (`server/zone/managers/ServerRates.h`). The default at every call site is the stock
   value. Set in the deployment's `config-local.lua` block. To add one: one line at
   the single place the value is used, the stock value as default, a row in the
   rates doc.
2. **Manager Lua globals**: `bin/scripts/managers/*.lua`, read once when the
   manager loads. Override in `custom_scripts/managers/<same path>` (loaded after the
   stock file by `ServerRates::runCustomManagerConfig`; wired for player, loot,
   resource, mission, player_creation, planet, frs; Core3 itself does faction). A
   manager not in that list needs the one-line hook first. FactionManager runs the
   custom file in a fresh Lua state: `dofile` the stock file, then adjust.
   The game master's lasting overrides go after that, in
   `custom_scripts/agent/managers/<same path>` on the agent's volume (swg-dm
   `swg_override`), and its `Core3.*` lines in `custom_scripts/agent/config/config-gm.lua`,
   which the image's entrypoint appends to `config-local.lua` after checking it runs on
   an empty `Core3` table.3. **`Core3.*` config keys** (`bin/conf/config.lua` + the deployment's
   `config-local.lua`): feature switches and a few limits. Read once and cached by
   many getters: restart to apply.

## Where things live

| Area | Setting | Kind | Notes |
|---|---|---|---|
| XP | `globalExpMultiplier`, `groupExpMultiplier` (player_manager) | Lua | Deployment rewrites `globalExpMultiplier` (env `SWGPRECU_XP_MULTIPLIER`). Screenplay and vendor XP skip it |
| Buffs | `performanceBuff/medicalBuff`, `*Duration` (player_manager) | Lua | |
| Datapad storage | `baseStored*` (player_manager) | Lua | |
| Loot tiers | `legendaryChance`, `exceptionalChance`, `yellowChance`, `baseChance` (loot_manager) | Lua + `LootFlatChances` | **Not "1 in N"**: the roll is `random(N) <= chance`, chance from creature level × `levelChance`. With `LootFlatChances` on, chance is 0, so the odds are 1 in (N+1). Legendary rolls first, exceptional on the rest, yellow per stat roll on non-exceptional items; if yellow fails, `baseChance` decides between a normal roll and **no stat roll** (set it to 0) |
| Skill mods on loot | `skillModChance` | Lua | `random(N) <= rank × tier modifier × levelChance`; the margin picks 1 to 3 mods. Small N: nearly always. `levelChance` 0 gives exactly one mod and fewer DoTs: keep 100 |
| Loot credits | `LootCredits` | Rate | Formula hardcoded in `calculateLootCredits`. Drop chance per corpse is per creature template (`lootChance` out of 10,000,000); no global |
| Junk value | `junkValueModifier` | Lua | |
| Mission pay, faction | `MissionCredits`, `MissionFactionPoints` | Rate | Every type's formula is C++; the destroy factor is also Lua. Player bounties are player-funded |
| Faction per kill | `adjustFactor` in factionList | Lua (faction) | Loss on kill is 2× gain, so it scales too |
| Theme park credits | `ThemeParkLogic:giveCredits` | Screenplay wrapper | |
| Training cost | `TrainingCost` | Rate | `Skill::getMoneyRequired`, so the Lua trainer flow follows |
| Starting credits | `startingCash/startingBank` (player_creation_manager) | Lua | New characters only |
| Crafting | `CraftingResourceQuantity`, `CraftingTime`, `FactoryTime`, `CraftingLuckBonus` | Rate | Quantity applies to resource slots (type 0) when schematics load; existing manufacture schematics keep old quantities. Luck roll is 0 to 100, above 95 amazing |
| Resources | `averageShiftTime`, `randompoolsize`, `aveduration` (resource_manager); `ResourceQualityFloor`, `SamplingAmount`, `HarvesterOutput` | Lua + Rate | `spawnThrottling` 90 and `lowerGateOverride` 1000 are already the most generous; `maxSpawnQuantity` is never read. Quality changes affect new spawns only |
| Spawns | `Core3.Regions.minimumLairSpawnInterval`, `spawnCheckRange`; region caps in `managers/planet/*_regions.lua` | Config / Lua | Nothing scales by player count; wild spawning happens as players move |
| Respawns | `LairRespawnTime`, `NpcRespawnTime` | Rate | Lair constants are in `LairObserver.idl`; static respawn per `spawnMobile` call |
| Upkeep | `VehicleRepairCost`, `DeathDecayInsured/Uninsured`, `BattleFatigueChance`, `ClonePenalty`, `DigestionInterval` | Rate | Prefer slowing a timer to raising a cap the client displays (food capacity) |
| Travel | `shuttleportAwayTime`, `starportAwayTime` (planet_manager) | Lua | Fares are in the client datatable |
| Jedi village | `VillageJediManagerTownship.VILLAGE_PHASE_DURATION` | Screenplay | One village quest per player per phase, so the phase length paces Force Sensitive. An existing scheduled change keeps its old time at startup (`setCurrentPhaseInit` returns early): reschedule it. Glow badges: `intro/glowing.lua`; waits: `intro/fs_intro.lua`. Progression type: `jedi_manager.lua` (already the village) |
| FRS | `managers/jedi/frs_manager.lua` | Lua | Intervals in days |
| Features | `Core3.JTL.JTLEnabled` (space quest NPCs), `PlayerManager.AdvancedWaypoints/GalaxyWideGrouping/WipeFillingOnClone`, `StructureManager.EnhancedFurnitureRotate`, `PlayerObject.AlwaysSafeLogout`, `AccountManager.HolocronTicketsEnabled` (help tickets to the GM agent; Mantis only when `MantisHost` is set), `PlayerCreationManager.EnableTutorial`, `SameAccountTipsAreFree` | Config | `features.lua` is read by nothing. Keep off: `PvpMode`, debug/verbose, `Tweaks.StructureObject.DestoryOrphans` (deletes civic structures), `AuctionManager.Startup.ExpireInvalid` (deletes auctions) |

## Traps

- **`config-local.lua` must parse on its own.** One error drops the whole file
  (`ConfigManager failed to parse conf/config-local.lua`) and the server runs on
  defaults. Create every table you index (`Core3.X = Core3.X or {}`); test with
  `lua5.3 -e 'Core3 = {}' <file>`.
- A rate is read at its call site; a Lua global when its manager loads. Both need a
  restart (or the manager reload, where one exists).
- Measure before claiming: generate loot from the console (`createLoot` into an
  inventory, count "(Legendary)" and "(Exceptional)" suffixes), read
  `LuaSkill:getMoneyRequired`, and so on (skill `swg-build-test`).

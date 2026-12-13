# Server rates and profile

Issue: #99.

## Why

The server has 1 to 5 players, who play casually: a weekend hour, sometimes a long
session, days away in between. They should see every system (theme parks,
crafting, the Jedi village, space) without grinding or waiting weeks, and get a
strong result on the first attempt. Upkeep systems (decay, battle fatigue,
cloning) stay, but at a minor level.

## What

Two halves, both off unless the server turns them on:

- **Rates in C++**: `Core3.Rates.*` config keys. Each call site passes the stock
  value as its default, so a server that sets nothing behaves exactly as upstream.
- **Lua manager settings**: files in `bin/scripts/custom_scripts/managers/`, loaded
  after the stock manager configs, and one screenplay. These ship in this fork and
  are always active here.

Our deployment turns the `Core3.Rates` half on with `SWGPRECU_SERVER_PROFILE=hyper`
(the default in `pjmagee/unraid`, `stacks/swgprecu`); `stock` leaves it out.

### `Core3.Rates.*`

| Key | Stock | Hyper | Effect | Code |
|---|---|---|---|---|
| `MissionCredits` | 1 | 5 | Pay for every terminal mission type, set when the mission is generated (the terminal shows it) | `MissionManagerImplementation.cpp`, the six `cityBonus` lines |
| `MissionFactionPoints` | 1 | 5 | Faction points from missions | `MissionObjectiveImplementation::awardFactionPoints` |
| `LootCredits` | 1 | 10 | Credits on NPC corpses | `LootManagerImplementation::calculateLootCredits` |
| `LootFlatChances` | 0 | 1 | Loot tiers ignore creature level: each roll is exactly 1 in (chance + 1) | `LootManagerImplementation`, the legendary/exceptional and yellow rolls |
| `CraftingResourceQuantity` | 1 | 0.1 | Resources per resource slot (never below 1). Component slots are unchanged | `DraftSchematicObjectTemplate::readObject` |
| `CraftingTime` | 1 | 0 | Prototype timer (complexity × 2 s), minimum 1 s | `CraftingSessionImplementation` |
| `FactoryTime` | 1 | 0.04 | Factory time per item (complexity × 8 s), minimum 1 s | `FactoryObjectImplementation` |
| `CraftingLuckBonus` | 0 | 40 | Added to the experimentation and assembly luck roll (0 to 100; above 95 is "amazing") | `CraftingManagerImplementation`, `SharedLabratory` |
| `ResourceQualityFloor` | 0 | 0.7 | New resource spawns roll each stat in the top 30% of its range | `ResourceSpawner::randomizeValue` |
| `SamplingAmount` | 1 | 15 | Survey sample size | `ResourceSpawner` (`samplingMultiplier`) |
| `HarvesterOutput` | 1 | 5 | Harvester output; the hopper still caps it | `InstallationObjectImplementation` |
| `LairRespawnTime` | 1 | 0.25 | Respawn of creatures at a standing lair (stock 2 to 4 min), minimum 5 s | `LairObserverImplementation` |
| `NpcRespawnTime` | 1 | 0.5 | Respawn of static and theme park NPCs | `AiAgentImplementation::notifyDespawn` |
| `VehicleRepairCost` | 1 | 0.25 | Vehicle repair cost | `VehicleObjectImplementation::calculateRepairCost` |
| `DeathDecayInsured` | 0.01 | 0.01 | Share of max condition an insured item loses on death | `PlayerManagerImplementation` |
| `DeathDecayUninsured` | 0.05 | 0.02 | The same for an uninsured item | `PlayerManagerImplementation` |
| `BattleFatigueChance` | 1 | 0.5 | Share of wounds that also add battle fatigue | `CreatureObjectImplementation::addWounds` |
| `ClonePenalty` | 1 | 0.25 | Wounds and battle fatigue when cloning away from your bound facility (stock 100) | `PlayerManagerImplementation` |
| `DigestionInterval` | 1 | 3 | Food and drink fill drops this many times slower | `PlayerObjectImplementation` |
| `TrainingCost` | 1 | 0 | Trainer fees, everywhere (`Skill::getMoneyRequired`) | `Skill.h` |

### Other config the profile sets

| Key | Stock | Hyper | Effect |
|---|---|---|---|
| `Core3.Regions.minimumLairSpawnInterval` | 5000 | 2000 | Shortest gap (ms) between wild lair spawns in one area |
| `Core3.Regions.spawnCheckRange` | 64 | 48 | Clear space a lair needs, in metres |
| `Core3.JTL.JTLEnabled` | false | true | The Jump to Lightspeed quest NPCs talk (space zones were already on) |
| `Core3.PlayerManager.AdvancedWaypoints` | false | true | `/waypoint <name>` and `/waypoint <zone> X Z Y` |
| `Core3.PlayerManager.GalaxyWideGrouping` | false | true | Invite to a group from anywhere |
| `Core3.PlayerManager.WipeFillingOnClone` | false | true | Food and drink fill reset on cloning |
| `Core3.StructureManager.EnhancedFurnitureRotate` | false | true | More furniture rotation options |
| `Core3.PlayerObject.AlwaysSafeLogout` | false | true | Instant safe logout anywhere |
| `Core3.AccountManager.HolocronTicketsEnabled` | false | true | The client's in-game help ticket form. Stock Core3 writes a ticket into a Mantis bug tracker; with no `MantisHost` that crashed the server, so the fork skips Mantis when there is none. Every ticket goes to the game master agent as `event ticket: <name> filed a help ticket: <text>` (agent chat must be on) |
| `Core3.PlayerCreationManager.EnableTutorial` | false | true | Honours the tutorial choice at character creation |
| `Core3.SameAccountTipsAreFree` | false | true | No tip fee between your own characters |

The deployment also sets `globalExpMultiplier` 10 (`SWGPRECU_XP_MULTIPLIER`) and 16
zone processing threads (`SWGPRECU_ZONE_THREADS`).

### `custom_scripts/managers/` (always on in this fork)

| File | Settings |
|---|---|
| `player_manager.lua` | group XP bonus 2.0 (stock 1.2); entertainer and doctor buffs +25% and 4 h (stock 2 h); datapad: creature pets 4, vehicles 5 |
| `loot_manager.lua` | legendary 7, exceptional 3, yellow 2 (with `LootFlatChances`: 1 in 8, about 1 in 5, 1 in 3), baseChance 0, skillModChance 10 (a skill mod on almost every item, 2 to 3 on exceptional and legendary), junk value 20 (stock 5) |
| `resource_manager.lua` | spawner shift every 30 min (stock 2 h), 50 random resource types at once (stock 27) |
| `player_creation_manager.lua` | starting credits 100,000 cash and 1,000,000 bank |
| `planet/planet_manager.lua` | shuttle wait 30 s at shuttleports, 15 s at starports (stock 300 / 60) |
| `faction_manager.lua` | faction points per kill × 5 (loads the stock list and scales `adjustFactor`) |

### `custom_scripts/screenplays/server_profile/` (always on)

- Jedi village phase 3 days instead of 3 weeks. The village is otherwise stock (badges
  to glow, the old man's visits, one quest per phase). A phase change already
  scheduled with the old length is brought forward once at start.
- Theme park credit rewards × 5 (wraps `ThemeParkLogic:giveCredits`).
- City landing (stock GCW event: the planet's controlling faction lands, Darth
  Vader or Leia Organa walks through the city and speaks): rolled at 50% every hour
  (stock 15% every 6 hours). Start one on demand, for the dungeon master or an
  admin: `runLuaFunction ServerProfile:cityLanding` (random city) or
  `ServerProfile:cityLanding:<n>` with 1 Coronet, 2 Bela Vistal, 3 Theed, 4 Moenia,
  5 Bestine, 6 Anchorhead. It plays only with a player within 150 m of the landing
  spot, so start it where the player is. Anchorhead and Moenia always get the Rebel
  landing (Leia), Bestine the Imperial one (Vader); the others follow the planet's
  controlling faction.

Not changed: FRS intervals, the village badge requirement, PvP mode, debug and
verbose flags, `Tweaks.StructureObject.DestoryOrphans`, `AuctionManager.Startup.ExpireInvalid`.

## How

- `server/zone/managers/ServerRates.h`: `ServerRates::get("<key>", stock)` reads
  `Core3.Rates.<key>`. `ServerRates::runCustomManagerConfig(lua, "<file>")` runs
  `scripts/custom_scripts/managers/<file>` after a manager's stock config, when it
  exists, so its globals override the stock ones. Wired into the player, loot,
  resource, mission, player creation, planet and FRS managers. Core3's
  `FactionManager` already loads `custom_scripts/managers/faction_manager.lua` (in
  its own Lua state, hence the `dofile`).
- A changed value applies at the next server start. Resource quality and quantity
  changes affect new spawns and schematics read after the start.
- To change one value: edit the `Core3.Rates` block written by the deployment's
  entrypoint, or the `custom_scripts/managers/` file, and restart.

## Testing

On the local test server, put the profile's config block in
`~/swg-test/config-extra.lua` (`run.sh` appends it to `config-local.lua`). Check
that it parses on an empty table first: `lua5.3 -e 'Core3 = {}' config-extra.lua`.
A parse error in `config-local.lua` drops the whole file.

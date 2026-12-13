-- Server profile (#99): hyper progression for a 1-5 player server.
-- Loaded after scripts/managers/loot_manager.lua (ServerRates::runCustomManagerConfig),
-- so only the globals set here change. Docs: docs/systems/server-rates.md.
-- globalExpMultiplier and onlineCharactersPerAccount stay with the deployment.

-- Quality tiers. With Core3.Rates.LootFlatChances on, each roll is exactly
-- 1 in (value + 1) at any creature level: legendary 1 in 8, exceptional
-- 1 in 4 of the rest (about 1 in 5 overall), yellow 1 in 3 of the rest.
legendaryChance = 7
exceptionalChance = 3
yellowChance = 2
-- When yellow fails, always a normal stat roll (never a stat-less item).
baseChance = 0

-- Skill mods: rolled against rank x tier modifier x levelChance (100), so a
-- small value means almost always; exceptional and legendary items get 2-3.
skillModChance = 10

-- Junk dealer value (stock 5).
junkValueModifier = 20

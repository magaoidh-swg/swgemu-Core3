-- Server profile (#99): hyper progression for a 1-5 player server.
-- Loaded after scripts/managers/player_manager.lua (ServerRates::runCustomManagerConfig),
-- so only the globals set here change. Docs: docs/systems/server-rates.md.
-- globalExpMultiplier and onlineCharactersPerAccount stay with the deployment.

-- Group XP bonus, on top of globalExpMultiplier (stock 1.2).
groupExpMultiplier = 2.0

-- Entertainer and doctor buffs: +25% strength, 4 hours (stock 1100 / 2200, 2 h).
performanceBuff = 1375
medicalBuff = 2750
performanceDuration = 14400 -- seconds
medicalDuration = 14400 -- seconds

-- Datapad storage (stock: creature pets 2, vehicles 3).
baseStoredCreaturePets = 4
baseStoredVehicles = 5

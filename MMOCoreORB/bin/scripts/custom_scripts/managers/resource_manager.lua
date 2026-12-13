-- Server profile (#99): hyper progression for a 1-5 player server.
-- Loaded after scripts/managers/resource_manager.lua (ServerRates::runCustomManagerConfig),
-- so only the globals set here change. Docs: docs/systems/server-rates.md.
-- globalExpMultiplier and onlineCharactersPerAccount stay with the deployment.

-- Spawner shift every 30 minutes (stock 2 hours); each spawn still lives for
-- days (aveduration is unchanged).
averageShiftTime = 1800000

-- Random resource types spawned at once (stock 27).
randompoolsize = 50

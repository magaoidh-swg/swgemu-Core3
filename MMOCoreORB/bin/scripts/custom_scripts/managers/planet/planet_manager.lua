-- Server profile (#99): hyper progression for a 1-5 player server.
-- Loaded after scripts/managers/planet/planet_manager.lua (ServerRates::runCustomManagerConfig),
-- so only the globals set here change. Docs: docs/systems/server-rates.md.
-- globalExpMultiplier and onlineCharactersPerAccount stay with the deployment.

-- Shuttle wait between landings, in seconds (stock 300 shuttleport, 60 starport).
shuttleportAwayTime = 30
starportAwayTime = 15

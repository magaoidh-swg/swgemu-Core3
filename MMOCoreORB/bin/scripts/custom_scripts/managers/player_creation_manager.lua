-- Server profile (#99): hyper progression for a 1-5 player server.
-- Loaded after scripts/managers/player_creation_manager.lua (ServerRates::runCustomManagerConfig),
-- so only the globals set here change. Docs: docs/systems/server-rates.md.
-- globalExpMultiplier and onlineCharactersPerAccount stay with the deployment.

-- Starting credits for new characters (stock 100 cash, 1000 bank).
startingCash = 100000
startingBank = 1000000

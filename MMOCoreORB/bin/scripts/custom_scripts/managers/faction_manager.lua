-- Server profile (#99): hyper progression for a 1-5 player server.
-- Core3's FactionManager loads this after scripts/managers/faction_manager.lua.
-- It runs in its own Lua state, so it loads the stock list and scales every
-- faction's adjustFactor (column 5): faction points per kill x5.
-- Docs: docs/systems/server-rates.md.

dofile("scripts/managers/faction_manager.lua")

local KILL_FACTION_MULTIPLIER = 5

for _, faction in ipairs(factionList) do
	faction[5] = faction[5] * KILL_FACTION_MULTIPLIER
end

-- Fork screenplays. includeFile is rooted at scripts/screenplays/.
-- A deployed image may replace this file; it must then keep these lines.

-- Companions: a player's other characters, spawned and driven by the server.
includeFile("companions/companions.lua")

-- Dungeon master: the control module for an operator or agent.
includeFile("../custom_scripts/screenplays/dungeon_master/dungeon_master.lua")

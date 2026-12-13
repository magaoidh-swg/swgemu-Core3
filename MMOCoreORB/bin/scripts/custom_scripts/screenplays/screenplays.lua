-- Fork screenplays. includeFile is rooted at scripts/screenplays/.
-- A deployed image may replace this file; it must then keep these lines.

-- Companions: a player's other characters, spawned and driven by the server.
includeFile("../custom_scripts/screenplays/companions/companions.lua")
includeFile("../custom_scripts/screenplays/companions/companion_trainer.lua")

-- Portable trainer droid: a datapad entry that calls a trainer for every profession.
includeFile("../custom_scripts/screenplays/portable_trainer/portable_trainer.lua")

-- Dungeon master: the control module for an operator or agent.
includeFile("../custom_scripts/screenplays/dungeon_master/dungeon_master.lua")

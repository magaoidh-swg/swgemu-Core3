-- Server profile
--
-- Why:  a 1-5 player server, played casually: the journey through every
--       system, without waiting weeks or grinding.
-- What: the Jedi village phase lasts 3 days instead of 3 weeks (the village
--       itself is unchanged); theme park credit rewards are multiplied; the
--       city landing (Darth Vader or Leia) comes more often and can be
--       started on demand.
-- How:  wraps and retunes stock screenplays after they load (custom_scripts
--       loads last). The other rates are Core3.Rates.* keys and the
--       custom_scripts/managers/ profile. Docs: docs/systems/server-rates.md.

ServerProfile = ScreenPlay:new {
	VILLAGE_PHASE_DURATION = 3 * 24 * 60 * 60 * 1000, -- 3 days (stock 3 weeks)
	THEME_PARK_CREDIT_MULTIPLIER = 5,
	-- City landing (Darth Vader or Leia Organa lands and gives a speech):
	-- chance per roll and time between rolls (stock 15% every 6 hours).
	CITY_LANDING_CHANCE = 50,
	CITY_LANDING_ROLL_MS = 60 * 60 * 1000,
}

-- City landing, the stock GCW event (screenplays/gcw/city_control_landing.lua):
-- the planet's controlling faction lands at one of six cities (1 Coronet,
-- 2 Bela Vistal, 3 Theed, 4 Moenia, 5 Bestine, 6 Anchorhead) and walks through
-- it. Rolled more often here; the dungeon master or an admin can start one with
--   runLuaFunction ServerProfile:cityLanding        (a random city)
--   runLuaFunction ServerProfile:cityLanding:3      (Theed)
-- The stock function needs a number; console arguments arrive as strings.
-- A landing plays only if a player is within 150 m of the landing spot (else
-- the shuttle is removed at once): start it at the city the player is in.
-- Anchorhead and Moenia always get the Rebel landing (Leia), Bestine always
-- the Imperial one (Vader); the others follow the planet's controlling faction.
if (CityControlLanding ~= nil) then
	function CityControlLanding:chanceToSpawn()
		if (getRandomNumber(100) <= ServerProfile.CITY_LANDING_CHANCE) then
			createEvent(5 * 60 * 1000, "CityControlLanding", "spawnCityLanding", "0", "false")
		else
			createEvent(ServerProfile.CITY_LANDING_ROLL_MS, "CityControlLanding", "chanceToSpawn", "", "")
		end
	end
end

function ServerProfile:cityLanding(city)
	if (CityControlLanding == nil) then
		return "not_available"
	end

	local cityNumber = tonumber(city)

	if (cityNumber ~= nil and (cityNumber < 1 or cityNumber > #CityControlLanding.locations)) then
		cityNumber = nil
	end

	-- "true": a manual landing, which does not reschedule the automatic rolls.
	CityControlLanding:spawnCityLanding(cityNumber, "true")

	return "ok"
end

-- The village reads its phase length from this field when it schedules the
-- next change.
if (VillageJediManagerTownship ~= nil) then
	VillageJediManagerTownship.VILLAGE_PHASE_DURATION = ServerProfile.VILLAGE_PHASE_DURATION
end

-- Theme park credit rewards all go through ThemeParkLogic:giveCredits.
function ServerProfile.installThemeParkCredits()
	if (ThemeParkLogic == nil or ThemeParkLogic._serverProfileWrapped) then
		return
	end

	local stockGiveCredits = ThemeParkLogic.giveCredits

	function ThemeParkLogic:giveCredits(pConversingPlayer, amount)
		return stockGiveCredits(self, pConversingPlayer, math.floor(amount * ServerProfile.THEME_PARK_CREDIT_MULTIPLIER))
	end

	ThemeParkLogic._serverProfileWrapped = true
end

ServerProfile.installThemeParkCredits()

-- A server that already had a phase change scheduled with the old length keeps
-- it (setCurrentPhaseInit returns early). Bring it forward to the last change
-- plus the new length, once, at start.
function ServerProfile:start()
	if (VillageJediManagerTownship == nil or not hasServerEvent("VillagePhaseChange")) then
		return
	end

	local eventID = getServerEventID("VillagePhaseChange")
	local timeLeft = eventID ~= nil and getServerEventTimeLeft(eventID) or nil

	if (timeLeft == nil or timeLeft < 0) then
		return
	end

	local wanted = (VillageJediManagerTownship.getNextPhaseChangeTime(false) - os.time()) * 1000

	if (timeLeft > wanted) then
		rescheduleServerEvent("VillagePhaseChange", math.max(60 * 1000, wanted))
		printf("ServerProfile: village phase change brought forward to " .. math.floor(math.max(60 * 1000, wanted) / 1000) .. " s from now\n")
	end
end

registerScreenPlay("ServerProfile", true)

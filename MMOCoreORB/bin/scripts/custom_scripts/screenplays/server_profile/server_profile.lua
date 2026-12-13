-- Server profile
--
-- Why:  a 1-5 player server, played casually: the journey through every
--       system, without waiting weeks or grinding.
-- What: the Jedi village phase lasts 3 days instead of 3 weeks (the village
--       itself is unchanged); theme park credit rewards are multiplied.
-- How:  wraps and retunes stock screenplays after they load (custom_scripts
--       loads last). The other rates are Core3.Rates.* keys and the
--       custom_scripts/managers/ profile. Docs: docs/systems/server-rates.md.

ServerProfile = ScreenPlay:new {
	VILLAGE_PHASE_DURATION = 3 * 24 * 60 * 60 * 1000, -- 3 days (stock 3 weeks)
	THEME_PARK_CREDIT_MULTIPLIER = 5,
}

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

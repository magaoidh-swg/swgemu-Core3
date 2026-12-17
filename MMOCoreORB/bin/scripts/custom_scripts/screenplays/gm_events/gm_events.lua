-- Game master events
--
-- Why:  the game master (the OpenClaw agent behind AgentChat) should see the
--       world change and react, not only answer tells.
-- What: posts short lines to the agent's inbox, as messages from "Server":
--       a player logs in or out, dies, earns a badge; a city landing starts;
--       and, every DM_TURN_MINUTES while someone is online, a "dm turn" that
--       invites the agent to run something small. Nothing is posted unless the
--       agent is polling (AgentChat), so it costs nothing when the agent is off.
-- How:  wraps PlayerTriggers (login, logout) and CityControlLanding, observes
--       BADGEAWARDED and PLAYERKILLED on each player (one of each, however
--       many times the player logs in, #125), and calls dmAgentEvent
--       (GameMasterBindings.cpp). The online roster is shared memory.
--       Docs: docs/systems/game-master.md. Issue: magaoidh-swg/openclaw-swg#24.

GmEvents = ScreenPlay:new {
	ENABLED = true,
	-- Minutes between DM turns while someone is online; 0 turns them off.
	DM_TURN_MINUTES = 120,
	ROSTER_KEY = "GmEvents:online",
}

function GmEvents.post(text)
	if (not GmEvents.ENABLED or type(dmAgentEvent) ~= "function") then
		return false
	end

	return dmAgentEvent(text)
end

local function nameOf(pPlayer)
	local ok, name = pcall(function() return CreatureObject(pPlayer):getFirstName() end)
	return ok and name or "?"
end

local function placeOf(pPlayer)
	local ok, place = pcall(function()
		local scene = SceneObject(pPlayer)
		return string.format("%s %.0f %.0f", scene:getZoneName(), scene:getWorldPositionX(), scene:getWorldPositionY())
	end)
	return ok and place or "?"
end

-- Companions are characters the server drives; they are not players at a keyboard.
local function isCompanion(pPlayer)
	if (type(getCompanionOwner) ~= "function") then
		return false
	end

	local ok, owner = pcall(getCompanionOwner, pPlayer)
	return ok and owner ~= nil
end

function GmEvents.roster()
	local raw = readStringData(GmEvents.ROSTER_KEY)
	local names = {}

	if (raw ~= nil and raw ~= "") then
		for name in raw:gmatch("[^,]+") do
			table.insert(names, name)
		end
	end

	return names
end

function GmEvents.setOnline(name, online)
	local names = {}

	for _, existing in ipairs(GmEvents.roster()) do
		if (existing ~= name) then
			table.insert(names, existing)
		end
	end

	if (online) then
		table.insert(names, name)
	end

	writeStringData(GmEvents.ROSTER_KEY, table.concat(names, ","))
end

-- One badge and one death observer per character (#125). The creature stays in
-- memory between sessions with its observers, so each login used to add another
-- pair and one death posted once per login. Drop this screenplay's own observers
-- (by play and key, all copies) before creating one of each: that also clears the
-- copies already piled up on a character, at its next login.
GmEvents.OBSERVERS = {
	{BADGEAWARDED, "onBadge"},
	{PLAYERKILLED, "onKilled"},
}

function GmEvents.observe(pPlayer)
	for _, observer in ipairs(GmEvents.OBSERVERS) do
		dropObserver(observer[1], "GmEvents", observer[2], pPlayer)
		createObserver(observer[1], "GmEvents", observer[2], pPlayer)
	end
end

function GmEvents:onLogin(pPlayer)
	if (pPlayer == nil or isCompanion(pPlayer)) then
		return
	end

	local name = nameOf(pPlayer)
	GmEvents.setOnline(name, true)
	GmEvents.observe(pPlayer)
	GmEvents.post(string.format("event login: %s logged in at %s. Online: %s", name, placeOf(pPlayer), table.concat(GmEvents.roster(), ", ")))
end

function GmEvents:onLogout(pPlayer)
	if (pPlayer == nil or isCompanion(pPlayer)) then
		return
	end

	local name = nameOf(pPlayer)

	-- Core3 can run the logout trigger twice for one logout: report it once.
	local wasOnline = false

	for _, existing in ipairs(GmEvents.roster()) do
		if (existing == name) then
			wasOnline = true
		end
	end

	if (not wasOnline) then
		return
	end

	GmEvents.setOnline(name, false)
	GmEvents.post(string.format("event logout: %s logged out at %s", name, placeOf(pPlayer)))
end

function GmEvents:onBadge(pPlayer, pOther, badgeNumber)
	if (pPlayer ~= nil) then
		GmEvents.post(string.format("event badge: %s earned badge %s at %s", nameOf(pPlayer), tostring(badgeNumber), placeOf(pPlayer)))
	end

	return 0
end

function GmEvents:onKilled(pPlayer, pKiller, oid)
	if (pPlayer ~= nil) then
		local killer = "?"

		if (pKiller ~= nil) then
			local ok, name = pcall(function() return SceneObject(pKiller):getDisplayedName() end)
			killer = ok and name or "?"
		end

		GmEvents.post(string.format("event death: %s was killed by %s at %s", nameOf(pPlayer), killer, placeOf(pPlayer)))
	end

	return 0
end

function GmEvents.installHooks()
	if (PlayerTriggers == nil or PlayerTriggers._gmEventsWrapped) then
		return
	end

	local previousIn = PlayerTriggers.playerLoggedIn
	local previousOut = PlayerTriggers.playerLoggedOut

	function PlayerTriggers:playerLoggedIn(pPlayer)
		if (previousIn ~= nil) then previousIn(self, pPlayer) end
		local ok, err = pcall(function() GmEvents:onLogin(pPlayer) end)
		if (not ok) then print("[GmEvents] login hook: " .. tostring(err)) end
	end

	function PlayerTriggers:playerLoggedOut(pPlayer)
		if (previousOut ~= nil) then previousOut(self, pPlayer) end
		local ok, err = pcall(function() GmEvents:onLogout(pPlayer) end)
		if (not ok) then print("[GmEvents] logout hook: " .. tostring(err)) end
	end

	PlayerTriggers._gmEventsWrapped = true
end

-- The city landing reports where it landed, once it has.
function GmEvents.installLandingHook()
	if (CityControlLanding == nil or CityControlLanding._gmEventsWrapped) then
		return
	end

	local stockSpawn = CityControlLanding.spawnCityLanding

	function CityControlLanding:spawnCityLanding(spawnCity, manual)
		local before = readStringData("CityControlLandingStatus:")
		local result = stockSpawn(self, spawnCity, manual)

		if (before ~= "true" and readStringData("CityControlLandingStatus:") == "true") then
			local city = self.locations[readData("CityControlLandingCity:")]
			GmEvents.post(string.format("event landing: a %s city landing is starting at %s (%s)",
				readStringData("LandingType:"), city and city[1] or "?", city and city[2] or "?"))
		end

		return result
	end

	CityControlLanding._gmEventsWrapped = true
end

-- A DM turn, while someone is online.
function GmEvents:dmTurn()
	if (GmEvents.DM_TURN_MINUTES <= 0) then
		return
	end

	local online = GmEvents.roster()

	if (#online > 0) then
		GmEvents.post(string.format("event dm_turn: %d online (%s). Your turn as game master: you may run something small for them, or do nothing.",
			#online, table.concat(online, ", ")))
	end

	createEvent(GmEvents.DM_TURN_MINUTES * 60 * 1000, "GmEvents", "dmTurn", nil, "")
end

function GmEvents:start()
	-- A restart leaves nobody online.
	writeStringData(GmEvents.ROSTER_KEY, "")

	if (GmEvents.DM_TURN_MINUTES > 0) then
		createEvent(GmEvents.DM_TURN_MINUTES * 60 * 1000, "GmEvents", "dmTurn", nil, "")
	end
end

GmEvents.installHooks()
GmEvents.installLandingHook()

registerScreenPlay("GmEvents", true)

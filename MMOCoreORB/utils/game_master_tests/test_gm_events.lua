-- Plain Lua 5.3 tests for the game master's server events (gm_events.lua).
-- Engine functions are stubs; observers behave as Core3's createObserver and
-- the four-argument dropObserver (every copy with that play and key).
-- Run: lua5.3 test_gm_events.lua

local failures = 0

local function check(condition, message)
	if not condition then
		failures = failures + 1
		io.stderr:write("FAIL: " .. message .. "\n")
	end
end

local source = debug.getinfo(1, "S").source
local file = source:sub(1, 1) == "@" and source:sub(2) or source
local dir = file:match("^(.*)[/\\]") or "."
local modulePath = dir .. "/../../bin/scripts/custom_scripts/screenplays/gm_events/gm_events.lua"

BADGEAWARDED = 1
PLAYERKILLED = 2

ScreenPlay = {}
function ScreenPlay:new(fields)
	return fields
end
function registerScreenPlay() end
PlayerTriggers = {
	playerLoggedIn = function() end,
	playerLoggedOut = function() end,
}

local strings = {}
function readStringData(key) return strings[key] end
function writeStringData(key, value) strings[key] = value end
function createEvent() end

-- observers[player][eventType] = list of {play, key}
local observers = {}

function createObserver(eventType, play, key, player)
	observers[player] = observers[player] or {}
	observers[player][eventType] = observers[player][eventType] or {}
	table.insert(observers[player][eventType], {play = play, key = key})
end

function dropObserver(eventType, play, key, player)
	local list = observers[player] and observers[player][eventType]
	if list == nil then
		return
	end
	for i = #list, 1, -1 do
		if list[i].play == play and list[i].key == key then
			table.remove(list, i)
		end
	end
end

local posted = {}
function dmAgentEvent(text)
	posted[#posted + 1] = text
	return true
end

local function wrapper(player)
	return {
		getFirstName = function() return player.name end,
		getDisplayedName = function() return player.name end,
		getZoneName = function() return "tatooine" end,
		getWorldPositionX = function() return 3500 end,
		getWorldPositionY = function() return -4750 end,
	}
end
function CreatureObject(player) return wrapper(player) end
function SceneObject(player) return wrapper(player) end

-- Core3 calls every observer registered for the event.
local function fire(player, eventType, ...)
	local list = observers[player] and observers[player][eventType] or {}
	local copy = {}
	for i, entry in ipairs(list) do copy[i] = entry end
	for _, entry in ipairs(copy) do
		_G[entry.play][entry.key](_G[entry.play], player, ...)
	end
end

local function count(prefix)
	local n = 0
	for _, text in ipairs(posted) do
		if text:sub(1, #prefix) == prefix then
			n = n + 1
		end
	end
	return n
end

dofile(modulePath)

local testmate = {name = "Testmate"}

-- An unrelated screenplay's observer on the same event must survive.
createObserver(PLAYERKILLED, "OtherPlay", "onKilled", testmate)

-- Copies already piled up before the fix (five logins on the old code).
for _ = 1, 4 do
	createObserver(PLAYERKILLED, "GmEvents", "onKilled", testmate)
	createObserver(BADGEAWARDED, "GmEvents", "onBadge", testmate)
end

local otherKilled = 0
OtherPlay = {onKilled = function() otherKilled = otherKilled + 1 return 0 end}

for _ = 1, 3 do
	PlayerTriggers:playerLoggedIn(testmate)
	PlayerTriggers:playerLoggedOut(testmate)
end
PlayerTriggers:playerLoggedIn(testmate)

check(count("event login:") == 4, "each login posts once")
check(count("event logout:") == 3, "each logout posts once")
check(#observers[testmate][BADGEAWARDED] == 1, "one badge observer after four logins")
check(#observers[testmate][PLAYERKILLED] == 2, "one death observer of ours, plus the other screenplay's")

fire(testmate, PLAYERKILLED, testmate, 0)
fire(testmate, BADGEAWARDED, testmate, 30)

check(count("event death:") == 1, "one death posts one line")
check(count("event badge:") == 1, "one badge posts one line")
check(otherKilled == 1, "another screenplay's death observer is kept")

if failures == 0 then
	print("ok gm events tests")
else
	print(failures .. " failure(s)")
	os.exit(1)
end

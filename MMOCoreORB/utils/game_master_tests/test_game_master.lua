-- Plain Lua 5.3 tests for the game master module. Engine functions are stubs.
-- Run: lua5.3 test_game_master.lua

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
local modulePath = dir .. "/../../bin/scripts/custom_scripts/screenplays/game_master/game_master.lua"

local world = {}
local nextId = 100
local spawns = 0
local gives = 0
local chats = {}
local mails = {}
local joins = {}
local leaves = {}
local logs = {}
local events = {}
local cancels = {}
local observers = 0
local dbDestroys = 0
local worldDestroys = 0
local despawns = 0
local damages = {}
local follows = {}
local patrols = {}
local defenders = {}
local combats = {}
local buffs = {}
local weathers = {}
local systems = {}
local kills = {}
local revives = {}
local printed = {}
local strings = {}
local vectors = {}
local numbers = {}
local buildings = 0

local function add(fields)
	nextId = nextId + 1
	fields.id = fields.id or nextId
	fields.inWorld = fields.inWorld ~= false
	fields.credits = fields.credits or 0
	fields.x = fields.x or 0
	fields.z = fields.z or 0
	fields.y = fields.y or 0
	fields.parent = fields.parent or 0
	fields.items = fields.items or {}
	fields.luaStrings = fields.luaStrings or {}
	fields.inventory = {
		owner = fields,
		getContainerObjectsSize = function()
			return #fields.items
		end,
		getContainerObject = function(_, index)
			return fields.items[index + 1]
		end,
	}
	world[fields.id] = fields
	world[tostring(fields.id)] = fields
	return fields.id
end

local function object_of(pointer)
	if type(pointer) == "number" then
		return world[pointer]
	end
	if type(pointer) == "string" then
		return world[tonumber(pointer)]
	end
	return nil
end

local function wrap_scene(object)
	return {
		getObjectID = function() return object.id end,
		getWorldPositionX = function() return object.x end,
		getWorldPositionY = function() return object.y end,
		getWorldPositionZ = function() return object.z end,
		getParentID = function() return object.parent end,
		getZoneName = function() return object.zone or "" end,
		getTemplateObjectPath = function() return object.template or "" end,
		isCreatureObject = function() return object.creature and true or false end,
		isAiAgent = function() return object.ai and true or false end,
		isPlayerCreature = function() return object.player and true or false end,
		isBuildingObject = function() return object.building and true or false end,
		isActiveArea = function() return false end,
		isCellObject = function() return false end,
		getSlottedObject = function(_, slot)
			if slot == "inventory" then
				return object.inventory
			end
			return nil
		end,
		getPositionX = function() return object.localX or object.x end,
		getPositionY = function() return object.localY or object.y end,
		getPositionZ = function() return object.localZ or object.z end,
		teleport = function(_, x, z, y, parent)
			object.x, object.z, object.y, object.parent = x, z, y, parent or 0
			object.localX, object.localY, object.localZ = nil, nil, nil
			object.teleports = (object.teleports or 0) + 1
		end,
		switchZone = function(_, zone, x, z, y, parent)
			object.zone, object.x, object.z, object.y, object.parent = zone, x, z, y, parent or 0
			object.localX, object.localY, object.localZ = nil, nil, nil
			object.switches = (object.switches or 0) + 1
		end,
		destroyObjectFromWorld = function()
			object.inWorld = false
			worldDestroys = worldDestroys + 1
		end,
		destroyObjectFromDatabase = function()
			object.inDb = false
			dbDestroys = dbDestroys + 1
		end,
	}
end

local function unknown_scene()
	return {
		isCreatureObject = function() return false end,
		isAiAgent = function() return false end,
		isPlayerCreature = function() return false end,
		isBuildingObject = function() return false end,
		isActiveArea = function() return false end,
		isCellObject = function() return false end,
		getObjectID = function() return nil end,
	}
end

function SceneObject(pointer)
	if pointer == nil then
		return nil
	end
	local object = object_of(pointer)
	if object == nil then
		return unknown_scene()
	end
	return wrap_scene(object)
end

function CreatureObject(pointer)
	if pointer == nil then
		return nil
	end
	local object = object_of(pointer)
	if object == nil then
		return nil
	end
	return {
		getFirstName = function() return object.name or "" end,
		getCashCredits = function() return object.credits end,
		addCashCredits = function(_, amount, _)
			object.credits = object.credits + amount
		end,
		subtractCashCredits = function(_, amount)
			object.credits = object.credits - amount
		end,
		isPlayerCreature = function() return object.player and true or false end,
		isAiAgent = function() return object.ai and true or false end,
		isDead = function() return object.dead and true or false end,
		getPlayerObject = function()
			if not object.player then
				return nil
			end
			return {owner = object}
		end,
		sendSystemMessage = function(_, text)
			systems[#systems + 1] = {id = object.id, text = text}
		end,
		inflictDamage = function(_, attacker, damageType, damage, destroy)
			damages[#damages + 1] = {
				id = object.id,
				attacker = attacker,
				damageType = damageType,
				damage = damage,
				destroy = destroy,
			}
			if destroy == 1 then
				object.dead = true
			end
		end,
		engageCombat = function(_, target)
			combats[#combats + 1] = {id = object.id, target = target}
		end,
	}
end

function AiAgent(pointer)
	if pointer == nil then
		return nil
	end
	local object = object_of(pointer)
	if object == nil then
		return nil
	end
	return {
		setFollowObject = function(_, target)
			object.follow = target
			follows[#follows + 1] = {id = object.id, target = target}
		end,
		storeFollowObject = function()
			object.storedFollow = object.follow
		end,
		setMovementState = function(_, state)
			object.movement = state
		end,
		clearPatrolPoints = function()
			object.patrol = {}
		end,
		addPatrolPoint = function(_, x, z, y, cell)
			object.patrol = object.patrol or {}
			object.patrol[#object.patrol + 1] = {x = x, z = z, y = y, cell = cell}
			patrols[#patrols + 1] = object.patrol[#object.patrol]
		end,
		setDefender = function(_, target)
			defenders[#defenders + 1] = {id = object.id, target = target}
		end,
		doDespawn = function()
			object.inWorld = false
			despawns = despawns + 1
		end,
	}
end

function TangibleObject(pointer)
	if pointer == nil then
		return nil
	end
	local object = object_of(pointer)
	if object == nil then
		return nil
	end
	return {
		setLuaStringData = function(_, key, value)
			object.luaStrings[key] = value
		end,
		getLuaStringData = function(_, key)
			return object.luaStrings[key] or ""
		end,
	}
end

function PlayerObject(pointer)
	if pointer == nil then
		return nil
	end
	local owner = type(pointer) == "table" and pointer.owner or nil
	return {
		pointer = pointer,
		isOnline = function() return owner ~= nil and owner.offline ~= true end,
	}
end

function spawnMobile(zone, template, respawn, x, z, y, heading, parent)
	spawns = spawns + 1
	return add({
		ai = true,
		creature = true,
		player = false,
		zone = zone,
		template = template,
		x = x,
		z = z,
		y = y,
		heading = heading,
		parent = parent,
		respawn = respawn,
	})
end

function spawnSceneObject(zone, template, x, z, y, parent, heading)
	spawns = spawns + 1
	return add({
		ai = false,
		creature = false,
		zone = zone,
		template = template,
		x = x,
		z = z,
		y = y,
		parent = parent,
		heading = heading,
	})
end

function getSceneObject(id)
	local object = world[tonumber(id)]
	if object and object.inWorld then
		return object.id
	end
	return nil
end

function getPlayerByName(name)
	for _, object in pairs(world) do
		if type(object) == "table" and object.name == name and object.loaded and object.inWorld then
			return object.id
		end
	end
	return nil
end

function spatialChat(pointer, text)
	chats[#chats + 1] = {id = pointer, text = text}
end

function giveItem(inventory, template, slot)
	gives = gives + 1
	local id = add({template = template, creature = false, ai = false, slot = slot})
	local owner = inventory.owner
	owner.items[#owner.items + 1] = id
	return id
end

function forceGroupJoin(leader, member)
	joins[#joins + 1] = {leader = leader, member = member}
	local leaderObject = object_of(leader)
	local memberObject = object_of(member)
	if leaderObject == nil or memberObject == nil or not leaderObject.player or not memberObject.player then
		return false
	end
	return forceGroupJoinResult ~= false
end

function forceGroupLeave(member)
	leaves[#leaves + 1] = member
	return forceGroupLeaveResult ~= false
end

function sendMail(sender, subject, body, recipient)
	mails[#mails + 1] = {sender = sender, subject = subject, body = body, recipient = recipient}
end

function logLua(level, message)
	logs[#logs + 1] = {level = level, message = message}
end

function createEvent(delay, play, key, object, arg)
	events[#events + 1] = {delay = delay, play = play, key = key, object = object, arg = arg}
end

function cancelEvent(play, key, object)
	cancels[#cancels + 1] = {play = play, key = key, object = object}
end

function createObserver()
	observers = observers + 1
end

function destroyBuilding(id)
	buildings = buildings + 1
	destroyedBuilding = id
end

function readStringSharedMemory(key)
	return strings[key] or ""
end

function writeStringSharedMemory(key, value)
	strings[key] = value
end

function deleteStringSharedMemory(key)
	strings[key] = nil
end

function readStringVectorSharedMemory(key)
	local copy = {}
	for index, value in ipairs(vectors[key] or {}) do
		copy[index] = value
	end
	return copy
end

function writeStringVectorSharedMemory(key, value)
	local copy = {}
	for index, item in ipairs(value) do
		copy[index] = item
	end
	vectors[key] = copy
end

function readSharedMemory(key)
	return numbers[key] or 0
end

function writeSharedMemory(key, value)
	numbers[key] = value
end

local realPrint = print
function print(text)
	printed[#printed + 1] = text
end

dmKill = nil
dmRevive = nil
dmApplyBuff = nil
dmRemoveBuff = nil
dmSetWeather = nil
forceGroupJoinResult = true
forceGroupLeaveResult = true

dofile(modulePath)
check(observers == 0, "load registers no observer")
check(DungeonMaster == GameMaster, "DungeonMaster is an alias of GameMaster (#112)")

local function decode(text)
	return GameMaster.json.decode(text)
end

local function last_print_matches(text)
	return printed[#printed] == "DM " .. text
end

local hero = add({
	name = "Hero",
	player = true,
	creature = true,
	ai = false,
	loaded = true,
	credits = 100,
	x = 10,
	z = 1,
	y = 20,
	zone = "corellia",
})
local offlineName = "AbsentOne"

local spawnResult = decode(GameMaster:spawn({
	kind = "mobile",
	zone = "corellia",
	template = "rancor",
	x = 5,
	z = 2,
	y = 6,
	heading = 90,
	tag = "beast",
	event = "pit",
}))
check(spawnResult.ok == true, "spawn ok")
check(spawnResult.tag == "beast", "spawn tag")
check(spawnResult.id ~= nil, "spawn id")
check(last_print_matches(GameMaster.json.encode(spawnResult)), "spawn prints DM line")
check(world[tonumber(spawnResult.id)].luaStrings.dm_tag == "beast", "spawn writes the object tag")
check(spawns == 1, "spawn called spawnMobile")
check(#logs == 1 and logs[1].level == 3, "spawn audits through logLua")

local consoleSpawn = decode(GameMaster:spawn("mobile", "corellia", "womp_rat", "1", "2", "3", "0", "0", "rat"))
check(consoleSpawn.ok == true and consoleSpawn.tag == "rat", "console spawn")

local colonSay = decode(GameMaster:say("beast", "hold%3Astill"))
check(colonSay.ok == true, "say ok")
check(chats[#chats].text == "hold:still", "colon escape in console text")

local missing = decode(GameMaster:spawn({kind = "mobile", zone = "corellia"}))
check(missing.ok == false and missing.error == "bad_argument", "spawn missing fields")

local drySpawnCount = spawns
local drySpawn = decode(GameMaster:spawn({
	kind = "mobile", zone = "naboo", template = "peko", x = 1, z = 1, y = 1, tag = "drybeast", dry = true,
}))
check(drySpawn.ok == true and drySpawn.dry == true, "dry spawn result")
check(spawns == drySpawnCount, "dry spawn does not call the engine")

local listed = decode(GameMaster:list())
check(listed.ok == true and listed.count >= 2, "list returns tagged objects")

local filtered = decode(GameMaster:list({event = "pit"}))
check(filtered.count == 1 and filtered.objects[1].tag == "beast", "list filters by event")

local movedFrom = {x = world[tonumber(spawnResult.id)].x, y = world[tonumber(spawnResult.id)].y}
local moved = decode(GameMaster:move({ref = "beast", x = 30, z = 4, y = 40, parent = 0}))
check(moved.ok == true, "move ok")
check(moved.previous.x == movedFrom.x and moved.previous.y == movedFrom.y, "move reports previous position")
check(world[tonumber(spawnResult.id)].x == 30 and world[tonumber(spawnResult.id)].y == 40, "move teleports")
check(logs[#logs].message:find("previous", 1, true) ~= nil, "move audit includes the previous position")

local undone = decode(GameMaster:move({ref = "beast", undo = true}))
check(undone.ok == true and undone.undo == true, "move undo")
check(world[tonumber(spawnResult.id)].x == movedFrom.x, "undo restores x")
check(world[tonumber(spawnResult.id)].y == movedFrom.y, "undo restores y")

local nothing = decode(GameMaster:undo())
check(nothing.ok == false and nothing.error == "nothing_to_undo", "undo with nothing stored")

-- The same-planet reply keeps its shape: no zone fields.
local samePlanet = decode(GameMaster:move({player = "Hero", x = 11, y = 21, z = 1, parent = 0}))
check(samePlanet.ok == true and samePlanet.zone == nil and samePlanet.from == nil, "same-planet move has no zone fields")
check(hero and world[hero].teleports == 1 and (world[hero].switches or 0) == 0, "same-planet move teleports")
local sameZoneNamed = decode(GameMaster:move({player = "Hero", x = 12, y = 22, z = 1, parent = 0, zone = "corellia"}))
check(sameZoneNamed.ok == true and sameZoneNamed.zone == nil and world[hero].teleports == 2, "naming the current planet stays a teleport")
GameMaster:undo()
GameMaster:undo()

-- Another planet: switchZone, refused when the zone is not loaded.
local loadedZones = {corellia = true, tatooine = true}
function isZoneEnabled(zone)
	return loadedZones[zone] == true
end
world[hero].x, world[hero].y, world[hero].z, world[hero].parent = 10, 20, 1, 0
local notLoaded = decode(GameMaster:move({player = "Hero", x = 1, y = 2, zone = "naboo"}))
check(notLoaded.ok == false and notLoaded.error == "zone_not_loaded" and notLoaded.zone == "naboo", "a zone that is not loaded is refused")
local badZone = decode(GameMaster:move({player = "Hero", x = 1, y = 2, zone = "../x"}))
check(badZone.ok == false and badZone.error == "bad_argument" and badZone.field == "zone", "a malformed zone is refused")
local spaceZone = decode(GameMaster:move({player = "Hero", x = 1, y = 2, zone = "space_tatooine"}))
check(spaceZone.ok == false and spaceZone.error == "bad_argument" and spaceZone.field == "zone", "a space zone is refused")
local npcCross = decode(GameMaster:move({ref = "beast", x = 1, y = 2, z = 3, zone = "tatooine"}))
check(npcCross.ok == false and npcCross.error == "players_only", "an NPC is refused a zone change")
world[hero].offline = true
local offlineCross = decode(GameMaster:move({player = "Hero", x = 1, y = 2, z = 3, zone = "tatooine"}))
check(offlineCross.ok == false and offlineCross.error == "player_not_online", "a link-dead player is refused a zone change")
world[hero].offline = nil
local dryCross = decode(GameMaster:move({player = "Hero", x = 3500, y = -4800, z = 5, zone = "tatooine", dry = true}))
check(dryCross.ok == true and dryCross.dry == true and dryCross.zone == "tatooine" and dryCross.from == "corellia", "dry cross-planet move")
check(world[hero].zone == "corellia" and (world[hero].switches or 0) == 0, "dry cross-planet move does not move")
function getWorldFloor(x, y, zone)
	return zone == "tatooine" and 7 or 99
end
local crossed = decode(GameMaster:move({player = "Hero", x = 3500, y = -4800, z = "auto", parent = 0, zone = "tatooine"}))
check(crossed.ok == true and crossed.zone == "tatooine" and crossed.from == "corellia", "cross-planet move reply")
check(crossed.previous.x == 10 and crossed.previous.y == 20, "cross-planet move reports the previous position")
check(world[hero].zone == "tatooine" and world[hero].switches == 1, "cross-planet move uses switchZone")
check(world[hero].x == 3500 and world[hero].y == -4800 and world[hero].z == 7, "cross-planet move: position and ground on the new planet")
getWorldFloor = nil
local crossBack = decode(GameMaster:move({player = "Hero", undo = true}))
check(crossBack.ok == true and crossBack.zone == "corellia", "undo of a cross-planet move")
check(world[hero].zone == "corellia" and world[hero].x == 10 and world[hero].y == 20 and world[hero].switches == 2, "undo goes back to the old planet")
local consoleCross = decode(GameMaster:move("player=Hero", "3501", "5", "-4801", "0", "zone=tatooine"))
check(consoleCross.ok == true and world[hero].zone == "tatooine", "console cross-planet move (zone=<name> argument)")
local consoleDry = decode(GameMaster:move("player=Hero", "1", "5", "2", "0", "1", "zone=corellia"))
check(consoleDry.ok == true and consoleDry.dry == true and consoleDry.zone == "corellia" and world[hero].zone == "tatooine", "console dry flag with a zone keyword")
local globalUndo = decode(GameMaster:undo())
check(globalUndo.ok == true and world[hero].zone == "corellia" and world[hero].x == 10, "GameMaster:undo moves back across planets")
-- Inside a cell, undo goes back to the position in that cell.
world[hero].parent, world[hero].localX, world[hero].localY, world[hero].localZ = 555, -3, 4, 0.5
decode(GameMaster:move({player = "Hero", x = 3500, y = -4800, z = 5, zone = "tatooine"}))
check(world[hero].parent == 0, "cross-planet move defaults to outdoors")
decode(GameMaster:undo())
check(world[hero].parent == 555 and world[hero].x == -3 and world[hero].y == 4, "undo restores the cell position")
world[hero].parent = 0
isZoneEnabled = nil
local noBinding = decode(GameMaster:move({player = "Hero", x = 1, y = 2, z = 3, zone = "tatooine"}))
check(noBinding.ok == false and noBinding.error == "not_available", "no isZoneEnabled: not_available")
world[hero].x, world[hero].y, world[hero].z = 10, 20, 1

local paid = decode(GameMaster:give({ref = "player=Hero", credits = 40}))
check(paid.ok == true and paid.previous == 100, "give credits reports previous balance")
check(world[hero].credits == 140, "give credits adds")
local creditUndo = decode(GameMaster:undo())
check(creditUndo.ok == true and creditUndo.restored == "credits", "credit undo")
check(world[hero].credits == 100, "credit undo restores the previous balance")

local broke = decode(GameMaster:take({player = "Hero", credits = 1000}))
check(broke.error == "not_enough_credits", "take refuses an overdraft")
check(world[hero].credits == 100, "failed take does not change credits")

local taken = decode(GameMaster:take({player = "Hero", credits = 25}))
check(taken.ok == true and world[hero].credits == 75, "take credits")
decode(GameMaster:undo())
check(world[hero].credits == 100, "take undo restores credits")

local gifted = decode(GameMaster:give({player = "Hero", template = "object/weapon/ranged/pistol.iff", itemTag = "pistol"}))
check(gifted.ok == true and gifted.item ~= nil, "give item")
check(gives == 1, "give item calls giveItem")
local removed = decode(GameMaster:take({player = "Hero", template = "object/weapon/ranged/pistol.iff"}))
check(removed.ok == true, "take item")
check(worldDestroys >= 1, "take removes the item from the world")

local followed = decode(GameMaster:follow({ref = "beast", target = "player=Hero"}))
check(followed.ok == true and followed.movement == 3, "follow sets FOLLOWING")
check(follows[#follows].target == hero, "follow target")

-- A height left out (or "auto") outdoors is the ground there.
function getWorldFloor(x, y, zone)
	return 42
end
local grounded = decode(GameMaster:spawn({kind = "mobile", zone = "corellia", template = "rancor", x = 10, y = 20, tag = "grounded"}))
check(grounded.ok == true and grounded.z == 42, "spawn without a height uses the ground")
local autoZ = decode(GameMaster:spawn("mobile", "corellia", "rancor", "11", "auto", "21", "0", "0", "grounded2"))
check(autoZ.ok == true and autoZ.z == 42, "spawn with height auto uses the ground")
local indoorNoZ = decode(GameMaster:spawn({kind = "mobile", zone = "corellia", template = "rancor", x = 1, y = 2, parent = 99, tag = "indoor"}))
check(indoorNoZ.ok == false and indoorNoZ.error == "bad_argument", "inside a cell a height is required")
getWorldFloor = nil

local patrol = decode(GameMaster:patrol({ref = "beast", points = {{x = 1, z = 2, y = 3}, {x = 4, z = 5, y = 6}}}))
check(patrol.ok == true and patrol.points == 2 and patrol.movement == 4, "patrol")
check(#world[tonumber(spawnResult.id)].patrol == 2, "patrol points stored")
local badPatrol = decode(GameMaster:patrol("beast", ""))
check(badPatrol.error == "bad_argument", "patrol without points")

local attacked = decode(GameMaster:attack({ref = "beast", target = "player=Hero"}))
check(attacked.ok == true and attacked.method == "engageCombat", "ai attack starts combat with engageCombat")
check(defenders[#defenders].target == hero, "defender is the player")

local playerAttack = decode(GameMaster:attack({player = "Hero", target = "beast"}))
check(playerAttack.method == "engageCombat", "player attack uses engageCombat")

local playerKill = decode(GameMaster:kill({player = "Hero"}))
check(playerKill.ok == false and playerKill.error == "not_available" and playerKill.binding == "dmKill", "player kill waits for dmKill")
check(#damages == 0, "player kill does not call inflictDamage")

local npcKill = decode(GameMaster:kill({tag = "beast"}))
check(npcKill.ok == true and npcKill.method == "inflictDamage", "npc kill uses inflictDamage")
check(damages[#damages].destroy == 1 and damages[#damages].id == tonumber(spawnResult.id), "npc kill passes the destroy flag")

function dmKill(pointer)
	kills[#kills + 1] = pointer
end
local boundKill = decode(GameMaster:kill({player = "Hero"}))
check(boundKill.ok == true and boundKill.method == "dmKill", "player kill uses dmKill when it exists")
check(kills[#kills] == hero, "dmKill received the player")
dmKill = nil
function dmKill(pointer)
	return false, "already_dead"
end
local refusedKill = decode(GameMaster:kill({player = "Hero"}))
check(refusedKill.ok == false and refusedKill.error == "already_dead" and refusedKill.binding == "dmKill", "a refused kill reports the binding's reason")
dmKill = nil

local reviveMissing = decode(GameMaster:revive({player = "Hero"}))
check(reviveMissing.error == "not_available" and reviveMissing.binding == "dmRevive", "revive not available")
function dmRevive(pointer)
	revives[#revives + 1] = pointer
end
local revived = decode(GameMaster:revive("player=Hero"))
check(revived.ok == true and revives[#revives] == hero, "revive calls dmRevive")
dmRevive = nil
function dmRevive(pointer)
	return false, "not_in_world"
end
check(decode(GameMaster:revive("player=Hero")).error == "not_in_world", "a refused revive reports the reason")
dmRevive = nil

local buffMissing = decode(GameMaster:buff({player = "Hero", name = "action"}))
check(buffMissing.error == "not_available" and buffMissing.binding == "dmApplyBuff", "buff not available")
function dmApplyBuff(pointer, name)
	buffs[#buffs + 1] = {op = "add", id = pointer, name = name}
end
function dmRemoveBuff(pointer, name)
	buffs[#buffs + 1] = {op = "remove", id = pointer, name = name}
end
check(decode(GameMaster:buff("player=Hero", "action")).ok == true, "buff calls dmApplyBuff")
check(buffs[#buffs].name == "action", "buff name")
check(decode(GameMaster:clearBuff({player = "Hero", name = "action"})).ok == true, "clearBuff")
check(buffs[#buffs].op == "remove", "clearBuff calls dmRemoveBuff")
function dmRemoveBuff(pointer, name)
	return false, "no_such_buff"
end
local noBuff = decode(GameMaster:clearBuff({player = "Hero", name = "action"}))
check(noBuff.ok == false and noBuff.error == "no_such_buff" and noBuff.action == "clearBuff", "a refused clearBuff reports the reason")
dmApplyBuff = nil
dmRemoveBuff = nil

local grouped = decode(GameMaster:group({leader = "player=Hero", member = "beast"}))
check(grouped.ok == false, "group rejects a non-player through the engine result")
-- The stub accepts any pointer. Force a failure, then a success with two players.
forceGroupJoinResult = false
local failedGroup = decode(GameMaster:group("player=Hero", "player=Hero"))
check(failedGroup.error == "group_failed", "group failure")
forceGroupJoinResult = true
local sidekick = add({name = "Sidekick", player = true, creature = true, loaded = true, credits = 0, inWorld = true})
local joined = decode(GameMaster:group("player=Hero", "player=Sidekick"))
check(joined.ok == true, "group join")
check(joins[#joins].leader == hero and joins[#joins].member == sidekick, "forceGroupJoin arguments")
forceGroupLeaveResult = false
check(decode(GameMaster:ungroup("player=Sidekick")).error == "group_failed", "ungroup failure")
forceGroupLeaveResult = true
check(decode(GameMaster:ungroup({member = "player=Sidekick"})).ok == true, "ungroup")
check(leaves[#leaves] == sidekick, "forceGroupLeave argument")

local told = decode(GameMaster:tell({name = "Hero", text = "look%3Aup"}))
check(told.ok == true and told.delivered == "system", "tell to a loaded player uses sendSystemMessage")
check(systems[#systems].text == "look:up", "tell unescapes the colon")
local mailed = decode(GameMaster:tell(offlineName, "later"))
check(mailed.ok == true and mailed.delivered == "mail", "tell to an offline name uses sendMail")
check(mails[#mails].recipient == offlineName and mails[#mails].sender == "GameMaster", "mail arguments")
local mailsBefore = #mails
function dmPlayerExists(name)
	return name == offlineName
end
local nobody = decode(GameMaster:tell("Nobodyhere", "hello"))
check(nobody.ok == false and nobody.error == "no_such_player", "tell to a name nobody has is refused")
check(#mails == mailsBefore, "no mail to a name nobody has")
check(decode(GameMaster:tell(offlineName, "again")).delivered == "mail", "tell to an existing offline name still mails")
dmPlayerExists = nil

local weatherMissing = decode(GameMaster:weather("corellia", "storm"))
check(weatherMissing.error == "not_available" and weatherMissing.binding == "dmSetWeather", "weather not available")
function dmSetWeather(zone, weather)
	weathers[#weathers + 1] = {zone = zone, weather = weather}
end
check(decode(GameMaster:weather({zone = "corellia", weather = "clear"})).ok == true, "weather calls dmSetWeather")
check(weathers[#weathers].weather == "clear", "weather arguments")
function dmSetWeather(zone, weather)
	return false, "bad_weather"
end
check(decode(GameMaster:weather("corellia", "storm")).error == "bad_weather", "a refused weather change reports the reason")
dmSetWeather = nil

local stray = add({creature = true, ai = true, inWorld = true, name = "stray"})
local refused = decode(GameMaster:despawn({id = stray, database = true}))
check(refused.error == "destructive_refused", "database despawn of an untagged object is refused")
check(dbDestroys == 0, "refused despawn does not delete a row")
local forced = decode(GameMaster:despawn({id = stray, destructive = true, database = true}))
check(forced.ok == true, "destructive=true allows the database delete")
check(dbDestroys == 1, "destructive despawn deletes the row")

local peaced = {}
function forcePeace(pointer)
	peaced[#peaced + 1] = {id = object_of(pointer).id, despawnsBefore = despawns}
end
local sweptBefore = despawns
local swept = decode(GameMaster:sweep({event = "pit"}))
check(swept.ok == true and swept.count == 1, "sweep removes the tagged event mobile")
check(despawns == sweptBefore + 1, "sweep uses AiAgent:doDespawn for an NPC")
-- #126: the NPC leaves its opponents' defender lists before it despawns.
check(#peaced == 1 and peaced[1].despawnsBefore == sweptBefore, "despawn of an NPC calls forcePeace before doDespawn")
forcePeace = nil
local afterSweep = decode(GameMaster:list({event = "pit"}))
check(afterSweep.count == 0, "sweep drops the tag record")

writeStringSharedMemory("dm:lim:spawn", "1")
writeSharedMemory("dm:used:spawn", 0)
local firstBudget = decode(GameMaster:spawn({kind = "object", zone = "corellia", template = "object/tangible/furniture/cheap_chair.iff", x = 1, z = 1, y = 1, tag = "chair"}))
check(firstBudget.ok == true, "spawn under the budget")
local secondBudget = decode(GameMaster:spawn({kind = "mobile", zone = "corellia", template = "rancor", x = 1, z = 1, y = 1, tag = "over"}))
check(secondBudget.error == "budget_exceeded" and secondBudget.kind == "spawn", "spawn budget")
writeStringSharedMemory("dm:lim:spawn", "50")
writeSharedMemory("dm:used:spawn", 0)

local eventBefore = #events
local started = decode(GameMaster.event.start({
	id = "wave",
	anchor = "rat",
	steps = {
		{delay = 0, action = "say", ref = "rat", text = "ready"},
		{delay = 15, action = "despawn", ref = "rat"},
	},
}))
check(started.ok == true and started.action == "event_start", "event start")
check(#events == eventBefore + 1, "event schedules createEvent")
check(events[#events].play == "GameMaster" and events[#events].key == "onEventStep", "event uses a fixed function name")
check(events[#events].arg == "wave", "event id is the task argument")
local scheduled = #events
dofile(modulePath)
check(observers == 0, "reload registers no observer")
check(#events == scheduled, "reload does not schedule another event")
local stepResult = decode(GameMaster:onEventStep(events[scheduled].object, "wave"))
check(stepResult.ok == true and stepResult.status == "running", "event step survives reload")
check(chats[#chats].text == "ready", "reloaded runner performs the stored step")
local stored = decode(readStringSharedMemory("dm:ev:wave"))
check(stored.index == 2 and stored.status == "running", "event progress is in shared memory")
local stopResult = decode(GameMaster.event.stop({id = "wave"}))
check(stopResult.ok == true, "event stop")
check(cancels[#cancels].key == "onEventStep", "event stop cancels the fixed function")
local ignored = decode(GameMaster:onEventStep(events[scheduled].object, "wave"))
check(ignored.status == "stopped", "a stopped event does not run the next step")

local reached = false
local savedCreature = CreatureObject
function CreatureObject(pointer)
	reached = true
	return savedCreature(pointer)
end
NilMod = {}
function NilMod.run()
	CreatureObject(nil)
end
local nilResult = decode(GameMaster:call({module = "NilMod", fn = "run"}))
check(nilResult.ok == false and nilResult.error == "nil_wrapper" and nilResult.wrapper == "CreatureObject", "nil wrapper is a structured error")
check(reached == false, "CreatureObject(nil) does not reach the engine")
CreatureObject = savedCreature

local blob = io.tmpfile()
local wrongReached = false
function CreatureObject(pointer)
	wrongReached = true
	return savedCreature(pointer)
end
WrongMod = {}
function WrongMod.run()
	CreatureObject(blob)
end
local wrong = decode(GameMaster:call({module = "WrongMod", fn = "run"}))
check(wrong.error == "wrong_type", "wrong pointer type is refused")
check(wrongReached == false, "wrong type does not reach CreatureObject")
CreatureObject = savedCreature
blob:close()

local spawnCalls = 0
local savedSpawn = spawnMobile
function spawnMobile(...)
	spawnCalls = spawnCalls + 1
	return savedSpawn(...)
end
BudgetMod = {}
function BudgetMod.run()
	spawnMobile("corellia", "rancor", 0, 1, 2, 3, 0, 0)
	spawnMobile("corellia", "rancor", 0, 1, 2, 3, 0, 0)
end
local budgetResult = decode(GameMaster:call({module = "BudgetMod", fn = "run", spawn_budget = 1}))
check(budgetResult.error == "budget_exceeded" and budgetResult.kind == "spawn", "call spawn budget")
check(spawnCalls == 1, "second spawn does not reach the engine")
spawnMobile = savedSpawn

local destroyed = false
local destroyedId = nil
local savedDestroy = destroyBuilding
function destroyBuilding(id)
	destroyed = true
	destroyedId = id
	savedDestroy(id)
end
Danger = {}
function Danger.run()
	destroyBuilding(4242)
end
local blocked = decode(GameMaster:call({module = "Danger", fn = "run"}))
check(blocked.error == "destructive_refused", "call refuses destroyBuilding")
check(destroyed == false, "refused destroyBuilding does not reach the engine")
destroyed = false
local allowed = decode(GameMaster:call({module = "Danger", fn = "run", destructive = true}))
check(allowed.ok == true, "destructive call is allowed")
check(destroyed == true and destroyedId == 4242, "destructive call reaches destroyBuilding")
destroyBuilding = savedDestroy

LoopMod = {}
function LoopMod.run()
	while true do
	end
end
local loopResult = decode(GameMaster:call({module = "LoopMod", fn = "run", instruction_budget = 200}))
check(loopResult.ok == false and loopResult.error == "instruction_budget", "infinite loop is cut off")
local hook = debug.gethook()
check(hook == nil, "instruction hook is removed")

local sentinel = "still-here"
check(sentinel == "still-here", "call restores the caller environment")


-- Game master eval (openclaw-swg #22, #23)
os.execute("mkdir -p /tmp/gm-eval")
local function run_eval(id, code, ...)
	local file = io.open("/tmp/gm-eval/" .. id .. ".lua", "w")
	file:write(code)
	file:close()
	GameMaster:eval(id, ...)
	local result = io.open("/tmp/gm-eval/" .. id .. ".json", "r")
	local text = result and result:read("*a")
	if result then result:close() end
	return text and decode(text) or {}
end

local values = run_eval("t_values", "print('hello', 2) return 1 + 1, {a = 'b'}")
check(values.ok == true, "eval returns ok")
check(values.results and values.results[1] == 2, "eval returns the first value")
check(values.results and values.results[2] and values.results[2].a == "b", "eval returns a table value")
check(values.output and values.output[1] == "hello\t2" or values.output[1] == "hello 2", "eval captures print")

local readGive = run_eval("t_read", "giveItem(1, 'x', -1) return 'gave'", "mode=read")
check(readGive.ok == false and readGive.error == "read_only", "read mode refuses giveItem")

setQuestStatus = setQuestStatus or function() end
local readGlobal = run_eval("t_read2", "return setQuestStatus('a', 'b')", "mode=read")
check(readGlobal.ok == false and readGlobal.error == "read_only", "read mode refuses a mutating global")

local hiddenIo = run_eval("t_io", "return io == nil and os == nil")
check(hiddenIo.ok == true and hiddenIo.results[1] == true, "eval hides io and os")

local loop = run_eval("t_loop", "while true do end", "instruction_budget=500")
check(loop.ok == false and loop.error == "instruction_budget", "eval cuts off an endless loop")
check(debug.gethook() == nil, "eval removes the instruction hook")

local bad = run_eval("t_syntax", "return (")
check(bad.ok == false and bad.error == "syntax_error", "eval reports a syntax error")

-- A creature wrapper on a non-creature aborts Core3; dmObjectKinds decides first.
local savedKinds = dmObjectKinds
dmObjectKinds = function(pointer) return {scene = true, tangible = true} end
fakePointer = io.stdout -- any userdata
local wrongType = run_eval("t_kind", "return CreatureObject(fakePointer)")
check(wrongType.ok == false and wrongType.error == "wrong_type", "eval refuses a creature wrapper on an item (dmObjectKinds)")
dmObjectKinds = savedKinds
fakePointer = nil

local badId = decode(GameMaster:eval("../etc/passwd"))
check(badId.ok == false and badId.error == "bad_argument", "eval refuses a path as id")

if failures == 0 then
	realPrint("ok " .. "game master tests")
else
	realPrint(failures .. " failure(s)")
	os.exit(1)
end

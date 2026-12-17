-- Game master control surface (the module was DungeonMaster until #112;
-- the old name is an alias at the end of this file).
-- Loaded from custom screenplays. The deployed image may replace
-- bin/scripts/custom_scripts/screenplays/screenplays.lua; that file needs:
--   includeFile("../custom_scripts/screenplays/game_master/game_master.lua")
--
-- Why: an agent runs events and helps players on a server with no staff online.
-- What: spawn, move (on the planet, or a player to another planet, #118),
-- combat, groups, items, tagged records, timed events, a sandboxed eval.
-- How: plain screenplay Lua over stock bindings plus the fork's dm* bindings;
-- reference in README.md beside this file, system doc docs/systems/game-master.md.
--
-- Top-level code only defines functions. It does not register observers,
-- events or hooks. Tags, event steps and budgets live in shared memory
-- because each worker thread has its own Lua state.

GameMaster = GameMaster or {}

local TAG_SLOT = "dm_tag"
local KEY_TAGS = "dm:tags"
local KEY_UNDO = "dm:undo"
local KEY_SPAWN_LIMIT = "dm:lim:spawn"
local KEY_ITEM_LIMIT = "dm:lim:item"
local KEY_SPAWN_USED = "dm:used:spawn"
local KEY_ITEM_USED = "dm:used:item"
local DEFAULT_SPAWN_LIMIT = 50
local DEFAULT_ITEM_LIMIT = 50
local DEFAULT_INSTRUCTION_BUDGET = 100000
-- AiAgent.idl movement states. These names are not screenplay globals.
local AI_FOLLOWING = 3
local AI_PATROLLING = 4
local NPC_KILL_DAMAGE = 9999999

local function json_encode(value)
	local kind = type(value)
	if kind == "nil" then
		return "null"
	end
	if kind == "boolean" then
		return value and "true" or "false"
	end
	if kind == "number" then
		if value ~= value or value == math.huge or value == -math.huge then
			return "null"
		end
		if math.type and math.type(value) == "integer" then
			return string.format("%d", value)
		end
		return string.format("%.17g", value)
	end
	if kind == "string" then
		return '"' .. value:gsub('[%z\1-\31\\"]', function(char)
			if char == '"' then return '\\"' end
			if char == '\\' then return '\\\\' end
			if char == '\n' then return '\\n' end
			if char == '\r' then return '\\r' end
			if char == '\t' then return '\\t' end
			return string.format("\\u%04x", string.byte(char))
		end) .. '"'
	end
	if kind ~= "table" then
		return "null"
	end
	local maxIndex = 0
	local object = false
	for key in pairs(value) do
		if type(key) ~= "number" or key < 1 or key % 1 ~= 0 then
			object = true
			break
		end
		if key > maxIndex then
			maxIndex = key
		end
	end
	if not object and maxIndex == #value then
		local parts = {}
		for index = 1, maxIndex do
			parts[index] = json_encode(value[index])
		end
		return "[" .. table.concat(parts, ",") .. "]"
	end
	local parts = {}
	for key, item in pairs(value) do
		if type(key) == "string" then
			parts[#parts + 1] = json_encode(key) .. ":" .. json_encode(item)
		end
	end
	table.sort(parts)
	return "{" .. table.concat(parts, ",") .. "}"
end

local function json_decode(text)
	if type(text) ~= "string" then
		return nil, "bad_json"
	end
	local index = 1
	local function peek()
		return text:sub(index, index)
	end
	local function skip()
		while text:sub(index, index):match("%s") do
			index = index + 1
		end
	end
	local parse_value
	local function parse_string()
		index = index + 1
		local out = {}
		while index <= #text do
			local char = text:sub(index, index)
			if char == '"' then
				index = index + 1
				return table.concat(out)
			end
			if char == "\\" then
				local esc = text:sub(index + 1, index + 1)
				local map = {['"'] = '"', ["\\"] = "\\", ["/"] = "/", b = "\b", f = "\f", n = "\n", r = "\r", t = "\t"}
				if map[esc] then
					out[#out + 1] = map[esc]
					index = index + 2
				elseif esc == "u" then
					local hex = text:sub(index + 2, index + 5)
					out[#out + 1] = string.char(tonumber(hex, 16) or 0)
					index = index + 6
				else
					return nil, "bad_json"
				end
			else
				out[#out + 1] = char
				index = index + 1
			end
		end
		return nil, "bad_json"
	end
	local function parse_number()
		local start = index
		if peek() == "-" then
			index = index + 1
		end
		while peek():match("%d") do
			index = index + 1
		end
		if peek() == "." then
			index = index + 1
			while peek():match("%d") do
				index = index + 1
			end
		end
		return tonumber(text:sub(start, index - 1))
	end
	local function parse_array()
		index = index + 1
		local array = {}
		skip()
		if peek() == "]" then
			index = index + 1
			return array
		end
		while true do
			skip()
			local value, err = parse_value()
			if err then
				return nil, err
			end
			array[#array + 1] = value
			skip()
			local token = peek()
			index = index + 1
			if token == "]" then
				return array
			end
			if token ~= "," then
				return nil, "bad_json"
			end
		end
	end
	local function parse_object()
		index = index + 1
		local object = {}
		skip()
		if peek() == "}" then
			index = index + 1
			return object
		end
		while true do
			skip()
			if peek() ~= '"' then
				return nil, "bad_json"
			end
			local key, err = parse_string()
			if err then
				return nil, err
			end
			skip()
			if peek() ~= ":" then
				return nil, "bad_json"
			end
			index = index + 1
			skip()
			local value
			value, err = parse_value()
			if err then
				return nil, err
			end
			object[key] = value
			skip()
			local token = peek()
			index = index + 1
			if token == "}" then
				return object
			end
			if token ~= "," then
				return nil, "bad_json"
			end
		end
	end
	parse_value = function()
		skip()
		local token = peek()
		if token == '"' then
			return parse_string()
		end
		if token == "{" then
			return parse_object()
		end
		if token == "[" then
			return parse_array()
		end
		if token == "t" and text:sub(index, index + 3) == "true" then
			index = index + 4
			return true
		end
		if token == "f" and text:sub(index, index + 4) == "false" then
			index = index + 5
			return false
		end
		if token == "n" and text:sub(index, index + 3) == "null" then
			index = index + 4
			return nil
		end
		if token == "-" or token:match("%d") then
			return parse_number()
		end
		return nil, "bad_json"
	end
	local value, err = parse_value()
	if err then
		return nil, err
	end
	return value
end

GameMaster.json = {encode = json_encode, decode = json_decode}

local function finish(payload)
	if type(payload) ~= "table" then
		payload = {ok = false, error = "bad_result"}
	end
	if payload.ok == nil then
		payload.ok = payload.error == nil
	end
	local text = json_encode(payload)
	print("DM " .. text)
	return text
end

local function unescape(value)
	if type(value) ~= "string" then
		return value
	end
	local out = {}
	local index = 1
	while index <= #value do
		local four = value:sub(index, index + 2)
		local lower = four:lower()
		if lower == "%25" then
			out[#out + 1] = "%"
			index = index + 3
		elseif lower == "%3a" then
			out[#out + 1] = ":"
			index = index + 3
		elseif lower == "%7c" then
			out[#out + 1] = "|"
			index = index + 3
		elseif lower == "%3b" then
			out[#out + 1] = ";"
			index = index + 3
		else
			out[#out + 1] = value:sub(index, index)
			index = index + 1
		end
	end
	return table.concat(out)
end

local function flag(value)
	if type(value) == "boolean" then
		return value
	end
	if type(value) == "number" then
		return value ~= 0
	end
	if type(value) ~= "string" or value == "" then
		return false
	end
	value = value:lower()
	return value == "1" or value == "true" or value == "yes"
end

local function blank(value)
	return value == nil or value == ""
end

local function id_string(value)
	if type(value) == "number" then
		return string.format("%d", value)
	end
	return tostring(value)
end

local function sm_get(key)
	if type(readStringSharedMemory) ~= "function" then
		return ""
	end
	return readStringSharedMemory(key) or ""
end

local function sm_set(key, value)
	if type(writeStringSharedMemory) == "function" then
		writeStringSharedMemory(key, value)
	end
end

local function sm_del(key)
	if type(deleteStringSharedMemory) == "function" then
		deleteStringSharedMemory(key)
	end
end

local function mem_get(key)
	if type(readSharedMemory) ~= "function" then
		return 0
	end
	return tonumber(readSharedMemory(key)) or 0
end

local function mem_set(key, value)
	if type(writeSharedMemory) == "function" then
		writeSharedMemory(key, value)
	end
end

local function read_tags()
	if type(readStringVectorSharedMemory) ~= "function" then
		return {}
	end
	local tags = readStringVectorSharedMemory(KEY_TAGS)
	if type(tags) ~= "table" then
		return {}
	end
	return tags
end

local function write_tags(tags)
	if type(writeStringVectorSharedMemory) == "function" then
		writeStringVectorSharedMemory(KEY_TAGS, tags)
	end
end

local function rec_key(tag)
	return "dm:rec:" .. tag
end

local function oid_key(id)
	return "dm:oid:" .. id_string(id)
end

local function ev_key(id)
	return "dm:ev:" .. id
end

local function read_record(tag)
	local raw = sm_get(rec_key(tag))
	if raw == "" then
		return nil
	end
	return json_decode(raw)
end

local function write_record(tag, record)
	sm_set(rec_key(tag), json_encode(record))
	sm_set(oid_key(record.id), tag)
	local tags = read_tags()
	local found = false
	for _, existing in ipairs(tags) do
		if existing == tag then
			found = true
			break
		end
	end
	if not found then
		tags[#tags + 1] = tag
		write_tags(tags)
	end
end

local function drop_record(tag)
	local record = read_record(tag)
	if record and record.id then
		sm_del(oid_key(record.id))
	end
	sm_del(rec_key(tag))
	local kept = {}
	for _, existing in ipairs(read_tags()) do
		if existing ~= tag then
			kept[#kept + 1] = existing
		end
	end
	write_tags(kept)
	return record
end

local function limit_of(key, defaultValue)
	local number = tonumber(sm_get(key))
	if number == nil then
		return defaultValue
	end
	return number
end

local function raise_limit(key, defaultValue, requested)
	requested = tonumber(requested)
	if requested == nil then
		return limit_of(key, defaultValue)
	end
	local current = limit_of(key, defaultValue)
	if requested > current then
		sm_set(key, tostring(requested))
		return requested
	end
	return current
end

function GameMaster:_charge(kind)
	local limitKey = kind == "item" and KEY_ITEM_LIMIT or KEY_SPAWN_LIMIT
	local usedKey = kind == "item" and KEY_ITEM_USED or KEY_SPAWN_USED
	local defaultLimit = kind == "item" and DEFAULT_ITEM_LIMIT or DEFAULT_SPAWN_LIMIT
	local budget = self._callBudget
	if budget and (budget[kind] or 0) <= 0 then
		return false
	end
	local used = mem_get(usedKey)
	if used >= limit_of(limitKey, defaultLimit) then
		return false
	end
	if budget then
		budget[kind] = budget[kind] - 1
	end
	mem_set(usedKey, used + 1)
	return true
end

function GameMaster:_release(kind)
	local usedKey = kind == "item" and KEY_ITEM_USED or KEY_SPAWN_USED
	local used = mem_get(usedKey)
	if used > 0 then
		mem_set(usedKey, used - 1)
	end
end

local function audit(action, fields)
	if type(logLua) ~= "function" then
		return
	end
	fields.action = action
	logLua(3, "dm " .. json_encode(fields))
end

-- The height to use outdoors: the given one, or the ground at x, y when it is
-- left out or "auto". Inside a cell (parent ~= 0) a height is required.
local function resolve_z(raw, x, y, zoneName, parent)
	local given = tonumber(raw)
	if given ~= nil then
		return given
	end
	if (parent or 0) ~= 0 then
		return nil
	end
	if (raw == nil or raw == "" or raw == "auto") and x ~= nil and y ~= nil and zoneName ~= nil and type(getWorldFloor) == "function" then
		local ok, floor = pcall(getWorldFloor, x, y, zoneName)
		if ok and type(floor) == "number" then
			return floor
		end
	end
	return nil
end

local function scene_of(pointer)
	if pointer == nil or type(SceneObject) ~= "function" then
		return nil
	end
	local ok, object = pcall(SceneObject, pointer)
	if not ok then
		return nil
	end
	return object
end

local function pointer_id(pointer)
	local object = scene_of(pointer)
	if object == nil or type(object.getObjectID) ~= "function" then
		return nil
	end
	local id = object:getObjectID()
	if id == nil then
		return nil
	end
	return id_string(id), object
end

local function tag_object(pointer, tag)
	if type(TangibleObject) ~= "function" or pointer == nil then
		return
	end
	local ok, object = pcall(TangibleObject, pointer)
	if ok and object ~= nil and type(object.setLuaStringData) == "function" then
		object:setLuaStringData(TAG_SLOT, tag)
	end
end

local function object_is_tagged(id)
	if id == nil then
		return false
	end
	local tag = sm_get(oid_key(id))
	return tag ~= nil and tag ~= ""
end

local function resolve_id(id)
	if type(getSceneObject) ~= "function" then
		return nil, "not_available", {binding = "getSceneObject"}
	end
	local number = tonumber(id)
	if number == nil then
		return nil, "bad_argument", {field = "id"}
	end
	local pointer = getSceneObject(number)
	if pointer == nil then
		return nil, "object_not_found", {id = id_string(number)}
	end
	local found = pointer_id(pointer) or id_string(number)
	return pointer, nil, {id = found, tag = sm_get(oid_key(found))}
end

local function resolve_tag(tag)
	tag = unescape(tag)
	local record = read_record(tag)
	if record == nil or record.id == nil then
		return nil, "object_not_found", {tag = tag}
	end
	local pointer, err, info = resolve_id(record.id)
	if pointer == nil then
		return nil, err, info
	end
	info.tag = tag
	info.record = record
	return pointer, nil, info
end

local function resolve_player(name)
	name = unescape(name)
	if type(getPlayerByName) ~= "function" then
		return nil, "not_available", {binding = "getPlayerByName"}
	end
	if blank(name) then
		return nil, "bad_argument", {field = "player"}
	end
	local pointer = getPlayerByName(name)
	if pointer == nil then
		return nil, "player_not_loaded", {name = name}
	end
	local id = pointer_id(pointer)
	return pointer, nil, {id = id, name = name, player = true}
end

local function resolve(spec)
	if type(spec) == "table" then
		if spec.player ~= nil then
			return resolve_player(spec.player)
		end
		if spec.id ~= nil then
			return resolve_id(spec.id)
		end
		if spec.tag ~= nil then
			return resolve_tag(spec.tag)
		end
		if spec.ref ~= nil then
			return resolve(spec.ref)
		end
		return nil, "bad_argument", {field = "ref"}
	end
	if type(spec) ~= "string" or spec == "" then
		return nil, "bad_argument", {field = "ref"}
	end
	spec = unescape(spec)
	if spec:sub(1, 3) == "id=" then
		return resolve_id(spec:sub(4))
	end
	if spec:sub(1, 4) == "tag=" then
		return resolve_tag(spec:sub(5))
	end
	if spec:sub(1, 7) == "player=" then
		return resolve_player(spec:sub(8))
	end
	if spec:match("^%d+$") then
		return resolve_id(spec)
	end
	local pointer, err, info = resolve_tag(spec)
	if pointer ~= nil then
		return pointer, nil, info
	end
	if err == "object_not_found" then
		return resolve_player(spec)
	end
	return nil, err, info
end

local function with_ref(spec)
	local pointer, err, info = resolve(spec)
	if pointer == nil then
		local payload = info or {}
		payload.error = err
		return nil, payload
	end
	return pointer, nil, info or {}
end

local function creature_of(pointer)
	if type(CreatureObject) ~= "function" then
		return nil
	end
	local ok, object = pcall(CreatureObject, pointer)
	if not ok then
		return nil
	end
	return object
end

local function agent_of(pointer)
	if type(AiAgent) ~= "function" then
		return nil
	end
	local ok, object = pcall(AiAgent, pointer)
	if not ok then
		return nil
	end
	return object
end

local function is_ai(pointer)
	local object = scene_of(pointer)
	return object ~= nil and type(object.isAiAgent) == "function" and object:isAiAgent()
end

local function is_player(pointer)
	local object = scene_of(pointer)
	return object ~= nil and type(object.isPlayerCreature) == "function" and object:isPlayerCreature()
end

local function position_of(pointer)
	local object = scene_of(pointer)
	if object == nil then
		return nil
	end
	return {
		x = object:getWorldPositionX(),
		z = object:getWorldPositionZ(),
		y = object:getWorldPositionY(),
		parent = object:getParentID(),
	}
end

-- The position inside the object's cell (the world position outdoors).
local function local_position_of(pointer)
	local object = scene_of(pointer)
	if object == nil or type(object.getPositionX) ~= "function" then
		return nil
	end
	return {
		x = object:getPositionX(),
		z = object:getPositionZ(),
		y = object:getPositionY(),
		parent = object:getParentID(),
	}
end

local function store_undo(record)
	sm_set(KEY_UNDO, json_encode(record))
end

local function read_undo()
	local raw = sm_get(KEY_UNDO)
	if raw == "" then
		return nil
	end
	return json_decode(raw)
end

function GameMaster:_spawn(spec)
	local kind = spec.kind
	if blank(kind) then
		kind = "mobile"
	end
	kind = unescape(kind)
	if kind ~= "mobile" and kind ~= "object" then
		return {ok = false, error = "bad_argument", field = "kind"}
	end
	local zone = unescape(spec.zone)
	local template = unescape(spec.template)
	local spawnZ = resolve_z(spec.z, tonumber(spec.x), tonumber(spec.y), zone, tonumber(spec.parent) or 0)
	if blank(zone) or blank(template) or tonumber(spec.x) == nil or spawnZ == nil or tonumber(spec.y) == nil then
		return {ok = false, error = "bad_argument", field = "spawn"}
	end
	local payload = {
		action = "spawn",
		kind = kind,
		zone = zone,
		template = template,
		x = tonumber(spec.x),
		z = spawnZ,
		y = tonumber(spec.y),
		heading = tonumber(spec.heading) or 0,
		parent = tonumber(spec.parent) or 0,
	}
	if flag(spec.dry) then
		payload.ok = true
		payload.dry = true
		audit("spawn", payload)
		return payload
	end
	if not self:_charge("spawn") then
		return {ok = false, error = "budget_exceeded", kind = "spawn", action = "spawn"}
	end
	local pointer
	if kind == "object" then
		if type(spawnSceneObject) ~= "function" then
			self:_release("spawn")
			return {ok = false, error = "not_available", binding = "spawnSceneObject", action = "spawn"}
		end
		pointer = spawnSceneObject(zone, template, payload.x, payload.z, payload.y, payload.parent, payload.heading)
	else
		if type(spawnMobile) ~= "function" then
			self:_release("spawn")
			return {ok = false, error = "not_available", binding = "spawnMobile", action = "spawn"}
		end
		pointer = spawnMobile(zone, template, tonumber(spec.respawn) or 0, payload.x, payload.z, payload.y, payload.heading, payload.parent)
	end
	if pointer == nil then
		self:_release("spawn")
		return {ok = false, error = "spawn_failed", action = "spawn", template = template, zone = zone}
	end
	local id = pointer_id(pointer)
	local tag = unescape(spec.tag)
	if blank(tag) then
		tag = "dm" .. tostring(id)
	end
	local record = {
		id = id,
		zone = zone,
		template = template,
		kind = kind,
		event = unescape(spec.event) or "",
		counted = true,
	}
	write_record(tag, record)
	tag_object(pointer, tag)
	payload.ok = true
	payload.id = id
	payload.tag = tag
	audit("spawn", {tag = tag, id = id, zone = zone, template = template, kind = kind})
	return payload
end

function GameMaster:_despawn(spec)
	local pointer, err = with_ref(spec)
	if pointer == nil then
		err.action = "despawn"
		return err
	end
	local id = pointer_id(pointer)
	local tag = sm_get(oid_key(id))
	local record = (tag ~= "" and read_record(tag)) or nil
	local database = flag(spec.database) or flag(spec.destructive)
	if database and not object_is_tagged(id) and not flag(spec.destructive) then
		return {ok = false, error = "destructive_refused", action = "despawn", id = id}
	end
	if flag(spec.dry) then
		return {ok = true, dry = true, action = "despawn", id = id, tag = tag ~= "" and tag or nil, database = database}
	end
	if is_ai(pointer) then
		-- doDespawn leaves the creature on its opponents' defender lists, so they
		-- stay in combat and cannot log out (#126). forcePeace (CombatManager)
		-- takes it off each opponent's list, and an opponent whose list empties
		-- leaves combat. It runs as a task; the creature's own list is still
		-- there after the despawn, so the order is safe.
		if type(forcePeace) == "function" then
			forcePeace(pointer)
		end
		local agent = agent_of(pointer)
		if agent and type(agent.doDespawn) == "function" then
			agent:doDespawn()
		end
	else
		local object = scene_of(pointer)
		if object and type(object.destroyObjectFromWorld) == "function" then
			object:destroyObjectFromWorld()
		end
	end
	if database then
		local object = scene_of(pointer)
		if object and type(object.destroyObjectFromDatabase) == "function" then
			object:destroyObjectFromDatabase()
		end
	end
	if record and record.counted then
		self:_release(record.kind == "item" and "item" or "spawn")
	end
	if tag ~= "" then
		drop_record(tag)
	end
	audit("despawn", {id = id, tag = tag, database = database})
	return {ok = true, action = "despawn", id = id, tag = tag ~= "" and tag or nil, database = database}
end

local function zone_of(pointer)
	local object = scene_of(pointer)
	if object == nil or type(object.getZoneName) ~= "function" then
		return nil
	end
	local ok, name = pcall(function() return object:getZoneName() end)
	if ok and type(name) == "string" and name ~= "" then
		return name
	end
	return nil
end

-- A move to another planet is for a player who is in the world and online:
-- switchZone on an offline or link-dead character would put it in the world.
local function player_online(pointer)
	if not is_player(pointer) then
		return false
	end
	local creature = creature_of(pointer)
	if creature == nil or type(creature.getPlayerObject) ~= "function" or type(PlayerObject) ~= "function" then
		return false
	end
	local okGhost, ghost = pcall(function() return creature:getPlayerObject() end)
	if not okGhost or ghost == nil then
		return false
	end
	local okOnline, online = pcall(function() return PlayerObject(ghost):isOnline() end)
	return okOnline and online == true
end

-- zone is set only when the move changes planet (or undoes such a move):
-- then the engine's switchZone moves the player, as stock screenplays do.
-- Without it the move stays on the planet with teleport, as before.
local function apply_move(pointer, pos, zone)
	local object = scene_of(pointer)
	if object == nil then
		return false
	end
	if zone ~= nil and zone ~= zone_of(pointer) then
		if type(object.switchZone) ~= "function" then
			return false
		end
		object:switchZone(zone, pos.x, pos.z, pos.y, pos.parent or 0)
		return true
	end
	if type(object.teleport) ~= "function" then
		return false
	end
	object:teleport(pos.x, pos.z, pos.y, pos.parent or 0)
	return true
end

-- The zone of a move to another planet, or nil when the move stays on the
-- planet. Returns nil, error payload when the zone is refused.
local function cross_zone(pointer, raw)
	local zone = unescape(raw)
	if blank(zone) then
		return nil
	end
	if type(zone) ~= "string" or not zone:match("^[%w_]+$") or zone:find("space", 1, true) then
		return nil, {ok = false, error = "bad_argument", field = "zone", action = "move"}
	end
	local current = zone_of(pointer)
	if zone == current then
		return nil
	end
	if type(isZoneEnabled) ~= "function" then
		return nil, {ok = false, error = "not_available", binding = "isZoneEnabled", action = "move"}
	end
	local okEnabled, enabled = pcall(isZoneEnabled, zone)
	if not okEnabled or enabled ~= true then
		return nil, {ok = false, error = "zone_not_loaded", zone = zone, action = "move"}
	end
	if not is_player(pointer) then
		return nil, {ok = false, error = "players_only", action = "move"}
	end
	if current == nil or not player_online(pointer) then
		return nil, {ok = false, error = "player_not_online", action = "move"}
	end
	return zone
end

function GameMaster:_move(spec)
	local pointer, err, info = with_ref(spec)
	if pointer == nil then
		err.action = "move"
		return err
	end
	local previous = position_of(pointer)
	if previous == nil then
		return {ok = false, error = "object_not_found", action = "move"}
	end
	if flag(spec.undo) then
		local undo = read_undo()
		if undo == nil or undo.action ~= "move" or id_string(undo.id) ~= id_string(info.id or pointer_id(pointer)) then
			return {ok = false, error = "nothing_to_undo", action = "move"}
		end
		-- undo.zone is set only when the stored move changed planet.
		if undo.zone ~= nil and undo.zone ~= zone_of(pointer) and not player_online(pointer) then
			return {ok = false, error = "player_not_online", action = "move"}
		end
		if not flag(spec.dry) then
			apply_move(pointer, undo.previous, undo.zone)
			sm_del(KEY_UNDO)
		end
		audit("move", {undo = true, id = undo.id, previous = previous, restore = undo.previous, zone = undo.zone, dry = flag(spec.dry)})
		return {ok = true, action = "move", undo = true, dry = flag(spec.dry) or nil, id = undo.id, previous = previous, restored = undo.previous, zone = undo.zone}
	end
	local currentZone = zone_of(pointer)
	local newZone, zoneErr = cross_zone(pointer, spec.zone)
	if zoneErr ~= nil then
		return zoneErr
	end
	-- On another planet the old cell means nothing: outdoors unless a cell is given.
	local moveParent = tonumber(spec.parent) or (newZone == nil and previous.parent) or 0
	local moveZ = resolve_z(spec.z, tonumber(spec.x), tonumber(spec.y), newZone or currentZone, moveParent)
	if tonumber(spec.x) == nil or moveZ == nil or tonumber(spec.y) == nil then
		return {ok = false, error = "bad_argument", field = "position", action = "move"}
	end
	local target = {
		x = tonumber(spec.x),
		z = moveZ,
		y = tonumber(spec.y),
		parent = moveParent,
	}
	if flag(spec.dry) then
		audit("move", {dry = true, id = info.id, previous = previous, target = target, zone = newZone, from = newZone and currentZone})
		return {ok = true, dry = true, action = "move", id = info.id, previous = previous, target = target, zone = newZone, from = newZone and currentZone}
	end
	-- The undo record keeps the planet to go back to when this move leaves it,
	-- and inside a cell the position in that cell (switchZone takes it so).
	local back = previous
	if newZone ~= nil and (previous.parent or 0) ~= 0 then
		back = local_position_of(pointer) or previous
	end
	if not apply_move(pointer, target, newZone) then
		return {ok = false, error = "move_failed", action = "move", id = info.id}
	end
	store_undo({action = "move", id = info.id, tag = info.tag, previous = back, zone = newZone and currentZone})
	audit("move", {id = info.id, tag = info.tag, previous = previous, target = target, zone = newZone, from = newZone and currentZone})
	return {ok = true, action = "move", id = info.id, tag = info.tag, previous = previous, zone = newZone, from = newZone and currentZone}
end

function GameMaster:_follow(spec)
	local pointer, err, info = with_ref(spec)
	if pointer == nil then
		err.action = "follow"
		return err
	end
	local target, targetErr = with_ref(spec.target or spec.targetRef or spec[1])
	if spec.target == nil and spec.targetRef == nil and type(spec.ref) ~= "nil" then
		-- target is a separate field; console passes spec.target already.
	end
	if target == nil then
		targetErr.action = "follow"
		return targetErr
	end
	if not is_ai(pointer) then
		return {ok = false, error = "not_ai", action = "follow", id = info.id}
	end
	if flag(spec.dry) then
		return {ok = true, dry = true, action = "follow", id = info.id, target = pointer_id(target)}
	end
	local agent = agent_of(pointer)
	agent:setFollowObject(target)
	if type(agent.storeFollowObject) == "function" then
		agent:storeFollowObject()
	end
	if type(agent.setMovementState) == "function" then
		agent:setMovementState(AI_FOLLOWING)
	end
	audit("follow", {id = info.id, target = pointer_id(target)})
	return {ok = true, action = "follow", id = info.id, target = pointer_id(target), movement = AI_FOLLOWING}
end

local function parse_points(text)
	local points = {}
	if type(text) ~= "string" or text == "" then
		return points
	end
	for piece in unescape(text):gmatch("[^;]+") do
		local x, z, y = piece:match("^%s*([^,]+),%s*([^,]+),%s*([^,]+)%s*$")
		if x == nil then
			return nil
		end
		points[#points + 1] = {x = tonumber(x), z = tonumber(z), y = tonumber(y)}
	end
	return points
end

function GameMaster:_patrol(spec)
	local pointer, err, info = with_ref(spec)
	if pointer == nil then
		err.action = "patrol"
		return err
	end
	if not is_ai(pointer) then
		return {ok = false, error = "not_ai", action = "patrol", id = info.id}
	end
	local points = spec.points
	if type(points) == "string" then
		points = parse_points(points)
	end
	if type(points) ~= "table" or #points == 0 then
		return {ok = false, error = "bad_argument", field = "points", action = "patrol"}
	end
	if flag(spec.dry) then
		return {ok = true, dry = true, action = "patrol", id = info.id, points = #points}
	end
	local agent = agent_of(pointer)
	if type(agent.setFollowObject) == "function" then
		agent:setFollowObject(nil)
	end
	if type(agent.clearPatrolPoints) == "function" then
		agent:clearPatrolPoints()
	end
	for _, point in ipairs(points) do
		if point.x == nil or point.z == nil or point.y == nil then
			return {ok = false, error = "bad_argument", field = "points", action = "patrol"}
		end
		agent:addPatrolPoint(point.x, point.z, point.y, nil)
	end
	if type(agent.setMovementState) == "function" then
		agent:setMovementState(AI_PATROLLING)
	end
	audit("patrol", {id = info.id, points = #points})
	return {ok = true, action = "patrol", id = info.id, points = #points, movement = AI_PATROLLING}
end

function GameMaster:_attack(spec)
	local pointer, err, info = with_ref(spec)
	if pointer == nil then
		err.action = "attack"
		return err
	end
	local target, targetErr = with_ref({ref = spec.target or spec.targetRef})
	if target == nil then
		targetErr.action = "attack"
		return targetErr
	end
	if flag(spec.dry) then
		return {ok = true, dry = true, action = "attack", id = info.id, target = pointer_id(target)}
	end
	local creature = creature_of(pointer)
	if is_ai(pointer) then
		-- setDefender alone marks the target without starting a fight; Core3's
		-- screenplays start one with engageCombat.
		local agent = agent_of(pointer)
		if agent ~= nil then
			agent:setDefender(target)
		end
		if creature ~= nil and type(creature.engageCombat) == "function" then
			creature:engageCombat(target)
			audit("attack", {id = info.id, target = pointer_id(target), method = "engageCombat"})
			return {ok = true, action = "attack", id = info.id, target = pointer_id(target), method = "engageCombat"}
		end
		audit("attack", {id = info.id, target = pointer_id(target), method = "setDefender"})
		return {ok = true, action = "attack", id = info.id, target = pointer_id(target), method = "setDefender"}
	end
	if creature == nil or type(creature.engageCombat) ~= "function" then
		return {ok = false, error = "not_available", binding = "engageCombat", action = "attack"}
	end
	creature:engageCombat(target)
	audit("attack", {id = info.id, target = pointer_id(target), method = "engageCombat"})
	return {ok = true, action = "attack", id = info.id, target = pointer_id(target), method = "engageCombat"}
end

function GameMaster:_say(spec)
	local pointer, err, info = with_ref(spec)
	if pointer == nil then
		err.action = "say"
		return err
	end
	local text = unescape(spec.text)
	if text == nil or text == "" then
		return {ok = false, error = "bad_argument", field = "text", action = "say"}
	end
	if type(spatialChat) ~= "function" then
		return {ok = false, error = "not_available", binding = "spatialChat", action = "say"}
	end
	if not flag(spec.dry) then
		spatialChat(pointer, text)
	end
	audit("say", {id = info.id, text = text, dry = flag(spec.dry)})
	return {ok = true, action = "say", id = info.id, dry = flag(spec.dry) or nil}
end

local function credit_balance(pointer)
	local creature = creature_of(pointer)
	if creature == nil or type(creature.getCashCredits) ~= "function" then
		return nil, creature
	end
	return tonumber(creature:getCashCredits()) or 0, creature
end

local function restore_credits(pointer, previous)
	local now, creature = credit_balance(pointer)
	if now == nil then
		return false
	end
	local diff = previous - now
	if diff > 0 then
		creature:addCashCredits(diff, true)
	elseif diff < 0 then
		creature:subtractCashCredits(-diff)
	end
	return true
end

function GameMaster:_give(spec)
	local pointer, err, info = with_ref(spec)
	if pointer == nil then
		err.action = "give"
		return err
	end
	if flag(spec.undo) then
		local undo = read_undo()
		if undo == nil or undo.action ~= "credits" or id_string(undo.id) ~= id_string(info.id) then
			return {ok = false, error = "nothing_to_undo", action = "give"}
		end
		if not flag(spec.dry) then
			restore_credits(pointer, undo.previous)
			sm_del(KEY_UNDO)
		end
		audit("give", {undo = true, id = info.id, previous = undo.previous, dry = flag(spec.dry)})
		return {ok = true, action = "give", undo = true, id = info.id, restored = undo.previous, dry = flag(spec.dry) or nil}
	end
	local credits = tonumber(spec.credits)
	if credits ~= nil then
		local previous, creature = credit_balance(pointer)
		if creature == nil then
			return {ok = false, error = "not_available", binding = "addCashCredits", action = "give"}
		end
		if flag(spec.dry) then
			return {ok = true, dry = true, action = "give", id = info.id, credits = credits, previous = previous}
		end
		creature:addCashCredits(credits, true)
		store_undo({action = "credits", id = info.id, previous = previous, delta = credits})
		audit("give", {id = info.id, credits = credits, previous = previous})
		return {ok = true, action = "give", id = info.id, credits = credits, previous = previous}
	end
	local template = unescape(spec.template)
	if blank(template) then
		return {ok = false, error = "bad_argument", field = "template", action = "give"}
	end
	if flag(spec.dry) then
		return {ok = true, dry = true, action = "give", id = info.id, template = template}
	end
	if not self:_charge("item") then
		return {ok = false, error = "budget_exceeded", kind = "item", action = "give"}
	end
	local inventory = scene_of(pointer)
	inventory = inventory and inventory:getSlottedObject("inventory")
	if inventory == nil or type(giveItem) ~= "function" then
		self:_release("item")
		return {ok = false, error = "not_available", binding = "giveItem", action = "give"}
	end
	local item = giveItem(inventory, template, -1)
	if item == nil then
		self:_release("item")
		return {ok = false, error = "give_failed", action = "give", template = template}
	end
	local itemId = pointer_id(item)
	local tag = unescape(spec.itemTag or spec.tag)
	if not blank(tag) and tag ~= info.tag then
		write_record(tag, {id = itemId, zone = "", template = template, kind = "item", event = unescape(spec.event) or "", counted = true})
		tag_object(item, tag)
	end
	audit("give", {id = info.id, template = template, item = itemId})
	return {ok = true, action = "give", id = info.id, item = itemId, template = template, tag = tag}
end

function GameMaster:_take(spec)
	local pointer, err, info = with_ref(spec)
	if pointer == nil then
		err.action = "take"
		return err
	end
	if flag(spec.undo) then
		local undo = read_undo()
		if undo == nil or undo.action ~= "credits" or id_string(undo.id) ~= id_string(info.id) then
			return {ok = false, error = "nothing_to_undo", action = "take"}
		end
		if not flag(spec.dry) then
			restore_credits(pointer, undo.previous)
			sm_del(KEY_UNDO)
		end
		audit("take", {undo = true, id = info.id, previous = undo.previous, dry = flag(spec.dry)})
		return {ok = true, action = "take", undo = true, id = info.id, restored = undo.previous, dry = flag(spec.dry) or nil}
	end
	local credits = tonumber(spec.credits)
	if credits ~= nil then
		local previous, creature = credit_balance(pointer)
		if creature == nil then
			return {ok = false, error = "not_available", binding = "subtractCashCredits", action = "take"}
		end
		if previous < credits then
			return {ok = false, error = "not_enough_credits", action = "take", id = info.id, previous = previous, credits = credits}
		end
		if flag(spec.dry) then
			return {ok = true, dry = true, action = "take", id = info.id, credits = credits, previous = previous}
		end
		creature:subtractCashCredits(credits)
		store_undo({action = "credits", id = info.id, previous = previous, delta = -credits})
		audit("take", {id = info.id, credits = credits, previous = previous})
		return {ok = true, action = "take", id = info.id, credits = credits, previous = previous}
	end
	local template = unescape(spec.template)
	local itemId = spec.item or spec.itemId
	local inventoryHolder = scene_of(pointer)
	local inventory = inventoryHolder and inventoryHolder:getSlottedObject("inventory")
	if inventory == nil then
		return {ok = false, error = "not_available", binding = "getSlottedObject", action = "take"}
	end
	local size = inventory:getContainerObjectsSize()
	local found
	for index = 0, size - 1 do
		local item = inventory:getContainerObject(index)
		local object = scene_of(item)
		if object ~= nil then
			local matches = false
			if itemId ~= nil and id_string(object:getObjectID()) == id_string(itemId) then
				matches = true
			end
			if template ~= nil and template ~= "" and object:getTemplateObjectPath() == template then
				matches = true
			end
			if matches then
				found = object
				break
			end
		end
	end
	if found == nil then
		return {ok = false, error = "object_not_found", action = "take", template = template}
	end
	local foundId = id_string(found:getObjectID())
	local database = flag(spec.database)
	if database and not object_is_tagged(foundId) and not flag(spec.destructive) then
		return {ok = false, error = "destructive_refused", action = "take", id = foundId}
	end
	if flag(spec.dry) then
		return {ok = true, dry = true, action = "take", id = info.id, item = foundId}
	end
	found:destroyObjectFromWorld()
	if database then
		found:destroyObjectFromDatabase()
	end
	local itemTag = sm_get(oid_key(foundId))
	if itemTag ~= "" then
		local record = read_record(itemTag)
		if record and record.counted then
			self:_release("item")
		end
		drop_record(itemTag)
	end
	audit("take", {id = info.id, item = foundId, template = template})
	return {ok = true, action = "take", id = info.id, item = foundId}
end

function GameMaster:_kill(spec)
	local pointer, err, info = with_ref(spec)
	if pointer == nil then
		err.action = "kill"
		return err
	end
	if is_player(pointer) then
		if type(dmKill) ~= "function" then
			return {ok = false, error = "not_available", binding = "dmKill", action = "kill", id = info.id}
		end
		if not flag(spec.dry) then
			local done, why = dmKill(pointer)
			if done == false then
				return {ok = false, error = why or "refused", binding = "dmKill", action = "kill", id = info.id}
			end
		end
		audit("kill", {id = info.id, method = "dmKill", dry = flag(spec.dry)})
		return {ok = true, action = "kill", id = info.id, method = "dmKill", dry = flag(spec.dry) or nil}
	end
	local creature = creature_of(pointer)
	if creature == nil or type(creature.inflictDamage) ~= "function" then
		return {ok = false, error = "not_available", binding = "inflictDamage", action = "kill"}
	end
	if not flag(spec.dry) then
		-- NPC only. Players wait for dmKill. inflictDamage locks the victim and cross-locks the attacker.
		creature:inflictDamage(pointer, 0, NPC_KILL_DAMAGE, 1)
	end
	audit("kill", {id = info.id, method = "inflictDamage", dry = flag(spec.dry)})
	return {ok = true, action = "kill", id = info.id, method = "inflictDamage", dry = flag(spec.dry) or nil}
end

function GameMaster:_revive(spec)
	local pointer, err, info = with_ref(spec)
	if pointer == nil then
		err.action = "revive"
		return err
	end
	if type(dmRevive) ~= "function" then
		return {ok = false, error = "not_available", binding = "dmRevive", action = "revive", id = info.id}
	end
	if flag(spec.dry) then
		return {ok = true, dry = true, action = "revive", id = info.id, method = "dmRevive"}
	end
	local done, why = dmRevive(pointer)
	if done == false then
		return {ok = false, error = why or "refused", binding = "dmRevive", action = "revive", id = info.id}
	end
	audit("revive", {id = info.id, method = "dmRevive"})
	return {ok = true, action = "revive", id = info.id, method = "dmRevive"}
end

function GameMaster:_buff(spec, binding)
	local pointer, err, info = with_ref(spec)
	if pointer == nil then
		err.action = binding == "dmRemoveBuff" and "clearBuff" or "buff"
		return err
	end
	local name = unescape(spec.name or spec.buff)
	if blank(name) then
		return {ok = false, error = "bad_argument", field = "name", action = binding}
	end
	if type(_G[binding]) ~= "function" then
		return {ok = false, error = "not_available", binding = binding, action = binding == "dmRemoveBuff" and "clearBuff" or "buff", id = info.id}
	end
	local action = binding == "dmRemoveBuff" and "clearBuff" or "buff"
	if not flag(spec.dry) then
		local done, why = _G[binding](pointer, name)
		if done == false then
			return {ok = false, error = why or "refused", binding = binding, action = action, id = info.id, name = name}
		end
	end
	audit(action, {id = info.id, name = name, binding = binding, dry = flag(spec.dry)})
	return {ok = true, action = action, id = info.id, name = name, method = binding, dry = flag(spec.dry) or nil}
end

function GameMaster:_group(spec)
	local leader, leaderErr, leaderInfo = with_ref(spec.leader or spec.ref)
	if leader == nil then
		leaderErr.action = "group"
		return leaderErr
	end
	local member, memberErr = with_ref(spec.member or spec.target)
	if member == nil then
		memberErr.action = "group"
		return memberErr
	end
	if type(forceGroupJoin) ~= "function" then
		return {ok = false, error = "not_available", binding = "forceGroupJoin", action = "group"}
	end
	if flag(spec.dry) then
		return {ok = true, dry = true, action = "group", leader = leaderInfo.id, member = pointer_id(member)}
	end
	local joined = forceGroupJoin(leader, member)
	if not joined then
		return {ok = false, error = "group_failed", action = "group", leader = leaderInfo.id, member = pointer_id(member)}
	end
	audit("group", {leader = leaderInfo.id, member = pointer_id(member)})
	return {ok = true, action = "group", leader = leaderInfo.id, member = pointer_id(member)}
end

function GameMaster:_ungroup(spec)
	local pointer, err, info = with_ref(spec.member or spec)
	if pointer == nil then
		err.action = "ungroup"
		return err
	end
	if type(forceGroupLeave) ~= "function" then
		return {ok = false, error = "not_available", binding = "forceGroupLeave", action = "ungroup"}
	end
	if flag(spec.dry) then
		return {ok = true, dry = true, action = "ungroup", id = info.id}
	end
	local left = forceGroupLeave(pointer)
	if not left then
		return {ok = false, error = "group_failed", action = "ungroup", id = info.id}
	end
	audit("ungroup", {id = info.id})
	return {ok = true, action = "ungroup", id = info.id}
end

function GameMaster:_tell(spec)
	local name = unescape(spec.name or spec.player or spec.ref)
	local text = unescape(spec.text)
	if blank(name) or text == nil then
		return {ok = false, error = "bad_argument", field = "tell", action = "tell"}
	end
	local pointer = nil
	if type(getPlayerByName) == "function" then
		pointer = getPlayerByName(name)
	end
	if pointer ~= nil then
		local creature = creature_of(pointer)
		if creature and type(creature.sendSystemMessage) == "function" then
			if not flag(spec.dry) then
				creature:sendSystemMessage(text)
			end
			audit("tell", {name = name, delivered = "system", dry = flag(spec.dry)})
			return {ok = true, action = "tell", name = name, delivered = "system", dry = flag(spec.dry) or nil}
		end
	end
	-- Mail to a name nobody has would report success; check the name first.
	if type(dmPlayerExists) == "function" and not dmPlayerExists(name) then
		return {ok = false, error = "no_such_player", name = name, action = "tell"}
	end
	if type(sendMail) ~= "function" then
		return {ok = false, error = "player_not_loaded", name = name, action = "tell"}
	end
	if not flag(spec.dry) then
		sendMail("GameMaster", "Tell", text, name)
	end
	audit("tell", {name = name, delivered = "mail", dry = flag(spec.dry)})
	return {ok = true, action = "tell", name = name, delivered = "mail", dry = flag(spec.dry) or nil}
end

function GameMaster:_weather(spec)
	local zone = unescape(spec.zone)
	local weather = unescape(spec.weather)
	if blank(zone) or weather == nil then
		return {ok = false, error = "bad_argument", field = "weather", action = "weather"}
	end
	if type(dmSetWeather) ~= "function" then
		return {ok = false, error = "not_available", binding = "dmSetWeather", action = "weather", zone = zone}
	end
	if not flag(spec.dry) then
		local done, why = dmSetWeather(zone, weather)
		if done == false then
			return {ok = false, error = why or "refused", binding = "dmSetWeather", action = "weather", zone = zone}
		end
	end
	audit("weather", {zone = zone, weather = weather, dry = flag(spec.dry)})
	return {ok = true, action = "weather", zone = zone, weather = weather, method = "dmSetWeather", dry = flag(spec.dry) or nil}
end

function GameMaster:_list(spec)
	local eventName = unescape(spec.event)
	local objects = {}
	for _, tag in ipairs(read_tags()) do
		local record = read_record(tag)
		if record ~= nil and (blank(eventName) or record.event == eventName) then
			objects[#objects + 1] = {
				tag = tag,
				id = record.id,
				zone = record.zone,
				template = record.template,
				kind = record.kind,
				event = record.event,
			}
		end
	end
	return {ok = true, action = "list", count = #objects, objects = objects}
end

function GameMaster:_sweep(spec)
	local eventName = unescape(spec.event)
	local removed = {}
	local tags = {}
	for _, tag in ipairs(read_tags()) do
		tags[#tags + 1] = tag
	end
	for _, tag in ipairs(tags) do
		local record = read_record(tag)
		if record ~= nil and (blank(eventName) or record.event == eventName) then
			local result = self:_despawn({
				tag = tag,
				database = spec.database,
				destructive = spec.destructive,
				dry = spec.dry,
			})
			if result.ok then
				removed[#removed + 1] = tag
			end
		end
	end
	audit("sweep", {event = eventName or "", removed = #removed, dry = flag(spec.dry)})
	return {ok = true, action = "sweep", removed = removed, count = #removed, dry = flag(spec.dry) or nil}
end

local function run_step(self, step)
	local action = step.action
	local spec = {}
	for key, value in pairs(step) do
		if key ~= "delay" then
			spec[key] = value
		end
	end
	if spec.ref == nil and spec.tag == nil and spec.id == nil and spec.player == nil and spec.name ~= nil and action ~= "tell" and action ~= "weather" then
		spec.ref = spec.name
	end
	if action == "say" then
		return self:_say(spec)
	elseif action == "despawn" then
		return self:_despawn(spec)
	elseif action == "spawn" then
		return self:_spawn(spec)
	elseif action == "move" then
		return self:_move(spec)
	elseif action == "follow" then
		return self:_follow(spec)
	elseif action == "patrol" then
		return self:_patrol(spec)
	elseif action == "attack" then
		return self:_attack(spec)
	elseif action == "give" then
		return self:_give(spec)
	elseif action == "take" then
		return self:_take(spec)
	elseif action == "kill" then
		return self:_kill(spec)
	elseif action == "tell" then
		return self:_tell(spec)
	end
	return {ok = false, error = "bad_argument", field = "action", action = tostring(action)}
end

function GameMaster:_eventStart(spec)
	local id = unescape(spec.id)
	if blank(id) or type(spec.steps) ~= "table" or #spec.steps == 0 then
		return {ok = false, error = "bad_argument", field = "steps", action = "event_start"}
	end
	local anchor = spec.anchor or spec.ref
	local pointer, err, info = resolve(anchor)
	if pointer == nil then
		err.action = "event_start"
		return err
	end
	local event = {
		id = id,
		anchor = info.id,
		status = "running",
		index = 1,
		steps = spec.steps,
	}
	if flag(spec.dry) then
		return {ok = true, dry = true, action = "event_start", id = id, steps = #spec.steps}
	end
	sm_set(ev_key(id), json_encode(event))
	if type(createEvent) ~= "function" then
		return {ok = false, error = "not_available", binding = "createEvent", action = "event_start"}
	end
	local delay = tonumber(spec.steps[1].delay) or 0
	createEvent(delay, "GameMaster", "onEventStep", pointer, id)
	audit("event_start", {id = id, steps = #spec.steps, anchor = info.id})
	return {ok = true, action = "event_start", id = id, steps = #spec.steps, anchor = info.id}
end

function GameMaster:_eventStop(spec)
	local id = unescape(spec.id or spec.ref)
	if blank(id) then
		return {ok = false, error = "bad_argument", field = "id", action = "event_stop"}
	end
	local raw = sm_get(ev_key(id))
	if raw == "" then
		return {ok = false, error = "object_not_found", action = "event_stop", id = id}
	end
	local event = json_decode(raw)
	event.status = "stopped"
	sm_set(ev_key(id), json_encode(event))
	if event.anchor and type(cancelEvent) == "function" and type(getSceneObject) == "function" then
		local pointer = getSceneObject(tonumber(event.anchor))
		if pointer ~= nil then
			cancelEvent("GameMaster", "onEventStep", pointer)
		end
	end
	audit("event_stop", {id = id})
	return {ok = true, action = "event_stop", id = id}
end

function GameMaster:onEventStep(pObject, eventId)
	eventId = unescape(eventId)
	local raw = sm_get(ev_key(eventId or ""))
	if raw == "" then
		return finish({ok = false, error = "object_not_found", action = "event_step", id = eventId})
	end
	local event = json_decode(raw)
	if type(event) ~= "table" then
		return finish({ok = false, error = "bad_argument", field = "event", action = "event_step"})
	end
	if event.status ~= "running" then
		return finish({ok = true, action = "event_step", id = eventId, status = event.status})
	end
	local step = event.steps[event.index]
	if type(step) ~= "table" then
		event.status = "complete"
		sm_set(ev_key(eventId), json_encode(event))
		return finish({ok = true, action = "event_step", id = eventId, status = "complete"})
	end
	local result = run_step(self, step)
	event.index = event.index + 1
	local nextStep = event.steps[event.index]
	if not result.ok then
		event.status = "error"
	elseif nextStep == nil then
		event.status = "complete"
	end
	sm_set(ev_key(eventId), json_encode(event))
	if result.ok and nextStep ~= nil and type(createEvent) == "function" then
		local anchor = pObject
		if anchor == nil and event.anchor and type(getSceneObject) == "function" then
			anchor = getSceneObject(tonumber(event.anchor))
		end
		if anchor ~= nil then
			createEvent(tonumber(nextStep.delay) or 0, "GameMaster", "onEventStep", anchor, eventId)
		end
	end
	return finish({
		ok = result.ok,
		error = result.error,
		action = "event_step",
		id = eventId,
		index = event.index,
		status = event.status,
		step = result.action,
	})
end

function GameMaster:_undo()
	local undo = read_undo()
	if undo == nil then
		return {ok = false, error = "nothing_to_undo", action = "undo"}
	end
	local pointer = select(1, resolve_id(undo.id))
	if pointer == nil then
		return {ok = false, error = "object_not_found", action = "undo", id = undo.id}
	end
	if undo.action == "move" then
		if undo.zone ~= nil and undo.zone ~= zone_of(pointer) and not player_online(pointer) then
			return {ok = false, error = "player_not_online", action = "undo", id = undo.id}
		end
		apply_move(pointer, undo.previous, undo.zone)
	elseif undo.action == "credits" then
		restore_credits(pointer, undo.previous)
	else
		return {ok = false, error = "nothing_to_undo", action = "undo"}
	end
	sm_del(KEY_UNDO)
	audit("undo", {id = undo.id, undo = undo.action, previous = undo.previous})
	return {ok = true, action = "undo", id = undo.id, restored = undo.action, previous = undo.previous}
end

local function native_or_console(first, builder, ...)
	if type(first) == "table" then
		return first
	end
	return builder(first, ...)
end

function GameMaster:spawn(first, ...)
	local spec = native_or_console(first, function(kind, zone, template, x, z, y, heading, parent, tag, eventName, respawn)
		return {
			kind = kind, zone = zone, template = template, x = x, z = z, y = y,
			heading = heading, parent = parent, tag = tag, event = eventName, respawn = respawn,
		}
	end, ...)
	return finish(self:_spawn(spec))
end

function GameMaster:despawn(first, ...)
	local spec = native_or_console(first, function(ref, database, destructive)
		return {ref = ref, database = database, destructive = destructive}
	end, ...)
	return finish(self:_despawn(spec))
end

function GameMaster:move(first, ...)
	-- The console drops empty arguments (a::b is a:b), so the zone is a keyword
	-- argument, zone=<name>, anywhere after the ref.
	local spec = native_or_console(first, function(ref, ...)
		local zone = nil
		local rest = {}
		for _, arg in ipairs({...}) do
			if type(arg) == "string" and arg:sub(1, 5) == "zone=" then
				zone = arg:sub(6)
			else
				rest[#rest + 1] = arg
			end
		end
		local x, z, y, parent, dry, undo = table.unpack(rest, 1, 6)
		return {ref = ref, x = x, z = z, y = y, parent = parent, dry = dry, undo = undo, zone = zone}
	end, ...)
	return finish(self:_move(spec))
end

function GameMaster:follow(first, ...)
	local spec = native_or_console(first, function(ref, target)
		return {ref = ref, target = target}
	end, ...)
	return finish(self:_follow(spec))
end

function GameMaster:patrol(first, ...)
	local spec = native_or_console(first, function(ref, points)
		return {ref = ref, points = points}
	end, ...)
	return finish(self:_patrol(spec))
end

function GameMaster:attack(first, ...)
	local spec = native_or_console(first, function(ref, target)
		return {ref = ref, target = target}
	end, ...)
	return finish(self:_attack(spec))
end

function GameMaster:say(first, ...)
	local spec = native_or_console(first, function(ref, text)
		return {ref = ref, text = text}
	end, ...)
	return finish(self:_say(spec))
end

function GameMaster:give(first, ...)
	local spec = native_or_console(first, function(ref, templateOrCredits, itemTag)
		local spec = {ref = ref, itemTag = itemTag}
		local text = unescape(templateOrCredits)
		if type(text) == "string" and text:match("^credits=") then
			spec.credits = text:sub(9)
		else
			spec.template = templateOrCredits
		end
		return spec
	end, ...)
	return finish(self:_give(spec))
end

function GameMaster:take(first, ...)
	local spec = native_or_console(first, function(ref, templateOrCredits)
		local spec = {ref = ref}
		local text = unescape(templateOrCredits)
		if type(text) == "string" and text:match("^credits=") then
			spec.credits = text:sub(9)
		else
			spec.template = templateOrCredits
		end
		return spec
	end, ...)
	return finish(self:_take(spec))
end

function GameMaster:kill(first, ...)
	local spec = native_or_console(first, function(ref)
		return {ref = ref}
	end, ...)
	return finish(self:_kill(spec))
end

function GameMaster:revive(first, ...)
	local spec = native_or_console(first, function(ref)
		return {ref = ref}
	end, ...)
	return finish(self:_revive(spec))
end

function GameMaster:buff(first, ...)
	local spec = native_or_console(first, function(ref, name)
		return {ref = ref, name = name}
	end, ...)
	return finish(self:_buff(spec, "dmApplyBuff"))
end

function GameMaster:clearBuff(first, ...)
	local spec = native_or_console(first, function(ref, name)
		return {ref = ref, name = name}
	end, ...)
	return finish(self:_buff(spec, "dmRemoveBuff"))
end

function GameMaster:group(first, ...)
	local spec = native_or_console(first, function(leader, member)
		return {leader = leader, member = member}
	end, ...)
	return finish(self:_group(spec))
end

function GameMaster:ungroup(first, ...)
	local spec = native_or_console(first, function(member)
		return {member = member}
	end, ...)
	return finish(self:_ungroup(spec))
end

function GameMaster:tell(first, ...)
	local spec = native_or_console(first, function(name, text)
		return {name = name, text = text}
	end, ...)
	return finish(self:_tell(spec))
end

function GameMaster:weather(first, ...)
	local spec = native_or_console(first, function(zone, weather)
		return {zone = zone, weather = weather}
	end, ...)
	return finish(self:_weather(spec))
end

function GameMaster:list(first, ...)
	local spec = native_or_console(first, function(eventName)
		return {event = eventName}
	end, ...)
	if first == nil then
		spec = {}
	end
	return finish(self:_list(spec))
end

function GameMaster:sweep(first, ...)
	local spec = native_or_console(first, function(eventName, destructive)
		return {event = eventName, destructive = destructive, database = destructive}
	end, ...)
	if first == nil then
		spec = {}
	end
	return finish(self:_sweep(spec))
end

function GameMaster:eventStart(first, ...)
	local spec = native_or_console(first, function(id, anchor, steps)
		local parsed = steps
		if type(steps) == "string" then
			parsed = {}
			for piece in unescape(steps):gmatch("[^;]+") do
				local delay, action, ref, text = piece:match("^([^|]*)|([^|]*)|([^|]*)|(.*)$")
				if delay == nil then
					parsed = nil
					break
				end
				parsed[#parsed + 1] = {delay = tonumber(delay) or 0, action = action, ref = ref, text = unescape(text)}
			end
		end
		return {id = id, anchor = anchor, steps = parsed}
	end, ...)
	return finish(self:_eventStart(spec))
end

function GameMaster:eventStop(first, ...)
	local spec = native_or_console(first, function(id)
		return {id = id}
	end, ...)
	return finish(self:_eventStop(spec))
end

function GameMaster:undo()
	return finish(self:_undo())
end

function GameMaster:setBudget(spawnLimit, itemLimit)
	if type(spawnLimit) == "table" then
		itemLimit = spawnLimit.item or spawnLimit.item_budget
		spawnLimit = spawnLimit.spawn or spawnLimit.spawn_budget
	end
	local spawn = raise_limit(KEY_SPAWN_LIMIT, DEFAULT_SPAWN_LIMIT, spawnLimit)
	local item = raise_limit(KEY_ITEM_LIMIT, DEFAULT_ITEM_LIMIT, itemLimit)
	return finish({ok = true, action = "setBudget", spawn = spawn, item = item})
end

GameMaster.event = GameMaster.event or {}

function GameMaster.event.start(spec)
	return GameMaster:eventStart(spec)
end

function GameMaster.event.stop(spec)
	return GameMaster:eventStop(spec)
end

-- Core3's SceneObject(), CreatureObject() and friends (object_manager.lua) return one
-- shared wrapper per type: the next call repoints every earlier result. A snippet's
-- wrapper, and describe(), must not be repointed (a creature wrapper on a
-- non-creature aborts the server; a repointed wrapper would also slip past
-- protect=), so they get their own Lua<Type>Object instance.
local function fresh_wrapper(name, pointer)
	local ctor = _G["Lua" .. name]
	if type(ctor) ~= "function" or pointer == nil then
		return nil
	end
	local ok, object = pcall(ctor, pointer)
	if ok then
		return object
	end
	return nil
end

local WRAPPERS = {
	CreatureObject = function(object)
		return type(object.isCreatureObject) == "function" and object:isCreatureObject()
	end,
	AiAgent = function(object)
		return type(object.isAiAgent) == "function" and object:isAiAgent()
	end,
	SceneObject = function()
		return true
	end,
	TangibleObject = function(object)
		if type(object.isActiveArea) == "function" and object:isActiveArea() then
			return false
		end
		if type(object.isCellObject) == "function" and object:isCellObject() then
			return false
		end
		return true
	end,
	PlayerObject = function(object)
		if type(object.isCreatureObject) == "function" and object:isCreatureObject() then
			return false
		end
		if type(object.isAiAgent) == "function" and object:isAiAgent() then
			return false
		end
		if type(object.isBuildingObject) == "function" and object:isBuildingObject() then
			return false
		end
		if type(object.isActiveArea) == "function" and object:isActiveArea() then
			return false
		end
		return true
	end,
}

local WRAPPER_KIND = {
	SceneObject = "scene",
	TangibleObject = "tangible",
	CreatureObject = "creature",
	AiAgent = "ai",
	PlayerObject = "player_object",
}

-- Whether Core3's <name> wrapper accepts the object. dmObjectKinds (the fork's
-- binding) uses the same casts as the wrappers, whose wrong type is an abort;
-- without it, the WRAPPERS guesses from the object's own type tests.
local function wrapper_ok(name, pointer)
	if type(dmObjectKinds) == "function" and WRAPPER_KIND[name] then
		local kinds = dmObjectKinds(pointer)
		return kinds ~= nil and kinds[WRAPPER_KIND[name]] == true
	end
	local accept = WRAPPERS[name]
	if accept == nil or name == "SceneObject" or type(SceneObject) ~= "function" then
		return true
	end
	local scene = fresh_wrapper("SceneObject", pointer) or SceneObject(pointer)
	return scene ~= nil and accept(scene) and true or false
end

local function allow_database(pointer, opts)
	if opts.destructive then
		return true
	end
	local id = pointer_id(pointer)
	return object_is_tagged(id)
end

local function proxy_object(object, pointer, opts)
	if type(object) ~= "table" then
		return object
	end
	return setmetatable({}, {
		__index = function(_, key)
			local value = object[key]
			if key == "destroyObjectFromDatabase" and type(value) == "function" then
				return function(_, ...)
					if not allow_database(pointer, opts) then
						error({ok = false, error = "destructive_refused", id = pointer_id(pointer)})
					end
					return value(object, ...)
				end
			end
			if type(value) == "function" then
				return function(_, ...)
					return value(object, ...)
				end
			end
			return value
		end,
	})
end

local function guard_constructor(name, original, opts)
	return function(pointer)
		if pointer == nil then
			error({ok = false, error = "nil_wrapper", wrapper = name})
		end
		if type(pointer) ~= "userdata" then
			error({ok = false, error = "bad_pointer", wrapper = name, got = type(pointer)})
		end
		if not wrapper_ok(name, pointer) then
			error({ok = false, error = "wrong_type", wrapper = name})
		end
		if type(original) ~= "function" then
			error({ok = false, error = "not_available", binding = name})
		end
		local object = fresh_wrapper(name, pointer) or original(pointer)
		if object == nil then
			error({ok = false, error = "nil_wrapper", wrapper = name})
		end
		return proxy_object(object, pointer, opts)
	end
end

local function charge_or_error(kind)
	if not GameMaster:_charge(kind) then
		error({ok = false, error = "budget_exceeded", kind = kind})
	end
end

function GameMaster:call(first, functionName, ...)
	local opts
	local args
	if type(first) == "table" then
		opts = first
		args = opts.args or {}
	else
		opts = {module = unescape(first), fn = unescape(functionName)}
		args = {}
		for _, value in ipairs({...}) do
			local text = unescape(value)
			local key, number = type(text) == "string" and text:match("^(spawn_budget|item_budget|instruction_budget)=(%d+)$")
			if key == "spawn_budget" then
				opts.spawn_budget = tonumber(number)
			elseif key == "item_budget" then
				opts.item_budget = tonumber(number)
			elseif key == "instruction_budget" then
				opts.instruction_budget = tonumber(number)
			elseif text == "dangerous=1" or text == "dangerous=true" then
				opts.dangerous = true
			elseif text == "destructive=1" or text == "destructive=true" then
				opts.destructive = true
			else
				args[#args + 1] = value
			end
		end
	end
	local moduleName = opts.module
	local fnName = opts.fn or opts["function"]
	local mod = _G[moduleName]
	if type(mod) ~= "table" or type(mod[fnName]) ~= "function" then
		return finish({ok = false, error = "function_not_found", module = moduleName, fn = fnName, action = "call"})
	end
	local fn = mod[fnName]
	if opts.spawn_budget then
		raise_limit(KEY_SPAWN_LIMIT, DEFAULT_SPAWN_LIMIT, opts.spawn_budget)
	end
	if opts.item_budget then
		raise_limit(KEY_ITEM_LIMIT, DEFAULT_ITEM_LIMIT, opts.item_budget)
	end
	self._callBudget = {
		spawn = tonumber(opts.spawn_budget) or limit_of(KEY_SPAWN_LIMIT, DEFAULT_SPAWN_LIMIT),
		item = tonumber(opts.item_budget) or limit_of(KEY_ITEM_LIMIT, DEFAULT_ITEM_LIMIT),
	}
	local originals = {
		CreatureObject = CreatureObject,
		AiAgent = AiAgent,
		SceneObject = SceneObject,
		TangibleObject = TangibleObject,
		PlayerObject = PlayerObject,
		spawnMobile = spawnMobile,
		spawnSceneObject = spawnSceneObject,
		spawnEventMobile = spawnEventMobile,
		giveItem = giveItem,
		destroyBuilding = destroyBuilding,
	}
	local hidden = {os = true, io = true, debug = true, _G = true}
	if opts.dangerous then
		hidden = {_G = true}
	end
	local env = {}
	for name, original in pairs(originals) do
		if WRAPPERS[name] then
			env[name] = guard_constructor(name, original, opts)
		end
	end
	local function wrapped_spawn(real, ...)
		charge_or_error("spawn")
		if type(real) ~= "function" then
			error({ok = false, error = "not_available", binding = "spawn"})
		end
		return real(...)
	end
	env.spawnMobile = function(...)
		return wrapped_spawn(originals.spawnMobile, ...)
	end
	env.spawnSceneObject = function(...)
		return wrapped_spawn(originals.spawnSceneObject, ...)
	end
	env.spawnEventMobile = function(...)
		return wrapped_spawn(originals.spawnEventMobile, ...)
	end
	env.giveItem = function(...)
		charge_or_error("item")
		if type(originals.giveItem) ~= "function" then
			error({ok = false, error = "not_available", binding = "giveItem"})
		end
		return originals.giveItem(...)
	end
	env.destroyBuilding = function(id, ...)
		if not opts.destructive and not object_is_tagged(id) then
			error({ok = false, error = "destructive_refused", id = id})
		end
		if type(originals.destroyBuilding) ~= "function" then
			error({ok = false, error = "not_available", binding = "destroyBuilding"})
		end
		return originals.destroyBuilding(id, ...)
	end
	if opts.dangerous then
		env.os = os
		env.io = io
		env.debug = debug
	end
	setmetatable(env, {
		__index = function(_, key)
			if hidden[key] then
				return nil
			end
			return _G[key]
		end,
	})
	local envIndex
	local oldEnv
	local up = 1
	while true do
		local name, value = debug.getupvalue(fn, up)
		if not name then
			break
		end
		if name == "_ENV" then
			envIndex = up
			oldEnv = value
			debug.setupvalue(fn, up, env)
			break
		end
		up = up + 1
	end
	local budget = tonumber(opts.instruction_budget) or DEFAULT_INSTRUCTION_BUDGET
	local sethook = debug.sethook
	local armed = false
	local function disarm()
		if armed then
			sethook()
			armed = false
		end
		if envIndex then
			debug.setupvalue(fn, envIndex, oldEnv)
			envIndex = nil
		end
		self._callBudget = nil
	end
	sethook(function()
		sethook()
		armed = false
		error({ok = false, error = "instruction_budget"})
	end, "", budget)
	armed = true
	local ok, result = pcall(function()
		return fn(mod, table.unpack(args))
	end)
	disarm()
	if not ok then
		if type(result) == "table" and result.error then
			result.action = result.action or "call"
			return finish(result)
		end
		local message = tostring(result)
		if message:find("instruction_budget", 1, true) then
			return finish({ok = false, error = "instruction_budget", action = "call"})
		end
		return finish({ok = false, error = "script_error", message = message, action = "call"})
	end
	return finish({ok = true, action = "call", module = moduleName, fn = fnName})
end


-- ---------------------------------------------------------------------------
-- Game master eval (openclaw-swg #22, #23)
--
-- Why:  the game master should run a Lua snippet and get real values back,
--       without a module per task, a reload, or string-only arguments.
-- What: GameMaster:eval(id, opts...) runs /tmp/gm-eval/<id>.lua in the
--       same sandbox as call (budgets, checked wrappers, no os/io/debug) and
--       writes the outcome to /tmp/gm-eval/<id>.json. The snippet's return
--       values and print() output come back as JSON. Helpers in the snippet:
--       inspect(target, depth), datatable(path, first, count), str(id),
--       find(name). Modes: "read" refuses any mutating method or global;
--       "change" (default) is audited; "dangerous" and "destructive" are the
--       same flags as call. Characters in protect=Name,Name are read-only
--       unless allow_protected=1.
-- How:  the swg-dm plugin writes the snippet with docker exec, sends
--       runLuaFunction GameMaster:eval:<id>:..., and reads the JSON file.
-- ---------------------------------------------------------------------------

local EVAL_DIR = "/tmp/gm-eval/"
local EVAL_ID = "^[%w_%-]+$"
local MAX_EVAL_DEPTH = 6

-- Method names that change state. Read mode and protected characters refuse them.
local MUTATING_METHOD = {"^set", "^add", "^remove", "^destroy", "^teleport", "^switch", "^award", "^subtract",
	"^inflict", "^heal", "^kill", "^revive", "^give", "^take", "^transfer", "^clear", "^equip", "^unequip",
	"^learn", "^drop", "^grant", "^surrender", "^send", "^spawn", "^create", "^update", "^apply", "^enqueue",
	"^execute", "^broadcast", "^play", "^dismount", "^engage", "^activate", "^deactivate", "^reset",
	"^increment", "^decrement", "^insert", "^store", "^withdraw", "^deposit", "^start", "^stop", "^cancel",
	"^notify", "^queue", "^lock", "^unlock", "^force", "^do[A-Z]", "^run[A-Z]", "^move", "^place"}

-- Global functions that change state. Read mode refuses them.
local MUTATING_GLOBAL = {"^spawn", "^give", "^create", "^write", "^delete", "^destroy", "^set", "^add",
	"^remove", "^send", "^award", "^grant", "^teleport", "^switch", "^play", "^broadcast", "^force",
	"^dmKill", "^dmRevive", "^dmApply", "^dmRemove", "^dmSet", "^dmAgentEvent", "^reschedule",
	"^cancel", "^register", "^update", "^transfer", "^loot", "^spatial", "^forceGroup"}

local function matches_any(name, patterns)
	if type(name) ~= "string" then
		return false
	end
	for _, pattern in ipairs(patterns) do
		if name:find(pattern) then
			return true
		end
	end
	return false
end

local function protected_name(pointer, opts)
	if opts.allow_protected or opts.protect == nil or next(opts.protect) == nil then
		return nil
	end
	local scene = scene_of(pointer)
	if scene == nil or type(scene.isPlayerCreature) ~= "function" or not scene:isPlayerCreature() then
		return nil
	end
	local ok, name = pcall(function() return CreatureObject(pointer):getFirstName() end)
	if ok and type(name) == "string" and opts.protect[name:lower()] then
		return name
	end
	return nil
end

-- Like proxy_object, plus read mode and protected characters.
local function eval_proxy(object, pointer, opts)
	if type(object) ~= "table" then
		return object
	end
	local protectedName = protected_name(pointer, opts)
	return setmetatable({}, {
		__index = function(_, key)
			local value = object[key]
			if type(value) ~= "function" then
				return value
			end
			if matches_any(key, MUTATING_METHOD) then
				if opts.mode == "read" then
					return function()
						error({ok = false, error = "read_only", method = key})
					end
				end
				if protectedName ~= nil then
					return function()
						error({ok = false, error = "protected_character", name = protectedName, method = key})
					end
				end
			end
			if key == "destroyObjectFromDatabase" and not allow_database(pointer, opts) then
				return function()
					error({ok = false, error = "destructive_refused", id = pointer_id(pointer)})
				end
			end
			return function(_, ...)
				return value(object, ...)
			end
		end,
	})
end

local function eval_constructor(name, original, opts)
	return function(pointer)
		if pointer == nil then
			error({ok = false, error = "nil_wrapper", wrapper = name})
		end
		if type(pointer) ~= "userdata" then
			error({ok = false, error = "bad_pointer", wrapper = name, got = type(pointer)})
		end
		if not wrapper_ok(name, pointer) then
			error({ok = false, error = "wrong_type", wrapper = name})
		end
		if type(original) ~= "function" then
			error({ok = false, error = "not_available", binding = name})
		end
		local object = fresh_wrapper(name, pointer) or original(pointer)
		if object == nil then
			error({ok = false, error = "nil_wrapper", wrapper = name})
		end
		return eval_proxy(object, pointer, opts)
	end
end

-- A plain description of an object, for inspect and for return values.
local function describe(pointer, depth)
	local scene = fresh_wrapper("SceneObject", pointer) or scene_of(pointer)
	if scene == nil then
		return nil
	end
	local function try(fn)
		local ok, value = pcall(fn)
		if ok then
			return value
		end
		return nil
	end
	local info = {
		id = try(function() return string.format("%.0f", scene:getObjectID()) end),
		template = try(function() return scene:getTemplateObjectPath() end),
		name = try(function() return scene:getDisplayedName() end),
		custom_name = try(function() return scene:getCustomObjectName() end),
		game_object_type = try(function() return scene:getGameObjectType() end),
		zone = try(function() return scene:getZoneName() end),
		x = try(function() return scene:getWorldPositionX() end),
		y = try(function() return scene:getWorldPositionY() end),
		z = try(function() return scene:getWorldPositionZ() end),
		parent_id = try(function()
			local parent = scene:getParent()
			local p = fresh_wrapper("SceneObject", parent)
			return p and string.format("%.0f", p:getObjectID()) or nil
		end),
		container_size = try(function() return scene:getContainerObjectsSize() end),
	}
	local isCreature = wrapper_ok("CreatureObject", pointer)
	if isCreature then
		local creature = fresh_wrapper("CreatureObject", pointer)
		if creature == nil then
			return info
		end
		info.player = try(function() return scene:isPlayerCreature() end)
		info.first_name = try(function() return creature:getFirstName() end)
		info.level = try(function() return creature:getLevel() end)
		info.posture = try(function() return creature:getPosture() end)
		info.faction = try(function() return creature:getFaction() end)
		info.cash = try(function() return creature:getCashCredits() end)
		info.bank = try(function() return creature:getBankCredits() end)
		info.in_combat = try(function() return creature:isInCombat() end)
		info.dead = try(function() return creature:isDead() end)
		info.ham = {}
		for i = 0, 8, 3 do
			info.ham[#info.ham + 1] = {
				value = try(function() return creature:getHAM(i) end),
				max = try(function() return creature:getMaxHAM(i) end),
			}
		end
		info.slots = {}
		for _, slot in ipairs({"inventory", "datapad", "bank", "hold_r", "hold_l", "chest2", "pants1"}) do
			local slotted = try(function() return scene:getSlottedObject(slot) end)
			if slotted ~= nil then
				info.slots[slot] = (depth or 0) > 0 and describe(slotted, depth - 1)
					or try(function() return string.format("%.0f", fresh_wrapper("SceneObject", slotted):getObjectID()) end)
			end
		end
	end
	if (depth or 0) > 0 and (info.container_size or 0) > 0 then
		info.contents = {}
		for i = 0, math.min(info.container_size, 50) - 1 do
			local child = try(function() return scene:getContainerObject(i) end)
			if child ~= nil then
				info.contents[#info.contents + 1] = describe(child, depth - 1)
			end
		end
		if info.container_size > 50 then
			info.contents_truncated = info.container_size - 50
		end
	end
	return info
end

-- Values a snippet returns, made JSON-safe: pointers become descriptions.
local function plain(value, seen, depth)
	local kind = type(value)
	if kind == "nil" or kind == "boolean" or kind == "number" or kind == "string" then
		return value
	end
	if kind == "userdata" then
		return describe(value, 0) or tostring(value)
	end
	if kind == "table" then
		if seen[value] or depth > MAX_EVAL_DEPTH then
			return "<" .. tostring(value) .. ">"
		end
		seen[value] = true
		local out = {}
		for key, item in pairs(value) do
			if type(key) == "string" or type(key) == "number" then
				out[key] = plain(item, seen, depth + 1)
			end
		end
		return out
	end
	return "<" .. kind .. ">"
end

local function eval_target(target)
	if type(target) == "userdata" then
		return target
	end
	if type(target) == "number" then
		target = string.format("%.0f", target)
	end
	local pointer = resolve(target)
	return pointer
end

local function write_eval_result(id, payload)
	local file = io.open(EVAL_DIR .. id .. ".json", "w")
	if file == nil then
		return finish({ok = false, error = "eval_io", action = "eval", id = id})
	end
	payload.id = id
	file:write(json_encode(payload))
	file:close()
	return finish({ok = payload.ok, action = "eval", id = id})
end

function GameMaster:eval(id, ...)
	id = unescape(id)
	if type(id) ~= "string" or not id:match(EVAL_ID) then
		return finish({ok = false, error = "bad_argument", field = "id", action = "eval"})
	end
	local opts = {mode = "change"}
	for _, value in ipairs({...}) do
		local text = unescape(value)
		if text == "mode=read" then
			opts.mode = "read"
		elseif text == "dangerous=1" then
			opts.dangerous = true
		elseif text == "destructive=1" then
			opts.destructive = true
		elseif text == "allow_protected=1" then
			opts.allow_protected = true
		elseif type(text) == "string" and text:sub(1, 8) == "protect=" then
			opts.protect = {}
			for name in text:sub(9):gmatch("[^,]+") do
				opts.protect[name:lower()] = true
			end
		else
			local key, number = type(text) == "string" and text:match("^(%a+_budget)=(%d+)$")
			if key then
				opts[key] = tonumber(number)
			end
		end
	end
	local source = io.open(EVAL_DIR .. id .. ".lua", "r")
	if source == nil then
		return write_eval_result(id, {ok = false, error = "eval_not_found"})
	end
	local code = source:read("*a")
	source:close()

	self._callBudget = {
		spawn = tonumber(opts.spawn_budget) or limit_of(KEY_SPAWN_LIMIT, DEFAULT_SPAWN_LIMIT),
		item = tonumber(opts.item_budget) or limit_of(KEY_ITEM_LIMIT, DEFAULT_ITEM_LIMIT),
	}
	local output = {}
	local env = {}
	for _, name in ipairs({"CreatureObject", "AiAgent", "SceneObject", "TangibleObject", "PlayerObject"}) do
		env[name] = eval_constructor(name, _G[name], opts)
	end
	local function spawn_guard(real)
		return function(...)
			if opts.mode == "read" then
				error({ok = false, error = "read_only", method = "spawn"})
			end
			charge_or_error("spawn")
			return real(...)
		end
	end
	if type(spawnMobile) == "function" then env.spawnMobile = spawn_guard(spawnMobile) end
	if type(spawnSceneObject) == "function" then env.spawnSceneObject = spawn_guard(spawnSceneObject) end
	if type(spawnEventMobile) == "function" then env.spawnEventMobile = spawn_guard(spawnEventMobile) end
	if type(giveItem) == "function" then
		env.giveItem = function(...)
			if opts.mode == "read" then
				error({ok = false, error = "read_only", method = "giveItem"})
			end
			charge_or_error("item")
			return giveItem(...)
		end
	end
	env.destroyBuilding = function(oid, ...)
		if opts.mode == "read" or (not opts.destructive and not object_is_tagged(oid)) then
			error({ok = false, error = "destructive_refused", id = oid})
		end
		return destroyBuilding(oid, ...)
	end
	env.print = function(...)
		local parts = {}
		for i = 1, select("#", ...) do
			parts[#parts + 1] = tostring(select(i, ...))
		end
		if #output < 200 then
			output[#output + 1] = table.concat(parts, " ")
		end
	end
	env.inspect = function(target, depth)
		local pointer = eval_target(target)
		if pointer == nil then
			return nil
		end
		return describe(pointer, math.min(tonumber(depth) or 1, 3))
	end
	env.find = function(target)
		return eval_target(target)
	end
	env.datatable = function(path, first, count)
		if type(dmReadDataTable) ~= "function" then
			error({ok = false, error = "not_available", binding = "dmReadDataTable"})
		end
		return dmReadDataTable(path, tonumber(first) or 0, tonumber(count) or 100)
	end
	env.str = function(stringId)
		if type(getStringId) ~= "function" then
			error({ok = false, error = "not_available", binding = "getStringId"})
		end
		return getStringId(stringId)
	end
	local hidden = {os = true, io = true, debug = true, _G = true, load = true, loadfile = true, dofile = true, require = true}
	if opts.dangerous then
		env.os = os
		env.io = io
		hidden = {_G = true, debug = true}
	end
	setmetatable(env, {
		__index = function(_, key)
			if hidden[key] then
				return nil
			end
			local value = _G[key]
			if opts.mode == "read" and type(value) == "function" and matches_any(key, MUTATING_GLOBAL) then
				return function()
					error({ok = false, error = "read_only", method = key})
				end
			end
			return value
		end,
	})
	local chunk, compileError = load(code, "=gm_eval", "t", env)
	if chunk == nil then
		self._callBudget = nil
		return write_eval_result(id, {ok = false, error = "syntax_error", message = tostring(compileError)})
	end
	local budget = tonumber(opts.instruction_budget) or DEFAULT_INSTRUCTION_BUDGET
	debug.sethook(function()
		debug.sethook()
		error({ok = false, error = "instruction_budget"})
	end, "", budget)
	local results = table.pack(pcall(chunk))
	debug.sethook()
	self._callBudget = nil
	if not results[1] then
		local err = results[2]
		local payload = type(err) == "table" and err or {ok = false, error = "script_error", message = tostring(err)}
		payload.ok = false
		payload.output = output
		audit("eval", {id = id, mode = opts.mode, ok = false, error = payload.error})
		return write_eval_result(id, payload)
	end
	local values = {}
	for i = 2, results.n do
		values[#values + 1] = plain(results[i], {}, 0)
	end
	audit("eval", {id = id, mode = opts.mode, ok = true, bytes = #code})
	return write_eval_result(id, {ok = true, mode = opts.mode, results = values, output = output})
end

-- A reload re-runs this file on the thread that next touches Lua.
-- Clearing the per-call budget here is safe: a call cannot be in progress
-- on this state while the file is loading.
GameMaster._callBudget = nil

-- The module was called DungeonMaster until #112. The old name stays an
-- alias of the same table for one release, so a game master driver that
-- still calls runLuaFunction DungeonMaster:... keeps working, and so do
-- events scheduled under the old name. Remove it in the release after.
DungeonMaster = GameMaster

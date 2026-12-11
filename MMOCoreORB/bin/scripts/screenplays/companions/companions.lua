-- Companion screenplay. Any character on an account can call another character
-- of that account. The companion manager tails the request file and logs the
-- character in with core3client.
--
-- Each worker thread has its own Lua state. Nothing that must survive until
-- the next call or a createEvent is stored on this table. It lives in the
-- state file, in screenplay data on the creature, or in the event argument.

Companions = {}

Companions.TEMPLATE = "object/intangible/data_item/data_item.iff"
Companions.requestPath = "/core3/bin/log/companion-requests.jsonl"
Companions.resultPath = "/core3/bin/log/companion-results.jsonl"
Companions.statePath = "/core3/bin/log/companion-state.txt"
Companions.resultOffset = 0
Companions.nextId = 0
Companions.inbox = {}

Companions.FOLLOW_DISTANCE = 2
Companions.MIN_INTERVAL_MS = 1000
Companions.MAX_ROTATION = 6

-- Weapon bitmasks from SharedWeaponObjectTemplate::WeaponType.
-- getWeaponType returns one of these (LuaCreatureObject.cpp).
Companions.WEAPON = {
	HEAVY = 0x2,
	SPECIALHEAVY = 0x8,
	UNARMED = 0x10,
	ONEHAND = 0x20,
	TWOHAND = 0x40,
	POLEARM = 0x80,
	PISTOL = 0x100,
	CARBINE = 0x200,
	RIFLE = 0x400,
	SABER1 = 0x2000,
	SABER2 = 0x4000,
	SABERPOLE = 0x8000,
}

-- Checked in this order. Saber bits are tested before the melee bits.
Companions.WEAPON_MASKS = {
	{ mask = 0x2000, class = "saber1" },
	{ mask = 0x4000, class = "saber2" },
	{ mask = 0x8000, class = "saberpole" },
	{ mask = 0x400, class = "rifle" },
	{ mask = 0x200, class = "carbine" },
	{ mask = 0x100, class = "pistol" },
	{ mask = 0x80, class = "polearm" },
	{ mask = 0x40, class = "twohand" },
	{ mask = 0x20, class = "onehand" },
	{ mask = 0x10, class = "unarmed" },
	{ mask = 0x8, class = "heavy" },
	{ mask = 0x2, class = "heavy" },
}

-- Fallback metres when the equipped weapon's ideal range cannot be read.
-- Live calls prefer LuaWeaponObject:getIdealRange on default_weapon.
Companions.RANGE = {
	saber1 = 3,
	saber2 = 3,
	saberpole = 3,
	unarmed = 5,
	onehand = 3,
	twohand = 3,
	polearm = 3,
	pistol = 15,
	carbine = 30,
	rifle = 50,
	heavy = 10,
	heavy_acid = 8,
	heavy_lightning = 8,
	heavy_particle = 8,
	heavy_flame = 8,
	heavy_rocket = 10,
	unknown = 3,
}

-- Novice boxes. A higher box in the tree is not granted without the novice,
-- so the novice is enough to recognise the profession. Combat is checked
-- first: a character who has combat and anything else is combat.
Companions.COMBAT_SKILLS = {
	"combat_brawler_novice",
	"combat_marksman_novice",
	"combat_unarmed_novice",
	"combat_1hsword_novice",
	"combat_2hsword_novice",
	"combat_polearm_novice",
	"combat_pistol_novice",
	"combat_carbine_novice",
	"combat_rifleman_novice",
	"combat_smuggler_novice",
	"combat_bountyhunter_novice",
	"combat_commando_novice",
	"outdoors_squadleader_novice",
	"force_discipline_light_saber_novice",
	"force_discipline_powers_novice",
	"force_discipline_healing_novice",
}

Companions.ENTERTAINER_SKILLS = {
	"social_entertainer_novice",
	"social_dancer_novice",
	"social_musician_novice",
}

Companions.DOCTOR_SKILLS = {
	"science_doctor_novice",
	"science_medic_novice",
	"science_combatmedic_novice",
}

-- Ability names are startDance+<piece> and startMusic+<piece>
-- (PerformanceManager::canPlaySong, SkillManager). The first one the
-- character has is the piece sent to the manager. basic and starwars1
-- are first because those are the pieces this server has performed.
Companions.DANCES = {
	"basic", "basic2", "rhythmic", "rhythmic2", "formal", "popular", "poplock",
	"lyrical", "exotic", "exotic2", "exotic3", "exotic4", "footloose",
	"theatrical", "theatrical2", "breakdance",
}

Companions.SONGS = {
	"starwars1", "starwars2", "starwars3", "starwars4", "rock", "folk",
	"ballad", "funk", "waltz", "virtuoso", "western",
}

-- Specials are strongest first and do not include the basic attack.
-- Names are the command name fields under bin/scripts/commands. At most
-- five specials are kept, then the basic attack, six commands in all.
-- Heavy beams and the flamethrower are one getWeaponType value; the
-- template path splits them (heavy_*_beam.iff, rifle_flame_thrower.iff).
-- Particle and rocket have no specials in that command set, so they end
-- on the plain attack. Correct this table in place if a command is wrong.
Companions.ROTATIONS = {
	saber1 = {
		specials = { "saber1hflurry2", "saber1hflurry", "saber1hcombohit3", "saber1hheadhit3", "saber1hhit3" },
		basic = "saber1hhit1",
	},
	saber2 = {
		specials = { "saber2hfrenzy", "saber2hphantom", "saber2hsweep3", "saber2hbodyhit3", "saber2hhit3" },
		basic = "saber2hhit1",
	},
	saberpole = {
		specials = { "saberpolearmdervish2", "saberpolearmspinattack3", "saberpolearmleghit3", "saberpolearmdervish", "saberpolearmhit3" },
		basic = "saberpolearmhit1",
	},
	unarmed = {
		specials = { "unarmedlunge2", "unarmedknockdown2", "unarmedspinattack2", "unarmedcombo2", "unarmedhit3" },
		basic = "unarmedhit1",
	},
	onehand = {
		specials = { "melee1hlunge2", "melee1hspinattack2", "melee1hhealthhit2", "melee1hbodyhit3", "melee1hhit3" },
		basic = "melee1hhit1",
	},
	twohand = {
		specials = { "melee2hlunge2", "melee2harea3", "melee2hsweep2", "melee2hspinattack2", "melee2hheadhit3" },
		basic = "melee2hhit1",
	},
	polearm = {
		specials = { "polearmlunge2", "polearmarea2", "polearmstun2", "polearmsweep2", "polearmhit3" },
		basic = "polearmhit1",
	},
	pistol = {
		specials = { "fastblast", "doubletap", "pointblankarea2", "fanshot", "bodyshot3" },
		basic = "bodyshot1",
	},
	carbine = {
		specials = { "fullautoarea2", "knockdownfire", "wildshot2", "scattershot2", "burstshot2" },
		basic = "actionshot1",
	},
	rifle = {
		specials = { "snipershot", "surpriseshot", "headshot3", "flurryshot2", "strafeshot2" },
		basic = "strafeshot1",
	},
	heavy_acid = {
		specials = { "fireacidcone2", "fireacidsingle2", "fireacidcone1" },
		basic = "fireacidsingle1",
	},
	heavy_lightning = {
		specials = { "firelightningcone2", "firelightningsingle2", "firelightningcone1" },
		basic = "firelightningsingle1",
	},
	heavy_flame = {
		specials = { "flamecone2", "flamesingle2", "flamecone1" },
		basic = "flamesingle1",
	},
	heavy_particle = { specials = {}, basic = "attack" },
	heavy_rocket = { specials = {}, basic = "attack" },
	heavy = { specials = {}, basic = "attack" },
	unknown = { specials = {}, basic = "attack" },
}

-- Radial ids are the stock client values (RadialOptions.h). Callback 3 asks
-- the server to handle the select. Callback 1 leaves Examine to the client.
-- The client shows eight entries on the first ring and adds Destroy itself,
-- so each pair shares one slot: the second entry opens from the first.
Companions.OPTIONS = {
	{ id = 7, callback = 1, label = "Examine" },
	{ id = 44, callback = 3, label = "Call", action = "call" },
	{ id = 59, callback = 3, label = "Dismiss", action = "dismiss", parent = 44 },
	{ id = 38, callback = 3, label = "Join group", action = "join" },
	{ id = 39, callback = 3, label = "Leave group", action = "leave", parent = 38 },
	{ id = 46, callback = 3, label = "Follow", action = "follow" },
	{ id = 47, callback = 3, label = "Stay", action = "stay", parent = 46 },
	{ id = 69, callback = 3, label = "Assist", action = "stance", stance = "assist" },
	{ id = 70, callback = 3, label = "Passive", action = "stance", stance = "passive", parent = 69 },
	{ id = 71, callback = 3, label = "Set home", action = "setHome" },
	{ id = 72, callback = 3, label = "Clear home", action = "clearHome", parent = 71 },
	{ id = 20, callback = 3, label = "Commands", action = "sui" },
}

-- Player-character radial. PlayerObjectMenuComponent calls CompanionPlayerMenu
-- for ids 68 to 77. 68 is the root. Children are only 69 to 77.
Companions.PLAYER_ROOT = 68

function Companions.validName(name)
	if type(name) ~= "string" then return false end
	if #name < 1 or #name > 31 then return false end
	return name:match("^[A-Za-z][A-Za-z'%-]*$") ~= nil
end

function Companions.validZone(zone)
	if type(zone) ~= "string" then return false end
	if #zone < 1 or #zone > 40 then return false end
	return zone:match("^[A-Za-z][%w_%-]*$") ~= nil
end

function Companions.escape(text)
	text = tostring(text)
	text = text:gsub("\\", "\\\\")
	text = text:gsub('"', '\\"')
	text = text:gsub("[\r\n]", " ")
	return text
end

function Companions.accountKey(id)
	if type(id) == "number" then
		if id < 1 then return nil end
		return string.format("%.0f", id)
	end
	if type(id) ~= "string" or id:match("^%d+$") == nil then return nil end
	return id
end

function Companions.oidString(value)
	if type(value) == "number" and value > 0 then
		return string.format("%.0f", value)
	end
	if type(value) == "string" and value:match("^%d+$") ~= nil and value ~= "0" then
		return value
	end
	return nil
end

function Companions.band(a, b)
	if bit32 ~= nil then return bit32.band(a, b) end
	local result = 0
	local bit = 1
	a = math.floor(tonumber(a) or 0)
	b = math.floor(tonumber(b) or 0)
	if a < 0 then a = 0 end
	if b < 0 then b = 0 end
	for _ = 1, 32 do
		if a % 2 >= 1 and b % 2 >= 1 then result = result + bit end
		a = math.floor(a / 2)
		b = math.floor(b / 2)
		bit = bit * 2
	end
	return result
end

function Companions.jsonNumber(value)
	local n = tonumber(value) or 0
	if n == math.floor(n) then return string.format("%.0f", n) end
	return string.format("%.4g", n)
end

function Companions.jsonString(value)
	if type(value) ~= "string" or value == "" then return "null" end
	return '"' .. Companions.escape(value) .. '"'
end

function Companions.encodeRotation(rotation)
	local parts = {}
	for _, step in ipairs(rotation or {}) do
		if type(step.name) == "string" and step.name ~= "" then
			table.insert(parts, string.format(
				'{"name":"%s","minIntervalMs":%s}',
				Companions.escape(step.name),
				Companions.jsonNumber(step.minIntervalMs or Companions.MIN_INTERVAL_MS)
			))
		end
	end
	return "[" .. table.concat(parts, ",") .. "]"
end

function Companions.encodeOptions(profile, options)
	options = options or {}
	if profile == "combat" then
		return string.format(
			'{"stance":"assist","followDistance":%s,"range":%s,"rotation":%s}',
			Companions.jsonNumber(options.followDistance or Companions.FOLLOW_DISTANCE),
			Companions.jsonNumber(options.range or 3),
			Companions.encodeRotation(options.rotation)
		)
	end
	if profile == "doctor" then
		return string.format(
			'{"stance":"assist","followDistance":%s,"range":%s,"rotation":%s,"damageThreshold":%s,"woundThreshold":%s,"healMind":%s,"revive":%s}',
			Companions.jsonNumber(options.followDistance or Companions.FOLLOW_DISTANCE),
			Companions.jsonNumber(options.range or 15),
			Companions.encodeRotation(options.rotation),
			Companions.jsonNumber(options.damageThreshold or 0.7),
			Companions.jsonNumber(options.woundThreshold or 50),
			options.healMind == false and "false" or "true",
			options.revive == false and "false" or "true"
		)
	end
	if profile == "entertainer" then
		return string.format('{"dance":%s,"music":%s}', Companions.jsonString(options.dance), Companions.jsonString(options.music))
	end
	return '{"phrases":["ping"]}'
end

function Companions.requestLine(req)
	local line = string.format(
		'{"id":"%s","ts":%d,"action":"%s","accountId":%d,"caller":"%s","target":"%s"',
		Companions.escape(req.id),
		req.ts,
		Companions.escape(req.action),
		req.accountId,
		Companions.escape(req.caller),
		Companions.escape(req.target)
	)
	if req.targetOid ~= nil then
		line = line .. string.format(',"targetOid":"%s"', Companions.escape(req.targetOid))
	end
	if req.session ~= nil and req.session ~= "" then
		line = line .. string.format(',"session":"%s"', Companions.escape(req.session))
	end
	if req.profile ~= nil then
		line = line .. string.format(',"profile":"%s"', Companions.escape(req.profile))
	end
	if req.optionsJson ~= nil then
		line = line .. ',"options":' .. req.optionsJson
	end
	if req.stance ~= nil then
		line = line .. string.format(',"stance":"%s"', Companions.escape(req.stance))
	end
	if req.kind ~= nil then
		line = line .. string.format(',"kind":"%s"', Companions.escape(req.kind))
	end
	return line .. "}"
end

function Companions.parseResult(line)
	if type(line) ~= "string" then return nil end
	local id = line:match('"id"%s*:%s*"([^"]+)"')
	local ok = line:match('"ok"%s*:%s*(true)') or line:match('"ok"%s*:%s*(false)')
	local detail = line:match('"detail"%s*:%s*"([^"]*)"')
	if id == nil or ok == nil then return nil end
	return { id = id, ok = ok == "true", detail = detail or "" }
end

function Companions.key(accountId, name)
	return tostring(accountId) .. ":" .. name:lower()
end

function Companions.hasAny(hasSkill, list)
	if type(hasSkill) ~= "function" then return false end
	for _, name in ipairs(list) do
		if hasSkill(name) then return true end
	end
	return false
end

function Companions.chooseProfile(hasSkill)
	if Companions.hasAny(hasSkill, Companions.COMBAT_SKILLS) then return "combat" end
	if Companions.hasAny(hasSkill, Companions.ENTERTAINER_SKILLS) then return "entertainer" end
	if Companions.hasAny(hasSkill, Companions.DOCTOR_SKILLS) then return "doctor" end
	return "idle"
end

function Companions.heavyKind(template)
	template = type(template) == "string" and template:lower() or ""
	if template:find("acid", 1, true) then return "heavy_acid" end
	if template:find("lightning", 1, true) then return "heavy_lightning" end
	if template:find("particle", 1, true) then return "heavy_particle" end
	if template:find("flame", 1, true) then return "heavy_flame" end
	if template:find("rocket", 1, true) or template:find("launcher", 1, true) then return "heavy_rocket" end
	return "heavy"
end

function Companions.weaponClass(weaponType, template)
	weaponType = tonumber(weaponType)
	if weaponType == nil then return "unknown" end
	local found = nil
	for _, row in ipairs(Companions.WEAPON_MASKS) do
		if Companions.band(weaponType, row.mask) ~= 0 then
			found = row.class
			break
		end
	end
	if found == nil then return "unknown" end
	if found == "heavy" then return Companions.heavyKind(template) end
	return found
end

function Companions.fightingRange(classKey, ideal)
	ideal = tonumber(ideal)
	if ideal ~= nil and ideal > 0 and ideal <= 200 then
		return math.floor(ideal + 0.5)
	end
	return Companions.RANGE[classKey] or Companions.RANGE.unknown
end

function Companions.buildRotation(classKey, hasAbility)
	if type(hasAbility) ~= "function" then hasAbility = function() return false end end
	local row = Companions.ROTATIONS[classKey] or Companions.ROTATIONS.unknown
	local rotation = {}
	local limit = Companions.MAX_ROTATION - 1
	for _, name in ipairs(row.specials) do
		if #rotation >= limit then break end
		if hasAbility(name) then
			table.insert(rotation, { name = name, minIntervalMs = Companions.MIN_INTERVAL_MS })
		end
	end
	if row.basic ~= nil and hasAbility(row.basic) then
		local seen = false
		for _, step in ipairs(rotation) do
			if step.name == row.basic then seen = true break end
		end
		if not seen then
			table.insert(rotation, { name = row.basic, minIntervalMs = Companions.MIN_INTERVAL_MS })
		end
	end
	if #rotation == 0 and hasAbility("attack") and row.basic ~= "attack" then
		table.insert(rotation, { name = "attack", minIntervalMs = Companions.MIN_INTERVAL_MS })
	end
	return rotation
end

function Companions.choosePerformance(hasAbility)
	if type(hasAbility) ~= "function" then return nil, nil end
	local dance, music = nil, nil
	for _, name in ipairs(Companions.DANCES) do
		if hasAbility("startDance+" .. name) then
			dance = name
			break
		end
	end
	for _, name in ipairs(Companions.SONGS) do
		if hasAbility("startMusic+" .. name) then
			music = name
			break
		end
	end
	return dance, music
end

function Companions.optionsFor(profile, spec)
	spec = spec or {}
	if profile == "combat" then
		return {
			stance = "assist",
			followDistance = Companions.FOLLOW_DISTANCE,
			range = spec.range or 3,
			rotation = spec.rotation or {},
		}
	end
	if profile == "doctor" then
		return {
			stance = "assist",
			followDistance = Companions.FOLLOW_DISTANCE,
			range = spec.range or 15,
			rotation = spec.rotation or {},
			damageThreshold = 0.7,
			woundThreshold = 50,
			healMind = true,
			revive = true,
		}
	end
	if profile == "entertainer" then
		return { dance = spec.dance, music = spec.music }
	end
	return { phrases = { "ping" } }
end

-- nil inspection means the character could not be read. The call goes out
-- as idle and a configure request follows once that character is online.
function Companions.callPlan(inspection)
	if inspection == nil then
		return { profile = "idle", options = Companions.optionsFor("idle"), configure = true }
	end
	return { profile = inspection.profile, options = inspection.options, configure = false }
end

-- Returns session, bindingExists. A nil session with bindingExists means the
-- server refused to mint one.
function Companions.mintSession(accountId)
	if type(createCompanionSession) ~= "function" then return nil, false end
	local ok, session = pcall(createCompanionSession, tonumber(accountId))
	if not ok or type(session) ~= "string" or session == "" then return nil, true end
	return session, true
end

function Companions.playerMenu(profile, performance, inCallerGroup)
	performance = performance or {}
	local rows = {
		{ id = 69, label = "Follow", action = "follow" },
		{ id = 70, label = "Stay", action = "stay" },
		{ id = 71, label = "Dismiss", action = "dismiss" },
	}
	if profile == "combat" then
		table.insert(rows, { id = 72, label = "Assist", action = "stance", stance = "assist" })
		table.insert(rows, { id = 73, label = "Passive", action = "stance", stance = "passive" })
	elseif profile == "entertainer" then
		if performance.dance ~= nil then
			table.insert(rows, { id = 74, label = "Dance", action = "perform", kind = "dance" })
		end
		if performance.music ~= nil then
			table.insert(rows, { id = 75, label = "Play music", action = "perform", kind = "music" })
		end
		table.insert(rows, { id = 76, label = "Stop performing", action = "perform", kind = "stop" })
	end
	if not inCallerGroup then
		table.insert(rows, { id = 77, label = "Join group", action = "join" })
	end
	while #rows > 9 do table.remove(rows) end
	return rows
end

function Companions.blankState()
	return { accounts = {}, oids = {}, homes = {}, called = {}, pending = {}, configure = {}, dismissing = {} }
end

function Companions.remember(state, accountId, name)
	accountId = Companions.accountKey(accountId)
	if accountId == nil or not Companions.validName(name) then return end
	local list = state.accounts[accountId]
	if list == nil then
		list = {}
		state.accounts[accountId] = list
	end
	for _, existing in ipairs(list) do
		if existing:lower() == name:lower() then return end
	end
	table.insert(list, name)
end

function Companions.rememberOid(state, accountId, name, oid)
	accountId = Companions.accountKey(accountId)
	oid = Companions.oidString(oid)
	if accountId == nil or not Companions.validName(name) or oid == nil then return end
	state.oids[Companions.key(accountId, name)] = oid
end

function Companions.namesOf(state, accountId)
	accountId = Companions.accountKey(accountId)
	if accountId == nil then return {} end
	return state.accounts[accountId] or {}
end

function Companions.roster(state, accountId)
	accountId = Companions.accountKey(accountId)
	if accountId == nil then return {}, false end
	if type(getAccountCharacters) == "function" then
		local ok, rows = pcall(getAccountCharacters, tonumber(accountId))
		if ok and type(rows) == "table" then
			local list = {}
			for _, row in ipairs(rows) do
				if type(row) == "table" and Companions.validName(row.firstName) then
					table.insert(list, { name = row.firstName, oid = Companions.oidString(row.oid) })
				end
			end
			return list, true
		end
	end
	local list = {}
	for _, name in ipairs(Companions.namesOf(state, accountId)) do
		table.insert(list, { name = name, oid = state.oids[Companions.key(accountId, name)] })
	end
	return list, false
end

function Companions.others(roster, playing)
	local list = {}
	local mine = type(playing) == "string" and playing:lower() or ""
	for _, row in ipairs(roster or {}) do
		if row.name:lower() ~= mine then table.insert(list, row) end
	end
	return list
end

function Companions.findCharacter(roster, targetName)
	if not Companions.validName(targetName) then return nil end
	for _, row in ipairs(roster or {}) do
		if row.name:lower() == targetName:lower() then return row end
	end
	return nil
end

local function finite(value)
	return type(value) == "number" and value == value and value > -math.huge and value < math.huge
end

local function coord(value)
	local number = tonumber(value)
	if not finite(number) or number < -20000 or number > 20000 then return nil end
	return number
end

local function cellId(value)
	local number = tonumber(value)
	if not finite(number) or number < 0 or number ~= math.floor(number) then return nil end
	return number
end

local function profileOf(value)
	if value == "combat" or value == "entertainer" or value == "doctor" or value == "idle" then
		return value
	end
	return nil
end

function Companions.parseHome(raw)
	if type(raw) ~= "string" then return nil end
	local zone, x, y, z, cell = raw:match("^([^|]+)|([^|]+)|([^|]+)|([^|]+)|([^|]+)$")
	if not Companions.validZone(zone) then return nil end
	x, y, z = coord(x), coord(y), coord(z)
	cell = cellId(cell)
	if x == nil or y == nil or z == nil or cell == nil then return nil end
	return { zone = zone, x = x, y = y, z = z, cell = cell }
end

function Companions.encodeHome(dest)
	return string.format("%s|%.3f|%.3f|%.3f|%.0f", dest.zone, dest.x, dest.y, dest.z, dest.cell)
end

function Companions.loadState(path)
	local state = Companions.blankState()
	local f = io.open(path or Companions.statePath, "r")
	if f == nil then return state end
	for line in f:lines() do
		local kind, rest = line:match("^(%S+)%s+(.*)$")
		if kind == "A" then
			local accountId, name, oid = rest:match("^(%d+)%s+(%S+)%s+(%d+)$")
			if accountId == nil then
				accountId, name = rest:match("^(%d+)%s+(%S+)$")
			end
			if accountId ~= nil and Companions.validName(name) then
				Companions.remember(state, accountId, name)
				Companions.rememberOid(state, accountId, name, oid)
			end
		elseif kind == "H" then
			local accountId, name, zone, x, y, z, cell = rest:match("^(%d+)%s+(%S+)%s+(%S+)%s+(%S+)%s+(%S+)%s+(%S+)%s+(%S+)$")
			if accountId ~= nil and Companions.validName(name) and Companions.validZone(zone) then
				x, y, z, cell = coord(x), coord(y), coord(z), cellId(cell)
				if x ~= nil and y ~= nil and z ~= nil and cell ~= nil then
					state.homes[Companions.key(accountId, name)] = {
						accountId = accountId, name = name, zone = zone, x = x, y = y, z = z, cell = cell,
					}
				end
			end
		elseif kind == "C" then
			local accountId, name, caller, profile = rest:match("^(%d+)%s+(%S+)%s+(%S+)%s+(%S+)$")
			if accountId == nil then
				accountId, name, caller = rest:match("^(%d+)%s+(%S+)%s+(%S+)$")
			end
			if accountId ~= nil and Companions.validName(name) and Companions.validName(caller) then
				state.called[Companions.key(accountId, name)] = {
					accountId = accountId, name = name, caller = caller, profile = profileOf(profile),
				}
			end
		elseif kind == "P" then
			local accountId, name, caller, zone, x, y, z, cell, exp, where, profile =
				rest:match("^(%d+)%s+(%S+)%s+(%S+)%s+(%S+)%s+(%S+)%s+(%S+)%s+(%S+)%s+(%S+)%s+(%d+)%s+(%S+)%s+(%S+)$")
			if accountId == nil then
				accountId, name, caller, zone, x, y, z, cell, exp, where =
					rest:match("^(%d+)%s+(%S+)%s+(%S+)%s+(%S+)%s+(%S+)%s+(%S+)%s+(%S+)%s+(%S+)%s+(%d+)%s+(%S+)$")
			end
			if accountId ~= nil and Companions.validName(name) and Companions.validName(caller) and Companions.validZone(zone) then
				x, y, z, cell = coord(x), coord(y), coord(z), cellId(cell)
				exp = tonumber(exp)
				if x ~= nil and y ~= nil and z ~= nil and cell ~= nil and exp ~= nil and exp >= os.time() and (where == "home" or where == "player") then
					state.pending[Companions.key(accountId, name)] = {
						accountId = accountId, name = name, caller = caller, zone = zone,
						x = x, y = y, z = z, cell = cell, exp = exp, where = where, profile = profileOf(profile),
					}
				end
			end
		elseif kind == "N" or kind == "D" then
			local accountId, name = rest:match("^(%d+)%s+(%S+)$")
			if accountId ~= nil and Companions.validName(name) then
				local key = Companions.key(accountId, name)
				if kind == "N" then state.configure[key] = true else state.dismissing[key] = true end
			end
		end
	end
	f:close()
	return state
end

function Companions.saveState(state, path)
	local lines = {}
	local accounts = {}
	for accountId in pairs(state.accounts) do table.insert(accounts, accountId) end
	table.sort(accounts)
	for _, accountId in ipairs(accounts) do
		local names = {}
		for _, name in ipairs(state.accounts[accountId]) do table.insert(names, name) end
		table.sort(names)
		for _, name in ipairs(names) do
			local oid = state.oids[Companions.key(accountId, name)]
			if oid ~= nil then
				table.insert(lines, "A " .. accountId .. " " .. name .. " " .. oid)
			else
				table.insert(lines, "A " .. accountId .. " " .. name)
			end
		end
	end
	local function sorted(map)
		local keys = {}
		for key in pairs(map) do table.insert(keys, key) end
		table.sort(keys)
		return keys
	end
	for _, key in ipairs(sorted(state.homes)) do
		local home = state.homes[key]
		table.insert(lines, string.format("H %s %s %s %.3f %.3f %.3f %.0f", home.accountId, home.name, home.zone, home.x, home.y, home.z, home.cell))
	end
	for _, key in ipairs(sorted(state.called)) do
		local row = state.called[key]
		table.insert(lines, "C " .. row.accountId .. " " .. row.name .. " " .. row.caller .. " " .. (row.profile or "-"))
	end
	for _, key in ipairs(sorted(state.pending)) do
		local row = state.pending[key]
		table.insert(lines, string.format(
			"P %s %s %s %s %.3f %.3f %.3f %.0f %d %s %s",
			row.accountId, row.name, row.caller, row.zone, row.x, row.y, row.z, row.cell, row.exp, row.where, row.profile or "-"
		))
	end
	for _, key in ipairs(sorted(state.configure or {})) do
		local accountId, name = key:match("^([^:]+):(.+)$")
		if accountId ~= nil and name ~= nil then table.insert(lines, "N " .. accountId .. " " .. name) end
	end
	for _, key in ipairs(sorted(state.dismissing or {})) do
		local accountId, name = key:match("^([^:]+):(.+)$")
		if accountId ~= nil and name ~= nil then table.insert(lines, "D " .. accountId .. " " .. name) end
	end
	local target = path or Companions.statePath
	local tmp = target .. ".tmp"
	local f = io.open(tmp, "w")
	if f == nil then
		print("[Companions] ERROR cannot write " .. target)
		return false
	end
	f:write(table.concat(lines, "\n"))
	if #lines > 0 then f:write("\n") end
	f:close()
	os.remove(target)
	os.rename(tmp, target)
	return true
end

function Companions.decide(ctx, action, stance, kind)
	if ctx == nil or not Companions.validName(ctx.caller) then
		return { ok = false, message = "You cannot do that." }
	end
	local name = Companions.validName(ctx.target) and ctx.target or "That character"
	if ctx.self then
		return { ok = false, message = "You cannot call the character you are playing." }
	end
	if not ctx.known then
		return { ok = false, message = name .. " is not a character on this account." }
	end
	if action == "call" then
		if ctx.dismissing and ctx.online then
			return { ok = false, message = name .. " is logging out." }
		end
		if ctx.online and not ctx.called then
			return { ok = false, message = name .. " is already logged in." }
		end
		local where = ctx.home and "home" or "player"
		if ctx.online and ctx.called and not ctx.dismissing then
			local message = ctx.home and ("Moving " .. name .. " home.") or ("Moving " .. name .. " to you.")
			return { ok = true, place = true, where = where, message = message }
		end
		local message = ctx.home and ("Calling " .. name .. " home.") or ("Calling " .. name .. ".")
		return { ok = true, request = "call", where = where, message = message, clearDismissing = ctx.dismissing and not ctx.online }
	end
	if action == "clearHome" then
		if not ctx.home then
			return { ok = false, message = name .. " has no home set." }
		end
		return { ok = true, localAction = "clearHome", message = name .. " will appear next to you when called." }
	end
	if action == "setHome" then
		if not ctx.called or not ctx.online then
			return { ok = false, message = "Call " .. name .. " first, stand them where they should appear, then set home." }
		end
		return { ok = true, localAction = "setHome", message = name .. "'s home is this spot. Call will place them here." }
	end
	local companion = ctx.called or ctx.dismissing
	if (not companion or not ctx.online) and action ~= "dismiss" then
		return { ok = false, message = "Call " .. name .. " first." }
	end
	if action == "dismiss" then
		if not ctx.called and not ctx.dismissing then
			return { ok = false, message = "Call " .. name .. " first." }
		end
		return { ok = true, request = "dismiss", message = "Dismissing " .. name .. ".", success = name .. " has logged out." }
	end
	if not ctx.called or not ctx.online then
		return { ok = false, message = "Call " .. name .. " first." }
	end
	if action == "follow" then
		return { ok = true, request = "follow", success = name .. " is following you." }
	end
	if action == "stay" then
		return { ok = true, request = "stay", success = name .. " will stay." }
	end
	if action == "stance" then
		if stance ~= "assist" and stance ~= "passive" then
			return { ok = false, message = "Stance must be assist or passive." }
		end
		local success = stance == "assist" and (name .. " will assist you.") or (name .. " is passive.")
		return { ok = true, request = "stance", stance = stance, success = success }
	end
	if action == "perform" then
		if ctx.profile ~= "entertainer" then
			return { ok = false, message = name .. " is not an entertainer." }
		end
		if kind ~= "dance" and kind ~= "music" and kind ~= "stop" then
			return { ok = false, message = "Performance must be dance, music, or stop." }
		end
		local success = kind == "stop" and (name .. " will stop performing.") or (name .. " will perform.")
		return { ok = true, request = "perform", kind = kind, success = success }
	end
	if action == "join" then
		if type(forceGroupJoin) == "function" then
			return { ok = true, localAction = "groupJoin", success = name .. " has joined your group." }
		end
		return {
			ok = true,
			request = "join",
			success = "Invite " .. name .. " with /invite " .. name .. ". They will accept.",
		}
	end
	if action == "leave" then
		if not ctx.grouped then
			return { ok = false, message = name .. " is not in a group." }
		end
		if type(forceGroupLeave) == "function" then
			return { ok = true, localAction = "groupLeave", success = name .. " has left the group." }
		end
		return { ok = true, request = "leave", success = name .. " has left the group." }
	end
	return { ok = false, message = "Unknown command." }
end

function Companions.tryGroupJoin(pLeader, pMember)
	if type(forceGroupJoin) ~= "function" or pLeader == nil or pMember == nil then return false end
	local ok, result = pcall(forceGroupJoin, pLeader, pMember)
	if not ok then return false end
	return result == true or result == 1
end

function Companions.tryGroupLeave(pMember)
	if type(forceGroupLeave) ~= "function" or pMember == nil then return false end
	local ok, result = pcall(forceGroupLeave, pMember)
	if not ok then return false end
	return result == true or result == 1
end

function Companions.accountOf(pPlayer)
	if pPlayer == nil or CreatureObject == nil then return nil end
	local pGhost = CreatureObject(pPlayer):getPlayerObject()
	if pGhost == nil then return nil end
	local id = PlayerObject(pGhost):getAccountID()
	return Companions.accountKey(id)
end

function Companions.cachedPlayer(name)
	if not Companions.validName(name) or getPlayerByName == nil then return nil end
	return getPlayerByName(name)
end

function Companions.onlinePlayer(name)
	local p = Companions.cachedPlayer(name)
	if p == nil then return nil end
	if PlayerObject == nil or CreatureObject == nil then return p end
	local ghost = CreatureObject(p):getPlayerObject()
	if ghost == nil or not PlayerObject(ghost):isOnline() then return nil end
	return p
end

function Companions.objectOid(pCreature)
	if pCreature == nil or SceneObject == nil then return nil end
	local ok, value = pcall(function() return SceneObject(pCreature):getObjectID() end)
	if not ok then return nil end
	return Companions.oidString(value)
end

function Companions.abilityOf(pCreature)
	if pCreature == nil or CreatureObject == nil or PlayerObject == nil then return nil end
	local ghost = CreatureObject(pCreature):getPlayerObject()
	if ghost == nil then return nil end
	local player = PlayerObject(ghost)
	if player == nil or player.hasAbility == nil then return nil end
	return function(name)
		local ok, result = pcall(function() return player:hasAbility(name) end)
		return ok and result == true
	end
end

function Companions.weaponOf(pCreature)
	local weaponType, template, ideal = nil, "", nil
	if pCreature ~= nil and CreatureObject ~= nil then
		local creature = CreatureObject(pCreature)
		if creature.getWeaponType ~= nil then
			local ok, value = pcall(function() return creature:getWeaponType() end)
			if ok then weaponType = tonumber(value) end
		end
		local pWeapon = nil
		if creature.getSlottedObject ~= nil then
			local ok, value = pcall(function() return creature:getSlottedObject("default_weapon") end)
			if ok then pWeapon = value end
		end
		if pWeapon ~= nil and SceneObject ~= nil then
			local ok, value = pcall(function() return SceneObject(pWeapon):getTemplateObjectPath() end)
			if ok and type(value) == "string" then template = value end
		end
		if pWeapon ~= nil and type(LuaWeaponObject) == "function" then
			local ok, value = pcall(function()
				local weapon = LuaWeaponObject(nil)
				weapon:_setObject(pWeapon)
				return weapon:getIdealRange()
			end)
			if ok then ideal = tonumber(value) end
		end
	end
	local classKey = Companions.weaponClass(weaponType, template)
	return classKey, Companions.fightingRange(classKey, ideal)
end

-- nil when the profession cannot be read. An idle result is a real read.
function Companions.inspect(pCreature)
	if pCreature == nil or CreatureObject == nil then return nil end
	local creature = CreatureObject(pCreature)
	if creature.hasSkill == nil then return nil end
	local probed = pcall(function() return creature:hasSkill("social_language_basic_speak") end)
	if not probed then return nil end
	local function hasSkill(name)
		local ok, result = pcall(function() return creature:hasSkill(name) end)
		return ok and result == true
	end
	local profile = Companions.chooseProfile(hasSkill)
	local oid = Companions.objectOid(pCreature)
	if profile == "idle" then
		return { profile = "idle", options = Companions.optionsFor("idle"), oid = oid }
	end
	local hasAbility = Companions.abilityOf(pCreature)
	if hasAbility == nil then return nil end
	local classKey, range = Companions.weaponOf(pCreature)
	local rotation = Companions.buildRotation(classKey, hasAbility)
	local dance, music = Companions.choosePerformance(hasAbility)
	local options = Companions.optionsFor(profile, { range = range, rotation = rotation, dance = dance, music = music })
	return { profile = profile, options = options, oid = oid, dance = dance, music = music }
end

function Companions:context(state, pPlayer, targetName)
	local caller = CreatureObject(pPlayer):getFirstName()
	local accountId = self.accountOf(pPlayer)
	local roster = self.roster(state, accountId)
	local found = self.findCharacter(roster, targetName)
	local known = found ~= nil
	local target = found ~= nil and found.name or targetName
	local key = accountId ~= nil and self.validName(target) and self.key(accountId, target) or ""
	local online = false
	local grouped = false
	local withCaller = false
	if known and getPlayerByName ~= nil then
		local pTarget = Companions.onlinePlayer(target)
		online = pTarget ~= nil
		if pTarget ~= nil and CreatureObject ~= nil then
			local gid = CreatureObject(pTarget):getGroupID()
			grouped = type(gid) == "number" and gid ~= 0
			local mine = CreatureObject(pPlayer):getGroupID()
			withCaller = grouped and type(mine) == "number" and mine ~= 0 and mine == gid
		end
	end
	local called = key ~= "" and state.called[key] or nil
	local shown = known and target or targetName
	return {
		caller = caller,
		target = shown,
		accountId = accountId,
		known = known,
		self = caller ~= nil and shown ~= nil and caller:lower() == tostring(shown):lower(),
		online = online,
		called = called ~= nil,
		calledBy = called ~= nil and called.caller or nil,
		profile = called ~= nil and called.profile or nil,
		home = key ~= "" and state.homes[key] ~= nil,
		grouped = grouped,
		withCaller = withCaller,
		dismissing = key ~= "" and state.dismissing[key] == true,
		oid = found ~= nil and found.oid or (key ~= "" and state.oids[key] or nil),
		key = key,
	}
end

function Companions:say(pPlayer, text)
	if pPlayer == nil or text == nil or text == "" then return end
	CreatureObject(pPlayer):sendSystemMessage(text)
	print("[Companions] " .. CreatureObject(pPlayer):getFirstName() .. ": " .. text)
end

function Companions:load()
	return self.loadState(self.statePath)
end

function Companions:save(state)
	return self.saveState(state, self.statePath)
end

function Companions:forget(state, accountId, name)
	if accountId == nil or not self.validName(name) then return end
	local key = self.key(accountId, name)
	state.called[key] = nil
	state.pending[key] = nil
	state.configure[key] = nil
	state.dismissing[key] = nil
end

function Companions.capture(pCreature)
	local so = SceneObject(pCreature)
	local zone = so:getZoneName()
	if not Companions.validZone(zone) then return nil end
	local riding = false
	if CreatureObject(pCreature).isRidingMount ~= nil then
		riding = CreatureObject(pCreature):isRidingMount() == true
	end
	local parent = so:getParentID() or 0
	local inCell = false
	if not riding and parent ~= 0 and getSceneObject ~= nil then
		local pParent = getSceneObject(parent)
		if pParent ~= nil then
			local template = SceneObject(pParent):getTemplateObjectPath() or ""
			inCell = template:find("/cell/", 1, true) ~= nil
		end
	end
	local x, y, z, cell
	if inCell then
		x, y, z, cell = so:getPositionX(), so:getPositionY(), so:getPositionZ(), parent
	else
		x, y, z, cell = so:getWorldPositionX(), so:getWorldPositionY(), so:getWorldPositionZ(), 0
	end
	if coord(x) == nil or coord(y) == nil or coord(z) == nil or cellId(cell) == nil then return nil end
	return { zone = zone, x = x, y = y, z = z, cell = cell }
end

function Companions.beside(dest)
	return { zone = dest.zone, x = dest.x + 1, y = dest.y, z = dest.z, cell = dest.cell }
end

function Companions:switchTo(pCreature, dest)
	if pCreature == nil or dest == nil then return end
	if isZoneEnabled ~= nil and not isZoneEnabled(dest.zone) then
		print("[Companions] ERROR zone not enabled: " .. tostring(dest.zone))
		return
	end
	-- switchZone takes planet, x, z, y, cell. The third number is height.
	SceneObject(pCreature):switchZone(dest.zone, dest.x, dest.z, dest.y, dest.cell)
end

function Companions:schedulePlace(pCreature, dest, caller, where)
	if pCreature == nil or dest == nil then return end
	local payload = string.format("%s|%.3f|%.3f|%.3f|%.0f|%s|%s", dest.zone, dest.x, dest.y, dest.z, dest.cell, where or "player", caller or "")
	if createEvent ~= nil then
		createEvent(2000, "Companions", "placePending", pCreature, payload)
	else
		self:placePending(pCreature, payload)
	end
end

function Companions:placePending(pCreature, args)
	if pCreature == nil or type(args) ~= "string" then return end
	if CreatureObject ~= nil and PlayerObject ~= nil then
		local ghost = CreatureObject(pCreature):getPlayerObject()
		if ghost == nil or not PlayerObject(ghost):isOnline() then return end
	end
	local zone, x, y, z, cell, where, caller = args:match("^([^|]+)|([^|]+)|([^|]+)|([^|]+)|([^|]+)|([^|]+)|([^|]*)$")
	local dest = self.parseHome(table.concat({ zone, x, y, z, cell }, "|"))
	if dest == nil then
		print("[Companions] ERROR bad place payload")
		return
	end
	self:switchTo(pCreature, dest)
	local follow = (caller or "") .. "|" .. (where or "player")
	if createEvent ~= nil then
		createEvent(2000, "Companions", "finishArrival", pCreature, follow)
	else
		self:finishArrival(pCreature, follow)
	end
end

function Companions:finishArrival(pCreature, args)
	if pCreature == nil or type(args) ~= "string" then return end
	local caller, where = args:match("^([^|]*)|(.*)$")
	if caller == nil or caller == "" then return end
	local pCaller = Companions.onlinePlayer(caller)
	if pCaller == nil then return end
	local name = CreatureObject(pCreature):getFirstName()
	if name == nil then return end
	local joined = self.tryGroupJoin(pCaller, pCreature)
	local text
	if where == "home" then
		text = joined and (name .. " is home and in your group.") or (name .. " is home.")
	else
		text = joined and (name .. " is here and in your group.") or (name .. " is here.")
	end
	self:say(pCaller, text)
end

function Companions:destination(state, ctx, pPlayer)
	if ctx.home then
		local home = state.homes[ctx.key]
		return { zone = home.zone, x = home.x, y = home.y, z = home.z, cell = home.cell }, "home"
	end
	local here = self.capture(pPlayer)
	if here == nil then return nil, nil end
	return self.beside(here), "player"
end

function Companions:writeRequest(ctx, action, extras)
	if type(extras) ~= "table" then extras = { stance = extras } end
	self.nextId = (self.nextId or 0) + 1
	local req = {
		id = string.format("c%d-%d-%d", os.time(), self.nextId, math.random(100000, 999999)),
		ts = os.time() * 1000,
		action = action,
		accountId = tonumber(ctx.accountId),
		caller = ctx.caller,
		target = ctx.target,
		stance = extras.stance,
		kind = extras.kind,
		targetOid = extras.targetOid,
		session = extras.session,
		profile = extras.profile,
		optionsJson = extras.optionsJson,
	}
	local f = io.open(self.requestPath, "a")
	if f == nil then
		print("[Companions] ERROR cannot write " .. self.requestPath)
		return nil
	end
	f:write(self.requestLine(req) .. "\n")
	f:flush()
	f:close()
	-- The session id is not printed. The manager reads it from the request line.
	print("[Companions] request " .. action .. " " .. ctx.caller .. " -> " .. ctx.target)
	return req.id
end

function Companions:seekResults()
	local f = io.open(self.resultPath, "r")
	if f == nil then
		self.resultOffset = 0
		return
	end
	self.resultOffset = f:seek("end") or 0
	f:close()
end

function Companions:readResults()
	local f = io.open(self.resultPath, "r")
	if f == nil then return end
	f:seek("set", self.resultOffset or 0)
	local text = f:read("*a") or ""
	f:close()
	if text == "" then return end
	local consumed = 0
	local start = 1
	while true do
		local nl = text:find("\n", start, true)
		if nl == nil then break end
		local row = self.parseResult(text:sub(start, nl - 1))
		if row ~= nil then self.inbox[row.id] = row end
		consumed = nl
		start = nl + 1
	end
	self.resultOffset = (self.resultOffset or 0) + consumed
end

function Companions.packWait(meta)
	return table.concat({
		meta.id, tostring(meta.tries or 0), meta.action or "", tostring(meta.accountId or ""),
		meta.target or "", ((meta.success or ""):gsub("|", " ")),
	}, "|")
end

function Companions.unpackWait(text)
	if type(text) ~= "string" then return nil end
	local id, tries, action, accountId, target, success = text:match("^([^|]+)|(%d+)|([^|]*)|([^|]*)|([^|]*)|(.*)$")
	if id == nil then return nil end
	return {
		id = id, tries = tonumber(tries), action = action, accountId = tonumber(accountId),
		target = target, success = success ~= "" and success or nil,
	}
end

function Companions:findResult(id)
	local f = io.open(self.resultPath, "r")
	if f == nil then return nil end
	local size = f:seek("end") or 0
	f:seek("set", math.max(0, size - 16384))
	local text = f:read("*a") or ""
	f:close()
	local found = nil
	for line in text:gmatch("([^\n]*)\n") do
		local row = self.parseResult(line)
		if row ~= nil and row.id == id then found = row end
	end
	return found
end

function Companions:onResult(pPlayer, packed)
	local meta = self.unpackWait(packed)
	if meta == nil or pPlayer == nil then return end
	local row = self:findResult(meta.id)
	if row ~= nil then
		if row.ok then
			if meta.action == "dismiss" then
				local state = self:load()
				self:forget(state, meta.accountId, meta.target)
				self:save(state)
			end
			if meta.success ~= nil then self:say(pPlayer, meta.success) end
		else
			if meta.action == "call" then self:clearPending(meta.accountId, meta.target) end
			if meta.action == "dismiss" then
				local state = self:load()
				local key = meta.accountId ~= nil and meta.target ~= nil and self.key(meta.accountId, meta.target) or nil
				if key ~= nil then state.dismissing[key] = nil end
				self:save(state)
			end
			self:say(pPlayer, row.detail ~= "" and row.detail or "The companion manager refused that.")
		end
		return
	end
	meta.tries = meta.tries + 1
	if meta.tries >= 60 then
		if meta.action == "call" then self:clearPending(meta.accountId, meta.target) end
		if meta.action == "dismiss" then
			local state = self:load()
			local key = meta.accountId ~= nil and self.validName(meta.target) and self.key(meta.accountId, meta.target) or nil
			if key ~= nil then state.dismissing[key] = nil end
			self:save(state)
		end
		self:say(pPlayer, "The companion manager did not answer. It may be stopped.")
		return
	end
	if createEvent ~= nil then
		createEvent(1000, "Companions", "onResult", pPlayer, self.packWait(meta))
	end
end

function Companions:clearPending(accountId, name)
	if accountId == nil or not self.validName(name) then return end
	local state = self:load()
	local key = self.key(accountId, name)
	state.pending[key] = nil
	state.configure[key] = nil
	self:save(state)
end

function Companions:setCharacterHome(pCreature, dest)
	if pCreature == nil or writeScreenPlayData == nil or dest == nil then return end
	writeScreenPlayData(pCreature, "Companions", "home", self.encodeHome(dest))
end

function Companions:clearCharacterHome(pCreature)
	if pCreature == nil or writeScreenPlayData == nil then return end
	writeScreenPlayData(pCreature, "Companions", "home", "")
end

function Companions:perform(pPlayer, targetName, action, stance, kind)
	local state = self:load()
	local ctx = self:context(state, pPlayer, targetName)
	if ctx.called and ctx.target ~= nil then
		local pTarget = Companions.onlinePlayer(ctx.target)
		if pTarget ~= nil then
			local inspection = self.inspect(pTarget)
			if inspection ~= nil then
				ctx.profile = inspection.profile
				local row = state.called[ctx.key]
				if row ~= nil and row.profile ~= inspection.profile then
					row.profile = inspection.profile
					self:save(state)
				end
			end
		end
	end
	local decision = self.decide(ctx, action, stance, kind)
	if not decision.ok then
		self:say(pPlayer, decision.message)
		return decision
	end
	if decision.clearDismissing then
		state.dismissing[ctx.key] = nil
		self:save(state)
	end
	if decision.localAction == "setHome" then
		local pTarget = Companions.onlinePlayer(ctx.target)
		local dest = pTarget ~= nil and self.capture(pTarget) or nil
		if dest == nil then
			self:say(pPlayer, "Could not read where " .. ctx.target .. " is standing.")
			return decision
		end
		state.homes[ctx.key] = {
			accountId = ctx.accountId, name = ctx.target, zone = dest.zone,
			x = dest.x, y = dest.y, z = dest.z, cell = dest.cell,
		}
		self:save(state)
		self:setCharacterHome(pTarget, dest)
		self:say(pPlayer, decision.message)
		return decision
	end
	if decision.localAction == "groupJoin" then
		local pTarget = Companions.onlinePlayer(ctx.target)
		if self.tryGroupJoin(pPlayer, pTarget) then
			self:say(pPlayer, decision.success)
		else
			self:say(pPlayer, ctx.target .. " could not join the group.")
		end
		return decision
	end
	if decision.localAction == "groupLeave" then
		local pTarget = Companions.onlinePlayer(ctx.target)
		if self.tryGroupLeave(pTarget) then
			self:say(pPlayer, decision.success)
		else
			self:say(pPlayer, ctx.target .. " could not leave the group.")
		end
		return decision
	end
	if decision.localAction == "clearHome" then
		state.homes[ctx.key] = nil
		self:save(state)
		local pTarget = Companions.onlinePlayer(ctx.target)
		if pTarget ~= nil then self:clearCharacterHome(pTarget) end
		self:say(pPlayer, decision.message)
		return decision
	end
	if decision.place then
		local dest = self:destination(state, ctx, pPlayer)
		if dest == nil then
			self:say(pPlayer, "Could not read where you are standing.")
			return decision
		end
		self:say(pPlayer, decision.message)
		local pTarget = Companions.onlinePlayer(ctx.target)
		self:schedulePlace(pTarget, dest, ctx.caller, decision.where)
		return decision
	end
	if decision.request ~= nil then
		local extras = { stance = decision.stance, kind = decision.kind }
		if decision.request == "call" then
			local dest = self:destination(state, ctx, pPlayer)
			if dest == nil then
				self:say(pPlayer, "Could not read where you are standing.")
				return decision
			end
			local session, bound = self.mintSession(ctx.accountId)
			if bound and session == nil then
				self:say(pPlayer, "Could not start a companion session.")
				return decision
			end
			local pCached = Companions.cachedPlayer(ctx.target)
			local inspection = pCached ~= nil and self.inspect(pCached) or nil
			local plan = self.callPlan(inspection)
			local oid = ctx.oid
			if inspection ~= nil and inspection.oid ~= nil then oid = inspection.oid end
			if oid == nil and pCached ~= nil then oid = self.objectOid(pCached) end
			if oid ~= nil then self.rememberOid(state, ctx.accountId, ctx.target, oid) end
			state.pending[ctx.key] = {
				accountId = ctx.accountId, name = ctx.target, caller = ctx.caller,
				zone = dest.zone, x = dest.x, y = dest.y, z = dest.z, cell = dest.cell,
				exp = os.time() + 90, where = decision.where, profile = plan.profile,
			}
			if plan.configure then
				state.configure[ctx.key] = true
			else
				state.configure[ctx.key] = nil
			end
			state.dismissing[ctx.key] = nil
			self:save(state)
			extras.targetOid = oid
			extras.session = session
			extras.profile = plan.profile
			extras.optionsJson = self.encodeOptions(plan.profile, plan.options)
		end
		if decision.request == "dismiss" then
			local pTarget = Companions.onlinePlayer(ctx.target)
			if pTarget ~= nil then self.tryGroupLeave(pTarget) end
			state.pending[ctx.key] = nil
			state.configure[ctx.key] = nil
			state.dismissing[ctx.key] = true
			if not ctx.online then state.called[ctx.key] = nil end
			self:save(state)
		end
		if decision.message ~= nil then self:say(pPlayer, decision.message) end
		local id = self:writeRequest(ctx, decision.request, extras)
		if id == nil then
			self:say(pPlayer, "Could not reach the companion manager.")
			if decision.request == "call" then self:clearPending(ctx.accountId, ctx.target) end
			return decision
		end
		if createEvent ~= nil then
			createEvent(1000, "Companions", "onResult", pPlayer, self.packWait({
				id = id,
				tries = 0,
				action = decision.request,
				success = decision.success,
				accountId = ctx.accountId,
				target = ctx.target,
			}))
		end
	end
	return decision
end

function Companions:openCommands(pPlayer, targetName)
	if SuiListBox == nil then
		self:say(pPlayer, "The command window is not available.")
		return
	end
	local sui = SuiListBox.new("Companions", "onSui")
	sui.setTitle(targetName)
	sui.setPrompt("Companion commands")
	for _, option in ipairs(self.commandRows()) do
		sui.add(option.label, option.action)
	end
	writeScreenPlayData(pPlayer, "Companions", "suiTarget", targetName)
	sui.sendTo(pPlayer)
end

function Companions.commandRows()
	local rows = {}
	for _, option in ipairs(Companions.OPTIONS) do
		if option.action ~= nil and option.action ~= "sui" then table.insert(rows, option) end
	end
	return rows
end

function Companions:onSui(pPlayer, _pSui, eventIndex, args)
	if pPlayer == nil or eventIndex == 1 then return end
	local rows = self.commandRows()
	local target = readScreenPlayData(pPlayer, "Companions", "suiTarget")
	local index = tonumber(args)
	if not self.validName(target) or index == nil then return end
	local option = rows[index + 1]
	if option == nil then return end
	self:perform(pPlayer, target, option.action, option.stance, option.kind)
end

function Companions:deviceName(pItem)
	if pItem == nil then return nil end
	local name = SceneObject(pItem):getCustomObjectName()
	if not self.validName(name) then return nil end
	return name
end

function Companions:ownsDevice(pPlayer, pItem)
	if pPlayer == nil or pItem == nil then return false end
	if not SceneObject(pItem):isASubChildOf(pPlayer) then return false end
	return SceneObject(pItem):getTemplateObjectPath() == self.TEMPLATE
end

CompanionDatapadMenuComponent = {}

function CompanionDatapadMenuComponent:fillObjectMenuResponse(pSceneObject, pMenuResponse, pPlayer)
	if not Companions:ownsDevice(pPlayer, pSceneObject) then return end
	local name = Companions:deviceName(pSceneObject)
	if name == nil then return end
	local state = Companions:load()
	local ctx = Companions:context(state, pPlayer, name)
	if not ctx.known or ctx.self then return end
	local menu = LuaObjectMenuResponse(pMenuResponse)
	for _, option in ipairs(Companions.OPTIONS) do
		if option.parent ~= nil then
			menu:addRadialMenuItemToRadialID(option.parent, option.id, option.callback, option.label)
		else
			menu:addRadialMenuItem(option.id, option.callback, option.label)
		end
	end
end

CompanionPlayerMenu = {}

function CompanionPlayerMenu.rowsFor(pSceneObject, pPlayer)
	if pSceneObject == nil or pPlayer == nil or pSceneObject == pPlayer then return nil, nil end
	local name = CreatureObject(pSceneObject):getFirstName()
	if not Companions.validName(name) then return nil, nil end
	local state = Companions:load()
	local ctx = Companions:context(state, pPlayer, name)
	if not ctx.known or ctx.self or not ctx.called or not ctx.online then return nil, nil end
	if ctx.calledBy == nil or ctx.caller == nil or ctx.calledBy:lower() ~= ctx.caller:lower() then return nil, nil end
	local profile = ctx.profile
	local performance = {}
	local inspection = Companions.inspect(pSceneObject)
	if inspection ~= nil then
		profile = inspection.profile
		performance = { dance = inspection.dance, music = inspection.music }
	end
	return ctx.target, Companions.playerMenu(profile, performance, ctx.withCaller)
end

function CompanionPlayerMenu:fillObjectMenuResponse(pSceneObject, pMenuResponse, pPlayer)
	local ok, err = pcall(function()
		local name, rows = CompanionPlayerMenu.rowsFor(pSceneObject, pPlayer)
		if name == nil or rows == nil then return end
		local menu = LuaObjectMenuResponse(pMenuResponse)
		menu:addRadialMenuItem(Companions.PLAYER_ROOT, 3, "Companion")
		for _, option in ipairs(rows) do
			menu:addRadialMenuItemToRadialID(Companions.PLAYER_ROOT, option.id, 3, option.label)
		end
	end)
	if not ok then print("[Companions] player menu: " .. tostring(err)) end
end

function CompanionPlayerMenu:handleObjectMenuSelect(pSceneObject, pPlayer, selectedID)
	local ok, err = pcall(function()
		local name, rows = CompanionPlayerMenu.rowsFor(pSceneObject, pPlayer)
		if name == nil or rows == nil then return end
		if selectedID == Companions.PLAYER_ROOT then
			Companions:openCommands(pPlayer, name)
			return
		end
		for _, option in ipairs(rows) do
			if option.id == selectedID then
				Companions:perform(pPlayer, name, option.action, option.stance, option.kind)
				return
			end
		end
	end)
	if not ok then print("[Companions] player menu: " .. tostring(err)) end
	return 0
end

function CompanionDatapadMenuComponent:handleObjectMenuSelect(pSceneObject, pPlayer, selectedID)
	local ok, err = pcall(function()
		if not Companions:ownsDevice(pPlayer, pSceneObject) then return end
		local name = Companions:deviceName(pSceneObject)
		if name == nil then return end
		local picked = nil
		for _, option in ipairs(Companions.OPTIONS) do
			if option.id == selectedID then picked = option break end
		end
		if picked == nil or picked.action == nil then return end
		if picked.action == "sui" then
			Companions:openCommands(pPlayer, name)
		else
			Companions:perform(pPlayer, name, picked.action, picked.stance, picked.kind)
		end
	end)
	if not ok then print("[Companions] menu: " .. tostring(err)) end
	return 0
end

function Companions:restoreHome(state, pPlayer, accountId, name)
	if readScreenPlayData == nil then return end
	local key = self.key(accountId, name)
	if state.homes[key] ~= nil then return end
	local raw = readScreenPlayData(pPlayer, "Companions", "home")
	local home = self.parseHome(raw)
	if home == nil then return end
	home.accountId = accountId
	home.name = name
	state.homes[key] = home
end

function Companions:refreshPlayer(pPlayer, state)
	local accountId = self.accountOf(pPlayer)
	local mine = CreatureObject(pPlayer):getFirstName()
	if accountId == nil or not self.validName(mine) then return end
	self.remember(state, accountId, mine)
	self.rememberOid(state, accountId, mine, self.objectOid(pPlayer))
	self:restoreHome(state, pPlayer, accountId, mine)
	local pDatapad = SceneObject(pPlayer):getSlottedObject("datapad")
	if pDatapad == nil then
		print("[Companions] ERROR no datapad for " .. mine)
		return
	end
	local roster = self.others(self.roster(state, accountId), mine)
	local wanted = {}
	for _, row in ipairs(roster) do wanted[row.name:lower()] = row.name end
	local previous = ""
	if readScreenPlayData ~= nil then
		previous = readScreenPlayData(pPlayer, "Companions", "names") or ""
	end
	for entry in string.gmatch(previous, "[^|,]+") do
		if wanted[entry:lower()] == nil and readScreenPlayData ~= nil then
			local oid = tonumber(readScreenPlayData(pPlayer, "Companions", "oid:" .. entry))
			if oid ~= nil and getSceneObject ~= nil then
				local pItem = getSceneObject(oid)
				if pItem ~= nil and self:ownsDevice(pPlayer, pItem) and self:deviceName(pItem) == entry then
					SceneObject(pItem):destroyObjectFromDatabase()
				end
			end
			if writeScreenPlayData ~= nil then writeScreenPlayData(pPlayer, "Companions", "oid:" .. entry, "") end
		end
	end
	local listed = {}
	for _, row in ipairs(roster) do
		self:ensureDevice(pPlayer, pDatapad, row.name)
		if row.oid ~= nil then self.rememberOid(state, accountId, row.name, row.oid) end
		table.insert(listed, row.name)
	end
	table.sort(listed)
	if writeScreenPlayData ~= nil then
		writeScreenPlayData(pPlayer, "Companions", "names", table.concat(listed, ","))
	end
	self:save(state)
	print("[Companions] datapad " .. mine .. ": " .. table.concat(listed, ", "))
	self:say(pPlayer, "Datapad companions: " .. (#listed > 0 and table.concat(listed, ", ") or "none yet"))
end

function Companions:ensureDevice(pPlayer, pDatapad, name)
	local existing = nil
	if readScreenPlayData ~= nil and getSceneObject ~= nil then
		local oid = tonumber(readScreenPlayData(pPlayer, "Companions", "oid:" .. name))
		if oid ~= nil then existing = getSceneObject(oid) end
	end
	if existing == nil then
		local size = SceneObject(pDatapad):getContainerObjectsSize()
		for i = 0, size - 1 do
			local pItem = SceneObject(pDatapad):getContainerObject(i)
			if pItem ~= nil and SceneObject(pItem):getTemplateObjectPath() == self.TEMPLATE and self:deviceName(pItem) == name then
				existing = pItem
				break
			end
		end
	end
	if existing == nil or not self:ownsDevice(pPlayer, existing) then
		if giveItem == nil then return end
		existing = giveItem(pDatapad, self.TEMPLATE, -1)
		if existing == nil then
			print("[Companions] ERROR datapad refused an entry for " .. name)
			return
		end
	end
	SceneObject(existing):setCustomObjectName(name)
	SceneObject(existing):setObjectMenuComponent("CompanionDatapadMenuComponent")
	if writeScreenPlayData ~= nil then
		writeScreenPlayData(pPlayer, "Companions", "oid:" .. name, string.format("%.0f", SceneObject(existing):getObjectID()))
	end
end

function Companions:sendConfigure(pCaller, accountId, name, profile, options, oid)
	if pCaller == nil then return end
	local state = self:load()
	local ctx = self:context(state, pCaller, name)
	local id = self:writeRequest(ctx, "configure", {
		profile = profile,
		targetOid = oid,
		optionsJson = self.encodeOptions(profile, options),
	})
	if id ~= nil and createEvent ~= nil then
		createEvent(1000, "Companions", "onResult", pCaller, self.packWait({
			id = id, tries = 0, action = "configure", accountId = accountId, target = name,
		}))
	end
end

function Companions:onLogin(pPlayer)
	if pPlayer == nil then return end
	local state = self:load()
	local name = CreatureObject(pPlayer):getFirstName()
	local accountId = self.accountOf(pPlayer)
	if accountId == nil or not self.validName(name) then return end
	self.remember(state, accountId, name)
	self.rememberOid(state, accountId, name, self.objectOid(pPlayer))
	self:restoreHome(state, pPlayer, accountId, name)
	local key = self.key(accountId, name)
	local pending = state.pending[key]
	if pending ~= nil then
		state.pending[key] = nil
		state.dismissing[key] = nil
		local profile = pending.profile
		local configureOptions = nil
		local oid = state.oids[key]
		if state.configure[key] then
			local inspection = self.inspect(pPlayer)
			if inspection ~= nil then
				profile = inspection.profile
				configureOptions = inspection.options
				oid = inspection.oid or oid
				state.configure[key] = nil
			end
		end
		if oid ~= nil then state.oids[key] = oid end
		state.called[key] = { accountId = accountId, name = name, caller = pending.caller, profile = profile }
		self:save(state)
		if configureOptions ~= nil then
			local pCaller = Companions.onlinePlayer(pending.caller)
			self:sendConfigure(pCaller, accountId, name, profile, configureOptions, oid)
		end
		self:schedulePlace(pPlayer, pending, pending.caller, pending.where)
	else
		state.called[key] = nil
		state.configure[key] = nil
		state.dismissing[key] = nil
		self:save(state)
	end
	self:refreshPlayer(pPlayer, self:load())
end

function Companions:onLogout(pPlayer)
	if pPlayer == nil then return end
	local name = CreatureObject(pPlayer):getFirstName()
	local accountId = self.accountOf(pPlayer)
	if accountId == nil or not self.validName(name) then return end
	local state = self:load()
	self:forget(state, accountId, name)
	self:save(state)
	print("[Companions] logout " .. name)
end

function Companions.installHooks()
	if PlayerTriggers == nil or PlayerTriggers._companionsWrapped then return end
	local previousIn = PlayerTriggers.playerLoggedIn
	local previousOut = PlayerTriggers.playerLoggedOut
	function PlayerTriggers:playerLoggedIn(pPlayer)
		if previousIn ~= nil then previousIn(self, pPlayer) end
		local ok, err = pcall(function() Companions:onLogin(pPlayer) end)
		if not ok then print("[Companions] login hook: " .. tostring(err)) end
	end
	function PlayerTriggers:playerLoggedOut(pPlayer)
		if previousOut ~= nil then previousOut(self, pPlayer) end
		local ok, err = pcall(function() Companions:onLogout(pPlayer) end)
		if not ok then print("[Companions] logout hook: " .. tostring(err)) end
	end
	PlayerTriggers._companionsWrapped = true
end

local function onlinePlayer(name)
	if not Companions.validName(name) or getPlayerByName == nil then
		print("[Companions] ERROR need an online first name")
		return nil
	end
	local pPlayer = Companions.onlinePlayer(name)
	if pPlayer == nil then
		print("[Companions] ERROR " .. name .. " is not online")
		return nil
	end
	return pPlayer
end

function Companions:ping()
	local f = io.open(self.statePath, "a")
	if f == nil then
		print("[Companions] ERROR cannot write " .. self.statePath)
		return
	end
	f:close()
	print("[Companions] OK ping")
end

function Companions:refresh(name)
	local pPlayer = onlinePlayer(name)
	if pPlayer == nil then return end
	local state = self:load()
	self:refreshPlayer(pPlayer, state)
end

function Companions:list(name)
	local pPlayer = onlinePlayer(name)
	if pPlayer == nil then return end
	local pDatapad = SceneObject(pPlayer):getSlottedObject("datapad")
	if pDatapad == nil then
		print("[Companions] ERROR no datapad")
		return
	end
	local size = SceneObject(pDatapad):getContainerObjectsSize()
	local found = 0
	for i = 0, size - 1 do
		local pItem = SceneObject(pDatapad):getContainerObject(i)
		if pItem ~= nil and SceneObject(pItem):getTemplateObjectPath() == self.TEMPLATE then
			local label = SceneObject(pItem):getCustomObjectName()
			print(string.format("[Companions] entry %s oid=%.0f", tostring(label), SceneObject(pItem):getObjectID()))
			found = found + 1
		end
	end
	print("[Companions] " .. tostring(found) .. " companion entries")
end

function Companions:check(caller, target)
	local pPlayer = onlinePlayer(caller)
	if pPlayer == nil then return end
	local state = self:load()
	local ctx = self:context(state, pPlayer, target)
	print(string.format(
		"[Companions] check caller=%s target=%s account=%s known=%s self=%s online=%s called=%s home=%s grouped=%s profile=%s",
		tostring(ctx.caller), tostring(ctx.target), tostring(ctx.accountId), tostring(ctx.known),
		tostring(ctx.self), tostring(ctx.online), tostring(ctx.called), tostring(ctx.home),
		tostring(ctx.grouped), tostring(ctx.profile)
	))
end

function Companions:preview(caller, target, action, stance)
	local pPlayer = onlinePlayer(caller)
	if pPlayer == nil then return end
	local state = self:load()
	local ctx = self:context(state, pPlayer, target)
	local decision = self.decide(ctx, action, stance)
	print(string.format(
		"[Companions] preview %s ok=%s request=%s where=%s %s",
		tostring(action), tostring(decision.ok), tostring(decision.request), tostring(decision.where), tostring(decision.message or decision.success)
	))
end

function Companions:start()
	self.installHooks()
	self:seekResults()
end

if registerScreenPlay ~= nil then
	registerScreenPlay("Companions", true)
end
if PlayerTriggers ~= nil then
	Companions.installHooks()
end
Companions:seekResults()

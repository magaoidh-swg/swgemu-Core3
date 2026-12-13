-- Companions
--
-- Why:  a player plays their other characters at their side, driven by the
--       server, so one client and one person run a whole group.
-- What: a datapad entry per other character of the account (Call, Dismiss,
--       Character...: the companion's sheet in SUI lists), the
--       owner's radial on a called companion, profiles, rotations, heals,
--       profession actions and voice orders. The behaviour itself is the C++
--       CompanionManager; this file asks for it.
-- How:  this screenplay, companion_trainer.lua (trainer hooks) and the
--       companion_entry datapad template, all in custom_scripts. Docs:
--       docs/systems/companions.md; details in README.md beside this file.
--
-- Companion screenplay. Any other character on the player's account can be
-- called. The server spawns and drives that character; this file only
-- offers the radials, asks for the spawn, and hands the controller a
-- rotation and a heal list.
--
-- Each worker thread has its own Lua state. Nothing that must survive
-- until the next call is stored on this table. Datapad bookkeeping is
-- screenplay data on the player. Trainer choices are shared memory
-- through writeData, the same way the profession trainer remembers a skill.

Companions = {}

-- The datapad entry: the client shows the pet control icon; the server keeps the
-- data item type and adds an examine window (object/intangible/pet/companion_entry.lua).
Companions.TEMPLATE = "object/intangible/pet/companion_entry.iff"
-- Entries made before 2026-12-12 used a plain data item (a scroll). They are
-- replaced when found.
Companions.LEGACY_TEMPLATE = "object/intangible/data_item/data_item.iff"
Companions.FOLLOW_DISTANCE = 2
Companions.MIN_INTERVAL_MS = 1000
Companions.MAX_ROTATION = 6
-- Health percent at which the controller starts looking for a heal.
Companions.HEAL_THRESHOLD = 70
-- NpcConversationStartCommand refuses a talk past 5 metres (distance squared 25).
Companions.TRAIN_RANGE = 5
-- StringList stores the option count in a byte (StringList.h).
Companions.MAX_CONVO_OPTIONS = 255
Companions.PLAYER_ROOT = 68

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

Companions.DANCES = {
	"basic", "basic2", "rhythmic", "rhythmic2", "formal", "popular", "poplock",
	"lyrical", "exotic", "exotic2", "exotic3", "exotic4", "footloose",
	"theatrical", "theatrical2", "breakdance",
}

Companions.SONGS = {
	"starwars1", "starwars2", "starwars3", "starwars4", "rock", "folk",
	"ballad", "funk", "waltz", "virtuoso", "western",
}

-- Every damaging special of each weapon line, from bin/scripts/commands,
-- ordered by damageMultiplier / speedMultiplier (damage per unit of time),
-- best first. All tiers are listed: buildRotation keeps the ones the
-- character has, so a novice and a master of the same line both get a full
-- rotation. Pistols, carbines and rifles include the Marksman shots any
-- ranged weapon can use; lightsabers include the saber throws and slashes.
-- Left out: commands with no damage (aim, warning and threaten shots) and
-- snipershot, a fixed 135 that does not scale with the weapon.
-- Rocket launchers and particle beams have no specials of their own.
Companions.ROTATIONS = {
	saber1 = {
		"saber1hhit2", "saber1hcombohit2", "saberslash2", "saber1hcombohit1",
		"saber1hcombohit3", "saber1hflurry", "saber1hflurry2", "saber1hhit3",
		"saber1hheadhit3", "saber1hheadhit2", "saber1hhit1", "saber1hheadhit1",
		"saberslash1", "saberthrow1", "saberthrow2", "saberthrow3",
	},
	saber2 = {
		"saber2hhit2", "saberslash2", "saber2hbodyhit2", "saber2hphantom", "saber2hfrenzy",
		"saber2hhit3", "saber2hsweep2", "saber2hbodyhit3", "saber2hhit1", "saber2hsweep1",
		"saber2hsweep3", "saber2hbodyhit1", "saberslash1", "saberthrow1", "saberthrow2",
		"saberthrow3",
	},
	saberpole = {
		"saberpolearmspinattack3", "saberpolearmhit2", "saberslash2", "saberpolearmleghit2",
		"saberpolearmdervish", "saberpolearmdervish2", "saberpolearmhit3",
		"saberpolearmleghit3", "saberpolearmleghit1", "saberpolearmhit1", "saberslash1",
		"saberthrow1", "saberthrow2", "saberpolearmspinattack2", "saberpolearmspinattack1",
		"saberthrow3",
	},
	unarmed = {
		"unarmedlunge2", "unarmedhit3", "unarmedhit1", "unarmedlunge1", "unarmedbodyhit1",
		"unarmedheadhit1", "unarmedleghit1", "unarmedhit2", "unarmedspinattack2",
		"unarmedcombo1", "unarmedspinattack1", "unarmedcombo2", "unarmedblind1",
		"unarmeddizzy1", "unarmedknockdown2", "unarmedknockdown1", "unarmedstun1",
	},
	onehand = {
		"melee1hhit2", "melee1hhit3", "melee1hscatterhit1", "melee1hhit1",
		"melee1hscatterhit2", "melee1hbodyhit3", "melee1hdizzyhit2", "melee1hhealthhit2",
		"melee1hblindhit1", "melee1hdizzyhit1", "melee1hlunge1", "melee1hspinattack1",
		"melee1hbodyhit2", "melee1hlunge2", "melee1hspinattack2", "melee1hblindhit2",
		"melee1hbodyhit1", "melee1hhealthhit1",
	},
	twohand = {
		"melee2hhit3", "melee2hheadhit3", "melee2harea2", "melee2hhit2", "melee2hheadhit2",
		"melee2harea1", "melee2hhit1", "melee2hspinattack1", "melee2harea3",
		"melee2hspinattack2", "melee2hheadhit1", "melee2hmindhit2", "melee2hsweep1",
		"melee2hsweep2", "melee2hmindhit1", "melee2hlunge1", "melee2hlunge2",
	},
	polearm = {
		"polearmhit3", "polearmhit1", "polearmsweep1", "polearmhit2", "polearmleghit1",
		"polearmarea1", "polearmleghit2", "polearmleghit3", "polearmarea2",
		"polearmspinattack2", "polearmsweep2", "polearmactionhit2", "polearmstun2",
		"polearmspinattack1", "polearmstun1", "polearmlunge2", "polearmactionhit1",
		"polearmlunge1",
	},
	pistol = {
		"bodyshot3", "bodyshot2", "pointblankarea2", "overchargeshot1", "stoppingshot",
		"fanshot", "pistolmeleedefense2", "bodyshot1", "fastblast", "overchargeshot2",
		"diveshot", "kipupshot", "rollshot", "pointblanksingle2", "lastditch", "eyeshot",
		"healthshot2", "pistolmeleedefense1", "disarmingshot2", "doubletap", "bleedingshot",
		"disarmingshot1", "pointblankarea1", "pointblanksingle1", "torsoshot",
		"multitargetpistolshot", "suppressionfire1", "lowblow", "healthshot1", "panicshot",
	},
	carbine = {
		"cripplingshot", "scattershot2", "fullautosingle2", "overchargeshot1", "burstshot1",
		"burstshot2", "underhandshot", "overchargeshot2", "suppressionfire2", "scattershot1",
		"wildshot2", "fullautoarea2", "fullautosingle1", "pointblankarea1",
		"pointblanksingle1", "confusionshot", "chargeshot2", "knockdownfire", "sprayshot",
		"wildshot1", "actionshot2", "chargeshot1", "legshot2", "legshot3", "fullautoarea1",
		"suppressionfire1", "actionshot1", "legshot1",
	},
	rifle = {
		"strafeshot2", "overchargeshot1", "flushingshot2", "startleshot2", "overchargeshot2",
		"headshot2", "headshot3", "mindshot1", "mindshot2", "pointblankarea1",
		"pointblanksingle1", "concealshot", "flurryshot2", "surpriseshot", "flurryshot1",
		"flushingshot1", "startleshot1", "strafeshot1", "headshot1", "suppressionfire1",
	},
	heavy_acid = {
		"fireacidsingle2", "fireacidcone2", "fireacidcone1", "fireacidsingle1",
	},
	heavy_lightning = {
		"firelightningsingle2", "firelightningcone2", "firelightningcone1",
		"firelightningsingle1",
	},
	heavy_flame = {
		"flamesingle2", "flamecone2", "flamecone1", "flamesingle1",
	},
	heavy_particle = {},
	heavy_rocket = {},
	heavy = {},
	unknown = {},
}

-- Offensive Force powers, strongest first. They work with any weapon or
-- none, cost Force rather than HAM, and reach further than a saber.
Companions.FORCE_ATTACKS = {
	"forcelightningsingle2", "forcelightningcone2", "mindblast2", "forcechoke",
	"forcelightningsingle1", "forcelightningcone1", "mindblast1",
}

-- Heal commands the character may actually have, best first. The controller
-- uses the first one that is usable on the target it picked (owner, then a
-- group member, then the companion). Other-target heals come before self
-- heals so the owner is not offered a self-only Force heal first.
-- Amounts are from the command scripts. Profession boxes live in
-- datatables/skill/skills.iff (loaded by SkillManager::loadClientData), which
-- is not in this tree; hasAbility is how a granted box shows up here.
-- Left out on purpose: battle fatigue, healenhance, pet and droid heals,
-- medical forage, and combat shots. Those do not restore health, and an
-- earlier usable one would be spent instead of a damage heal.
Companions.HEALS = {
	"totalhealother",
	"healallother2",
	"healdamage",
	"quickheal",
	"healallother1",
	"tenddamage",
	"tenddamagetool",
	"totalhealself",
	"healallself2",
	"healhealthself2",
	"healactionself2",
	"healmindself2",
	"healallself1",
	"healhealthself1",
	"healactionself1",
	"healmindself1",
	"healmind",
	"healwound",
	"tendwound",
	"tendwoundstool",
	"healhealthwoundother2",
	"healactionwoundother2",
	"healmindwoundother2",
	"healhealthwoundother1",
	"healactionwoundother1",
	"healmindwoundother1",
	"healhealthwoundself2",
	"healactionwoundself2",
	"healmindwoundself2",
	"healhealthwoundself1",
	"healactionwoundself1",
	"healmindwoundself1",
	"healstate",
	"healstatesother",
	"firstaid",
	"curepoison",
	"curedisease",
	"forcecurepoison",
	"forcecuredisease",
	"healstatesself",
}

function Companions.binding(name)
	local fn = _G[name]
	if type(fn) == "function" then return fn end
	return nil
end

function Companions.controllerReady()
	return Companions.binding("spawnCompanion") ~= nil and Companions.binding("getAccountCharacters") ~= nil
end

function Companions.validName(name)
	if type(name) ~= "string" then return false end
	if #name < 1 or #name > 31 then return false end
	return name:match("^[A-Za-z][A-Za-z'%-]*$") ~= nil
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

function Companions.hasAny(has, list)
	if type(has) ~= "function" then return false end
	for _, name in ipairs(list) do
		if has(name) then return true end
	end
	return false
end

-- The profile follows what the character holds, because certifications
-- already decide what it can equip: a weapon makes it a fighter, an
-- instrument a musician. Empty hands fall back to what it can do bare:
-- unarmed specials or Force attacks, then dances, then heals.
-- Heals run in every profile; the profile only sets the opening stance and
-- the radial entries.
function Companions.chooseProfile(held, hasAbility)
	held = type(held) == "string" and held:lower() or ""
	if held:find("^object/weapon/") then return "combat" end
	if held:find("/instrument/", 1, true) then return "entertainer" end
	if type(hasAbility) ~= "function" then return "idle" end
	if Companions.hasAny(hasAbility, Companions.ROTATIONS.unarmed) or Companions.hasAny(hasAbility, Companions.FORCE_ATTACKS) then
		return "combat"
	end
	local dance, _ = Companions.choosePerformance(hasAbility)
	if dance ~= nil then return "entertainer" end
	if Companions.hasAny(hasAbility, Companions.HEALS) then return "support" end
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

-- The controller fires the first command in the list that the server
-- accepts, so the list is a priority order: the best special the character
-- can afford right now, falling back to the plain attack when none is.
-- A character with Force attacks keeps the last slot for the best of them,
-- so a Jedi still uses one when its saber specials are refused; with no
-- weapon specials at all, Force attacks fill the whole list.
function Companions.buildRotation(classKey, hasAbility)
	if type(hasAbility) ~= "function" then hasAbility = function() return false end end
	local specials = Companions.ROTATIONS[classKey] or Companions.ROTATIONS.unknown
	local force = {}
	for _, name in ipairs(Companions.FORCE_ATTACKS) do
		if hasAbility(name) then table.insert(force, name) end
	end
	local rotation = {}
	local limit = Companions.MAX_ROTATION
	if #force > 0 then limit = limit - 1 end
	for _, name in ipairs(specials) do
		if #rotation >= limit then break end
		if hasAbility(name) then
			table.insert(rotation, { name = name, minIntervalMs = Companions.MIN_INTERVAL_MS })
		end
	end
	for _, name in ipairs(force) do
		if #rotation >= Companions.MAX_ROTATION then break end
		table.insert(rotation, { name = name, minIntervalMs = Companions.MIN_INTERVAL_MS })
	end
	if #rotation == 0 and hasAbility("attack") then
		table.insert(rotation, { name = "attack", minIntervalMs = Companions.MIN_INTERVAL_MS })
	end
	return rotation
end

function Companions.rotationCommands(rotation)
	local names = {}
	for _, step in ipairs(rotation or {}) do
		local name = step
		if type(step) == "table" then name = step.name end
		if type(name) == "string" and name ~= "" then
			table.insert(names, name)
		end
	end
	return names
end

-- Profession abilities that are not weapon specials or heals, granted per
-- datatables/skill/skills.iff, and when the controller uses them (see
-- CompanionManager::runActions). Higher ranks come first; a buff the
-- character already has is refused by the command itself. Interval is the
-- wait in seconds before the same entry is tried again.
--   ownerdead  on a dead owner or group member      ownerdown  drag one that is out of reach
--   incap      while incapacitated                  low        in combat below 40% health
--   opener     on the target being fought           combat     on itself (or the owner) in combat
--   peace      on itself out of combat              ownerbuff  on the owner after "Buff me"
--   performing while dancing or playing
Companions.ACTIONS = {
	-- Doctor, Medic
	{ command = "reviveplayer", when = "ownerdead", target = "owner", interval = 5 },
	{ command = "dragincapacitatedplayer", when = "ownerdown", target = "owner", interval = 5 },
	-- Teras Kasi, Jedi
	{ command = "forceofwill", when = "incap", target = "self", interval = 10 },
	{ command = "regainconsciousness", when = "incap", target = "self", interval = 10 },
	-- Jedi Defender. (Smuggler feigndeath is left out: the next hit leaves the
	-- character incapacitated with no recovery, and nobody can stand it up.)
	{ command = "avoidincapacitation", when = "low", target = "self", interval = 30 },
	-- Brawler
	{ command = "intimidate2", when = "opener", target = "enemy", interval = 20 },
	{ command = "intimidate1", when = "opener", target = "enemy", interval = 20 },
	{ command = "warcry2", when = "opener", target = "enemy", interval = 20 },
	{ command = "warcry1", when = "opener", target = "enemy", interval = 20 },
	{ command = "taunt", when = "opener", target = "enemy", interval = 30 },
	-- Squad Leader (the owner leads the group)
	{ command = "volleyfire", when = "opener", target = "enemy", interval = 15 },
	-- Jedi Powers
	{ command = "forceknockdown3", when = "opener", target = "enemy", interval = 20 },
	{ command = "forceknockdown2", when = "opener", target = "enemy", interval = 20 },
	{ command = "forceknockdown1", when = "opener", target = "enemy", interval = 20 },
	{ command = "forceweaken2", when = "opener", target = "enemy", interval = 30 },
	{ command = "forceweaken1", when = "opener", target = "enemy", interval = 30 },
	{ command = "forcethrow2", when = "opener", target = "enemy", interval = 15 },
	{ command = "forcethrow1", when = "opener", target = "enemy", interval = 15 },
	{ command = "forceintimidate2", when = "opener", target = "enemy", interval = 30 },
	{ command = "forceintimidate1", when = "opener", target = "enemy", interval = 30 },
	{ command = "drainforce", when = "opener", target = "enemy", interval = 30 },
	-- Combat Medic (packs from the inventory)
	{ command = "applypoison", when = "opener", target = "enemy", interval = 20 },
	{ command = "applydisease", when = "opener", target = "enemy", interval = 20 },
	-- Brawler, Squad Leader, Ranger, Jedi Enhancements: in combat
	{ command = "berserk2", when = "combat", target = "self", interval = 30 },
	{ command = "berserk1", when = "combat", target = "self", interval = 30 },
	{ command = "rally", when = "combat", target = "self", interval = 30 },
	{ command = "formup", when = "combat", target = "self", interval = 30 },
	{ command = "steadyaim", when = "combat", target = "self", interval = 30 },
	{ command = "rescue", when = "combat", target = "owner", interval = 20 },
	{ command = "forcearmor2", when = "combat", target = "self", interval = 15 },
	{ command = "forcearmor1", when = "combat", target = "self", interval = 15 },
	{ command = "forceshield2", when = "combat", target = "self", interval = 15 },
	{ command = "forceshield1", when = "combat", target = "self", interval = 15 },
	{ command = "forceabsorb2", when = "combat", target = "self", interval = 15 },
	{ command = "forceabsorb1", when = "combat", target = "self", interval = 15 },
	{ command = "forcefeedback2", when = "combat", target = "self", interval = 15 },
	{ command = "forcefeedback1", when = "combat", target = "self", interval = 15 },
	{ command = "forcespeed2", when = "combat", target = "self", interval = 30 },
	{ command = "forcespeed1", when = "combat", target = "self", interval = 30 },
	{ command = "transferforce", when = "combat", target = "owner", interval = 30 },
	{ command = "stopbleeding", when = "combat", target = "self", interval = 15 },
	-- Creature Handler: its pets
	{ command = "enragepets", when = "combat", target = "self", interval = 30 },
	{ command = "emboldenpets", when = "combat", target = "self", interval = 30 },
	-- Brawler, Teras Kasi, Squad Leader, Jedi: kept up between fights
	{ command = "centerofbeing", when = "peace", target = "self", interval = 30 },
	{ command = "powerboost", when = "peace", target = "self", interval = 30 },
	{ command = "boostmorale", when = "peace", target = "self", interval = 60 },
	{ command = "forceresistbleeding", when = "peace", target = "self", interval = 60 },
	{ command = "forceresistdisease", when = "peace", target = "self", interval = 60 },
	{ command = "forceresistpoison", when = "peace", target = "self", interval = 60 },
	{ command = "forceresiststates", when = "peace", target = "self", interval = 60 },
	{ command = "channelforce", when = "peace", target = "self", interval = 60 },
	{ command = "healbattlefatigueself2", when = "peace", target = "self", interval = 60 },
	{ command = "healbattlefatigueself1", when = "peace", target = "self", interval = 60 },
	-- Doctor enhancements, on request
	{ command = "healenhance", args = "health", when = "ownerbuff", target = "owner", interval = 5 },
	{ command = "healenhance", args = "action", when = "ownerbuff", target = "owner", interval = 5 },
	{ command = "healenhance", args = "strength", when = "ownerbuff", target = "owner", interval = 5 },
	{ command = "healenhance", args = "constitution", when = "ownerbuff", target = "owner", interval = 5 },
	{ command = "healenhance", args = "quickness", when = "ownerbuff", target = "owner", interval = 5 },
	{ command = "healenhance", args = "stamina", when = "ownerbuff", target = "owner", interval = 5 },
}

-- Entertainer flourishes while performing; flourish+N is the ability.
for i = 1, 8 do
	table.insert(Companions.ACTIONS, { command = "flourish", args = tostring(i), ability = "flourish+" .. i, when = "performing", target = "self", interval = 40 })
end

-- Dancer and Musician stage effects while performing. The argument is the
-- effect level (1 to 3); the strongest is tried first, then level 1. Effects
-- cost action and set their own cooldown; those that need a player target
-- fail quietly without one.
for _, effect in ipairs({ "spotlight", "colorlights", "dazzle", "distract", "smokebomb", "firejet", "ventriloquism" }) do
	table.insert(Companions.ACTIONS, { command = effect, args = "3", when = "performing", target = "self", interval = 60 })
	table.insert(Companions.ACTIONS, { command = effect, args = "1", when = "performing", target = "self", interval = 60 })
end

-- The entries of Companions.ACTIONS the character has, as handed to
-- setCompanionActions.
function Companions.buildActions(hasAbility)
	if type(hasAbility) ~= "function" then return {} end
	local list = {}
	for _, action in ipairs(Companions.ACTIONS) do
		if hasAbility(action.ability or action.command) then
			table.insert(list, {
				command = action.command,
				args = action.args or "",
				when = action.when,
				target = action.target,
				interval = action.interval,
			})
		end
	end
	return list
end

function Companions.canBuffOwner(actions)
	for _, action in ipairs(actions or {}) do
		if action.when == "ownerbuff" then return true end
	end
	return false
end

function Companions.buildHeals(hasAbility)
	if type(hasAbility) ~= "function" then return {} end
	local list = {}
	for _, name in ipairs(Companions.HEALS) do
		if hasAbility(name) then table.insert(list, name) end
	end
	return list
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

function Companions.sameObject(a, b)
	if a == nil or b == nil then return false end
	if a == b then return true end
	if type(SceneObject) ~= "function" then return false end
	local okA, idA = pcall(function() return SceneObject(a):getObjectID() end)
	local okB, idB = pcall(function() return SceneObject(b):getObjectID() end)
	if not okA or not okB then return false end
	if type(idA) ~= "number" or type(idB) ~= "number" then return false end
	return idA > 0 and idA == idB
end

function Companions.abilityOf(pCreature)
	if pCreature == nil or type(CreatureObject) ~= "function" or type(PlayerObject) ~= "function" then return nil end
	local ok, fn = pcall(function()
		local ghost = CreatureObject(pCreature):getPlayerObject()
		if ghost == nil then return nil end
		local player = PlayerObject(ghost)
		if player == nil or player.hasAbility == nil then return nil end
		return function(name)
			local checked, result = pcall(function() return player:hasAbility(name) end)
			return checked and result == true
		end
	end)
	if not ok then return nil end
	return fn
end

-- Returns the weapon class, the range to fight at, and the template of what
-- is held in the right hand ("" when the hand is empty).
function Companions.weaponOf(pCreature)
	local weaponType, template, ideal, held = nil, "", nil, ""
	if pCreature ~= nil and type(CreatureObject) == "function" then
		local okCreature, creature = pcall(CreatureObject, pCreature)
		if okCreature and creature ~= nil then
			if creature.getWeaponType ~= nil then
				local ok, value = pcall(function() return creature:getWeaponType() end)
				if ok then weaponType = tonumber(value) end
			end
			-- The weapon in hand is in the hold_r slot. default_weapon is the bare
			-- fists every creature carries, and its range is not the range to fight at.
			local pWeapon, inHand = nil, false
			if creature.getSlottedObject ~= nil then
				for _, slot in ipairs({ "hold_r", "default_weapon" }) do
					local ok, value = pcall(function() return creature:getSlottedObject(slot) end)
					if ok and value ~= nil then
						pWeapon = value
						inHand = slot == "hold_r"
						break
					end
				end
			end
			if pWeapon ~= nil and type(SceneObject) == "function" then
				local ok, value = pcall(function() return SceneObject(pWeapon):getTemplateObjectPath() end)
				if ok and type(value) == "string" then
					template = value
					if inHand then held = value end
				end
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
	end
	local classKey = Companions.weaponClass(weaponType, template)
	return classKey, Companions.fightingRange(classKey, ideal), held
end

function Companions.readCharacter(pCreature)
	local creature = CreatureObject(pCreature)
	if creature == nil or creature.hasSkill == nil then return nil end
	local probed, _ = pcall(function() return creature:hasSkill("social_language_basic_speak") end)
	if not probed then return nil end
	local hasAbility = Companions.abilityOf(pCreature) or function() return false end
	local classKey, range, held = Companions.weaponOf(pCreature)
	local profile = Companions.chooseProfile(held, hasAbility)
	local rotation = Companions.buildRotation(classKey, hasAbility)
	local heals = Companions.buildHeals(hasAbility)
	local dance, music = Companions.choosePerformance(hasAbility)
	local actions = Companions.buildActions(hasAbility)
	return {
		profile = profile,
		actions = actions,
		canBuffOwner = Companions.canBuffOwner(actions),
		range = range,
		rotation = rotation,
		heals = heals,
		dance = dance,
		music = music,
		options = { range = range, rotation = rotation },
	}
end

function Companions.inspect(pCreature)
	if pCreature == nil or type(CreatureObject) ~= "function" then return nil end
	local ok, result = pcall(Companions.readCharacter, pCreature)
	if not ok then return nil end
	return result
end

-- Spawn sets the opening stance. Training refreshes the rotation, the heal
-- list and the profession actions only. Login and a companion returned from a mount do not come
-- through here, so a returned companion keeps the settings it left with.
function Companions.configurationFor(reason, inspection)
	inspection = inspection or {}
	local options = inspection.options or {}
	local stance = nil
	if reason == "spawn" then
		stance = inspection.profile == "combat" and "assist" or "passive"
	end
	return {
		commands = Companions.rotationCommands(options.rotation),
		range = options.range or Companions.RANGE.unknown,
		heals = inspection.heals or {},
		threshold = Companions.HEAL_THRESHOLD,
		actions = inspection.actions or {},
		stance = stance,
	}
end

function Companions.applySettings(pCompanion, reason)
	if pCompanion == nil then return nil end
	local inspection = Companions.inspect(pCompanion)
	if inspection == nil then
		inspection = { profile = "idle", heals = {}, options = { range = Companions.RANGE.unknown, rotation = {} } }
	end
	local plan = Companions.configurationFor(reason, inspection)
	local rotationFn = Companions.binding("setCompanionRotation")
	if rotationFn ~= nil then
		pcall(rotationFn, pCompanion, plan.commands, plan.range)
	end
	local healFn = Companions.binding("setCompanionHeals")
	if healFn ~= nil then
		pcall(healFn, pCompanion, plan.heals, plan.threshold)
	end
	local actionsFn = Companions.binding("setCompanionActions")
	if actionsFn ~= nil then
		pcall(actionsFn, pCompanion, plan.actions)
	end
	if plan.stance ~= nil then
		local stanceFn = Companions.binding("setCompanionStance")
		if stanceFn ~= nil then
			pcall(stanceFn, pCompanion, plan.stance)
		end
	end
	return plan
end

function Companions.callCompanion(pOwner, oid)
	local fn = Companions.binding("spawnCompanion")
	if fn == nil then
		return { ok = false, message = "Companions are not available." }
	end
	local ok, companion, reason = pcall(fn, pOwner, oid)
	if not ok then
		return { ok = false, message = "Could not call that character." }
	end
	if companion == nil then
		if type(reason) ~= "string" or reason == "" then
			reason = "Could not call that character."
		end
		return { ok = false, message = reason }
	end
	Companions.applySettings(companion, "spawn")
	return { ok = true, companion = companion }
end

function Companions.dismiss(pCompanion)
	local fn = Companions.binding("dismissCompanion")
	if fn == nil or pCompanion == nil then return false end
	local ok, result = pcall(fn, pCompanion)
	return ok and (result == true or result == 1)
end

-- The datapad entry's options. With `spawned` given, only those that apply:
-- Call while the companion is away; Dismiss and Character... while it is out
-- (#105, #107). Without it, all of them, so a selection made just before the
-- state changed still finds its action.
-- Character... lives here, not on the companion's radial: the client shows
-- server-written labels only for radial ids 68 to 77 (SERVER_MENU1..10), and the
-- companion radial uses all ten.
function Companions.datapadEntries(spawned)
	if not Companions.controllerReady() then return {} end
	local call = { id = 44, label = "Call", action = "call" }
	local dismiss = { id = 59, label = "Dismiss", action = "dismiss" }
	local character = nil
	if Companions.binding("getCompanionSheet") ~= nil then
		character = { id = 68, label = "Character...", action = "character" }
	end
	if spawned == false then return { call } end
	local rows = spawned == true and { dismiss } or { call, dismiss }
	if character ~= nil then table.insert(rows, character) end
	return rows
end

-- Radial children use the client's server-menu ids 69 to 77 under root 68.
-- Each action keeps its id in every state, so a selection made just before
-- the companion died or changed weapon cannot land on a different action.
-- Combat and entertainer entries never show together and share 72 to 74.
Companions.MENU_IDS = {
	follow = 69, revive = 69, stay = 70, dismiss = 71,
	assist = 72, dance = 72, passive = 73, music = 73, stop = 74,
	buffowner = 75, inventory = 76, equip = 77,
}

function Companions.numberMenu(rows)
	for _, row in ipairs(rows) do
		row.id = Companions.MENU_IDS[row.action]
	end
	return rows
end

-- extras: { canBuffOwner = true } when the companion has owner buffs.
function Companions.playerMenu(profile, performance, dead, extras)
	performance = performance or {}
	extras = extras or {}
	local rows = {}
	if dead then
		if Companions.binding("reviveCompanion") ~= nil then
			table.insert(rows, { label = "Revive", action = "revive" })
		end
		if Companions.binding("dismissCompanion") ~= nil then
			table.insert(rows, { label = "Dismiss", action = "dismiss" })
		end
		return Companions.numberMenu(rows)
	end
	if Companions.binding("setCompanionMode") ~= nil then
		table.insert(rows, { label = "Follow", action = "follow" })
		table.insert(rows, { label = "Stay", action = "stay" })
	end
	if Companions.binding("dismissCompanion") ~= nil then
		table.insert(rows, { label = "Dismiss", action = "dismiss" })
	end
	if profile == "combat" and Companions.binding("setCompanionStance") ~= nil then
		table.insert(rows, { label = "Assist", action = "assist" })
		table.insert(rows, { label = "Passive", action = "passive" })
	elseif profile == "entertainer" and Companions.binding("companionPerform") ~= nil then
		if performance.dance ~= nil then
			table.insert(rows, { label = "Dance", action = "dance", performance = performance.dance })
		end
		if performance.music ~= nil then
			table.insert(rows, { label = "Play music", action = "music", performance = performance.music })
		end
		table.insert(rows, { label = "Stop performing", action = "stop", performance = "" })
	end
	if extras.canBuffOwner and Companions.binding("companionBuffOwner") ~= nil then
		table.insert(rows, { label = "Buff me", action = "buffowner" })
	end
	if Companions.binding("openCompanionInventory") ~= nil then
		table.insert(rows, { label = "Open inventory", action = "inventory" })
	end
	if Companions.binding("getCompanionEquippable") ~= nil and Companions.binding("companionEquip") ~= nil then
		table.insert(rows, { label = "Equip...", action = "equip" })
	end
	return Companions.numberMenu(rows)
end

function Companions.accountOf(pPlayer)
	if pPlayer == nil or type(CreatureObject) ~= "function" or type(PlayerObject) ~= "function" then return nil end
	local ok, id = pcall(function()
		local ghost = CreatureObject(pPlayer):getPlayerObject()
		if ghost == nil then return nil end
		return PlayerObject(ghost):getAccountID()
	end)
	if not ok or type(id) ~= "number" or id < 1 then return nil end
	return id
end

function Companions.accountRoster(accountId, playing)
	local fn = Companions.binding("getAccountCharacters")
	if fn == nil or accountId == nil then return {} end
	local ok, rows = pcall(fn, accountId)
	if not ok or type(rows) ~= "table" then return {} end
	local mine = type(playing) == "string" and playing:lower() or ""
	local list = {}
	for _, row in ipairs(rows) do
		if type(row) == "table" and Companions.validName(row.firstName) and row.firstName:lower() ~= mine then
			local oid = row.oid
			if type(oid) == "string" and oid:match("^%d+$") ~= nil then oid = tonumber(oid) end
			if type(oid) == "number" and oid > 0 then
				table.insert(list, { name = row.firstName, oid = oid })
			end
		end
	end
	table.sort(list, function(a, b) return a.name:lower() < b.name:lower() end)
	return list
end

function Companions.findRoster(roster, name)
	if not Companions.validName(name) then return nil end
	for _, row in ipairs(roster or {}) do
		if row.name:lower() == name:lower() then return row end
	end
	return nil
end

function Companions.findSpawned(pOwner, name)
	local fn = Companions.binding("getCompanions")
	if fn == nil or not Companions.validName(name) or type(CreatureObject) ~= "function" then return nil end
	local ok, list = pcall(fn, pOwner)
	if not ok or type(list) ~= "table" then return nil end
	for _, pCompanion in ipairs(list) do
		local named, theirName = pcall(function() return CreatureObject(pCompanion):getFirstName() end)
		if named and type(theirName) == "string" and theirName:lower() == name:lower() then
			return pCompanion
		end
	end
	return nil
end

function Companions:say(pPlayer, text)
	if pPlayer == nil or text == nil or text == "" or type(CreatureObject) ~= "function" then return end
	local ok, err = pcall(function()
		CreatureObject(pPlayer):sendSystemMessage(text)
		print("[Companions] " .. tostring(CreatureObject(pPlayer):getFirstName()) .. ": " .. text)
	end)
	if not ok then print("[Companions] " .. tostring(err)) end
end

function Companions:callByName(pPlayer, name)
	local mine = nil
	if type(CreatureObject) == "function" then
		local ok, value = pcall(function() return CreatureObject(pPlayer):getFirstName() end)
		if ok then mine = value end
	end
	if type(mine) == "string" and mine:lower() == tostring(name):lower() then
		self:say(pPlayer, "You cannot call the character you are playing.")
		return { ok = false, message = "You cannot call the character you are playing." }
	end
	local roster = self.accountRoster(self.accountOf(pPlayer), mine)
	local row = self.findRoster(roster, name)
	if row == nil then
		local message = tostring(name) .. " is not a character on this account."
		self:say(pPlayer, message)
		return { ok = false, message = message }
	end
	local result = self.callCompanion(pPlayer, row.oid)
	if result.ok then
		self:say(pPlayer, row.name .. " is here.")
	else
		self:say(pPlayer, result.message)
	end
	return result
end

function Companions:dismissByName(pPlayer, name)
	local pCompanion = self.findSpawned(pPlayer, name)
	if pCompanion == nil then
		local message = "Call " .. tostring(name) .. " first."
		self:say(pPlayer, message)
		return { ok = false, message = message }
	end
	local dismissed = self.dismiss(pCompanion)
	local message = dismissed and (tostring(name) .. " has been dismissed.") or ("Could not dismiss " .. tostring(name) .. ".")
	self:say(pPlayer, message)
	return { ok = dismissed, message = message }
end

function Companions:runMenuAction(pPlayer, pCompanion, option)
	if option == nil or pCompanion == nil then return end
	local name = "Companion"
	if type(CreatureObject) == "function" then
		local ok, value = pcall(function() return CreatureObject(pCompanion):getFirstName() end)
		if ok and type(value) == "string" and value ~= "" then name = value end
	end
	local action = option.action
	-- The rotation follows the weapon in hand. Re-read it whenever the owner
	-- gives an order, so a companion handed a new weapon uses it at once.
	if action == "follow" or action == "stay" or action == "assist" or action == "passive" then
		self.applySettings(pCompanion, "refresh")
	end
	if action == "follow" or action == "stay" then
		local fn = self.binding("setCompanionMode")
		if fn ~= nil then pcall(fn, pCompanion, action) end
		self:say(pPlayer, action == "follow" and (name .. " is following you.") or (name .. " will stay."))
	elseif action == "dismiss" then
		local dismissed = self.dismiss(pCompanion)
		self:say(pPlayer, dismissed and (name .. " has been dismissed.") or ("Could not dismiss " .. name .. "."))
	elseif action == "assist" or action == "passive" then
		local fn = self.binding("setCompanionStance")
		if fn ~= nil then pcall(fn, pCompanion, action) end
		self:say(pPlayer, action == "assist" and (name .. " will assist you.") or (name .. " is passive."))
	elseif action == "dance" or action == "music" then
		local fn = self.binding("companionPerform")
		if fn ~= nil then pcall(fn, pCompanion, action == "dance" and "dance" or "music", option.performance or "") end
		self:say(pPlayer, action == "dance" and (name .. " will dance.") or (name .. " will play."))
	elseif action == "stop" then
		local fn = self.binding("companionPerform")
		if fn ~= nil then pcall(fn, pCompanion, "stop", "") end
		self:say(pPlayer, name .. " will stop performing.")
	elseif action == "buffowner" then
		local fn = self.binding("companionBuffOwner")
		if fn == nil then return end
		local ok, started, why = pcall(fn, pPlayer, pCompanion)
		if ok and (started == true or started == 1) then
			self:say(pPlayer, name .. " will buff you when you are both out of combat.")
		else
			self:say(pPlayer, ok and type(why) == "string" and why ~= "" and why or (name .. " cannot buff you."))
		end
	elseif action == "equip" then
		self:offerEquipment(pPlayer, pCompanion, name)
	elseif action == "inventory" then
		local fn = self.binding("openCompanionInventory")
		if fn == nil then
			self:say(pPlayer, "Opening a companion's inventory is not available.")
			return
		end
		local ok, opened, why = pcall(fn, pPlayer, pCompanion)
		if not ok or not (opened == true or opened == 1) then
			self:say(pPlayer, ok and type(why) == "string" and why ~= "" and why or ("Could not open " .. name .. "'s inventory."))
		end
	elseif action == "revive" then
		local fn = self.binding("reviveCompanion")
		if fn == nil then
			self:say(pPlayer, "Revive is not available.")
			return
		end
		local ok, result, detail = pcall(fn, pPlayer, pCompanion)
		if ok and (result == true or result == 1) then
			self:say(pPlayer, name .. " stands back up.")
		else
			local why = ok and type(detail) == "string" and detail ~= "" and detail or nil
			self:say(pPlayer, why or ("Could not revive " .. name .. "."))
		end
	end
end

-- "Equip...": a list of the weapons, armour and clothing in the companion's
-- inventory; the owner picks one and the companion equips it.
function Companions:offerEquipment(pPlayer, pCompanion, name)
	local listFn = self.binding("getCompanionEquippable")
	if listFn == nil then return end
	local ok, items = pcall(listFn, pPlayer, pCompanion)
	if not ok or type(items) ~= "table" or #items == 0 then
		self:say(pPlayer, name .. " has nothing to equip. Open " .. name .. "'s inventory and put a weapon or armour in it.")
		return
	end
	if type(SuiListBox) ~= "table" or type(SceneObject) ~= "function" then return end
	local okId, companionId = pcall(function() return SceneObject(pCompanion):getObjectID() end)
	if not okId or companionId == nil then return end
	local sui = SuiListBox.new("Companions", "equipCallback")
	sui.setTitle("Equip " .. name)
	sui.setPrompt("Choose what " .. name .. " should equip.")
	sui.setStoredData("companion", tostring(companionId))
	for _, item in ipairs(items) do
		sui.add(tostring(item.name), tostring(item.oid))
	end
	sui.sendTo(pPlayer)
end

function Companions:equipCallback(pPlayer, pSui, eventIndex, args)
	if pPlayer == nil or eventIndex == 1 or args == nil then return end
	local ok, err = pcall(function()
		local pPageData = LuaSuiBoxPage(pSui):getSuiPageData()
		if pPageData == nil then return end
		local pageData = LuaSuiPageData(pPageData)
		local companionId = tonumber(pageData:getStoredData("companion"))
		local itemId = pageData:getStoredData(tostring(args))
		if companionId == nil or itemId == nil or itemId == "" then return end
		local pCompanion = getSceneObject(companionId)
		if pCompanion == nil then return end
		local name = CreatureObject(pCompanion):getFirstName()
		local fn = self.binding("companionEquip")
		if fn == nil then return end
		local called, equipped, why = pcall(fn, pPlayer, pCompanion, itemId)
		if called and (equipped == true or equipped == 1) then
			self.applySettings(pCompanion, "refresh")
			self:say(pPlayer, name .. " equipped it.")
		else
			self:say(pPlayer, called and type(why) == "string" and why ~= "" and why or ("Could not equip that on " .. name .. "."))
		end
	end)
	if not ok then print("[Companions] equip: " .. tostring(err)) end
end

-- "Character...": the companion's character in SUI lists (#107), because the
-- client's own skills, character sheet, abilities and journal windows only
-- show the player's character. getCompanionSheet (C++) gives the sections;
-- the same sheet is the companion's examine window (#106).

-- "@stat_n:ranged_accuracy" -> "Ranged accuracy". SUI rows localize a bare
-- "@file:id" but not one with text after it, so rows with a value are spelled out.
function Companions.humanize(key)
	if type(key) ~= "string" then return "" end
	local id = key:match("^@[^:]+:(.+)$") or key
	local text = id:gsub("_", " ")
	return (text:gsub("^%l", string.upper))
end

-- The text of one sheet row in a SUI list.
function Companions.sheetRowText(row)
	if type(row) ~= "table" then return "" end
	if row.value == nil or row.value == "" then return tostring(row.key) end
	local key = tostring(row.key)
	if key:sub(1, 1) == "@" then key = Companions.humanize(key) end
	return key .. ": " .. tostring(row.value)
end

-- Professions in the order their first box appears, each with its boxes.
function Companions.sheetProfessions(section)
	local order, boxes = {}, {}
	for _, row in ipairs(section and section.rows or {}) do
		local group = row.group or row.key
		if boxes[group] == nil then
			boxes[group] = {}
			table.insert(order, group)
		end
		table.insert(boxes[group], row.key)
	end
	return order, boxes
end

function Companions.sheetSection(sheet, id)
	for _, section in ipairs(sheet or {}) do
		if section.id == id then return section end
	end
	return nil
end

function Companions:companionSheet(pPlayer, pCompanion)
	local fn = self.binding("getCompanionSheet")
	if fn == nil then return nil, "Not available." end
	local ok, sheet, why = pcall(fn, pPlayer, pCompanion)
	if not ok or type(sheet) ~= "table" then return nil, ok and why or nil end
	return sheet
end

function Companions:characterPage(pPlayer, pCompanion, page)
	if type(SuiListBox) ~= "table" or type(SceneObject) ~= "function" then return end
	local sheet, why = self:companionSheet(pPlayer, pCompanion)
	local okName, name = pcall(function() return CreatureObject(pCompanion):getFirstName() end)
	name = okName and name or "Companion"
	if sheet == nil then
		self:say(pPlayer, type(why) == "string" and why ~= "" and why or ("Could not read " .. name .. "'s character."))
		return
	end
	local okId, companionId = pcall(function() return SceneObject(pCompanion):getObjectID() end)
	if not okId or companionId == nil then return end
	local sui = SuiListBox.new("Companions", "characterCallback")
	sui.setStoredData("companion", tostring(companionId))
	sui.setStoredData("page", page)
	if page == "main" then
		sui.setTitle(name)
		sui.setPrompt("What " .. name .. " is, can do and carries. Choose a section.")
		for _, section in ipairs(sheet) do
			if #(section.rows or {}) > 0 then
				local count = #section.rows
				if section.id == "professions" then
					local professions = Companions.sheetProfessions(section)
					count = #professions
				end
				local label = section.title
				if section.id ~= "overview" then label = label .. " (" .. count .. ")" end
				sui.add(label, "section:" .. section.id)
			end
		end
		if self.binding("openCompanionDatapad") ~= nil then
			sui.add("Open datapad", "datapad")
		end
		sui.setOkButtonText("Open")
		sui.setCancelButtonText("Close")
	elseif page == "section:professions" then
		local section = Companions.sheetSection(sheet, "professions")
		sui.setTitle(name .. ": professions")
		sui.setPrompt("Choose a profession to see " .. name .. "'s skill boxes in it.")
		local professions = Companions.sheetProfessions(section)
		for _, group in ipairs(professions) do
			sui.add(group, "profession:" .. group)
		end
		sui.setOkButtonText("Open")
		sui.setCancelButtonText("Back")
	elseif page:sub(1, 11) == "profession:" then
		local group = page:sub(12)
		local _, boxes = Companions.sheetProfessions(Companions.sheetSection(sheet, "professions"))
		sui.setTitle(name .. ": skill boxes")
		sui.setPrompt(group)
		for _, box in ipairs(boxes[group] or {}) do
			sui.add(box, "")
		end
		sui.setOkButtonText("Back")
		sui.hideCancelButton()
	else
		local section = Companions.sheetSection(sheet, page:sub(9))
		if section == nil then return end
		sui.setTitle(name .. ": " .. section.title:lower())
		sui.setPrompt(section.title)
		for _, row in ipairs(section.rows or {}) do
			sui.add(Companions.sheetRowText(row), "")
		end
		sui.setOkButtonText("Back")
		sui.hideCancelButton()
	end
	sui.sendTo(pPlayer)
end

function Companions:openCharacter(pPlayer, pCompanion)
	self:characterPage(pPlayer, pCompanion, "main")
end

-- Where Back leads from each page.
function Companions.characterParent(page)
	if page == "main" then return nil end
	if type(page) == "string" and page:sub(1, 11) == "profession:" then return "section:professions" end
	return "main"
end

function Companions:characterCallback(pPlayer, pSui, eventIndex, args)
	if pPlayer == nil then return end
	local ok, err = pcall(function()
		local pPageData = LuaSuiBoxPage(pSui):getSuiPageData()
		if pPageData == nil then return end
		local pageData = LuaSuiPageData(pPageData)
		local companionId = tonumber(pageData:getStoredData("companion"))
		local page = pageData:getStoredData("page")
		if companionId == nil or page == nil or page == "" then return end
		local pCompanion = getSceneObject(companionId)
		if pCompanion == nil then return end
		local cancelled = eventIndex == 1
		local choice = nil
		if not cancelled and args ~= nil then choice = pageData:getStoredData(tostring(args)) end
		-- Lists that only show rows: OK is Back.
		if page ~= "main" and page ~= "section:professions" then
			self:characterPage(pPlayer, pCompanion, Companions.characterParent(page))
			return
		end
		if cancelled then
			if page == "section:professions" then self:characterPage(pPlayer, pCompanion, "main") end
			return
		end
		if choice == nil or choice == "" then
			self:characterPage(pPlayer, pCompanion, page)
		elseif choice == "datapad" then
			local fn = self.binding("openCompanionDatapad")
			if fn == nil then return end
			local called, opened, why = pcall(fn, pPlayer, pCompanion)
			if not called or not (opened == true or opened == 1) then
				self:say(pPlayer, called and type(why) == "string" and why ~= "" and why or "Could not open that datapad.")
			end
		else
			self:characterPage(pPlayer, pCompanion, choice)
		end
	end)
	if not ok then print("[Companions] character: " .. tostring(err)) end
end

function Companions:deviceName(pItem)
	if pItem == nil or type(SceneObject) ~= "function" then return nil end
	local ok, name = pcall(function() return SceneObject(pItem):getCustomObjectName() end)
	if not ok or not self.validName(name) then return nil end
	return name
end

function Companions:ownsDevice(pPlayer, pItem)
	if pPlayer == nil or pItem == nil or type(SceneObject) ~= "function" then return false end
	local ok, owned = pcall(function()
		local item = SceneObject(pItem)
		if item.isASubChildOf == nil or not item:isASubChildOf(pPlayer) then return false end
		local path = item:getTemplateObjectPath()
		return path == self.TEMPLATE or path == self.LEGACY_TEMPLATE
	end)
	return ok and owned == true
end

function Companions:isLegacyDevice(pItem)
	if pItem == nil or type(SceneObject) ~= "function" then return false end
	local ok, path = pcall(function() return SceneObject(pItem):getTemplateObjectPath() end)
	return ok and path == self.LEGACY_TEMPLATE
end

function Companions:destroyDevice(pItem)
	pcall(function() SceneObject(pItem):destroyObjectFromWorld(true) end)
	pcall(function() SceneObject(pItem):destroyObjectFromDatabase() end)
end

function Companions:stripDatapad(pPlayer)
	if pPlayer == nil or type(SceneObject) ~= "function" then return end
	local names = {}
	if type(readScreenPlayData) == "function" then
		local ok, previous = pcall(readScreenPlayData, pPlayer, "Companions", "names")
		if ok and type(previous) == "string" then
			for entry in string.gmatch(previous, "[^|,]+") do
				if self.validName(entry) then table.insert(names, entry) end
			end
		end
	end
	for _, entry in ipairs(names) do
		if type(readScreenPlayData) == "function" and type(getSceneObject) == "function" then
			local ok, oid = pcall(readScreenPlayData, pPlayer, "Companions", "oid:" .. entry)
			oid = ok and tonumber(oid) or nil
			if oid ~= nil then
				local found, pItem = pcall(getSceneObject, oid)
				if found and pItem ~= nil and self:ownsDevice(pPlayer, pItem) then
					pcall(function() SceneObject(pItem):destroyObjectFromDatabase() end)
				end
			end
		end
		if type(writeScreenPlayData) == "function" then
			pcall(writeScreenPlayData, pPlayer, "Companions", "oid:" .. entry, "")
		end
	end
	if type(writeScreenPlayData) == "function" then
		pcall(writeScreenPlayData, pPlayer, "Companions", "names", "")
	end
end

function Companions:ensureDevice(pPlayer, pDatapad, name)
	local existing = nil
	if type(readScreenPlayData) == "function" and type(getSceneObject) == "function" then
		local ok, oid = pcall(readScreenPlayData, pPlayer, "Companions", "oid:" .. name)
		oid = ok and tonumber(oid) or nil
		if oid ~= nil then
			local found, item = pcall(getSceneObject, oid)
			if found then existing = item end
		end
	end
	if existing == nil and type(SceneObject) == "function" then
		local ok, size = pcall(function() return SceneObject(pDatapad):getContainerObjectsSize() end)
		size = ok and size or 0
		-- Collect first: destroying a legacy entry below shrinks the datapad, and
		-- indexing past its end aborted the login hooks (#93).
		local items = {}
		for i = 0, size - 1 do
			local found, pItem = pcall(function() return SceneObject(pDatapad):getContainerObject(i) end)
			if found and pItem ~= nil then table.insert(items, pItem) end
		end
		for _, pItem in ipairs(items) do
			local pathOk, path = pcall(function() return SceneObject(pItem):getTemplateObjectPath() end)
			if pathOk and path == self.TEMPLATE and self:deviceName(pItem) == name then
				existing = pItem
				break
			end
			-- An old scroll entry for this companion: replaced below.
			if pathOk and path == self.LEGACY_TEMPLATE and self:deviceName(pItem) == name and self:ownsDevice(pPlayer, pItem) then
				self:destroyDevice(pItem)
			end
		end
	end
	if existing ~= nil and self:isLegacyDevice(existing) then
		if self:ownsDevice(pPlayer, existing) then self:destroyDevice(existing) end
		existing = nil
	end
	if existing == nil or not self:ownsDevice(pPlayer, existing) then
		if type(giveItem) ~= "function" then return end
		local given, item = pcall(giveItem, pDatapad, self.TEMPLATE, -1)
		if not given or item == nil then
			print("[Companions] ERROR datapad refused an entry for " .. name)
			return
		end
		existing = item
	end
	pcall(function()
		SceneObject(existing):setCustomObjectName(name)
		SceneObject(existing):setObjectMenuComponent("CompanionDatapadMenuComponent")
	end)
	if type(writeScreenPlayData) == "function" then
		pcall(function()
			writeScreenPlayData(pPlayer, "Companions", "oid:" .. name, string.format("%.0f", SceneObject(existing):getObjectID()))
		end)
	end
end

function Companions:refreshDatapad(pPlayer)
	if not self.controllerReady() then
		self:stripDatapad(pPlayer)
		return
	end
	if pPlayer == nil or type(CreatureObject) ~= "function" or type(SceneObject) ~= "function" then return end
	local accountId = self.accountOf(pPlayer)
	local okName, mine = pcall(function() return CreatureObject(pPlayer):getFirstName() end)
	if not okName or accountId == nil or not self.validName(mine) then return end
	local okPad, pDatapad = pcall(function() return SceneObject(pPlayer):getSlottedObject("datapad") end)
	if not okPad or pDatapad == nil then
		print("[Companions] ERROR no datapad for " .. mine)
		return
	end
	local roster = self.accountRoster(accountId, mine)
	local wanted = {}
	for _, row in ipairs(roster) do wanted[row.name:lower()] = row.name end
	local previous = ""
	if type(readScreenPlayData) == "function" then
		local ok, value = pcall(readScreenPlayData, pPlayer, "Companions", "names")
		if ok and type(value) == "string" then previous = value end
	end
	for entry in string.gmatch(previous, "[^|,]+") do
		if wanted[entry:lower()] == nil and type(readScreenPlayData) == "function" and type(getSceneObject) == "function" then
			local ok, oid = pcall(readScreenPlayData, pPlayer, "Companions", "oid:" .. entry)
			oid = ok and tonumber(oid) or nil
			if oid ~= nil then
				local found, pItem = pcall(getSceneObject, oid)
				if found and pItem ~= nil and self:ownsDevice(pPlayer, pItem) and self:deviceName(pItem) == entry then
					pcall(function() SceneObject(pItem):destroyObjectFromDatabase() end)
				end
			end
			if type(writeScreenPlayData) == "function" then
				pcall(writeScreenPlayData, pPlayer, "Companions", "oid:" .. entry, "")
			end
		end
	end
	local listed = {}
	for _, row in ipairs(roster) do
		self:ensureDevice(pPlayer, pDatapad, row.name)
		table.insert(listed, row.name)
	end
	if type(writeScreenPlayData) == "function" then
		pcall(writeScreenPlayData, pPlayer, "Companions", "names", table.concat(listed, ","))
	end
end

function Companions:onLogin(pPlayer)
	if pPlayer == nil then return end
	if not self.controllerReady() then
		self:stripDatapad(pPlayer)
		return
	end
	self:refreshDatapad(pPlayer)
end

function Companions.stockTrainerIntro()
	return {
		{ text = "@skill_teacher:opt1_1", link = "msg2_1" },
		{ text = "@skill_teacher:opt1_2", link = "msg2_2" },
	}
end

function Companions.trainerIntroOptions(candidates)
	local options = Companions.stockTrainerIntro()
	if type(candidates) ~= "table" or #candidates == 0 then
		return options
	end
	for _, row in ipairs(candidates) do
		if #options >= Companions.MAX_CONVO_OPTIONS then break end
		if type(row) == "table" and type(row.name) == "string" and row.oid ~= nil then
			table.insert(options, {
				text = "Train " .. row.name,
				link = "companion_skills",
				oid = row.oid,
				name = row.name,
				creature = row.creature,
			})
		end
	end
	return options
end

function Companions.companionSkillOptions(boxes)
	local options = {}
	for _, name in ipairs(boxes or {}) do
		if #options >= Companions.MAX_CONVO_OPTIONS - 2 then break end
		table.insert(options, { text = "@skl_n:" .. name, link = "companion_learn", skill = name })
	end
	table.insert(options, { text = "@skill_teacher:back", link = "intro" })
	table.insert(options, { text = "End conversation", link = "companion_end" })
	return options
end

function Companions.companionCanTrain(pPlayer, pNpc, pCompanion)
	if pCompanion == nil or pPlayer == nil or pNpc == nil then return false end
	if Companions.sameObject(pCompanion, pPlayer) then return false end
	if type(CreatureObject) ~= "function" or type(SceneObject) ~= "function" then return false end
	local ok, allowed = pcall(function()
		local creature = CreatureObject(pCompanion)
		if creature.isGroupedWith == nil or not creature:isGroupedWith(pPlayer) then return false end
		local object = SceneObject(pCompanion)
		if object.isInRangeWithObject == nil or not object:isInRangeWithObject(pNpc, Companions.TRAIN_RANGE) then
			return false
		end
		local stateFn = Companions.binding("getCompanionState")
		if stateFn ~= nil then
			local stateOk, state = pcall(stateFn, pCompanion)
			if stateOk and type(state) == "table" and state.dead == true then return false end
		end
		return true
	end)
	return ok and allowed == true
end

function Companions.eligibleCompanions(pPlayer, pNpc)
	local fn = Companions.binding("getCompanions")
	if fn == nil or pPlayer == nil or pNpc == nil then return {} end
	local ok, list = pcall(fn, pPlayer)
	if not ok or type(list) ~= "table" then return {} end
	local rows = {}
	for _, pCompanion in ipairs(list) do
		if Companions.companionCanTrain(pPlayer, pNpc, pCompanion) and type(CreatureObject) == "function" and type(SceneObject) == "function" then
			local named, name = pcall(function() return CreatureObject(pCompanion):getFirstName() end)
			local idOk, oid = pcall(function() return SceneObject(pCompanion):getObjectID() end)
			if named and idOk and Companions.validName(name) and type(oid) == "number" and oid > 0 then
				table.insert(rows, { name = name, oid = oid, creature = pCompanion })
			end
		end
	end
	table.sort(rows, function(a, b)
		if a.oid == b.oid then return a.name < b.name end
		return a.oid < b.oid
	end)
	return rows
end

function Companions.trainingCost(money, persuasion)
	money = tonumber(money) or 0
	persuasion = tonumber(persuasion) or 0
	if persuasion > 0 then
		money = money - ((money * persuasion) / 100)
	end
	if money < 0 then money = 0 end
	return math.floor(money)
end

-- The client's text for "@file:key", or fallback when the server has none.
function Companions.stringLabel(stf, fallback)
	if type(getStringId) == "function" then
		local ok, label = pcall(getStringId, stf)
		if ok and type(label) == "string" and label ~= "" then return label end
	end
	return fallback
end

function Companions.skillLabel(name)
	if type(name) ~= "string" or name == "" then return "that skill" end
	return Companions.stringLabel("@skl_n:" .. name, name)
end

function Companions.trainingFacts(pPlayer, pCompanion, skillName)
	local facts = {
		skill = skillName,
		skillLabel = Companions.skillLabel(skillName),
		name = "That character",
		hasSkill = false,
		missing = {},
		xpHave = 0,
		xpNeed = 0,
		xpType = "experience",
		pointsOk = true,
		pointsNeed = 0,
		credits = nil,
		cost = 0,
		unknown = false,
		skipCredits = pPlayer == nil,
	}
	if pCompanion ~= nil and type(CreatureObject) == "function" then
		local ok, name = pcall(function() return CreatureObject(pCompanion):getFirstName() end)
		if ok and type(name) == "string" and name ~= "" then facts.name = name end
		local known, has = pcall(function() return CreatureObject(pCompanion):hasSkill(skillName) end)
		facts.hasSkill = known and has == true
	end
	if type(skillName) ~= "string" or skillName == "" or type(LuaSkillManager) ~= "function" then
		facts.unknown = true
		return facts
	end
	local manager = LuaSkillManager()
	local got, pSkill = pcall(function() return manager:getSkill(skillName) end)
	if not got or pSkill == nil then
		facts.unknown = true
		return facts
	end
	local skill = pSkill
	if type(LuaSkill) == "function" then
		local wrapped, object = pcall(LuaSkill, pSkill)
		if wrapped and object ~= nil then skill = object end
	end
	local money, points, xpCost, xpType = 0, 0, 0, ""
	if skill.getMoneyRequired ~= nil then
		local ok, value = pcall(function() return skill:getMoneyRequired() end)
		if ok then money = tonumber(value) or 0 end
	end
	if skill.getSkillPointsRequired ~= nil then
		local ok, value = pcall(function() return skill:getSkillPointsRequired() end)
		if ok then points = tonumber(value) or 0 end
	end
	if skill.getXpCost ~= nil then
		local ok, value = pcall(function() return skill:getXpCost() end)
		if ok then xpCost = tonumber(value) or 0 end
	end
	if skill.getXpType ~= nil then
		local ok, value = pcall(function() return skill:getXpType() end)
		if ok and type(value) == "string" then xpType = value end
	end
	facts.pointsNeed = points
	facts.xpNeed = xpCost
	if xpType ~= "" then
		facts.xpType = xpType
		facts.xpLabel = Companions.stringLabel("@exp_n:" .. xpType, xpType)
	end
	if skill.getSkillsRequired ~= nil and pCompanion ~= nil and type(CreatureObject) == "function" then
		local ok, required = pcall(function() return skill:getSkillsRequired() end)
		if ok and type(required) == "table" then
			for _, req in ipairs(required) do
				local hasOk, has = pcall(function() return CreatureObject(pCompanion):hasSkill(req) end)
				if not (hasOk and has == true) then
					table.insert(facts.missing, Companions.skillLabel(req))
				end
			end
		end
	end
	if pCompanion ~= nil and type(CreatureObject) == "function" and type(PlayerObject) == "function" and xpCost > 0 then
		local ok, xp = pcall(function()
			local ghost = CreatureObject(pCompanion):getPlayerObject()
			if ghost == nil then return 0 end
			return PlayerObject(ghost):getExperience(xpType)
		end)
		if ok then facts.xpHave = tonumber(xp) or 0 end
	end
	if pCompanion ~= nil and not facts.hasSkill and #facts.missing == 0 and facts.xpHave >= facts.xpNeed then
		local ok, can = pcall(function() return manager:canLearnSkill(pCompanion, skillName, true) end)
		if ok and can ~= true then facts.pointsOk = false end
	end
	local persuasion = 0
	if pPlayer ~= nil and type(CreatureObject) == "function" then
		local ok, value = pcall(function() return CreatureObject(pPlayer):getSkillMod("force_persuade") end)
		if ok then persuasion = tonumber(value) or 0 end
		local cashOk, cash = pcall(function() return CreatureObject(pPlayer):getCashCredits() end)
		local bankOk, bank = pcall(function() return CreatureObject(pPlayer):getBankCredits() end)
		facts.credits = (cashOk and tonumber(cash) or 0) + (bankOk and tonumber(bank) or 0)
	end
	facts.cost = Companions.trainingCost(money, persuasion)
	return facts
end

function Companions.trainRefusal(facts)
	facts = facts or {}
	local who = facts.name or "That character"
	local skill = facts.skillLabel or facts.skill or "that skill"
	if facts.unknown then return "That skill is not available." end
	if facts.hasSkill then return who .. " already knows " .. skill .. "." end
	if type(facts.missing) == "table" and #facts.missing > 0 then
		return who .. " needs " .. table.concat(facts.missing, ", ") .. " before learning " .. skill .. "."
	end
	local xpNeed = tonumber(facts.xpNeed) or 0
	local xpHave = tonumber(facts.xpHave) or 0
	if xpNeed > 0 and xpHave < xpNeed then
		local kind = facts.xpLabel or facts.xpType
		if kind == nil or kind == "experience" then
			return who .. " has " .. tostring(xpHave) .. " experience and needs " .. tostring(xpNeed) .. " to learn " .. skill .. "."
		end
		return who .. " has " .. tostring(xpHave) .. " " .. tostring(kind) .. " experience and needs " .. tostring(xpNeed) .. " to learn " .. skill .. "."
	end
	if facts.pointsOk == false then
		local need = tonumber(facts.pointsNeed) or 0
		if need <= 0 then return who .. " cannot train that skill." end
		return who .. " needs " .. tostring(need) .. " skill points to learn " .. skill .. "."
	end
	if not facts.skipCredits then
		local credits = tonumber(facts.credits)
		local cost = tonumber(facts.cost)
		if credits ~= nil and cost ~= nil and credits < cost then
			return "Training costs " .. tostring(cost) .. " credits."
		end
	end
	return nil
end

function Companions.companionBoxes(pCompanion, trainerType)
	local skills = {}
	if type(trainerSkills) == "table" and type(trainerType) == "string" then
		skills = trainerSkills[trainerType] or {}
	end
	local list = {}
	if pCompanion == nil or type(LuaSkillManager) ~= "function" then return list end
	local manager = LuaSkillManager()
	for _, name in ipairs(skills) do
		if #list >= Companions.MAX_CONVO_OPTIONS - 2 then break end
		local ok, can = pcall(function() return manager:canLearnSkill(pCompanion, name, false) end)
		if ok and can == true then table.insert(list, name) end
	end
	return list
end

function Companions.nothingToTrain(pCompanion, trainerType)
	local name = "That character"
	if pCompanion ~= nil and type(CreatureObject) == "function" then
		local ok, value = pcall(function() return CreatureObject(pCompanion):getFirstName() end)
		if ok and type(value) == "string" and value ~= "" then name = value end
	end
	local skills = type(trainerSkills) == "table" and trainerSkills[trainerType] or nil
	if type(skills) ~= "table" then
		return name .. " cannot learn a box from this trainer."
	end
	-- The nearest box explains it best: one whose prerequisites are already
	-- known and that only lacks experience, points or credits. A box missing
	-- prerequisites (often the master box, listed first) is the fallback.
	local saw = false
	local fallback = nil
	for _, skillName in ipairs(skills) do
		saw = true
		local known = false
		if pCompanion ~= nil and type(CreatureObject) == "function" then
			local ok, has = pcall(function() return CreatureObject(pCompanion):hasSkill(skillName) end)
			known = ok and has == true
		end
		if not known then
			local facts = Companions.trainingFacts(nil, pCompanion, skillName)
			local reason = Companions.trainRefusal(facts)
			if reason ~= nil then
				if type(facts.missing) ~= "table" or #facts.missing == 0 then return reason end
				fallback = fallback or reason
			end
		end
	end
	if fallback ~= nil then return fallback end
	if not saw then return name .. " cannot learn a box from this trainer." end
	return name .. " has learned everything this trainer teaches."
end

function Companions.takeCredits(pPlayer, amount)
	amount = math.floor(tonumber(amount) or 0)
	if amount <= 0 or pPlayer == nil or type(CreatureObject) ~= "function" then return 0 end
	local creature = CreatureObject(pPlayer)
	local cash = tonumber(creature:getCashCredits()) or 0
	if amount <= cash then
		creature:subtractCashCredits(amount)
	else
		if cash > 0 then creature:subtractCashCredits(cash) end
		creature:subtractBankCredits(amount - cash)
	end
	return amount
end

function Companions.performTraining(pPlayer, pNpc, pCompanion, skillName)
	if not Companions.companionCanTrain(pPlayer, pNpc, pCompanion) then
		return { ok = false, message = "That companion has to be in your group and next to the trainer.", charged = 0 }
	end
	local facts = Companions.trainingFacts(pPlayer, pCompanion, skillName)
	local reason = Companions.trainRefusal(facts)
	if reason ~= nil then
		return { ok = false, message = reason, charged = 0 }
	end
	if type(LuaSkillManager) ~= "function" then
		return { ok = false, message = "Could not train " .. facts.skillLabel .. ".", charged = 0 }
	end
	local manager = LuaSkillManager()
	local ok, awarded = pcall(function() return manager:awardSkill(pCompanion, skillName) end)
	if not ok or awarded ~= true then
		return { ok = false, message = "Could not train " .. facts.skillLabel .. ".", charged = 0 }
	end
	local charged = Companions.takeCredits(pPlayer, facts.cost)
	Companions.applySettings(pCompanion, "train")
	return { ok = true, message = facts.name .. " learned " .. facts.skillLabel .. ".", charged = charged }
end

function Companions.isCompanionTrainerScreen(screenID)
	return screenID == "companion_skills"
		or screenID == "companion_again"
		or screenID == "companion_learn"
		or screenID == "companion_confirm"
		or screenID == "companion_cancel"
		or screenID == "companion_end"
end

function Companions.trainerMemoryKey(playerID, field)
	return tostring(playerID) .. ":trainerCompanion" .. (field or "")
end

function Companions.cloneConversation(pConvScreen)
	local screen = LuaConversationScreen(pConvScreen)
	local cloned = screen:cloneScreen()
	return cloned, LuaConversationScreen(cloned)
end

function Companions.fillSkillScreen(conv, cloned, pPlayer, pNpc, pCompanion, trainerType)
	if pCompanion == nil or not Companions.companionCanTrain(pPlayer, pNpc, pCompanion) then
		conv:setCustomDialogText("That companion has to be in your group and next to the trainer.")
		conv:addOption("End conversation", "companion_end")
		return cloned
	end
	local name = "That character"
	local ok, value = pcall(function() return CreatureObject(pCompanion):getFirstName() end)
	if ok and type(value) == "string" and value ~= "" then name = value end
	local boxes = Companions.companionBoxes(pCompanion, trainerType)
	if #boxes == 0 then
		conv:setCustomDialogText(Companions.nothingToTrain(pCompanion, trainerType))
		conv:addOption("End conversation", "companion_end")
		return cloned
	end
	conv:setCustomDialogText("These are the boxes " .. name .. " can learn now.")
	for _, option in ipairs(Companions.companionSkillOptions(boxes)) do
		conv:addOption(option.text, option.link)
	end
	return cloned
end

function Companions.rememberCompanion(playerID, oid)
	if type(writeData) ~= "function" then return end
	writeData(Companions.trainerMemoryKey(playerID, ""), oid)
	if type(deleteData) == "function" then
		deleteData(Companions.trainerMemoryKey(playerID, "Skill"))
	end
end

function Companions.storedCompanion(playerID)
	if type(readData) ~= "function" or type(getSceneObject) ~= "function" then return nil end
	local oid = readData(Companions.trainerMemoryKey(playerID, ""))
	if type(oid) ~= "number" or oid < 1 then return nil end
	return getSceneObject(oid)
end

function Companions.onTrainerScreen(pConvTemplate, pPlayer, pNpc, selectedOption, pConvScreen, trainerType, playerID)
	local screenID = LuaConversationScreen(pConvScreen):getScreenID()
	local cloned, conv = Companions.cloneConversation(pConvScreen)
	local function finish(text, stop)
		conv:setCustomDialogText(text)
		if stop and conv.setStopConversation ~= nil then conv:setStopConversation(true) end
		return cloned
	end
	local function tell(text)
		if pPlayer ~= nil and type(CreatureObject) == "function" then
			pcall(function() CreatureObject(pPlayer):sendSystemMessage(text) end)
		end
	end

	if screenID == "companion_end" then
		if type(deleteData) == "function" then
			deleteData(Companions.trainerMemoryKey(playerID, ""))
			deleteData(Companions.trainerMemoryKey(playerID, "Skill"))
		end
		return finish("Very well.", true)
	end

	if screenID == "companion_skills" then
		local options = Companions.trainerIntroOptions(Companions.eligibleCompanions(pPlayer, pNpc))
		local index = math.floor((tonumber(selectedOption) or 0) + 1)
		local picked = options[index]
		if picked == nil or picked.oid == nil then
			return finish("That companion is not here.", true)
		end
		Companions.rememberCompanion(playerID, picked.oid)
		local pCompanion = picked.creature
		if pCompanion == nil and type(getSceneObject) == "function" then
			pCompanion = getSceneObject(picked.oid)
		end
		return Companions.fillSkillScreen(conv, cloned, pPlayer, pNpc, pCompanion, trainerType)
	end

	local pCompanion = Companions.storedCompanion(playerID)
	if screenID == "companion_again" or screenID == "companion_cancel" then
		if screenID == "companion_cancel" then
			conv:setCustomDialogText("Alright.")
			conv:addOption("Train another box", "companion_again")
			conv:addOption("End conversation", "companion_end")
			return cloned
		end
		return Companions.fillSkillScreen(conv, cloned, pPlayer, pNpc, pCompanion, trainerType)
	end

	if pCompanion == nil then
		return finish("That companion is not here.", true)
	end

	if screenID == "companion_learn" then
		local boxes = Companions.companionBoxes(pCompanion, trainerType)
		local skillNum = math.floor((tonumber(selectedOption) or 0) + 1)
		local skillName = boxes[skillNum]
		if skillName == nil then
			return finish("That skill is not available.", true)
		end
		if type(writeData) == "function" then
			writeData(Companions.trainerMemoryKey(playerID, "Skill"), skillNum)
		end
		local facts = Companions.trainingFacts(pPlayer, pCompanion, skillName)
		local reason = Companions.trainRefusal(facts)
		if reason ~= nil then
			tell(reason)
			conv:setCustomDialogText(reason)
			conv:addOption("Train another box", "companion_again")
			conv:addOption("End conversation", "companion_end")
			return cloned
		end
		conv:setCustomDialogText("Train " .. facts.name .. " in " .. facts.skillLabel .. " for " .. tostring(facts.cost) .. " credits? The experience and skill points come from " .. facts.name .. ".")
		conv:addOption("@skill_teacher:yes", "companion_confirm")
		conv:addOption("@skill_teacher:no", "companion_cancel")
		return cloned
	end

	if screenID == "companion_confirm" then
		local skillNum = 0
		if type(readData) == "function" then
			skillNum = tonumber(readData(Companions.trainerMemoryKey(playerID, "Skill"))) or 0
		end
		local boxes = Companions.companionBoxes(pCompanion, trainerType)
		local skillName = boxes[math.floor(skillNum)]
		if skillName == nil then
			return finish("That skill is not available.", true)
		end
		local result = Companions.performTraining(pPlayer, pNpc, pCompanion, skillName)
		tell(result.message)
		conv:setCustomDialogText(result.message)
		if result.ok then
			conv:addOption("Train another box", "companion_again")
		end
		conv:addOption("End conversation", "companion_end")
		if type(deleteData) == "function" then
			deleteData(Companions.trainerMemoryKey(playerID, "Skill"))
		end
		return cloned
	end

	return finish("That companion is not here.", true)
end

CompanionDatapadMenuComponent = {}

function CompanionDatapadMenuComponent:fillObjectMenuResponse(pSceneObject, pMenuResponse, pPlayer)
	local ok, err = pcall(function()
		if not Companions.controllerReady() then return end
		if not Companions:ownsDevice(pPlayer, pSceneObject) then return end
		local name = Companions:deviceName(pSceneObject)
		if name == nil or type(CreatureObject) ~= "function" or type(LuaObjectMenuResponse) ~= "function" then return end
		local mineOk, mine = pcall(function() return CreatureObject(pPlayer):getFirstName() end)
		local roster = Companions.accountRoster(Companions.accountOf(pPlayer), mineOk and mine or nil)
		if Companions.findRoster(roster, name) == nil then return end
		local menu = LuaObjectMenuResponse(pMenuResponse)
		local spawned = Companions.findSpawned(pPlayer, name) ~= nil
		for _, option in ipairs(Companions.datapadEntries(spawned)) do
			menu:addRadialMenuItem(option.id, 3, option.label)
		end
	end)
	if not ok then print("[Companions] menu: " .. tostring(err)) end
end

function CompanionDatapadMenuComponent:handleObjectMenuSelect(pSceneObject, pPlayer, selectedID)
	local ok, err = pcall(function()
		if not Companions.controllerReady() then return end
		if not Companions:ownsDevice(pPlayer, pSceneObject) then return end
		local name = Companions:deviceName(pSceneObject)
		if name == nil then return end
		for _, option in ipairs(Companions.datapadEntries()) do
			if option.id == selectedID then
				if option.action == "call" then
					Companions:callByName(pPlayer, name)
				elseif option.action == "dismiss" then
					Companions:dismissByName(pPlayer, name)
				elseif option.action == "character" then
					local pCompanion = Companions.findSpawned(pPlayer, name)
					if pCompanion == nil then
						Companions:say(pPlayer, "Call " .. name .. " first.")
					else
						Companions:openCharacter(pPlayer, pCompanion)
					end
				end
				return
			end
		end
	end)
	if not ok then print("[Companions] menu: " .. tostring(err)) end
	return 0
end

CompanionPlayerMenu = {}

function CompanionPlayerMenu.rowsFor(pSceneObject, pPlayer)
	if pSceneObject == nil or pPlayer == nil or pSceneObject == pPlayer then return nil, nil end
	local ownerFn = Companions.binding("getCompanionOwner")
	if ownerFn == nil or type(CreatureObject) ~= "function" then return nil, nil end
	local owned, owner = pcall(ownerFn, pSceneObject)
	if not owned or not Companions.sameObject(owner, pPlayer) then return nil, nil end
	local dead = false
	local stateFn = Companions.binding("getCompanionState")
	if stateFn ~= nil then
		local ok, state = pcall(stateFn, pSceneObject)
		if ok and type(state) == "table" and state.dead == true then dead = true end
	end
	local profile, performance, extras = "idle", {}, {}
	if not dead then
		local inspection = Companions.inspect(pSceneObject)
		if inspection ~= nil then
			profile = inspection.profile
			performance = { dance = inspection.dance, music = inspection.music }
			extras = { canBuffOwner = inspection.canBuffOwner }
		end
	end
	local nameOk, name = pcall(function() return CreatureObject(pSceneObject):getFirstName() end)
	if not nameOk or not Companions.validName(name) then return nil, nil end
	local rows = Companions.playerMenu(profile, performance, dead, extras)
	if rows == nil or #rows == 0 then return nil, nil end
	return name, rows
end

function CompanionPlayerMenu:fillObjectMenuResponse(pSceneObject, pMenuResponse, pPlayer)
	local ok, err = pcall(function()
		local _, rows = CompanionPlayerMenu.rowsFor(pSceneObject, pPlayer)
		if rows == nil or type(LuaObjectMenuResponse) ~= "function" then return end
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
		local _, rows = CompanionPlayerMenu.rowsFor(pSceneObject, pPlayer)
		if rows == nil then return end
		for _, option in ipairs(rows) do
			if option.id == selectedID then
				Companions:runMenuAction(pPlayer, pSceneObject, option)
				return
			end
		end
	end)
	if not ok then print("[Companions] player menu: " .. tostring(err)) end
	return 0
end

function Companions.installHooks()
	if PlayerTriggers == nil or PlayerTriggers._companionsWrapped then return end
	local previousIn = PlayerTriggers.playerLoggedIn
	function PlayerTriggers:playerLoggedIn(pPlayer)
		if previousIn ~= nil then previousIn(self, pPlayer) end
		local ok, err = pcall(function() Companions:onLogin(pPlayer) end)
		if not ok then print("[Companions] login hook: " .. tostring(err)) end
	end
	PlayerTriggers._companionsWrapped = true
end

function Companions:start()
	self.installHooks()
end

if registerScreenPlay ~= nil then
	registerScreenPlay("Companions", true)
end
if PlayerTriggers ~= nil then
	Companions.installHooks()
end

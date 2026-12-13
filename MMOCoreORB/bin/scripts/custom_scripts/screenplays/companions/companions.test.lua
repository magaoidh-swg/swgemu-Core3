-- Run with: lua companions.test.lua
-- Stubs the server globals companions.lua touches at load.

local failed = 0

local function eq(actual, expected, label)
	if actual ~= expected then
		failed = failed + 1
		io.stderr:write("FAIL " .. label .. "\n  actual: " .. tostring(actual) .. "\n  expected: " .. tostring(expected) .. "\n")
	end
end

local function truthy(value, label)
	if not value then
		failed = failed + 1
		io.stderr:write("FAIL " .. label .. "\n")
	end
end

PlayerTriggers = {
	playerLoggedIn = function() end,
	playerLoggedOut = function() end,
}
function registerScreenPlay() end

local dir = arg[0]:match("^(.*)[/\\]") or "."
dofile(dir .. "/companions.lua")

eq(Companions.validName("Dele"), true, "Dele is a name")
eq(Companions.validName("O'Brien"), true, "apostrophe")
eq(Companions.validName(""), false, "empty")
eq(Companions.controllerReady(), false, "bindings absent at load")
eq(#Companions.datapadEntries(), 0, "no datapad entries without the controller")
eq(#Companions.playerMenu("combat", {}, false), 0, "no combat radial without bindings")
eq(#Companions.playerMenu("combat", {}, true), 0, "no revive radial without bindings")

local configured = {}
setCompanionRotation = function() table.insert(configured, "rotation") end
setCompanionHeals = function() table.insert(configured, "heals") end
setCompanionStance = function() table.insert(configured, "stance") end
setCompanionMode = function() table.insert(configured, "mode") end
Companions:onLogin("someone")
eq(#configured, 0, "login does not configure a companion")
setCompanionRotation, setCompanionHeals, setCompanionStance, setCompanionMode = nil, nil, nil, nil

local function grant(set)
	return function(name) return set[name] == true end
end

local function all()
	return true
end

local none = grant({})
local PISTOL = "object/weapon/ranged/pistol/pistol_cdef.iff"
local KATANA = "object/weapon/melee/sword/sword_01.iff"
local SLITHERHORN = "object/tangible/instrument/slitherhorn.iff"

-- The profile follows the item in hand, not the skill boxes.
eq(Companions.chooseProfile(PISTOL, none), "combat", "a held pistol is combat")
eq(Companions.chooseProfile(KATANA, grant({ healdamage = true })), "combat", "a held weapon wins over heals")
eq(Companions.chooseProfile(SLITHERHORN, all), "entertainer", "a held instrument is entertainer")
eq(Companions.chooseProfile("object/tangible/survey_tool/survey_tool_mineral.iff", none), "idle", "a held tool is not a weapon")
eq(Companions.chooseProfile("", none), "idle", "empty hands and nothing to do is idle")
eq(Companions.chooseProfile("", grant({ unarmedhit1 = true, ["startDance+basic"] = true })), "combat", "bare-handed Teras Kasi fights")
eq(Companions.chooseProfile("", grant({ forcelightningsingle1 = true })), "combat", "a Jedi with no saber fights with the Force")
eq(Companions.chooseProfile("", grant({ ["startDance+basic"] = true, healdamage = true })), "entertainer", "empty-handed dancer")
eq(Companions.chooseProfile("", grant({ healdamage = true })), "support", "empty-handed medic is support")
eq(Companions.chooseProfile(nil, nil), "idle", "nothing known is idle")

-- Every listed command is a real command name and appears once per line.
for key, list in pairs(Companions.ROTATIONS) do
	local once = {}
	for _, name in ipairs(list) do
		truthy(once[name] == nil, key .. " lists " .. name .. " once")
		once[name] = true
	end
end
for _, key in ipairs({ "saber1", "saber2", "saberpole", "unarmed", "onehand", "twohand", "polearm", "pistol", "carbine", "rifle", "heavy_acid", "heavy_lightning", "heavy_flame" }) do
	truthy(#Companions.ROTATIONS[key] > 0, key .. " has specials")
end

local saber = Companions.buildRotation("saber1", all)
eq(#saber, 6, "saber rotation is six")
eq(saber[1].name, "saber1hhit2", "best saber special by damage per time first")
eq(saber[6].name, "forcelightningsingle2", "a Jedi keeps the last slot for a Force attack")
local seen = {}
for _, step in ipairs(saber) do
	truthy(seen[step.name] == nil, "saber command once " .. step.name)
	seen[step.name] = true
end
local partial = Companions.buildRotation("saber1", grant({ saber1hhit3 = true, saber1hhit1 = true }))
eq(#partial, 2, "only granted saber commands")
eq(partial[1].name, "saber1hhit3", "granted commands in priority order")

-- Low tiers count: a novice gets its novice specials, not an empty list.
local novice = Companions.buildRotation("onehand", grant({ melee1hhit1 = true, melee1hlunge1 = true, melee1hbodyhit1 = true }))
eq(#novice, 3, "novice fencer uses all three novice specials")
eq(novice[1].name, "melee1hhit1", "novice best first")

-- Marksman shots work with any ranged weapon.
local marksman = Companions.buildRotation("rifle", grant({ overchargeshot1 = true, pointblanksingle1 = true }))
eq(marksman[1].name, "overchargeshot1", "marksman shot on a rifle")
eq(#marksman, 2, "marksman rifle rotation")
eq(#Companions.buildRotation("rifle", grant({ snipershot = true })), 0, "snipershot is not used")

-- A Jedi with no saber specials fills the list with Force attacks.
local forceOnly = Companions.buildRotation("unarmed", grant({ forcelightningsingle1 = true, mindblast1 = true }))
eq(#forceOnly, 2, "force attacks fill an empty rotation")
eq(forceOnly[1].name, "forcelightningsingle1", "best force attack first")

-- Heavy weapons without specials leave the plain attack to the controller.
local rocket = Companions.buildRotation("heavy_rocket", grant({ attack = true }))
eq(#rocket, 1, "rocket launcher falls back to the plain attack")
eq(rocket[1].name, "attack", "rocket launcher attack")
eq(#Companions.buildRotation("heavy_rocket", none), 0, "nothing known is an empty rotation")
eq(Companions.weaponClass(0x100, ""), "pistol", "pistol bit")
eq(Companions.weaponClass(0x2, "object/weapon/ranged/heavy/heavy_acid_beam.iff"), "heavy_acid", "acid beam path")
eq(Companions.fightingRange("rifle", nil), 50, "rifle fallback")
eq(Companions.fightingRange("pistol", 15.2), 15, "range rounds to metres")

local dance, music = Companions.choosePerformance(grant({
	["startDance+basic"] = true,
	["startMusic+starwars1"] = true,
}))
eq(dance, "basic", "first granted dance")
eq(music, "starwars1", "first granted song")

local function labels(rows)
	local text = {}
	local ids = {}
	for _, row in ipairs(rows) do
		table.insert(text, row.label)
		truthy(row.id >= 69 and row.id <= 77, "child id " .. tostring(row.id))
		truthy(ids[row.id] == nil, "menu id once " .. tostring(row.id))
		ids[row.id] = true
	end
	truthy(#rows <= 9, "at most nine children")
	return table.concat(text, "|")
end

setCompanionMode = function() end
setCompanionStance = function() end
dismissCompanion = function() end
companionPerform = function() end
reviveCompanion = function() end
eq(labels(Companions.playerMenu("combat", { dance = "basic", music = "starwars1" }, false)), "Follow|Stay|Dismiss|Assist|Passive", "combat radial")
eq(labels(Companions.playerMenu("entertainer", { dance = "basic", music = "starwars1" }, false)), "Follow|Stay|Dismiss|Dance|Play music|Stop performing", "entertainer radial")
eq(labels(Companions.playerMenu("entertainer", { dance = "basic" }, false)), "Follow|Stay|Dismiss|Dance|Stop performing", "dance without music")
eq(labels(Companions.playerMenu("support", {}, false)), "Follow|Stay|Dismiss", "support radial")
eq(labels(Companions.playerMenu("idle", {}, false)), "Follow|Stay|Dismiss", "idle radial")
openCompanionInventory = function() return true end
eq(labels(Companions.playerMenu("combat", {}, false)), "Follow|Stay|Dismiss|Assist|Passive|Open inventory", "inventory entry once the binding exists")
eq(labels(Companions.playerMenu("entertainer", { dance = "basic", music = "starwars1" }, false)), "Follow|Stay|Dismiss|Dance|Play music|Stop performing|Open inventory", "entertainer radial fits with the inventory entry")
eq(labels(Companions.playerMenu("combat", {}, true)), "Revive|Dismiss", "no inventory entry while dead")
openCompanionInventory = nil
eq(labels(Companions.playerMenu("combat", {}, true)), "Revive|Dismiss", "dead radial is revive and dismiss")
eq(Companions.playerMenu("combat", {}, true)[1].action, "revive", "revive action")
local deadIds = {}
for _, row in ipairs(Companions.playerMenu("entertainer", { dance = "basic" }, true)) do
	deadIds[row.label] = true
end
eq(deadIds["Follow"], nil, "dead radial hides follow")
eq(deadIds["Dance"], nil, "dead radial hides dance")
eq(deadIds["Assist"], nil, "dead radial hides assist")
eq(Companions.PLAYER_ROOT, 68, "companion root id")

local entries = Companions.datapadEntries()
eq(#entries, 0, "datapad still hidden until spawn and the account list both exist")
getAccountCharacters = function() return {} end
entries = Companions.datapadEntries()
eq(#entries, 0, "account list alone does not show the datapad")
spawnCompanion = function() end
entries = Companions.datapadEntries()
eq(#entries, 2, "call and dismiss once the controller is present")
eq(entries[1].label, "Call", "datapad call")
eq(entries[1].id, 44, "call radial id")
eq(entries[2].label, "Dismiss", "datapad dismiss")
eq(entries[2].id, 59, "dismiss radial id")
local datapadLabels = entries[1].label .. "|" .. entries[2].label
local awayEntries = Companions.datapadEntries(false)
eq(#awayEntries, 1, "an away companion has one datapad option")
eq(awayEntries[1].label, "Call", "away: call")
local outEntries = Companions.datapadEntries(true)
eq(#outEntries, 1, "a companion that is out has one datapad option")
eq(outEntries[1].label, "Dismiss", "out: dismiss")
eq(outEntries[1].id, 59, "dismiss keeps its radial id")
eq(datapadLabels:find("Set home", 1, true), nil, "set home is gone")
eq(datapadLabels:find("Follow", 1, true), nil, "follow is not on the datapad")

local said = {}
function CreatureObject(p)
	if p == "owner" or p == "player" then
		return {
			getFirstName = function() return "Dele" end,
			sendSystemMessage = function(_, text) table.insert(said, text) end,
			getPlayerObject = function() return "ghost" end,
			getSkillMod = function() return 0 end,
			getCashCredits = function() return 500 end,
			getBankCredits = function() return 25 end,
			subtractCashCredits = function(_, amount) said.cash = amount end,
			subtractBankCredits = function(_, amount) said.bank = amount end,
			hasSkill = function() return false end,
		}
	end
	return {
		getFirstName = function() return "Tolo" end,
		hasSkill = function(_, name) return name == "combat_brawler_novice" end,
		getPlayerObject = function() return "ghost" end,
		getWeaponType = function() return 0x100 end,
		getSlottedObject = function(_, slot) return slot == "hold_r" and "pistol" or nil end,
		sendSystemMessage = function() end,
		isGroupedWith = function(_, other) return other == "player" or other == "owner" end,
		getSkillMod = function() return 0 end,
	}
end
function PlayerObject()
	return {
		getAccountID = function() return 3 end,
		getExperience = function(_, kind) return kind == "combat_melee_basic" and 10 or 0 end,
		hasAbility = function(_, name)
			return name == "fastblast" or name == "bodyshot1" or name == "healdamage" or name == "healhealthself2"
		end,
	}
end

-- Tolo holds a pistol in the right hand.
function SceneObject(p)
	return {
		getObjectID = function() return p == "comp" and 11 or nil end,
		getTemplateObjectPath = function() return p == "pistol" and PISTOL or "" end,
	}
end

getAccountCharacters = function(id)
	eq(id, 3, "account id passed to getAccountCharacters")
	return {
		{ oid = 10, firstName = "Dele" },
		{ oid = 11, firstName = "Tolo" },
		{ oid = 12, firstName = "not a name!" },
	}
end

local handed = {}
setCompanionRotation = function(_, commands, range)
	handed.commands = commands
	handed.range = range
end
setCompanionHeals = function(_, list, threshold)
	handed.heals = list
	handed.threshold = threshold
end
setCompanionStance = function(_, stance)
	handed.stance = stance
end
setCompanionMode = function()
	handed.mode = true
end
spawnCompanion = function(_, oid)
	if oid == 11 then return nil, "already in the world" end
	return "comp"
end

local refused = Companions:callByName("owner", "Tolo")
eq(refused.ok, false, "spawn refusal is not a success")
eq(refused.message, "already in the world", "spawn refusal text is the binding's reason")
eq(said[#said], "already in the world", "the player is shown the reason")
eq(handed.commands, nil, "a refused spawn is not configured")

spawnCompanion = function(_, oid)
	eq(oid, 11, "call passes the character oid")
	return "comp"
end
handed = {}
said = {}
local called = Companions:callByName("owner", "Tolo")
eq(called.ok, true, "spawn succeeds")
eq(said[#said], "Tolo is here.", "spawn tells the player")
eq(handed.commands[1], "bodyshot1", "rotation handed off best damage per time first")
eq(handed.commands[2], "fastblast", "second granted special follows")
eq(handed.range, 15, "pistol range handed off")
eq(handed.heals[1], "healdamage", "stimpack heal before the force heal")
eq(handed.heals[2], "healhealthself2", "force heal is on the list")
eq(handed.threshold, 70, "heal threshold constant")
eq(handed.stance, "assist", "combat spawn starts on assist")
eq(handed.mode, nil, "spawn does not set a movement mode")

handed = {}
Companions:runMenuAction("owner", "comp", { action = "assist" })
eq(handed.commands[1], "bodyshot1", "an order re-reads the rotation from the weapon in hand")
eq(handed.stance, "assist", "the order itself still sets the stance")
handed = {}
Companions:runMenuAction("owner", "comp", { action = "dismiss" })
eq(handed.commands, nil, "dismiss does not re-read the rotation")

local opened = {}
openCompanionInventory = function(owner, companion)
	opened.owner, opened.companion = owner, companion
	return false, "You are too far away."
end
said = {}
Companions:runMenuAction("owner", "comp", { action = "inventory" })
eq(opened.owner, "owner", "inventory opens for the owner")
eq(opened.companion, "comp", "inventory of the companion")
eq(said[#said], "You are too far away.", "a refusal tells the owner why")
openCompanionInventory = function() return true end
said = {}
Companions:runMenuAction("owner", "comp", { action = "inventory" })
eq(#said, 0, "a successful open says nothing")
openCompanionInventory = nil

local doctorPlan = Companions.configurationFor("spawn", {
	profile = "support",
	heals = {},
	options = { range = 3, rotation = {} },
})
eq(doctorPlan.stance, "passive", "a support companion starts passive")
local trainedPlan = Companions.configurationFor("train", {
	profile = "combat",
	heals = { "healdamage" },
	options = { range = 15, rotation = { { name = "fastblast" } } },
})
eq(trainedPlan.stance, nil, "training does not change stance")
eq(trainedPlan.commands[1], "fastblast", "training still refreshes the rotation")
eq(trainedPlan.heals[1], "healdamage", "training still refreshes heals")

local emptyHeals = Companions.buildHeals(grant({}))
eq(#emptyHeals, 0, "a character with no heals gets an empty list")
local ordered = Companions.buildHeals(grant({
	healhealthself1 = true,
	totalhealother = true,
	healdamage = true,
	healhealthself2 = true,
	forcecurepoison = true,
	healthshot1 = true,
	healenhance = true,
}))
eq(table.concat(ordered, ","), "totalhealother,healdamage,healhealthself2,healhealthself1,forcecurepoison", "heals stay in table order and skip shots")

getCompanionOwner = function(p)
	if p == "comp" or p == "dead" then return "owner" end
	return nil
end
getCompanionState = function(p)
	if p == "dead" then return { dead = true, mode = "follow", stance = "assist" } end
	return { dead = false, mode = "follow", stance = "assist" }
end
local ownerName, ownerRows = CompanionPlayerMenu.rowsFor("comp", "owner")
eq(ownerName, "Tolo", "owner sees the companion")
eq(ownerRows[1].label, "Follow", "living companion offers follow")
eq(CompanionPlayerMenu.rowsFor("comp", "stranger"), nil, "someone else sees no radial")
eq(CompanionPlayerMenu.rowsFor("bystander", "owner"), nil, "a normal player has no companion radial")
local deadName, deadRows = CompanionPlayerMenu.rowsFor("dead", "owner")
eq(deadName, "Tolo", "owner sees a dead companion")
eq(labels(deadRows), "Revive|Dismiss", "dead companion radial from the owner check")

local revived = {}
reviveCompanion = function(owner, companion)
	revived.owner = owner
	revived.companion = companion
	return false, "You are too far away."
end
Companions:runMenuAction("owner", "dead", { action = "revive" })
eq(revived.owner, "owner", "revive is called with the owner")
eq(revived.companion, "dead", "revive is called with the companion")
eq(said[#said], "You are too far away.", "revive failure shows the detail")
reviveCompanion = function() return true end
Companions:runMenuAction("owner", "dead", { action = "revive" })
eq(said[#said], "Tolo stands back up.", "revive success")

setCompanionRotation, setCompanionHeals, setCompanionStance = nil, nil, nil
local quiet = Companions.applySettings("comp", "spawn")
eq(quiet.stance, "assist", "settings are still computed when the bindings are absent")
eq(quiet.threshold, Companions.HEAL_THRESHOLD, "threshold stays on the plan")

eq(Companions.trainRefusal({ name = "Tolo", skillLabel = "Marksman", hasSkill = true, missing = {} }), "Tolo already knows Marksman.", "already knows")
eq(Companions.trainRefusal({
	name = "Tolo", skillLabel = "Pistol", hasSkill = false, missing = { "Marksman" },
}), "Tolo needs Marksman before learning Pistol.", "missing prerequisite")
eq(Companions.trainRefusal({
	name = "Tolo", skillLabel = "Pistol", hasSkill = false, missing = {},
	xpHave = 10, xpNeed = 100, xpType = "combat_rangedspecialize_pistol", pointsOk = true,
}), "Tolo has 10 combat_rangedspecialize_pistol experience and needs 100 to learn Pistol.", "not enough experience")
eq(Companions.trainRefusal({
	name = "Tolo", skillLabel = "Pistols II", hasSkill = false, missing = {},
	xpHave = 10, xpNeed = 5000, xpType = "combat_rangedspecialize_pistol", xpLabel = "Pistol", pointsOk = true,
}), "Tolo has 10 Pistol experience and needs 5000 to learn Pistols II.", "experience named as the client names it")
eq(Companions.trainRefusal({
	name = "Tolo", skillLabel = "Pistol", hasSkill = false, missing = {},
	xpHave = 100, xpNeed = 100, pointsOk = false, pointsNeed = 4,
}), "Tolo needs 4 skill points to learn Pistol.", "not enough skill points")
eq(Companions.trainRefusal({
	name = "Tolo", skillLabel = "Pistol", hasSkill = false, missing = {},
	xpHave = 100, xpNeed = 0, pointsOk = true, credits = 10, cost = 80,
}), "Training costs 80 credits.", "player cannot pay")
eq(Companions.trainRefusal({ unknown = true }), "That skill is not available.", "unknown skill")

local stock = Companions.stockTrainerIntro()
eq(stock[1].text, "@skill_teacher:opt1_1", "stock first option")
eq(stock[1].link, "msg2_1", "stock first link")
eq(stock[2].text, "@skill_teacher:opt1_2", "stock second option")
eq(stock[2].link, "msg2_2", "stock second link")
eq(#stock, 2, "stock intro has two options")
local untouched = Companions.trainerIntroOptions({})
eq(#untouched, 2, "no companion keeps two options")
eq(untouched[1].text, stock[1].text, "first option text unchanged")
eq(untouched[1].link, stock[1].link, "first option link unchanged")
eq(untouched[2].text, stock[2].text, "second option text unchanged")
eq(untouched[2].link, stock[2].link, "second option link unchanged")
eq(untouched[3], nil, "no third option")
local withOne = Companions.trainerIntroOptions({ { name = "Tolo", oid = 11, creature = "comp" } })
eq(withOne[1].text, "@skill_teacher:opt1_1", "companions are added after the stock options")
eq(withOne[3].text, "Train Tolo", "one option per companion")
eq(withOne[3].link, "companion_skills", "companion option opens the skill screen")
local crowd = {}
for i = 1, 300 do table.insert(crowd, { name = "A", oid = i, creature = i }) end
eq(#Companions.trainerIntroOptions(crowd), 255, "intro options stay inside the client byte")

local function screenStub(screen)
	local id = "intro"
	local bucket = nil
	if type(screen) == "table" then
		id = screen.id or id
		bucket = screen.bucket
	end
	return {
		getScreenID = function() return id end,
		cloneScreen = function() return { id = id, bucket = {} } end,
		setDialogTextStringId = function(_, text)
			if bucket ~= nil then bucket.dialog = text end
		end,
		setCustomDialogText = function(_, text)
			if bucket ~= nil then bucket.text = text end
		end,
		setStopConversation = function(_, stop)
			if bucket ~= nil then bucket.stop = stop end
		end,
		removeAllOptions = function()
			if bucket ~= nil then
				for i = #bucket, 1, -1 do table.remove(bucket, i) end
			end
		end,
		addOption = function(_, text, link)
			if bucket ~= nil then table.insert(bucket, { text = text, link = link }) end
		end,
	}
end

conv_handler = {
	new = function(self)
		local object = {}
		setmetatable(object, { __index = self })
		return object
	end,
}
dofile(dir .. "/../../../screenplays/trainers/trainerConvHandler.lua")
dofile(dir .. "/companion_trainer.lua")

local mem = {}
function writeData(key, value) mem[key] = value end
function readData(key) return mem[key] or 0 end
function deleteData(key) mem[key] = nil end
function getSceneObject(oid)
	if oid == 11 then return "tolo" end
	return nil
end
function SceneObject(p)
	return {
		getObjectID = function()
			if p == "player" then return 42 end
			if p == "tolo" or p == "comp" then return 11 end
			return 1
		end,
		isInRangeWithObject = function(_, other, range)
			return other == "npc" and range == Companions.TRAIN_RANGE
		end,
	}
end

local trainerKind = "trainer_marksman"
SkillTrainer = {
	getTrainerType = function() return trainerKind end,
}
trainerSkills = {
	trainer_marksman = { "combat_marksman_novice", "combat_marksman_master" },
}

local awarded = nil
local learnedCheck = "allow"
function LuaSkillManager()
	return {
		canLearnSkill = function(_, creature, name, noXpRequired)
			if creature ~= "tolo" and creature ~= "comp" then return false end
			if name ~= "combat_marksman_novice" then return false end
			if learnedCheck == "points" and noXpRequired then return false end
			if learnedCheck == "xp" and not noXpRequired then return false end
			return true
		end,
		getSkill = function(_, name)
			if name ~= "combat_marksman_novice" then return nil end
			return {
				getMoneyRequired = function() return 100 end,
				getSkillPointsRequired = function() return 2 end,
				getXpCost = function() return learnedCheck == "xp" and 50 or 0 end,
				getXpType = function() return "combat_rangedspecialize_pistol" end,
				getSkillsRequired = function() return nil end,
			}
		end,
		awardSkill = function(_, creature, name)
			awarded = { creature = creature, name = name }
			return true
		end,
	}
end
function LuaSkill(object) return object end

local savedScreen = LuaConversationScreen
LuaConversationScreen = screenStub

local function intro(screenId, option)
	return trainerConvHandler:runScreenHandlers(nil, "player", "npc", option or 0, { id = screenId or "intro" })
end

getCompanions = nil
local none = intro("intro")
eq(none.bucket.dialog, "@skill_teacher:" .. trainerKind, "trainer greeting is unchanged")
eq(#none.bucket, 2, "handler with no binding has two options")
eq(none.bucket[1].text, "@skill_teacher:opt1_1", "handler first option")
eq(none.bucket[1].link, "msg2_1", "handler first link")
eq(none.bucket[2].text, "@skill_teacher:opt1_2", "handler second option")
eq(none.bucket[2].link, "msg2_2", "handler second link")

getCompanions = function() return {} end
local empty = intro("intro")
eq(#empty.bucket, 2, "no spawned companion keeps two options")
eq(empty.bucket[1].text .. empty.bucket[1].link, none.bucket[1].text .. none.bucket[1].link, "empty list matches the stock first option")
eq(empty.bucket[2].text .. empty.bucket[2].link, none.bucket[2].text .. none.bucket[2].link, "empty list matches the stock second option")

getCompanions = function() return { "tolo" } end
getCompanionState = function() return { dead = true } end
local deadTrainer = intro("intro")
eq(#deadTrainer.bucket, 2, "a dead companion is not offered")

getCompanionState = function() return { dead = false } end
local function grouped(other) return other == "player" end
local previousGrouped = CreatureObject
local baseCreature = CreatureObject
CreatureObject = function(p)
	local object = baseCreature(p)
	if p == "tolo" or p == "comp" then
		local original = object.isGroupedWith
		object.isGroupedWith = function(_, other) return grouped(other) end
		if original == nil then end
	end
	return object
end
grouped = function() return false end
local far = intro("intro")
eq(#far.bucket, 2, "a companion outside the group is not offered")
grouped = function(other) return other == "player" end
local offered = intro("intro")
eq(#offered.bucket, 3, "a grouped companion adds one option")
eq(offered.bucket[1].text, "@skill_teacher:opt1_1", "stock option stays first")
eq(offered.bucket[2].text, "@skill_teacher:opt1_2", "stock option stays second")
eq(offered.bucket[3].text, "Train Tolo", "handler names the companion")
eq(offered.bucket[3].link, "companion_skills", "handler links the companion screen")

trainerKind = "trainer_jedi"
local jedi = intro("intro")
eq(jedi.bucket.dialog, "@jedi_trainer:greeting", "jedi trainer still uses this handler")
eq(jedi.bucket[3].text, "Train Tolo", "jedi trainer offers the companion on the same handler")
eq(jedi.bucket[1].text, "@skill_teacher:opt1_1", "jedi stock option is unchanged")
trainerKind = "trainer_marksman"

local skillsScreen = intro("companion_skills", 2)
eq(skillsScreen.bucket.text, "These are the boxes Tolo can learn now.", "skill screen names the companion")
eq(skillsScreen.bucket[1].text, "@skl_n:combat_marksman_novice", "learnable box is listed")
eq(skillsScreen.bucket[1].link, "companion_learn", "box opens confirmation")
eq(skillsScreen.bucket[2].link, "intro", "back returns to the trainer")
eq(skillsScreen.bucket[#skillsScreen.bucket].text, "End conversation", "the player can end")
eq(mem["42:trainerCompanion"], 11, "the companion oid is stored in shared memory")

local learn = intro("companion_learn", 0)
truthy(learn.bucket.text:find("100 credits", 1, true) ~= nil, "confirmation shows the credit cost")
truthy(learn.bucket.text:find("Tolo", 1, true) ~= nil, "confirmation names the companion")
eq(learn.bucket[1].text, "@skill_teacher:yes", "yes uses the trainer's word")
eq(learn.bucket[1].link, "companion_confirm", "yes confirms")
eq(learn.bucket[2].link, "companion_cancel", "no cancels")
eq(mem["42:trainerCompanionSkill"], 1, "the skill index is stored in shared memory")

handed = {}
awarded = nil
said = {}
setCompanionRotation = function(_, commands, range)
	handed.rotation = { commands = commands, range = range }
end
setCompanionHeals = function(_, list, threshold)
	handed.heals = { list = list, threshold = threshold }
end
setCompanionStance = function()
	handed.stance = true
end
setCompanionMode = function()
	handed.mode = true
end
local confirm = intro("companion_confirm", 0)
eq(awarded.creature, "tolo", "awardSkill runs on the companion")
eq(awarded.name, "combat_marksman_novice", "the chosen box is awarded")
eq(said.cash, 100, "the credit fee is taken from the player")
eq(confirm.bucket.text, "Tolo learned combat_marksman_novice.", "the player is told what was trained")
eq(said[#said], confirm.bucket.text, "the same sentence is a system message")
eq(handed.stance, nil, "training does not reset stance")
eq(handed.mode, nil, "training does not reset follow or stay")
eq(handed.rotation ~= nil, true, "training hands the rotation back")
eq(handed.heals.threshold, 70, "training hands the heal list and threshold")
eq(confirm.bucket[1].link, "companion_again", "another box can be trained")
eq(confirm.bucket[2].text, "End conversation", "training can end")

learnedCheck = "points"
awarded = nil
local brokePoints = Companions.performTraining("player", "npc", "tolo", "combat_marksman_novice")
eq(brokePoints.ok, false, "skill points block training")
truthy(brokePoints.message:find("2 skill points", 1, true) ~= nil, "the player is told the skill point cost")
eq(awarded, nil, "a refused box is not awarded")
learnedCheck = "xp"
local brokeXp = Companions.performTraining("player", "npc", "tolo", "combat_marksman_novice")
eq(brokeXp.ok, false, "experience blocks training")
truthy(brokeXp.message:find("needs 50", 1, true) ~= nil, "the player is told the experience")
learnedCheck = "allow"

local previousCredits = CreatureObject
CreatureObject = function(p)
	local object = baseCreature(p)
	if p == "player" then
		object.getCashCredits = function() return 10 end
		object.getBankCredits = function() return 0 end
	end
	return object
end
local broke = Companions.performTraining("player", "npc", "tolo", "combat_marksman_novice")
eq(broke.ok, false, "credits block training")
eq(broke.message, "Training costs 100 credits.", "the player is told the price")
eq(broke.charged, 0, "a refused training does not charge")
CreatureObject = baseCreature

getCompanions = function() return {} end
local still = intro("intro")
eq(#still.bucket, 2, "after the companion flow, no companion is the stock trainer again")
eq(still.bucket[1].text, "@skill_teacher:opt1_1", "stock text restored")
eq(still.bucket[2].link, "msg2_2", "stock link restored")

LuaConversationScreen = savedScreen

-- Profession actions
local none2 = function() return false end
eq(#Companions.buildActions(none2), 0, "no abilities, no actions")
local doctor = Companions.buildActions(grant({ reviveplayer = true, healenhance = true }))
eq(#doctor, 7, "revive plus six enhancements")
eq(doctor[1].command, "reviveplayer", "revive first")
eq(doctor[1].when, "ownerdead", "revive on a dead owner")
eq(doctor[2].args, "health", "enhancement carries its stat")
eq(Companions.canBuffOwner(doctor), true, "a doctor can buff the owner")
eq(Companions.canBuffOwner(Companions.buildActions(grant({ warcry1 = true }))), false, "a brawler cannot")
local dancer = Companions.buildActions(grant({ ["flourish+1"] = true, ["flourish+3"] = true }))
eq(#dancer, 2, "flourishes by their flourish+N ability")
eq(dancer[2].command, "flourish", "flourish command")
eq(dancer[2].args, "3", "flourish number as the argument")
eq(dancer[2].when, "performing", "flourish while performing")
local sl = Companions.buildActions(grant({ volleyfire = true, rally = true, boostmorale = true }))
eq(sl[1].when, "opener", "volley fire on the target")
eq(sl[2].command, "rally", "rally in combat")
eq(sl[3].when, "peace", "boost morale between fights")
local whens = { ownerdead = true, ownerdown = true, incap = true, low = true, opener = true, combat = true, peace = true, ownerbuff = true, performing = true }
local targets = { self = true, enemy = true, owner = true }
for _, action in ipairs(Companions.ACTIONS) do
	truthy(whens[action.when], "known when for " .. action.command)
	truthy(targets[action.target], "known target for " .. action.command)
	truthy(type(action.interval) == "number" and action.interval >= 1, "interval for " .. action.command)
end

-- Radial numbering, Buff me and Equip
setCompanionMode = function() end
setCompanionStance = function() end
dismissCompanion = function() end
companionPerform = function() end
openCompanionInventory = function() return true end
companionBuffOwner = function() return true end
getCompanionEquippable = function() return {} end
companionEquip = function() return true end
local full = Companions.playerMenu("combat", {}, false, { canBuffOwner = true })
eq(labels(full), "Follow|Stay|Dismiss|Assist|Passive|Buff me|Open inventory|Equip...", "combat doctor radial")
eq(full[1].id, 69, "follow is 69")
eq(full[#full].id, 77, "equip is 77")
eq(full[3].id, 71, "dismiss is 71 alive")
eq(Companions.playerMenu("combat", {}, true)[2].id, 71, "dismiss is 71 dead too")
local busy = Companions.playerMenu("entertainer", { dance = "basic", music = "starwars1" }, false, { canBuffOwner = true })
eq(#busy, 9, "entertainer doctor has nine entries")
eq(busy[4].id, 72, "dance shares 72 with assist")
eq(busy[9].id, 77, "equip is 77")
eq(labels(Companions.playerMenu("combat", {}, false, {})), "Follow|Stay|Dismiss|Assist|Passive|Open inventory|Equip...", "no Buff me without owner buffs")

said = {}
local buffArgs = {}
companionBuffOwner = function(o, c) buffArgs.owner, buffArgs.companion = o, c return true end
Companions:runMenuAction("owner", "comp", { action = "buffowner" })
eq(buffArgs.companion, "comp", "buff me asks the companion")
eq(said[#said], "Tolo will buff you when you are both out of combat.", "buff me is acknowledged")
companionBuffOwner = function() return false, "Nothing to buff you with." end
Companions:runMenuAction("owner", "comp", { action = "buffowner" })
eq(said[#said], "Nothing to buff you with.", "buff refusal shown")
Companions:runMenuAction("owner", "comp", { action = "equip" })
eq(said[#said], "Tolo has nothing to equip. Open Tolo's inventory and put a weapon or armour in it.", "empty equip list explained")

local passed = {}
setCompanionActions = function(_, list) passed.actions = list end
setCompanionRotation, setCompanionHeals = function() end, function() end
Companions.applySettings("comp", "refresh")
truthy(type(passed.actions) == "table", "actions are handed to the controller")
setCompanionMode, setCompanionStance, dismissCompanion, companionPerform = nil, nil, nil, nil
openCompanionInventory, companionBuffOwner, getCompanionEquippable, companionEquip, setCompanionActions = nil, nil, nil, nil, nil

-- Character browser (#107)
getCompanionSheet = function() return {} end
local outWithSheet = Companions.datapadEntries(true)
eq(#outWithSheet, 2, "a companion that is out: dismiss and character")
eq(outWithSheet[2].label, "Character...", "character on the datapad entry")
eq(outWithSheet[2].id, 68, "character uses server menu slot 68")
eq(#Companions.datapadEntries(false), 1, "an away companion has no character entry")
eq(#Companions.datapadEntries(), 3, "without a state, every action can be matched")
for _, row in ipairs(Companions.playerMenu("entertainer", { dance = "basic", music = "starwars1" }, false, { canBuffOwner = true })) do
	eq(row.id >= 68 and row.id <= 77, true, "companion radial ids stay in the client's server menu slots: " .. row.label)
end
eq(Companions.humanize("@stat_n:ranged_accuracy"), "Ranged accuracy", "humanize a string id")
eq(Companions.humanize("Cash"), "Cash", "plain text unchanged")
eq(Companions.sheetRowText({ key = "@skl_n:combat_brawler_novice", value = "" }), "@skl_n:combat_brawler_novice", "a row without a value stays a localizable id")
eq(Companions.sheetRowText({ key = "@exp_n:combat_general", value = "1200" }), "Combat general: 1200", "a row with a value is spelled out")
eq(Companions.sheetRowText({ key = "Cash", value = "500" }), "Cash: 500", "plain row")
local order, boxes = Companions.sheetProfessions({ rows = {
	{ key = "@skl_n:combat_brawler_novice", group = "@skl_n:combat_brawler" },
	{ key = "@skl_n:outdoors_scout_novice", group = "@skl_n:outdoors_scout" },
	{ key = "@skl_n:combat_brawler_unarmed_01", group = "@skl_n:combat_brawler" },
} })
eq(#order, 2, "two professions")
eq(order[1], "@skl_n:combat_brawler", "professions in first-seen order")
eq(#boxes["@skl_n:combat_brawler"], 2, "boxes grouped under their profession")
eq(Companions.characterParent("main"), nil, "main has no parent")
eq(Companions.characterParent("section:skillmods"), "main", "a section goes back to main")
eq(Companions.characterParent("profession:@skl_n:combat_brawler"), "section:professions", "a profession goes back to the list")
eq(Companions.sheetSection({ { id = "a" }, { id = "b" } }, "b").id, "b", "find a section")
getCompanionSheet = nil

if failed > 0 then
	io.stderr:write(failed .. " failed\n")
	os.exit(1)
end
io.write("companions lua tests passed\n")

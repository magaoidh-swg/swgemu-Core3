-- Portable trainer droid
--
-- Why:  players train any profession without travelling to its trainer.
-- What: every character has a "Trainer Droid" datapad entry (made at login).
--       Call puts a protocol droid beside the player for ten minutes; Store
--       sends it away sooner; a second Call replaces the first. Anyone may talk
--       to it: it lists the professions the player can train, then trains like
--       that profession's trainer, "Train <companion>" included. Not Jedi or
--       Force sensitive. Droids are not saved; a restart clears them.
-- How:  this screenplay (datapad entry, Call/Store radial, ten-minute event) and
--       wrappers around the stock SkillTrainer and trainerConvHandler, below.
--       Templates: custom_scripts/object/intangible/pet/trainer_droid_entry.lua,
--       custom_scripts/mobile/portable_trainer/. Shared memory: the droid's id
--       per player, and the chosen profession per player and droid.
--       Docs: docs/systems/portable-trainer.md.

PortableTrainer = ScreenPlay:new {
	TEMPLATE = "object/intangible/pet/trainer_droid_entry.iff",
	ENTRY_NAME = "Trainer Droid",
	MOBILE = "portable_trainer_droid",
	DURATION_MS = 10 * 60 * 1000,
	MENU_CALL = 44,
	MENU_STORE = 59,
}

function PortableTrainer.droidKey(pPlayer)
	return string.format("%.0f:portableTrainer:droid", SceneObject(pPlayer):getObjectID())
end

function PortableTrainer.ownsEntry(pPlayer, pItem)
	if (pPlayer == nil or pItem == nil) then
		return false
	end

	local item = SceneObject(pItem)

	return item:getTemplateObjectPath() == PortableTrainer.TEMPLATE and item:isASubChildOf(pPlayer)
end

-- The datapad entry, made once per character. Its object id is kept in
-- screenplay data and looked up with getSceneObject, which loads it: with
-- UnloadContainers, a datapad slot whose object is not in memory reads as nil
-- at login, so a scan alone missed the entry and made a second one.
function PortableTrainer:ensureEntry(pPlayer)
	local pDatapad = SceneObject(pPlayer):getSlottedObject("datapad")

	if (pDatapad == nil) then
		return
	end

	local pEntry = nil
	local storedId = tonumber(readScreenPlayData(pPlayer, "PortableTrainer", "entry"))

	if (storedId ~= nil and storedId ~= 0) then
		local pStored = getSceneObject(storedId)

		if (pStored ~= nil and PortableTrainer.ownsEntry(pPlayer, pStored)) then
			pEntry = pStored
		end
	end

	-- Entries made before the id was stored, and any duplicate: keep one.
	local datapad = SceneObject(pDatapad)
	local found = {}

	for i = 0, datapad:getContainerObjectsSize() - 1, 1 do
		local pItem = datapad:getContainerObject(i)

		if (pItem ~= nil and SceneObject(pItem):getTemplateObjectPath() == self.TEMPLATE) then
			table.insert(found, pItem)
		end
	end

	for _, pItem in ipairs(found) do
		if (pEntry == nil) then
			pEntry = pItem
		elseif (SceneObject(pItem):getObjectID() ~= SceneObject(pEntry):getObjectID()) then
			SceneObject(pItem):destroyObjectFromWorld()
			SceneObject(pItem):destroyObjectFromDatabase()
		end
	end

	if (pEntry == nil) then
		pEntry = giveItem(pDatapad, self.TEMPLATE, -1)

		if (pEntry == nil) then
			printLuaError("PortableTrainer: the datapad refused the entry for " .. CreatureObject(pPlayer):getFirstName())
			return
		end
	end

	SceneObject(pEntry):setCustomObjectName(self.ENTRY_NAME)
	SceneObject(pEntry):setObjectMenuComponent("PortableTrainerMenuComponent")
	writeScreenPlayData(pPlayer, "PortableTrainer", "entry", string.format("%.0f", SceneObject(pEntry):getObjectID()))
end

function PortableTrainer:getDroid(pPlayer)
	local oid = readData(self.droidKey(pPlayer))

	if (oid == nil or oid == 0) then
		return nil
	end

	local pDroid = getSceneObject(oid)

	if (pDroid == nil or SceneObject(pDroid):getZoneName() == "") then
		return nil
	end

	return pDroid
end

function PortableTrainer:storeDroid(pPlayer)
	local pDroid = self:getDroid(pPlayer)

	deleteData(self.droidKey(pPlayer))

	if (pDroid ~= nil) then
		SceneObject(pDroid):destroyObjectFromWorld()
		return true
	end

	return false
end

function PortableTrainer:callDroid(pPlayer)
	local player = CreatureObject(pPlayer)
	local zoneName = SceneObject(pPlayer):getZoneName()

	if (zoneName == "" or isZoneEnabled(zoneName) == false or string.find(zoneName, "space_", 1, true) ~= nil) then
		player:sendSystemMessage("The trainer droid cannot come here.")
		return
	end

	if (player:isInCombat()) then
		player:sendSystemMessage("You cannot call the trainer droid while in combat.")
		return
	end

	if (player:isRidingMount()) then
		player:sendSystemMessage("Dismount before calling the trainer droid.")
		return
	end

	self:storeDroid(pPlayer)

	-- A metre and a half to the player's right, facing the same way. Inside a
	-- building the position is in the player's cell.
	local angle = SceneObject(pPlayer):getDirectionAngle()
	local radians = math.rad(angle + 90)
	local x = SceneObject(pPlayer):getPositionX() + 1.5 * math.sin(radians)
	local y = SceneObject(pPlayer):getPositionY() + 1.5 * math.cos(radians)
	local z = SceneObject(pPlayer):getPositionZ()
	local parentID = SceneObject(pPlayer):getParentID()

	local pDroid = spawnMobile(zoneName, self.MOBILE, 0, x, z, y, angle, parentID)

	if (pDroid == nil) then
		player:sendSystemMessage("The trainer droid could not be called.")
		return
	end

	local droidId = SceneObject(pDroid):getObjectID()
	writeData(self.droidKey(pPlayer), droidId)
	createEvent(self.DURATION_MS, "PortableTrainer", "expireDroid", pDroid, string.format("%.0f", SceneObject(pPlayer):getObjectID()))

	player:sendSystemMessage("Your trainer droid is here for ten minutes. Anyone can talk to it to train.")
end

-- Ten minutes after a call. A droid that was stored or replaced is already gone.
function PortableTrainer:expireDroid(pDroid, playerId)
	if (pDroid == nil) then
		return
	end

	local droidId = SceneObject(pDroid):getObjectID()
	local key = playerId .. ":portableTrainer:droid"

	if (readData(key) == droidId) then
		deleteData(key)
	end

	if (SceneObject(pDroid):getZoneName() ~= "") then
		SceneObject(pDroid):destroyObjectFromWorld()
	end
end

function PortableTrainer.installHooks()
	if PlayerTriggers == nil or PlayerTriggers._portableTrainerWrapped then return end
	local previousIn = PlayerTriggers.playerLoggedIn
	function PlayerTriggers:playerLoggedIn(pPlayer)
		if previousIn ~= nil then previousIn(self, pPlayer) end
		local ok, err = pcall(function() PortableTrainer:ensureEntry(pPlayer) end)
		if not ok then print("[PortableTrainer] login hook: " .. tostring(err)) end
	end
	PlayerTriggers._portableTrainerWrapped = true
end

function PortableTrainer:start()
	self.installHooks()
end

PortableTrainerMenuComponent = {}

function PortableTrainerMenuComponent:fillObjectMenuResponse(pSceneObject, pMenuResponse, pPlayer)
	if (not PortableTrainer.ownsEntry(pPlayer, pSceneObject)) then
		return
	end

	local menu = LuaObjectMenuResponse(pMenuResponse)
	menu:addRadialMenuItem(PortableTrainer.MENU_CALL, 3, "Call")

	if (PortableTrainer:getDroid(pPlayer) ~= nil) then
		menu:addRadialMenuItem(PortableTrainer.MENU_STORE, 3, "Store")
	end
end

function PortableTrainerMenuComponent:handleObjectMenuSelect(pSceneObject, pPlayer, selectedID)
	if (not PortableTrainer.ownsEntry(pPlayer, pSceneObject)) then
		return 0
	end

	if (selectedID == PortableTrainer.MENU_CALL) then
		PortableTrainer:callDroid(pPlayer)
	elseif (selectedID == PortableTrainer.MENU_STORE) then
		if (PortableTrainer:storeDroid(pPlayer)) then
			CreatureObject(pPlayer):sendSystemMessage("Your trainer droid has gone.")
		end
	end

	return 0
end

-- Trainer hooks. The droid's conversation is a stock trainer conversation of type
-- "trainer_portable" (custom_scripts/mobile/portable_trainer). These wrap the
-- stock SkillTrainer and trainerConvHandler (screenplays/trainers), which load
-- before this file; no stock file is edited.

PortableTrainer.PORTABLE_TYPE = "trainer_portable"

-- Every profession trainer but Jedi and Force sensitive, in the order the
-- profession list shows them (the conversation option index).
PortableTrainer.PORTABLE_TYPES = {
	"trainer_artisan", "trainer_brawler", "trainer_entertainer", "trainer_marksman", "trainer_medic", "trainer_scout",
	"trainer_1hsword", "trainer_2hsword", "trainer_architect", "trainer_armorsmith", "trainer_bioengineer",
	"trainer_bountyhunter", "trainer_carbine", "trainer_chef", "trainer_combatmedic", "trainer_commando",
	"trainer_creaturehandler", "trainer_dancer", "trainer_doctor", "trainer_droidengineer", "trainer_imagedesigner",
	"trainer_merchant", "trainer_musician", "trainer_pistol", "trainer_polearm", "trainer_politician",
	"trainer_ranger", "trainer_rifleman", "trainer_shipwright", "trainer_smuggler", "trainer_squadleader",
	"trainer_tailor", "trainer_unarmed", "trainer_weaponsmith",
}

-- The profession this player chose at this droid, in shared memory.
function PortableTrainer.choiceKey(pPlayer, pNpc)
	return string.format("%.0f:portableTrainer:%.0f", SceneObject(pPlayer):getObjectID(), SceneObject(pNpc):getObjectID())
end

-- The trainer type written in the conversation template.
function PortableTrainer.templateType(pConvTemplate)
	local pScreen = LuaConversationTemplate(pConvTemplate):getScreen("trainerType")

	if (pScreen == nil) then
		return ""
	end

	return LuaConversationScreen(pScreen):getOptionLink(0)
end

-- The professions the player qualifies for and has not finished.
function PortableTrainer.professions(pPlayer)
	local list = {}

	for _, trainerType in ipairs(PortableTrainer.PORTABLE_TYPES) do
		if (trainerSkills[trainerType] ~= nil and SkillTrainer:hasAllPrereqSkills(pPlayer, trainerType) and not SkillTrainer:hasSurpassedTrainer(pPlayer, trainerType)) then
			table.insert(list, trainerType)
		end
	end

	return list
end

-- The profession's name from its novice box: "crafting_artisan_novice" is
-- "@skl_n:crafting_artisan".
function PortableTrainer.professionLabel(trainerType)
	local skills = trainerSkills[trainerType]

	if (skills == nil or skills[1] == nil) then
		return trainerType
	end

	local profession = string.gsub(skills[1], "_novice$", "")

	return "@skl_n:" .. profession
end

function PortableTrainer.chooseScreen(pPlayer, pConvScreen)
	local pClone = LuaConversationScreen(pConvScreen):cloneScreen()
	local clone = LuaConversationScreen(pClone)
	local professions = PortableTrainer.professions(pPlayer)

	clone:removeAllOptions()

	if (#professions == 0) then
		clone:setCustomDialogText("I have nothing left to teach you.")
		clone:setStopConversation(true)
		return pClone
	end

	clone:setCustomDialogText("Greetings. I carry the lessons of every profession trainer. Which profession would you like to train?")

	for _, trainerType in ipairs(professions) do
		clone:addOption(PortableTrainer.professionLabel(trainerType), "pick_profession")
	end

	return pClone
end

function PortableTrainer.installTrainerHooks()
	if (SkillTrainer == nil or trainerConvHandler == nil or SkillTrainer._portableWrapped) then
		return
	end

	local stockGetTrainerType = SkillTrainer.getTrainerType
	local stockGetInitialScreen = trainerConvHandler.getInitialScreen
	local stockRunScreenHandlers = trainerConvHandler.runScreenHandlers

	function SkillTrainer:getTrainerType(pPlayer, pNpc, pConvTemplate)
		local trainerType = stockGetTrainerType(self, pPlayer, pNpc, pConvTemplate)

		if (trainerType == PortableTrainer.PORTABLE_TYPE) then
			local chosen = readStringData(PortableTrainer.choiceKey(pPlayer, pNpc))

			if (chosen ~= nil and chosen ~= "") then
				return chosen
			end
		end

		return trainerType
	end

	-- The droid asks which profession every time.
	function trainerConvHandler:getInitialScreen(pPlayer, pNpc, pConvTemplate)
		if (PortableTrainer.templateType(pConvTemplate) == PortableTrainer.PORTABLE_TYPE) then
			deleteStringData(PortableTrainer.choiceKey(pPlayer, pNpc))
			return LuaConversationTemplate(pConvTemplate):getScreen("choose_profession")
		end

		return stockGetInitialScreen(self, pPlayer, pNpc, pConvTemplate)
	end

	-- choose_profession lists the professions; pick_profession stores the choice
	-- and continues as that trainer from its first screen.
	function trainerConvHandler:runScreenHandlers(pConvTemplate, pPlayer, pNpc, selectedOption, pConvScreen)
		local screenID = LuaConversationScreen(pConvScreen):getScreenID()

		if (screenID == "choose_profession") then
			return PortableTrainer.chooseScreen(pPlayer, pConvScreen)
		elseif (screenID == "pick_profession") then
			local chosen = PortableTrainer.professions(pPlayer)[math.floor(selectedOption + 1)]

			if (chosen == nil) then
				return PortableTrainer.chooseScreen(pPlayer, pConvScreen)
			end

			writeStringData(PortableTrainer.choiceKey(pPlayer, pNpc), chosen)
			pConvScreen = stockGetInitialScreen(self, pPlayer, pNpc, pConvTemplate)
		end

		return stockRunScreenHandlers(self, pConvTemplate, pPlayer, pNpc, selectedOption, pConvScreen)
	end

	SkillTrainer._portableWrapped = true
end

PortableTrainer.installTrainerHooks()

registerScreenPlay("PortableTrainer", true)

if PlayerTriggers ~= nil then
	PortableTrainer.installHooks()
end

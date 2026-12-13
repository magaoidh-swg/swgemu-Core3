-- Portable trainer droid. Every character has a "Trainer Droid" entry in its
-- datapad (made at login). Call puts a protocol droid beside the player for ten
-- minutes; Store sends it away sooner. Anyone may talk to it: it asks which
-- profession, then trains like that profession's trainer, companions included
-- (screenplays/trainers, conversation portableTrainerConvoTemplate). Jedi and
-- Force sensitive training are not offered.
--
-- The droid's object id is kept in shared memory per player, so a second Call
-- replaces the first droid. Droids are not saved: a restart clears them.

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

-- The datapad entry, made once per character.
function PortableTrainer:ensureEntry(pPlayer)
	local pDatapad = SceneObject(pPlayer):getSlottedObject("datapad")

	if (pDatapad == nil) then
		return
	end

	local pEntry = nil
	local datapad = SceneObject(pDatapad)

	for i = 0, datapad:getContainerObjectsSize() - 1, 1 do
		local pItem = datapad:getContainerObject(i)

		if (pItem ~= nil and SceneObject(pItem):getTemplateObjectPath() == self.TEMPLATE) then
			pEntry = pItem
			break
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

registerScreenPlay("PortableTrainer", true)

if PlayerTriggers ~= nil then
	PortableTrainer.installHooks()
end

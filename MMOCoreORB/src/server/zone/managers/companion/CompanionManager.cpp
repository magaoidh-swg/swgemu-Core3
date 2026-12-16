/*
				Copyright <SWGEmu>
		See file COPYING for copying conditions.
*/

#include "CompanionManager.h"

#include "conf/ConfigManager.h"
#include "server/ServerCore.h"
#include "server/login/account/AccountManager.h"
#include "server/login/objects/CharacterList.h"
#include "server/zone/Zone.h"
#include "server/zone/ZoneServer.h"
#include "server/zone/managers/collision/CollisionManager.h"
#include "server/zone/managers/combat/CombatManager.h"
#include "server/zone/managers/collision/PathFinderManager.h"
#include "server/zone/managers/director/DirectorManager.h"
#include "server/zone/managers/group/GroupManager.h"
#include "server/zone/managers/objectcontroller/ObjectController.h"
#include "server/zone/ZoneClientSession.h"
#include "server/zone/managers/radial/RadialOptions.h"
#include "server/zone/packets/object/ObjectMenuResponse.h"
#include "server/zone/managers/player/PlayerManager.h"
#include "server/zone/managers/skill/SkillManager.h"
#include "server/zone/packets/scene/AttributeListMessage.h"
#include "server/zone/objects/tangible/weapon/WeaponObject.h"
#include "server/zone/managers/skill/SkillModManager.h"
#include "server/zone/objects/cell/CellObject.h"
#include "server/zone/objects/creature/CreatureObject.h"
#include "server/zone/objects/creature/commands/CombatQueueCommand.h"
#include "server/zone/objects/creature/commands/QueueCommand.h"
#include "server/zone/managers/creature/PetManager.h"
#include "server/zone/objects/creature/ai/AiAgent.h"
#include "server/zone/objects/creature/ai/Creature.h"
#include "server/zone/objects/intangible/PetControlDevice.h"
#include "server/zone/objects/intangible/VehicleControlDevice.h"
#include "server/zone/objects/creature/VehicleObject.h"
#include "server/zone/objects/intangible/tasks/EnqueuePetCommand.h"
#include "server/zone/objects/group/GroupObject.h"
#include "server/zone/objects/player/PlayerObject.h"
#include "server/zone/objects/player/sessions/TradeSession.h"
#include "server/zone/objects/player/sui/SuiWindowType.h"
#include "server/zone/objects/scene/SceneObject.h"
#include "server/zone/packets/trade/AcceptTransactionMessage.h"
#include "templates/params/creature/CreatureAttribute.h"
#include "server/zone/managers/stringid/StringIdManager.h"

namespace {
	const float kFollowGap = 2.f;
	const float kTeleportDistance = 64.f;
	const int kPathFailMs = 5000;
	const int kTickMs = 100;
	const int kRepathMs = 500;
	const float kReviveDistance = 5.f;
	const int kRevivePercent = 35;
	const float kDefaultRange = 10.f;
	// TransferItemMiscCommand refuses moves past 16.5 m from the container's root.
	const float kInventoryDistance = 16.f;
	const int kPetCallRetryTicks = 300; // 30 s at kTickMs
	// The longest a login waits for its character's companion dismiss.
	const int kLoginDismissWaitMs = 5000;
	// Enemies farther than this from the owner are not fought (metres).
	const int kDefaultEngageRange = 64;
	// In combat with nothing to fight for this long: leave combat.
	const int kPeaceTicks = 30; // 3 s at kTickMs
	// The temporary speeder an immersive companion without a vehicle rides.
	const char* const kLoanerName = "Loaner swoop";
	const char* const kLoanerDevice = "object/intangible/vehicle/speederbike_swoop_pcd.iff";
	const char* const kLoanerVehicle = "object/mobile/vehicle/speederbike_swoop.iff";
	// Spoken orders reach companions within normal say range of the owner.
	const float kVoiceRange = 40.f;

	// A spoken order: the pet voice words, without training. Empty when the
	// line is not one (anything else said near a companion is ignored).
	struct VoiceOrder {
		String mode;   // "follow", "stay" or empty
		String stance; // "assist", "passive" or empty
		String said;   // reported back to the owner
	};

	VoiceOrder parseVoiceOrder(const String& text) {
		VoiceOrder order;
		String line = text.trim().toLowerCase();

		while (!line.isEmpty()) {
			char last = line.charAt(line.length() - 1);

			if (last != '!' && last != '.' && last != '?' && last != ',')
				break;

			line = line.subString(0, line.length() - 1).trim();
		}

		if (line == "follow" || line == "follow me" || line == "heel" || line == "come") {
			order.mode = "follow";
			order.said = "following";
		} else if (line == "stay" || line == "wait" || line == "hold" || line == "hold position") {
			order.mode = "stay";
			order.said = "staying";
		} else if (line == "attack" || line == "guard" || line == "guard me" || line == "assist" || line == "defend") {
			order.stance = "assist";
			order.said = "guarding you";
		} else if (line == "stop" || line == "passive" || line == "stand down" || line == "stop attacking") {
			order.stance = "passive";
			order.said = "standing down";
		}

		return order;
	}

	CreatureObject* creatureArgument(lua_State* L, int index) {
		if (!lua_islightuserdata(L, index))
			return nullptr;

		return static_cast<CreatureObject*>(lua_touserdata(L, index));
	}

	bool readStringList(lua_State* L, int index, Vector<String>& out) {
		if (!lua_istable(L, index))
			return false;

		for (int i = 1; i <= 64; ++i) {
			lua_rawgeti(L, index, i);

			if (lua_isnil(L, -1)) {
				lua_pop(L, 1);
				break;
			}

			if (lua_isstring(L, -1)) {
				const char* value = lua_tostring(L, -1);

				if (value != nullptr)
					out.add(value);
			}

			lua_pop(L, 1);
		}

		return true;
	}

	struct OwnerView {
		Vector3 local;
		Vector3 world;
		float heading = 0.f;
		float currentSpeed = 0.f;
		float runSpeed = 0.f;
		ManagedReference<CellObject*> cell;
		Zone* zone = nullptr;
		ManagedReference<GroupObject*> group;
		uint64 targetId = 0;
		Vector<uint64> defenderIds;
		bool dead = false;
		bool incapacitated = false;
			bool inCombat = false;
	};
}

CompanionManager::CompanionManager() : Logger("CompanionManager") {
	records.setNullValue(nullptr);
	records.setNoDuplicateInsertPlan();
	dismissing.setNoDuplicateInsertPlan();
}

bool CompanionManager::beginDismissing(uint64 oid) {
	Locker guard(&mutex);

	if (dismissing.contains(oid))
		return false;

	dismissing.put(oid);

	return true;
}

void CompanionManager::endDismissing(uint64 oid) {
	Locker guard(&mutex);

	if (dismissing.contains(oid))
		dismissing.drop(oid);
}

bool CompanionManager::isDismissing(uint64 oid) {
	Locker guard(&mutex);

	return dismissing.contains(oid);
}

void CompanionManager::dismissForLogin(CreatureObject* companion) {
	if (companion == nullptr)
		return;

	uint64 oid = companion->getObjectID();

	// A dismiss in progress is waited for, but never for long: a login must
	// not hang on a dismissal that does not finish (#93).
	auto waitForDismiss = [&](const char* stage) {
		Time started;

		while (isDismissing(oid)) {
			if (started.miliDifference() >= kLoginDismissWaitMs) {
				Logger::console.warning() << "Companions: login of " << oid << " stopped waiting for a dismiss (" << stage << ") after " << kLoginDismissWaitMs << " ms";
				return;
			}

			Thread::sleep(10);
		}
	};

	waitForDismiss("before");

	auto ghost = companion->getPlayerObject();

	if (ghost != nullptr && ghost->isServerControlled()) {
		Logger::console.info(true) << "Companions: " << companion->getFirstName() << " is logging in; dismissing it as a companion";
		dismissCompanion(companion);
	}

	waitForDismiss("after");
}

int CompanionManager::maxCompanionsPerOwner() {
	return ConfigManager::instance()->getInt("Core3.CompanionManager.MaxCompanionsPerOwner", 3);
}

float CompanionManager::engageRange() {
	return (float)ConfigManager::instance()->getInt("Core3.CompanionManager.EngageRange", kDefaultEngageRange);
}

Reference<CompanionRecord*> CompanionManager::findRecord(uint64 companionOid) {
	if (!records.contains(companionOid))
		return nullptr;

	return records.get(companionOid);
}

Reference<CompanionRecord*> CompanionManager::takeRecord(uint64 companionOid) {
	Reference<CompanionRecord*> record = findRecord(companionOid);

	if (record != nullptr) {
		record->generation++;
		records.drop(companionOid);
	}

	return record;
}

int CompanionManager::countForOwner(uint64 ownerOid) {
	int count = 0;

	for (int i = 0; i < records.size(); ++i) {
		auto record = records.elementAt(i).getValue();

		if (record != nullptr && record->ownerOid == ownerOid)
			count++;
	}

	return count;
}

Vector<uint64> CompanionManager::oidsForOwner(uint64 ownerOid) {
	Vector<uint64> oids;

	for (int i = 0; i < records.size(); ++i) {
		auto record = records.elementAt(i).getValue();

		if (record != nullptr && record->ownerOid == ownerOid)
			oids.add(record->companionOid);
	}

	return oids;
}

bool CompanionManager::ownsCharacter(uint32 accountId, uint64 characterOid, uint32 galaxyId) {
	Reference<Account*> account = AccountManager::getAccount(accountId, true);

	if (account == nullptr)
		return false;

	account->updateCharacters();

	Reference<CharacterList*> list = account->getCharacterList();

	if (list == nullptr)
		return false;

	for (int i = 0; i < list->size(); ++i) {
		CharacterListEntry entry = list->get(i);

		if (entry.getObjectID() == characterOid && (uint32)entry.getGalaxyID() == galaxyId)
			return true;
	}

	return false;
}

bool CompanionManager::shouldReschedule(CreatureObject* companion, int generation) {
	if (companion == nullptr)
		return false;

	Locker guard(&mutex);
	auto record = findRecord(companion->getObjectID());

	return record != nullptr && !record->stowed && record->generation == generation;
}

void CompanionManager::bringBackAlive(CreatureObject* creature) {
	if (creature == nullptr || (!creature->isDead() && !creature->isIncapacitated()))
		return;

	int health = creature->getMaxHAM(CreatureAttribute::HEALTH);
	int action = creature->getMaxHAM(CreatureAttribute::ACTION);
	int mind = creature->getMaxHAM(CreatureAttribute::MIND);

	creature->setHAM(CreatureAttribute::HEALTH, health > 0 ? health : 1, true);
	creature->setHAM(CreatureAttribute::ACTION, action > 0 ? action : 1, true);
	creature->setHAM(CreatureAttribute::MIND, mind > 0 ? mind : 1, true);

	auto ghost = creature->getPlayerObject();

	if (ghost != nullptr) {
		ghost->setCloning(false);
		ghost->removeSuiBoxType(SuiWindowType::CLONE_REQUEST);
		ghost->resetIncapacitationTimes();
	}

	Reference<Task*> incapTask = creature->getPendingTask("incapacitationRecovery");

	if (incapTask != nullptr) {
		incapTask->cancel();
		creature->removePendingTask("incapacitationRecovery");
	}

	if (creature->isFeigningDeath())
		creature->removeFeignedDeath();
	else
		creature->setPosture(CreaturePosture::UPRIGHT, true, true);
}

void CompanionManager::revivePartial(CreatureObject* creature) {
	int health = Math::max(1, creature->getMaxHAM(CreatureAttribute::HEALTH) * kRevivePercent / 100);
	int action = Math::max(1, creature->getMaxHAM(CreatureAttribute::ACTION) * kRevivePercent / 100);
	int mind = Math::max(1, creature->getMaxHAM(CreatureAttribute::MIND) * kRevivePercent / 100);

	creature->setHAM(CreatureAttribute::HEALTH, health, true);
	creature->setHAM(CreatureAttribute::ACTION, action, true);
	creature->setHAM(CreatureAttribute::MIND, mind, true);

	auto ghost = creature->getPlayerObject();

	if (ghost != nullptr) {
		ghost->setCloning(false);
		ghost->removeSuiBoxType(SuiWindowType::CLONE_REQUEST);
	}

	creature->clearCombatState(true);
	creature->setTargetID(0, true);

	if (creature->isFeigningDeath())
		creature->removeFeignedDeath();
	else
		creature->setPosture(CreaturePosture::UPRIGHT, true, true);
}

// A character saved sitting, kneeling, prone or lying down cannot move, attack or
// heal. Nobody is at the keyboard to stand it up, so the controller does.
void CompanionManager::standUp(CreatureObject* companion) {
	if (companion == nullptr || companion->isDead() || companion->isIncapacitated())
		return;

	int posture = companion->getPosture();

	if (posture == CreaturePosture::SITTING || posture == CreaturePosture::LYINGDOWN || posture == CreaturePosture::CROUCHED || posture == CreaturePosture::PRONE)
		companion->setPosture(CreaturePosture::UPRIGHT, true, true);
	else if (posture == CreaturePosture::KNOCKEDDOWN && companion->isNextActionPast())
		runCommand(companion, "stand", 0, "");
}

bool CompanionManager::placeBeside(CreatureObject* companion, CreatureObject* owner) {
	if (companion == nullptr || owner == nullptr || !companion->isLockedByCurrentThread())
		return false;

	Zone* zone = nullptr;
	ManagedReference<CellObject*> cell;
	float x = 0.f;
	float y = 0.f;
	float z = 0.f;
	float heading = 0.f;

	{
		Locker ownerLock(owner, companion);

		zone = owner->getZone();

		if (zone == nullptr || zone->isSpaceZone())
			return false;

		heading = owner->getDirection()->getRadians();
		x = owner->getPositionX() - Math::sin(heading) * kFollowGap;
		y = owner->getPositionY() - Math::cos(heading) * kFollowGap;

		ManagedReference<SceneObject*> parent = owner->getParent().get();

		if (parent != nullptr && parent->isCellObject()) {
			cell = cast<CellObject*>(parent.get());
			z = owner->getPositionZ();
		}
	}

	if (cell == nullptr && zone != nullptr)
		// The floor at the owner's height. The form without a height drops a ray
		// from the sky and returns the top of whatever is there, so a companion
		// called beside a building was placed on its roof.
		z = CollisionManager::getWorldFloorCollision(x, y, owner->getWorldPositionZ(), zone, false);

	companion->initializePosition(x, z, y);
	companion->setDirection(heading);
	companion->setMovementCounter(0);
	companion->setCurrentSpeed(0.f);
	companion->updateLocomotion();

	if (cell != nullptr) {
		if (companion->getParent().get() != cell) {
			if (!cell->transferObject(companion, -1, true))
				return false;
		} else {
			companion->setPosition(x, z, y);
			companion->incrementMovementCounter();
			companion->updateZoneWithParent(cell, false, true);
		}

		return companion->getZone() != nullptr;
	}

	if (companion->getParent() != nullptr || companion->getZone() == nullptr) {
		if (!zone->transferObject(companion, -1, true))
			return false;
	} else {
		companion->setPosition(x, z, y);
		companion->incrementMovementCounter();
		companion->updateZone(false, true);
	}

	return companion->getZone() != nullptr;
}

void CompanionManager::teleportBeside(CreatureObject* companion, CreatureObject* owner) {
	placeBeside(companion, owner);
}

bool CompanionManager::dismissLocked(CreatureObject* companion) {
	if (companion == nullptr)
		return false;

	uint64 oid = companion->getObjectID();
	auto ghost = companion->getPlayerObject();
	bool wasControlled = ghost != nullptr && ghost->isServerControlled();

	// leaveGroup drops this lock. Mark the oid and clear the flag first so a
	// second dismiss or stow that acquires the lock returns without unloading again.
	if (!beginDismissing(oid))
		return false;

	struct DismissingScope {
		CompanionManager* manager;
		uint64 oid;
		~DismissingScope() {
			manager->endDismissing(oid);
		}
	} dismissingScope{this, oid};

	if (ghost != nullptr)
		ghost->setServerControlled(false);

	Reference<CompanionRecord*> record;
	bool stowed = false;

	{
		Locker guard(&mutex);
		record = takeRecord(oid);

		if (record != nullptr) {
			stowed = record->stowed;

			if (record->controlTask != nullptr) {
				record->controlTask->cancel();
				record->controlTask = nullptr;
			}
		}
	}

	if (record == nullptr && !wasControlled)
		return false;

	if (!stowed && (companion->isDead() || companion->isIncapacitated()))
		bringBackAlive(companion);

	if (!stowed)
		abortOpenTrade(companion);

	if (!stowed && ghost != nullptr && companion->getZone() != nullptr)
		ghost->unload();

	destroyLoaners(companion);

	if (ghost != nullptr) {
		ghost->removeSuiBoxType(SuiWindowType::CLONE_REQUEST);
		ghost->stopRecoveryEvent();
		ghost->setOffline();
		ghost->setServerControlled(false);
	}

	auto zoneServer = companion->getZoneServer();

	if (zoneServer != nullptr)
		zoneServer->updateObjectToDatabase(companion);

	return true;
}

bool CompanionManager::dismissCompanion(CreatureObject* companion) {
	if (companion == nullptr)
		return false;

	if (companion->isLockedByCurrentThread())
		return dismissLocked(companion);

	Locker lock(companion);

	return dismissLocked(companion);
}

void CompanionManager::stowLocked(CreatureObject* companion) {
	if (companion == nullptr)
		return;

	uint64 oid = companion->getObjectID();

	{
		Locker guard(&mutex);
		auto record = findRecord(oid);

		if (record == nullptr || record->stowed)
			return;
	}

	if (!beginDismissing(oid))
		return;

	struct DismissingScope {
		CompanionManager* manager;
		uint64 oid;
		~DismissingScope() {
			manager->endDismissing(oid);
		}
	} dismissingScope{this, oid};

	{
		Locker guard(&mutex);
		auto record = findRecord(oid);

		if (record == nullptr || record->stowed)
			return;

		record->generation++;
		record->stowed = true;
		record->moving = false;
		record->pathFailing = false;

		if (record->path != nullptr) {
			delete record->path;
			record->path = nullptr;
		}

		if (record->controlTask != nullptr) {
			record->controlTask->cancel();
			record->controlTask = nullptr;
		}
	}

	if (companion->isDead() || companion->isIncapacitated())
		bringBackAlive(companion);

	abortOpenTrade(companion);

	auto ghost = companion->getPlayerObject();

	if (ghost != nullptr && companion->getZone() != nullptr)
		ghost->unload();

	destroyLoaners(companion);

	if (ghost != nullptr) {
		ghost->removeSuiBoxType(SuiWindowType::CLONE_REQUEST);
		ghost->stopRecoveryEvent();
		ghost->setOffline();
	}

	auto zoneServer = companion->getZoneServer();

	if (zoneServer != nullptr)
		zoneServer->updateObjectToDatabase(companion);
}

void CompanionManager::dismissForOwner(CreatureObject* owner) {
	if (owner == nullptr)
		return;

	Vector<uint64> oids;

	{
		Locker guard(&mutex);
		oids = oidsForOwner(owner->getObjectID());
	}

	auto zoneServer = owner->getZoneServer();

	for (int i = 0; i < oids.size(); ++i) {
		ManagedReference<SceneObject*> object = zoneServer != nullptr ? zoneServer->getObject(oids.get(i)) : nullptr;
		CreatureObject* companion = object != nullptr ? object->asCreatureObject() : nullptr;

		if (companion == nullptr) {
			Locker guard(&mutex);
			takeRecord(oids.get(i));
			continue;
		}

		if (owner->isLockedByCurrentThread()) {
			Locker clock(companion, owner);
			dismissLocked(companion);
		} else {
			Locker lock(companion);
			dismissLocked(companion);
		}
	}
}

void CompanionManager::dismissAll() {
	Vector<uint64> oids;

	{
		Locker guard(&mutex);

		for (int i = 0; i < records.size(); ++i)
			oids.add(records.elementAt(i).getKey());
	}

	auto zoneServer = ServerCore::getZoneServer();

	for (int i = 0; i < oids.size(); ++i) {
		ManagedReference<SceneObject*> object = zoneServer != nullptr ? zoneServer->getObject(oids.get(i)) : nullptr;
		CreatureObject* companion = object != nullptr ? object->asCreatureObject() : nullptr;

		if (companion != nullptr)
			dismissCompanion(companion);
		else {
			Locker guard(&mutex);
			takeRecord(oids.get(i));
		}
	}
}

void CompanionManager::dismissIfLeavingZone(SceneObject* sceneObject, const String& newTerrainName) {
	if (sceneObject == nullptr || !sceneObject->isPlayerCreature())
		return;

	CreatureObject* creature = sceneObject->asCreatureObject();

	if (creature == nullptr)
		return;

	auto ghost = creature->getPlayerObject();

	if (ghost == nullptr || ghost->isServerControlled())
		return;

	Zone* zone = creature->getZone();

	if (zone == nullptr || zone->getZoneName() == newTerrainName)
		return;

	dismissForOwner(creature);
}

void CompanionManager::stowCompanions(CreatureObject* owner) {
	if (owner == nullptr)
		return;

	Vector<uint64> oids;

	{
		Locker guard(&mutex);

		for (int i = 0; i < records.size(); ++i) {
			auto record = records.elementAt(i).getValue();

			if (record != nullptr && record->ownerOid == owner->getObjectID() && !record->stowed)
				oids.add(record->companionOid);
		}
	}

	auto zoneServer = owner->getZoneServer();

	for (int i = 0; i < oids.size(); ++i) {
		ManagedReference<SceneObject*> object = zoneServer != nullptr ? zoneServer->getObject(oids.get(i)) : nullptr;
		CreatureObject* companion = object != nullptr ? object->asCreatureObject() : nullptr;

		if (companion == nullptr)
			continue;

		if (owner->isLockedByCurrentThread()) {
			Locker clock(companion, owner);
			stowLocked(companion);
		} else {
			Locker lock(companion);
			stowLocked(companion);
		}
	}
}

void CompanionManager::startTask(CompanionRecord* record, CreatureObject* companion, CreatureObject* owner) {
	if (record == nullptr || companion == nullptr || owner == nullptr)
		return;

	Reference<CompanionControlTask*> task = new CompanionControlTask(companion, owner, record->generation);
	record->controlTask = task;
	task->schedule(kTickMs);
}

void CompanionManager::restoreStowedCompanions(CreatureObject* owner) {
	if (owner == nullptr || owner->isRidingMount())
		return;

	auto ownerGhost = owner->getPlayerObject();

	if (ownerGhost == nullptr || ownerGhost->isServerControlled() || !ownerGhost->isOnline())
		return;

	if (owner->getZone() == nullptr || owner->getZone()->isSpaceZone())
		return;

	Vector<uint64> oids;

	{
		Locker guard(&mutex);

		for (int i = 0; i < records.size(); ++i) {
			auto record = records.elementAt(i).getValue();

			if (record != nullptr && record->ownerOid == owner->getObjectID() && record->stowed)
				oids.add(record->companionOid);
		}
	}

	auto zoneServer = owner->getZoneServer();

	for (int i = 0; i < oids.size(); ++i) {
		ManagedReference<SceneObject*> object = zoneServer != nullptr ? zoneServer->getObject(oids.get(i)) : nullptr;
		CreatureObject* companion = object != nullptr ? object->asCreatureObject() : nullptr;

		if (companion == nullptr) {
			Locker guard(&mutex);
			takeRecord(oids.get(i));
			continue;
		}

		if (isDismissing(oids.get(i)))
			continue;

		{
			Locker lock(companion);

			if (companion->getClient() != nullptr || (companion->getZone() != nullptr)) {
				dismissLocked(companion);
				continue;
			}

			if (companion->isDead() || companion->isIncapacitated())
				bringBackAlive(companion);

			if (!placeBeside(companion, owner))
				continue;

			auto ghost = companion->getPlayerObject();

			if (ghost == nullptr)
				continue;

			ghost->markServerControlledOnline();
			standUp(companion);

			Locker guard(&mutex);
			auto record = findRecord(companion->getObjectID());

			if (record == nullptr)
				continue;

			record->stowed = false;
			record->generation++;
			record->moving = false;
			record->pathFailing = false;
			// Stowing unloaded the character, which stored its pets.
			record->petTargetId = 0;
			record->petOrderWait = 0;
			record->petCallWait = kPetCallRetryTicks;
			startTask(record, companion, owner);
		}

		tryJoinOwnerGroup(owner, companion);
		callBestPet(companion);
	}
}

void CompanionManager::tryJoinOwnerGroup(CreatureObject* owner, CreatureObject* companion) {
	if (owner == nullptr || companion == nullptr)
		return;

	if (!owner->isOnline() || !companion->isOnline())
		return;

	if (owner->getZone() == nullptr || companion->getZone() == nullptr)
		return;

	ManagedReference<GroupObject*> memberGroup = companion->getGroup();

	if (memberGroup != nullptr) {
		bool withOwner = false;

		{
			Locker groupLock(memberGroup);
			withOwner = memberGroup->hasMember(owner);
		}

		if (withOwner)
			return;

		Locker lock(companion);
		memberGroup = companion->getGroup();

		if (memberGroup != nullptr)
			GroupManager::instance()->leaveGroup(memberGroup, companion);
	}

	ManagedReference<GroupObject*> ownerGroup = owner->getGroup();

	if (ownerGroup != nullptr) {
		Locker groupLock(ownerGroup);

		if (ownerGroup->getLeaderID() != owner->getObjectID() || ownerGroup->getGroupSize() >= 20)
			return;
	}

	{
		Locker lock(companion);
		companion->updateGroupInviterID(owner->getObjectID(), false);
	}

	GroupManager::instance()->joinGroup(companion);
}

String CompanionManager::spawnCompanion(CreatureObject* owner, uint64 characterOid, CreatureObject*& outCompanion) {
	outCompanion = nullptr;

	if (owner == nullptr || !owner->isPlayerCreature())
		return "invalid owner";

	auto ownerGhost = owner->getPlayerObject();

	if (ownerGhost == nullptr || ownerGhost->isServerControlled())
		return "invalid owner";

	if (owner->getObjectID() == characterOid)
		return "the owner itself";

	Zone* ownerZone = owner->getZone();

	if (ownerZone == nullptr || ownerZone->isSpaceZone())
		return "owner not in a ground zone";

	// Companions are put away while their owner rides. Calling one from the
	// saddle would put it in the world for a tick before it is stowed.
	if (owner->isRidingMount())
		return "dismount before calling a companion";

	auto zoneServer = owner->getZoneServer();

	if (zoneServer == nullptr)
		return "invalid owner";

	{
		Locker guard(&mutex);

		if (findRecord(characterOid) != nullptr || dismissing.contains(characterOid))
			return "already called";

		if (countForOwner(owner->getObjectID()) >= maxCompanionsPerOwner())
			return "per-owner cap reached";
	}

	ManagedReference<SceneObject*> object = zoneServer->getObject(characterOid, true);

	if (object == nullptr || !object->isPlayerCreature())
		return "character not found";

	CreatureObject* companion = object->asCreatureObject();
	auto ghost = companion != nullptr ? companion->getPlayerObject() : nullptr;

	if (companion == nullptr || ghost == nullptr)
		return "character not found";

	if (ghost->getAccountID() != ownerGhost->getAccountID())
		return "different account";

	if (!ownsCharacter(ownerGhost->getAccountID(), characterOid, zoneServer->getGalaxyID()))
		return "character not found";

	// A link-dead character's client is the dead session its logout left behind
	// (PlayerDisconnectEvent marks it link dead before disconnect() could clear
	// it): nobody is playing it.
	auto playedByClient = [&]() {
		return companion->getClient() != nullptr && !ghost->isLinkDead();
	};

	if (playedByClient())
		return "already in the world or has a client";

	{
		Locker lock(companion);

		if (playedByClient())
			return "already in the world or has a client";

		// A character logged off outside a safe area stays in the world, link
		// dead, for Core3.PlayerObject.LinkDeadDelay (3 minutes). Its player has
		// left, so finish that logout now and drop the dead session. unload()
		// drops this lock in leaveGroup: the dismissing mark refuses a second
		// call meanwhile.
		if (ghost->isLinkDead() && !ghost->isServerControlled()) {
			if (!beginDismissing(characterOid))
				return "already called";

			if (companion->getZone() != nullptr)
				ghost->unload();

			ghost->setOffline();

			ManagedReference<ZoneClientSession*> staleClient = companion->getClient();

			if (staleClient != nullptr) {
				staleClient->closeConnection(false, true);
				companion->setClient(nullptr);
			}

			endDismissing(characterOid);

			if (companion->getClient() != nullptr)
				return "already in the world or has a client";
		}

		if (companion->getZone() != nullptr)
			return "already in the world or has a client";

		if (companion->isDead() || companion->isIncapacitated())
			bringBackAlive(companion);

		if (!placeBeside(companion, owner))
			return "could not place companion";

		ghost->markServerControlledOnline();
		standUp(companion);
	}

	bool accepted = false;

	{
		Locker guard(&mutex);

		if (findRecord(characterOid) != nullptr || countForOwner(owner->getObjectID()) >= maxCompanionsPerOwner()) {
			accepted = false;
		} else {
			Reference<CompanionRecord*> record = new CompanionRecord();
			record->companionOid = characterOid;
			record->ownerOid = owner->getObjectID();
			record->mode = "follow";
			record->stance = "assist";
			record->range = kDefaultRange;
			record->generation = 1;
			records.put(characterOid, record);
			startTask(record, companion, owner);
			accepted = true;
		}
	}

	if (!accepted) {
		dismissCompanion(companion);
		return "per-owner cap reached";
	}

	tryJoinOwnerGroup(owner, companion);

	if (companion->isLockedByCurrentThread()) {
		destroyLoaners(companion);
	} else {
		Locker loanerLock(companion);
		destroyLoaners(companion);
	}

	callBestPet(companion);
	outCompanion = companion;

	return "";
}

void CompanionManager::handleDeath(CreatureObject* player, TangibleObject* attacker) {
	if (player == nullptr)
		return;

	auto apply = [&]() {
		player->clearCombatState(true);
		player->clearDots();
		player->clearQueueActions(false);

		if (player->isFeigningDeath())
			player->removeFeignedDeath();

		player->setPosture(CreaturePosture::DEAD, true, true);
		player->updateTimeOfDeath();

		ThreatMap* threatMap = player->getThreatMap();

		if (threatMap != nullptr)
			threatMap->removeAll(true);

		CombatManager::instance()->freeDuelList(player, false);
		player->setTargetID(0, true);
		player->dropFromDefenderLists();
		player->clearBuffs(true, false);

		auto ghost = player->getPlayerObject();

		if (ghost != nullptr) {
			ghost->removeSuiBoxType(SuiWindowType::CLONE_REQUEST);
			ghost->resetIncapacitationTimes();
			ghost->setCloning(false);
		}

		Reference<Task*> incapTask = player->getPendingTask("incapacitationRecovery");

		if (incapTask != nullptr) {
			incapTask->cancel();
			player->removePendingTask("incapacitationRecovery");
		}
	};

	if (player->isLockedByCurrentThread())
		apply();
	else {
		Locker lock(player);
		apply();
	}

	if (attacker == nullptr || attacker == player)
		return;

	auto removeDefender = [&]() {
		auto defenders = attacker->getDefenderList();

		if (defenders != nullptr && defenders->contains(player))
			attacker->removeDefender(player);

		defenders = attacker->getDefenderList();

		if (defenders != nullptr && defenders->size() == 0)
			attacker->clearCombatState(false);
	};

	if (attacker->isLockedByCurrentThread())
		removeDefender();
	else if (player->isLockedByCurrentThread()) {
		Locker clock(attacker, player);
		removeDefender();
	} else {
		Locker lock(attacker);
		removeDefender();
	}
}

int CompanionManager::runCommand(CreatureObject* creature, const String& commandName, uint64 targetId, const UnicodeString& args) {
	if (creature == nullptr || commandName.isEmpty())
		return QueueCommand::GENERALERROR;

	auto zoneServer = creature->getZoneServer();

	if (zoneServer == nullptr)
		return QueueCommand::GENERALERROR;

	auto objectController = zoneServer->getObjectController();

	if (objectController == nullptr)
		return QueueCommand::GENERALERROR;

	const QueueCommand* queueCommand = objectController->getQueueCommand(commandName);

	if (queueCommand == nullptr)
		return QueueCommand::GENERALERROR;

	const String& characterAbility = queueCommand->getCharacterAbility();

	if (characterAbility.length() > 1) {
		auto ghost = creature->getPlayerObject();

		if (ghost == nullptr || !ghost->hasAbility(characterAbility))
			return QueueCommand::GENERALERROR;
	}

	if (queueCommand->getCommandGroup() == 0xe1c9a54a && queueCommand->getQueueCommandName() != "attack")
		return QueueCommand::GENERALERROR;

	if (queueCommand->requiresAdmin())
		return QueueCommand::GENERALERROR;

	auto combatCommand = dynamic_cast<const CombatQueueCommand*>(queueCommand);

	if (combatCommand != nullptr) {
		auto weapon = creature->getWeapon();

		if (weapon == nullptr || (combatCommand->getWeaponType() & weapon->getWeaponBitmask()) == 0)
			return QueueCommand::INVALIDWEAPON;
	}

	for (int i = 0; i < queueCommand->getSkillModSize(); ++i) {
		String skillMod;
		int value = queueCommand->getSkillMod(i, skillMod);
		creature->addSkillMod(SkillModManager::ABILITYBONUS, skillMod, value, false);
	}

	auto removeAbilityBonus = [&]() {
		for (int i = 0; i < queueCommand->getSkillModSize(); ++i) {
			String skillMod;
			int value = queueCommand->getSkillMod(i, skillMod);
			creature->addSkillMod(SkillModManager::ABILITYBONUS, skillMod, -value, false);
		}
	};

	int errorNumber = QueueCommand::GENERALERROR;

	// The bonus must come off even when the command throws, or the next save
	// would keep it on the character.
	try {
		errorNumber = queueCommand->doQueueCommand(creature, targetId, args);
	} catch (...) {
		removeAbilityBonus();
		throw;
	}

	removeAbilityBonus();

	if (errorNumber != QueueCommand::SUCCESS) {
		queueCommand->onFail(0, creature, (uint32)errorNumber);
		return errorNumber;
	}

	float duration = 0.f;

	if (queueCommand->getDefaultPriority() != QueueCommand::IMMEDIATE)
		duration = queueCommand->getCommandDuration(creature, args);

	queueCommand->onComplete(0, creature, duration);

	// Action counter 0 makes CommandQueue::clearQueueAction drop the duration.
	// Pace non-immediate commands the way CommandQueue::handleRunningState does.
	if (queueCommand->getDefaultPriority() != QueueCommand::IMMEDIATE) {
		Time* nextActionTime = creature->getNextActionTime();

		if (nextActionTime != nullptr) {
			nextActionTime->updateToCurrentTime();

			if (duration > 0.f)
				nextActionTime->addMiliTime((uint64)(duration * 1000.f));
		}
	}

	return QueueCommand::SUCCESS;
}

bool CompanionManager::validAttackTarget(CreatureObject* companion, SceneObject* target) {
	if (companion == nullptr || target == nullptr || target == companion)
		return false;

	if (target->isPlayerCreature())
		return false;

	auto tangible = target->asTangibleObject();

	if (tangible == nullptr)
		return false;

	if (target->isCreatureObject()) {
		auto creature = target->asCreatureObject();

		if (creature == nullptr || creature->isDead() || creature->isIncapacitated())
			return false;
	} else if (tangible->isDestroyed()) {
		return false;
	}

	return tangible->isAttackableBy(companion);
}

bool CompanionManager::fightingParty(CreatureObject* companion, SceneObject* target, const Vector3& ownerWorld, const SortedVector<uint64>& party) {
	if (!validAttackTarget(companion, target))
		return false;

	float reach = engageRange();

	if (target->getWorldPosition().squaredDistanceTo(ownerWorld) > reach * reach)
		return false;

	auto defenders = target->asTangibleObject()->getDefenderList();

	if (defenders == nullptr)
		return false;

	for (int i = 0; i < defenders->size(); ++i) {
		ManagedReference<SceneObject*> defender = defenders->getSafe(i);

		if (defender != nullptr && party.contains(defender->getObjectID()))
			return true;
	}

	return false;
}

void CompanionManager::dropStaleDefenders(CreatureObject* companion, const Vector3& ownerWorld, const SortedVector<uint64>& party) {
	if (companion == nullptr)
		return;

	auto defenders = companion->getDefenderList();
	float reach = engageRange();

	if (defenders != nullptr) {
		for (int i = defenders->size() - 1; i >= 0; --i) {
			ManagedReference<SceneObject*> defender = defenders->getSafe(i);
			bool keep = false;

			if (defender != nullptr && defender->isPlayerCreature()) {
				// Companions do not fight players, but one attacking the companion
				// stays a defender while it is alive and near.
				auto player = defender->asCreatureObject();
				keep = player != nullptr && !player->isDead() && defender->getWorldPosition().squaredDistanceTo(ownerWorld) <= reach * reach;
			} else {
				keep = fightingParty(companion, defender, ownerWorld, party);
			}

			if (!keep)
				companion->removeDefender(defender);
		}
	}

	if (companion->isInCombat() && (defenders == nullptr || defenders->size() == 0))
		companion->clearCombatState(false);
}

void CompanionManager::dropDeadDefenders(CreatureObject* player) {
	if (player == nullptr)
		return;

	// CreatureManager::notifyDestruction removes a dead NPC from its killer's
	// defender list only, and empties the NPC's own list before
	// dropFromDefenderLists could walk it. Everyone else who fought it keeps
	// the corpse as a defender and stays in combat. When the list empties,
	// removeDefender leaves combat.
	auto defenders = player->getDefenderList();

	if (defenders == nullptr)
		return;

	for (int i = defenders->size() - 1; i >= 0; --i) {
		ManagedReference<SceneObject*> defender = defenders->getSafe(i);

		if (defender == nullptr || !defender->isCreatureObject() || defender->isPlayerCreature())
			continue;

		auto creature = defender->asCreatureObject();

		if (creature != nullptr && creature->isDead())
			player->removeDefender(defender);
	}
}

bool CompanionManager::healthBelow(CreatureObject* creature, int thresholdPercent) {
	if (creature == nullptr || thresholdPercent <= 0 || creature->isDead() || creature->isIncapacitated())
		return false;

	int maxHealth = creature->getMaxHAM(CreatureAttribute::HEALTH);

	if (maxHealth <= 0)
		return false;

	float percent = (100.f * creature->getHAM(CreatureAttribute::HEALTH)) / (float)maxHealth;

	return percent < (float)thresholdPercent;
}

bool CompanionManager::tryHeal(CreatureObject* companion, CreatureObject* patient, const Vector<String>& heals) {
	if (companion == nullptr || patient == nullptr)
		return false;

	for (int i = 0; i < heals.size(); ++i) {
		int result = runCommand(companion, heals.get(i), patient->getObjectID(), "");

		if (result == QueueCommand::SUCCESS)
			return true;
	}

	return false;
}

int CompanionManager::assist(CreatureObject* companion, const String& stance, const Vector<String>& rotation, float range, float rangeToTarget, uint64 targetId) {
	if (companion == nullptr)
		return ATTACK_NONE;

	if (stance != "assist") {
		if (companion->getTargetID() != 0)
			companion->setTargetID(0, true);

		if (companion->getCommandQueueSize() > 0)
			companion->clearQueueActions(false);

		return ATTACK_NONE;
	}

	if (targetId == 0) {
		if (companion->getTargetID() != 0)
			companion->setTargetID(0, true);

		return ATTACK_NONE;
	}

	if (companion->getTargetID() != targetId)
		companion->setTargetID(targetId, true);

	if (rangeToTarget > range)
		return ATTACK_OUT_OF_RANGE;

	if (!companion->isNextActionPast() || companion->getCommandQueueSize() != 0)
		return ATTACK_WAITING;

	bool fired = false;

	for (int i = 0; i < rotation.size(); ++i) {
		if (runCommand(companion, rotation.get(i), targetId, "") == QueueCommand::SUCCESS) {
			fired = true;
			break;
		}
	}

	// A refused special must not block the plain attack. doRecovery only
	// auto-attacks once the creature is already in combat. runCommand stamps
	// the weapon delay; executeObjectControllerAction would discard it.
	if (!fired)
		return runCommand(companion, "attack", targetId, "");

	return QueueCommand::SUCCESS;
}

void CompanionManager::moveCompanion(CreatureObject* companion, CompanionRecord* record, const Vector3& goalLocal, CellObject* goalCell, Zone* zone, float speed, bool forceStop) {
	if (companion == nullptr || record == nullptr)
		return;

	if (forceStop || speed <= 0.05f) {
		if (record->moving || companion->getCurrentSpeed() > 0.1f) {
			companion->setCurrentSpeed(0.f);
			companion->updateLocomotion();
			companion->incrementMovementCounter();

			ManagedReference<SceneObject*> parent = companion->getParent().get();

			if (parent != nullptr && parent->isCellObject())
				companion->updateZoneWithParent(parent, true, true);
			else
				companion->updateZone(true, true);
		}

		record->moving = false;
		record->pathFailing = false;

		if (record->path != nullptr) {
			delete record->path;
			record->path = nullptr;
		}

		return;
	}

	bool wantsNewPath = record->path == nullptr || record->pathGoal.squaredDistanceTo(goalLocal) > (1.5f * 1.5f) || (record->path->size() > 0 && record->path->get(record->path->size() - 1).getCell() != goalCell);

	// A path search is a navmesh query made with the companion locked, and the
	// goal is a moving player. Search at most twice a second and walk the path
	// in hand meanwhile; the first search for a new record is not delayed.
	if (wantsNewPath && record->pathSearched && record->lastPathSearch.miliDifference() < kRepathMs)
		wantsNewPath = false;

	if (wantsNewPath) {
		record->pathSearched = true;
		record->lastPathSearch.updateToCurrentTime();

		if (record->path != nullptr) {
			delete record->path;
			record->path = nullptr;
		}

		WorldCoordinates start(companion);
		WorldCoordinates end(goalLocal, goalCell);
		record->path = PathFinderManager::instance()->findPath(start, end, zone);
		record->pathGoal = goalLocal;

		if (record->path != nullptr && record->path->size() >= 2)
			PathFinderManager::instance()->filterPastPoints(record->path, companion);
	}

	if (record->path == nullptr || record->path->size() < 2) {
		if (!record->pathFailing) {
			record->pathFailing = true;
			record->pathFailedSince.updateToCurrentTime();
		}

		return;
	}

	record->pathFailing = false;
	WorldCoordinates next = record->path->get(1);
	CellObject* nextCell = next.getCell();
	ManagedReference<SceneObject*> currentParent = companion->getParent().get();
	uint64 currentParentId = (currentParent != nullptr && currentParent->isCellObject()) ? currentParent->getObjectID() : 0;
	uint64 nextParentId = nextCell != nullptr ? nextCell->getObjectID() : 0;
	Vector3 currentPosition = companion->getPosition();

	if (currentParentId != nextParentId && nextParentId > 0 && nextCell != nullptr) {
		ManagedReference<SceneObject*> cellParent = nextCell->getParent().get();

		if (cellParent != nullptr)
			currentPosition = PathFinderManager::transformToModelSpace(currentPosition, cellParent);
	}

	float dx = next.getX() - currentPosition.getX();
	float dy = next.getY() - currentPosition.getY();
	float distance = Math::sqrt(dx * dx + dy * dy);
	float step = speed * (kTickMs / 1000.f);
	Vector3 newPosition;
	bool reached = false;

	if (distance <= step || distance < 0.05f) {
		newPosition.setX(next.getX());
		newPosition.setY(next.getY());
		reached = true;
	} else if (currentParentId == nextParentId) {
		newPosition.setX(currentPosition.getX() + step * dx / distance);
		newPosition.setY(currentPosition.getY() + step * dy / distance);
	} else {
		newPosition.setX(next.getX());
		newPosition.setY(next.getY());
		reached = true;
	}

	if (nextCell == nullptr && zone != nullptr)
		// The floor at the companion's own height, not the highest surface above it.
		newPosition.setZ(CollisionManager::getWorldFloorCollision(newPosition.getX(), newPosition.getY(), companion->getWorldPositionZ(), zone, false));
	else
		newPosition.setZ(next.getZ());

	if (distance > 0.05f) {
		float directionAngle = atan2(dy, dx);
		directionAngle = (float)(M_PI / 2.0) - directionAngle;

		if (directionAngle < 0) {
			float adjusted = (float)M_PI + directionAngle;
			directionAngle = (float)M_PI + adjusted;
		}

		companion->setDirection(directionAngle);
	}

	companion->setCurrentSpeed(speed);
	companion->updateLocomotion();
	companion->incrementMovementCounter();
	companion->setPosition(newPosition.getX(), newPosition.getZ(), newPosition.getY());

	if (nextCell != nullptr && nextCell->getParent().get() != nullptr)
		companion->updateZoneWithParent(nextCell, true, true);
	else
		companion->updateZone(true, true);

	record->moving = true;

	if (reached)
		record->path->remove(1);
}

void CompanionManager::runControl(CompanionControlTask* task) {
	if (task == nullptr)
		return;

	ManagedReference<CreatureObject*> companion = task->companion.get();
	ManagedReference<CreatureObject*> owner = task->owner.get();
	bool keepRunning = false;
	bool lostZone = false;

	if (companion == nullptr || owner == nullptr) {
		if (companion != nullptr)
			dismissCompanion(companion);

		return;
	}

	if (!shouldReschedule(companion, task->generation))
		return;

	bool dismiss = false;
	bool ownerRiding = false;

	{
		Locker ownerLock(owner);
		auto ownerGhost = owner->getPlayerObject();
		Zone* ownerZone = owner->getZone();
		Zone* companionZone = companion->getZone();

		if (ownerGhost == nullptr || ownerGhost->isLinkDead() || !ownerGhost->isOnline())
			dismiss = true;
		else if (owner->isRidingMount())
			ownerRiding = true;
		else if (ownerZone == nullptr || ownerZone->isSpaceZone() || companionZone == nullptr || ownerZone != companionZone)
			dismiss = true;
	}

	if (dismiss) {
		dismissCompanion(companion);
		return;
	}

	Reference<CompanionRecord*> record;
	String mode = "follow";
	String stance = "assist";
	Vector<String> rotation;
	Vector<String> heals;
	Vector<Reference<CompanionAction*> > actions;
	float range = kDefaultRange;
	int healThreshold = 0;

	{
		Locker guard(&mutex);
		record = findRecord(companion->getObjectID());

		if (record == nullptr || record->stowed || record->generation != task->generation)
			return;

		mode = record->mode;
		stance = record->stance;
		rotation = record->rotation;
		heals = record->heals;
		actions = record->actions;
		range = record->range;
		healThreshold = record->healThreshold;
	}

	OwnerView view;

	{
		Locker ownerLock(owner);

		// A corpse the companion killed would keep the owner in combat.
		dropDeadDefenders(owner);

		view.local = owner->getPosition();
		view.world = owner->getWorldPosition();
		view.heading = owner->getDirection()->getRadians();
		view.currentSpeed = owner->getCurrentSpeed();
		view.runSpeed = owner->getRunSpeed();
		view.zone = owner->getZone();
		view.group = owner->getGroup();
		view.targetId = owner->getTargetID();
		view.inCombat = owner->isInCombat();
		view.dead = owner->isDead();
		view.incapacitated = owner->isIncapacitated();

		ManagedReference<SceneObject*> parent = owner->getParent().get();

		if (parent != nullptr && parent->isCellObject())
			view.cell = cast<CellObject*>(parent.get());

		auto defenders = owner->getDefenderList();

		if (defenders != nullptr) {
			for (int i = 0; i < defenders->size(); ++i) {
				auto defender = defenders->get(i);

				if (defender != nullptr)
					view.defenderIds.add(defender->getObjectID());
			}
		}
	}

	// Once in the owner's group, leaving it (a disband, a kick, the owner
	// leaving) dismisses the companion. One never grouped (the owner is in a
	// group someone else leads) is left alone.
	if (view.group != nullptr && companion->getGroup() == view.group.get()) {
		record->inOwnerGroup = true;
	} else if (record->inOwnerGroup) {
		owner->sendSystemMessage(companion->getFirstName() + " has left the group and is dismissed.");
		dismissCompanion(companion);
		return;
	}

	Vector<uint64> memberOids;

	if (view.group != nullptr) {
		Locker groupLock(view.group);

		for (int i = 0; i < view.group->getGroupSize(); ++i) {
			ManagedReference<CreatureObject*> member = view.group->getGroupMember(i);

			if (member != nullptr)
				memberOids.add(member->getObjectID());
		}
	}

	SortedVector<uint64> party;
	party.setNoDuplicateInsertPlan();
	party.put(owner->getObjectID());
	party.put(companion->getObjectID());

	for (int i = 0; i < memberOids.size(); ++i)
		party.put(memberOids.get(i));

	// The group's other players keep a corpse the companion killed too. Once a
	// second is enough; companions sweep their own lists.
	if (memberOids.size() > 0 && ++record->groupSweepTicks >= 10) {
		record->groupSweepTicks = 0;
		auto zoneServer = companion->getZoneServer();

		for (int i = 0; zoneServer != nullptr && i < memberOids.size(); ++i) {
			uint64 memberId = memberOids.get(i);

			if (memberId == owner->getObjectID() || memberId == companion->getObjectID())
				continue;

			ManagedReference<SceneObject*> memberObject = zoneServer->getObject(memberId);
			CreatureObject* member = memberObject != nullptr ? memberObject->asCreatureObject() : nullptr;

			if (member == nullptr || !member->isPlayerCreature())
				continue;

			Locker memberLock(member);
			auto memberGhost = member->getPlayerObject();

			if (memberGhost != nullptr && !memberGhost->isServerControlled() && member->isInCombat())
				dropDeadDefenders(member);
		}
	}

	{
		Locker companionLock(companion);

		if (companion->getZone() == nullptr) {
			// Out of the world without a dismiss: finish the job so the record,
			// the flag and the owner's slot do not linger.
			keepRunning = false;
			lostZone = true;
		} else {
			auto ghost = companion->getPlayerObject();

			if (ghost != nullptr && companion->isDead())
				ghost->removeSuiBoxType(SuiWindowType::CLONE_REQUEST);

			// The owner rides: a companion with a vehicle rides beside them; one
			// without, or one told to stay, is put away as before until the
			// owner dismounts.
			bool riding = companion->isRidingMount();

			if (ownerRiding && !riding && mode != "stay" && immersiveMounts())
				riding = mountVehicle(companion);

			if (ownerRiding && !riding) {
				stowLocked(companion);
				return;
			}

			if (!ownerRiding && riding) {
				storeVehicle(companion);
				riding = companion->isRidingMount();
			} else if (!ownerRiding)
				storeStrayVehicles(companion);

			if (riding) {
				// Move the rider, as a client does: updateZone then moves the
				// vehicle under it (SceneObject::updateVehiclePosition), so the
				// companion's own position, which dismount and its pets use, stays true.
				ManagedReference<CreatureObject*> vehicle = companion->getParent().get().castTo<CreatureObject*>();
				float vehicleSpeed = vehicle != nullptr ? vehicle->getRunSpeed() : companion->getRunSpeed();

				Vector3 goal = view.local;
				float gap = kFollowGap + 3.f;
				goal.setX(view.local.getX() - Math::sin(view.heading) * gap);
				goal.setY(view.local.getY() - Math::cos(view.heading) * gap);

				float ownerDistance = companion->getWorldPosition().distanceTo(view.world);
				bool arrived = ownerDistance <= gap;
				float speed = 0.f;

				if (!arrived) {
					speed = Math::max(view.currentSpeed, 3.f);

					if (ownerDistance > 15.f)
						speed = Math::max(speed, vehicleSpeed);
				}

				moveCompanion(companion, record, goal, nullptr, view.zone, speed, arrived);

				// Too far behind (a slower vehicle), or no path for a while: beside the owner.
				if (ownerDistance > kTeleportDistance || (record->pathFailing && record->pathFailedSince.miliDifference() >= kPathFailMs)) {
					companion->setPosition(goal.getX(), view.world.getZ(), goal.getY());
					companion->incrementMovementCounter();
					companion->updateZone(false, true);
					record->pathFailing = false;
				}
			} else if (companion->isDead() || companion->isIncapacitated()) {
				moveCompanion(companion, record, view.local, view.cell, view.zone, 0.f, true);

				// Force of will, regain consciousness: what it can do while down.
				if (!companion->isDead())
					runActions(companion, owner, record, actions, memberOids, 0);
			} else {
				standUp(companion);

				uint64 attackTargetId = 0;
				float attackDistance = 0.f;
				Vector3 attackLocal;
				CellObject* attackCell = nullptr;
				auto zoneServer = companion->getZoneServer();

				if (stance == "assist" && zoneServer != nullptr) {
					// Selecting something is not attacking it. The owner's target counts
					// only while the owner is in combat; otherwise the companion would
					// charge at whatever the player clicks on to look at.
					// Defender lists keep enemies that fled, leashed or are far away, so
					// only one within the engage range that still fights the owner, the
					// companion or the group is fought.
					ManagedReference<SceneObject*> ownerTarget = view.inCombat ? zoneServer->getObject(view.targetId) : nullptr;
					float reach = engageRange();

					if (!validAttackTarget(companion, ownerTarget) || ownerTarget->getWorldPosition().squaredDistanceTo(view.world) > reach * reach) {
						ownerTarget = nullptr;

						for (int i = 0; i < view.defenderIds.size(); ++i) {
							ManagedReference<SceneObject*> defender = zoneServer->getObject(view.defenderIds.get(i));

							if (fightingParty(companion, defender, view.world, party)) {
								ownerTarget = defender;
								break;
							}
						}
					}

					// Nothing is fighting the owner: defend against what fights the companion.
					if (ownerTarget == nullptr) {
						auto ownDefenders = companion->getDefenderList();

						if (ownDefenders != nullptr) {
							for (int i = 0; i < ownDefenders->size(); ++i) {
								ManagedReference<SceneObject*> defender = ownDefenders->getSafe(i);

								if (fightingParty(companion, defender, view.world, party)) {
									ownerTarget = defender;
									break;
								}
							}
						}
					}

					if (ownerTarget != nullptr) {
						attackTargetId = ownerTarget->getObjectID();
						attackLocal = ownerTarget->getPosition();
						attackDistance = companion->getWorldPosition().distanceTo(ownerTarget->getWorldPosition());

						ManagedReference<SceneObject*> targetParent = ownerTarget->getParent().get();

						if (targetParent != nullptr && targetParent->isCellObject())
							attackCell = cast<CellObject*>(targetParent.get());
					}
				}

				// A player's client sends /peace; a companion has none, so it leaves
				// combat itself once nothing near is fighting the party.
				if (attackTargetId == 0 && companion->isInCombat()) {
					if (++record->idleCombatTicks >= kPeaceTicks) {
						record->idleCombatTicks = 0;
						dropStaleDefenders(companion, view.world, party);
					}
				} else {
					record->idleCombatTicks = 0;
				}

				float ownerDistance = companion->getWorldPosition().distanceTo(view.world);
				bool chase = attackTargetId != 0 && attackDistance > range;

				if (ownerDistance > kTeleportDistance || (record->pathFailing && record->pathFailedSince.miliDifference() >= kPathFailMs)) {
					teleportBeside(companion, owner);
					record->pathFailing = false;
					record->moving = false;

					if (record->path != nullptr) {
						delete record->path;
						record->path = nullptr;
					}
				} else if (chase) {
					moveCompanion(companion, record, attackLocal, attackCell, view.zone, companion->getRunSpeed(), false);
				} else if (attackTargetId != 0) {
					moveCompanion(companion, record, attackLocal, attackCell, view.zone, 0.f, true);
				} else if (mode == "stay") {
					moveCompanion(companion, record, view.local, view.cell, view.zone, 0.f, true);
				} else {
					Vector3 goal = view.local;
					goal.setX(view.local.getX() - Math::sin(view.heading) * kFollowGap);
					goal.setY(view.local.getY() - Math::cos(view.heading) * kFollowGap);

					bool arrived = ownerDistance <= kFollowGap;

					float speed = 0.f;

					if (!arrived) {
						speed = Math::max(view.currentSpeed, companion->getWalkSpeed());

						if (ownerDistance > 8.f)
							speed = Math::max(speed, companion->getRunSpeed());
					}

					moveCompanion(companion, record, goal, view.cell, view.zone, speed, arrived);
				}

				if (record->pathFailing && record->pathFailedSince.miliDifference() >= kPathFailMs) {
					teleportBeside(companion, owner);
					record->pathFailing = false;
				}

				// Profession actions (revive, buffs, openers...) come before heals and attacks.
				bool healed = runActions(companion, owner, record, actions, memberOids, stance == "assist" ? attackTargetId : 0);

				if (!healed && healThreshold > 0 && heals.size() > 0) {
					if (record->healWait > 0) {
						record->healWait--;
					} else {
						record->healWait = 10;

						if (!view.dead && !view.incapacitated && healthBelow(owner, healThreshold))
							healed = tryHeal(companion, owner, heals);

						if (!healed && zoneServer != nullptr) {
							ManagedReference<CreatureObject*> worst;
							float worstPercent = (float)healThreshold;

							for (int i = 0; i < memberOids.size(); ++i) {
								if (memberOids.get(i) == owner->getObjectID() || memberOids.get(i) == companion->getObjectID())
									continue;

								ManagedReference<SceneObject*> memberObject = zoneServer->getObject(memberOids.get(i));
								CreatureObject* member = memberObject != nullptr ? memberObject->asCreatureObject() : nullptr;

								if (member == nullptr || !healthBelow(member, healThreshold))
									continue;

								int maxHealth = member->getMaxHAM(CreatureAttribute::HEALTH);

								if (maxHealth <= 0)
									continue;

								float percent = (100.f * member->getHAM(CreatureAttribute::HEALTH)) / (float)maxHealth;

								if (worst == nullptr || percent < worstPercent) {
									worst = member;
									worstPercent = percent;
								}
							}

							if (worst != nullptr)
								healed = tryHeal(companion, worst, heals);
						}

						if (!healed && healthBelow(companion, healThreshold))
							healed = tryHeal(companion, companion, heals);
					}
				}

				if (!healed) {
					int attackResult = assist(companion, stance, rotation, range, attackDistance, attackTargetId);

					// The wait between swings is not news; keep the last real outcome.
					if (attackResult != ATTACK_WAITING)
						record->lastAttackResult = attackResult;

					record->lastAttackDistance = attackTargetId != 0 ? attackDistance : -1.f;
				}

				// Pets fight what the companion fights, and follow it otherwise.
				orderPets(companion, record, stance == "assist" ? attackTargetId : 0);

				// A refused call (in combat, no-pet area, call cancelled by combat)
				// is tried again every 30 s; callBestPet does nothing if a pet is out.
				if (--record->petCallWait <= 0) {
					record->petCallWait = kPetCallRetryTicks;

					if (!companion->isInCombat() && companion->getPendingTask("call_pet") == nullptr)
						callBestPet(companion);
				}
			}

			keepRunning = true;
		}
	}

	if (lostZone)
		dismissCompanion(companion);

	if (!keepRunning)
		return;

	Locker guard(&mutex);
	auto active = findRecord(companion->getObjectID());

	if (active != nullptr && !active->stowed && active->generation == task->generation && !task->isScheduled())
		task->schedule(kTickMs);
}

// Runs at most one profession action per tick, in priority order: reviving a
// fallen owner or group member, dragging one, abilities for when the companion
// is low or incapacitated, openers on a new target, buffs, buffs the owner asked
// for, and flourishes while performing. Each action waits its interval before it
// is tried again, whether or not the server accepted it, so a refused command
// (a cooldown, a missing kit) does not run every tick. Returns true if one ran.
bool CompanionManager::runActions(CreatureObject* companion, CreatureObject* owner, CompanionRecord* record, const Vector<Reference<CompanionAction*> >& actions,
		const Vector<uint64>& memberOids, uint64 attackTargetId) {
	if (companion == nullptr || owner == nullptr || record == nullptr || actions.size() == 0)
		return false;

	auto zoneServer = companion->getZoneServer();

	if (zoneServer == nullptr)
		return false;

	bool incapacitated = companion->isIncapacitated();

	if (!incapacitated && (!companion->isNextActionPast() || companion->getCommandQueueSize() != 0))
		return false;

	bool inCombat = companion->isInCombat() || attackTargetId != 0;
	bool performing = companion->getActiveSession(SessionFacadeType::ENTERTAINING) != nullptr;
	bool low = inCombat && healthBelow(companion, 40);

	// The owner or a group member who is dead, or down (dead or incapacitated).
	auto findFallen = [&](bool deadOnly, float minDistance) -> uint64 {
		Vector<uint64> candidates;
		candidates.add(owner->getObjectID());

		for (int i = 0; i < memberOids.size(); ++i) {
			uint64 oid = memberOids.get(i);

			if (oid != owner->getObjectID() && oid != companion->getObjectID())
				candidates.add(oid);
		}

		for (int i = 0; i < candidates.size(); ++i) {
			ManagedReference<SceneObject*> object = zoneServer->getObject(candidates.get(i));
			CreatureObject* fallen = object != nullptr ? object->asCreatureObject() : nullptr;

			if (fallen == nullptr || fallen->getZone() != companion->getZone())
				continue;

			bool down = fallen->isDead() || (!deadOnly && fallen->isIncapacitated());

			if (!down)
				continue;

			float distance = companion->getWorldPosition().distanceTo(fallen->getWorldPosition());

			if (distance >= minDistance && distance <= 32.f)
				return fallen->getObjectID();
		}

		return 0;
	};

	static const char* order[] = {"ownerdead", "ownerdown", "incap", "low", "opener", "combat", "peace", "ownerbuff", "performing"};

	for (int step = 0; step < 9; ++step) {
		const String when = order[step];

		uint64 fallenId = 0;

		if (when == "ownerdead") {
			if (incapacitated)
				continue;
			fallenId = findFallen(true, 0.f);
			if (fallenId == 0)
				continue;
		} else if (when == "ownerdown") {
			if (incapacitated)
				continue;
			// Drag only what is out of reach; a body at the companion's feet needs no dragging.
			fallenId = findFallen(false, 8.f);
			if (fallenId == 0)
				continue;
		} else if (when == "incap") {
			if (!incapacitated)
				continue;
		} else if (incapacitated) {
			continue;
		} else if (when == "low") {
			if (!low)
				continue;
		} else if (when == "opener") {
			if (attackTargetId == 0)
				continue;
		} else if (when == "combat") {
			if (!inCombat)
				continue;
		} else if (when == "peace") {
			if (inCombat || performing)
				continue;
		} else if (when == "ownerbuff") {
			if (record->ownerBuffUntil.isPast() || inCombat || owner->isInCombat())
				continue;
		} else if (when == "performing") {
			if (!performing || inCombat)
				continue;
		}

		for (int i = 0; i < actions.size(); ++i) {
			CompanionAction* action = actions.get(i);

			if (action == nullptr || action->when != when || !action->nextTry.isPast())
				continue;

			uint64 targetId = companion->getObjectID();

			if (action->target == "enemy")
				targetId = attackTargetId;
			else if (action->target == "owner")
				targetId = owner->getObjectID();

			if (fallenId != 0)
				targetId = fallenId;

			if (targetId == 0)
				continue;

			action->nextTry.updateToCurrentTime();
			action->nextTry.addMiliTime(Math::max(1000, action->intervalMs));

			int result = runCommand(companion, action->command, targetId, UnicodeString(action->args));

			if (result == QueueCommand::SUCCESS) {
				// A requested owner buff runs once per request.
				if (when == "ownerbuff") {
					action->nextTry = record->ownerBuffUntil;
					action->nextTry.addMiliTime(1000);
				}

				return true;
			}
		}
	}

	return false;
}

// A Creature Handler companion brings its best creature pet: the highest level
// adult pet on its datapad that its skills let it call. PetControlDevice::callObject
// does the rest, with every check and delay a player's call has. Pets whose call
// would open a window (the pet-fix dialog, the mount growth-arrest dialog) are
// skipped: nobody is at the companion's keyboard to answer it.
void CompanionManager::callBestPet(CreatureObject* companion) {
	if (companion == nullptr)
		return;

	Reference<CreatureObject*> companionRef = companion;

	Core::getTaskManager()->executeTask([companionRef] () {
		Locker locker(companionRef);

		auto ghost = companionRef->getPlayerObject();

		if (ghost == nullptr || !ghost->isServerControlled() || companionRef->getZone() == nullptr)
			return;

		for (int i = 0; i < ghost->getActivePetsSize(); ++i) {
			ManagedReference<AiAgent*> active = ghost->getActivePet(i);

			if (active != nullptr && active->isCreature())
				return;
		}

		Reference<SceneObject*> datapad = companionRef->getSlottedObject("datapad");

		if (datapad == nullptr)
			return;

		bool handler = companionRef->hasSkill("outdoors_creaturehandler_novice");
		int levelBudget = handler ? companionRef->getSkillMod("tame_level") : 10;
		bool aggro = handler && companionRef->getSkillMod("tame_aggro") > 0;

		ManagedReference<PetControlDevice*> best;
		ManagedReference<Creature*> bestPet;

		for (int i = 0; i < datapad->getContainerObjectsSize(); ++i) {
			ManagedReference<SceneObject*> object = datapad->getContainerObject(i);

			if (object == nullptr || !object->isPetControlDevice())
				continue;

			ManagedReference<PetControlDevice*> device = cast<PetControlDevice*>(object.get());

			if (device == nullptr || device->getPetType() != PetManager::CREATUREPET)
				continue;

			ManagedReference<TangibleObject*> controlled = device->getControlledObject();

			if (controlled == nullptr || !controlled->isCreature())
				continue;

			ManagedReference<Creature*> pet = cast<Creature*>(controlled.get());

			if (pet == nullptr || pet->getCreatureTemplate() == nullptr || device->getVitality() <= 0)
				continue;

			int adultLevel = pet->getAdultLevel();

			if (pet->getLevel() < adultLevel || adultLevel > levelBudget || (pet->isVicious() && !aggro))
				continue;

			if (!device->isValidPet(pet))
				continue;

			if (bestPet == nullptr || pet->getLevel() > bestPet->getLevel()) {
				best = device;
				bestPet = pet;
			}
		}

		if (best == nullptr || bestPet == nullptr)
			return;

		Locker crossLocker(bestPet, companionRef);
		Locker controlLocker(best);

		best->callObject(companionRef);
	}, "CompanionCallPetLambda");
}

// Pets act on the last command on their control device: only ATTACK and GUARD
// fight. Chat sets it; orders from here set it the same way, then queue the
// command with the companion as commander, as PetManager::handleChat does.
void CompanionManager::orderPets(CreatureObject* companion, CompanionRecord* record, uint64 targetId) {
	if (companion == nullptr || record == nullptr)
		return;

	if (targetId == record->petTargetId && (targetId == 0 || record->petOrderWait-- > 0))
		return;

	record->petTargetId = targetId;
	record->petOrderWait = 30; // repeat every 3 s while fighting, for pets called meanwhile

	auto ghost = companion->getPlayerObject();

	if (ghost == nullptr)
		return;

	uint64 companionId = companion->getObjectID();

	for (int i = 0; i < ghost->getActivePetsSize(); ++i) {
		Reference<AiAgent*> pet = ghost->getActivePet(i);

		if (pet == nullptr || !pet->isCreature())
			continue;

		Reference<CreatureObject*> commander = companion;

		Core::getTaskManager()->executeTask([pet, commander, companionId, targetId] () {
			Locker locker(pet);

			ManagedReference<PetControlDevice*> device = pet->getControlDevice().get().castTo<PetControlDevice*>();

			if (device == nullptr || pet->isDead() || pet->isIncapacitated())
				return;

			// A voice order only works for a command the pet was trained in.
			if (!device->hasTrainedCommand(targetId != 0 ? PetManager::ATTACK : PetManager::FOLLOW))
				return;

			{
				Locker deviceLocker(device, pet);
				device->setLastCommander(commander);
				device->setLastCommand(targetId != 0 ? PetManager::ATTACK : PetManager::FOLLOW);
			}

			String command = targetId != 0 ? "petattack" : "petfollow";
			uint64 target = targetId != 0 ? targetId : companionId;

			EnqueuePetCommand* enqueue = new EnqueuePetCommand(pet, command.hashCode(), String::valueOf(companionId), target, QueueCommand::NOCOMBATQUEUE);
			enqueue->schedule(50);
		}, "CompanionOrderPetLambda");
	}
}

bool CompanionManager::canConsentTrade(CreatureObject* trader, CreatureObject* companion) {
	if (trader == nullptr || companion == nullptr || trader == companion)
		return false;

	auto traderGhost = trader->getPlayerObject();
	auto companionGhost = companion->getPlayerObject();

	if (traderGhost == nullptr || companionGhost == nullptr)
		return false;

	if (traderGhost->isServerControlled() || !companionGhost->isServerControlled())
		return false;

	if (traderGhost->getAccountID() == 0 || traderGhost->getAccountID() != companionGhost->getAccountID())
		return false;

	Locker guard(&mutex);
	auto record = findRecord(companion->getObjectID());

	// Only the player who called the companion. Another character of the same
	// account is not its owner.
	return record != nullptr && !record->stowed && record->ownerOid == trader->getObjectID();
}

void CompanionManager::abortOpenTrade(CreatureObject* companion) {
	if (companion == nullptr)
		return;

	ManagedReference<TradeSession*> session = companion->getActiveSession(SessionFacadeType::TRADE).castTo<TradeSession*>();

	if (session == nullptr && companion->getTradeTargetID() == 0)
		return;

	auto zoneServer = companion->getZoneServer();
	auto playerManager = zoneServer != nullptr ? zoneServer->getPlayerManager() : nullptr;

	// unload() only drops the companion's own session. This also clears the
	// other side's session, trade target and window.
	if (playerManager != nullptr)
		playerManager->handleAbortTradeMessage(companion);
}

bool CompanionManager::prepareCompanionTrade(CreatureObject* trader, CreatureObject* target) {
	if (trader == nullptr || target == nullptr || !trader->isLockedByCurrentThread() || !canConsentTrade(trader, target))
		return false;

	Locker clock(target, trader);
	ManagedReference<TradeSession*> existing = target->getActiveSession(SessionFacadeType::TRADE).castTo<TradeSession*>();

	if (existing != nullptr && existing->getTradeTargetPlayer() != trader->getObjectID())
		return false;

	target->setTradeTargetID(trader->getObjectID());

	return true;
}

void CompanionManager::acceptCompanionTrade(CreatureObject* trader) {
	if (trader == nullptr || !trader->isLockedByCurrentThread())
		return;

	auto ghost = trader->getPlayerObject();

	if (ghost == nullptr || ghost->isServerControlled())
		return;

	ManagedReference<TradeSession*> session = trader->getActiveSession(SessionFacadeType::TRADE).castTo<TradeSession*>();

	if (session == nullptr || !session->getAcceptedTrade())
		return;

	auto zoneServer = trader->getZoneServer();

	if (zoneServer == nullptr)
		return;

	ManagedReference<SceneObject*> object = zoneServer->getObject(session->getTradeTargetPlayer());
	CreatureObject* companion = object != nullptr ? object->asCreatureObject() : nullptr;

	if (!canConsentTrade(trader, companion))
		return;

	Locker clock(companion, trader);
	ManagedReference<TradeSession*> companionSession = companion->getActiveSession(SessionFacadeType::TRADE).castTo<TradeSession*>();

	if (companionSession == nullptr || companionSession->getAcceptedTrade())
		return;

	companionSession->setAcceptedTrade(true);

	AcceptTransactionMessage* message = new AcceptTransactionMessage();
	trader->sendMessage(message);
}

void CompanionManager::verifyCompanionTrade(CreatureObject* trader) {
	if (trader == nullptr || !trader->isLockedByCurrentThread())
		return;

	auto ghost = trader->getPlayerObject();

	if (ghost == nullptr || ghost->isServerControlled())
		return;

	ManagedReference<TradeSession*> session = trader->getActiveSession(SessionFacadeType::TRADE).castTo<TradeSession*>();

	if (session == nullptr || !session->hasVerifiedTrade())
		return;

	auto zoneServer = trader->getZoneServer();

	if (zoneServer == nullptr)
		return;

	ManagedReference<SceneObject*> object = zoneServer->getObject(session->getTradeTargetPlayer());
	CreatureObject* companion = object != nullptr ? object->asCreatureObject() : nullptr;

	if (!canConsentTrade(trader, companion))
		return;

	ManagedReference<TradeSession*> companionSession = companion->getActiveSession(SessionFacadeType::TRADE).castTo<TradeSession*>();

	if (companionSession == nullptr || companionSession->hasVerifiedTrade())
		return;

	auto playerManager = zoneServer->getPlayerManager();

	if (playerManager == nullptr)
		return;

	if (companion->isLockedByCurrentThread())
		playerManager->handleVerifyTradeMessage(companion);
	else {
		Locker clock(companion, trader);
		playerManager->handleVerifyTradeMessage(companion);
	}
}

int CompanionManager::luaGetAccountCharacters(lua_State* L) {
	lua_newtable(L);

	if (lua_gettop(L) < 2)
		return 1;

	uint32 accountId = (uint32)lua_tointeger(L, 1);
	auto zoneServer = ServerCore::getZoneServer();

	if (zoneServer == nullptr || accountId == 0)
		return 1;

	Reference<Account*> account = AccountManager::getAccount(accountId, true);

	if (account == nullptr)
		return 1;

	account->updateCharacters();

	Reference<CharacterList*> list = account->getCharacterList();

	if (list == nullptr)
		return 1;

	uint32 galaxyId = zoneServer->getGalaxyID();
	SortedVector<uint64> seen;
	seen.setNoDuplicateInsertPlan();
	int index = 1;

	for (int i = 0; i < list->size(); ++i) {
		CharacterListEntry entry = list->get(i);

		if ((uint32)entry.getGalaxyID() != galaxyId || seen.contains(entry.getObjectID()))
			continue;

		seen.put(entry.getObjectID());
		lua_newtable(L);
		lua_pushinteger(L, (lua_Integer)entry.getObjectID());
		lua_setfield(L, -2, "oid");
		lua_pushstring(L, entry.getFirstName().toCharArray());
		lua_setfield(L, -2, "firstName");
		lua_rawseti(L, -2, index++);
	}

	return 1;
}

int CompanionManager::luaSpawnCompanion(lua_State* L) {
	if (lua_gettop(L) < 2) {
		lua_pushnil(L);
		lua_pushstring(L, "invalid owner");
		return 2;
	}

	CreatureObject* owner = creatureArgument(L, 1);
	uint64 characterOid = (uint64)lua_tointeger(L, 2);
	CreatureObject* companion = nullptr;
	String reason = CompanionManager::instance()->spawnCompanion(owner, characterOid, companion);

	if (companion == nullptr) {
		lua_pushnil(L);
		lua_pushstring(L, reason.toCharArray());
		return 2;
	}

	lua_pushlightuserdata(L, companion);

	return 1;
}

int CompanionManager::luaDismissCompanion(lua_State* L) {
	CreatureObject* companion = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;
	lua_pushboolean(L, CompanionManager::instance()->dismissCompanion(companion));

	return 1;
}

int CompanionManager::luaGetCompanions(lua_State* L) {
	lua_newtable(L);

	CreatureObject* owner = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;

	if (owner == nullptr)
		return 1;

	Vector<uint64> oids;

	{
		Locker guard(&CompanionManager::instance()->mutex);
		oids = CompanionManager::instance()->oidsForOwner(owner->getObjectID());
	}

	auto zoneServer = owner->getZoneServer();
	int index = 1;

	for (int i = 0; i < oids.size(); ++i) {
		bool stowed = false;

		{
			Locker guard(&CompanionManager::instance()->mutex);
			auto record = CompanionManager::instance()->findRecord(oids.get(i));
			stowed = record == nullptr || record->stowed;
		}

		if (stowed)
			continue;

		ManagedReference<SceneObject*> object = zoneServer != nullptr ? zoneServer->getObject(oids.get(i)) : nullptr;
		CreatureObject* companion = object != nullptr ? object->asCreatureObject() : nullptr;

		if (companion == nullptr || companion->getZone() == nullptr)
			continue;

		lua_pushlightuserdata(L, companion);
		lua_rawseti(L, -2, index++);
	}

	return 1;
}

int CompanionManager::luaGetCompanionOwner(lua_State* L) {
	CreatureObject* companion = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;

	if (companion == nullptr) {
		lua_pushnil(L);
		return 1;
	}

	uint64 ownerOid = 0;

	{
		Locker guard(&CompanionManager::instance()->mutex);
		auto record = CompanionManager::instance()->findRecord(companion->getObjectID());

		if (record != nullptr)
			ownerOid = record->ownerOid;
	}

	if (ownerOid == 0) {
		lua_pushnil(L);
		return 1;
	}

	auto zoneServer = companion->getZoneServer();
	ManagedReference<SceneObject*> object = zoneServer != nullptr ? zoneServer->getObject(ownerOid) : nullptr;
	CreatureObject* owner = object != nullptr ? object->asCreatureObject() : nullptr;

	if (owner == nullptr)
		lua_pushnil(L);
	else
		lua_pushlightuserdata(L, owner);

	return 1;
}

int CompanionManager::luaSetCompanionMode(lua_State* L) {
	CreatureObject* companion = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;
	const char* mode = lua_gettop(L) >= 2 && lua_isstring(L, 2) ? lua_tostring(L, 2) : nullptr;

	if (companion == nullptr || mode == nullptr) {
		lua_pushboolean(L, false);
		return 1;
	}

	String modeName = mode;

	if (modeName != "follow" && modeName != "stay") {
		lua_pushboolean(L, false);
		return 1;
	}

	Locker guard(&CompanionManager::instance()->mutex);
	auto record = CompanionManager::instance()->findRecord(companion->getObjectID());

	if (record == nullptr) {
		lua_pushboolean(L, false);
		return 1;
	}

	record->mode = modeName;
	lua_pushboolean(L, true);

	return 1;
}

int CompanionManager::luaSetCompanionStance(lua_State* L) {
	CreatureObject* companion = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;
	const char* stance = lua_gettop(L) >= 2 && lua_isstring(L, 2) ? lua_tostring(L, 2) : nullptr;

	if (companion == nullptr || stance == nullptr) {
		lua_pushboolean(L, false);
		return 1;
	}

	String stanceName = stance;

	// "guard" is the pet word for it.
	if (stanceName == "guard")
		stanceName = "assist";

	if (stanceName != "assist" && stanceName != "passive") {
		lua_pushboolean(L, false);
		return 1;
	}

	Locker guard(&CompanionManager::instance()->mutex);
	auto record = CompanionManager::instance()->findRecord(companion->getObjectID());

	if (record == nullptr) {
		lua_pushboolean(L, false);
		return 1;
	}

	record->stance = stanceName;
	lua_pushboolean(L, true);

	return 1;
}

int CompanionManager::luaSetCompanionRotation(lua_State* L) {
	CreatureObject* companion = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;

	if (companion == nullptr || lua_gettop(L) < 3 || !lua_isnumber(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}

	Vector<String> rotation;

	if (!readStringList(L, 2, rotation)) {
		lua_pushboolean(L, false);
		return 1;
	}

	float range = (float)lua_tonumber(L, 3);

	if (range < 0.5f)
		range = 0.5f;
	else if (range > 80.f)
		range = 80.f;

	Locker guard(&CompanionManager::instance()->mutex);
	auto record = CompanionManager::instance()->findRecord(companion->getObjectID());

	if (record == nullptr) {
		lua_pushboolean(L, false);
		return 1;
	}

	record->rotation = rotation;
	record->range = range;
	lua_pushboolean(L, true);

	return 1;
}

int CompanionManager::luaSetCompanionHeals(lua_State* L) {
	CreatureObject* companion = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;

	if (companion == nullptr || lua_gettop(L) < 3 || !lua_isnumber(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}

	Vector<String> heals;

	if (!readStringList(L, 2, heals)) {
		lua_pushboolean(L, false);
		return 1;
	}

	int threshold = (int)lua_tointeger(L, 3);

	if (threshold < 0)
		threshold = 0;
	else if (threshold > 100)
		threshold = 100;

	Locker guard(&CompanionManager::instance()->mutex);
	auto record = CompanionManager::instance()->findRecord(companion->getObjectID());

	if (record == nullptr) {
		lua_pushboolean(L, false);
		return 1;
	}

	record->heals = heals;
	record->healThreshold = threshold;
	lua_pushboolean(L, true);

	return 1;
}

int CompanionManager::luaCompanionPerform(lua_State* L) {
	CreatureObject* companion = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;
	const char* kindText = lua_gettop(L) >= 2 && lua_isstring(L, 2) ? lua_tostring(L, 2) : nullptr;
	const char* nameText = lua_gettop(L) >= 3 && lua_isstring(L, 3) ? lua_tostring(L, 3) : "";

	if (companion == nullptr || kindText == nullptr) {
		lua_pushboolean(L, false);
		return 1;
	}

	String kind = kindText;
	String performance = nameText;
	bool ok = false;

	{
		Locker guard(&CompanionManager::instance()->mutex);

		if (CompanionManager::instance()->findRecord(companion->getObjectID()) == nullptr) {
			lua_pushboolean(L, false);
			return 1;
		}
	}

	Locker lock(companion);

	if (companion->isDead() || companion->isIncapacitated()) {
		lua_pushboolean(L, false);
		return 1;
	}

	if (kind == "stop") {
		companion->stopEntertaining();
		ok = true;
	} else if ((kind == "dance" || kind == "music") && !performance.isEmpty()) {
		String command = kind == "dance" ? "startdance" : "startmusic";
		ok = CompanionManager::instance()->runCommand(companion, command, 0, UnicodeString(performance)) == QueueCommand::SUCCESS;
	}

	lua_pushboolean(L, ok);

	return 1;
}

int CompanionManager::luaGetCompanionState(lua_State* L) {
	CreatureObject* companion = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;

	if (companion == nullptr) {
		lua_pushnil(L);
		return 1;
	}

	String mode;
	String stance;
	uint64 ownerOid = 0;
	int lastAttackResult = ATTACK_NONE;
	float lastAttackDistance = -1.f;
	float range = 0.f;
	int rotationSize = 0;
	int healSize = 0;
	bool found = false;

	{
		Locker guard(&CompanionManager::instance()->mutex);
		auto record = CompanionManager::instance()->findRecord(companion->getObjectID());

		if (record != nullptr) {
			mode = record->mode;
			stance = record->stance;
			ownerOid = record->ownerOid;
			lastAttackResult = record->lastAttackResult;
			lastAttackDistance = record->lastAttackDistance;
			range = record->range;
			rotationSize = record->rotation.size();
			healSize = record->heals.size();
			found = true;
		}
	}

	if (!found) {
		lua_pushnil(L);
		return 1;
	}

	lua_newtable(L);
	lua_pushstring(L, mode.toCharArray());
	lua_setfield(L, -2, "mode");
	lua_pushstring(L, stance.toCharArray());
	lua_setfield(L, -2, "stance");
	lua_pushinteger(L, (lua_Integer)ownerOid);
	lua_setfield(L, -2, "ownerOid");
	lua_pushboolean(L, companion->isDead());
	lua_setfield(L, -2, "dead");
	// 0 hit or swung; a positive QueueCommand error (1 general, 2 locomotion,
	// 3 state, 4 target, 5 weapon, 6 too far, 7 not enough health, action or mind);
	// -1 nothing to attack, -2 closing in.
	lua_pushinteger(L, lastAttackResult);
	lua_setfield(L, -2, "attackResult");
	// What the controller is working with, for diagnosis: the fighting distance
	// and list sizes it was given, how far it last measured to its target, and
	// the two conditions that make it wait between swings.
	lua_pushnumber(L, range);
	lua_setfield(L, -2, "range");
	lua_pushinteger(L, rotationSize);
	lua_setfield(L, -2, "rotationSize");
	lua_pushinteger(L, healSize);
	lua_setfield(L, -2, "healSize");
	lua_pushnumber(L, lastAttackDistance);
	lua_setfield(L, -2, "targetDistance");
	lua_pushboolean(L, companion->isNextActionPast());
	lua_setfield(L, -2, "nextActionPast");
	lua_pushinteger(L, companion->getCommandQueueSize());
	lua_setfield(L, -2, "queueSize");
	lua_pushboolean(L, companion->isInCombat());
	lua_setfield(L, -2, "inCombat");

	return 1;
}

int CompanionManager::luaReviveCompanion(lua_State* L) {
	CreatureObject* owner = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;
	CreatureObject* companion = lua_gettop(L) >= 2 ? creatureArgument(L, 2) : nullptr;

	if (owner == nullptr || companion == nullptr || owner->isDead() || owner->isIncapacitated()) {
		lua_pushboolean(L, false);
		return 1;
	}

	uint64 ownerOid = 0;

	{
		Locker guard(&CompanionManager::instance()->mutex);
		auto record = CompanionManager::instance()->findRecord(companion->getObjectID());

		if (record == nullptr || record->stowed || record->ownerOid != owner->getObjectID()) {
			lua_pushboolean(L, false);
			return 1;
		}

		ownerOid = record->ownerOid;
	}

	if (ownerOid == 0 || owner->getWorldPosition().distanceTo(companion->getWorldPosition()) > kReviveDistance || !companion->isDead()) {
		lua_pushboolean(L, false);
		return 1;
	}

	Locker lock(companion);
	CompanionManager::instance()->revivePartial(companion);
	lua_pushboolean(L, !companion->isDead());

	return 1;
}

void CompanionManager::handleOwnerSpeech(CreatureObject* owner, const String& text) {
	if (owner == nullptr || !owner->isPlayerCreature())
		return;

	VoiceOrder order = parseVoiceOrder(text);

	if (order.mode.isEmpty() && order.stance.isEmpty())
		return;

	auto zoneServer = ServerCore::getZoneServer();
	Zone* zone = owner->getZone();

	if (zoneServer == nullptr || zone == nullptr)
		return;

	Vector<uint64> oids;

	{
		Locker guard(&mutex);
		oids = oidsForOwner(owner->getObjectID());
	}

	Vector3 ownerPosition = owner->getWorldPosition();
	int obeyed = 0;

	for (int i = 0; i < oids.size(); ++i) {
		Reference<CreatureObject*> companion = zoneServer->getObject(oids.get(i)).castTo<CreatureObject*>();

		if (companion == nullptr || companion->getZone() != zone)
			continue;

		if (companion->getWorldPosition().squaredDistanceTo(ownerPosition) > kVoiceRange * kVoiceRange)
			continue;

		Locker guard(&mutex);
		auto record = findRecord(companion->getObjectID());

		if (record == nullptr || record->stowed || record->ownerOid != owner->getObjectID())
			continue;

		if (!order.mode.isEmpty())
			record->mode = order.mode;

		if (!order.stance.isEmpty())
			record->stance = order.stance;

		obeyed++;
	}

	if (obeyed > 0)
		owner->sendSystemMessage((obeyed == 1 ? String("Your companion is ") : String("Your companions are ")) + order.said + ".");
}

void CompanionManager::notifyExperience(CreatureObject* companion, const String& xpType) {
	if (companion == nullptr || xpType.isEmpty())
		return;

	uint64 ownerOid = getOwnerOid(companion->getObjectID());

	if (ownerOid == 0)
		return;

	SkillManager* skillManager = SkillManager::instance();
	const SkillList* skills = companion->getSkillList();

	if (skillManager == nullptr || skills == nullptr)
		return;

	// Boxes of the professions the companion has started that use this
	// experience: their parent is the profession, which lists every box.
	SortedVector<String> professions;
	Vector<String> ready;

	for (int i = 0; i < skills->size(); ++i) {
		Skill* owned = skills->get(i);
		Skill* profession = owned != nullptr ? owned->getParent() : nullptr;

		if (profession == nullptr || professions.contains(profession->getSkillName()))
			continue;

		professions.put(profession->getSkillName());

		for (int c = 0; c < profession->getTotalChildren(); ++c) {
			const Skill* box = profession->getChildNode(c);

			if (box == nullptr || box->getXpType() != xpType || box->getXpCost() <= 0)
				continue;

			if (skillManager->canLearnSkill(box->getSkillName(), companion, false))
				ready.add(box->getSkillName());
		}
	}

	if (ready.size() == 0)
		return;

	Vector<String> announce;

	{
		Locker guard(&mutex);
		auto record = findRecord(companion->getObjectID());

		if (record == nullptr)
			return;

		for (int i = 0; i < ready.size(); ++i) {
			if (!record->trainReady.contains(ready.get(i))) {
				record->trainReady.put(ready.get(i));
				announce.add(ready.get(i));
			}
		}
	}

	auto zoneServer = ServerCore::getZoneServer();
	Reference<CreatureObject*> owner = zoneServer != nullptr ? zoneServer->getObject(ownerOid).castTo<CreatureObject*>() : nullptr;

	if (owner == nullptr || !owner->isOnline())
		return;

	// sendSystemMessage only queues a packet; the owner is not locked here, as the
	// companion is.
	for (int i = 0; i < announce.size(); ++i) {
		// The box as the client names it ("Carbines I: Medium Range Combat").
		String stf = "@skl_n:" + announce.get(i);
		String label = StringIdManager::instance()->getStringId(stf.hashCode()).toString();

		if (label.isEmpty())
			label = announce.get(i);

		owner->sendSystemMessage(companion->getFirstName() + " has the experience to train " + label
				+ ". Talk to a trainer with " + companion->getFirstName() + " in your group.");
	}
}

// Core3.CompanionManager.MountMode, read at each mount:
//   immersive (default): companions ride beside a mounted owner, on their own
//     vehicle or a loaner swoop, and dismount with them.
//   simple: as in SWTOR, companions vanish while the owner rides and come back
//     beside them on dismount.
// The older Core3.CompanionManager.RideVehicles = false still means simple.
bool CompanionManager::immersiveMounts() {
	auto config = ConfigManager::instance();

	if (!config->getBool("Core3.CompanionManager.RideVehicles", true))
		return false;

	String mode = config->getString("Core3.CompanionManager.MountMode", "immersive");

	return mode.toLowerCase() != "simple";
}

// Companion locked. A swoop made the way a vehicle deed makes one, placed on the
// companion's datapad and named as a loaner so it can always be found and
// destroyed again (destroyLoaners).
VehicleControlDevice* CompanionManager::createLoaner(CreatureObject* companion) {
	auto zoneServer = companion != nullptr ? companion->getZoneServer() : nullptr;
	ManagedReference<SceneObject*> datapad = companion != nullptr ? companion->getSlottedObject("datapad") : nullptr;

	if (zoneServer == nullptr || datapad == nullptr)
		return nullptr;

	Reference<VehicleControlDevice*> device = zoneServer->createObject(String(kLoanerDevice).hashCode(), 1).castTo<VehicleControlDevice*>();

	if (device == nullptr)
		return nullptr;

	Locker deviceLock(device, companion);

	Reference<VehicleObject*> vehicle = zoneServer->createObject(String(kLoanerVehicle).hashCode(), 1).castTo<VehicleObject*>();

	if (vehicle == nullptr) {
		device->destroyObjectFromDatabase(true);
		return nullptr;
	}

	{
		Locker vehicleLock(vehicle, companion);

		vehicle->createChildObjects();
		vehicle->setMaxCondition(3000);
		vehicle->setConditionDamage(0);
		vehicle->setCustomObjectName(UnicodeString(kLoanerName), false);
	}

	device->setControlledObject(vehicle);
	device->setCustomObjectName(UnicodeString(kLoanerName), false);

	if (!datapad->transferObject(device, -1)) {
		device->destroyObjectFromDatabase(true);
		return nullptr;
	}

	return device;
}

// Companion locked. Stores and destroys every loaner on the companion's datapad:
// after a dismount, a stow or a dismiss, and when it is called (one left by a
// crash).
void CompanionManager::destroyLoaners(CreatureObject* companion) {
	ManagedReference<SceneObject*> datapad = companion != nullptr ? companion->getSlottedObject("datapad") : nullptr;

	if (datapad == nullptr)
		return;

	Vector<ManagedReference<VehicleControlDevice*> > loaners;

	for (int i = 0; i < datapad->getContainerObjectsSize(); ++i) {
		ManagedReference<SceneObject*> object = datapad->getContainerObject(i);

		if (object == nullptr || !object->isVehicleControlDevice())
			continue;

		if (object->getCustomObjectName().toString() == kLoanerName)
			loaners.add(cast<VehicleControlDevice*>(object.get()));
	}

	for (int i = 0; i < loaners.size(); ++i) {
		ManagedReference<VehicleControlDevice*> device = loaners.get(i);
		ManagedReference<TangibleObject*> controlled = device->getControlledObject();

		if (controlled != nullptr && controlled->getLocalZone() != nullptr)
			device->storeObject(companion, true);

		Locker deviceLock(device, companion);

		device->destroyObjectFromWorld(true);
		device->destroyObjectFromDatabase(true);
	}
}

// Companion locked. Calls the first vehicle on the companion's datapad beside
// it, with no call delay (its owner has just waited for their own), and mounts
// it with the normal mount command. Creature mounts are not used.
bool CompanionManager::mountVehicle(CreatureObject* companion) {
	if (companion == nullptr || companion->getParent() != nullptr || companion->isInCombat() || companion->isDead() || companion->isIncapacitated())
		return false;

	Zone* zone = companion->getZone();

	if (zone == nullptr || !zone->isGroundZone())
		return false;

	ManagedReference<SceneObject*> datapad = companion->getSlottedObject("datapad");

	if (datapad == nullptr)
		return false;

	ManagedReference<VehicleControlDevice*> device;

	for (int i = 0; i < datapad->getContainerObjectsSize(); ++i) {
		ManagedReference<SceneObject*> object = datapad->getContainerObject(i);

		if (object == nullptr || !object->isVehicleControlDevice())
			continue;

		VehicleControlDevice* candidate = cast<VehicleControlDevice*>(object.get());
		ManagedReference<TangibleObject*> controlled = candidate != nullptr ? candidate->getControlledObject() : nullptr;

		if (controlled == nullptr || !controlled->isCreatureObject() || object->getCustomObjectName().toString() == kLoanerName)
			continue;

		CreatureObject* candidateVehicle = controlled->asCreatureObject();

		// A companion cannot take a vehicle to a garage; a disabled one stays put.
		if (candidateVehicle->isDisabled() || candidateVehicle->isDead())
			continue;

		bool out = controlled->getLocalZone() != nullptr;

		// One already out is the one to ride, if it is in reach.
		if (out && !candidateVehicle->isInRange(companion, 7.f))
			continue;

		device = candidate;

		if (out)
			break;
	}

	// No usable vehicle of its own: ride a loaner.
	if (device == nullptr)
		device = createLoaner(companion);

	if (device == nullptr)
		return false;

	ManagedReference<TangibleObject*> controlled = device->getControlledObject();
	ManagedReference<CreatureObject*> vehicle = controlled != nullptr ? controlled->asCreatureObject() : nullptr;

	if (vehicle == nullptr)
		return false;

	if (vehicle->getLocalZone() == nullptr) {
		Locker deviceLock(device, companion);
		Locker vehicleLock(vehicle, companion);
		device->spawnObject(companion);
	}

	if (vehicle->getLocalZone() == nullptr)
		return false;

	runCommand(companion, "mount", vehicle->getObjectID(), UnicodeString(""));

	return companion->isRidingMount();
}

// Companion locked. Dismounts and puts the vehicle away.
void CompanionManager::storeVehicle(CreatureObject* companion) {
	if (companion == nullptr || !companion->isRidingMount())
		return;

	// Dismount puts the rider at its last validated position, which a client
	// keeps current and a companion does not.
	auto ghost = companion->getPlayerObject();

	if (ghost != nullptr)
		ghost->updateLastValidatedPosition();

	ManagedReference<SceneObject*> parent = companion->getParent().get();
	CreatureObject* vehicle = parent != nullptr ? parent->asCreatureObject() : nullptr;
	ManagedReference<ControlDevice*> device = vehicle != nullptr ? vehicle->getControlDevice().get() : nullptr;

	if (device != nullptr && device->isVehicleControlDevice())
		device->storeObject(companion, true);
	else
		runCommand(companion, "dismount", 0, UnicodeString(""));

	destroyLoaners(companion);
}

// Companion locked, not riding. Stores any of its vehicles still out in the
// world, such as one disabled under it, which dismounted it.
void CompanionManager::storeStrayVehicles(CreatureObject* companion) {
	if (companion == nullptr || companion->isRidingMount())
		return;

	ManagedReference<SceneObject*> datapad = companion->getSlottedObject("datapad");

	if (datapad == nullptr)
		return;

	for (int i = 0; i < datapad->getContainerObjectsSize(); ++i) {
		ManagedReference<SceneObject*> object = datapad->getContainerObject(i);

		if (object == nullptr || !object->isVehicleControlDevice())
			continue;

		VehicleControlDevice* device = cast<VehicleControlDevice*>(object.get());
		ManagedReference<TangibleObject*> controlled = device != nullptr ? device->getControlledObject() : nullptr;

		if (controlled != nullptr && controlled->getLocalZone() != nullptr)
			device->storeObject(companion, true);
	}
}

// The examine window of a companion's datapad entry: whether it is called, and
// its professions. Labels are attribute names the client already has text for
// ("status", "skill"); each profession is the client's own skill name
// (@skl_n:...), "Master ..." when the character has the master box.
void CompanionManager::fillEntryAttributes(AttributeListMessage* alm, CreatureObject* viewer, const String& name) {
	auto zoneServer = ServerCore::getZoneServer();

	if (alm == nullptr || zoneServer == nullptr || name.isEmpty())
		return;

	uint64 oid = zoneServer->getPlayerManager()->getObjectID(name);
	Reference<CreatureObject*> character = oid != 0 ? zoneServer->getObject(oid).castTo<CreatureObject*>() : nullptr;

	if (character == nullptr) {
		alm->insertAttribute("status", "No character by this name");
		return;
	}

	String state = "Not called";

	{
		Locker guard(&mutex);
		auto record = findRecord(oid);

		if (record != nullptr)
			state = record->stowed ? "Put away while you ride" : "Called";
	}

	if (state == "Called" && (character->isDead() || character->isIncapacitated()))
		state = "Called, down";

	alm->insertAttribute("status", state);

	// A profession counts once its novice box is owned.
	const SkillList* skills = character->getSkillList();
	int listed = 0;

	for (int i = 0; skills != nullptr && i < skills->size(); ++i) {
		Skill* skill = skills->get(i);

		if (skill == nullptr)
			continue;

		const String& box = skill->getSkillName();

		if (!box.endsWith("_novice"))
			continue;

		String profession = box.subString(0, box.length() - String("_novice").length());
		String master = profession + "_master";

		alm->insertAttribute("skill", "@skl_n:" + (character->hasSkill(master) ? master : profession));
		listed++;
	}

	if (listed == 0)
		alm->insertAttribute("skill", "None");
}

uint64 CompanionManager::getOwnerOid(uint64 companionOid) {
	Locker guard(&mutex);
	auto record = findRecord(companionOid);

	return record != nullptr && !record->stowed ? record->ownerOid : 0;
}

// openCompanionInventory(owner, companion): opens the companion's inventory
// window on the owner's client, the way /snoop and a droid storage module do.
// ContainerComponent lets the owner move items in and out once it is open.
// Returns true, or false and a reason.
int CompanionManager::luaOpenCompanionInventory(lua_State* L) {
	CreatureObject* owner = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;
	CreatureObject* companion = lua_gettop(L) >= 2 ? creatureArgument(L, 2) : nullptr;

	auto refuse = [L](const char* reason) {
		lua_pushboolean(L, false);
		lua_pushstring(L, reason);
		return 2;
	};

	if (owner == nullptr || companion == nullptr || owner == companion)
		return refuse("Could not open that inventory.");

	if (CompanionManager::instance()->getOwnerOid(companion->getObjectID()) != owner->getObjectID())
		return refuse("That is not your companion.");

	if (owner->getClient() == nullptr)
		return refuse("Could not open that inventory.");

	if (owner->getWorldPosition().distanceTo(companion->getWorldPosition()) > kInventoryDistance)
		return refuse("You are too far away.");

	// The droid storage radial holds the droid cross-locked with the player.
	auto open = [&]() {
		Reference<SceneObject*> inventory = companion->getSlottedObject("inventory");

		if (inventory == nullptr)
			return false;

		inventory->sendWithoutParentTo(owner);
		inventory->openContainerTo(owner);
		return true;
	};

	bool opened = false;

	if (owner->isLockedByCurrentThread()) {
		Locker clock(companion, owner);
		opened = open();
	} else {
		Locker lock(companion);
		opened = open();
	}

	if (!opened)
		return refuse("Could not open that inventory.");

	lua_pushboolean(L, true);
	return 1;
}

namespace {
	String fieldString(lua_State* L, int tableIndex, const char* key) {
		lua_getfield(L, tableIndex, key);
		String value = lua_isstring(L, -1) ? String(lua_tostring(L, -1)) : String();
		lua_pop(L, 1);
		return value;
	}

	// The owner and companion arguments of the owner-facing bindings, checked:
	// the companion is the owner's, called, and within distance.
	const char* checkOwnerAndCompanion(CreatureObject* owner, CreatureObject* companion, float distance) {
		if (owner == nullptr || companion == nullptr || owner == companion)
			return "Could not do that.";

		if (CompanionManager::instance()->getOwnerOid(companion->getObjectID()) != owner->getObjectID())
			return "That is not your companion.";

		if (owner->getWorldPosition().distanceTo(companion->getWorldPosition()) > distance)
			return "You are too far away.";

		return nullptr;
	}
}

// setCompanionActions(companion, { { command=, args=, when=, target=, interval= (seconds) }, ... })
int CompanionManager::luaSetCompanionActions(lua_State* L) {
	CreatureObject* companion = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;

	if (companion == nullptr || lua_gettop(L) < 2 || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}

	Vector<Reference<CompanionAction*> > actions;

	for (int i = 1; i <= 64; ++i) {
		lua_rawgeti(L, 2, i);

		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			break;
		}

		if (lua_istable(L, -1)) {
			int entry = lua_gettop(L);
			Reference<CompanionAction*> action = new CompanionAction();
			action->command = fieldString(L, entry, "command").toLowerCase();
			action->args = fieldString(L, entry, "args");
			action->when = fieldString(L, entry, "when");
			action->target = fieldString(L, entry, "target");

			lua_getfield(L, entry, "interval");
			if (lua_isnumber(L, -1))
				action->intervalMs = (int)(lua_tonumber(L, -1) * 1000.0);
			lua_pop(L, 1);

			if (!action->command.isEmpty() && !action->when.isEmpty())
				actions.add(action);
		}

		lua_pop(L, 1);
	}

	Locker guard(&CompanionManager::instance()->mutex);
	auto record = CompanionManager::instance()->findRecord(companion->getObjectID());

	if (record == nullptr) {
		lua_pushboolean(L, false);
		return 1;
	}

	// A refresh (training, a new weapon) keeps the waits of the actions it had.
	for (int i = 0; i < actions.size(); ++i) {
		auto fresh = actions.get(i);

		for (int j = 0; j < record->actions.size(); ++j) {
			auto old = record->actions.get(j);

			if (old != nullptr && old->command == fresh->command && old->args == fresh->args && old->when == fresh->when) {
				fresh->nextTry = old->nextTry;
				break;
			}
		}
	}

	record->actions = actions;
	lua_pushboolean(L, true);

	return 1;
}

// companionBuffOwner(owner, companion): the companion applies its owner buffs
// (doctor enhancements) over the next 90 s, each once, out of combat.
int CompanionManager::luaCompanionBuffOwner(lua_State* L) {
	CreatureObject* owner = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;
	CreatureObject* companion = lua_gettop(L) >= 2 ? creatureArgument(L, 2) : nullptr;

	const char* refusal = checkOwnerAndCompanion(owner, companion, 32.f);

	if (refusal != nullptr) {
		lua_pushboolean(L, false);
		lua_pushstring(L, refusal);
		return 2;
	}

	Locker guard(&CompanionManager::instance()->mutex);
	auto record = CompanionManager::instance()->findRecord(companion->getObjectID());
	bool any = false;

	if (record != nullptr) {
		record->ownerBuffUntil.updateToCurrentTime();
		record->ownerBuffUntil.addMiliTime(90000);

		for (int i = 0; i < record->actions.size(); ++i) {
			auto action = record->actions.get(i);

			if (action != nullptr && action->when == "ownerbuff") {
				action->nextTry.updateToCurrentTime();
				any = true;
			}
		}
	}

	lua_pushboolean(L, any);

	if (!any) {
		lua_pushstring(L, "Nothing to buff you with.");
		return 2;
	}

	return 1;
}

namespace {
	// The equip command for an item in a companion's inventory, or empty.
	String equipCommandFor(SceneObject* item) {
		if (item == nullptr)
			return "";

		if (item->isWeaponObject())
			return "transferitemweapon";

		// transferitemarmor takes any wearable and swaps out what is worn;
		// transferitemmisc refuses an occupied slot.
		if (item->isArmorObject() || item->isWearableObject())
			return "transferitemarmor";

		if (item->isWearableContainerObject())
			return "transferitemmisc";

		return "";
	}
}

// getCompanionEquippable(owner, companion): { { oid = "<id>", name = "<name>" }, ... }
// for weapons, armour and clothing at the top of the companion's inventory.
int CompanionManager::luaGetCompanionEquippable(lua_State* L) {
	CreatureObject* owner = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;
	CreatureObject* companion = lua_gettop(L) >= 2 ? creatureArgument(L, 2) : nullptr;

	lua_newtable(L);

	if (checkOwnerAndCompanion(owner, companion, kInventoryDistance) != nullptr)
		return 1;

	auto list = [&]() {
		Reference<SceneObject*> inventory = companion->getSlottedObject("inventory");

		if (inventory == nullptr)
			return;

		int row = 0;

		for (int i = 0; i < inventory->getContainerObjectsSize() && row < 100; ++i) {
			Reference<SceneObject*> item = inventory->getContainerObject(i);

			if (item == nullptr || equipCommandFor(item).isEmpty())
				continue;

			lua_newtable(L);
			lua_pushstring(L, String::valueOf(item->getObjectID()).toCharArray());
			lua_setfield(L, -2, "oid");
			lua_pushstring(L, item->getDisplayedName().toCharArray());
			lua_setfield(L, -2, "name");
			lua_rawseti(L, -2, ++row);
		}
	};

	if (owner->isLockedByCurrentThread()) {
		Locker clock(companion, owner);
		list();
	} else {
		Locker lock(companion);
		list();
	}

	return 1;
}

// companionEquip(owner, companion, "<item oid>"): the companion equips that item
// from its inventory with the same command a player's client sends, so race,
// faction, skill and certification rules apply. Returns true, or false and why.
int CompanionManager::luaCompanionEquip(lua_State* L) {
	CreatureObject* owner = lua_gettop(L) >= 1 ? creatureArgument(L, 1) : nullptr;
	CreatureObject* companion = lua_gettop(L) >= 2 ? creatureArgument(L, 2) : nullptr;
	String oidText = lua_gettop(L) >= 3 && lua_isstring(L, 3) ? String(lua_tostring(L, 3)) : String();

	auto refuse = [L](const char* reason) {
		lua_pushboolean(L, false);
		lua_pushstring(L, reason);
		return 2;
	};

	const char* refusal = checkOwnerAndCompanion(owner, companion, kInventoryDistance);

	if (refusal != nullptr)
		return refuse(refusal);

	uint64 itemId = UnsignedLong::valueOf(oidText);

	if (itemId == 0)
		return refuse("Could not find that item.");

	int result = QueueCommand::GENERALERROR;

	auto equip = [&]() {
		Reference<SceneObject*> inventory = companion->getSlottedObject("inventory");

		if (inventory == nullptr || companion->isDead() || companion->isIncapacitated() || companion->isInCombat())
			return false;

		Reference<SceneObject*> item;

		for (int i = 0; i < inventory->getContainerObjectsSize(); ++i) {
			Reference<SceneObject*> candidate = inventory->getContainerObject(i);

			if (candidate != nullptr && candidate->getObjectID() == itemId) {
				item = candidate;
				break;
			}
		}

		String command = equipCommandFor(item);

		if (command.isEmpty())
			return false;

		String args = String::valueOf(companion->getObjectID()) + " 4 0 0 0";
		result = CompanionManager::instance()->runCommand(companion, command, itemId, UnicodeString(args));

		return true;
	};

	bool found = false;

	if (owner->isLockedByCurrentThread()) {
		Locker clock(companion, owner);
		found = equip();
	} else {
		Locker lock(companion);
		found = equip();
	}

	if (!found)
		return refuse("That item cannot be equipped now.");

	if (result != QueueCommand::SUCCESS)
		return refuse("The companion cannot use that item.");

	lua_pushboolean(L, true);
	return 1;
}

int DirectorManager::setCompanionActions(lua_State* L) {
	return CompanionManager::luaSetCompanionActions(L);
}

int DirectorManager::companionBuffOwner(lua_State* L) {
	return CompanionManager::luaCompanionBuffOwner(L);
}

int DirectorManager::getCompanionEquippable(lua_State* L) {
	return CompanionManager::luaGetCompanionEquippable(L);
}

int DirectorManager::companionEquip(lua_State* L) {
	return CompanionManager::luaCompanionEquip(L);
}

int DirectorManager::openCompanionInventory(lua_State* L) {
	return CompanionManager::luaOpenCompanionInventory(L);
}

int DirectorManager::getCompanionSheet(lua_State* L) {
	return CompanionManager::luaGetCompanionSheet(L);
}

int DirectorManager::openCompanionDatapad(lua_State* L) {
	return CompanionManager::luaOpenCompanionDatapad(L);
}

int DirectorManager::getAccountCharacters(lua_State* L) {
	return CompanionManager::luaGetAccountCharacters(L);
}

int DirectorManager::spawnCompanion(lua_State* L) {
	return CompanionManager::luaSpawnCompanion(L);
}

int DirectorManager::dismissCompanion(lua_State* L) {
	return CompanionManager::luaDismissCompanion(L);
}

int DirectorManager::getCompanions(lua_State* L) {
	return CompanionManager::luaGetCompanions(L);
}

int DirectorManager::getCompanionOwner(lua_State* L) {
	return CompanionManager::luaGetCompanionOwner(L);
}

int DirectorManager::setCompanionMode(lua_State* L) {
	return CompanionManager::luaSetCompanionMode(L);
}

int DirectorManager::setCompanionStance(lua_State* L) {
	return CompanionManager::luaSetCompanionStance(L);
}

int DirectorManager::setCompanionRotation(lua_State* L) {
	return CompanionManager::luaSetCompanionRotation(L);
}

int DirectorManager::setCompanionHeals(lua_State* L) {
	return CompanionManager::luaSetCompanionHeals(L);
}

int DirectorManager::companionPerform(lua_State* L) {
	return CompanionManager::luaCompanionPerform(L);
}

int DirectorManager::getCompanionState(lua_State* L) {
	return CompanionManager::luaGetCompanionState(L);
}

int DirectorManager::reviveCompanion(lua_State* L) {
	return CompanionManager::luaReviveCompanion(L);
}

// Item radial in a companion's inventory. SERVER_MENU8 to 10 are not used by
// any item's own menu.
namespace {
	const uint8 kItemMenuEquip = RadialOptions::SERVER_MENU8;
	const uint8 kItemMenuUse = RadialOptions::SERVER_MENU9;
	const uint8 kItemMenuTake = RadialOptions::SERVER_MENU10;
}

Reference<CreatureObject*> CompanionManager::companionHoldingItem(CreatureObject* owner, SceneObject* item) {
	if (owner == nullptr || item == nullptr)
		return nullptr;

	auto ownerGhost = owner->getPlayerObject();

	if (ownerGhost == nullptr || ownerGhost->isServerControlled())
		return nullptr;

	ManagedReference<SceneObject*> inventory = item->getParent().get();

	if (inventory == nullptr)
		return nullptr;

	ManagedReference<SceneObject*> holder = inventory->getParent().get();

	if (holder == nullptr || holder == owner || !holder->isPlayerCreature())
		return nullptr;

	Reference<CreatureObject*> companion = holder->asCreatureObject();

	if (companion == nullptr || companion->getSlottedObject("inventory") != inventory)
		return nullptr;

	if (getOwnerOid(companion->getObjectID()) != owner->getObjectID())
		return nullptr;

	return companion;
}

void CompanionManager::fillItemMenu(CreatureObject* owner, SceneObject* item, ObjectMenuResponse* menu) {
	if (menu == nullptr)
		return;

	Reference<CreatureObject*> companion = companionHoldingItem(owner, item);

	if (companion == nullptr)
		return;

	String name = companion->getFirstName();

	if (!equipCommandFor(item).isEmpty())
		menu->addRadialMenuItem(kItemMenuEquip, 3, UnicodeString("Equip on " + name));

	// Use, as the item offers it to the companion holding it: generate a
	// vehicle or pet from a deed, eat, read a schematic...
	ObjectMenuResponse probe(companion, item->getObjectID(), 0);
	item->fillObjectMenuResponse(&probe, companion);

	if (probe.getRadialItemByRadialID(RadialOptions::ITEM_USE) != nullptr)
		menu->addRadialMenuItem(kItemMenuUse, 3, UnicodeString("Use for " + name));

	menu->addRadialMenuItem(kItemMenuTake, 3, UnicodeString("Take"));
}

bool CompanionManager::handleItemMenu(CreatureObject* owner, SceneObject* item, byte selectID) {
	if (selectID != kItemMenuEquip && selectID != kItemMenuUse && selectID != kItemMenuTake)
		return false;

	Reference<CreatureObject*> companion = companionHoldingItem(owner, item);

	if (companion == nullptr)
		return false;

	const char* refusal = checkOwnerAndCompanion(owner, companion, kInventoryDistance);

	if (refusal != nullptr) {
		owner->sendSystemMessage(refusal);
		return true;
	}

	String name = companion->getFirstName();
	String itemName = item->getDisplayedName();

	Locker clock(companion, owner);

	if (companion->isDead() || companion->isIncapacitated()) {
		owner->sendSystemMessage(name + " cannot do that now.");
		return true;
	}

	if (selectID == kItemMenuEquip) {
		String command = equipCommandFor(item);

		if (command.isEmpty())
			return true;

		if (companion->isInCombat()) {
			owner->sendSystemMessage(name + " cannot change equipment in combat.");
			return true;
		}

		String args = String::valueOf(companion->getObjectID()) + " 4 0 0 0";
		int result = runCommand(companion, command, item->getObjectID(), UnicodeString(args));

		if (result == QueueCommand::SUCCESS)
			owner->sendSystemMessage(name + " equips " + itemName + ".");
		else
			owner->sendSystemMessage(name + " cannot equip " + itemName + ".");

		return true;
	}

	if (selectID == kItemMenuUse) {
		{
			Locker itemLock(item, companion);
			item->handleObjectMenuSelect(companion, RadialOptions::ITEM_USE);
		}

		// The item's own messages go to the companion, who has no client.
		owner->sendSystemMessage(name + " uses " + itemName + ".");

		return true;
	}

	// Take: into the owner's inventory, as a drag would.
	ManagedReference<SceneObject*> ownerInventory = owner->getSlottedObject("inventory");
	auto zoneServer = owner->getZoneServer();

	if (ownerInventory == nullptr || zoneServer == nullptr)
		return true;

	Locker itemLock(item, companion);
	String error;

	if (ownerInventory->canAddObject(item, -1, error) != 0) {
		owner->sendSystemMessage("You have no room for " + itemName + ".");
		return true;
	}

	if (!zoneServer->getObjectController()->transferObject(item, ownerInventory, -1, true))
		owner->sendSystemMessage("Could not take " + itemName + ".");

	return true;
}

/*
				Copyright <SWGEmu>
		See file COPYING for copying conditions.
*/

#ifndef COMPANIONMANAGER_H_
#define COMPANIONMANAGER_H_

#include "engine/engine.h"
#include "server/zone/Zone.h"
#include "server/zone/objects/scene/WorldCoordinates.h"
#include "CompanionControlTask.h"
#include "server/zone/objects/intangible/VehicleControlDevice.h"

struct lua_State;

namespace server {
namespace zone {
namespace packets {
namespace scene {
	class AttributeListMessage;
}
namespace object {
	class ObjectMenuResponse;
}
}
}
}

using namespace server::zone::packets::scene;
using namespace server::zone::packets::object;

// A profession ability the controller uses on its own, handed over by the
// screenplay (setCompanionActions). "when" is the moment it is tried, "target"
// who it is used on; the command itself enforces its costs and cooldowns.
class CompanionAction : public Object {
public:
	String command;
	String args;
	String when;   // peace, combat, opener, low, incap, performing, ownerdead, ownerdown, ownerbuff
	String target; // self, enemy, owner (ownerdead/ownerdown pick the fallen character)
	int intervalMs = 10000;
	Time nextTry;
};

class CompanionRecord : public Object {
public:
	uint64 companionOid = 0;
	uint64 ownerOid = 0;
	String mode = "follow";
	String stance = "assist";
	Vector<String> rotation;
	float range = 10.f;
	Vector<String> heals;
	int healThreshold = 0;
	bool stowed = false;
	int generation = 0;
	bool moving = false;
	bool pathFailing = false;
	Time pathFailedSince;
	bool pathSearched = false;
	Time lastPathSearch;
	int healWait = 0;
	// The target the companion's pets were last ordered onto (0: follow), and
	// ticks until the order is repeated for a pet that arrived later.
	uint64 petTargetId = 0;
	int petOrderWait = 0;
	// Ticks until a refused pet call is tried again (the first call is on spawn).
	int petCallWait = 300;
	// Ticks the companion has been in combat with nothing left to fight.
	int idleCombatTicks = 0;
	// Ticks until the group's other players are next swept for corpses.
	int groupSweepTicks = 0;
	// Has been in the owner's group since the call; leaving it dismisses.
	bool inOwnerGroup = false;
	Vector<Reference<CompanionAction*> > actions;
	// Skill boxes the owner has been told this companion can train, so each is
	// announced once per call.
	SortedVector<String> trainReady;
	// "Buff me" from the owner: ownerbuff actions run until this time. Starts at
	// the epoch, so nothing runs before the owner asks.
	Time ownerBuffUntil{(uint32)0};
	// What the last attempt to attack came to: a QueueCommand result, or one of
	// the ATTACK_* values below. Read by getCompanionState so a refusal is visible.
	int lastAttackResult = -1;
	float lastAttackDistance = -1.f;
	Vector3 pathGoal;
	Vector<WorldCoordinates>* path = nullptr;
	Reference<CompanionControlTask*> controlTask;

	~CompanionRecord() {
		if (path != nullptr) {
			delete path;
			path = nullptr;
		}
	}
};

class CompanionManager : public Singleton<CompanionManager>, public Object, public Logger {
public:
	static const int ATTACK_NONE = -1; // no target, or not assisting
	static const int ATTACK_OUT_OF_RANGE = -2;
	static const int ATTACK_WAITING = -3; // weapon delay or a queued command

private:
	Mutex mutex;
	VectorMap<uint64, Reference<CompanionRecord*> > records;
	SortedVector<uint64> dismissing;

public:
	CompanionManager();

	static int maxCompanionsPerOwner();

	void runControl(CompanionControlTask* task);
	bool shouldReschedule(CreatureObject* companion, int generation);

	bool dismissCompanion(CreatureObject* companion);
	void dismissForLogin(CreatureObject* companion);
	bool isDismissing(uint64 oid);
	void dismissForOwner(CreatureObject* owner);
	void dismissAll();
	void dismissIfLeavingZone(SceneObject* sceneObject, const String& newTerrainName);

	void stowCompanions(CreatureObject* owner);
	void restoreStowedCompanions(CreatureObject* owner);

	void handleDeath(CreatureObject* player, TangibleObject* attacker);

	// The owner of a called companion, or 0 when the character is not one.
	uint64 getOwnerOid(uint64 companionOid);

	// The owner examined their companion: send its character sheet (#106).
	void sendCompanionSheet(CreatureObject* viewer, CreatureObject* target);

	// The owner said something aloud. A pet's voice word (follow, stay, attack,
	// guard, ...) is an order to the owner's companions within speaking range.
	void handleOwnerSpeech(CreatureObject* owner, const String& text);

	// The examine window of a companion's datapad entry: whether it is called,
	// and its professions.
	void fillEntryAttributes(AttributeListMessage* alm, CreatureObject* viewer, const String& name);

	// The companion gained experience of this type (PlayerManager::awardExperience,
	// companion locked). Tells the owner about each box it can now train.
	void notifyExperience(CreatureObject* companion, const String& xpType);

	// The companion whose inventory holds this item at its top level, when it
	// belongs to this owner; otherwise nullptr.
	Reference<CreatureObject*> companionHoldingItem(CreatureObject* owner, SceneObject* item);

	// Radial on an item in a companion's inventory, opened by its owner (owner
	// and item locked): Equip on <name>, Use for <name>, Take.
	void fillItemMenu(CreatureObject* owner, SceneObject* item, ObjectMenuResponse* menu);

	// One of those entries chosen (owner locked, item not). True when it was
	// one of them, so the item's own handler is skipped.
	bool handleItemMenu(CreatureObject* owner, SceneObject* item, byte selectID);

	bool prepareCompanionTrade(CreatureObject* trader, CreatureObject* target);
	void acceptCompanionTrade(CreatureObject* trader);
	void verifyCompanionTrade(CreatureObject* trader);

private:
	bool dismissLocked(CreatureObject* companion);
	void stowLocked(CreatureObject* companion);
	bool beginDismissing(uint64 oid);
	void endDismissing(uint64 oid);
	Reference<CompanionRecord*> findRecord(uint64 companionOid);
	Reference<CompanionRecord*> takeRecord(uint64 companionOid);
	int countForOwner(uint64 ownerOid);
	Vector<uint64> oidsForOwner(uint64 ownerOid);
	bool ownsCharacter(uint32 accountId, uint64 characterOid, uint32 galaxyId);
	bool placeBeside(CreatureObject* companion, CreatureObject* owner);
	void bringBackAlive(CreatureObject* creature);
	void revivePartial(CreatureObject* creature);
	void startTask(CompanionRecord* record, CreatureObject* companion, CreatureObject* owner);
	void tryJoinOwnerGroup(CreatureObject* owner, CreatureObject* companion);
	int runCommand(CreatureObject* creature, const String& commandName, uint64 targetId, const UnicodeString& args);
	bool validAttackTarget(CreatureObject* companion, SceneObject* target);
	// A valid target within the engage range of the owner that has the owner,
	// the companion or one of the group on its defender list.
	bool fightingParty(CreatureObject* companion, SceneObject* target, const Vector3& ownerWorld, const SortedVector<uint64>& party);
	// Drops defenders that are no longer fighting the party; with none left
	// the companion leaves combat, as a player's /peace would.
	void dropStaleDefenders(CreatureObject* companion, const Vector3& ownerWorld, const SortedVector<uint64>& party);
	// Drops dead NPCs from a player's defender list (the player locked). Core3
	// takes a corpse off its killer's list only, so the owner and the group's
	// players stayed in combat after a companion's killing blow (#109).
	void dropDeadDefenders(CreatureObject* player);
	static float engageRange();
	bool healthBelow(CreatureObject* creature, int thresholdPercent);
	bool tryHeal(CreatureObject* companion, CreatureObject* patient, const Vector<String>& heals);
	int assist(CreatureObject* companion, const String& stance, const Vector<String>& rotation, float range, float rangeToTarget, uint64 targetId);
	void moveCompanion(CreatureObject* companion, CompanionRecord* record, const Vector3& goalLocal, CellObject* goalCell, Zone* zone, float speed, bool forceStop);
	bool immersiveMounts();
	VehicleControlDevice* createLoaner(CreatureObject* companion);
	void destroyLoaners(CreatureObject* companion);
	bool mountVehicle(CreatureObject* companion);
	void storeVehicle(CreatureObject* companion);
	void storeStrayVehicles(CreatureObject* companion);
	void teleportBeside(CreatureObject* companion, CreatureObject* owner);
	void standUp(CreatureObject* companion);
	bool runActions(CreatureObject* companion, CreatureObject* owner, CompanionRecord* record, const Vector<Reference<CompanionAction*> >& actions,
			const Vector<uint64>& memberOids, uint64 attackTargetId);
	void callBestPet(CreatureObject* companion);
	void orderPets(CreatureObject* companion, CompanionRecord* record, uint64 targetId);
	bool canConsentTrade(CreatureObject* trader, CreatureObject* companion);
	void abortOpenTrade(CreatureObject* companion);

	String spawnCompanion(CreatureObject* owner, uint64 characterOid, CreatureObject*& outCompanion);

public:
	static int luaGetAccountCharacters(lua_State* L);
	static int luaSpawnCompanion(lua_State* L);
	static int luaDismissCompanion(lua_State* L);
	static int luaGetCompanions(lua_State* L);
	static int luaGetCompanionOwner(lua_State* L);
	static int luaSetCompanionMode(lua_State* L);
	static int luaSetCompanionStance(lua_State* L);
	static int luaSetCompanionRotation(lua_State* L);
	static int luaSetCompanionHeals(lua_State* L);
	static int luaCompanionPerform(lua_State* L);
	static int luaGetCompanionState(lua_State* L);
	static int luaReviveCompanion(lua_State* L);
	static int luaOpenCompanionInventory(lua_State* L);
	static int luaSetCompanionActions(lua_State* L);
	static int luaCompanionBuffOwner(lua_State* L);
	static int luaGetCompanionEquippable(lua_State* L);
	static int luaCompanionEquip(lua_State* L);
	static int luaGetCompanionSheet(lua_State* L);
	static int luaOpenCompanionDatapad(lua_State* L);
};

#endif /* COMPANIONMANAGER_H_ */

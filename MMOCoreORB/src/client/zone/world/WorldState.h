/*
 * WorldState.h
 *
 * The client's live picture of the world: our own character, the creatures
 * and players the server has told us about, our group and its leader.
 *
 * Packet handlers feed it from the zone's task threads; tick() runs on the
 * thread that holds the session (stayConnected) and turns accumulated
 * changes into --json-events lines, coalesced and rate-limited so a busy
 * area does not flood the consumer.
 *
 * Coordinates follow Core3: x and y are the ground plane, z is height.
 * Inside a building they are relative to the cell in cellId.
 */

#ifndef WORLDSTATE_H_
#define WORLDSTATE_H_

#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

#include "engine/engine.h"
#include "engine/util/JSONSerializationType.h"

class ClientCore;

class WorldObject {
public:
	enum DirtyFlags {
		DIRTY_NAME = 1 << 0,
		DIRTY_POSTURE = 1 << 1,
		DIRTY_STATES = 1 << 2,
		DIRTY_HAM = 1 << 3,
		DIRTY_GROUP = 1 << 4,
		DIRTY_TARGET = 1 << 5,
		DIRTY_PVP = 1 << 6,
		DIRTY_LEVEL = 1 << 7,
		DIRTY_DEFENDERS = 1 << 8,
		DIRTY_PARENT = 1 << 9,
		DIRTY_INVITER = 1 << 10,
		DIRTY_KIND = 1 << 11,
		DIRTY_PERFORMANCE = 1 << 12,
		DIRTY_SPEED = 1 << 13,
		DIRTY_WEAPON = 1 << 14,
		DIRTY_MOUNT = 1 << 15,
	};

	uint64 objectID;
	uint32 crc;
	uint32 typeTag;	// 'CREO', 'PLAY', 'GRUP', 'SCLT', ... from the first baseline seen
	uint64 parentID;

	float x, y, z;
	uint32 movementCounter;
	int speed;

	// Creature fields (CREO 3 and 6)
	bool hasCreo3;
	bool hasCreo6;
	bool isPlayer;
	String name;
	uint8 posture;
	uint64 states;
	int level;
	uint64 groupID;
	uint64 inviterID;
	uint64 inviteCounter;	// rises with every invite, so a second one from the same player shows
	uint64 targetID;
	uint64 weaponID;
	uint64 creatureLink;	// CREO 3: owner of a vehicle or pet mount, 0 otherwise
	int ham[9];
	int maxHam[9];
	int wounds[9];
	std::vector<uint64> defenders;

	// Where this object is kept (UpdateContainmentMessage). -1 is inside a
	// volume container; 4 and above is slotted onto the parent.
	bool hasContainment;
	int containment;
	String stf;				// "file:key" from the tangible name, empty if none
	String templatePath;	// iff path when the crc is one we recognise

	// WeaponRanges object controller message (0x140), metres
	bool hasWeaponRange;
	float idealRange;
	float maxRange;

	// CREO 6 performance (animation + performance index) and CREO 4 listen target
	bool hasPerformance;
	String performanceAnimation;
	int performanceType;	// performance index, 0 when not performing
	uint64 listenToID;
	bool hasCreo4;

	// CREO 4 speed. effectiveRunSpeed is runSpeed * speedMultiplierMod,
	// which is what the server's speed check allows.
	float accelerationBase;
	float accelerationMod;
	float speedMultiplierBase;
	float speedMultiplierMod;
	float runSpeed;
	float walkSpeed;

	bool hasPvp;
	uint32 pvpStatus;
	uint32 faction;

	// Intangible baseline 3 (control devices). status 1 = called into the world.
	bool hasItno;
	uint32 itnoStatus;

	// mounted event bookkeeping: -1 until first seen
	int mountAnnounced;
	uint64 announcedVehicle;

	// Event bookkeeping
	bool baselinesDone;	// SceneEndBaselines seen
	bool announced;
	uint32 dirty;
	bool moved;
	uint64 lastMoveEventMs;
	float lastEventX, lastEventY, lastEventZ;
	uint64 lastEventParentID;

	WorldObject(uint64 oid = 0);

	bool isCreature() const {
		return typeTag == 0x4352454F; // 'CREO'
	}

	bool isAlive() const {
		return posture != 13 && posture != 14;
	}
};

/**
 * Where an object is. Inside a building x/y/z are relative to the
 * building (every cell of a building shares its frame) and cellID is the
 * cell; outdoors cellID is 0 and they are world coordinates.
 */
struct ObjectPosition {
	float x, y, z;
	uint64 cellID;
	uint64 buildingID;	// the cell's parent if we know it, else 0
	uint32 counter;		// movement counter of the last transform
	int speed;

	ObjectPosition() : x(0), y(0), z(0), cellID(0), buildingID(0), counter(0), speed(0) {
	}

	/**
	 * Coordinates in this frame can be compared with other's: both outdoors,
	 * the same cell, or two cells of the same known building.
	 */
	bool sameFrame(const ObjectPosition& other) const {
		if (cellID == 0 || other.cellID == 0)
			return cellID == other.cellID;

		return cellID == other.cellID || (buildingID != 0 && buildingID == other.buildingID);
	}
};

struct CommandNote {
	uint32 actionCount;
	String command;
	String requestId;
	bool ok;
	int error;
	String errorName;
	int detail;
	float cooldown;
};

class WorldState : public Mutex, public Logger {
	ClientCore* core;

	std::unordered_map<uint64, WorldObject> objects;

	uint64 selfID;
	String planet;

	// Group (GRUP 6): members in list order, the leader is the first
	uint64 groupObjectID;
	std::vector<std::pair<uint64, String>> groupMembers;
	bool groupDirty;
	uint64 lastAnnouncedInviter;
	uint64 lastAnnouncedInviteCounter;

	// Optional leader by name; empty = the group leader
	String leaderName;
	uint64 lastLeaderID;

	// Chat rooms we were told about (ChatRoomList): id -> path
	std::unordered_map<uint32, std::string> roomPaths;

	// Last "@group:..." system message (stf key) and when it arrived, so the
	// companion can tell a kick from a disband
	String lastGroupMessage;
	uint64 lastGroupMessageMs;

	// The server moved us (DataTransform to our own creature: a bounce-back,
	// teleport or synchronize), waiting for the mover to take it
	bool selfCorrectionPending;
	ObjectPosition selfCorrection;

	// Scene starts seen (CmdStartScene), so the mover notices a zone change
	uint32 sceneCount;

	// World events produced while handling packets, emitted by tick()
	std::vector<std::pair<std::string, JSONSerializationType>> pendingEvents;
	std::deque<CommandNote> commandNotes;
	std::vector<String> abilityResultIds;

	// Belongings changed since the last inventory event
	bool inventoryDirty;
	String lastPerformanceKey;
	std::vector<std::pair<uint64, String>> removedCreatures;

	// Last "@pet/..." system message, so a call/store can explain a refusal
	String lastPetMessage;
	uint64 lastPetMessageMs;
	String lastVehicleKey;

	// Settings (top-level option "world")
	bool eventsEnabled;
	int moveEventMs;		// tracked creatures (self, group, leader, targets, attackers)
	int nearbyMoveEventMs;	// everything else, 0 = no move events
	float moveThreshold;	// metres before a move is worth an event
	int snapshotSeconds;	// periodic "state" event, 0 = off
	uint64 lastSnapshotMs;

public:
	WorldState(ClientCore* core);

	// ===== Fed by ZonePacketHandler =====

	void onStartScene(uint64 selfOid, const String& terrain, float x, float z, float y);
	void onCreate(uint64 oid, uint32 crc, float x, float z, float y);
	void onEndBaselines(uint64 oid);
	void onDestroy(uint64 oid);
	void onContainment(uint64 oid, uint64 parentOid, int type);
	void onTransform(uint64 oid, uint64 parentOid, float x, float z, float y, uint32 counter, int speed);

	/**
	 * A DataTransform / DataTransformWithParent object controller message
	 * from the server: someone was teleported (sent to everyone in range,
	 * including the one moved) or our own position was corrected.
	 */
	void onServerTransform(uint64 oid, uint64 parentOid, float x, float z, float y, uint32 counter, float speed);
	void onBaseline(uint64 oid, uint32 typeTag, uint8 number, Message* pack);
	void onDelta(uint64 oid, uint32 typeTag, uint8 number, Message* pack);
	void onPvpStatus(uint64 oid, uint32 pvpStatus, uint32 faction);
	void onCombatAction(uint64 attackerOid, uint64 defenderOid, uint8 hit, uint32 animationCRC);
	void onRoomList(Message* pack);

	/** WeaponRanges (object controller 0x140): ideal and max range in metres. */
	void onWeaponRanges(uint64 weaponOid, float ideal, float maxRange);

	/**
	 * A CommandQueueRemove we sent. Assist uses it for per-ability cooldowns.
	 * request ids "assist" and "attack" also become an abilityResult event.
	 */
	void noteCommandResult(uint32 actionCount, const String& command, const String& requestId, bool ok, int error, const String& errorName, int detail, float cooldown);

	/** commandResult for this request id should also be emitted as abilityResult. */
	void expectAbilityResult(const String& requestId);

	// ===== Queries (thread-safe) =====

	uint64 getSelfID();
	uint64 getSelfTargetID();
	uint64 getLeaderID();
	String getObjectName(uint64 oid);
	String getRoomPath(uint32 roomID);

	/**
	 * Resolve a target spec from the control channel: "self", "leader",
	 * "target" (our current target), a first name (case-insensitive) or a
	 * numeric object id. Returns false if nothing matches.
	 */
	bool resolveTarget(const String& spec, uint64& oid);

	/**
	 * An item we are carrying or wearing. spec is an object id or a
	 * case-insensitive substring of its name, string id or template path.
	 * More than one substring match is an error.
	 */
	bool resolveItem(const String& spec, uint64& oid, String& error);

	/** Our inventory container, 0 if we have not been told about it yet. */
	uint64 getInventoryID();

	/** transferitemweapon, transferitemarmor or transferitemmisc for this item. */
	String equipCommandFor(uint64 oid, const String& kindOverride, String& error);

	/** Our own look-at target, set when we send a target update. */
	void setSelfTarget(uint64 oid);

	/**
	 * Combat fields for one creature. present is false if we have not seen
	 * it (or it was destroyed). effectiveRunSpeed is 0 until CREO 4 arrives.
	 * weaponMaxRange is 0 until a WeaponRanges message for its weapon arrives.
	 */
	struct CombatView {
		bool present;
		bool player;
		bool inCombat;
		bool alive;
		uint8 posture;
		uint64 targetID;
		uint64 weaponID;
		float weaponIdealRange;
		float weaponMaxRange;
		float effectiveRunSpeed;

		CombatView() : present(false), player(false), inCombat(false), alive(true), posture(0), targetID(0), weaponID(0), weaponIdealRange(0), weaponMaxRange(0), effectiveRunSpeed(0) {
		}
	};

	bool getCombatView(uint64 oid, CombatView& view);

	/** The latest CommandQueueRemove notes, oldest first. Assist reads them once per tick. */
	void takeCommandNotes(std::vector<CommandNote>& out);

	/** Follow this player instead of the group leader (empty = group leader). */
	void setLeaderName(const String& name);

	/** The configured leader name, empty if the group leader is used. */
	String getLeaderName();

	/**
	 * True if a name as the server shows it ("Jorn Takka [SWGEmu-Admin]",
	 * colour codes and all) is the configured leader. Player first names
	 * are unique, so the first name decides, without regard to case.
	 */
	bool isLeaderName(const String& name);

	/** Our group (CREO 6 group id), 0 if none. */
	uint64 getSelfGroupID();

	/**
	 * Who invited us to a group (CREO 6), 0 if no invite is pending, and the
	 * invite counter, which changes with every invite.
	 */
	uint64 getSelfInviterID(uint64* counter = nullptr);

	/** Leader of our group (first member) and its name, 0 if none. */
	uint64 getGroupLeader(String& name);

	/** Remember a "@group:..." system message, e.g. "group:disbanded". */
	void onGroupMessage(const String& stf);

	/** Remember a system message. "@pet/..." is kept for vehicle call/store. */
	void onSystemMessage(const String& stf);

	/** The last "@pet/..." system message at or after sinceMs, empty if none. */
	String getPetMessageSince(uint64 sinceMs);

	/**
	 * Riding a vehicle or creature mount: CREO state RIDINGMOUNT, posture
	 * driving/riding, or slotted into another creature at arrangement 4
	 * (PlayerArrangement::RIDER). One slot, one rider.
	 */
	bool isRiding(uint64 oid);

	/** True when we are inside a cell and not riding. Vehicles cannot be called there. */
	bool isIndoors(uint64 oid);

	/**
	 * Run speed the server's speed check allows for this rider: the mount's
	 * CREO 4 run speed times its multiplier, or the rider's own if that is
	 * already higher (mount updates the rider's run speed). 0 if unknown.
	 */
	float mountRunSpeed(uint64 riderOid);

	/**
	 * Our datapad vehicle. haveDevice is false when the datapad has no
	 * vehicle control device. called means the device status is 1 or the
	 * vehicle creature is in the world. speed is metres per second.
	 */
	struct VehicleView {
		bool haveDevice;
		uint64 deviceId;
		String name;
		String templatePath;
		bool called;
		uint64 vehicleId;
		bool mounted;
		float speed;
		bool indoors;
		bool inCombat;

		VehicleView() : haveDevice(false), deviceId(0), called(false), vehicleId(0), mounted(false), speed(0), indoors(false), inCombat(false) {
		}
	};

	bool getOwnVehicle(VehicleView& view);

	/**
	 * A vehicle control device in our datapad. spec empty = the one that is
	 * called, else the first. Otherwise an id or a name / template substring.
	 */
	bool resolveVehicleDevice(const String& spec, uint64& deviceId, String& error);

	/** The last group system message at or after sinceMs, empty if none. */
	String getGroupMessageSince(uint64 sinceMs);

	// ===== Positions =====

	/** Position of a known object; false if we have not seen it (or it was destroyed). */
	bool getPosition(uint64 oid, ObjectPosition& pos);

	/** True once the creature's baselines have arrived and it was not destroyed since. */
	bool isPresent(uint64 oid);

	/** Planet name from CmdStartScene, e.g. "tatooine". */
	String getPlanet();

	/** Number of scene starts so far; changes when we zone (or zone in again). */
	uint32 getSceneCount();

	uint8 getSelfPosture();

	/** We moved ourselves: keep the model (and the self event) up to date. */
	void setSelfPosition(float x, float y, float z, uint64 cellID, uint32 counter, int speed);

	/** Take a pending server correction of our own position, if any. */
	bool takeSelfCorrection(ObjectPosition& pos);

	/** Full picture of the world, as the "state" event carries it. */
	JSONSerializationType snapshot();

	/** Emit what changed since the last call. Call often (every 50-250ms). */
	void tick();

private:
	WorldObject& getOrCreate(uint64 oid);
	WorldObject* find(uint64 oid);

	void parseCreo3(WorldObject& obj, Message* pack);
	void parseCreo6(WorldObject& obj, Message* pack);
	void parseGroup6(uint64 oid, Message* pack);
	bool applyCreo3Delta(WorldObject& obj, uint16 index, Message* pack);
	bool applyItno3Delta(WorldObject& obj, uint16 index, Message* pack);
	bool applyCreo4Delta(WorldObject& obj, uint16 index, Message* pack);
	bool applyCreo6Delta(WorldObject& obj, uint16 index, Message* pack);
	bool applyGroup6Delta(uint16 index, Message* pack);

	void parseCreo4(WorldObject& obj, Message* pack);
	void parseTangibleName(WorldObject& obj, Message* pack);
	void parseItno3(WorldObject& obj, Message* pack);

	bool isBelongingLocked(const WorldObject& obj) const;
	bool chainTouchesSelf(uint64 parent) const;
	void noteInventoryLocked(const WorldObject& obj);
	const char* containerTemplate(uint32 crc) const;
	JSONSerializationType itemJSON(const WorldObject& obj) const;
	JSONSerializationType itemsJSON() const;
	JSONSerializationType performanceJSON(const WorldObject& obj) const;
	JSONSerializationType movementJSON(const WorldObject& obj) const;
	JSONSerializationType listenersJSON() const;
	String performanceKeyLocked(const WorldObject& obj) const;
	void fillWeaponRangeLocked(const WorldObject& creature, float& ideal, float& maxRange) const;

	void noteDeathTransition(WorldObject& obj, uint8 oldPosture);

	uint64 getLeaderIDLocked();
	void applyTransformLocked(WorldObject& obj, uint64 parentOid, float x, float z, float y, uint32 counter, int speed);
	void fillPositionLocked(const WorldObject& obj, ObjectPosition& pos);
	bool isTrackedLocked(const WorldObject& obj, uint64 leaderID);

	bool isRidingLocked(const WorldObject& obj) const;
	bool isMountParentLocked(uint64 parentId) const;
	bool isVehicleDeviceLocked(const WorldObject& obj) const;
	uint64 findLinkedVehicleLocked(uint64 ownerId) const;
	void fillVehicleViewLocked(VehicleView& view) const;
	JSONSerializationType vehicleStateJSON() const;
	String vehicleStateKeyLocked() const;
	void appendMountFields(JSONSerializationType& json, const WorldObject& obj) const;
	void queueMountTransition(WorldObject& obj, uint64 leaderID, std::vector<std::pair<std::string, JSONSerializationType>>& out);

	JSONSerializationType objectJSON(const WorldObject& obj, bool full);
	JSONSerializationType selfJSON(const WorldObject& obj);
	JSONSerializationType groupJSON();
	void addPosition(JSONSerializationType& json, const WorldObject& obj);
	void queueEvent(const char* event, const JSONSerializationType& fields);

public:
	static const char* getPostureName(uint8 posture);
	static String getFactionName(uint32 faction);
};

#endif /* WORLDSTATE_H_ */

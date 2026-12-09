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
	uint64 targetID;
	uint64 weaponID;
	int ham[9];
	int maxHam[9];
	int wounds[9];
	std::vector<uint64> defenders;

	bool hasPvp;
	uint32 pvpStatus;
	uint32 faction;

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

	// Optional leader by name; empty = the group leader
	String leaderName;
	uint64 lastLeaderID;

	// Chat rooms we were told about (ChatRoomList): id -> path
	std::unordered_map<uint32, std::string> roomPaths;

	// Last "@group:..." system message (stf key) and when it arrived, so the
	// companion can tell a kick from a disband
	String lastGroupMessage;
	uint64 lastGroupMessageMs;

	// World events produced while handling packets, emitted by tick()
	std::vector<std::pair<std::string, JSONSerializationType>> pendingEvents;
	std::vector<std::pair<uint64, String>> removedCreatures;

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
	void onBaseline(uint64 oid, uint32 typeTag, uint8 number, Message* pack);
	void onDelta(uint64 oid, uint32 typeTag, uint8 number, Message* pack);
	void onPvpStatus(uint64 oid, uint32 pvpStatus, uint32 faction);
	void onCombatAction(uint64 attackerOid, uint64 defenderOid, uint8 hit, uint32 animationCRC);
	void onRoomList(Message* pack);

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

	/** Our own look-at target, set when we send a target update. */
	void setSelfTarget(uint64 oid);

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

	/** Who invited us to a group (CREO 6), 0 if no invite is pending. */
	uint64 getSelfInviterID();

	/** Leader of our group (first member) and its name, 0 if none. */
	uint64 getGroupLeader(String& name);

	/** Remember a "@group:..." system message, e.g. "group:disbanded". */
	void onGroupMessage(const String& stf);

	/** The last group system message at or after sinceMs, empty if none. */
	String getGroupMessageSince(uint64 sinceMs);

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
	bool applyCreo6Delta(WorldObject& obj, uint16 index, Message* pack);
	bool applyGroup6Delta(uint16 index, Message* pack);

	void noteDeathTransition(WorldObject& obj, uint8 oldPosture);

	uint64 getLeaderIDLocked();
	bool isTrackedLocked(const WorldObject& obj, uint64 leaderID);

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

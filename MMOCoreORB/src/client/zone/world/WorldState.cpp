/*
 * WorldState.cpp
 *
 * Packet layouts follow the server's writers:
 *   CREO 3/6 baselines  server/zone/packets/creature/CreatureObjectMessage{3,6}.h
 *                       (+ tangible/TangibleObjectMessage{3,6}.h)
 *   CREO 3/6 deltas     creature/CreatureObjectDeltaMessage{3,6}.h, setHAM/setWounds/
 *                       defender updates in CreatureObject/TangibleObjectImplementation.cpp
 *   GRUP 6              group/GroupObjectMessage6.h, GroupObjectDeltaMessage6.h
 *   list updates        scene/variables/DeltaVector.h
 */

#include "WorldState.h"

#include "client/ClientCore.h"

namespace {
	const uint32 TAG_CREO = 0x4352454F;
	const uint32 TAG_PLAY = 0x504C4159;
	const uint32 TAG_GRUP = 0x47525550;

	const uint32 FACTION_IMPERIAL = 0xDB4ACC54;
	const uint32 FACTION_REBEL = 0x16148850;

	const uint32 PVP_PLAYER = 0x10;	// ObjectFlag::PLAYER

	const uint64 STATE_COMBAT = 0x02;	// CreatureState::COMBAT

	const int MAX_PENDING_EVENTS = 1000;

	// DeltaVector list operations (server/zone/objects/scene/variables/DeltaVector.h)
	enum ListOp {
		LIST_REMOVE = 0,
		LIST_ADD = 1,
		LIST_SET = 2,
		LIST_SETALL = 3,
		LIST_CLEAR = 4,
	};

	/**
	 * A DeltaVector<int> as sent in baselines (size, update counter, values)
	 * into a fixed array, e.g. HAM, max HAM or wounds.
	 */
	void parseIntList(Message* pack, int* values, int maxSize) {
		uint32 count = pack->parseInt();
		pack->parseInt(); // update counter

		for (uint32 i = 0; i < count; ++i) {
			int value = pack->parseSignedInt();

			if ((int) i < maxSize)
				values[i] = value;
		}
	}

	/**
	 * A DeltaVector<int> update (count, update counter, operations).
	 * Returns false on an operation we do not understand, in which case the
	 * rest of the delta message cannot be parsed either.
	 */
	bool applyIntListDelta(Message* pack, int* values, int maxSize) {
		uint32 count = pack->parseInt();
		pack->parseInt(); // update counter

		for (uint32 i = 0; i < count; ++i) {
			uint8 op = pack->parseByte();

			switch (op) {
			case LIST_REMOVE:
				pack->parseShort();
				break;
			case LIST_ADD:
			case LIST_SET: {
				uint16 index = pack->parseShort();
				int value = pack->parseSignedInt();

				if (index < maxSize)
					values[index] = value;
				break;
			}
			case LIST_SETALL: {
				uint16 size = pack->parseShort();

				for (int j = 0; j < size; ++j) {
					int value = pack->parseSignedInt();

					if (j < maxSize)
						values[j] = value;
				}
				break;
			}
			case LIST_CLEAR:
				break;
			default:
				return false;
			}
		}

		return true;
	}

	bool applyLongListDelta(Message* pack, std::vector<uint64>& values) {
		uint32 count = pack->parseInt();
		pack->parseInt(); // update counter

		for (uint32 i = 0; i < count; ++i) {
			uint8 op = pack->parseByte();

			switch (op) {
			case LIST_REMOVE: {
				uint16 index = pack->parseShort();

				if (index < values.size())
					values.erase(values.begin() + index);
				break;
			}
			case LIST_ADD: {
				uint16 index = pack->parseShort();
				uint64 value = pack->parseLong();

				if (index <= values.size())
					values.insert(values.begin() + index, value);
				else
					values.push_back(value);
				break;
			}
			case LIST_SET: {
				uint16 index = pack->parseShort();
				uint64 value = pack->parseLong();

				if (index >= values.size())
					values.resize(index + 1, 0);

				values[index] = value;
				break;
			}
			case LIST_SETALL: {
				uint16 size = pack->parseShort();
				values.clear();

				for (int j = 0; j < size; ++j)
					values.push_back(pack->parseLong());
				break;
			}
			case LIST_CLEAR:
				values.clear();
				break;
			default:
				return false;
			}
		}

		return true;
	}

	JSONSerializationType intArray(const int* values, int size) {
		JSONSerializationType array = JSONSerializationType::array();

		for (int i = 0; i < size; ++i)
			array.push_back(values[i]);

		return array;
	}

	String firstName(const String& name) {
		int space = name.indexOf(' ');
		return space == -1 ? name : name.subString(0, space);
	}

	/**
	 * Drop SWG colour codes ("\#rrggbb" and "\#."), which the server adds to
	 * the names of staff characters: "Name \#ffff00[Tag]\#." -> "Name [Tag]"
	 */
	String stripColorCodes(const String& text) {
		StringBuffer out;
		int i = 0;
		int len = text.length();

		while (i < len) {
			if (text.charAt(i) == '\\' && i + 1 < len && text.charAt(i + 1) == '#') {
				if (i + 2 < len && text.charAt(i + 2) == '.')
					i += 3;
				else
					i += Math::min(8, len - i);

				continue;
			}

			out << text.charAt(i);
			++i;
		}

		return out.toString().trim();
	}
}

// ===== WorldObject =====

WorldObject::WorldObject(uint64 oid) {
	objectID = oid;
	crc = 0;
	typeTag = 0;
	parentID = 0;
	x = y = z = 0.f;
	movementCounter = 0;
	speed = 0;

	hasCreo3 = false;
	hasCreo6 = false;
	isPlayer = false;
	posture = 0;
	states = 0;
	level = 0;
	groupID = 0;
	inviterID = 0;
	inviteCounter = 0;
	targetID = 0;
	weaponID = 0;

	for (int i = 0; i < 9; ++i) {
		ham[i] = 0;
		maxHam[i] = 0;
		wounds[i] = 0;
	}

	hasPvp = false;
	pvpStatus = 0;
	faction = 0;

	baselinesDone = false;
	announced = false;
	dirty = 0;
	moved = false;
	lastMoveEventMs = 0;
	lastEventX = lastEventY = lastEventZ = 0.f;
	lastEventParentID = 0;
}

// ===== WorldState =====

WorldState::WorldState(ClientCore* clientCore) : Mutex("WorldState"), Logger("WorldState") {
	core = clientCore;

	selfID = 0;
	groupObjectID = 0;
	groupDirty = false;
	lastAnnouncedInviter = 0;
	lastAnnouncedInviteCounter = 0;
	lastLeaderID = 0;
	lastGroupMessageMs = 0;
	selfCorrectionPending = false;
	sceneCount = 0;

	eventsEnabled = true;
	moveEventMs = 500;
	nearbyMoveEventMs = 5000;
	moveThreshold = 0.5f;
	snapshotSeconds = 0;
	lastSnapshotMs = 0;

	if (core != nullptr) {
		eventsEnabled = core->options.get<bool>("/world/events", true);
		moveEventMs = core->options.get<int>("/world/moveEventMs", moveEventMs);
		nearbyMoveEventMs = core->options.get<int>("/world/nearbyMoveEventMs", nearbyMoveEventMs);
		moveThreshold = core->options.get<float>("/world/moveThreshold", moveThreshold);
		snapshotSeconds = core->options.get<int>("/world/snapshotSeconds", snapshotSeconds);

		std::string leader = core->options.get<std::string>("/leader", "");
		leaderName = String(leader.c_str());
	}

	setLogLevel(static_cast<Logger::LogLevel>(ClientCore::getLogLevel()));
}

WorldObject& WorldState::getOrCreate(uint64 oid) {
	auto it = objects.find(oid);

	if (it != objects.end())
		return it->second;

	return objects.emplace(oid, WorldObject(oid)).first->second;
}

WorldObject* WorldState::find(uint64 oid) {
	auto it = objects.find(oid);
	return it != objects.end() ? &it->second : nullptr;
}

void WorldState::queueEvent(const char* event, const JSONSerializationType& fields) {
	if (pendingEvents.size() >= MAX_PENDING_EVENTS)
		pendingEvents.erase(pendingEvents.begin());

	pendingEvents.emplace_back(event, fields);
}

void WorldState::onStartScene(uint64 selfOid, const String& terrain, float x, float z, float y) {
	Locker locker(this);

	selfID = selfOid;

	// "terrain/naboo.trn" -> "naboo"
	String name = terrain;
	int slash = name.lastIndexOf('/');
	if (slash != -1)
		name = name.subString(slash + 1);
	int dot = name.indexOf('.');
	if (dot != -1)
		name = name.subString(0, dot);
	planet = name;

	++sceneCount;
	selfCorrectionPending = false;

	WorldObject& self = getOrCreate(selfOid);
	self.x = x;
	self.y = y;
	self.z = z;
	self.isPlayer = true;
}

void WorldState::onCreate(uint64 oid, uint32 crc, float x, float z, float y) {
	Locker locker(this);

	WorldObject& obj = getOrCreate(oid);
	obj.crc = crc;
	obj.x = x;
	obj.y = y;
	obj.z = z;
}

void WorldState::onEndBaselines(uint64 oid) {
	// tick() announces a creature once this has arrived, so objectAdded
	// carries the baselines and PvP status rather than half of them.
	Locker locker(this);
	getOrCreate(oid).baselinesDone = true;
}

void WorldState::onDestroy(uint64 oid) {
	Locker locker(this);

	auto it = objects.find(oid);

	if (it == objects.end())
		return;

	if (it->second.announced && it->second.isCreature())
		removedCreatures.emplace_back(oid, it->second.name);

	if (oid == groupObjectID) {
		groupObjectID = 0;
		groupMembers.clear();
		groupDirty = true;
	}

	objects.erase(it);
}

void WorldState::onContainment(uint64 oid, uint64 parentOid, int type) {
	Locker locker(this);

	WorldObject& obj = getOrCreate(oid);

	if (obj.parentID != parentOid) {
		obj.parentID = parentOid;
		obj.dirty |= WorldObject::DIRTY_PARENT;
	}

	// A player object (PLAY) inside a creature makes that creature a player
	if (obj.typeTag == TAG_PLAY && parentOid != 0) {
		WorldObject& owner = getOrCreate(parentOid);

		if (!owner.isPlayer) {
			owner.isPlayer = true;
			owner.dirty |= WorldObject::DIRTY_KIND;
		}
	}
}

void WorldState::onTransform(uint64 oid, uint64 parentOid, float x, float z, float y, uint32 counter, int speed) {
	Locker locker(this);

	WorldObject& obj = getOrCreate(oid);

	// Packets are handled on more than one task thread, so an older
	// transform can arrive after a newer one: drop it.
	if (counter != 0 && obj.movementCounter != 0 && counter < obj.movementCounter && obj.movementCounter - counter < 1000)
		return;

	applyTransformLocked(obj, parentOid, x, z, y, counter, speed);
}

void WorldState::onServerTransform(uint64 oid, uint64 parentOid, float x, float z, float y, uint32 counter, float speed) {
	Locker locker(this);

	WorldObject& obj = getOrCreate(oid);

	// A teleport wins over whatever we believed, whatever its counter
	applyTransformLocked(obj, parentOid, x, z, y, counter, (int) speed);

	if (oid == selfID) {
		selfCorrectionPending = true;
		fillPositionLocked(obj, selfCorrection);
	}
}

void WorldState::applyTransformLocked(WorldObject& obj, uint64 parentOid, float x, float z, float y, uint32 counter, int speed) {
	obj.movementCounter = counter;
	obj.x = x;
	obj.y = y;
	obj.z = z;
	obj.speed = speed;

	if (obj.parentID != parentOid) {
		obj.parentID = parentOid;
		obj.dirty |= WorldObject::DIRTY_PARENT;
	}

	obj.moved = true;
}

void WorldState::onPvpStatus(uint64 oid, uint32 pvpStatus, uint32 faction) {
	Locker locker(this);

	WorldObject& obj = getOrCreate(oid);

	if (!obj.hasPvp || obj.pvpStatus != pvpStatus || obj.faction != faction) {
		obj.hasPvp = true;
		obj.pvpStatus = pvpStatus;
		obj.faction = faction;
		obj.dirty |= WorldObject::DIRTY_PVP;

		if ((pvpStatus & PVP_PLAYER) && !obj.isPlayer) {
			obj.isPlayer = true;
			obj.dirty |= WorldObject::DIRTY_KIND;
		}
	}
}

void WorldState::onCombatAction(uint64 attackerOid, uint64 defenderOid, uint8 hit, uint32 animationCRC) {
	Locker locker(this);

	uint64 leaderID = getLeaderIDLocked();

	WorldObject* attacker = find(attackerOid);
	WorldObject* defender = defenderOid != 0 ? find(defenderOid) : nullptr;

	bool relevant = (attacker != nullptr && isTrackedLocked(*attacker, leaderID)) || (defender != nullptr && isTrackedLocked(*defender, leaderID));

	if (!relevant)
		return;

	JSONSerializationType ev;
	ev["attackerId"] = attackerOid;
	ev["attackerName"] = attacker != nullptr ? attacker->name.toCharArray() : "";
	ev["defenderId"] = defenderOid;
	ev["defenderName"] = defender != nullptr ? defender->name.toCharArray() : "";
	ev["hit"] = hit;
	ev["animationCrc"] = animationCRC;
	queueEvent("combatAction", ev);
}

void WorldState::onRoomList(Message* pack) {
	Locker locker(this);

	uint32 count = pack->parseInt();

	for (uint32 i = 0; i < count; ++i) {
		uint32 roomID = pack->parseInt();
		pack->parseInt(); // private
		pack->parseByte(); // moderated

		String path;
		pack->parseAscii(path);

		String skip;
		for (int j = 0; j < 6; ++j)
			pack->parseAscii(skip); // game, galaxy, owner, game, galaxy, creator

		UnicodeString title;
		pack->parseUnicode(title);

		uint32 moderators = pack->parseInt();
		for (uint32 j = 0; j < moderators; ++j)
			pack->parseAscii(skip);

		uint32 users = pack->parseInt();
		for (uint32 j = 0; j < users; ++j)
			pack->parseAscii(skip);

		roomPaths[roomID] = path.toCharArray();
	}
}

// ===== Baselines =====

void WorldState::onBaseline(uint64 oid, uint32 typeTag, uint8 number, Message* pack) {
	Locker locker(this);

	if (typeTag == TAG_GRUP) {
		if (number == 6)
			parseGroup6(oid, pack);

		return;
	}

	WorldObject& obj = getOrCreate(oid);

	if (obj.typeTag == 0)
		obj.typeTag = typeTag;

	if (typeTag == TAG_PLAY) {
		if (obj.parentID != 0) {
			WorldObject& owner = getOrCreate(obj.parentID);

			if (!owner.isPlayer) {
				owner.isPlayer = true;
				owner.dirty |= WorldObject::DIRTY_KIND;
			}
		}

		return;
	}

	if (typeTag != TAG_CREO)
		return;

	if (number == 3)
		parseCreo3(obj, pack);
	else if (number == 6)
		parseCreo6(obj, pack);
}

void WorldState::parseCreo3(WorldObject& obj, Message* pack) {
	pack->parseFloat(); // complexity

	String file, key;
	pack->parseAscii(file);
	pack->parseInt();
	pack->parseAscii(key);

	UnicodeString customName;
	pack->parseUnicode(customName);

	pack->parseInt(); // volume

	String customization;
	pack->parseAscii(customization);

	uint32 visibleComponents = pack->parseInt();
	pack->parseInt(); // update counter
	for (uint32 i = 0; i < visibleComponents; ++i)
		pack->parseInt();

	pack->parseInt(); // options bitmask
	pack->parseInt(); // use count
	pack->parseInt(); // condition damage
	pack->parseInt(); // max condition
	pack->parseByte(); // visible

	uint8 oldPosture = obj.posture;
	bool hadCreo3 = obj.hasCreo3;

	obj.posture = pack->parseByte();
	pack->parseByte(); // faction rank
	pack->parseLong(); // creature link (mount)
	pack->parseFloat(); // height
	pack->parseInt(); // shock wounds
	obj.states = pack->parseLong();

	parseIntList(pack, obj.wounds, 9);

	String name = customName.isEmpty() ? "@" + file + ":" + key : stripColorCodes(customName.toString());

	if (name != obj.name)
		obj.dirty |= WorldObject::DIRTY_NAME;

	obj.name = name;
	obj.hasCreo3 = true;
	obj.dirty |= WorldObject::DIRTY_POSTURE | WorldObject::DIRTY_STATES | WorldObject::DIRTY_HAM;

	if (hadCreo3)
		noteDeathTransition(obj, oldPosture);
}

void WorldState::parseCreo6(WorldObject& obj, Message* pack) {
	pack->parseInt(); // server id

	uint32 defenders = pack->parseInt();
	pack->parseInt(); // update counter
	obj.defenders.clear();
	for (uint32 i = 0; i < defenders; ++i)
		obj.defenders.push_back(pack->parseLong());

	obj.level = pack->parseShort();

	String skip;
	pack->parseAscii(skip); // performance animation
	pack->parseAscii(skip); // mood

	obj.weaponID = pack->parseLong();
	obj.groupID = pack->parseLong();
	obj.inviterID = pack->parseLong();
	obj.inviteCounter = pack->parseLong();
	pack->parseInt(); // guild
	obj.targetID = pack->parseLong();
	pack->parseByte(); // mood id
	pack->parseInt(); // performance start time
	pack->parseInt(); // performance type

	parseIntList(pack, obj.ham, 9);
	parseIntList(pack, obj.maxHam, 9);

	// Equipment, alternate appearance and frozen follow; not needed.

	obj.hasCreo6 = true;
	obj.dirty |= WorldObject::DIRTY_HAM | WorldObject::DIRTY_GROUP | WorldObject::DIRTY_TARGET | WorldObject::DIRTY_LEVEL | WorldObject::DIRTY_DEFENDERS | WorldObject::DIRTY_INVITER;
}

void WorldState::parseGroup6(uint64 oid, Message* pack) {
	pack->parseInt(); // unknown, 0

	uint32 count = pack->parseInt();
	pack->parseInt(); // update counter

	groupObjectID = oid;
	groupMembers.clear();

	for (uint32 i = 0; i < count; ++i) {
		uint64 member = pack->parseLong();
		String name;
		pack->parseAscii(name);
		groupMembers.emplace_back(member, name);
	}

	groupDirty = true;
}

// ===== Deltas =====

void WorldState::onDelta(uint64 oid, uint32 typeTag, uint8 number, Message* pack) {
	Locker locker(this);

	if (typeTag != TAG_CREO && typeTag != TAG_GRUP)
		return;

	if (typeTag == TAG_GRUP && (number != 6 || oid != groupObjectID))
		return;

	if (typeTag == TAG_CREO && number != 3 && number != 6)
		return;

	uint16 updates = pack->parseShort();

	WorldObject* obj = nullptr;

	if (typeTag == TAG_CREO) {
		obj = &getOrCreate(oid);

		if (obj->typeTag == 0)
			obj->typeTag = TAG_CREO;
	}

	for (int i = 0; i < updates; ++i) {
		uint16 index = pack->parseShort();
		bool ok;

		if (typeTag == TAG_GRUP)
			ok = applyGroup6Delta(index, pack);
		else if (number == 3)
			ok = applyCreo3Delta(*obj, index, pack);
		else
			ok = applyCreo6Delta(*obj, index, pack);

		if (!ok) {
			debug() << "stopping at unhandled delta index " << index << " (type " << number << ") for 0x" << hex << oid;
			break;
		}
	}
}

bool WorldState::applyCreo3Delta(WorldObject& obj, uint16 index, Message* pack) {
	switch (index) {
	case 0x00: // complexity
	case 0x0E: // height
		pack->parseFloat();
		return true;

	case 0x01: { // object name (string id)
		String file, key;
		pack->parseAscii(file);
		pack->parseInt();
		pack->parseAscii(key);
		return true;
	}

	case 0x02: { // custom name
		UnicodeString name;
		pack->parseUnicode(name);

		String clean = stripColorCodes(name.toString());

		if (!clean.isEmpty() && clean != obj.name) {
			obj.name = clean;
			obj.dirty |= WorldObject::DIRTY_NAME;
		}
		return true;
	}

	case 0x04: { // customization string
		String skip;
		pack->parseAscii(skip);
		return true;
	}

	case 0x03: // volume
	case 0x06: // options bitmask
	case 0x07: // use count / incapacitation timer
	case 0x08: // condition damage
	case 0x09: // max condition
	case 0x0F: // shock wounds
		pack->parseInt();
		return true;

	case 0x0A: // visible
	case 0x0C: // faction rank
		pack->parseByte();
		return true;

	case 0x0B: { // posture
		uint8 oldPosture = obj.posture;
		obj.posture = pack->parseByte();

		if (obj.posture != oldPosture) {
			obj.dirty |= WorldObject::DIRTY_POSTURE;
			noteDeathTransition(obj, oldPosture);
		}
		return true;
	}

	case 0x0D: // creature link (mount)
		pack->parseLong();
		return true;

	case 0x10: { // states
		uint64 states = pack->parseLong();

		if (states != obj.states) {
			obj.states = states;
			obj.dirty |= WorldObject::DIRTY_STATES;
		}
		return true;
	}

	case 0x11: // wounds
		obj.dirty |= WorldObject::DIRTY_HAM;
		return applyIntListDelta(pack, obj.wounds, 9);

	default:
		return false;
	}
}

bool WorldState::applyCreo6Delta(WorldObject& obj, uint16 index, Message* pack) {
	switch (index) {
	case 0x01: // defenders
		obj.dirty |= WorldObject::DIRTY_DEFENDERS;
		return applyLongListDelta(pack, obj.defenders);

	case 0x02: { // level
		int level = pack->parseShort();

		if (level != obj.level) {
			obj.level = level;
			obj.dirty |= WorldObject::DIRTY_LEVEL;
		}
		return true;
	}

	case 0x03: // performance animation
	case 0x04: { // mood
		String skip;
		pack->parseAscii(skip);
		return true;
	}

	case 0x05: // weapon
		obj.weaponID = pack->parseLong();
		return true;

	case 0x06: { // group
		uint64 group = pack->parseLong();

		if (group != obj.groupID) {
			obj.groupID = group;
			obj.dirty |= WorldObject::DIRTY_GROUP;

			if (obj.objectID == selfID && group == 0 && groupObjectID != 0) {
				groupObjectID = 0;
				groupMembers.clear();
				groupDirty = true;
			}
		}
		return true;
	}

	case 0x07: { // group inviter, invite counter
		uint64 inviter = pack->parseLong();
		uint64 counter = pack->parseLong();

		if (inviter != obj.inviterID || counter != obj.inviteCounter) {
			obj.inviterID = inviter;
			obj.inviteCounter = counter;
			obj.dirty |= WorldObject::DIRTY_INVITER;
		}
		return true;
	}

	case 0x08: // guild
	case 0x0B: // performance start time
	case 0x0C: // performance type
		pack->parseInt();
		return true;

	case 0x09: { // look-at target
		uint64 target = pack->parseLong();

		if (target != obj.targetID) {
			obj.targetID = target;
			obj.dirty |= WorldObject::DIRTY_TARGET;
		}
		return true;
	}

	case 0x0A: // mood id
		pack->parseByte();
		return true;

	case 0x0D: // HAM
		obj.dirty |= WorldObject::DIRTY_HAM;
		return applyIntListDelta(pack, obj.ham, 9);

	case 0x0E: // max HAM
		obj.dirty |= WorldObject::DIRTY_HAM;
		return applyIntListDelta(pack, obj.maxHam, 9);

	default:
		return false;
	}
}

bool WorldState::applyGroup6Delta(uint16 index, Message* pack) {
	switch (index) {
	case 0x01: { // members: (oid, name)
		uint32 count = pack->parseInt();
		pack->parseInt(); // update counter

		for (uint32 i = 0; i < count; ++i) {
			uint8 op = pack->parseByte();

			switch (op) {
			case LIST_REMOVE: {
				uint16 idx = pack->parseShort();

				if (idx < groupMembers.size())
					groupMembers.erase(groupMembers.begin() + idx);
				break;
			}
			case LIST_ADD:
			case LIST_SET: {
				uint16 idx = pack->parseShort();
				uint64 member = pack->parseLong();
				String name;
				pack->parseAscii(name);

				if (op == LIST_ADD) {
					// The server follows the GRUP 6 baseline with an "initial
					// update" that adds every member again: treat an add of a
					// member we already have as a move, not a second entry.
					for (auto it = groupMembers.begin(); it != groupMembers.end(); ) {
						if (it->first == member)
							it = groupMembers.erase(it);
						else
							++it;
					}

					size_t pos = Math::min((size_t) idx, groupMembers.size());
					groupMembers.insert(groupMembers.begin() + pos, std::make_pair(member, name));
				} else {
					if (idx >= groupMembers.size())
						groupMembers.resize(idx + 1);

					groupMembers[idx] = std::make_pair(member, name);
				}
				break;
			}
			case LIST_SETALL: {
				uint16 size = pack->parseShort();
				groupMembers.clear();

				for (int j = 0; j < size; ++j) {
					uint64 member = pack->parseLong();
					String name;
					pack->parseAscii(name);
					groupMembers.emplace_back(member, name);
				}
				break;
			}
			case LIST_CLEAR:
				groupMembers.clear();
				break;
			default:
				return false;
			}
		}

		groupDirty = true;
		return true;
	}

	case 0x02: { // member ships: (ship id, index), not used
		uint32 count = pack->parseInt();
		pack->parseInt();

		for (uint32 i = 0; i < count; ++i) {
			uint8 op = pack->parseByte();

			if (op == LIST_ADD || op == LIST_SET) {
				pack->parseShort();
				pack->parseLong();
				pack->parseInt();
			} else if (op == LIST_REMOVE) {
				pack->parseShort();
			} else if (op != LIST_CLEAR) {
				return false;
			}
		}
		return true;
	}

	case 0x03: { // name
		String skip;
		pack->parseAscii(skip);
		return true;
	}

	case 0x04: // level
		pack->parseShort();
		return true;

	case 0x05: // formation
	case 0x07: // loot rule
		pack->parseInt();
		return true;

	case 0x06: // master looter
		pack->parseLong();
		return true;

	default:
		return false;
	}
}

void WorldState::noteDeathTransition(WorldObject& obj, uint8 oldPosture) {
	bool wasDown = oldPosture == 13 || oldPosture == 14;
	bool isDown = obj.posture == 13 || obj.posture == 14;

	// Only incapacitated / dead and back again are worth an event
	if (oldPosture == obj.posture || (!isDown && !wasDown))
		return;

	uint64 leaderID = getLeaderIDLocked();

	if (!isTrackedLocked(obj, leaderID))
		return;

	JSONSerializationType ev;
	ev["id"] = obj.objectID;
	ev["name"] = obj.name.toCharArray();
	ev["self"] = obj.objectID == selfID;
	ev["leader"] = obj.objectID == leaderID;
	ev["posture"] = getPostureName(obj.posture);
	ev["previousPosture"] = getPostureName(oldPosture);

	const char* event = obj.posture == 14 ? "died" : (obj.posture == 13 ? "incapacitated" : "recovered");
	queueEvent(event, ev);
}

// ===== Queries =====

uint64 WorldState::getSelfID() {
	Locker locker(this);
	return selfID;
}

uint64 WorldState::getSelfTargetID() {
	Locker locker(this);

	WorldObject* self = find(selfID);
	return self != nullptr ? self->targetID : 0;
}

uint64 WorldState::getLeaderID() {
	Locker locker(this);
	return getLeaderIDLocked();
}

uint64 WorldState::getLeaderIDLocked() {
	if (!leaderName.isEmpty()) {
		String wanted = firstName(leaderName).toLowerCase();

		for (auto& entry : objects) {
			const WorldObject& obj = entry.second;

			if (obj.isCreature() && obj.isPlayer && firstName(obj.name).toLowerCase() == wanted)
				return obj.objectID;
		}

		for (auto& member : groupMembers) {
			if (firstName(member.second).toLowerCase() == wanted)
				return member.first;
		}

		return 0;
	}

	return groupMembers.empty() ? 0 : groupMembers.front().first;
}

bool WorldState::isTrackedLocked(const WorldObject& obj, uint64 leaderID) {
	uint64 oid = obj.objectID;

	if (oid == selfID || oid == leaderID)
		return true;

	for (auto& member : groupMembers) {
		if (member.first == oid)
			return true;
	}

	WorldObject* self = find(selfID);

	if (self != nullptr) {
		if (self->targetID == oid)
			return true;

		for (uint64 defender : self->defenders) {
			if (defender == oid)
				return true;
		}
	}

	WorldObject* leader = leaderID != 0 ? find(leaderID) : nullptr;

	if (leader != nullptr && leader->targetID == oid)
		return true;

	// Whoever is fighting us or a group member
	for (uint64 defender : obj.defenders) {
		if (defender == selfID || defender == leaderID)
			return true;
	}

	return false;
}

String WorldState::getObjectName(uint64 oid) {
	Locker locker(this);

	WorldObject* obj = find(oid);
	return obj != nullptr ? obj->name : String("");
}

String WorldState::getRoomPath(uint32 roomID) {
	Locker locker(this);

	auto it = roomPaths.find(roomID);
	return it != roomPaths.end() ? String(it->second.c_str()) : String("");
}

bool WorldState::resolveTarget(const String& spec, uint64& oid) {
	Locker locker(this);

	String value = spec.trim();

	if (value.isEmpty() || value == "0" || value == "none") {
		oid = 0;
		return true;
	}

	if (value == "self") {
		oid = selfID;
		return oid != 0;
	}

	if (value == "leader") {
		oid = getLeaderIDLocked();
		return oid != 0;
	}

	if (value == "target") {
		WorldObject* self = find(selfID);
		oid = self != nullptr ? self->targetID : 0;
		return oid != 0;
	}

	bool numeric = true;
	for (int i = 0; i < value.length(); ++i) {
		if (!Character::isDigit(value.charAt(i))) {
			numeric = false;
			break;
		}
	}

	if (numeric) {
		oid = UnsignedLong::valueOf(value);
		return true;
	}

	// Name: players by first name first, then any creature by full name
	String wanted = value.toLowerCase();

	for (auto& entry : objects) {
		const WorldObject& obj = entry.second;

		if (obj.isCreature() && obj.isPlayer && firstName(obj.name).toLowerCase() == wanted) {
			oid = obj.objectID;
			return true;
		}
	}

	for (auto& entry : objects) {
		const WorldObject& obj = entry.second;

		if (obj.isCreature() && obj.name.toLowerCase() == wanted) {
			oid = obj.objectID;
			return true;
		}
	}

	return false;
}

void WorldState::setSelfTarget(uint64 oid) {
	Locker locker(this);

	WorldObject& self = getOrCreate(selfID);

	if (self.targetID != oid) {
		self.targetID = oid;
		self.dirty |= WorldObject::DIRTY_TARGET;
	}
}

void WorldState::setLeaderName(const String& name) {
	Locker locker(this);
	leaderName = name.trim();
}

String WorldState::getLeaderName() {
	Locker locker(this);
	return leaderName;
}

bool WorldState::isLeaderName(const String& name) {
	Locker locker(this);

	if (leaderName.isEmpty())
		return false;

	String wanted = firstName(stripColorCodes(leaderName)).toLowerCase();
	String given = firstName(stripColorCodes(name)).toLowerCase();

	return !given.isEmpty() && given == wanted;
}

uint64 WorldState::getSelfGroupID() {
	Locker locker(this);

	WorldObject* self = find(selfID);
	return self != nullptr ? self->groupID : 0;
}

uint64 WorldState::getSelfInviterID(uint64* counter) {
	Locker locker(this);

	WorldObject* self = find(selfID);

	if (counter != nullptr)
		*counter = self != nullptr ? self->inviteCounter : 0;

	return self != nullptr ? self->inviterID : 0;
}

uint64 WorldState::getGroupLeader(String& name) {
	Locker locker(this);

	if (groupMembers.empty()) {
		name = "";
		return 0;
	}

	name = groupMembers.front().second;
	return groupMembers.front().first;
}

void WorldState::onGroupMessage(const String& stf) {
	Locker locker(this);

	lastGroupMessage = stf;
	lastGroupMessageMs = System::getMiliTime();
}

String WorldState::getGroupMessageSince(uint64 sinceMs) {
	Locker locker(this);

	return lastGroupMessageMs >= sinceMs ? lastGroupMessage : String("");
}

// ===== Positions =====

void WorldState::fillPositionLocked(const WorldObject& obj, ObjectPosition& pos) {
	pos.x = obj.x;
	pos.y = obj.y;
	pos.z = obj.z;
	pos.cellID = obj.parentID;
	pos.buildingID = 0;
	pos.counter = obj.movementCounter;
	pos.speed = obj.speed;

	if (obj.parentID != 0) {
		auto it = objects.find(obj.parentID);

		if (it != objects.end())
			pos.buildingID = it->second.parentID;
	}
}

bool WorldState::getPosition(uint64 oid, ObjectPosition& pos) {
	Locker locker(this);

	WorldObject* obj = oid != 0 ? find(oid) : nullptr;

	if (obj == nullptr)
		return false;

	fillPositionLocked(*obj, pos);
	return true;
}

bool WorldState::isPresent(uint64 oid) {
	Locker locker(this);

	WorldObject* obj = oid != 0 ? find(oid) : nullptr;
	return obj != nullptr && (obj->baselinesDone || obj->hasCreo3);
}

String WorldState::getPlanet() {
	Locker locker(this);
	return planet;
}

uint32 WorldState::getSceneCount() {
	Locker locker(this);
	return sceneCount;
}

uint8 WorldState::getSelfPosture() {
	Locker locker(this);

	WorldObject* self = find(selfID);
	return self != nullptr ? self->posture : 0;
}

void WorldState::setSelfPosition(float x, float y, float z, uint64 cellID, uint32 counter, int speed) {
	Locker locker(this);

	if (selfID == 0)
		return;

	applyTransformLocked(getOrCreate(selfID), cellID, x, z, y, counter, speed);
}

bool WorldState::takeSelfCorrection(ObjectPosition& pos) {
	Locker locker(this);

	if (!selfCorrectionPending)
		return false;

	selfCorrectionPending = false;
	pos = selfCorrection;
	return true;
}

// ===== JSON =====

const char* WorldState::getPostureName(uint8 posture) {
	switch (posture) {
	case 0: return "upright";
	case 1: return "crouched";
	case 2: return "prone";
	case 3: return "sneaking";
	case 4: return "blocking";
	case 5: return "climbing";
	case 6: return "flying";
	case 7: return "lyingDown";
	case 8: return "sitting";
	case 9: return "skillAnimating";
	case 10: return "drivingVehicle";
	case 11: return "ridingCreature";
	case 12: return "knockedDown";
	case 13: return "incapacitated";
	case 14: return "dead";
	default: return "unknown";
	}
}

String WorldState::getFactionName(uint32 faction) {
	if (faction == 0)
		return "neutral";
	if (faction == FACTION_IMPERIAL)
		return "imperial";
	if (faction == FACTION_REBEL)
		return "rebel";

	StringBuffer buf;
	buf << "0x" << hex << faction;
	return buf.toString();
}

void WorldState::addPosition(JSONSerializationType& json, const WorldObject& obj) {
	json["x"] = obj.x;
	json["y"] = obj.y;
	json["z"] = obj.z;
	json["cellId"] = obj.parentID;

	if (obj.parentID != 0) {
		auto it = objects.find(obj.parentID);

		if (it != objects.end() && it->second.parentID != 0)
			json["buildingId"] = it->second.parentID;
	}
}

JSONSerializationType WorldState::objectJSON(const WorldObject& obj, bool full) {
	JSONSerializationType json;
	json["id"] = obj.objectID;
	json["name"] = obj.name.toCharArray();

	uint32 dirty = full ? 0xFFFFFFFF : obj.dirty;

	if (dirty & WorldObject::DIRTY_KIND)
		json["kind"] = obj.isPlayer ? "player" : "creature";

	if (full)
		addPosition(json, obj);
	else if (dirty & WorldObject::DIRTY_PARENT)
		json["cellId"] = obj.parentID;

	if (dirty & WorldObject::DIRTY_POSTURE) {
		json["posture"] = getPostureName(obj.posture);
		json["alive"] = obj.isAlive();
	}

	if (dirty & WorldObject::DIRTY_STATES) {
		json["states"] = obj.states;
		json["inCombat"] = (obj.states & STATE_COMBAT) != 0;
	}

	if (dirty & WorldObject::DIRTY_HAM) {
		json["ham"] = intArray(obj.ham, 9);
		json["maxHam"] = intArray(obj.maxHam, 9);
	}

	if (dirty & WorldObject::DIRTY_LEVEL)
		json["level"] = obj.level;

	if (dirty & WorldObject::DIRTY_GROUP)
		json["groupId"] = obj.groupID;

	if (dirty & WorldObject::DIRTY_TARGET)
		json["targetId"] = obj.targetID;

	if (dirty & WorldObject::DIRTY_INVITER)
		json["inviterId"] = obj.inviterID;

	if (dirty & WorldObject::DIRTY_DEFENDERS)
		json["defenders"] = obj.defenders;

	if ((dirty & WorldObject::DIRTY_PVP) && obj.hasPvp) {
		json["pvpStatus"] = obj.pvpStatus;
		json["faction"] = getFactionName(obj.faction).toCharArray();
	}

	return json;
}

JSONSerializationType WorldState::selfJSON(const WorldObject& obj) {
	JSONSerializationType json = objectJSON(obj, true);
	json["planet"] = planet.toCharArray();
	json["wounds"] = intArray(obj.wounds, 9);
	return json;
}

JSONSerializationType WorldState::groupJSON() {
	JSONSerializationType json;
	json["groupId"] = groupObjectID;

	JSONSerializationType members = JSONSerializationType::array();

	for (auto& member : groupMembers) {
		JSONSerializationType m;
		m["id"] = member.first;
		m["name"] = member.second.toCharArray();
		members.push_back(m);
	}

	json["members"] = members;
	json["leaderId"] = groupMembers.empty() ? 0 : groupMembers.front().first;
	json["leaderName"] = groupMembers.empty() ? "" : groupMembers.front().second.toCharArray();
	json["isLeader"] = !groupMembers.empty() && groupMembers.front().first == selfID;
	return json;
}

JSONSerializationType WorldState::snapshot() {
	Locker locker(this);

	JSONSerializationType json;
	uint64 leaderID = getLeaderIDLocked();

	WorldObject* self = find(selfID);
	json["self"] = self != nullptr ? selfJSON(*self) : JSONSerializationType::object();
	json["group"] = groupJSON();

	JSONSerializationType leader;
	leader["id"] = leaderID;
	leader["configuredName"] = leaderName.toCharArray();

	WorldObject* leaderObj = leaderID != 0 ? find(leaderID) : nullptr;

	if (leaderObj != nullptr && leaderObj->hasCreo3) {
		leader["inRange"] = true;
		leader["object"] = objectJSON(*leaderObj, true);
	} else {
		leader["inRange"] = false;
	}

	json["leader"] = leader;

	JSONSerializationType nearby = JSONSerializationType::array();

	for (auto& entry : objects) {
		const WorldObject& obj = entry.second;

		if (!obj.isCreature() || !obj.hasCreo3 || obj.objectID == selfID)
			continue;

		nearby.push_back(objectJSON(obj, true));
	}

	json["nearby"] = nearby;

	return json;
}

// ===== Event emission =====

void WorldState::tick() {
	if (core == nullptr)
		return;

	std::vector<std::pair<std::string, JSONSerializationType>> out;

	{
		Locker locker(this);

		if (!eventsEnabled) {
			pendingEvents.clear();
			removedCreatures.clear();
			return;
		}

		uint64 now = System::getMiliTime();
		uint64 leaderID = getLeaderIDLocked();

		if (leaderID != lastLeaderID) {
			lastLeaderID = leaderID;

			JSONSerializationType ev;
			ev["id"] = leaderID;
			ev["name"] = "";

			if (WorldObject* leader = find(leaderID))
				ev["name"] = leader->name.toCharArray();

			for (auto& member : groupMembers) {
				if (member.first == leaderID)
					ev["name"] = member.second.toCharArray();
			}

			ev["configuredName"] = leaderName.toCharArray();
			out.emplace_back("leader", ev);
		}

		if (groupDirty) {
			groupDirty = false;
			out.emplace_back("group", groupJSON());
		}

		// Removals first: the server destroys and re-creates an object in
		// some cases (zoning in), and the new one must not be "removed" after
		// it was added.
		for (auto& removed : removedCreatures) {
			JSONSerializationType ev;
			ev["id"] = removed.first;
			ev["name"] = removed.second.toCharArray();
			out.emplace_back("objectRemoved", ev);
		}

		removedCreatures.clear();

		for (auto& entry : objects) {
			WorldObject& obj = entry.second;

			if (!obj.isCreature() || !obj.hasCreo3)
				continue;

			float dx = obj.x - obj.lastEventX, dy = obj.y - obj.lastEventY, dz = obj.z - obj.lastEventZ;
			bool movedFar = obj.parentID != obj.lastEventParentID || (dx * dx + dy * dy + dz * dz) >= moveThreshold * moveThreshold;

			if (obj.objectID == selfID) {
				if (obj.dirty & WorldObject::DIRTY_INVITER) {
					if (obj.inviterID != 0 && (obj.inviterID != lastAnnouncedInviter || obj.inviteCounter != lastAnnouncedInviteCounter)) {
						JSONSerializationType ev;
						ev["inviterId"] = obj.inviterID;

						WorldObject* inviter = find(obj.inviterID);
						ev["inviterName"] = inviter != nullptr ? inviter->name.toCharArray() : "";
						out.emplace_back("groupInvite", ev);
					}

					lastAnnouncedInviter = obj.inviterID;
					lastAnnouncedInviteCounter = obj.inviteCounter;
				}

				bool moveDue = obj.moved && movedFar && now - obj.lastMoveEventMs >= (uint64) moveEventMs;

				if (!obj.announced || obj.dirty != 0 || moveDue) {
					out.emplace_back("self", selfJSON(obj));

					obj.announced = true;
					obj.dirty = 0;
					obj.moved = false;
					obj.lastMoveEventMs = now;
					obj.lastEventX = obj.x;
					obj.lastEventY = obj.y;
					obj.lastEventZ = obj.z;
					obj.lastEventParentID = obj.parentID;
				}

				continue;
			}

			if (!obj.announced) {
				if (!obj.baselinesDone)
					continue;

				out.emplace_back("objectAdded", objectJSON(obj, true));

				obj.announced = true;
				obj.dirty = 0;
				obj.moved = false;
				obj.lastMoveEventMs = now;
				obj.lastEventX = obj.x;
				obj.lastEventY = obj.y;
				obj.lastEventZ = obj.z;
				obj.lastEventParentID = obj.parentID;
				continue;
			}

			if (obj.dirty != 0) {
				out.emplace_back("objectUpdated", objectJSON(obj, false));
				obj.dirty = 0;
			}

			if (obj.moved && movedFar) {
				int interval = isTrackedLocked(obj, leaderID) ? moveEventMs : nearbyMoveEventMs;

				if (interval > 0 && now - obj.lastMoveEventMs >= (uint64) interval) {
					JSONSerializationType ev;
					ev["id"] = obj.objectID;
					ev["name"] = obj.name.toCharArray();
					addPosition(ev, obj);
					ev["speed"] = obj.speed;

					if (obj.objectID == leaderID)
						ev["leader"] = true;

					out.emplace_back("objectMoved", ev);

					obj.moved = false;
					obj.lastMoveEventMs = now;
					obj.lastEventX = obj.x;
					obj.lastEventY = obj.y;
					obj.lastEventZ = obj.z;
					obj.lastEventParentID = obj.parentID;
				}
			}
		}

		for (auto& pending : pendingEvents)
			out.push_back(pending);

		pendingEvents.clear();

		if (snapshotSeconds > 0 && now - lastSnapshotMs >= (uint64) snapshotSeconds * 1000) {
			lastSnapshotMs = now;
			locker.release();
			out.emplace_back("state", snapshot());
		}
	}

	for (auto& event : out)
		core->emitEvent(event.first.c_str(), event.second);
}

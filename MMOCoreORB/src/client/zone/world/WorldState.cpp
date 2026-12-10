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
	const uint32 TAG_TANO = 0x54414E4F;
	const uint32 TAG_WEAO = 0x5745414F;
	const uint32 TAG_ITNO = 0x4F4E5449;	// IntangibleObjectMessage3

	const uint64 STATE_RIDINGMOUNT = 0x8000000;		// CreatureState::RIDINGMOUNT
	const uint64 STATE_MOUNTEDCREATURE = 0x10000000;	// CreatureState::MOUNTEDCREATURE

	// Client template CRCs (String::hashCode of the shared iff path), the
	// same scheme as the inventory/datapad containers above.
	struct CrcPath {
		uint32 crc;
		const char* path;
	};

	const CrcPath VEHICLE_PCDS[] = {
		{String::hashCode("object/intangible/vehicle/shared_speederbike_swoop_pcd.iff"), "object/intangible/vehicle/speederbike_swoop_pcd.iff"},
		{String::hashCode("object/intangible/vehicle/speederbike_swoop_pcd.iff"), "object/intangible/vehicle/speederbike_swoop_pcd.iff"},
		{String::hashCode("object/intangible/vehicle/shared_speederbike_pcd.iff"), "object/intangible/vehicle/speederbike_pcd.iff"},
		{String::hashCode("object/intangible/vehicle/speederbike_pcd.iff"), "object/intangible/vehicle/speederbike_pcd.iff"},
		{String::hashCode("object/intangible/vehicle/shared_speederbike_flash_pcd.iff"), "object/intangible/vehicle/speederbike_flash_pcd.iff"},
		{String::hashCode("object/intangible/vehicle/speederbike_flash_pcd.iff"), "object/intangible/vehicle/speederbike_flash_pcd.iff"},
		{String::hashCode("object/intangible/vehicle/shared_landspeeder_av21_pcd.iff"), "object/intangible/vehicle/landspeeder_av21_pcd.iff"},
		{String::hashCode("object/intangible/vehicle/landspeeder_av21_pcd.iff"), "object/intangible/vehicle/landspeeder_av21_pcd.iff"},
		{String::hashCode("object/intangible/vehicle/shared_landspeeder_x31_pcd.iff"), "object/intangible/vehicle/landspeeder_x31_pcd.iff"},
		{String::hashCode("object/intangible/vehicle/landspeeder_x31_pcd.iff"), "object/intangible/vehicle/landspeeder_x31_pcd.iff"},
		{String::hashCode("object/intangible/vehicle/shared_landspeeder_x34_pcd.iff"), "object/intangible/vehicle/landspeeder_x34_pcd.iff"},
		{String::hashCode("object/intangible/vehicle/landspeeder_x34_pcd.iff"), "object/intangible/vehicle/landspeeder_x34_pcd.iff"},
		{String::hashCode("object/intangible/vehicle/shared_jetpack_pcd.iff"), "object/intangible/vehicle/jetpack_pcd.iff"},
		{String::hashCode("object/intangible/vehicle/jetpack_pcd.iff"), "object/intangible/vehicle/jetpack_pcd.iff"},
	};

	const CrcPath VEHICLE_MOBILES[] = {
		{String::hashCode("object/mobile/vehicle/shared_speederbike_swoop.iff"), "object/mobile/vehicle/speederbike_swoop.iff"},
		{String::hashCode("object/mobile/vehicle/speederbike_swoop.iff"), "object/mobile/vehicle/speederbike_swoop.iff"},
		{String::hashCode("object/mobile/vehicle/shared_speederbike.iff"), "object/mobile/vehicle/speederbike.iff"},
		{String::hashCode("object/mobile/vehicle/speederbike.iff"), "object/mobile/vehicle/speederbike.iff"},
		{String::hashCode("object/mobile/vehicle/shared_speederbike_flash.iff"), "object/mobile/vehicle/speederbike_flash.iff"},
		{String::hashCode("object/mobile/vehicle/speederbike_flash.iff"), "object/mobile/vehicle/speederbike_flash.iff"},
		{String::hashCode("object/mobile/vehicle/shared_landspeeder_av21.iff"), "object/mobile/vehicle/landspeeder_av21.iff"},
		{String::hashCode("object/mobile/vehicle/landspeeder_av21.iff"), "object/mobile/vehicle/landspeeder_av21.iff"},
		{String::hashCode("object/mobile/vehicle/shared_landspeeder_x31.iff"), "object/mobile/vehicle/landspeeder_x31.iff"},
		{String::hashCode("object/mobile/vehicle/landspeeder_x31.iff"), "object/mobile/vehicle/landspeeder_x31.iff"},
		{String::hashCode("object/mobile/vehicle/shared_landspeeder_x34.iff"), "object/mobile/vehicle/landspeeder_x34.iff"},
		{String::hashCode("object/mobile/vehicle/landspeeder_x34.iff"), "object/mobile/vehicle/landspeeder_x34.iff"},
		{String::hashCode("object/mobile/vehicle/shared_landspeeder_xp38.iff"), "object/mobile/vehicle/landspeeder_xp38.iff"},
		{String::hashCode("object/mobile/vehicle/landspeeder_xp38.iff"), "object/mobile/vehicle/landspeeder_xp38.iff"},
		{String::hashCode("object/mobile/vehicle/shared_jetpack.iff"), "object/mobile/vehicle/jetpack.iff"},
		{String::hashCode("object/mobile/vehicle/jetpack.iff"), "object/mobile/vehicle/jetpack.iff"},
	};

	const char* lookupCrc(const CrcPath* table, size_t count, uint32 crc) {
		for (size_t i = 0; i < count; ++i) {
			if (table[i].crc == crc)
				return table[i].path;
		}

		return nullptr;
	}

	float effectiveSpeed(const WorldObject& obj) {
		if (!obj.hasCreo4 || obj.runSpeed <= 0.f)
			return 0.f;

		float speed = obj.runSpeed * obj.speedMultiplierMod;
		return speed > 0.f ? speed : 0.f;
	}

	// SceneCreateObjectByCrc carries the client template crc (shared_*.iff).
	// The server path is hashed too, in case a build sends that instead.
	constexpr uint32 CRC_INVENTORY = String::hashCode("object/tangible/inventory/shared_character_inventory.iff");
	constexpr uint32 CRC_INVENTORY_SERVER = String::hashCode("object/tangible/inventory/character_inventory.iff");
	constexpr uint32 CRC_DATAPAD = String::hashCode("object/tangible/datapad/shared_character_datapad.iff");
	constexpr uint32 CRC_DATAPAD_SERVER = String::hashCode("object/tangible/datapad/character_datapad.iff");
	constexpr uint32 CRC_BANK = String::hashCode("object/tangible/bank/shared_character_bank.iff");
	constexpr uint32 CRC_BANK_SERVER = String::hashCode("object/tangible/bank/character_bank.iff");
	constexpr uint32 CRC_MISSION = String::hashCode("object/tangible/mission_bag/shared_mission_bag.iff");
	constexpr uint32 CRC_MISSION_SERVER = String::hashCode("object/tangible/mission_bag/mission_bag.iff");

	bool textHas(const String& blob, const char* needle) {
		return blob.toLowerCase().indexOf(String(needle)) != -1;
	}

	bool looksLikeInstrument(const WorldObject& obj) {
		String blob = obj.stf + " " + obj.name + " " + obj.templatePath;
		const char* names[] = {"instrument", "slitherhorn", "fanfar", "kloohorn", "mandoviol", "nalargon", "bandfill", "traz", "omni_box", "fizz", "flute", nullptr};

		for (int i = 0; names[i] != nullptr; ++i) {
			if (textHas(blob, names[i]))
				return true;
		}

		return false;
	}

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
	creatureLink = 0;

	for (int i = 0; i < 9; ++i) {
		ham[i] = 0;
		maxHam[i] = 0;
		wounds[i] = 0;
	}

	hasContainment = false;
	containment = 0;
	hasWeaponRange = false;
	idealRange = 0;
	maxRange = 0;

	hasPerformance = false;
	performanceType = 0;
	listenToID = 0;
	hasCreo4 = false;
	accelerationBase = 1.f;
	accelerationMod = 1.f;
	speedMultiplierBase = 1.f;
	speedMultiplierMod = 1.f;
	runSpeed = 0;
	walkSpeed = 0;

	hasPvp = false;
	pvpStatus = 0;
	faction = 0;

	hasItno = false;
	itnoStatus = 0;
	mountAnnounced = -1;
	announcedVehicle = 0;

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
	inventoryDirty = false;
	lastPetMessageMs = 0;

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

	if (obj.templatePath.isEmpty()) {
		const char* pcd = lookupCrc(VEHICLE_PCDS, sizeof(VEHICLE_PCDS) / sizeof(VEHICLE_PCDS[0]), crc);
		const char* mobile = lookupCrc(VEHICLE_MOBILES, sizeof(VEHICLE_MOBILES) / sizeof(VEHICLE_MOBILES[0]), crc);

		if (pcd != nullptr)
			obj.templatePath = pcd;
		else if (mobile != nullptr)
			obj.templatePath = mobile;
	}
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

	if (isBelongingLocked(it->second))
		inventoryDirty = true;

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
	uint64 oldParent = obj.parentID;

		if (obj.parentID != parentOid || !obj.hasContainment || obj.containment != type) {
		obj.parentID = parentOid;
		obj.containment = type;
		obj.hasContainment = true;
		obj.dirty |= WorldObject::DIRTY_PARENT | WorldObject::DIRTY_MOUNT;

		if (selfID != 0 && (oldParent == selfID || parentOid == selfID || chainTouchesSelf(oldParent) || chainTouchesSelf(parentOid)))
			inventoryDirty = true;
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

	// A mounted player's world updates arrive as DataTransform with no parent.
	// The rider slot (containment) is the vehicle; wiping it would make the
	// next step look like a cell and DataTransformWithParent dismounts us.
	bool keepMount = parentOid == 0 && obj.parentID != 0 && isRidingLocked(obj) && isMountParentLocked(obj.parentID);

	if (!keepMount && obj.parentID != parentOid) {
		obj.parentID = parentOid;
		obj.dirty |= WorldObject::DIRTY_PARENT | WorldObject::DIRTY_MOUNT;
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

	if (typeTag != TAG_CREO) {
		if (number == 3 && (typeTag == TAG_TANO || typeTag == TAG_WEAO))
			parseTangibleName(obj, pack);
		else if (number == 3 && typeTag == TAG_ITNO)
			parseItno3(obj, pack);

		return;
	}

	if (number == 3)
		parseCreo3(obj, pack);
	else if (number == 4)
		parseCreo4(obj, pack);
	else if (number == 6)
		parseCreo6(obj, pack);
}

void WorldState::parseTangibleName(WorldObject& obj, Message* pack) {
	pack->parseFloat(); // complexity

	String file, key;
	pack->parseAscii(file);
	pack->parseInt();
	pack->parseAscii(key);

	UnicodeString customName;
	pack->parseUnicode(customName);

	String stf;

	if (!file.isEmpty() || !key.isEmpty())
		stf = file + ":" + key;

	String name = customName.isEmpty() ? (stf.isEmpty() ? String("") : "@" + stf) : stripColorCodes(customName.toString());

	if (name != obj.name)
		obj.dirty |= WorldObject::DIRTY_NAME;

	obj.name = name;
	obj.stf = stf;

	if (obj.templatePath.isEmpty()) {
		const char* known = containerTemplate(obj.crc);

		if (known != nullptr)
			obj.templatePath = known;
	}

	if (isBelongingLocked(obj))
		inventoryDirty = true;
}

void WorldState::parseItno3(WorldObject& obj, Message* pack) {
	// IntangibleObjectMessage3: name, volume, status
	parseTangibleName(obj, pack);
	pack->parseInt(); // volume

	uint32 status = pack->parseInt();

	if (!obj.hasItno || obj.itnoStatus != status)
		inventoryDirty = true;

	obj.hasItno = true;
	obj.itnoStatus = status;
}

void WorldState::parseCreo3(WorldObject& obj, Message* pack) {
	parseTangibleName(obj, pack);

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
	obj.creatureLink = pack->parseLong();
	pack->parseFloat(); // height
	pack->parseInt(); // shock wounds
	obj.states = pack->parseLong();

	parseIntList(pack, obj.wounds, 9);

	obj.hasCreo3 = true;
	obj.dirty |= WorldObject::DIRTY_POSTURE | WorldObject::DIRTY_STATES | WorldObject::DIRTY_HAM | WorldObject::DIRTY_MOUNT;

	if (hadCreo3)
		noteDeathTransition(obj, oldPosture);
}

void WorldState::parseCreo4(WorldObject& obj, Message* pack) {
	obj.accelerationBase = pack->parseFloat();
	obj.accelerationMod = pack->parseFloat();

	int encumbrances[3];
	parseIntList(pack, encumbrances, 3);

	// SkillModList baseline: count, update counter, then (add-byte, name, mod, bonus)
	uint32 mods = pack->parseInt();
	pack->parseInt();

	if (mods > 400)
		return;

	for (uint32 i = 0; i < mods; ++i) {
		pack->parseByte();

		String modName;
		pack->parseAscii(modName);
		pack->parseInt();
		pack->parseInt();
	}

	obj.speedMultiplierBase = pack->parseFloat();
	obj.speedMultiplierMod = pack->parseFloat();
	obj.listenToID = pack->parseLong();
	obj.runSpeed = pack->parseFloat();
	pack->parseFloat(); // slope angle
	pack->parseFloat(); // slope percent
	pack->parseFloat(); // turn scale
	obj.walkSpeed = pack->parseFloat();
	pack->parseFloat(); // water

	uint32 missions = pack->parseInt();
	pack->parseInt();

	if (missions > 100)
		return;

	for (uint32 i = 0; i < missions; ++i) {
		pack->parseLong();
		pack->parseLong();
	}

	obj.hasCreo4 = true;
	obj.dirty |= WorldObject::DIRTY_SPEED | WorldObject::DIRTY_PERFORMANCE;
}

void WorldState::parseCreo6(WorldObject& obj, Message* pack) {
	pack->parseInt(); // server id

	uint32 defenders = pack->parseInt();
	pack->parseInt(); // update counter
	obj.defenders.clear();
	for (uint32 i = 0; i < defenders; ++i)
		obj.defenders.push_back(pack->parseLong());

	obj.level = pack->parseShort();

	String animation, mood;
	pack->parseAscii(animation);
	pack->parseAscii(mood);

	obj.performanceAnimation = animation;
	obj.weaponID = pack->parseLong();
	obj.groupID = pack->parseLong();
	obj.inviterID = pack->parseLong();
	obj.inviteCounter = pack->parseLong();
	pack->parseInt(); // guild
	obj.targetID = pack->parseLong();
	pack->parseByte(); // mood id
	pack->parseInt(); // performance start time
	obj.performanceType = pack->parseSignedInt();

	parseIntList(pack, obj.ham, 9);
	parseIntList(pack, obj.maxHam, 9);

	// Equipment, alternate appearance and frozen follow; not needed.

	obj.hasCreo6 = true;
	obj.hasPerformance = true;
	obj.dirty |= WorldObject::DIRTY_HAM | WorldObject::DIRTY_GROUP | WorldObject::DIRTY_TARGET | WorldObject::DIRTY_LEVEL | WorldObject::DIRTY_DEFENDERS | WorldObject::DIRTY_INVITER | WorldObject::DIRTY_PERFORMANCE | WorldObject::DIRTY_WEAPON;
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

	if (typeTag != TAG_CREO && typeTag != TAG_GRUP && typeTag != TAG_ITNO)
		return;

	if (typeTag == TAG_GRUP && (number != 6 || oid != groupObjectID))
		return;

	if (typeTag == TAG_CREO && number != 3 && number != 4 && number != 6)
		return;

	if (typeTag == TAG_ITNO && number != 3)
		return;

	uint16 updates = pack->parseShort();

	WorldObject* obj = nullptr;

	if (typeTag == TAG_CREO || typeTag == TAG_ITNO) {
		obj = &getOrCreate(oid);

		if (obj->typeTag == 0)
			obj->typeTag = typeTag;
	}

	for (int i = 0; i < updates; ++i) {
		uint16 index = pack->parseShort();
		bool ok;

		if (typeTag == TAG_GRUP)
			ok = applyGroup6Delta(index, pack);
		else if (typeTag == TAG_ITNO)
			ok = applyItno3Delta(*obj, index, pack);
		else if (number == 3)
			ok = applyCreo3Delta(*obj, index, pack);
		else if (number == 4)
			ok = applyCreo4Delta(*obj, index, pack);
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

	case 0x0D: { // creature link (mount)
		uint64 link = pack->parseLong();

		if (link != obj.creatureLink) {
			obj.creatureLink = link;
			obj.dirty |= WorldObject::DIRTY_MOUNT;
		}
		return true;
	}

	case 0x10: { // states
		uint64 states = pack->parseLong();

		if (states != obj.states) {
			obj.states = states;
			obj.dirty |= WorldObject::DIRTY_STATES | WorldObject::DIRTY_MOUNT;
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

bool WorldState::applyItno3Delta(WorldObject& obj, uint16 index, Message* pack) {
	switch (index) {
	case 0x00: // complexity
		pack->parseFloat();
		return true;

	case 0x01: { // string id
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
			inventoryDirty = true;
		}
		return true;
	}

	case 0x03: // volume
		pack->parseInt();
		return true;

	case 0x04: { // called / stored
		uint32 status = pack->parseInt();

		if (!obj.hasItno || obj.itnoStatus != status) {
			obj.hasItno = true;
			obj.itnoStatus = status;
			inventoryDirty = true;
		}
		return true;
	}

	default:
		return false;
	}
}

bool WorldState::applyCreo4Delta(WorldObject& obj, uint16 index, Message* pack) {
	switch (index) {
	case 0x00:
		obj.accelerationBase = pack->parseFloat();
		obj.hasCreo4 = true;
		obj.dirty |= WorldObject::DIRTY_SPEED;
		return true;
	case 0x01:
		obj.accelerationMod = pack->parseFloat();
		obj.hasCreo4 = true;
		obj.dirty |= WorldObject::DIRTY_SPEED;
		return true;
	case 0x04:
		obj.speedMultiplierBase = pack->parseFloat();
		obj.hasCreo4 = true;
		obj.dirty |= WorldObject::DIRTY_SPEED;
		return true;
	case 0x05:
		obj.speedMultiplierMod = pack->parseFloat();
		obj.hasCreo4 = true;
		obj.dirty |= WorldObject::DIRTY_SPEED;
		return true;
	case 0x06: {
		uint64 listen = pack->parseLong();

		if (listen != obj.listenToID) {
			obj.listenToID = listen;
			obj.hasCreo4 = true;
			obj.dirty |= WorldObject::DIRTY_PERFORMANCE;
		}
		return true;
	}
	case 0x07:
		obj.runSpeed = pack->parseFloat();
		obj.hasCreo4 = true;
		obj.dirty |= WorldObject::DIRTY_SPEED;
		return true;
	case 0x08: // slope angle
	case 0x09: // slope percent
	case 0x0A: // turn scale
		pack->parseFloat();
		return true;
	case 0x0B:
		obj.walkSpeed = pack->parseFloat();
		obj.hasCreo4 = true;
		obj.dirty |= WorldObject::DIRTY_SPEED;
		return true;
	case 0x0C: // water
		pack->parseFloat();
		return true;
	default:
		// Encumbrances, skill mods and the mission list are their own packets.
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

	case 0x03: { // performance animation
		String animation;
		pack->parseAscii(animation);

		if (animation != obj.performanceAnimation) {
			obj.performanceAnimation = animation;
			obj.hasPerformance = true;
			obj.dirty |= WorldObject::DIRTY_PERFORMANCE;
		}
		return true;
	}

	case 0x04: { // mood
		String skip;
		pack->parseAscii(skip);
		return true;
	}

	case 0x05: { // weapon
		uint64 weapon = pack->parseLong();

		if (weapon != obj.weaponID) {
			obj.weaponID = weapon;
			obj.dirty |= WorldObject::DIRTY_WEAPON;
		}
		return true;
	}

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
		pack->parseInt();
		return true;

	case 0x0C: { // performance index
		int type = pack->parseSignedInt();

		if (type != obj.performanceType) {
			obj.performanceType = type;
			obj.hasPerformance = true;
			obj.dirty |= WorldObject::DIRTY_PERFORMANCE;
		}
		return true;
	}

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

	if (obj.creatureLink != 0 && (obj.creatureLink == selfID || obj.creatureLink == leaderID))
		return true;

	if (self != nullptr && isRidingLocked(*self) && self->parentID == oid)
		return true;

	if (leader != nullptr && isRidingLocked(*leader) && leader->parentID == oid)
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

void WorldState::onSystemMessage(const String& stf) {
	if (!stf.beginsWith("pet/"))
		return;

	Locker locker(this);
	lastPetMessage = stf;
	lastPetMessageMs = System::getMiliTime();
}

String WorldState::getPetMessageSince(uint64 sinceMs) {
	Locker locker(this);

	return lastPetMessageMs >= sinceMs ? lastPetMessage : String("");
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

	// Mounted movement is a world DataTransform (cell 0). The parent is the
	// vehicle, not a cell. DataTransformWithParent while riding dismounts.
	if (isRidingLocked(obj)) {
		pos.cellID = 0;

		// Other clients see the vehicle move, not the rider. Our own mover
		// writes world coordinates onto this creature, so keep those.
		if (obj.objectID != selfID && obj.parentID != 0) {
			auto mount = objects.find(obj.parentID);

			if (mount != objects.end()) {
				pos.x = mount->second.x;
				pos.y = mount->second.y;
				pos.z = mount->second.z;
				pos.counter = mount->second.movementCounter;
				pos.speed = mount->second.speed;
			}
		}

		return;
	}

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

void WorldState::onWeaponRanges(uint64 weaponOid, float ideal, float maxRange) {
	Locker locker(this);

	WorldObject& weapon = getOrCreate(weaponOid);
	weapon.idealRange = ideal;
	weapon.maxRange = maxRange;
	weapon.hasWeaponRange = true;

	if (isBelongingLocked(weapon))
		inventoryDirty = true;

	if (WorldObject* self = find(selfID)) {
		if (self->weaponID == weaponOid)
			self->dirty |= WorldObject::DIRTY_WEAPON;
	}
}

void WorldState::noteCommandResult(uint32 actionCount, const String& command, const String& requestId, bool ok, int error, const String& errorName, int detail, float cooldown) {
	Locker locker(this);

	CommandNote note;
	note.actionCount = actionCount;
	note.command = command;
	note.requestId = requestId;
	note.ok = ok;
	note.error = error;
	note.errorName = errorName;
	note.detail = detail;
	note.cooldown = cooldown;

	commandNotes.push_back(note);

	while (commandNotes.size() > 32)
		commandNotes.pop_front();

	bool ability = requestId == "assist" || requestId == "attack";

	if (!ability) {
		for (auto it = abilityResultIds.begin(); it != abilityResultIds.end(); ++it) {
			if (*it == requestId) {
				ability = true;
				abilityResultIds.erase(it);
				break;
			}
		}
	}

	if (ability) {
		JSONSerializationType ev;
		ev["name"] = command.toCharArray();
		ev["actionCount"] = actionCount;
		ev["ok"] = ok;
		ev["error"] = error;
		ev["errorName"] = errorName.toCharArray();
		ev["detail"] = detail;
		ev["cooldown"] = cooldown;
		if (!requestId.isEmpty())
			ev["id"] = requestId.toCharArray();
		queueEvent("abilityResult", ev);
	}
}

void WorldState::expectAbilityResult(const String& requestId) {
	Locker locker(this);

	if (requestId.isEmpty() || requestId == "assist" || requestId == "attack")
		return;

	abilityResultIds.push_back(requestId);

	while (abilityResultIds.size() > 32)
		abilityResultIds.erase(abilityResultIds.begin());
}

void WorldState::takeCommandNotes(std::vector<CommandNote>& out) {
	Locker locker(this);

	out.clear();
	out.insert(out.end(), commandNotes.begin(), commandNotes.end());
	commandNotes.clear();
}

bool WorldState::chainTouchesSelf(uint64 parent) const {
	for (int depth = 0; depth < 6 && parent != 0; ++depth) {
		if (parent == selfID)
			return true;

		auto it = objects.find(parent);

		if (it == objects.end())
			return false;

		parent = it->second.parentID;
	}

	return false;
}

bool WorldState::isBelongingLocked(const WorldObject& obj) const {
	if (selfID == 0 || obj.objectID == selfID || obj.isCreature() || obj.typeTag == TAG_PLAY || !obj.hasContainment)
		return false;

	return chainTouchesSelf(obj.parentID);
}

const char* WorldState::containerTemplate(uint32 crc) const {
	if (crc == CRC_INVENTORY || crc == CRC_INVENTORY_SERVER)
		return "object/tangible/inventory/character_inventory.iff";

	if (crc == CRC_DATAPAD || crc == CRC_DATAPAD_SERVER)
		return "object/tangible/datapad/character_datapad.iff";

	if (crc == CRC_BANK || crc == CRC_BANK_SERVER)
		return "object/tangible/bank/character_bank.iff";

	if (crc == CRC_MISSION || crc == CRC_MISSION_SERVER)
		return "object/tangible/mission_bag/mission_bag.iff";

	return nullptr;
}

bool WorldState::resolveItem(const String& spec, uint64& oid, String& error) {
	Locker locker(this);

	String value = spec.trim();

	if (value.isEmpty()) {
		error = "item is empty";
		return false;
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
		WorldObject* obj = find(oid);

		if (obj == nullptr || !isBelongingLocked(*obj)) {
			error = "unknown item: " + value;
			return false;
		}

		return true;
	}

	String needle = value.toLowerCase();
	uint64 found = 0;
	int matches = 0;

	for (auto& entry : objects) {
		const WorldObject& obj = entry.second;

		if (!isBelongingLocked(obj))
			continue;

		String blob = obj.name + " " + obj.stf + " " + obj.templatePath;

		if (blob.toLowerCase().indexOf(needle) != -1) {
			found = obj.objectID;
			++matches;
		}
	}

	if (matches == 1) {
		oid = found;
		return true;
	}

	error = matches == 0 ? "unknown item: " + value : "ambiguous item: " + value;
	return false;
}

uint64 WorldState::getInventoryID() {
	Locker locker(this);

	uint64 busiest = 0;
	int busiestChildren = 0;

	for (auto& entry : objects) {
		const WorldObject& obj = entry.second;

		if (!isBelongingLocked(obj))
			continue;

		const char* path = containerTemplate(obj.crc);

		if (path != nullptr && String(path).indexOf("character_inventory") != -1)
			return obj.objectID;

		if (obj.parentID != selfID || !obj.hasContainment || obj.containment < 4)
			continue;

		int children = 0;

		for (auto& child : objects) {
			if (child.second.parentID == obj.objectID && child.second.hasContainment && child.second.containment == -1)
				++children;
		}

		if (children > busiestChildren) {
			busiestChildren = children;
			busiest = obj.objectID;
		}
	}

	return busiest;
}

String WorldState::equipCommandFor(uint64 oid, const String& kindOverride, String& error) {
	Locker locker(this);

	WorldObject* obj = find(oid);

	if (obj == nullptr || !isBelongingLocked(*obj)) {
		error = "unknown item";
		return "";
	}

	if (containerTemplate(obj->crc) != nullptr) {
		error = "that object is a container";
		return "";
	}

	String kind = kindOverride.trim().toLowerCase();

	if (kind == "weapon")
		return "transferitemweapon";

	if (kind == "armor")
		return "transferitemarmor";

	if (kind == "misc")
		return "transferitemmisc";

	if (!kind.isEmpty()) {
		error = "kind must be weapon, armor or misc";
		return "";
	}

	if (obj->typeTag == TAG_WEAO || looksLikeInstrument(*obj))
		return "transferitemweapon";

	return "transferitemarmor";
}

bool WorldState::getCombatView(uint64 oid, CombatView& view) {
	Locker locker(this);

	view = CombatView();
	WorldObject* obj = oid != 0 ? find(oid) : nullptr;

	if (obj == nullptr || !obj->isCreature())
		return false;

	view.present = true;
	view.player = obj->isPlayer;
	view.inCombat = (obj->states & STATE_COMBAT) != 0;
	view.alive = obj->isAlive();
	view.posture = obj->posture;
	view.targetID = obj->targetID;
	view.weaponID = obj->weaponID;
	fillWeaponRangeLocked(*obj, view.weaponIdealRange, view.weaponMaxRange);

	if (obj->hasCreo4 && obj->runSpeed > 0.f)
		view.effectiveRunSpeed = obj->runSpeed * obj->speedMultiplierMod;

	return true;
}

void WorldState::fillWeaponRangeLocked(const WorldObject& creature, float& ideal, float& maxRange) const {
	ideal = 0;
	maxRange = 0;

	if (creature.weaponID == 0)
		return;

	auto it = objects.find(creature.weaponID);

	if (it == objects.end() || !it->second.hasWeaponRange)
		return;

	ideal = it->second.idealRange;
	maxRange = it->second.maxRange;
}

JSONSerializationType WorldState::performanceJSON(const WorldObject& obj) const {
	JSONSerializationType json;
	bool performing = obj.performanceType != 0 || !obj.performanceAnimation.isEmpty();
	const char* kind = "none";

	if (performing) {
		String animation = obj.performanceAnimation.toLowerCase();

		if (animation.indexOf("dance_") == 0)
			kind = "dance";
		else if (animation.indexOf("music_") == 0)
			kind = "music";
		else
			kind = "unknown";
	}

	json["performing"] = performing;
	json["kind"] = kind;
	json["index"] = obj.performanceType;
	json["animation"] = obj.performanceAnimation.toCharArray();
	json["listenToId"] = obj.listenToID;
	return json;
}

JSONSerializationType WorldState::movementJSON(const WorldObject& obj) const {
	JSONSerializationType json;
	float effective = obj.runSpeed * obj.speedMultiplierMod;

	if (effective < 0.f)
		effective = 0.f;

	json["runSpeed"] = obj.runSpeed;
	json["walkSpeed"] = obj.walkSpeed;
	json["speedMultiplier"] = obj.speedMultiplierMod;
	json["speedMultiplierBase"] = obj.speedMultiplierBase;
	json["accelerationMultiplier"] = obj.accelerationBase;
	json["accelerationMultiplierMod"] = obj.accelerationMod;
	json["effectiveRunSpeed"] = effective;
	return json;
}

JSONSerializationType WorldState::listenersJSON() const {
	JSONSerializationType array = JSONSerializationType::array();

	for (auto& entry : objects) {
		const WorldObject& obj = entry.second;

		if (!obj.isCreature() || obj.objectID == selfID || obj.listenToID != selfID)
			continue;

		JSONSerializationType listener;
		listener["id"] = obj.objectID;
		listener["name"] = obj.name.toCharArray();
		array.push_back(listener);
	}

	return array;
}

String WorldState::performanceKeyLocked(const WorldObject& obj) const {
	StringBuffer buf;
	buf << obj.performanceType << "|" << obj.performanceAnimation << "|" << obj.listenToID;

	for (auto& entry : objects) {
		const WorldObject& other = entry.second;

		if (other.isCreature() && other.objectID != selfID && other.listenToID == selfID)
			buf << "|" << other.objectID;
	}

	return buf.toString();
}

JSONSerializationType WorldState::itemJSON(const WorldObject& obj) const {
	bool container = containerTemplate(obj.crc) != nullptr;

	if (!container && obj.parentID == selfID && obj.hasContainment && obj.containment >= 4) {
		for (auto& entry : objects) {
			const WorldObject& child = entry.second;

			if (child.parentID == obj.objectID && child.hasContainment && child.containment == -1) {
				container = true;
				break;
			}
		}
	}

	bool equipped = obj.parentID == selfID && obj.hasContainment && obj.containment >= 4 && !container;
	const char* kind = "tangible";

	if (container)
		kind = "container";
	else if (isVehicleDeviceLocked(obj))
		kind = "vehicle";
	else if (obj.typeTag == TAG_WEAO || looksLikeInstrument(obj))
		kind = "weapon";
	else if (textHas(obj.stf + " " + obj.name, "armor"))
		kind = "armor";

	JSONSerializationType json;
	json["id"] = obj.objectID;
	json["crc"] = obj.crc;
	json["template"] = obj.templatePath.toCharArray();
	json["name"] = obj.name.toCharArray();
	json["stf"] = obj.stf.toCharArray();
	json["containerId"] = obj.parentID;
	json["containment"] = obj.containment;
	json["equipped"] = equipped;
	json["kind"] = kind;

	if (obj.hasItno && isVehicleDeviceLocked(obj)) {
		json["called"] = obj.itnoStatus == 1;
		json["status"] = obj.itnoStatus == 1 ? "called" : "stored";
	}

	if (obj.hasWeaponRange) {
		json["idealRange"] = obj.idealRange;
		json["maxRange"] = obj.maxRange;
	}

	return json;
}

JSONSerializationType WorldState::itemsJSON() const {
	JSONSerializationType array = JSONSerializationType::array();

	for (auto& entry : objects) {
		const WorldObject& obj = entry.second;

		if (isBelongingLocked(obj))
			array.push_back(itemJSON(obj));
	}

	return array;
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
	ObjectPosition pos;
	fillPositionLocked(obj, pos);

	json["x"] = pos.x;
	json["y"] = pos.y;
	json["z"] = pos.z;
	json["cellId"] = pos.cellID;

	if (pos.buildingID != 0)
		json["buildingId"] = pos.buildingID;

	if (isRidingLocked(obj) && obj.parentID != 0)
		json["vehicleId"] = obj.parentID;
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
		addPosition(json, obj);

	if (full || (dirty & (WorldObject::DIRTY_MOUNT | WorldObject::DIRTY_STATES | WorldObject::DIRTY_PARENT | WorldObject::DIRTY_POSTURE)))
		appendMountFields(json, obj);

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
		json["wounds"] = intArray(obj.wounds, 9);
	}

	if ((dirty & WorldObject::DIRTY_WEAPON) || full)
		json["weaponId"] = obj.weaponID;

	if (((dirty & WorldObject::DIRTY_PERFORMANCE) || full) && (obj.hasPerformance || obj.hasCreo4))
		json["performance"] = performanceJSON(obj);

	if (((dirty & WorldObject::DIRTY_SPEED) || full) && obj.hasCreo4)
		json["movement"] = movementJSON(obj);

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
	json["listeners"] = listenersJSON();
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

		WorldObject* body = find(member.first);

		if (body != nullptr && body->hasCreo3) {
			m["inRange"] = true;
			m["posture"] = getPostureName(body->posture);
			m["alive"] = body->isAlive();
			m["inCombat"] = (body->states & STATE_COMBAT) != 0;
			m["ham"] = intArray(body->ham, 9);
			m["maxHam"] = intArray(body->maxHam, 9);
			m["wounds"] = intArray(body->wounds, 9);
			m["targetId"] = body->targetID;
			m["defenders"] = body->defenders;
			appendMountFields(m, *body);
		} else {
			m["inRange"] = false;
		}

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
	json["inventory"] = itemsJSON();
	json["vehicle"] = vehicleStateJSON();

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

		if (inventoryDirty && selfID != 0) {
			inventoryDirty = false;

			JSONSerializationType ev;
			ev["items"] = itemsJSON();
			out.emplace_back("inventory", ev);
		}

		if (selfID != 0) {
			String vehicleKey = vehicleStateKeyLocked();

			if (vehicleKey != lastVehicleKey) {
				lastVehicleKey = vehicleKey;
				out.emplace_back("vehicle", vehicleStateJSON());
			}
		}

		if (WorldObject* self = find(selfID)) {
			if (self->hasCreo6 || self->hasPerformance) {
				String key = performanceKeyLocked(*self);

				if (key != lastPerformanceKey) {
					lastPerformanceKey = key;

					JSONSerializationType ev = performanceJSON(*self);
					ev["listeners"] = listenersJSON();
					out.emplace_back("performance", ev);
				}
			}
		}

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

				queueMountTransition(obj, leaderID, out);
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
				queueMountTransition(obj, leaderID, out);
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

			queueMountTransition(obj, leaderID, out);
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

bool WorldState::isMountParentLocked(uint64 parentId) const {
	auto it = objects.find(parentId);

	if (it == objects.end())
		return false;

	const WorldObject& parent = it->second;

	if (parent.isCreature() || parent.creatureLink != 0)
		return true;

	if ((parent.states & STATE_MOUNTEDCREATURE) != 0)
		return true;

	return lookupCrc(VEHICLE_MOBILES, sizeof(VEHICLE_MOBILES) / sizeof(VEHICLE_MOBILES[0]), parent.crc) != nullptr;
}

bool WorldState::isRidingLocked(const WorldObject& obj) const {
	if ((obj.states & STATE_RIDINGMOUNT) != 0)
		return true;

	if (obj.posture == 10 || obj.posture == 11)
		return true;

	// PlayerArrangement::RIDER. Equipped gear also uses 4, but only on an item.
	return obj.isCreature() && obj.hasContainment && obj.containment == 4 && obj.parentID != 0 && isMountParentLocked(obj.parentID);
}

bool WorldState::isVehicleDeviceLocked(const WorldObject& obj) const {
	if (lookupCrc(VEHICLE_PCDS, sizeof(VEHICLE_PCDS) / sizeof(VEHICLE_PCDS[0]), obj.crc) != nullptr)
		return true;

	if (obj.typeTag != TAG_ITNO && !obj.hasItno)
		return false;

	String blob = (obj.templatePath + " " + obj.stf + " " + obj.name).toLowerCase();
	return blob.indexOf("swoop") != -1 || blob.indexOf("speeder") != -1 || blob.indexOf("jetpack") != -1 || blob.indexOf("landspeeder") != -1;
}

uint64 WorldState::findLinkedVehicleLocked(uint64 ownerId) const {
	if (ownerId == 0)
		return 0;

	uint64 match = 0;
	uint64 only = 0;
	int count = 0;

	for (auto& entry : objects) {
		const WorldObject& obj = entry.second;

		if (!obj.isCreature() || obj.isPlayer || obj.creatureLink != ownerId || obj.parentID != 0)
			continue;

		++count;
		only = obj.objectID;

		String blob = (obj.templatePath + " " + obj.name + " " + obj.stf).toLowerCase();
		bool vehicle = lookupCrc(VEHICLE_MOBILES, sizeof(VEHICLE_MOBILES) / sizeof(VEHICLE_MOBILES[0]), obj.crc) != nullptr
			|| blob.indexOf("vehicle") != -1 || blob.indexOf("swoop") != -1 || blob.indexOf("speeder") != -1 || blob.indexOf("jetpack") != -1;

		if (vehicle)
			match = obj.objectID;
	}

	if (match != 0)
		return match;

	return count == 1 ? only : 0;
}

void WorldState::fillVehicleViewLocked(VehicleView& view) const {
	view = VehicleView();

	const WorldObject* self = nullptr;
	auto selfIt = objects.find(selfID);

	if (selfIt != objects.end())
		self = &selfIt->second;

	if (self == nullptr)
		return;

	view.mounted = isRidingLocked(*self);
	view.indoors = self->parentID != 0 && !view.mounted;
	view.inCombat = (self->states & STATE_COMBAT) != 0;

	if (view.mounted)
		view.vehicleId = self->parentID;

	uint64 first = 0;
	uint64 calledDevice = 0;

	for (auto& entry : objects) {
		const WorldObject& obj = entry.second;

		if (!isBelongingLocked(obj) || !isVehicleDeviceLocked(obj))
			continue;

		if (first == 0)
			first = obj.objectID;

		if (obj.hasItno && obj.itnoStatus == 1)
			calledDevice = obj.objectID;
	}

	uint64 device = calledDevice != 0 ? calledDevice : first;

	if (device != 0) {
		auto it = objects.find(device);
		view.haveDevice = it != objects.end();
		view.deviceId = device;

		if (it != objects.end()) {
			view.name = it->second.name;
			view.templatePath = it->second.templatePath;
			view.called = it->second.hasItno && it->second.itnoStatus == 1;
		}
	}

	if (view.vehicleId == 0)
		view.vehicleId = findLinkedVehicleLocked(selfID);

	if (view.vehicleId != 0)
		view.called = true;

	if (view.vehicleId != 0) {
		auto it = objects.find(view.vehicleId);

		if (it != objects.end()) {
			float speed = effectiveSpeed(it->second);

			if (speed > view.speed)
				view.speed = speed;
		}
	}

	if (view.mounted) {
		float own = effectiveSpeed(*self);

		if (own > view.speed)
			view.speed = own;
	}
}

JSONSerializationType WorldState::vehicleStateJSON() const {
	VehicleView view;
	fillVehicleViewLocked(view);

	JSONSerializationType json;
	JSONSerializationType devices = JSONSerializationType::array();

	for (auto& entry : objects) {
		const WorldObject& obj = entry.second;

		if (!isBelongingLocked(obj) || !isVehicleDeviceLocked(obj))
			continue;

		JSONSerializationType device;
		device["id"] = obj.objectID;
		device["name"] = obj.name.toCharArray();
		device["stf"] = obj.stf.toCharArray();
		device["template"] = obj.templatePath.toCharArray();
		device["called"] = obj.hasItno && obj.itnoStatus == 1;
		device["status"] = !obj.hasItno ? "unknown" : (obj.itnoStatus == 1 ? "called" : "stored");
		devices.push_back(device);
	}

	json["devices"] = devices;
	json["deviceId"] = view.deviceId;
	json["called"] = view.called;
	json["vehicleId"] = view.vehicleId;
	json["mounted"] = view.mounted;
	json["speed"] = view.speed;
	json["indoors"] = view.indoors;
	json["inCombat"] = view.inCombat;
	return json;
}

String WorldState::vehicleStateKeyLocked() const {
	VehicleView view;
	fillVehicleViewLocked(view);

	StringBuffer buf;
	buf << view.deviceId << "|" << (view.called ? 1 : 0) << "|" << view.vehicleId << "|" << (view.mounted ? 1 : 0) << "|" << (int) (view.speed * 10.f);

	for (auto& entry : objects) {
		const WorldObject& obj = entry.second;

		if (!isBelongingLocked(obj) || !isVehicleDeviceLocked(obj))
			continue;

		buf << "|" << obj.objectID << ":" << (obj.hasItno ? obj.itnoStatus : 2);
	}

	return buf.toString();
}

void WorldState::appendMountFields(JSONSerializationType& json, const WorldObject& obj) const {
	bool riding = isRidingLocked(obj);
	json["mounted"] = riding;

	if (riding && obj.parentID != 0)
		json["vehicleId"] = obj.parentID;

	if (obj.creatureLink != 0)
		json["linkedCreatureId"] = obj.creatureLink;

	if ((obj.states & STATE_MOUNTEDCREATURE) != 0)
		json["hasRider"] = true;
}

void WorldState::queueMountTransition(WorldObject& obj, uint64 leaderID, std::vector<std::pair<std::string, JSONSerializationType>>& out) {
	if (!obj.isCreature() || !obj.hasCreo3)
		return;

	int riding = isRidingLocked(obj) ? 1 : 0;
	uint64 vehicle = riding != 0 ? obj.parentID : 0;

	if (obj.mountAnnounced < 0) {
		obj.mountAnnounced = riding;
		obj.announcedVehicle = vehicle;

		if (riding == 0)
			return;
	} else if (obj.mountAnnounced == riding && obj.announcedVehicle == vehicle) {
		return;
	} else {
		obj.mountAnnounced = riding;
		obj.announcedVehicle = vehicle;
	}

	JSONSerializationType ev;
	ev["id"] = obj.objectID;
	ev["name"] = obj.name.toCharArray();
	ev["mounted"] = riding != 0;
	ev["vehicleId"] = vehicle;

	float speed = 0.f;

	if (riding != 0 && vehicle != 0) {
		auto it = objects.find(vehicle);

		if (it != objects.end())
			speed = effectiveSpeed(it->second);
	}

	if (riding != 0) {
		float own = effectiveSpeed(obj);

		if (own > speed)
			speed = own;
	}

	ev["speed"] = speed;
	ev["self"] = obj.objectID == selfID;
	ev["leader"] = leaderID != 0 && obj.objectID == leaderID;
	out.emplace_back("mounted", ev);
}

bool WorldState::isRiding(uint64 oid) {
	Locker locker(this);

	WorldObject* obj = oid != 0 ? find(oid) : nullptr;
	return obj != nullptr && isRidingLocked(*obj);
}

bool WorldState::isIndoors(uint64 oid) {
	Locker locker(this);

	WorldObject* obj = oid != 0 ? find(oid) : nullptr;
	return obj != nullptr && obj->parentID != 0 && !isRidingLocked(*obj);
}

float WorldState::mountRunSpeed(uint64 riderOid) {
	Locker locker(this);

	WorldObject* rider = riderOid != 0 ? find(riderOid) : nullptr;

	if (rider == nullptr || !isRidingLocked(*rider))
		return 0.f;

	float speed = 0.f;

	if (rider->parentID != 0) {
		auto it = objects.find(rider->parentID);

		if (it != objects.end())
			speed = effectiveSpeed(it->second);
	}

	float own = effectiveSpeed(*rider);
	return own > speed ? own : speed;
}

bool WorldState::getOwnVehicle(VehicleView& view) {
	Locker locker(this);
	fillVehicleViewLocked(view);
	return view.haveDevice || view.vehicleId != 0 || view.mounted;
}

bool WorldState::resolveVehicleDevice(const String& spec, uint64& deviceId, String& error) {
	Locker locker(this);

	std::vector<uint64> devices;

	for (auto& entry : objects) {
		if (isBelongingLocked(entry.second) && isVehicleDeviceLocked(entry.second))
			devices.push_back(entry.second.objectID);
	}

	if (devices.empty()) {
		error = "no vehicle in datapad";
		return false;
	}

	String value = spec.trim();

	if (value.isEmpty()) {
		for (uint64 id : devices) {
			WorldObject* obj = find(id);

			if (obj != nullptr && obj->hasItno && obj->itnoStatus == 1) {
				deviceId = id;
				return true;
			}
		}

		deviceId = devices.front();
		return true;
	}

	bool numeric = true;

	for (int i = 0; i < value.length(); ++i) {
		if (!Character::isDigit(value.charAt(i))) {
			numeric = false;
			break;
		}
	}

	if (numeric) {
		uint64 id = UnsignedLong::valueOf(value);

		for (uint64 have : devices) {
			if (have == id) {
				deviceId = id;
				return true;
			}
		}

		error = "unknown vehicle: " + value;
		return false;
	}

	String needle = value.toLowerCase();
	uint64 found = 0;
	int matches = 0;

	for (uint64 id : devices) {
		WorldObject* obj = find(id);

		if (obj == nullptr)
			continue;

		String blob = obj->name + " " + obj->stf + " " + obj->templatePath;

		if (blob.toLowerCase().indexOf(needle) != -1) {
			found = id;
			++matches;
		}
	}

	if (matches == 1) {
		deviceId = found;
		return true;
	}

	error = matches == 0 ? "unknown vehicle: " + value : "ambiguous vehicle: " + value;
	return false;
}

#include "Zone.h"
#include "ZonePacketHandler.h"
#include "ClientCore.h"
#include "client/zone/objects/scene/SceneObject.h"
#include "server/zone/packets/zone/SelectCharacter.h"
#include "server/zone/packets/zone/CmdSceneReady.h"
#include "client/zone/managers/object/ObjectManager.h"
#include "client/zone/managers/objectcontroller/ObjectController.h"
#include "client/zone/world/WorldState.h"
#include "server/zone/packets/charcreation/ClientCreateCharacter.h"

ZonePacketHandler::ZonePacketHandler(const String& s, Zone* z, ClientCore* clientCore) : Logger(s) {
	zone = z;
	core = clientCore;

	setLogging(true);
	setGlobalLogging(true);
	setLogLevel(static_cast<Logger::LogLevel>(ClientCore::getLogLevel()));
}

#define CASE_OPCODE(str) case STRING_HASHCODE(str): what = str

// server/zone/packets/player/LogoutMessage.h writes this CRC literally
static_assert(STRING_HASHCODE("LogoutMessage") == 0x42FD19DD, "LogoutMessage opcode mismatch");

// Opcodes the server writes as literals (server/zone/packets/...)
static_assert(STRING_HASHCODE("UpdateTransformMessage") == 0x1B24F808, "UpdateTransformMessage opcode mismatch");
static_assert(STRING_HASHCODE("UpdateTransformWithParentMessage") == 0xC867AB5A, "UpdateTransformWithParentMessage opcode mismatch");
static_assert(STRING_HASHCODE("UpdatePvpStatusMessage") == 0x08A1C126, "UpdatePvpStatusMessage opcode mismatch");
static_assert(STRING_HASHCODE("SceneDestroyObject") == 0x4D45D504, "SceneDestroyObject opcode mismatch");
static_assert(STRING_HASHCODE("SceneEndBaselines") == 0x2C436037, "SceneEndBaselines opcode mismatch");
static_assert(STRING_HASHCODE("DeltasMessage") == 0x12862153, "DeltasMessage opcode mismatch");
static_assert(STRING_HASHCODE("ChatRoomMessage") == 0xCD4CE444, "ChatRoomMessage opcode mismatch");
static_assert(STRING_HASHCODE("ChatRoomList") == 0x70DEB197, "ChatRoomList opcode mismatch");
static_assert(STRING_HASHCODE("ChatOnSendInstantMessage") == 0x88DBB381, "ChatOnSendInstantMessage opcode mismatch");
static_assert(STRING_HASHCODE("ChatInstantMessageToClient") == 0x3C565CED, "ChatInstantMessageToClient opcode mismatch");

void ZonePacketHandler::handleMessage(Message* pack) {
	Locker lock(this);

	sys::uint16 opcount = pack->parseShort();
	sys::uint32 opcode = pack->parseInt();

	String what;

	switch (opcount) {
	case 1:
		switch (opcode) {
		CASE_OPCODE("CmdSceneReady");
			handleCmdSceneReady(pack);
			break;
		CASE_OPCODE("LogoutMessage");
			handleLogoutMessage(pack);
			break;
		}
		break;
	case 2:
		switch (opcode) {
		CASE_OPCODE("ClientCreateCharacterSuccess");
			handleClientCreateCharacterSuccess(pack);
			break;
		CASE_OPCODE("SceneEndBaselines");
			zone->getWorld()->onEndBaselines(pack->parseLong());
			break;
		CASE_OPCODE("ChatPersistentMessageToClient");
			break;
		CASE_OPCODE("ChatServerStatus");
			break;
		CASE_OPCODE("ParametersMessage");
			break;
		CASE_OPCODE("ServerTimeMessage");
			break;
		CASE_OPCODE("ChatRoomList");
			zone->getWorld()->onRoomList(pack);
			break;
		CASE_OPCODE("SuiCreatePageMessage");
			handleSuiCreatePageMessage(pack);
			break;
		}
		break;
	case 3:
		switch (opcode) {
		CASE_OPCODE("ErrorMessage");
			handleErrorMessage(pack);
			break;
		CASE_OPCODE("ClientCreateCharacterFailed");
			handleClientCreateCharacterFailed(pack);
			break;
		CASE_OPCODE("UpdateCellPermissionMessage");
			break;
		CASE_OPCODE("ServerWeatherMessage");
			break;
		CASE_OPCODE("ChatOnGetFriendsList");
			break;
		CASE_OPCODE("ChatOnGetIgnoreList");
			break;
		CASE_OPCODE("ChatOnLeaveRoom");
			break;
		CASE_OPCODE("SceneDestroyObject");
			zone->getWorld()->onDestroy(pack->parseLong());
			break;
		CASE_OPCODE("ChatOnSendInstantMessage");
			handleChatOnSendInstantMessage(pack);
			break;
		}
		break;

	case 4:
		switch (opcode) {
		CASE_OPCODE("ClientPermissionsMessage");
			handleClientPermissionsMessage(pack);
			break;

		CASE_OPCODE("ClientRandomNameResponse");
			handleClientRandomNameResponse(pack);
			break;

		CASE_OPCODE("UpdateContainmentMessage");
			handleUpdateContainmentMessage(pack);
			break;

		CASE_OPCODE("ChatSystemMessage");
			handleChatSystemMessage(pack);
			break;

		CASE_OPCODE("UpdatePvpStatusMessage");
			handleUpdatePvpStatusMessage(pack);
			break;

		CASE_OPCODE("AttributeListMessage");
			handleAttributeListMessage(pack);
			break;

		CASE_OPCODE("ClientOpenContainerMessage");
			handleClientOpenContainerMessage(pack);
			break;
		}
		break;
	case 5:
		switch (opcode) {
		CASE_OPCODE("SceneCreateObjectByCrc");
			handleSceneObjectCreateMessage(pack);
			break;

		CASE_OPCODE("BaselinesMessage");
			handleBaselineMessage(pack);
			break;

		CASE_OPCODE("ChatInstantMessageToClient");
			handleChatInstantMessageToClient(pack);
			break;

		CASE_OPCODE("ObjControllerMessage");
			handleObjectControllerMessage(pack);
			break;

		CASE_OPCODE("DeltasMessage");
			handleDeltasMessage(pack);
			break;

		CASE_OPCODE("ChatOnDestroyRoom");
			break;

		CASE_OPCODE("ChatOnEnteredRoom");
			break;

		CASE_OPCODE("ChatRoomMessage");
			handleChatRoomMessage(pack);
			break;
		}
		break;
	case 8:
		switch (opcode) {
		CASE_OPCODE("UpdateTransformMessage");
			handleUpdateTransformMessage(pack, false);
			break;

		CASE_OPCODE("UpdateTransformWithParentMessage");
			handleUpdateTransformMessage(pack, true);
			break;
		}
		break;
	case 9:
		switch (opcode) {
		CASE_OPCODE("CmdStartScene");
			handleCmdStartScene(pack);
			break;
		}
		break;
	}

	if (what.isEmpty()) {
		uint32 count = unknownOpcodes.contains(opcode) ? unknownOpcodes.get(opcode) : 0;
		unknownOpcodes.put(opcode, count + 1);
		what = "unknown";
	}

	debug() << __FUNCTION__ << ": " << what << "(opcount=" << opcount << ", opcode=0x" << uppercase << hex << opcode << ")";

	// Auto-signal for all recognized packets (signal() ignores if no waiter)
	if (!what.isEmpty() && what != "unknown") {
		zone->signal(opcode);
	}
}

void ZonePacketHandler::handleClientPermissionsMessage(Message* pack) {
	info(true) << __FUNCTION__;

	bool canLogin = pack->parseByte();
	bool canCreateRegularCharacter = pack->parseByte();
	bool canCreateJediCharacter = pack->parseByte();
	bool canSkipTutorial = pack->parseByte();

	// Store permissions on zone for actions to check
	zone->setPermissions(canLogin, canCreateRegularCharacter, canCreateJediCharacter, canSkipTutorial);

	info(true) << "Client permissions received:";
	info(true) << "    canLogin = " << canLogin;
	info(true) << "    canCreateCharacter = " << canCreateRegularCharacter;
	info(true) << "    canCreateJedi = " << canCreateJediCharacter;
	info(true) << "    canSkipTutorial = " << canSkipTutorial;
}

void ZonePacketHandler::handleCmdStartScene(Message* pack) {
	info(true) << __FUNCTION__;

	BaseClient* client = (BaseClient*) pack->getClient();

	uint8 unknown = pack->parseByte();
	uint64 selfPlayerObjectID = pack->parseLong();
	String terrain;
	pack->parseAscii(terrain);

	float x = pack->parseFloat();
	float z = pack->parseFloat();
	float y = pack->parseFloat();

	String race;
	pack->parseAscii(race);

	uint64 galacticTime = pack->parseLong();

	// Server confirms our character OID
	if (core->selectedCharacterOid != selfPlayerObjectID) {
		error() << "Scene starting for wrong OID: " << selfPlayerObjectID
			<< "; expected OID: " << core->selectedCharacterOid
			<< "; aborting Scene.";
		return;
	}

	info(true) << "Scene Starting for character OID: " << selfPlayerObjectID;

	zone->getWorld()->onStartScene(selfPlayerObjectID, terrain, x, z, y);

	BaseMessage* msg = new CmdSceneReady();
	client->sendPacket(msg);

	zone->setSceneStarted();
}

void ZonePacketHandler::handleSceneObjectCreateMessage(Message* pack) {
	BaseClient* client = (BaseClient*) pack->getClient();
	uint64 objectID = pack->parseLong();
	pack->shiftOffset(16);

	float x = pack->parseFloat();
	float z = pack->parseFloat();
	float y = pack->parseFloat();

	uint32 crc = pack->parseInt();

	zone->getWorld()->onCreate(objectID, crc, x, z, y);

	ObjectManager* objectManager = zone->getObjectManager();
	if (objectManager == nullptr) {
		error("object manager was nullptr");
		return;
	}

	SceneObject* object = objectManager->createObject(crc, objectID);

	if (object == nullptr) {
		client->debug() << "unknown crc 0x" << hex << crc << " received in SceneObjectCreateMessage";
		return;
	}

	object->setClient(zone->getZoneClient());
}

void ZonePacketHandler::handleBaselineMessage(Message* pack) {
	BaseClient* client = (BaseClient*) pack->getClient();

	uint64 oid = pack->parseLong();
	uint32 nametype = pack->parseInt();
	uint8 type = pack->parseByte();

	uint32 size = pack->parseInt();

	uint16 opcount = pack->parseShort();

	// The world model reads baselines by type tag; it does not need the
	// template-backed SceneObject below (ObjectManager registers no object
	// types yet, so getObject() finds nothing).
	int dataOffset = pack->getOffset();
	zone->getWorld()->onBaseline(oid, nametype, type, pack);
	pack->setOffset(dataOffset);

	SceneObject* object = zone->getObject(oid);

	if (object == nullptr) {
		client->debug("received baseline for null object");
		return;
	}

	Locker objectLocker(object);

	switch (type) {
	case 3:
		object->parseBaseline3(pack);
		break;
	case 6:
		object->parseBaseline6(pack);
		break;
	default:
		break;
	}
}

void ZonePacketHandler::handleChatInstantMessageToClient(Message* pack) {
	BaseClient* client = (BaseClient*) pack->getClient();

	String game, galaxy, name;
	UnicodeString message;

	pack->parseAscii(game);
	pack->parseAscii(galaxy);
	pack->parseAscii(name);
	pack->parseUnicode(message);

	StringBuffer infoMsg;
	infoMsg << "instant message from [" << name << "] : " << message.toString();
	client->info(infoMsg.toString());

	JSONSerializationType ev;
	ev["from"] = name.toCharArray();
	ev["text"] = message.toString().toCharArray();
	core->emitEvent("tell", ev);
}

void ZonePacketHandler::handleChatOnSendInstantMessage(Message* pack) {
	uint32 result = pack->parseInt();
	uint32 sequence = pack->parseInt();

	String recipient, requestId;
	zone->takePendingTell(sequence, recipient, requestId);

	// ChatManager.idl: IM_SUCCESS 0, IM_OFFLINE / NOAVATAR 4, IM_IGNORED 9, IM_TOOLONG 0x10
	const char* resultName = "error";

	switch (result) {
	case 0x00: resultName = "ok"; break;
	case 0x04: resultName = "offline"; break;
	case 0x09: resultName = "ignored"; break;
	case 0x10: resultName = "tooLong"; break;
	}

	JSONSerializationType ev;
	ev["sequence"] = sequence;
	ev["to"] = recipient.toCharArray();
	ev["ok"] = result == 0;
	ev["result"] = result;
	ev["resultName"] = resultName;
	if (!requestId.isEmpty())
		ev["id"] = requestId.toCharArray();
	core->emitEvent("tellResult", ev);
}

void ZonePacketHandler::handleChatRoomMessage(Message* pack) {
	String game, galaxy, sender;
	pack->parseAscii(game);
	pack->parseAscii(galaxy);
	pack->parseAscii(sender);

	uint32 roomID = pack->parseInt();

	UnicodeString message;
	pack->parseUnicode(message);

	String path = zone->getWorld()->getRoomPath(roomID);

	// Group rooms are "SWG.<galaxy>.group.<groupId>.GroupChat" (ChatManager::createGroupRoom)
	JSONSerializationType ev;
	ev["roomId"] = roomID;
	ev["room"] = path.toCharArray();
	ev["channel"] = path.toLowerCase().indexOf(".group.") != -1 ? "group" : "room";
	ev["from"] = sender.toCharArray();
	ev["text"] = message.toString().toCharArray();
	core->emitEvent("chatRoom", ev);
}

/**
 * Read an out-of-band prose package (StringIdChatParameter::addToPacketStream)
 * as ChatSystemMessage and SpatialChat carry it after an empty text.
 * Fills stf ("file:key") and the TU/TT/TO parameters as names or text.
 */
void ZonePacketHandler::parseProsePackage(Message* pack, JSONSerializationType& ev) {
	uint32 size = pack->parseInt(); // in 16-bit units

	if (size == 0)
		return;

	int end = pack->getOffset() + size * 2;

	pack->parseShort(); // padding flag
	uint8 type = pack->parseByte();
	pack->parseInt();

	if (type != 1) { // TYPE_STRINGID; waypoints are not decoded
		pack->setOffset(end);
		return;
	}

	String file, key;
	pack->parseAscii(file);
	pack->parseInt();
	pack->parseAscii(key);
	ev["stf"] = (file + ":" + key).toCharArray();

	const char* names[] = {"tu", "tt", "to"};

	for (int i = 0; i < 3; ++i) {
		uint64 oid = pack->parseLong();
		String pfile, pkey;
		pack->parseAscii(pfile);
		pack->parseInt();
		pack->parseAscii(pkey);
		UnicodeString text;
		pack->parseUnicode(text);

		String value;

		if (!text.isEmpty())
			value = text.toString();
		else if (oid != 0)
			value = zone->getWorld()->getObjectName(oid);
		else if (!pkey.isEmpty())
			value = "@" + pfile + ":" + pkey;

		if (!value.isEmpty())
			ev[names[i]] = value.toCharArray();

		if (oid != 0)
			ev[std::string(names[i]) + "Id"] = oid;
	}

	int di = pack->parseSignedInt();
	float df = pack->parseFloat();

	if (di != 0)
		ev["di"] = di;

	if (df != 0)
		ev["df"] = df;

	pack->setOffset(end);
}

void ZonePacketHandler::handleChatSystemMessage(Message* pack) {
	info(true) << __FUNCTION__;

	uint8 type = pack->parseByte();

	UnicodeString message;
	pack->parseUnicode(message);

	info(true) << "type=" << type << "; len=" << message.length();

	StringTokenizer lines(message.toString());
	lines.setDelimeter("\n");

	while (lines.hasMoreTokens()) {
		String line;
		lines.getStringToken(line);
		info(true) << "> " << line;
	}

	JSONSerializationType ev;
	ev["text"] = message.toString().toCharArray();
	ev["displayType"] = type;

	if (pack->getOffset() + 4 <= pack->size())
		parseProsePackage(pack, ev);

	String stf = message.toString().trim();

	if (ev.contains("stf")) {
		stf = ev["stf"].get<std::string>().c_str();
		info(true) << "> @" << stf;
	} else if (stf.beginsWith("@")) {
		// sendSystemMessage("@group:disbanded") arrives as the text itself
		stf = stf.subString(1);
	}

	if (stf.beginsWith("group:"))
		zone->getWorld()->onGroupMessage(stf);

	if (!stf.isEmpty())
		zone->getWorld()->onSystemMessage(stf);

	core->emitEvent("systemMessage", ev);
}

void ZonePacketHandler::handleObjectControllerMessage(Message* pack) {
	uint32 header1 = pack->parseInt();
	uint32 header2 = pack->parseInt();

	uint64 objectID = pack->parseLong();

	pack->parseInt();

	switch (header2) {
	case 0xF4: // SpatialChat
		handleSpatialChat(pack);
		break;
	case 0x147: // ObjectMenuResponse
		handleObjectMenuResponse(pack);
		break;
	case 0x117: // CommandQueueRemove
		handleCommandQueueRemove(pack);
		break;
	case 0xCC: // CombatAction
		handleCombatAction(pack);
		break;
	case 0x71: // DataTransform
		handleDataTransform(objectID, pack, false);
		break;
	case 0xF1: // DataTransformWithParent
		handleDataTransform(objectID, pack, true);
		break;
	case 0x140: // WeaponRanges
		handleWeaponRanges(pack);
		break;
	case 0x134: { // CombatSpam: who used what on whom, e.g. cbt_spam:fullautosingle1_hit
		JSONSerializationType ev;
		WorldState* world = zone->getWorld();
		uint64 attackerId = pack->parseLong();
		uint64 defenderId = pack->parseLong();
		pack->parseLong(); // weapon or item
		ev["attackerId"] = attackerId;
		ev["attackerName"] = world->getObjectName(attackerId).toCharArray();
		ev["defenderId"] = defenderId;
		ev["damage"] = pack->parseInt();
		String file, key;
		pack->parseAscii(file);
		pack->parseInt();
		pack->parseAscii(key);
		ev["stf"] = (file + ":" + key).toCharArray();
		core->emitEvent("combatSpam", ev);
		break;
	}
	case 0xDD: // StartNpcConversation
	case 0xDE: // StopNpcConversation
	case 0xDF: // NpcConversationMessage
	case 0xE0: // StringList (conversation options)
		handleConversation(header2, pack);
		break;
	default:
		break;
	}
}

/**
 * NPC conversations, reported as events so a test drive can follow one:
 * conversationStarted / conversationEnded with the NPC, conversationMessage
 * with the NPC's line (text, or stf and parameters), conversationOptions with
 * the choices in order. A choice is made with the npcconversationselect
 * command and the option's index.
 */
void ZonePacketHandler::handleConversation(uint32 type, Message* pack) {
	JSONSerializationType ev;

	if (type == 0xDD || type == 0xDE) {
		ev["npcId"] = pack->parseLong();
		core->emitEvent(type == 0xDD ? "conversationStarted" : "conversationEnded", ev);
		return;
	}

	if (type == 0xDF) {
		// Either a plain unicode line, or a prose package whose first 16-bit
		// unit after the size is a zero padding flag.
		int start = pack->getOffset();
		uint32 units = pack->parseInt();
		uint16 first = pack->parseShort();
		pack->setOffset(start);

		if (first == 0) {
			// The prose package's layout differs from the one parseProsePackage
			// reads, so keep its readable runs: "@file:key" and parameter text.
			pack->parseInt();
			int end = Math::min((int) pack->size(), pack->getOffset() + (int) units * 2);
			// A single zero byte is the high half of a UTF-16 character; two or
			// more non-printable bytes separate fields.
			String text;
			int skipped = 0;

			while (pack->getOffset() < end) {
				char c = (char) pack->parseByte();

				if (c >= 0x20 && c < 0x7F) {
					if (skipped >= 2 && !text.isEmpty())
						text += " ";

					text += c;
					skipped = 0;
				} else {
					skipped++;
				}
			}

			ev["text"] = text.toCharArray();
		} else {
			UnicodeString text;
			pack->parseUnicode(text);
			ev["text"] = text.toString().toCharArray();
		}

		core->emitEvent("conversationMessage", ev);
		return;
	}

	uint8 count = pack->parseByte();
	auto options = JSONSerializationType::array();

	for (int i = 0; i < count; ++i) {
		UnicodeString option;
		pack->parseUnicode(option);
		options.push_back(option.toString().toCharArray());
	}

	ev["options"] = options;
	core->emitEvent("conversationOptions", ev);
}

void ZonePacketHandler::handleSpatialChat(Message* pack) {
	uint64 senderID = pack->parseLong();
	uint64 chatTargetID = pack->parseLong();

	UnicodeString message;
	pack->parseUnicode(message);

	uint16 volume = pack->parseShort();
	uint16 chatType = pack->parseShort();
	uint16 mood = pack->parseShort();
	pack->parseByte(); // flags
	uint8 language = pack->parseByte();

	WorldState* world = zone->getWorld();

	JSONSerializationType ev;
	ev["fromId"] = senderID;
	ev["from"] = world->getObjectName(senderID).toCharArray();
	ev["self"] = senderID == world->getSelfID();
	ev["targetId"] = chatTargetID;
	ev["text"] = message.toString().toCharArray();
	ev["chatType"] = chatType;
	ev["mood"] = mood;
	ev["volume"] = volume;
	ev["language"] = language;

	if (message.isEmpty() && pack->getOffset() + 4 <= pack->size())
		parseProsePackage(pack, ev);

	core->emitEvent("spatialChat", ev);
}

void ZonePacketHandler::handleCommandQueueRemove(Message* pack) {
	uint32 actionCount = pack->parseInt();
	float timer = pack->parseFloat();
	uint32 error = pack->parseInt();
	uint32 detail = pack->parseInt();

	String command, requestId;
	bool ours = zone->takePendingCommand(actionCount, command, requestId);

	// Error codes as QueueCommand::onFail / onStateFail / onLocomotionFail send them.
	// Many failures (e.g. not enough HAM, wrong weapon) clear the command with
	// error 0 and explain it in a system message instead.
	const char* errorName = "none";

	switch (error) {
	case 0: errorName = "none"; break;
	case 1: errorName = "locomotion"; break;	// detail = locomotion
	case 3: errorName = "invalidTarget"; break;
	case 4: errorName = "tooFar"; break;
	case 5: errorName = "invalidState"; break;	// detail = state bit number
	default: errorName = "error"; break;
	}

	JSONSerializationType ev;
	ev["actionCount"] = actionCount;
	ev["command"] = command.toCharArray();
	ev["ours"] = ours;
	if (!requestId.isEmpty())
		ev["id"] = requestId.toCharArray();
	ev["ok"] = error == 0;
	ev["error"] = error;
	ev["errorName"] = errorName;
	ev["detail"] = detail;
	ev["cooldown"] = timer;
	core->emitEvent("commandResult", ev);

	if (ours)
		zone->getWorld()->noteCommandResult(actionCount, command, requestId, error == 0, error, errorName, detail, timer);
}

/**
 * WeaponRanges, as server/zone/packets/object/WeaponRanges.h writes it
 * after the object controller header: weapon id, ideal range, max range.
 */
void ZonePacketHandler::handleWeaponRanges(Message* pack) {
	uint64 weaponID = pack->parseLong();
	float ideal = pack->parseFloat();
	float maxRange = pack->parseFloat();

	zone->getWorld()->onWeaponRanges(weaponID, ideal, maxRange);
}

void ZonePacketHandler::handleCombatAction(Message* pack) {
	uint32 animationCRC = pack->parseInt();
	uint64 attackerID = pack->parseLong();
	pack->parseLong(); // weapon
	pack->parseByte(); // attacker posture
	pack->parseByte(); // trails
	pack->parseByte(); // client effect

	uint16 defenders = pack->parseShort();
	uint64 defenderID = 0;
	uint8 hit = 0;

	if (defenders > 0) {
		defenderID = pack->parseLong();
		pack->parseByte(); // defender posture
		hit = pack->parseByte();
	}

	zone->getWorld()->onCombatAction(attackerID, defenderID, hit, animationCRC);
}

/**
 * The server sends DataTransform(WithParent) when it moves a creature
 * itself (GroundZoneComponent::teleport, also used to bounce a player back
 * to the last valid position) and to synchronize a player standing still.
 * Layout as server/zone/packets/object/DataTransform(WithParent).h write it.
 */
void ZonePacketHandler::handleDataTransform(uint64 objectID, Message* pack, bool withParent) {
	uint32 counter = pack->parseInt();
	uint64 parentID = withParent ? pack->parseLong() : 0;

	for (int i = 0; i < 4; ++i)
		pack->parseFloat(); // direction x, y, z, w

	float x = pack->parseFloat();
	float z = pack->parseFloat();
	float y = pack->parseFloat();
	float speed = pack->parseFloat();

	zone->getWorld()->onServerTransform(objectID, parentID, x, z, y, counter, speed);
}

void ZonePacketHandler::handleDeltasMessage(Message* pack) {
	uint64 oid = pack->parseLong();
	uint32 nametype = pack->parseInt();
	uint8 type = pack->parseByte();
	pack->parseInt(); // size

	zone->getWorld()->onDelta(oid, nametype, type, pack);
}

void ZonePacketHandler::handleUpdateTransformMessage(Message* pack, bool withParent) {
	uint64 parentID = withParent ? pack->parseLong() : 0;
	uint64 objectID = pack->parseLong();

	// Positions are fixed point: 1/4 m in the world, 1/8 m inside a cell
	float scale = withParent ? 8.f : 4.f;

	float x = pack->parseSignedShort() / scale;
	float z = pack->parseSignedShort() / scale;
	float y = pack->parseSignedShort() / scale;

	uint32 counter = pack->parseInt();
	int speed = pack->parseSignedByte();

	zone->getWorld()->onTransform(objectID, parentID, x, z, y, counter, speed);
}

void ZonePacketHandler::handleUpdatePvpStatusMessage(Message* pack) {
	uint32 pvpStatus = pack->parseInt();
	uint32 faction = pack->parseInt();
	uint64 objectID = pack->parseLong();

	zone->getWorld()->onPvpStatus(objectID, pvpStatus, faction);
}

void ZonePacketHandler::handleUpdateContainmentMessage(Message* pack) {
	uint64 obj = pack->parseLong();
	uint64 par = pack->parseLong();

	int type = pack->parseInt();

	zone->getWorld()->onContainment(obj, par, type);

	SceneObject* object = zone->getObject(obj);
	SceneObject* parent = zone->getObject(par);

	if (object == nullptr)
		return;

	if (par == 0) {
		// remove object from parent
		parent = object->getParent();

		if (parent != nullptr) {
			// No container removal needed
		} else {
			object->setParent(nullptr);
		}

		return;
	} else if (parent == nullptr) {
		return;
	}

	// No container transfer needed
}

void ZonePacketHandler::handleCmdSceneReady(Message* pack) {
	info(true) << __FUNCTION__;

	zone->setSceneReady();
}

void ZonePacketHandler::handleLogoutMessage(Message* pack) {
	// Sent by the server when a /logout countdown completes (LogoutTask) or
	// when the player is kicked. The client is expected to disconnect next.
	info(true) << __FUNCTION__ << ": server says we may log out safely";

	zone->setLogoutReceived();
}

void ZonePacketHandler::handleClientCreateCharacterSuccess(Message* pack) {
	info(true) << __FUNCTION__;

	uint64 newCharacterOID = pack->parseLong();

	info(true) << "Character creation SUCCESS - OID: " << newCharacterOID;

	// Store in vars
	core->setVar("ClientCreateCharacterSuccess/oid", newCharacterOID);

	// Now send SelectCharacter with the new OID
	BaseClient* client = (BaseClient*) pack->getClient();
	info(true) << "Sending SelectCharacter(" << newCharacterOID << ")";

	BaseMessage* selectChar = new SelectCharacter(newCharacterOID);
	client->sendPacket(selectChar);
}

void ZonePacketHandler::handleClientCreateCharacterFailed(Message* pack) {
	info(true) << __FUNCTION__;

	uint32 unicodeLength = pack->parseInt();
	String uiFile;
	pack->parseAscii(uiFile);
	uint32 spacer = pack->parseInt();
	String errorCode;
	pack->parseAscii(errorCode);

	error() << "Character creation FAILED";
	error() << "  Error code: " << errorCode;
	error() << "  UI file: " << uiFile;

	// Store in vars
	core->setVar("ClientCreateCharacterFailed/errorCode", errorCode);
	core->setVar("ClientCreateCharacterFailed/uiFile", uiFile);
}

void ZonePacketHandler::handleErrorMessage(Message* pack) {
	info(true) << __FUNCTION__;

	String errorType, errorMessage;
	pack->parseAscii(errorType);
	pack->parseAscii(errorMessage);

	error() << "Zone ERROR: " << errorType << " - " << errorMessage;

	// Store in vars
	core->setVar("ErrorMessage/type", errorType);
	core->setVar("ErrorMessage/message", errorMessage);
	core->setVar("ErrorMessage/source", "ZonePacketHandler");

	zone->setError(errorMessage, 1);
}

void ZonePacketHandler::handleClientRandomNameResponse(Message* pack) {
	info(true) << __FUNCTION__;

	String templatePath;
	pack->parseAscii(templatePath);

	UnicodeString suggestedName;
	pack->parseUnicode(suggestedName);

	uint32 unused1 = pack->parseInt();
	uint32 unused2 = pack->parseInt();

	String approvalStatus;
	pack->parseAscii(approvalStatus);

	info(true) << "Random name response:";
	info(true) << "  Template: " << templatePath;
	info(true) << "  Suggested name: " << suggestedName.toString();
	info(true) << "  Approval: " << approvalStatus;

	// Store in vars
	core->setVar("ClientRandomNameResponse/name", suggestedName.toString());
	core->setVar("ClientRandomNameResponse/template", templatePath);
	core->setVar("ClientRandomNameResponse/approval", approvalStatus);
}

// SuiCreatePageMessage, as server/zone/objects/player/sui/SuiPageData::toBinaryStream
// writes it. Emits "suiPage" with the page id and every Text property it sets
// (title, prompt and list rows), so a test can read and answer the page.
void ZonePacketHandler::handleSuiCreatePageMessage(Message* pack) {
	uint32 pageId = pack->parseInt();
	String rootPage;
	pack->parseAscii(rootPage);

	int commandCount = pack->parseInt();

	JSONSerializationType ev;
	JSONSerializationType texts = JSONSerializationType::array();
	ev["pageId"] = pageId;
	ev["page"] = rootPage.toCharArray();

	for (int i = 0; i < commandCount && i < 2000; ++i) {
		pack->parseByte(); // command type

		Vector<UnicodeString> wide;
		int wideCount = pack->parseInt();

		for (int j = 0; j < wideCount; ++j) {
			UnicodeString value;
			pack->parseUnicode(value);
			wide.add(value);
		}

		Vector<String> narrow;
		int narrowCount = pack->parseInt();

		for (int j = 0; j < narrowCount; ++j) {
			String value;
			pack->parseAscii(value);
			narrow.add(value);
		}

		// setProperty: narrow = { widget path, property }, wide = { value }
		if (narrow.size() == 2 && wide.size() == 1 && narrow.get(1) == "Text") {
			JSONSerializationType text;
			text["path"] = narrow.get(0).toCharArray();
			text["text"] = wide.get(0).toString().toCharArray();
			texts.push_back(text);
		}
	}

	ev["texts"] = texts;
	core->emitEvent("suiPage", ev);
}

// AttributeListMessage: an object's examine attributes. Emits "attributes".
void ZonePacketHandler::handleAttributeListMessage(Message* pack) {
	uint64 objectId = pack->parseLong();
	int count = pack->parseInt();

	JSONSerializationType ev;
	JSONSerializationType rows = JSONSerializationType::array();
	ev["objectId"] = objectId;

	for (int i = 0; i < count && i < 5000; ++i) {
		String key;
		UnicodeString value;
		pack->parseAscii(key);
		pack->parseUnicode(value);

		JSONSerializationType row;
		row["key"] = key.toCharArray();
		row["value"] = value.toString().toCharArray();
		rows.push_back(row);
	}

	ev["count"] = count;
	ev["rows"] = rows;
	core->emitEvent("attributes", ev);
}

// ClientOpenContainerMessage: the server opened a container window. Emits "containerOpened".
void ZonePacketHandler::handleClientOpenContainerMessage(Message* pack) {
	JSONSerializationType ev;
	ev["objectId"] = pack->parseLong();
	core->emitEvent("containerOpened", ev);
}

// ObjectMenuResponse (controller 0x147): an object's radial menu, as
// server/zone/packets/object/ObjectMenuResponse.h writes it. Emits "menu".
void ZonePacketHandler::handleObjectMenuResponse(Message* pack) {
	JSONSerializationType ev;
	JSONSerializationType items = JSONSerializationType::array();

	ev["objectId"] = pack->parseLong();
	pack->parseLong(); // player

	int count = pack->parseInt();

	for (int i = 0; i < count && i < 255; ++i) {
		JSONSerializationType item;
		item["index"] = pack->parseByte();
		item["parent"] = pack->parseByte();
		item["id"] = pack->parseByte();
		pack->parseByte(); // callback

		UnicodeString text;
		pack->parseUnicode(text);
		item["text"] = text.toString().toCharArray();
		items.push_back(item);
	}

	ev["items"] = items;
	core->emitEvent("menu", ev);
}

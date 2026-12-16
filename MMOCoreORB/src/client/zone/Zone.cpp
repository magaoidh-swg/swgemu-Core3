#include "Zone.h"
#include "ZoneClientThread.h"
#include "ClientCore.h"
#include "client/zone/objects/scene/SceneObject.h"
#include "server/zone/packets/zone/ClientIdMessage.h"
#include "client/zone/managers/objectcontroller/ObjectController.h"
#include "client/zone/managers/object/ObjectManager.h"
#include "client/zone/world/WorldState.h"
#include "server/zone/packets/object/ObjectControllerMessage.h"

Zone::Zone(ClientCore* core, uint32 account, const String& sessionID, const String& galaxyAddress, uint32 galaxyPort) : Thread(), Mutex("Zone"), Logger("Zone") {
	clientCore = core;
	accountID = account;
	this->sessionID = sessionID;
	this->galaxyAddress = galaxyAddress;
	this->galaxyPort = galaxyPort;

	objectManager = new ObjectManager();
	objectManager->setZone(this);

	objectController = new ObjectController(this);

	worldState = new WorldState(core);
	tellSequence = 0;
	mailSequence = 0;

	client = nullptr;
	clientThread = nullptr;

	started = false;
	sceneReady = false;
	logoutReceived = false;
	commandCounter = 0;

	permissionsReceived = false;
	canLogin = false;
	canCreateRegularCharacter = false;
	canCreateJediCharacter = false;
	canSkipTutorial = false;

	lastError = "";
	lastErrorCode = 0;

	setLogLevel(static_cast<Logger::LogLevel>(ClientCore::getLogLevel()));

	info(true) << "Zone connection created to " << galaxyAddress << ":" << galaxyPort;
}

Zone::~Zone() {
	delete objectManager;
	objectManager = nullptr;

	delete worldState;
	worldState = nullptr;

	// Cleanup wait conditions
	for (int i = 0; i < waitConditions.size(); i++) {
		delete waitConditions.elementAt(i).getValue();
	}
	waitConditions.removeAll();
}

void Zone::run() {
	try {
		info(true) << "Zone::run() connecting to " << galaxyAddress << ":" << galaxyPort;

		client = new ZoneClient(galaxyAddress, galaxyPort);
		client->setAccountID(accountID);
		client->setZone(this);
		client->getClient()->setLoggingName("ZoneClient");
		client->getClient()->setLogLevel(static_cast<Logger::LogLevel>(ClientCore::getLogLevel()));
		client->initialize();

		info(true) << "ZoneClient created and initialized";

		clientThread = new ZoneClientThread(client);
		clientThread->start();

		info(true) << "ZoneClientThread started";

		if (client->connect()) {
			info(true) << "Connected to zone server";
		} else {
			error() << "ERROR: Could not connect to zone server";
			setError("Could not connect to zone server", 3);
			return;
		}

		startTime.updateToCurrentTime();

		// Send ClientIdMessage with sessionID
		info(true) << "Sending ClientIdMessage...";
		BaseMessage* acc = new ClientIdMessage(accountID, sessionID);
		client->sendMessage(acc);
		info(true) << "ClientIdMessage sent";

		started = true;

#ifdef WITH_STM
	//TransactionalMemoryManager::commitPureTransaction();
#endif

	} catch (sys::lang::Exception& e) {
		// Do not exit the process here: a long-running session treats a
		// failed connect as a dropped connection and retries.
		error() << "Zone::run() exception: " << e.getMessage();
		setError("Zone::run() exception: " + e.getMessage(), 2);
	}
}

// Bound the correlation maps if the server never answers (commands that are
// not queued, such as chat, get no CommandQueueRemove)
static const size_t MAX_PENDING = 128;

uint32 Zone::sendCommand(const String& command, const UnicodeString& arguments, uint64 targetID, const String& requestId) {
	uint64 creatureID = clientCore != nullptr ? clientCore->selectedCharacterOid : 0;

	if (creatureID == 0 || client == nullptr || !isConnected()) {
		return 0;
	}

	uint32 actionCount;
	{
		Locker locker(this);
		actionCount = ++commandCounter;

		pendingCommands[actionCount] = std::make_pair(command.toLowerCase(), requestId);

		while (pendingCommands.size() > MAX_PENDING)
			pendingCommands.erase(pendingCommands.begin());
	}

	uint32 commandCRC = command.toLowerCase().hashCode();

	// Client -> server ObjControllerMessage, type 0x116 (CommandQueueEnqueue).
	// The server's parser reads: size(int, the trailing 0 written by the
	// header), actionCount, actionCRC, targetID, unicode arguments.
	BaseMessage* msg = new ObjectControllerMessage(creatureID, 0x23, 0x116);
	msg->insertInt(actionCount);
	msg->insertInt(commandCRC);
	msg->insertLong(targetID);
	msg->insertUnicode(arguments);

	info(true) << "Sending command '" << command << "' (crc 0x" << hex << commandCRC << ", actionCount " << dec << actionCount << ")";

	client->sendMessage(msg);

	return actionCount;
}

bool Zone::takePendingCommand(uint32 actionCount, String& command, String& requestId) {
	Locker locker(this);

	auto it = pendingCommands.find(actionCount);

	if (it == pendingCommands.end())
		return false;

	command = it->second.first;
	requestId = it->second.second;
	pendingCommands.erase(it);

	return true;
}

bool Zone::sendTargetUpdate(uint64 targetID) {
	uint64 creatureID = clientCore != nullptr ? clientCore->selectedCharacterOid : 0;

	if (creatureID == 0 || client == nullptr || !isConnected()) {
		return false;
	}

	// The server's TargetUpdateCallback reads size (the header's trailing 0) and the target id
	BaseMessage* msg = new ObjectControllerMessage(creatureID, 0x23, 0x126);
	msg->insertLong(targetID);

	client->sendMessage(msg);

	if (worldState != nullptr)
		worldState->setSelfTarget(targetID);

	return true;
}

uint32 Zone::sendTell(const String& recipient, const UnicodeString& message, const String& requestId) {
	if (client == nullptr || !isConnected()) {
		return 0;
	}

	uint32 sequence;
	{
		Locker locker(this);
		sequence = ++tellSequence;

		pendingTells[sequence] = std::make_pair(recipient, requestId);

		while (pendingTells.size() > MAX_PENDING)
			pendingTells.erase(pendingTells.begin());
	}

	// ChatInstantMessageToCharacter, as server/zone/packets/chat/ChatInstantMessageToCharacter.h parses it
	BaseMessage* msg = new BaseMessage();
	msg->insertShort(0x05);
	msg->insertInt(0x84BB21F7);
	msg->insertAscii("SWG");
	msg->insertAscii(""); // galaxy, not checked by the server
	msg->insertAscii(recipient);
	msg->insertUnicode(message);
	msg->insertInt(0);
	msg->insertInt(sequence);

	client->sendMessage(msg);

	return sequence;
}

bool Zone::sendTicket(const UnicodeString& body) {
	if (client == nullptr || !isConnected()) {
		return false;
	}

	// CreateTicketMessage, as server/zone/packets/ui/CreateTicketMessageCallback.h parses it.
	// The server takes the name from the session, not from this field.
	BaseMessage* msg = new BaseMessage();
	msg->insertShort(0x05);
	msg->insertInt(0x40E64DAC);
	msg->insertAscii("");
	msg->insertInt(0); // category
	msg->insertInt(0); // subcategory
	msg->insertUnicode(body);

	client->sendMessage(msg);

	return true;
}

bool Zone::sendMail(const String& recipient, const UnicodeString& subject, const UnicodeString& body) {
	if (client == nullptr || !isConnected()) {
		return false;
	}

	// ChatPersistentMessageToServer, as server/zone/packets/chat/ChatPersistentMessageToServerCallback.h parses it.
	BaseMessage* msg = new BaseMessage();
	msg->insertShort(0x07);
	msg->insertInt(0x25A29FA6);
	msg->insertUnicode(body);
	msg->insertInt(0); // no attachments
	msg->insertInt(++mailSequence);
	msg->insertUnicode(subject);
	msg->insertInt(0); // spacer
	msg->insertAscii(recipient);

	client->sendMessage(msg);

	return true;
}

bool Zone::sendSuiReply(uint32 pageId, int eventIndex, const Vector<UnicodeString>& args) {
	if (client == nullptr || !isConnected()) {
		return false;
	}

	// SuiEventNotification, as server/zone/packets/ui/SuiEventNotificationCallback.h parses it.
	BaseMessage* msg = new BaseMessage();
	msg->insertShort(0x05);
	msg->insertInt(0x092D3564);
	msg->insertInt(pageId);
	msg->insertInt(eventIndex);
	msg->insertInt(args.size());
	msg->insertInt(args.size());

	for (int i = 0; i < args.size(); ++i) {
		UnicodeString arg = args.get(i);
		msg->insertUnicode(arg);
	}

	client->sendMessage(msg);

	return true;
}

bool Zone::takePendingTell(uint32 sequence, String& recipient, String& requestId) {
	Locker locker(this);

	auto it = pendingTells.find(sequence);

	if (it == pendingTells.end())
		return false;

	recipient = it->second.first;
	requestId = it->second.second;
	pendingTells.erase(it);

	return true;
}

bool Zone::sendDataTransform(uint32 timeStamp, uint32 moveCount, uint64 cellID, float x, float z, float y, float heading, float speed) {
	uint64 creatureID = clientCore != nullptr ? clientCore->selectedCharacterOid : 0;

	if (creatureID == 0 || client == nullptr || !isConnected()) {
		return false;
	}

	// Written by hand rather than with ObjectControllerMessage: the int that
	// follows the object id is the transform's timestamp, not a 0. Priority
	// 0x21 makes the server broadcast it as a light update, as it does for the
	// real client; both arrive as UpdateTransform(WithParent)Message.
	BaseMessage* msg = new BaseMessage();
	msg->insertShort(0x05);
	msg->insertInt(0x80CE5E46); // ObjControllerMessage
	msg->insertInt(0x21);
	msg->insertInt(cellID != 0 ? 0xF1 : 0x71);
	msg->insertLong(creatureID);
	msg->insertInt(timeStamp);
	msg->insertInt(moveCount);

	if (cellID != 0)
		msg->insertLong(cellID);

	// Rotation about the vertical axis (Quaternion::setHeadingDirection): x, y, z, w
	msg->insertFloat(0.f);
	msg->insertFloat(Math::sin(heading / 2.f));
	msg->insertFloat(0.f);
	msg->insertFloat(Math::cos(heading / 2.f));

	msg->insertFloat(x);
	msg->insertFloat(z);
	msg->insertFloat(y);
	msg->insertFloat(speed);

	client->sendMessage(msg);

	return true;
}

bool Zone::sendTeleportAck(uint32 moveCount) {
	uint64 creatureID = clientCore != nullptr ? clientCore->selectedCharacterOid : 0;

	if (creatureID == 0 || client == nullptr || !isConnected()) {
		return false;
	}

	// TeleportAckCallback reads one int (the header's) and clears the
	// teleporting flag; the counter follows for good measure.
	BaseMessage* msg = new ObjectControllerMessage(creatureID, 0x23, 0x13F);
	msg->insertInt(moveCount);

	client->sendMessage(msg);

	return true;
}

bool Zone::sendObjectMenuSelect(uint64 objectID, uint8 radialID) {
	if (objectID == 0 || client == nullptr || !isConnected())
		return false;

	// ObjectMenuSelectCallback reads a long and a byte after the opcode.
	BaseMessage* msg = new BaseMessage();
	msg->insertShort(0x05);
	msg->insertInt(0x7CA18726);
	msg->insertLong(objectID);
	msg->insertByte(radialID);

	client->sendMessage(msg);
	return true;
}

bool Zone::sendObjectMenuRequest(uint64 objectID) {
	uint64 creatureID = clientCore != nullptr ? clientCore->selectedCharacterOid : 0;

	if (objectID == 0 || creatureID == 0 || client == nullptr || !isConnected())
		return false;

	// ObjectMenuRequestCallback reads: size (the header's trailing int), the
	// object, the player, the client's own items (none) and a counter.
	BaseMessage* msg = new ObjectControllerMessage(creatureID, 0x23, 0x146);
	msg->insertLong(objectID);
	msg->insertLong(creatureID);
	msg->insertInt(0);
	msg->insertByte(1);

	client->sendMessage(msg);
	return true;
}

SceneObject* Zone::getObject(uint64 objid) {
	if (objectManager == nullptr)
		return nullptr;

	return objectManager->getObject(objid);
}

JSONSerializationType Zone::collectStats() {
	JSONSerializationType stats;
	stats["elapsedMs"] = startTime.miliDifference();
	stats["packetCount"] = client != nullptr ? client->getPacketCount() : 0;
	stats["sceneReady"] = sceneReady;

	// Add unknown opcodes if any
	if (client != nullptr) {
		auto& unknownOps = client->getZonePacketHandler()->getUnknownOpcodes();
		if (unknownOps.size() > 0) {
			JSONSerializationType unknownStats;
			for (int i = 0; i < unknownOps.size(); i++) {
				StringBuffer key;
				key << "0x" << hex << uppercase << unknownOps.elementAt(i).getKey();
				unknownStats[key.toString().toCharArray()] = unknownOps.elementAt(i).getValue();
			}
			stats["unknownOpcodes"] = unknownStats;
		}
	}

	return stats;
}

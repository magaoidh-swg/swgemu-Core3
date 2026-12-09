#include "Zone.h"
#include "ZoneClientThread.h"
#include "ClientCore.h"
#include "client/zone/objects/scene/SceneObject.h"
#include "server/zone/packets/zone/ClientIdMessage.h"
#include "client/zone/managers/objectcontroller/ObjectController.h"
#include "client/zone/managers/object/ObjectManager.h"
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

bool Zone::sendCommand(const String& command, const UnicodeString& arguments, uint64 targetID) {
	uint64 creatureID = clientCore != nullptr ? clientCore->selectedCharacterOid : 0;

	if (creatureID == 0 || client == nullptr || !isConnected()) {
		return false;
	}

	uint32 actionCount;
	{
		Locker locker(this);
		actionCount = ++commandCounter;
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

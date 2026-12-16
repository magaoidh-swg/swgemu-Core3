/*
 				Copyright <SWGEmu>
		See file COPYING for copying conditions. */

#ifndef ZONE_H_
#define ZONE_H_

#include <map>

#include "ZoneClient.h"
#include "client/zone/ZoneClientThread.h"
#include "engine/util/JSONSerializationType.h"

class ObjectController;
class ObjectManager;
class SceneObject;
class WorldState;

class Zone : public Thread, public Mutex, public Logger {
	uint32 accountID;
	String sessionID;
	String galaxyAddress;
	uint32 galaxyPort;

	Reference<ZoneClient*> client;
	ZoneClientThread* clientThread;

	class ClientCore* clientCore;  // Reference to core context for vars storage
	ObjectController* objectController;

	Condition sceneReadyCondition;

	ObjectManager* objectManager;
	WorldState* worldState;

	// Sent commands and tells awaiting a server answer, for correlating
	// CommandQueueRemove / ChatOnSendInstantMessage with what we sent:
	// actionCount (or tell sequence) -> {name, requestId}
	std::map<uint32, std::pair<String, String>> pendingCommands;
	std::map<uint32, std::pair<String, String>> pendingTells;
	uint32 tellSequence;
	uint32 mailSequence;

	Time startTime;
	bool started;
	bool sceneReady;
	bool logoutReceived;	// server sent LogoutMessage (safe /logout completed)
	uint32 commandCounter;	// actionCount sequence for CommandQueueEnqueue

	// Client permissions from server
	volatile bool permissionsReceived;
	bool canLogin;
	bool canCreateRegularCharacter;
	bool canCreateJediCharacter;
	bool canSkipTutorial;

	String lastError;
	uint16 lastErrorCode;

	// Generic async response handling
	VectorMap<uint32, Condition*> waitConditions;

public:
	Zone(class ClientCore* core, uint32 account, const String& sessionID, const String& galaxyAddress, uint32 galaxyPort);
	~Zone();

	void run();

	void disconnect() {
		if (client != nullptr) {
			client->disconnect();
			clientThread = nullptr;
		}
	}

	void setSceneStarted() {
		info(true) << __FUNCTION__ << " in " << startTime.miliDifference() << "ms";
	}

	void setSceneReady() {
		Locker locker(this);

		info(true) << __FUNCTION__ << " in " << startTime.miliDifference() << "ms";
		sceneReady = true;

		sceneReadyCondition.signal(this);
	}

	bool waitForSceneReady(int timeoutMs) {
		Locker locker(this);

		if (sceneReady) {
			return true;
		}

		Time timeout;
		timeout.addMiliTime(timeoutMs);
		bool success = (sceneReadyCondition.timedWait(this, &timeout) == 0);

		return success && sceneReady;
	}

	// ===== Generic Wait/Signal Mechanism =====

	/**
	 * Wait for a specific packet response (generic)
	 *
	 * @param opcode Packet opcode to wait for (use STRING_HASHCODE)
	 * @param timeoutMs Timeout in milliseconds
	 * @return true if signal received, false if timeout
	 */
	bool waitFor(uint32 opcode, int timeoutMs) {
		Locker locker(this);

		if (!waitConditions.contains(opcode)) {
			waitConditions.put(opcode, new Condition());
		}

		Condition* cond = waitConditions.get(opcode);

		Time timeout;
		timeout.addMiliTime(timeoutMs);
		return (cond->timedWait(this, &timeout) == 0);
	}

	/**
	 * Signal that a specific packet was received
	 *
	 * @param opcode Packet opcode (use STRING_HASHCODE)
	 */
	void signal(uint32 opcode) {
		Locker locker(this);

		if (waitConditions.contains(opcode)) {
			waitConditions.get(opcode)->signal(this);
		}
	}

	/**
	 * Wait for ANY of multiple possible packet responses
	 *
	 * @param opcodes Array of packet opcodes to wait for
	 * @param count Number of opcodes in array
	 * @param timeoutMs Timeout in milliseconds
	 * @return true if any signal received, false if timeout
	 *
	 * Use for scenarios where multiple responses are possible (success/failed/error).
	 * After wait returns true, check ClientCore::vars to determine which response arrived.
	 */
	bool waitForAny(uint32 opcodes[], int count, int timeoutMs) {
		Locker locker(this);

		// Create ONE shared condition for all opcodes
		Condition* sharedCond = new Condition();

		// Register under all opcodes
		for (int i = 0; i < count; i++) {
			waitConditions.put(opcodes[i], sharedCond);
		}

		// Wait (releases lock during wait, re-acquires on return)
		Time timeout;
		timeout.addMiliTime(timeoutMs);
		bool success = (sharedCond->timedWait(this, &timeout) == 0);

		// Cleanup: Remove all opcodes and free condition
		for (int i = 0; i < count; i++) {
			waitConditions.drop(opcodes[i]);
		}
		delete sharedCond;

		return success;
	}

	SceneObject* getObject(uint64 objid);

	inline const String& getGalaxyAddress() {
		return galaxyAddress;
	}

	inline uint32 getGalaxyPort() {
		return galaxyPort;
	}

	inline ZoneClient* getZoneClient() {
		return client;
	}

	inline ClientCore* getClientCore() {
		return clientCore;
	}

	inline ObjectManager* getObjectManager() {
		return objectManager;
	}

	inline ObjectController* getObjectController() {
		return objectController;
	}

	inline WorldState* getWorld() {
		return worldState;
	}

	bool isStarted() {
		return started;
	}

	bool isSceneReady() {
		return sceneReady;
	}

	void setLogoutReceived() {
		Locker locker(this);
		logoutReceived = true;
	}

	bool isLogoutReceived() {
		Locker locker(this);
		return logoutReceived;
	}

	/**
	 * Queue a command for our creature, as the real client does for slash
	 * commands (ObjControllerMessage 0x116 CommandQueueEnqueue).
	 *
	 * @param command lower-case command name from the command table, e.g. "sitserver"
	 * @param arguments command arguments (may be empty)
	 * @param targetID target object id (0 for none)
	 * @param requestId caller's id, echoed in the commandResult event
	 * @return the actionCount the server will answer with, 0 if there is no
	 *         character or no connection
	 */
	uint32 sendCommand(const String& command, const UnicodeString& arguments = UnicodeString(""), uint64 targetID = 0, const String& requestId = "");

	/**
	 * Take the answer for a queued command (ObjControllerMessage 0x117
	 * CommandQueueRemove). Returns false if we did not send it.
	 */
	bool takePendingCommand(uint32 actionCount, String& command, String& requestId);

	/**
	 * Change our look-at target (ObjControllerMessage 0x126), as the real
	 * client does when you click something.
	 */
	bool sendTargetUpdate(uint64 targetID);

	/**
	 * Send a tell (ChatInstantMessageToCharacter).
	 * @return the sequence number ChatOnSendInstantMessage answers with, 0 if not sent
	 */
	uint32 sendTell(const String& recipient, const UnicodeString& message, const String& requestId = "");

	bool takePendingTell(uint32 sequence, String& recipient, String& requestId);

	/**
	 * File a help ticket (CreateTicketMessage), as the client's Holocron does.
	 * @return false when not connected
	 */
	bool sendTicket(const UnicodeString& body);

	/**
	 * Send a mail (ChatPersistentMessageToServer), as the client's mail window does.
	 * @return false when not connected
	 */
	bool sendMail(const String& recipient, const UnicodeString& subject, const UnicodeString& body);

	/**
	 * Answer a SUI page (SuiEventNotification): eventIndex 0 is OK, 1 is Cancel;
	 * args are the subscribed values, e.g. a list box's selected row.
	 */
	bool sendSuiReply(uint32 pageId, int eventIndex, const Vector<UnicodeString>& args);

	/**
	 * Move our creature: ObjControllerMessage 0x71 DataTransform (outdoors,
	 * cellID 0) or 0xF1 DataTransformWithParent (inside a cell), as
	 * server/zone/packets/object/transform/Transform.h parses them.
	 *
	 * @param timeStamp client clock in ms; the server wants it rising, at
	 *        least 200ms apart between moves (Transform::MIN_DELTA)
	 * @param moveCount increases with every update; observers see it as the
	 *        movement counter of our UpdateTransform messages
	 * @param heading radians, 0 = +y (north), clockwise towards +x
	 * @param speed metres per second we are moving at, 0 when standing
	 */
	bool sendDataTransform(uint32 timeStamp, uint32 moveCount, uint64 cellID, float x, float z, float y, float heading, float speed);

	/**
	 * Acknowledge a teleport (ObjControllerMessage 0x13F). After moving us
	 * (including a bounce-back) the server ignores our transforms until it
	 * gets this.
	 */
	bool sendTeleportAck(uint32 moveCount);

	/**
	 * Radial selection (opcode 0x7CA18726). Vehicle generate is 60 and
	 * store is 61 (RadialOptions::VEHICLE_GENERATE / VEHICLE_STORE; the
	 * comment on PET_STORE in that header is one high).
	 */
	bool sendObjectMenuSelect(uint64 objectID, uint8 radialID);

	// Ask for an object's radial menu (ObjectMenuRequest); the reply is a "menu" event.
	bool sendObjectMenuRequest(uint64 objectID);

	/**
	 * Milliseconds since the last datagram from the zone server, or 0 if
	 * the client is not created yet.
	 */
	uint64 getMillisSinceLastReceive() {
		return client != nullptr ? client->getMillisSinceLastReceive() : 0;
	}

	bool hasPermissions() const {
		return permissionsReceived;
	}

	void setPermissions(bool login, bool createRegular, bool createJedi, bool skipTutorial) {
		permissionsReceived = true;
		canLogin = login;
		canCreateRegularCharacter = createRegular;
		canCreateJediCharacter = createJedi;
		canSkipTutorial = skipTutorial;
	}

	bool getCanLogin() const {
		return canLogin;
	}

	bool getCanCreateCharacter() const {
		return canCreateRegularCharacter;
	}

	bool getCanCreateJedi() const {
		return canCreateJediCharacter;
	}

	bool getCanSkipTutorial() const {
		return canSkipTutorial;
	}

	bool isConnected() const {
		return client != nullptr && client->getClient() != nullptr && client->getClient()->isAvailable();
	}

	const String& getLastError() const {
		return lastError;
	}

	uint16 getLastErrorCode() const {
		return lastErrorCode;
	}

	void setError(const String& msg, uint16 code) {
		lastError = msg;
		lastErrorCode = code;
	}

	void clearError() {
		lastError = "";
		lastErrorCode = 0;
	}

	JSONSerializationType collectStats();
};

#endif /* ZONE_H_ */

/*
				Copyright <SWGEmu>
		See file COPYING for copying conditions.*/

#ifndef ZONEPACKETHANDLER_H_
#define ZONEPACKETHANDLER_H_

#include "engine/log/Logger.h"
#include "engine/util/JSONSerializationType.h"

class Zone;

class ZonePacketHandler : public Mutex, public Logger {
	Zone* zone;
	class ClientCore* core;
	VectorMap<uint32, uint32> unknownOpcodes;  // opcode -> count

public:
	ZonePacketHandler(const String& s, Zone* z, class ClientCore* clientCore);

	~ZonePacketHandler() {
	}

	void handleMessage(Message* pack);
	void handleSceneObjectCreateMessage(Message* pack);
	void handleCmdStartScene(Message* pack);
	void handleBaselineMessage(Message* pack);
	void handleChatInstantMessageToClient(Message* pack);
	void handleChatSystemMessage(Message* pack);
	void handleChatOnSendInstantMessage(Message* pack);
	void handleChatRoomMessage(Message* pack);
	void handleObjectControllerMessage(Message* pack);
	void handleSpatialChat(Message* pack);
	void handleCommandQueueRemove(Message* pack);
	void handleCombatAction(Message* pack);
	void handleWeaponRanges(Message* pack);
	void handleConversation(uint32 type, Message* pack);
	void handleDataTransform(uint64 objectID, Message* pack, bool withParent);
	void handleDeltasMessage(Message* pack);
	void handleUpdateTransformMessage(Message* pack, bool withParent);
	void handleUpdatePvpStatusMessage(Message* pack);
	void handleUpdateContainmentMessage(Message* pack);
	void handleClientPermissionsMessage(Message* pack);
	void handleCmdSceneReady(Message* pack);
	void handleLogoutMessage(Message* pack);
	void handleClientCreateCharacterSuccess(Message* pack);
	void handleClientCreateCharacterFailed(Message* pack);
	void handleClientRandomNameResponse(Message* pack);
	void handleErrorMessage(Message* pack);
	void handleSuiCreatePageMessage(Message* pack);
	void handleObjectMenuResponse(Message* pack);
	void handleAttributeListMessage(Message* pack);
	void handleClientOpenContainerMessage(Message* pack);

	const VectorMap<uint32, uint32>& getUnknownOpcodes() const {
		return unknownOpcodes;
	}

private:
	void parseProsePackage(Message* pack, JSONSerializationType& ev);
};

#endif /* ZONEPACKETHANDLER_H_ */

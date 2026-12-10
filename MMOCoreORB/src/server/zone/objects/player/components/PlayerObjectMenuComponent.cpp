/*
 				Copyright <SWGEmu>
		See file COPYING for copying conditions. */

#include "PlayerObjectMenuComponent.h"
#include "server/zone/packets/object/ObjectMenuResponse.h"
#include "server/zone/objects/creature/CreatureObject.h"
#include "server/zone/objects/player/PlayerObject.h"
#include "server/zone/objects/group/GroupObject.h"
#include "server/zone/managers/player/PlayerManager.h"
#include "server/zone/managers/director/DirectorManager.h"

namespace {
	// Screenplays may define a global table CompanionPlayerMenu to add entries to
	// the radial of a player character. Nothing happens when it is not defined.
	const char* const COMPANION_MENU = "CompanionPlayerMenu";

	bool hasCompanionMenu(lua_State* L) {
		lua_getglobal(L, COMPANION_MENU);
		bool found = lua_istable(L, -1);
		lua_pop(L, 1);
		return found;
	}
}

void PlayerObjectMenuComponent::fillObjectMenuResponse(SceneObject* sceneObject, ObjectMenuResponse* menuResponse, CreatureObject* player) const {
	if (!sceneObject->isCreatureObject())
		return;

	CreatureObject* creature = cast<CreatureObject*>(sceneObject);
	GroupObject* group = creature->getGroup();
	PlayerObject* ghost = player->getPlayerObject();
	PlayerObject* targetGhost = creature->getPlayerObject();

	if (group != nullptr) {
		if (group->hasMember(player))
			menuResponse->addRadialMenuItem(51, 3, "@sui:teach");
	}

	if (creature->isPlayingMusic()) {
		if (!player->isListening())
			menuResponse->addRadialMenuItem(113, 3, "@radial_performance:listen");
		else
			menuResponse->addRadialMenuItem(115, 3, "@radial_performance:listen_stop");
	} else if (creature->isDancing()) {
		if (!player->isWatching())
			menuResponse->addRadialMenuItem(114, 3, "@radial_performance:watch");
		else
			menuResponse->addRadialMenuItem(116, 3, "@radial_performance:watch_stop");
	}

	// Allow admins to grant divorce to married players
	if (targetGhost != nullptr && targetGhost->isMarried() && ghost != nullptr && ghost->isPrivileged()) {
		menuResponse->addRadialMenuItem(117, 3, "@unity:mnu_divorce"); // "Divorce"
	}

	if (creature != player && creature->isPlayerCreature()) {
		Lua* lua = DirectorManager::instance()->getLuaInstance();

		if (lua != nullptr && hasCompanionMenu(lua->getLuaState())) {
			LuaFunction fillMenu(lua->getLuaState(), COMPANION_MENU, "fillObjectMenuResponse", 0);
			fillMenu << sceneObject;
			fillMenu << menuResponse;
			fillMenu << player;

			fillMenu.callFunction();
		}
	}
}

int PlayerObjectMenuComponent::handleObjectMenuSelect(SceneObject* sceneObject, CreatureObject* player, byte selectedID) const {
	ManagedReference<CreatureObject*> ownerPlayer = dynamic_cast<CreatureObject*> (sceneObject);
	PlayerObject* ghost = player->getPlayerObject();

	switch (selectedID) {
	case 113:
		player->executeObjectControllerAction(0x5855BB1B, sceneObject->getObjectID(), ""); // listen
		break;
	case 115:
		player->executeObjectControllerAction(0xC2E4D4D0, sceneObject->getObjectID(), ""); // stoplistening
		break;
	case 114:
		player->executeObjectControllerAction(0xEC93CA43, sceneObject->getObjectID(), ""); // watch
		break;
	case 116:
		player->executeObjectControllerAction(0x6651AD9A, sceneObject->getObjectID(), ""); // stopwatching
		break;
	case 51:
		player->executeObjectControllerAction(0x5041F83A, sceneObject->getObjectID(), ""); // teach
		break;
	case 117:
		if (ghost != nullptr && ghost->isPrivileged()) {
			PlayerManager* playerManager = player->getZoneServer()->getPlayerManager();

			Core::getTaskManager()->executeTask([=] () {
				Locker locker(ownerPlayer);

				playerManager->grantDivorce(ownerPlayer);
			}, "GrantDivorceLambda");
		}
		break;
	default:
		// SERVER_MENU1 to SERVER_MENU10 belong to the companion screenplay.
		if (selectedID >= 68 && selectedID <= 77 && sceneObject != player && sceneObject->isPlayerCreature()) {
			Lua* lua = DirectorManager::instance()->getLuaInstance();

			if (lua != nullptr && hasCompanionMenu(lua->getLuaState())) {
				LuaFunction selectMenu(lua->getLuaState(), COMPANION_MENU, "handleObjectMenuSelect", 1);
				selectMenu << sceneObject;
				selectMenu << player;
				selectMenu << selectedID;

				selectMenu.callFunction();
				lua_pop(lua->getLuaState(), 1);
			}
		}
		break;
	}

	return 0;
}

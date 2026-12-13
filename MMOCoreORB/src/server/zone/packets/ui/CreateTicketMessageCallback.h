/*
 * CreateTicketMessageCallback.h
 *
 *  Created on: Nov 22, 2010
 *      Author: crush
 */

#ifndef CREATETICKETMESSAGECALLBACK_H_
#define CREATETICKETMESSAGECALLBACK_H_

#include "server/chat/AgentChat.h"
#include "server/zone/packets/MessageCallback.h"
#include "server/zone/managers/holocron/HolocronManager.h"
#include "server/db/MantisDatabase.h"
#include "server/zone/objects/creature/CreatureObject.h"

class CreateTicketMessageCallback : public MessageCallback {
	String playerName;
	uint32 categoryId;
	uint32 subCategoryId;

	UnicodeString ticketBody;

public:
	CreateTicketMessageCallback(ZoneClientSession* client, ZoneProcessServer* server) : MessageCallback(client, server), categoryId(0), subCategoryId(0) {
	}

	void parse(Message* message) {
		if (!ConfigManager::instance()->getBool("Core3.AccountManager.HolocronTicketsEnabled", false)) {
			return;
		}

		message->parseAscii(playerName);
		categoryId = message->parseInt();
		subCategoryId = message->parseInt();

		message->parseUnicode(ticketBody);
	}

	void run() {
		if (!ConfigManager::instance()->getBool("Core3.AccountManager.HolocronTicketsEnabled", false)) {
			return;
		}

		// submitTicket writes to the Mantis database and dereferences it without a
		// check: with no MantisHost there is none, and a ticket crashed the server.
		if (MantisDatabase::instance() != nullptr) {
			HolocronManager* holocronManager = server->getHolocronManager();
			holocronManager->submitTicket(client, ticketBody);
		}

		// The game master sees help tickets too (openclaw-swg #24). The name in
		// the packet is the client's word; use the session's character.
		ManagedReference<CreatureObject*> player = client->getPlayer();
		String fromName = player != nullptr ? player->getFirstName() : playerName;
		String ticketText = ticketBody.toString();

		if (ticketText.length() > 400)
			ticketText = ticketText.subString(0, 400);

		AgentChat::instance()->postEvent("event ticket: " + fromName + " filed a help ticket: " + ticketText);
	}
};

#endif /* CREATETICKETMESSAGECALLBACK_H_ */

/*
				Copyright <SWGEmu>
		See file COPYING for copying conditions.
*/

#include "AgentChat.h"

#include "conf/ConfigManager.h"
#include "server/ServerCore.h"
#include "server/chat/ChatManager.h"
#include "server/zone/ZoneServer.h"
#include "server/zone/objects/creature/CreatureObject.h"
#include "server/zone/objects/player/PlayerObject.h"
#include "server/zone/packets/chat/ChatInstantMessageToClient.h"

#include <ctime>

AgentChat::AgentChat() : Logger("AgentChat") {
}

String AgentChat::getName() {
	// getString returns a reference into the config; copy it.
	String name = ConfigManager::instance()->getString("Core3.AgentChat.Name", "");
	return name.trim();
}

bool AgentChat::isAgentName(const String& firstName) {
	String name = getName();

	if (name.isEmpty() || firstName.isEmpty())
		return false;

	return name.toLowerCase() == firstName.trim().toLowerCase();
}

bool AgentChat::isConnectedLocked() {
	if (waiters > 0)
		return true;

	if (!polled)
		return false;

	int connectedSeconds = ConfigManager::instance()->getInt("Core3.AgentChat.ConnectedSeconds", 60);
	auto since = std::chrono::steady_clock::now() - lastPoll;

	return since < std::chrono::seconds(connectedSeconds);
}

AgentChat::TellResult AgentChat::receiveTell(CreatureObject* sender, const UnicodeString& text) {
	if (sender == nullptr || getName().isEmpty())
		return DISABLED;

	auto ghost = sender->getPlayerObject();

	if (ghost == nullptr)
		return NOT_ALLOWED;

	uint32 minAdminLevel = (uint32)ConfigManager::instance()->getInt("Core3.AgentChat.MinAdminLevel", 1);
	uint32 adminLevel = ghost->getAdminLevel();

	// 0 is a player; a minimum of 0 would let everyone in.
	if (adminLevel == 0 || adminLevel < minAdminLevel)
		return NOT_ALLOWED;

	if (text.length() > server::chat::ChatManager::IM_MAXSIZE)
		return TOO_LONG;

	AgentChatMessage message;
	message.from = sender->getFirstName();
	message.oid = sender->getObjectID();
	message.accountId = ghost->getAccountID();
	message.adminLevel = adminLevel;
	message.text = text.toString();
	message.time = (uint32)::time(nullptr);

	{
		std::lock_guard<std::mutex> lock(mutex);

		if (!isConnectedLocked())
			return NOT_CONNECTED;

		message.id = nextId++;
		queue.push_back(message);

		while (queue.size() > MAX_QUEUE)
			queue.pop_front();
	}

	arrived.notify_all();

	info(true) << "tell " << message.id << " from " << message.from << " (admin " << adminLevel << ")";

	return QUEUED;
}

bool AgentChat::readInbox(uint64 after, int waitSeconds, std::vector<AgentChatMessage>& out, uint64& lastId) {
	if (waitSeconds < 0)
		waitSeconds = 0;

	if (waitSeconds > MAX_WAIT_SECONDS)
		waitSeconds = MAX_WAIT_SECONDS;

	std::unique_lock<std::mutex> lock(mutex);

	polled = true;
	lastPoll = std::chrono::steady_clock::now();

	while (!queue.empty() && queue.front().id <= after)
		queue.pop_front();

	if (queue.empty() && waitSeconds > 0) {
		if (waiters >= MAX_WAITERS)
			return false;

		waiters++;

		arrived.wait_for(lock, std::chrono::seconds(waitSeconds), [this] { return !queue.empty(); });

		waiters--;

		// The wait counts as a poll until it ends.
		lastPoll = std::chrono::steady_clock::now();
	}

	for (const auto& message : queue) {
		if (message.id > after)
			out.push_back(message);
	}

	lastId = nextId - 1;

	return true;
}

Vector<String> AgentChat::split(const String& text, int partChars, int maxParts) {
	Vector<String> parts;

	// Lines first, so a reply laid out on several lines keeps its breaks.
	Vector<String> lines;
	String rest = text.replaceAll("\r", "");

	while (!rest.isEmpty()) {
		int newline = rest.indexOf('\n');

		if (newline < 0) {
			lines.add(rest);
			break;
		}

		lines.add(rest.subString(0, newline));
		rest = rest.subString(newline + 1);
	}

	for (int i = 0; i < lines.size(); i++) {
		String line = lines.get(i).trim();

		while (!line.isEmpty()) {
			if (parts.size() >= maxParts)
				return parts;

			if (line.length() <= partChars) {
				parts.add(line);
				break;
			}

			// The last space at or before partChars. (engine3's lastIndexOf with
			// a start index searches forward from it, so scan by hand.)
			int cut = partChars;

			while (cut > 0 && line.charAt(cut) != ' ')
				cut--;

			if (cut <= 0)
				cut = partChars;

			parts.add(line.subString(0, cut).trim());
			line = line.subString(cut).trim();
		}
	}

	return parts;
}

int AgentChat::reply(const String& to, const String& body) {
	String name = getName();

	if (name.isEmpty())
		return REPLY_DISABLED;

	if (body.length() > MAX_REPLY_CHARS)
		return REPLY_TOO_LONG;

	Vector<String> parts = split(body, REPLY_PART_CHARS, MAX_REPLY_PARTS);

	if (parts.size() == 0)
		return REPLY_EMPTY;

	auto zoneServer = ServerCore::getZoneServer();

	if (zoneServer == nullptr)
		return REPLY_OFFLINE;

	auto chatManager = zoneServer->getChatManager();

	if (chatManager == nullptr)
		return REPLY_OFFLINE;

	Reference<CreatureObject*> player = chatManager->getPlayer(to);

	if (player == nullptr || !player->isOnline())
		return REPLY_OFFLINE;

	String galaxy = zoneServer->getGalaxyName();

	Locker lock(player);

	for (int i = 0; i < parts.size(); i++)
		player->sendMessage(new ChatInstantMessageToClient("SWG", galaxy, name, UnicodeString(parts.get(i))));

	return parts.size();
}

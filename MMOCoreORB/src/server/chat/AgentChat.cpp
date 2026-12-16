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

#include <codecvt>
#include <ctime>
#include <locale>
#include <stdexcept>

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

	AgentChatMessage message;
	try {
		message.text = text.toString();
	} catch (const std::range_error&) {
		// An unpaired surrogate; the client does not send one.
		return TOO_LONG;
	}

	return queueFromStaff(sender, message, text.length() > server::chat::ChatManager::IM_MAXSIZE);
}

AgentChat::TellResult AgentChat::receiveMail(CreatureObject* sender, const UnicodeString& subject, const UnicodeString& body) {
	if (sender == nullptr || getName().isEmpty())
		return DISABLED;

	AgentChatMessage message;
	message.kind = "mail";

	try {
		String subjectText = subject.toString().trim();

		if (subjectText.length() > MAX_MAIL_SUBJECT_CHARS)
			subjectText = subjectText.subString(0, MAX_MAIL_SUBJECT_CHARS);

		message.subject = subjectText;
		message.text = "mail from " + sender->getFirstName() + ": " + subjectText + "\n" + body.toString();
	} catch (const std::range_error&) {
		// An unpaired surrogate; the client does not send one.
		return TOO_LONG;
	}

	return queueFromStaff(sender, message, body.length() > server::chat::ChatManager::PM_MAXSIZE);
}

AgentChat::TellResult AgentChat::queueFromStaff(CreatureObject* sender, AgentChatMessage& message, bool tooLong) {
	auto ghost = sender->getPlayerObject();

	if (ghost == nullptr)
		return NOT_ALLOWED;

	uint32 minAdminLevel = (uint32)ConfigManager::instance()->getInt("Core3.AgentChat.MinAdminLevel", 1);
	uint32 adminLevel = ghost->getAdminLevel();

	// 0 is a player; a minimum of 0 would let everyone in.
	if (adminLevel == 0 || adminLevel < minAdminLevel)
		return NOT_ALLOWED;

	// After the staff check, so a player learns nothing from the length.
	if (tooLong)
		return TOO_LONG;

	message.from = sender->getFirstName();
	message.oid = sender->getObjectID();
	message.accountId = ghost->getAccountID();
	message.adminLevel = adminLevel;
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

	info(true) << (message.kind.isEmpty() ? "tell " : "mail ") << message.id << " from " << message.from << " (admin " << adminLevel << ")";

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

	// An id this server never issued means it restarted and the agent's cursor
	// is from before: start over rather than drop the new messages.
	if (after >= nextId)
		after = 0;

	while (!queue.empty() && queue.front().id <= after)
		queue.pop_front();

	// A new poll ends any earlier one still waiting: its client has given up or
	// been replaced, and two polls would each get the same messages.
	uint64 generation = ++pollGeneration;
	arrived.notify_all();

	if (queue.empty() && waitSeconds > 0) {
		if (waiters >= MAX_WAITERS)
			return false;

		waiters++;

		arrived.wait_for(lock, std::chrono::seconds(waitSeconds), [this, generation] {
			return !queue.empty() || generation != pollGeneration;
		});

		waiters--;

		// The wait counts as a poll until it ends.
		lastPoll = std::chrono::steady_clock::now();
	}

	if (generation == pollGeneration) {
		for (const auto& message : queue) {
			if (message.id > after)
				out.push_back(message);
		}
	}

	lastId = nextId - 1;

	return true;
}

int AgentChat::reply(const String& to, const String& body) {
	String name = getName();

	if (name.isEmpty())
		return REPLY_DISABLED;

	// The body arrives as UTF-8. UnicodeString(String) would widen each byte on
	// its own, so decode it here.
	std::u16string text;

	try {
		std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t> convertor;
		text = convertor.from_bytes(body.toCharArray(), body.toCharArray() + body.length());
	} catch (const std::range_error&) {
		return REPLY_BAD_TEXT;
	}

	if (text.size() > (size_t)MAX_REPLY_CHARS)
		return REPLY_TOO_LONG;

	auto parts = split(text, REPLY_PART_CHARS);

	if (parts.empty())
		return REPLY_EMPTY;

	// Refuse rather than cut: the agent should learn its answer did not fit.
	if (parts.size() > (size_t)MAX_REPLY_PARTS)
		return REPLY_TOO_LONG;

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

	for (const auto& part : parts) {
		UnicodeString message;
		message.append(reinterpret_cast<const UnicodeString::UnicodeCharType*>(part.data()), (int)part.size());

		player->sendMessage(new ChatInstantMessageToClient("SWG", galaxy, name, message));
	}

	return (int)parts.size();
}

bool AgentChat::postEvent(const String& text) {
	if (getName().isEmpty() || text.isEmpty())
		return false;

	AgentChatMessage message;
	message.from = EVENT_SENDER;
	message.text = text.length() > MAX_REPLY_CHARS ? text.subString(0, MAX_REPLY_CHARS) : text;
	message.time = (uint32)::time(nullptr);

	{
		std::lock_guard<std::mutex> lock(mutex);

		if (!isConnectedLocked())
			return false;

		message.id = nextId++;
		queue.push_back(message);

		while (queue.size() > MAX_QUEUE)
			queue.pop_front();
	}

	arrived.notify_all();

	return true;
}

/*
				Copyright <SWGEmu>
		See file COPYING for copying conditions.
*/

#ifndef AGENTCHAT_H_
#define AGENTCHAT_H_

#include "engine/engine.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace server {
namespace zone {
namespace objects {
namespace creature {
	class CreatureObject;
}
}
}
}

// One tell or mail a staff member sent to the agent's name.
class AgentChatMessage {
public:
	uint64 id = 0;
	String from;
	uint64 oid = 0;
	uint32 accountId = 0;
	uint32 adminLevel = 0;
	String text;
	uint32 time = 0;
	// Empty for a tell; "mail" for a mail (#110). A mail's text is
	// "mail from <name>: <subject>", a newline and the body; the subject is
	// also kept on its own.
	String kind;
	String subject;
};

// Tells to a configured name (Core3.AgentChat.Name) go to an outside agent
// instead of a character. Staff tells are queued; the agent reads them through
// the REST API (/v1/chat/agent/inbox) and answers through /v1/chat/agent/reply,
// which sends tells from that name. The name is not a character: it cannot be
// created, and a real character with that name, if one exists, still gets its
// tells.
class AgentChat : public Singleton<AgentChat>, public Object, public Logger {
public:
	enum TellResult { DISABLED, NOT_ALLOWED, NOT_CONNECTED, TOO_LONG, QUEUED };

	// Results of reply() other than a count of tells sent.
	static const int REPLY_DISABLED = -1;
	static const int REPLY_OFFLINE = -2;
	static const int REPLY_EMPTY = -3;
	static const int REPLY_TOO_LONG = -4; // over MAX_REPLY_CHARS, or more than MAX_REPLY_PARTS tells
	static const int REPLY_BAD_TEXT = -5; // not valid UTF-8

	static const int MAX_QUEUE = 200;
	static const int MAX_WAIT_SECONDS = 25;
	static const int MAX_WAITERS = 2;
	static const int REPLY_PART_CHARS = 240;
	static const int MAX_REPLY_PARTS = 16;
	static const int MAX_REPLY_CHARS = REPLY_PART_CHARS * MAX_REPLY_PARTS;
	// A mail's subject is cut to this many characters. Its body may be as long
	// as the client allows (ChatManager::PM_MAXSIZE).
	static const int MAX_MAIL_SUBJECT_CHARS = 200;

private:
	std::mutex mutex;
	std::condition_variable arrived;
	std::deque<AgentChatMessage> queue;
	uint64 nextId = 1;
	int waiters = 0;
	uint64 pollGeneration = 0;
	bool polled = false;
	std::chrono::steady_clock::time_point lastPoll;

	bool isConnectedLocked();

	// Checks that the sender is staff, fills the sender fields and queues the
	// message while the agent is connected (tooLong: over its limit).
	// Shared by tells and mail.
	TellResult queueFromStaff(server::zone::objects::creature::CreatureObject* sender, AgentChatMessage& message, bool tooLong);

public:
	AgentChat();

	// The configured name, empty when the feature is off.
	String getName();
	bool isAgentName(const String& firstName);

	// Called from ChatManager for a tell to the agent's name. sender is the
	// player who sent it; the text has not been formatted.
	TellResult receiveTell(server::zone::objects::creature::CreatureObject* sender, const UnicodeString& text);

	// Called from ChatPersistentMessageToServerCallback for a mail to the
	// agent's name (#110). Same rules as a tell; the whole mail is one message.
	TellResult receiveMail(server::zone::objects::creature::CreatureObject* sender, const UnicodeString& subject, const UnicodeString& body);

	// REST: drops messages up to and including `after`, then waits up to
	// waitSeconds for one after it. A newer poll ends an older one's wait, and
	// the older one returns nothing. False when too many requests are already
	// waiting.
	bool readInbox(uint64 after, int waitSeconds, std::vector<AgentChatMessage>& out, uint64& lastId);

	// REST: sends body (UTF-8) as tells from the agent's name to the online
	// character `to`. Returns the number of tells or a REPLY_ value; nothing is
	// sent unless all of it fits.
	int reply(const String& to, const String& body);

	// A server event for the agent (#24): queued as a message from EVENT_SENDER,
	// with no account and admin level 0, only while the agent polls. False when
	// agent chat is off or the agent is not connected.
	bool postEvent(const String& text);

	constexpr static const char* EVENT_SENDER = "Server";

	// Splits text into one-line parts of at most partChars UTF-16 units: short
	// lines are packed together, long ones cut at whitespace where possible.
	static std::vector<std::u16string> split(const std::u16string& text, size_t partChars);
};

#endif /* AGENTCHAT_H_ */

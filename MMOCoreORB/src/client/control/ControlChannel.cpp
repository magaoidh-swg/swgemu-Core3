/*
 * ControlChannel.cpp
 */

#include "ControlChannel.h"

#include <codecvt>
#include <iostream>
#include <locale>
#include <thread>

#include "client/ClientCore.h"
#include "client/zone/Zone.h"
#include "client/zone/world/WorldState.h"
#include "client/companion/Companion.h"

namespace {
	const int MAX_TEXT = 255;	// ChatManager IM_MAXSIZE
	const int MAX_LINE = 4096;
}

ControlChannel::ControlChannel() : Logger("ControlChannel") {
	readerStarted = false;
	eofSeen = false;
	eofReported = false;
	lastSendMs = 0;
	commandIntervalMs = 250;
	maxQueue = 50;
	companion = nullptr;

	setLogLevel(static_cast<Logger::LogLevel>(ClientCore::getLogLevel()));
}

void ControlChannel::start(ClientCore& core) {
	commandIntervalMs = core.options.get<int>("/commandIntervalMs", commandIntervalMs);
	if (commandIntervalMs < 200)
		commandIntervalMs = 200; // stay under the server's ~5 commands/s

	maxQueue = core.options.get<int>("/commandQueueMax", maxQueue);

	if (!readerStarted) {
		readerStarted = true;

		// Detached: a blocking read on stdin cannot be interrupted, and the
		// process exits after logout whether or not it returns.
		std::thread(readerMain, this).detach();
	}

	JSONSerializationType ev;
	ev["protocol"] = PROTOCOL_VERSION;
	ev["commandIntervalMs"] = commandIntervalMs;
	ev["commandQueueMax"] = maxQueue;
	core.emitEvent("controlReady", ev);

	info() << "Reading control commands from stdin (protocol " << PROTOCOL_VERSION << ")";
}

void ControlChannel::readerMain(ControlChannel* channel) {
	std::string line;

	while (std::getline(std::cin, line)) {
		if (line.size() > MAX_LINE)
			line.resize(MAX_LINE);

		Locker locker(&channel->lineMutex);
		channel->lines.push_back(line);
	}

	Locker locker(&channel->lineMutex);
	channel->eofSeen = true;
}

void ControlChannel::poll(ClientCore& core) {
	std::deque<std::string> received;
	bool eof;

	{
		Locker locker(&lineMutex);
		received.swap(lines);
		eof = eofSeen;
	}

	for (auto& line : received) {
		try {
			handleLine(core, line);
		} catch (const std::exception& e) {
			// e.g. a field of the wrong JSON type
			reply(core, "", "", false, String("bad request: ") + e.what());
		}
	}

	if (eof && !eofReported) {
		eofReported = true;
		info() << "stdin closed; no further control commands";
		core.emitEvent("controlClosed");
	}

	sendNext(core);
}

void ControlChannel::handleLine(ClientCore& core, const std::string& line) {
	String trimmed = String(line.c_str()).trim();

	if (trimmed.isEmpty())
		return;

	JSONSerializationType json = JSONSerializationType::parse(line, nullptr, false);

	if (json.is_discarded() || !json.is_object()) {
		reply(core, "", "", false, "not a JSON object");
		return;
	}

	String requestId = jsonString(json, "id");
	String cmd = jsonString(json, "cmd");

	if (cmd == "ping") {
		JSONSerializationType extra;
		extra["protocol"] = PROTOCOL_VERSION;
		reply(core, requestId, cmd, true, "", extra);
		return;
	}

	Zone* zone = core.zone;
	WorldState* world = zone != nullptr ? zone->getWorld() : nullptr;

	if (cmd == "state") {
		if (world == nullptr) {
			reply(core, requestId, cmd, false, "not zoned in");
			return;
		}

		JSONSerializationType ev = world->snapshot();
		if (companion != nullptr)
			ev["companion"] = companion->snapshot(core);
		if (!requestId.isEmpty())
			ev["id"] = requestId.toCharArray();
		core.emitEvent("state", ev);
		return;
	}

	if (cmd == "setLeader") {
		if (world == nullptr) {
			reply(core, requestId, cmd, false, "not zoned in");
			return;
		}

		world->setLeaderName(jsonString(json, "name"));
		reply(core, requestId, cmd, true);
		return;
	}

	if (cmd == "logout") {
		reply(core, requestId, cmd, true);
		ClientCore::requestStop();
		return;
	}

	if (cmd == "autoJoin") {
		if (companion == nullptr) {
			reply(core, requestId, cmd, false, "no companion");
			return;
		}

		companion->setAutoJoin(json.value("on", true));
		reply(core, requestId, cmd, true);
		return;
	}

	// Movement is not a command: it goes out as transforms, paced by the mover
	if (cmd == "moveTo" || cmd == "follow" || cmd == "stop") {
		if (companion == nullptr) {
			reply(core, requestId, cmd, false, "no companion");
			return;
		}

		if (cmd == "stop" || (cmd == "follow" && !json.value("on", true))) {
			companion->stop(core, "stopped");
			reply(core, requestId, cmd, true);
			return;
		}

		String error;
		bool ok = cmd == "follow" ? companion->follow(core, json, requestId, error) : companion->moveTo(core, json, requestId, error);
		reply(core, requestId, cmd, ok, error);
		return;
	}

	Outgoing out;
	out.cmd = cmd;
	out.requestId = requestId;
	out.target = jsonString(json, "target");
	out.chatType = json.value("chatType", 0);
	out.mood = json.value("mood", 0);

	std::string text = json.value("text", std::string());

	if (cmd == "command") {
		out.name = jsonString(json, "name").trim().toLowerCase();

		if (out.name.isEmpty() || out.name.indexOf(' ') != -1) {
			reply(core, requestId, cmd, false, "name must be a single command name, e.g. sitserver");
			return;
		}

		out.text = fromUtf8(json.value("args", std::string()));
	} else if (cmd == "say" || cmd == "groupChat") {
		if (text.empty()) {
			reply(core, requestId, cmd, false, "text is empty");
			return;
		}

		out.text = fromUtf8(text);
	} else if (cmd == "tell") {
		out.name = jsonString(json, "to").trim();

		if (out.name.isEmpty() || text.empty()) {
			reply(core, requestId, cmd, false, "tell needs to and text");
			return;
		}

		out.text = fromUtf8(text);
	} else if (cmd == "target") {
		// nothing more to check; "target" may be empty to clear it
	} else if (cmd == "leaveGroup") {
		out.target = "";
	} else {
		reply(core, requestId, cmd, false, "unknown cmd");
		return;
	}

	if ((cmd == "say" || cmd == "groupChat" || cmd == "tell") && out.text.length() > MAX_TEXT) {
		reply(core, requestId, cmd, false, "text longer than 255 characters");
		return;
	}

	if ((int) queue.size() >= maxQueue) {
		reply(core, requestId, cmd, false, "queue full");
		return;
	}

	queue.push_back(out);

	JSONSerializationType extra;
	extra["queued"] = (int) queue.size();
	reply(core, requestId, cmd, true, "", extra);
}

void ControlChannel::sendNext(ClientCore& core) {
	if (queue.empty())
		return;

	uint64 now = System::getMiliTime();

	if (now - lastSendMs < (uint64) commandIntervalMs)
		return;

	Zone* zone = core.zone;

	if (zone == nullptr || !zone->isSceneReady() || !zone->isConnected())
		return; // keep it queued until we are (back) in the world

	WorldState* world = zone->getWorld();

	Outgoing out = queue.front();
	queue.pop_front();

	uint64 targetID = 0;

	if (!out.target.isEmpty() && !world->resolveTarget(out.target, targetID)) {
		reply(core, out.requestId, out.cmd, false, "unknown target: " + out.target);
		return; // nothing was sent, so no wait before the next one
	}

	JSONSerializationType ev;
	ev["cmd"] = out.cmd.toCharArray();
	if (!out.requestId.isEmpty())
		ev["id"] = out.requestId.toCharArray();

	bool sent = false;

	if (out.cmd == "command") {
		uint32 actionCount = zone->sendCommand(out.name, out.text, targetID, out.requestId);
		sent = actionCount != 0;
		ev["name"] = out.name.toCharArray();
		ev["args"] = out.text.toString().toCharArray();
		ev["targetId"] = targetID;
		ev["actionCount"] = actionCount;

		if (sent && out.name == "leavegroup" && companion != nullptr)
			companion->noteLeaveRequested();
	} else if (out.cmd == "leaveGroup") {
		uint32 actionCount = zone->sendCommand("leavegroup", UnicodeString(""), 0, out.requestId);
		sent = actionCount != 0;
		ev["actionCount"] = actionCount;

		if (sent && companion != nullptr)
			companion->noteLeaveRequested();
	} else if (out.cmd == "say") {
		// SpatialChatInternalCommand: "<target> <chatType> <mood> <flags> <language> <text>"
		StringBuffer args;
		args << targetID << " " << out.chatType << " " << out.mood << " 0 0 ";

		UnicodeString arguments(args.toString());
		arguments.append(out.text);

		uint32 actionCount = zone->sendCommand("spatialchatinternal", arguments, 0, out.requestId);
		sent = actionCount != 0;
		ev["text"] = out.text.toString().toCharArray();
		ev["actionCount"] = actionCount;
	} else if (out.cmd == "groupChat") {
		uint32 actionCount = zone->sendCommand("groupchat", out.text, 0, out.requestId);
		sent = actionCount != 0;
		ev["text"] = out.text.toString().toCharArray();
		ev["actionCount"] = actionCount;
	} else if (out.cmd == "tell") {
		uint32 sequence = zone->sendTell(out.name, out.text, out.requestId);
		sent = sequence != 0;
		ev["to"] = out.name.toCharArray();
		ev["text"] = out.text.toString().toCharArray();
		ev["sequence"] = sequence;
	} else if (out.cmd == "target") {
		sent = zone->sendTargetUpdate(targetID);
		ev["targetId"] = targetID;
	}

	lastSendMs = now;

	if (!sent) {
		reply(core, out.requestId, out.cmd, false, "not connected");
		return;
	}

	core.emitEvent("commandSent", ev);
}

void ControlChannel::reply(ClientCore& core, const String& requestId, const String& cmd, bool ok, const String& error, const JSONSerializationType& extra) {
	JSONSerializationType ev = extra.is_object() ? extra : JSONSerializationType::object();

	if (!requestId.isEmpty())
		ev["id"] = requestId.toCharArray();

	ev["cmd"] = cmd.toCharArray();
	ev["ok"] = ok;

	if (!error.isEmpty())
		ev["error"] = error.toCharArray();

	core.emitEvent("reply", ev);
}

UnicodeString ControlChannel::fromUtf8(const std::string& text) {
	UnicodeString result;

	try {
		std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t> convertor;
		std::u16string wide = convertor.from_bytes(text);

		result.append(reinterpret_cast<const UnicodeString::UnicodeCharType*>(wide.data()), (int) wide.size());
	} catch (...) {
		result = UnicodeString(text.c_str());
	}

	return result;
}

String ControlChannel::jsonString(const JSONSerializationType& json, const char* key, const String& defaultValue) {
	if (!json.contains(key))
		return defaultValue;

	const JSONSerializationType& value = json[key];

	if (value.is_string())
		return String(value.get<std::string>().c_str());

	if (value.is_number_unsigned())
		return String::valueOf(value.get<uint64>());

	if (value.is_number_integer())
		return String::valueOf(value.get<int64>());

	if (value.is_null())
		return defaultValue;

	return String(value.dump().c_str());
}

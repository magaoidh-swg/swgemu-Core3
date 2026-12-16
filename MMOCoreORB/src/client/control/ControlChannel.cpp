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
	const int MAX_LINE = 16384;	// room for a mail body of 4000 characters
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

	if (cmd == "callVehicle" || cmd == "storeVehicle" || cmd == "mount" || cmd == "dismount") {
		if (world == nullptr || zone == nullptr) {
			reply(core, requestId, cmd, false, "not zoned in");
			return;
		}

		// RadialOptions::VEHICLE_GENERATE / VEHICLE_STORE. Counting the enum
		// puts generate at 60; the "// 60" comment on PET_STORE is one high.
		const uint8 RADIAL_GENERATE = 60;
		const uint8 RADIAL_STORE = 61;

		String spec = jsonString(json, "item");

		if (spec.isEmpty())
			spec = jsonString(json, "target");

		WorldState::VehicleView vehicle;
		world->getOwnVehicle(vehicle);

		if (cmd == "callVehicle" || cmd == "storeVehicle") {
			uint64 deviceId = 0;
			String error;

			if (!world->resolveVehicleDevice(spec, deviceId, error)) {
				reply(core, requestId, cmd, false, error);
				return;
			}

			if (cmd == "callVehicle") {
				if (vehicle.indoors) {
					reply(core, requestId, cmd, false, "cannot call here");
					return;
				}

				if (vehicle.inCombat) {
					reply(core, requestId, cmd, false, "cannot call in combat");
					return;
				}

				if (vehicle.called && vehicle.vehicleId != 0 && (spec.isEmpty() || deviceId == vehicle.deviceId)) {
					JSONSerializationType extra;
					extra["deviceId"] = deviceId;
					extra["vehicleId"] = vehicle.vehicleId;
					extra["alreadyOut"] = true;
					reply(core, requestId, cmd, true, "", extra);
					return;
				}
			} else if (!vehicle.called && vehicle.vehicleId == 0) {
				reply(core, requestId, cmd, false, "vehicle is not out");
				return;
			}

			uint8 radial = cmd == "callVehicle" ? RADIAL_GENERATE : RADIAL_STORE;

			if (!zone->sendObjectMenuSelect(deviceId, radial)) {
				reply(core, requestId, cmd, false, "not connected");
				return;
			}

			JSONSerializationType extra;
			extra["deviceId"] = deviceId;
			extra["radial"] = (int) radial;
			reply(core, requestId, cmd, true, "", extra);
			return;
		}

		if (cmd == "mount") {
			uint64 vehicleId = vehicle.vehicleId;

			if (!spec.isEmpty()) {
				if (!world->resolveTarget(spec, vehicleId) || vehicleId == 0) {
					reply(core, requestId, cmd, false, "unknown target: " + spec);
					return;
				}
			}

			if (vehicleId == 0) {
				reply(core, requestId, cmd, false, "no vehicle out");
				return;
			}

			if (vehicle.mounted && (spec.isEmpty() || vehicleId == vehicle.vehicleId)) {
				JSONSerializationType extra;
				extra["vehicleId"] = vehicle.vehicleId;
				extra["alreadyMounted"] = true;
				reply(core, requestId, cmd, true, "", extra);
				return;
			}

			if (companion != nullptr) {
				// Sitting is locomotion 14; /mount is refused until we stand.
				companion->mountWhenReady(vehicleId, requestId);

				JSONSerializationType extra;
				extra["queued"] = 1;
				extra["name"] = "mount";
				extra["targetId"] = vehicleId;
				reply(core, requestId, cmd, true, "", extra);
				return;
			}

			if ((int) queue.size() >= maxQueue) {
				reply(core, requestId, cmd, false, "queue full");
				return;
			}

			Outgoing out;
			out.cmd = "command";
			out.via = "mount";
			out.name = "mount";
			out.target = String::valueOf(vehicleId);
			out.requestId = requestId;
			queue.push_back(out);

			JSONSerializationType extra;
			extra["queued"] = (int) queue.size();
			extra["name"] = "mount";
			extra["targetId"] = vehicleId;
			reply(core, requestId, cmd, true, "", extra);
			return;
		}

		if (!vehicle.mounted) {
			reply(core, requestId, cmd, false, "not mounted");
			return;
		}

		if ((int) queue.size() >= maxQueue) {
			reply(core, requestId, cmd, false, "queue full");
			return;
		}

		Outgoing out;
		out.cmd = "command";
		out.via = "dismount";
		out.name = "dismount";
		out.requestId = requestId;
		queue.push_back(out);

		JSONSerializationType extra;
		extra["queued"] = (int) queue.size();
		extra["name"] = "dismount";
		reply(core, requestId, cmd, true, "", extra);
		return;
	}

	if (cmd == "assist") {
		if (companion == nullptr) {
			reply(core, requestId, cmd, false, "no companion");
			return;
		}

		String error;
		bool ok = companion->setAssist(json, error);
		reply(core, requestId, cmd, ok, error);
		return;
	}

	if (cmd == "peace" || cmd == "attack") {
		if (world == nullptr) {
			reply(core, requestId, cmd, false, "not zoned in");
			return;
		}

		if (cmd == "peace") {
			if (companion != nullptr)
				companion->notePeace();

			if ((int) queue.size() >= maxQueue) {
				reply(core, requestId, cmd, false, "queue full");
				return;
			}

			Outgoing out;
			out.cmd = "command";
			out.via = "peace";
			out.name = "peace";
			out.requestId = requestId;
			queue.push_back(out);

			JSONSerializationType extra;
			extra["queued"] = (int) queue.size();
			reply(core, requestId, cmd, true, "", extra);
			return;
		}

		String spec = jsonString(json, "target");

		if (spec.isEmpty()) {
			reply(core, requestId, cmd, false, "attack needs a target");
			return;
		}

		uint64 targetID = 0;

		if (!world->resolveTarget(spec, targetID) || targetID == 0) {
			reply(core, requestId, cmd, false, "unknown target: " + spec);
			return;
		}

		WorldState::CombatView view;

		if (world->getCombatView(targetID, view)) {
			if (view.player) {
				reply(core, requestId, cmd, false, "refusing to attack a player");
				return;
			}

			if (!view.alive) {
				reply(core, requestId, cmd, false, "target is not alive");
				return;
			}
		}

		String name = jsonString(json, "name").trim().toLowerCase();

		if (name.isEmpty())
			name = "attack";

		if (name.indexOf(' ') != -1) {
			reply(core, requestId, cmd, false, "name must be a single command name");
			return;
		}

		if ((int) queue.size() + 2 > maxQueue) {
			reply(core, requestId, cmd, false, "queue full");
			return;
		}

		String resultId = requestId.isEmpty() ? String("attack") : requestId;
		world->expectAbilityResult(resultId);

		Outgoing look;
		look.cmd = "target";
		look.via = "attack";
		look.target = String::valueOf(targetID);
		look.requestId = resultId;
		queue.push_back(look);

		Outgoing blow;
		blow.cmd = "command";
		blow.via = "attack";
		blow.name = name;
		blow.text = fromUtf8(json.value("args", std::string()));
		blow.target = String::valueOf(targetID);
		blow.requestId = resultId;
		queue.push_back(blow);

		JSONSerializationType extra;
		extra["queued"] = (int) queue.size();
		extra["name"] = name.toCharArray();
		extra["targetId"] = targetID;
		reply(core, requestId, cmd, true, "", extra);
		return;
	}

	// Choose a radial menu entry on one of our own objects ("item": an id or a
	// name substring, as for equip) or on something in the world ("target").
	// "entry" is the server's radial id, e.g. 44 for Call on a companion's
	// datapad entry.
	if (cmd == "radial") {
		if (world == nullptr || zone == nullptr) {
			reply(core, requestId, cmd, false, "not zoned in");
			return;
		}

		int radial = json.value("entry", -1);

		if (radial < 0 || radial > 255) {
			reply(core, requestId, cmd, false, "entry must be a radial id from 0 to 255");
			return;
		}

		uint64 objectId = 0;
		String error;
		String item = jsonString(json, "item");

		if (!item.isEmpty()) {
			if (!world->resolveItem(item, objectId, error)) {
				reply(core, requestId, cmd, false, error);
				return;
			}
		} else {
			String spec = jsonString(json, "target");

			if (spec.isEmpty() || !world->resolveTarget(spec, objectId) || objectId == 0) {
				reply(core, requestId, cmd, false, "unknown target: " + spec);
				return;
			}
		}

		if (!zone->sendObjectMenuSelect(objectId, (uint8) radial)) {
			reply(core, requestId, cmd, false, "not connected");
			return;
		}

		JSONSerializationType extra;
		extra["objectId"] = objectId;
		extra["radial"] = radial;
		reply(core, requestId, cmd, true, "", extra);
		return;
	}

	if (cmd == "menu") {
		if (world == nullptr || zone == nullptr) {
			reply(core, requestId, cmd, false, "not zoned in");
			return;
		}

		uint64 objectId = 0;
		String error;
		String item = jsonString(json, "item");

		if (!item.isEmpty()) {
			if (!world->resolveItem(item, objectId, error)) {
				reply(core, requestId, cmd, false, error);
				return;
			}
		} else {
			String spec = jsonString(json, "target");

			if (spec.isEmpty() || !world->resolveTarget(spec, objectId) || objectId == 0) {
				reply(core, requestId, cmd, false, "unknown target: " + spec);
				return;
			}
		}

		if (!zone->sendObjectMenuRequest(objectId)) {
			reply(core, requestId, cmd, false, "not connected");
			return;
		}

		JSONSerializationType extra;
		extra["objectId"] = objectId;
		reply(core, requestId, cmd, true, "", extra);
		return;
	}

	if (cmd == "suiReply") {
		if (zone == nullptr) {
			reply(core, requestId, cmd, false, "not zoned in");
			return;
		}

		long long pageId = json.value("pageId", -1LL);

		if (pageId < 0) {
			reply(core, requestId, cmd, false, "suiReply needs pageId");
			return;
		}

		Vector<UnicodeString> args;

		if (json.contains("args") && json["args"].is_array()) {
			for (const auto& arg : json["args"]) {
				if (arg.is_string())
					args.add(fromUtf8(arg.get<std::string>()));
				else
					args.add(UnicodeString(String::valueOf(arg.get<int>())));
			}
		}

		if (!zone->sendSuiReply((uint32) pageId, json.value("event", 0), args)) {
			reply(core, requestId, cmd, false, "not connected");
			return;
		}

		reply(core, requestId, cmd, true, "");
		return;
	}

	if (cmd == "equip" || cmd == "unequip") {
		if (world == nullptr) {
			reply(core, requestId, cmd, false, "not zoned in");
			return;
		}

		String spec = jsonString(json, "item");

		if (spec.isEmpty())
			spec = jsonString(json, "target");

		uint64 itemID = 0;
		String error;

		if (!world->resolveItem(spec, itemID, error)) {
			reply(core, requestId, cmd, false, error);
			return;
		}

		// Containers (inventory, datapad, bank) are not equipment.
		String wire = world->equipCommandFor(itemID, jsonString(json, "kind"), error);

		if (wire.isEmpty()) {
			reply(core, requestId, cmd, false, error);
			return;
		}

		String arguments;

		if (cmd == "equip") {
			// The real client slots the item onto the creature with transfer type 4.
			// Weapons and instruments use transferitemweapon, wearables transferitemarmor.
			StringBuffer buf;
			buf << world->getSelfID() << " 4 0.0 0.0 0.0";
			arguments = buf.toString();
		} else {
			uint64 inventoryID = world->getInventoryID();

			if (inventoryID == 0) {
				reply(core, requestId, cmd, false, "inventory not known yet");
				return;
			}

			// Unequip is transferitemmisc into the inventory, containment -1.
			wire = "transferitemmisc";
			StringBuffer buf;
			buf << inventoryID << " -1 0.0 0.0 0.0";
			arguments = buf.toString();
		}

		if ((int) queue.size() >= maxQueue) {
			reply(core, requestId, cmd, false, "queue full");
			return;
		}

		Outgoing out;
		out.cmd = "command";
		out.via = cmd;
		out.name = wire;
		out.text = fromUtf8(std::string(arguments.toCharArray()));
		out.target = String::valueOf(itemID);
		out.requestId = requestId;
		queue.push_back(out);

		JSONSerializationType extra;
		extra["queued"] = (int) queue.size();
		extra["name"] = wire.toCharArray();
		extra["itemId"] = itemID;
		reply(core, requestId, cmd, true, "", extra);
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
	} else if (cmd == "mail") {
		out.name = jsonString(json, "to").trim();
		out.subject = fromUtf8(json.value("subject", std::string()));

		if (out.name.isEmpty() || text.empty()) {
			reply(core, requestId, cmd, false, "mail needs to and text");
			return;
		}

		out.text = fromUtf8(text);
	} else if (cmd == "ticket") {
		if (text.empty()) {
			reply(core, requestId, cmd, false, "ticket needs text");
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

bool ControlChannel::enqueueCommand(const String& name, const UnicodeString& arguments, const String& target, const String& requestId, const String& via) {
	if ((int) queue.size() >= maxQueue)
		return false;

	Outgoing out;
	out.cmd = "command";
	out.via = via;
	out.name = name;
	out.text = arguments;
	out.target = target;
	out.requestId = requestId;
	queue.push_back(out);
	return true;
}

bool ControlChannel::enqueueTarget(uint64 targetId, const String& requestId, const String& via) {
	if ((int) queue.size() >= maxQueue)
		return false;

	Outgoing out;
	out.cmd = "target";
	out.via = via;
	out.target = String::valueOf(targetId);
	out.requestId = requestId;
	queue.push_back(out);
	return true;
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
	if (!out.via.isEmpty())
		ev["via"] = out.via.toCharArray();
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
	} else if (out.cmd == "mail") {
		sent = zone->sendMail(out.name, out.subject, out.text);
		ev["to"] = out.name.toCharArray();
		ev["subject"] = out.subject.toString().toCharArray();
		ev["chars"] = out.text.length();
	} else if (out.cmd == "ticket") {
		sent = zone->sendTicket(out.text);
		ev["text"] = out.text.toString().toCharArray();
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

/*
 * ControlChannel.h
 *
 * Line-based control of a running client: one JSON object per line on
 * stdin, answers and results as --json-events lines on stdout.
 *
 *   {"cmd":"command","name":"sitserver","target":"leader","args":"","id":"1"}
 *   {"cmd":"say","text":"hello"}             spatial chat
 *   {"cmd":"tell","to":"Name","text":"hi"}
 *   {"cmd":"groupChat","text":"hi group"}
 *   {"cmd":"ticket","text":"help"}          file a help ticket
 *   {"cmd":"mail","to":"Name","subject":"s","text":"body"}   send a mail (body up to 4000 characters)
 *   {"cmd":"suiReply","pageId":12,"event":0,"args":["0"]}   answer a SUI page (event 0 OK, 1 Cancel); pages arrive as "suiPage" events
 *   {"cmd":"menu","item":"Name"} | {"cmd":"menu","target":"123"}   ask for a radial menu; it arrives as a "menu" event
 *   Also emitted: "attributes" (an AttributeListMessage), "containerOpened" (a container window the server opened)
 *   {"cmd":"target","target":"leader"}       set our look-at target
 *   {"cmd":"state"} | {"cmd":"setLeader","name":"Name"} | {"cmd":"ping"} | {"cmd":"logout"}
 *   {"cmd":"leaveGroup"}                     /leavegroup, reported as groupLeft "left"
 *   {"cmd":"autoJoin","on":false}            stop (or start) answering invites
 *   {"cmd":"moveTo","x":1,"y":2,"z":0,"cellId":0,"speed":5}   or "points":[{x,y,z?,cellId?},...]
 *   {"cmd":"follow","target":"leader","distance":3}   walk the target's trail; "on":false stops
 *   {"cmd":"stop"}                           stop moving (moveTo or follow)
 *   {"cmd":"equip","item":"katana","kind":"weapon"}   kind is optional: weapon, armor, misc
 *   {"cmd":"unequip","item":"123"}           item is an id or a name substring
 *   {"cmd":"assist","on":true,"range":5,"rotation":[{"name":"attack","minIntervalMs":1000}]}
 *   {"cmd":"attack","target":"123","name":"attack"}
 *   {"cmd":"peace"}
 *   {"cmd":"callVehicle"}                        radial 60 on the datapad vehicle device
 *   {"cmd":"callVehicle","item":"swoop"}         item is an id or a name substring
 *   {"cmd":"storeVehicle"}                       radial 61
 *   {"cmd":"mount"}                              /mount the vehicle that is out
 *   {"cmd":"mount","target":"123"}
 *   {"cmd":"dismount"}
 *   {"cmd":"radial","item":"Name","entry":44}     radial entry on one of our objects (44: Call a companion)
 *   {"cmd":"radial","target":"123","entry":20}    or on something in the world
 *
 * Everything that reaches the server (command, say, tell, groupChat,
 * target, leaveGroup, equip, unequip, attack, peace, and the companion's
 * own join, decline and stand) goes through one queue, sent no faster than
 * one per commandIntervalMs, because the server throttles players to about
 * five commands a second.
 */

#ifndef CONTROLCHANNEL_H_
#define CONTROLCHANNEL_H_

#include <deque>
#include <string>

#include "engine/engine.h"
#include "engine/util/JSONSerializationType.h"

class ClientCore;
class Companion;

class ControlChannel : public Logger {
public:
	static const int PROTOCOL_VERSION = 3;

private:
	struct Outgoing {
		String cmd;			// command, say, tell, groupChat, target, leaveGroup
		String via;			// equip, unequip, attack, peace, assist when cmd is command
		String name;		// command name, or tell or mail recipient
		UnicodeString text;	// command arguments or chat text
	UnicodeString subject;	// mail subject
		String target;		// target spec, resolved when sent
		String requestId;
		int chatType;
		int mood;
	};

	Mutex lineMutex;
	std::deque<std::string> lines;	// filled by the stdin thread
	bool readerStarted;
	bool eofSeen;		// stdin closed (guarded by lineMutex)
	bool eofReported;

	std::deque<Outgoing> queue;
	uint64 lastSendMs;
	int commandIntervalMs;
	int maxQueue;

	Companion* companion;

public:
	ControlChannel();

	/** Companion behaviour that group and movement requests act on. */
	void setCompanion(Companion* value) {
		companion = value;
	}

	/** Start reading stdin on a background thread and announce the protocol. */
	void start(ClientCore& core);

	/**
	 * Handle the lines read so far and send the next queued message if the
	 * rate limit allows. Call from the session loop, every 50ms or so.
	 */
	void poll(ClientCore& core);

	/**
	 * Queue a command the companion decided on (join, decline, stand, an
	 * assist ability). False if the queue is full: the caller keeps the
	 * work and tries again, rather than sending around the rate limit.
	 * via is copied onto commandSent (assist, or empty).
	 */
	bool enqueueCommand(const String& name, const UnicodeString& arguments, const String& target, const String& requestId, const String& via = "");

	/** Queue a look-at target update (object controller 0x126), same rate limit. */
	bool enqueueTarget(uint64 targetId, const String& requestId, const String& via = "");

	int queued() const {
		return (int) queue.size();
	}

private:
	static void readerMain(ControlChannel* channel);

	void handleLine(ClientCore& core, const std::string& line);
	void sendNext(ClientCore& core);

	void reply(ClientCore& core, const String& requestId, const String& cmd, bool ok, const String& error = "", const JSONSerializationType& extra = JSONSerializationType::object());

	static UnicodeString fromUtf8(const std::string& text);
	static String jsonString(const JSONSerializationType& json, const char* key, const String& defaultValue = "");
};

#endif /* CONTROLCHANNEL_H_ */

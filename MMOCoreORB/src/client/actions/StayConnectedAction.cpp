/*
 * StayConnectedAction.cpp
 *
 * Holds the zoned-in character in the world until signalled (SIGTERM/SIGINT)
 * or for a fixed time, watching the zone connection and logging in again
 * with backoff when it drops (for example across a server restart).
 *
 * Place it after zoneInCharacter. logoutCharacter is still auto-inserted
 * after it and does the actual logout (safe /logout by default here).
 */

#include "client/ActionBase.h"
#include "client/ActionResult.h"
#include "client/ActionManager.h"
#include "client/ClientCore.h"
#include "client/login/LoginSession.h"
#include "client/zone/Zone.h"
#include "client/zone/world/WorldState.h"
#include "client/control/ControlChannel.h"
#include "client/companion/Companion.h"

class StayConnectedAction : public ActionBase {
	// Configuration
	int seconds;			// 0 = until signalled
	bool reconnect;
	int idleTimeout;		// seconds without any datagram before the connection counts as dropped
	int reconnectDelay;		// first backoff delay, seconds
	int maxReconnectDelay;	// backoff cap, seconds
	int maxReconnectAttempts;	// per outage, 0 = unlimited
	int heartbeatSeconds;	// 0 = no heartbeat events
	String logoutMode;		// "safe" or "disconnect", handed to logoutCharacter

	// Result
	ActionResult result;
	bool skipped;
	int reconnects;
	uint64 heldMs;

	// stdin control (--control-stdin). Never deleted: its reader thread
	// blocks on stdin for the life of the process.
	ControlChannel* control;

	// Group (and later follow) behaviour; survives reconnects
	Companion* companion;

public:
	StayConnectedAction() :
		seconds(0),
		reconnect(true),
		idleTimeout(30),
		reconnectDelay(5),
		maxReconnectDelay(300),
		maxReconnectAttempts(0),
		heartbeatSeconds(0),
		logoutMode("safe"),
		skipped(false),
		reconnects(0),
		heldMs(0),
		control(nullptr),
		companion(nullptr) {
		setLogLevel(Logger::INFO);
		setLoggingName("StayConnected");
	}

	const char* getName() const override {
		return "stayConnected";
	}

	bool needsZone() const override {
		return true;
	}

	bool needsCharacter() const override {
		return true;
	}

	// ===== Static Factories =====

	static Vector<ActionBase*> fromArgs(const Vector<String>& args, int startIndex, int& consumed) {
		Vector<ActionBase*> result;
		consumed = 0;

		if (startIndex >= args.size()) {
			return result;
		}

		StayConnectedAction* me = nullptr;
		int i = startIndex;

		if (args.get(i) == "--stay") {
			me = new StayConnectedAction();
			consumed += 1;
			i += 1;
		} else if (args.get(i) == "--stay-for" && i + 1 < args.size()) {
			me = new StayConnectedAction();
			me->seconds = Integer::valueOf(args.get(i + 1));
			consumed += 2;
			i += 2;
		} else {
			return result;
		}

		// Modifiers only count directly after --stay / --stay-for
		while (i < args.size()) {
			if (args.get(i) == "--no-reconnect") {
				me->reconnect = false;
				consumed += 1;
				i += 1;
			} else if (args.get(i) == "--idle-timeout" && i + 1 < args.size()) {
				me->idleTimeout = Integer::valueOf(args.get(i + 1));
				consumed += 2;
				i += 2;
			} else if (args.get(i) == "--max-reconnect-delay" && i + 1 < args.size()) {
				me->maxReconnectDelay = Integer::valueOf(args.get(i + 1));
				consumed += 2;
				i += 2;
			} else if (args.get(i) == "--heartbeat" && i + 1 < args.size()) {
				me->heartbeatSeconds = Integer::valueOf(args.get(i + 1));
				consumed += 2;
				i += 2;
			} else {
				break;
			}
		}

		result.add(me);
		return result;
	}

	static ActionBase* fromJSON(const JSONSerializationType& config) {
		StayConnectedAction* me = new StayConnectedAction();

		if (config.contains("seconds")) me->seconds = config["seconds"].get<int>();
		if (config.contains("reconnect")) me->reconnect = config["reconnect"].get<bool>();
		if (config.contains("idleTimeout")) me->idleTimeout = config["idleTimeout"].get<int>();
		if (config.contains("reconnectDelay")) me->reconnectDelay = config["reconnectDelay"].get<int>();
		if (config.contains("maxReconnectDelay")) me->maxReconnectDelay = config["maxReconnectDelay"].get<int>();
		if (config.contains("maxReconnectAttempts")) me->maxReconnectAttempts = config["maxReconnectAttempts"].get<int>();
		if (config.contains("heartbeatSeconds")) me->heartbeatSeconds = config["heartbeatSeconds"].get<int>();
		if (config.contains("logoutMode")) me->logoutMode = String(config["logoutMode"].get<std::string>().c_str());

		return me;
	}

	void run(ClientCore& core) override {
		if (core.zone == nullptr || !core.zone->isSceneReady() || core.selectedCharacterOid == 0) {
			result.setError("Not zoned in (stayConnected must follow zoneInCharacter)", 1);
			return;
		}

		if (idleTimeout < 10) idleTimeout = 10;	// net status replies arrive every ~5s
		if (reconnectDelay < 1) reconnectDelay = 1;
		if (maxReconnectDelay < reconnectDelay) maxReconnectDelay = reconnectDelay;

		// Top-level logoutMode wins over the action's own setting
		std::string topMode = core.options.get<std::string>("/logoutMode", "");
		String mode = topMode.empty() ? logoutMode : String(topMode.c_str());
		core.setVar("session/logoutMode", mode);

		Time start;
		uint64 lastHeartbeat = start.getMiliTime();

		if (seconds > 0) {
			info() << "Holding character " << core.selectedCharacterOid << " for " << seconds << "s (SIGTERM/SIGINT to stop early)";
		} else {
			info() << "Holding character " << core.selectedCharacterOid << " until SIGTERM/SIGINT";
		}

		JSONSerializationType ev;
		ev["characterOid"] = core.selectedCharacterOid;
		ev["seconds"] = seconds;
		ev["reconnect"] = reconnect;
		ev["logoutMode"] = mode.toCharArray();
		core.emitEvent("holding", ev);

		if (companion == nullptr) {
			companion = new Companion(core);
		}

		if (core.options.get<bool>("/controlStdin", false) && control == nullptr) {
			control = new ControlChannel();
			control->setCompanion(companion);
			companion->setControl(control);
			control->start(core);
		}

		while (!ClientCore::isStopRequested()) {
			if (seconds > 0 && start.miliDifference() >= (uint64) seconds * 1000) {
				info() << "Hold time reached";
				break;
			}

			String reason;
			if (!isAlive(core, reason)) {
				warning() << "Zone connection lost: " << reason;

				JSONSerializationType dev;
				dev["reason"] = reason.toCharArray();
				dev["characterOid"] = core.selectedCharacterOid;
				core.emitEvent("disconnected", dev);

				if (!reconnect) {
					teardownZone(core);
					result.setError("Zone connection lost: " + reason, 2);
					heldMs = start.miliDifference();
					return;
				}

				if (!reconnectWithBackoff(core)) {
					heldMs = start.miliDifference();

					if (ClientCore::isStopRequested()) {
						// Stopped while offline: nothing left to log out
						result.setSuccess();
					} else {
						result.setError("Giving up after " + String::valueOf(maxReconnectAttempts) + " reconnect attempts", 3);
					}

					return;
				}

				continue;
			}

			if (heartbeatSeconds > 0 && Time().getMiliTime() - lastHeartbeat >= (uint64) heartbeatSeconds * 1000) {
				lastHeartbeat = Time().getMiliTime();

				JSONSerializationType hb;
				hb["characterOid"] = core.selectedCharacterOid;
				hb["heldSeconds"] = start.miliDifference() / 1000;
				hb["msSinceLastPacket"] = core.zone->getMillisSinceLastReceive();
				hb["packets"] = core.zone->getZoneClient()->getPacketCount();
				hb["reconnects"] = reconnects;
				core.emitEvent("heartbeat", hb);
			}

			// World events and control commands; both rate-limit themselves
			WorldState* world = core.zone->getWorld();
			if (world != nullptr) {
				world->tick();
			}

			companion->tick(core);

			if (control != nullptr) {
				control->poll(core);
			}

			Thread::sleep(50);
		}

		heldMs = start.miliDifference();

		if (ClientCore::isStopRequested()) {
			int sig = ClientCore::stopSignal.load();
			info() << "Stop requested (signal " << sig << ") after " << (heldMs / 1000) << "s";

			JSONSerializationType sev;
			sev["signal"] = sig == SIGTERM ? "SIGTERM" : (sig == SIGINT ? "SIGINT" : (sig == 0 ? "control" : "unknown"));
			sev["heldSeconds"] = heldMs / 1000;
			core.emitEvent("stopRequested", sev);
		}

		result.setSuccess();
	}

private:
	bool isAlive(ClientCore& core, String& reason) {
		Zone* zone = core.zone;

		if (zone == nullptr) {
			reason = "no zone";
			return false;
		}

		if (!zone->isConnected()) {
			reason = "zone connection closed";
			return false;
		}

		uint64 silent = zone->getMillisSinceLastReceive();
		if (silent > (uint64) idleTimeout * 1000) {
			reason = "no packets from server for " + String::valueOf((int) (silent / 1000)) + "s";
			return false;
		}

		return true;
	}

	void teardownZone(ClientCore& core) {
		if (core.zone != nullptr) {
			// Sends a DisconnectMessage if the client is not already in error,
			// then closes the socket so the receive thread ends. The old Zone
			// object is not deleted: engine3 tasks may still reference it.
			core.zone->disconnect();
			core.zone = nullptr;
		}

		if (core.loginSession != nullptr && core.loginSession->isConnected()) {
			core.loginSession->cleanup();
		}
	}

	bool sleepUnlessStopped(int seconds) {
		for (int i = 0; i < seconds * 4; i++) {
			if (ClientCore::isStopRequested()) {
				return false;
			}

			Thread::sleep(250);
		}

		return !ClientCore::isStopRequested();
	}

	bool reconnectWithBackoff(ClientCore& core) {
		uint64 oid = core.selectedCharacterOid;
		int delay = reconnectDelay;

		for (int attempt = 1; maxReconnectAttempts <= 0 || attempt <= maxReconnectAttempts; attempt++) {
			teardownZone(core);

			// up to 25% jitter so several companions do not retry in lockstep
			int wait = delay + (delay >= 4 ? (int) System::random(delay / 4) : 0);

			info() << "Reconnect attempt " << attempt << " in " << wait << "s";

			JSONSerializationType rev;
			rev["attempt"] = attempt;
			rev["delaySeconds"] = wait;
			rev["characterOid"] = oid;
			core.emitEvent("reconnecting", rev);

			if (!sleepUnlessStopped(wait)) {
				return false;
			}

			String error;
			if (zoneInAgain(core, oid, error)) {
				reconnects++;
				info() << "Reconnected on attempt " << attempt;

				// zoneInCharacter already emitted "zonedIn"
				JSONSerializationType zev;
				zev["characterOid"] = core.selectedCharacterOid;
				zev["attempt"] = attempt;
				zev["reconnects"] = reconnects;
				core.emitEvent("reconnected", zev);

				return true;
			}

			warning() << "Reconnect attempt " << attempt << " failed: " << error;

			JSONSerializationType fev;
			fev["attempt"] = attempt;
			fev["error"] = error.toCharArray();
			core.emitEvent("reconnectFailed", fev);

			if (ClientCore::isStopRequested()) {
				teardownZone(core);
				return false;
			}

			delay = Math::min(delay * 2, maxReconnectDelay);
		}

		teardownZone(core);
		return false;
	}

	/**
	 * Run loginAccount -> selectContext(oid) -> connectToZone -> zoneInCharacter
	 * with fresh action instances, as the initial chain did.
	 */
	bool zoneInAgain(ClientCore& core, uint64 oid, String& error) {
		JSONSerializationType select;
		select["action"] = "selectContext";
		select["characterOid"] = oid;

		Vector<ActionBase*> chain;
		chain.add(ActionManager::createAction("loginAccount"));
		chain.add(ActionManager::fromJSON("selectContext", select));
		chain.add(ActionManager::createAction("connectToZone"));
		chain.add(ActionManager::createAction("zoneInCharacter"));

		bool ok = true;

		for (int i = 0; i < chain.size(); i++) {
			ActionBase* action = chain.get(i);

			if (action == nullptr) {
				error = "internal: missing action";
				ok = false;
				break;
			}

			if (i > 0 && ClientCore::isStopRequested()) {
				error = "stop requested";
				ok = false;
				break;
			}

			info() << "Reconnect: running " << action->getName();
			action->run(core);

			if (!action->isOK()) {
				error = String(action->getName()) + ": " + action->getError();
				ok = false;
				break;
			}
		}

		for (int i = 0; i < chain.size(); i++) {
			delete chain.get(i);
		}

		return ok;
	}

public:
	bool isOK() const override {
		return !skipped && result.isOK();
	}

	String getError() const override {
		return result.getError();
	}

	uint16 getErrorCode() const override {
		return result.getErrorCode();
	}

	void setSkipped() override {
		skipped = true;
	}

	JSONSerializationType toJSON() const override {
		JSONSerializationType json;
		json["action"] = getName();

		if (seconds != 0) json["seconds"] = seconds;
		if (!reconnect) json["reconnect"] = reconnect;
		if (idleTimeout != 30) json["idleTimeout"] = idleTimeout;
		if (reconnectDelay != 5) json["reconnectDelay"] = reconnectDelay;
		if (maxReconnectDelay != 300) json["maxReconnectDelay"] = maxReconnectDelay;
		if (maxReconnectAttempts != 0) json["maxReconnectAttempts"] = maxReconnectAttempts;
		if (heartbeatSeconds != 0) json["heartbeatSeconds"] = heartbeatSeconds;
		if (logoutMode != "safe") json["logoutMode"] = logoutMode.toCharArray();

		if (skipped) {
			json["status"] = "skipped";
		} else if (result.isOK()) {
			json["status"] = "ok";
			json["heldSeconds"] = heldMs / 1000;
			json["reconnects"] = reconnects;
		} else {
			json["status"] = "failed";
			json["error"] = result.getError().toCharArray();
			json["errorCode"] = result.getErrorCode();
			json["reconnects"] = reconnects;
		}

		return json;
	}

	String getHelpText() const override {
		return "--stay | --stay-for <s> [--no-reconnect] [--idle-timeout <s>] [--max-reconnect-delay <s>] [--heartbeat <s>]\n"
		       "      Hold the zoned-in character until SIGTERM/SIGINT (or <s> seconds), reconnecting with backoff; then log out";
	}

	static ActionBase* factory() {
		return new StayConnectedAction();
	}
};

// Static registration (runs before main())
static bool _registered_stayConnected =
	(ActionManager::registerAction("stayConnected", StayConnectedAction::factory, StayConnectedAction::fromArgs, StayConnectedAction::fromJSON), true);

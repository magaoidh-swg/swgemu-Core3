/*
 * LogoutCharacterAction.cpp
 *
 * Cleanly logs out from zone server (cleanup action)
 */

#include "client/ActionBase.h"
#include "client/ActionResult.h"
#include "client/ActionManager.h"
#include "client/ClientCore.h"
#include "client/zone/Zone.h"

class LogoutCharacterAction : public ActionBase {
	// Result
	ActionResult result;
	bool skipped;
	bool safeLogoutCompleted;
	int safeLogoutTimeoutSeconds;

public:
	LogoutCharacterAction() :
		skipped(false),
		safeLogoutCompleted(false),
		safeLogoutTimeoutSeconds(45) {
		setLogLevel(Logger::INFO);
		setLoggingName("LogoutCharacter");
	}

	const char* getName() const override {
		return "logoutCharacter";
	}

	bool needsZone() const override {
		return true;  // Requires zone to logout from
	}

	// ===== Static Factories =====

	static Vector<ActionBase*> fromArgs(const Vector<String>& args, int startIndex, int& consumed) {
		Vector<ActionBase*> result;
		consumed = 0;
		// LogoutCharacter has no CLI args - always auto-inserted
		return result;
	}

	static ActionBase* fromJSON(const JSONSerializationType& config) {
		// LogoutCharacter has no configuration
		return new LogoutCharacterAction();
	}

	bool needsCharacter() const override {
		return true;  // Must be zoned in as a character
	}

	void run(ClientCore& core) override {
		if (core.zone == nullptr || !core.zone->isStarted()) {
			// No zone connection, nothing to logout from
			result.setSuccess();
			return;
		}

		// Logout mode: top-level option, else what stayConnected asked for,
		// else the historical behaviour (just disconnect).
		std::string topMode = core.options.get<std::string>("/logoutMode", "");
		String mode = !topMode.empty() ? String(topMode.c_str()) : core.getVar("session/logoutMode", String("disconnect"));

		bool clean = false;

		if (mode == "safe" && core.zone->isConnected() && core.zone->isSceneReady()) {
			clean = safeLogout(core);
			safeLogoutCompleted = clean;
		}

		info() << "Logging out from zone...";

		// Disconnect from zone to stop receiving new packets. If the server
		// sent LogoutMessage first, it treats this disconnect as a logout
		// rather than a link-dead drop.
		core.zone->disconnect();

		// Wait for already-queued tasks to complete processing
		auto taskManager = Core::getTaskManager();
		int maxIterations = 20; // 20 x 50ms = 1 second max

		for (int i = 0; i < maxIterations; i++) {
			int executing = taskManager->getExecutingTaskSize();
			int scheduled = taskManager->getScheduledTaskSize();

			if (executing == 0 && scheduled == 0) {
				info() << "All tasks completed after " << (i * 50) << "ms";
				break;
			}

			Thread::sleep(50);
		}

		info() << "Processed " << core.zone->getZoneClient()->getPacketCount() << " total zone packets";

		result.setSuccess();
		info() << "Logout complete";

		JSONSerializationType ev;
		ev["characterOid"] = core.selectedCharacterOid;
		ev["mode"] = mode.toCharArray();
		ev["safeLogout"] = clean;
		core.emitEvent("loggedOut", ev);
	}

private:
	/**
	 * Do what the real client does for /logout: sit (sitserver), then
	 * logoutserver. The server's LogoutTask counts down 30s while we stay
	 * sitting, then sets the player LOGGINGOUT and sends LogoutMessage.
	 *
	 * @return true if LogoutMessage arrived
	 */
	bool safeLogout(ClientCore& core) {
		Zone* zone = core.zone;

		JSONSerializationType ev;
		ev["characterOid"] = core.selectedCharacterOid;
		ev["mode"] = "safe";
		core.emitEvent("loggingOut", ev);

		info() << "Safe logout: sitting down";

		if (!zone->sendCommand("sitserver")) {
			warning() << "Safe logout: could not send sitserver";
			return false;
		}

		// Posture change must be processed before the logout task checks it
		Thread::sleep(2000);

		info() << "Safe logout: sending logoutserver, waiting up to " << safeLogoutTimeoutSeconds << "s for the server";

		if (!zone->sendCommand("logoutserver")) {
			warning() << "Safe logout: could not send logoutserver";
			return false;
		}

		Time start;

		while (start.miliDifference() < (uint64) safeLogoutTimeoutSeconds * 1000) {
			if (zone->isLogoutReceived()) {
				info() << "Safe logout: server confirmed after " << start.miliDifference() << "ms";
				return true;
			}

			if (!zone->isConnected()) {
				warning() << "Safe logout: connection lost while waiting";
				return false;
			}

			if (ClientCore::stopCount.load() >= 2) {
				warning() << "Safe logout: skipped by a second signal";
				return false;
			}

			Thread::sleep(250);
		}

		warning() << "Safe logout: no LogoutMessage within " << safeLogoutTimeoutSeconds << "s (logout aborted by the server?), disconnecting anyway";
		return false;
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

		if (skipped) {
			json["status"] = "skipped";
		} else if (result.isOK()) {
			json["status"] = "ok";
			json["safeLogout"] = safeLogoutCompleted;
		} else {
			json["status"] = "failed";
			json["error"] = result.getError().toCharArray();
			json["errorCode"] = result.getErrorCode();
		}

		return json;
	}

	String getHelpText() const override {
		return "";  // Auto-inserted, no user-facing options
	}

	// Factory function for static registration
	static ActionBase* factory() {
		return new LogoutCharacterAction();
	}
};

// Static registration (runs before main())
static bool _registered_logoutCharacter =
	(ActionManager::registerAction("logoutCharacter", LogoutCharacterAction::factory, LogoutCharacterAction::fromArgs, LogoutCharacterAction::fromJSON), true);

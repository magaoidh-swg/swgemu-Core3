/*
 * Companion.cpp
 *
 * Events (stdout, with --json-events):
 *
 *   groupInviteHandled  inviterId, inviterName, action (join, decline, ignore),
 *                       reason (leader, notLeader, unknownInviter,
 *                       noLeaderConfigured, autoJoinOff), actionCount?
 *   groupJoined         groupId, leaderId, leaderName, isLeader
 *   groupLeft           groupId, reason (left, removed, disbanded, unknown)
 *
 * The server's group commands, for reference (server/zone/managers/group/
 * GroupManager.cpp): /join takes the pending invite, /decline refuses it,
 * /leavegroup sends "@group:removed" to the one leaving, /disband sends
 * "@group:disbanded" to everyone, and a kick sends "@group:removed" to the
 * kicked member (or "@group:disbanded" if only one would be left).
 */

#include "Companion.h"

#include "client/ClientCore.h"
#include "client/zone/Zone.h"
#include "client/zone/world/WorldState.h"

namespace {
	const uint64 LEAVE_REQUEST_WINDOW_MS = 15000;	// our leavegroup explains a loss this long after
	const uint64 GROUP_MESSAGE_SLACK_MS = 3000;		// the system message may come before the delta
	const uint64 GROUP_REASON_WAIT_MS = 2000;		// wait this long for it after the delta
	const uint64 GROUP_LEADER_WAIT_MS = 3000;		// for the GRUP baseline after joining
	const uint64 INVITER_NAME_WAIT_MS = 5000;		// for the inviter's baselines

	const uint64 STAND_RETRY_MS = 3000;			// re-send /stand while still not upright
	const size_t MAX_MOVE_POINTS = 64;
	const float MAX_MOVE_LENGTH = 500.f;			// metres per moveTo
}

Companion::Companion(ClientCore& core) : Logger("Companion"), mover(core) {
	autoJoin = core.options.get<bool>("/companion/autoJoin", true);
	inviteDelayMs = core.options.get<int>("/companion/inviteDelayMs", 750);

	lastZone = nullptr;
	lastGroupID = 0;
	joinSeenMs = 0;
	lastInviterID = 0;
	lastInviteCounter = 0;
	inviteSeenMs = 0;
	groupLostMs = 0;
	lostGroupID = 0;
	leaveRequestedMs = 0;

	mode = MODE_IDLE;
	standRequestedMs = 0;

	setLogLevel(static_cast<Logger::LogLevel>(ClientCore::getLogLevel()));
}

void Companion::noteLeaveRequested() {
	leaveRequestedMs = System::getMiliTime();
}

void Companion::tick(ClientCore& core) {
	Zone* zone = core.zone;

	if (zone == nullptr || !zone->isSceneReady())
		return;

	WorldState* world = zone->getWorld();

	if (world == nullptr || world->getSelfID() == 0)
		return;

	uint64 now = System::getMiliTime();

	if (zone != lastZone) {
		// A new session (first zone-in or a reconnect): start over without
		// reporting the empty state of the new world as a group loss.
		lastZone = zone;
		lastGroupID = 0;
		joinSeenMs = 0;
		lastInviterID = 0;
		lastInviteCounter = 0;
		inviteSeenMs = 0;
		groupLostMs = 0;
	}

	tickGroup(core, zone, world, now);
	tickMovement(core, zone, world, now);
}

void Companion::tickGroup(ClientCore& core, Zone* zone, WorldState* world, uint64 now) {
	// ===== Invites =====
	uint64 inviteCounter = 0;
	uint64 inviterID = world->getSelfInviterID(&inviteCounter);

	// The counter tells a second invite from the same player from the first
	if (inviterID != lastInviterID || inviteCounter != lastInviteCounter) {
		lastInviterID = inviterID;
		lastInviteCounter = inviteCounter;
		inviteSeenMs = inviterID != 0 ? now : 0;
	}

	if (inviteSeenMs != 0 && now - inviteSeenMs >= (uint64) inviteDelayMs) {
		if (world->getSelfGroupID() != 0) {
			inviteSeenMs = 0; // already grouped; the server will not let us join another
		} else {
			handleInvite(core, zone, world, inviterID, now);
		}
	}

	// ===== Joining and leaving =====
	uint64 groupID = world->getSelfGroupID();

	if (groupID != lastGroupID) {
		if (lastGroupID != 0) {
			groupLostMs = now;
			lostGroupID = lastGroupID;
		}

		lastGroupID = groupID;
		joinSeenMs = groupID != 0 ? now : 0;
	}

	if (joinSeenMs != 0) {
		String leaderName;
		uint64 leaderID = world->getGroupLeader(leaderName);

		if (leaderID != 0 || now - joinSeenMs >= GROUP_LEADER_WAIT_MS) {
			joinSeenMs = 0;

			JSONSerializationType ev;
			ev["groupId"] = groupID;
			ev["leaderId"] = leaderID;
			ev["leaderName"] = leaderName.toCharArray();
			ev["isLeader"] = leaderID != 0 && leaderID == world->getSelfID();
			core.emitEvent("groupJoined", ev);
		}
	}

	if (groupLostMs != 0) {
		String reason;

		if (leaveRequestedMs != 0 && now - leaveRequestedMs <= LEAVE_REQUEST_WINDOW_MS) {
			reason = "left";
		} else {
			String stf = world->getGroupMessageSince(groupLostMs - GROUP_MESSAGE_SLACK_MS);

			if (stf == "group:disbanded")
				reason = "disbanded";
			else if (stf == "group:removed")
				reason = "removed";
			else if (now - groupLostMs >= GROUP_REASON_WAIT_MS)
				reason = "unknown";
		}

		if (!reason.isEmpty()) {
			JSONSerializationType ev;
			ev["groupId"] = lostGroupID;
			ev["reason"] = reason.toCharArray();
			core.emitEvent("groupLeft", ev);

			groupLostMs = 0;
			leaveRequestedMs = 0;
		}
	}
}

void Companion::handleInvite(ClientCore& core, Zone* zone, WorldState* world, uint64 inviterID, uint64 now) {
	String inviterName = world->getObjectName(inviterID);

	if (inviterName.isEmpty() && now - inviteSeenMs < INVITER_NAME_WAIT_MS)
		return; // its baselines may still be on the way

	inviteSeenMs = 0;

	String action, reason;

	if (!autoJoin) {
		action = "ignore";
		reason = "autoJoinOff";
	} else if (world->getLeaderName().isEmpty()) {
		action = "ignore";
		reason = "noLeaderConfigured";
	} else if (inviterName.isEmpty()) {
		action = "decline";
		reason = "unknownInviter";
	} else if (world->isLeaderName(inviterName)) {
		action = "join";
		reason = "leader";
	} else {
		action = "decline";
		reason = "notLeader";
	}

	JSONSerializationType ev;
	ev["inviterId"] = inviterID;
	ev["inviterName"] = inviterName.toCharArray();
	ev["action"] = action.toCharArray();
	ev["reason"] = reason.toCharArray();

	if (action != "ignore")
		ev["actionCount"] = zone->sendCommand(action, UnicodeString(""), 0, "companion");

	info() << "Group invite from " << inviterName << ": " << action << " (" << reason << ")";

	core.emitEvent("groupInviteHandled", ev);
}

// ===== Movement =====

void Companion::tickMovement(ClientCore& core, Zone* zone, WorldState* world, uint64 now) {
	if (mover.hasPath()) {
		uint8 posture = world->getSelfPosture();

		// Move only upright. Sitting, crouched, prone or lying down: stand up
		// first; knocked down, incapacitated or dead: wait.
		if (posture != 0) {
			mover.setHold(true);

			if ((posture == 1 || posture == 2 || posture == 7 || posture == 8) && now - standRequestedMs >= STAND_RETRY_MS) {
				standRequestedMs = now;
				zone->sendCommand("stand", UnicodeString(""), 0, "companion");
			}
		} else {
			mover.setHold(false);
		}
	}

	Mover::TickResult result = mover.tick(core, now);

	if (result.sessionReset && mode != MODE_IDLE)
		finishMove(core, "zoneChanged");

	if (result.corrected) {
		JSONSerializationType ev;
		Mover::addPosition(ev, mover.getPosition());

		JSONSerializationType from;
		Mover::addPosition(from, result.correctedFrom);
		ev["from"] = from;
		ev["distance"] = result.correctionDistance;

		warning() << "Server moved us back " << result.correctionDistance << "m";
		core.emitEvent("positionCorrected", ev);

		if (mode == MODE_MOVETO) {
			mover.clearPath();
			finishMove(core, "corrected");
		}
	}

	if (mode == MODE_MOVETO && !mover.hasPath() && !mover.isMoving())
		finishMove(core, "arrived");
}

bool Companion::moveTo(ClientCore& core, const JSONSerializationType& request, const String& requestId, String& error) {
	Zone* zone = core.zone;
	WorldState* world = zone != nullptr ? zone->getWorld() : nullptr;

	if (world == nullptr || !zone->isSceneReady()) {
		error = "not zoned in";
		return false;
	}

	ObjectPosition from;

	if (mover.isPositionKnown())
		from = mover.getPosition();
	else if (!world->getPosition(world->getSelfID(), from)) {
		error = "own position not known yet";
		return false;
	}

	JSONSerializationType points = JSONSerializationType::array();

	if (request.contains("points") && request["points"].is_array())
		points = request["points"];
	else
		points.push_back(request);

	if (points.empty() || points.size() > MAX_MOVE_POINTS) {
		error = "points must hold 1 to " + String::valueOf((int) MAX_MOVE_POINTS) + " points";
		return false;
	}

	std::deque<Mover::Waypoint> path;
	ObjectPosition previous = from;
	float length = 0;

	for (auto& point : points) {
		bool absolute = point.is_object() && point.contains("x") && point.contains("y") && point["x"].is_number() && point["y"].is_number();
		bool relative = point.is_object() && point.contains("dx") && point.contains("dy") && point["dx"].is_number() && point["dy"].is_number();

		if (!absolute && !relative) {
			error = "each point needs numeric x and y (or dx and dy, relative to the point before)";
			return false;
		}

		ObjectPosition p;
		p.x = absolute ? point["x"].get<float>() : previous.x + point["dx"].get<float>();
		p.y = absolute ? point["y"].get<float>() : previous.y + point["dy"].get<float>();
		p.z = point.contains("z") && point["z"].is_number() ? point["z"].get<float>() : previous.z;
		p.cellID = point.contains("cellId") && point["cellId"].is_number() ? point["cellId"].get<uint64>() : previous.cellID;

		if (p.cellID != 0) {
			// A cell's own position record carries its building as "cell"
			ObjectPosition cell;

			if (!world->getPosition(p.cellID, cell) || cell.cellID == 0) {
				error = "unknown cell " + String::valueOf(p.cellID);
				return false;
			}

			p.buildingID = cell.cellID;
		}

		if (!p.sameFrame(previous)) {
			error = "cannot walk a straight line between outdoors and a building, or between buildings";
			return false;
		}

		length += Mover::distance2d(previous, p);
		path.push_back(Mover::Waypoint(p));
		previous = p;
	}

	if (length > MAX_MOVE_LENGTH) {
		error = "path longer than " + String::valueOf((int) MAX_MOVE_LENGTH) + "m";
		return false;
	}

	if (mode == MODE_MOVETO)
		finishMove(core, "replaced");

	float speed = request.contains("speed") && request["speed"].is_number() ? request["speed"].get<float>() : 0.f;

	mover.setPath(path, speed);
	mode = MODE_MOVETO;
	moveRequestId = requestId;
	moveDestination = previous;

	JSONSerializationType ev;
	ev["mode"] = "moveTo";
	if (!requestId.isEmpty())
		ev["id"] = requestId.toCharArray();
	Mover::addPosition(ev, previous);

	JSONSerializationType start;
	Mover::addPosition(start, from);
	ev["from"] = start;
	ev["points"] = (int) path.size();
	ev["distance"] = length;
	ev["speed"] = speed > 0.f && speed < mover.getMaxSpeed() ? speed : mover.getMaxSpeed();
	core.emitEvent("moveStarted", ev);

	return true;
}

void Companion::stop(ClientCore& core, const String& reason) {
	mover.clearPath();

	if (mode == MODE_MOVETO)
		finishMove(core, reason.toCharArray());
}

void Companion::finishMove(ClientCore& core, const char* result) {
	if (mode == MODE_IDLE)
		return;

	uint64 durationMs = System::getMiliTime() - mover.getPathStartMs();

	JSONSerializationType ev;
	ev["mode"] = "moveTo";
	if (!moveRequestId.isEmpty())
		ev["id"] = moveRequestId.toCharArray();
	ev["result"] = result;
	ev["ok"] = strcmp(result, "arrived") == 0;
	Mover::addPosition(ev, mover.getPosition());

	if (moveDestination.sameFrame(mover.getPosition()))
		ev["distanceToTarget"] = Mover::distance2d(moveDestination, mover.getPosition());

	ev["travelled"] = mover.getTravelled();
	ev["durationMs"] = durationMs;
	ev["updates"] = mover.getUpdatesSent();

	if (durationMs > 0)
		ev["averageSpeed"] = mover.getTravelled() * 1000.f / durationMs;

	core.emitEvent("moveDone", ev);

	mode = MODE_IDLE;
	moveRequestId = "";
}

JSONSerializationType Companion::snapshot(ClientCore& core) {
	JSONSerializationType json;
	json["autoJoin"] = autoJoin;

	Zone* zone = core.zone;
	WorldState* world = zone != nullptr ? zone->getWorld() : nullptr;

	json["leaderName"] = world != nullptr ? world->getLeaderName().toCharArray() : "";
	json["mode"] = mode == MODE_MOVETO ? "moveTo" : "idle";
	json["movement"] = mover.snapshot();

	return json;
}

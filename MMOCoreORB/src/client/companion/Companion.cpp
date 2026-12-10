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
 *   moveStarted         mode "moveTo", id?, x, y, z, cellId (destination), from,
 *                       points, distance, speed
 *   moveDone            mode, id?, result (arrived, stopped, corrected, replaced,
 *                       zoneChanged), ok, x, y, z, cellId, distanceToTarget?,
 *                       travelled, durationMs, updates, averageSpeed
 *   positionCorrected   x, y, z, cellId (where the server put us), from, distance
 *                       (-1 if the frame changed)
 *
 *   followStarted       id?, targetId, targetName, leader, distance
 *   followState         state (waiting, moving, holding, behind), reason?,
 *                       targetId, targetDistance?, trailLength, trailPoints
 *   followStopped       reason (requested, replaced, leaderLost, leaderTeleported,
 *                       zoneChanged, corrected, trailTooLong), targetId,
 *                       x, y, z, cellId, travelled
 *
 *   engagementStarted   targetId, targetName, leaderId, range
 *   engagementStopped   reason (leaderPeace, targetDead, targetLost,
 *                       incapacitated, dead, playerTarget, disabled, peace,
 *                       retarget), targetId, leaderId
 *   vehicleFollow       action (call, mount, riding, dismount, store, stored,
 *                       blocked, leftBehind), reason (leaderMounted,
 *                       leaderDismounted, noVehicle, indoors, combat,
 *                       cannotCall, timeout, cannotMount, leftBehind),
 *                       deviceId, vehicleId, mounted, speed, distance?
 *
 * Ability results are abilityResult events (name, ok, error, errorName,
 * detail, cooldown, actionCount, id). id is "assist" for the rotation and
 * "attack" (or the request id) for the attack command.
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
#include "client/control/ControlChannel.h"

namespace {
	const uint64 LEAVE_REQUEST_WINDOW_MS = 15000;	// our leavegroup explains a loss this long after
	const uint64 GROUP_MESSAGE_SLACK_MS = 3000;		// the system message may come before the delta
	const uint64 GROUP_REASON_WAIT_MS = 2000;		// wait this long for it after the delta
	const uint64 GROUP_LEADER_WAIT_MS = 3000;		// for the GRUP baseline after joining
	const uint64 INVITER_NAME_WAIT_MS = 5000;		// for the inviter's baselines

	const uint64 STAND_RETRY_MS = 3000;			// re-send /stand while still not upright
	const uint64 ABILITY_RESULT_TIMEOUT_MS = 3000;	// some failures never get a CommandQueueRemove
	const size_t MAX_MOVE_POINTS = 64;
	const float MAX_MOVE_LENGTH = 500.f;			// metres per moveTo

	const float TRAIL_MIN_STEP = 0.25f;			// metres between recorded trail points
	const size_t MAX_TRAIL_POINTS = 2000;
	const float TELEPORT_JUMP = 25.f;			// a trail step longer than this was not walked
	const size_t MAX_CORRECTIONS = 3;			// bounced this often...
	const uint64 CORRECTION_WINDOW_MS = 10000;	// ...within this long: give up following
	const uint64 TARGET_MISSING_GRACE_MS = 3000;	// gone this long = lost
	const float FOLLOW_SLACK = 0.5f;			// metres beyond followDistance before we walk
	const uint64 HOLDING_AFTER_MS = 1000;		// standing this long = "holding"
}

Companion::Companion(ClientCore& core) : Logger("Companion"), mover(core) {
	autoJoin = core.options.get<bool>("/companion/autoJoin", true);
	inviteDelayMs = core.options.get<int>("/companion/inviteDelayMs", 750);

	lastZone = nullptr;
	control = nullptr;

	assistEnabled = false;
	assistRange = 0;
	rotationCursor = 0;
	engaged = false;
	engageTarget = 0;
	swung = false;
	holdFire = false;
	assistDriving = false;
	abilityWaiting = false;
	abilitySentMs = 0;
	nextAbilityMs = 0;
	assistDestinationValid = false;
	lookAtSentFor = 0;
	lookAtSentMs = 0;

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

	followDistance = core.options.get<float>("/companion/followDistance", 3.f);
	followFarDistance = core.options.get<float>("/companion/followFarDistance", 40.f);
	followOnJoin = core.options.get<bool>("/companion/followOnJoin", false);
	mountWithLeader = core.options.get<bool>("/companion/mountWithLeader", true);
	mountPhase = MOUNT_IDLE;
	mountActionMs = 0;
	leftBehindReported = false;
	autoVehicle = false;
	holdForVehicle = false;
	returnToVehicle = false;
	mountAttempts = 0;
	pendingMountId = 0;

	if (followDistance < 0.5f)
		followDistance = 0.5f;

	followLeader = true;
	followTargetID = 0;
	followTargetSeen = false;
	lastTrailMs = 0;
	targetMissingMs = 0;
	holdingSinceMs = 0;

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
		engaged = false;
		assistDriving = false;
		abilityWaiting = false;
		holdFire = false;
		assistDestinationValid = false;
		mountPhase = MOUNT_IDLE;
		autoVehicle = false;
		holdForVehicle = false;
		returnToVehicle = false;
		mountAttempts = 0;
		pendingMountId = 0;
		leftBehindReported = false;
		mountBlockReason = "";
	}

	WorldState::CombatView selfView;
	world->getCombatView(world->getSelfID(), selfView);

	float run = selfView.effectiveRunSpeed;
	float mountedSpeed = world->mountRunSpeed(world->getSelfID());

	if (mountedSpeed > run)
		run = mountedSpeed;

	if (run > 0.5f)
		mover.setRunSpeed(run);

	std::vector<CommandNote> notes;
	world->takeCommandNotes(notes);

	if (pendingMountId != 0) {
		if (world->isRiding(world->getSelfID())) {
			pendingMountId = 0;
		} else {
			uint8 posture = world->getSelfPosture();

			if (posture != 0 && posture != 10 && posture != 11) {
				if (now - standRequestedMs >= STAND_RETRY_MS && sendGameCommand(core, zone, "stand", UnicodeString(""), "", "companion", ""))
					standRequestedMs = now;
			} else if (sendGameCommand(core, zone, "mount", UnicodeString(""), String::valueOf(pendingMountId), pendingMountRequest, "mount")) {
				pendingMountId = 0;
			}
		}
	}

	tickGroup(core, zone, world, now);
	tickMount(core, zone, world, now, notes);
	tickAssist(core, zone, world, now, notes);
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

			if (followOnJoin && mode == MODE_IDLE && leaderID != world->getSelfID())
				startFollow(core, true, 0, "");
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

	if (action != "ignore" && !sendGameCommand(core, zone, action, UnicodeString(""), "", "companion", ""))
		return; // queue full: try again next tick, the invite is still pending

	inviteSeenMs = 0;

	info() << "Group invite from " << inviterName << ": " << action << " (" << reason << ")";

	core.emitEvent("groupInviteHandled", ev);
}

// ===== Movement =====

void Companion::tickMovement(ClientCore& core, Zone* zone, WorldState* world, uint64 now) {
	if (mover.hasPath() || holdForVehicle) {
		uint8 posture = world->getSelfPosture();
		bool ridingPosture = posture == 10 || posture == 11;

		// Move upright, or while driving / riding. Sitting, crouched, prone,
		// lying or knocked down: stand first. Incapacitated or dead: wait.
		// Calling a vehicle: hold still so it spawns under us and we can mount.
		if (holdForVehicle || (posture != 0 && !ridingPosture)) {
			mover.setHold(true);

			if (!holdForVehicle && (posture == 1 || posture == 2 || posture == 7 || posture == 8 || posture == 12) && now - standRequestedMs >= STAND_RETRY_MS) {
				if (sendGameCommand(core, zone, "stand", UnicodeString(""), "", "companion", ""))
					standRequestedMs = now;
			}
		} else {
			mover.setHold(false);
		}
	}

	if (mode == MODE_FOLLOW && !assistDriving && !returnToVehicle)
		tickFollow(core, world, now);

	Mover::TickResult result = mover.tick(core, now);

	if (result.sessionReset) {
		if (mode == MODE_MOVETO)
			finishMove(core, "zoneChanged");
		else if (mode == MODE_FOLLOW)
			stopFollow(core, "zoneChanged");
	}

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
		} else if (mode == MODE_FOLLOW) {
			// One bounce: carry on from where the server put us. Bounced
			// again and again: something is wrong, stop.
			recentCorrections.push_back(now);

			while (!recentCorrections.empty() && now - recentCorrections.front() > CORRECTION_WINDOW_MS)
				recentCorrections.pop_front();

			if (recentCorrections.size() >= MAX_CORRECTIONS)
				stopFollow(core, "corrected");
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
	else if (mode == MODE_FOLLOW)
		stopFollow(core, "replaced");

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
	else if (mode == MODE_FOLLOW)
		stopFollow(core, "requested");
}

void Companion::finishMove(ClientCore& core, const char* result) {
	if (mode != MODE_MOVETO)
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

// ===== Follow =====

bool Companion::follow(ClientCore& core, const JSONSerializationType& request, const String& requestId, String& error) {
	Zone* zone = core.zone;
	WorldState* world = zone != nullptr ? zone->getWorld() : nullptr;

	if (world == nullptr || !zone->isSceneReady()) {
		error = "not zoned in";
		return false;
	}

	if (request.contains("distance") && request["distance"].is_number())
		followDistance = Math::max(0.5f, request["distance"].get<float>());

	if (request.contains("mount") && request["mount"].is_boolean())
		mountWithLeader = request["mount"].get<bool>();

	String spec = request.contains("target") && request["target"].is_string() ? String(request["target"].get<std::string>().c_str()).trim() : String("leader");
	bool leader = spec.isEmpty() || spec == "leader";
	uint64 targetID = 0;

	if (leader) {
		if (world->getLeaderID() == 0 && world->getLeaderName().isEmpty()) {
			error = "no leader: set one with setLeader or join a group";
			return false;
		}
	} else if (!world->resolveTarget(spec, targetID) || targetID == 0 || targetID == world->getSelfID()) {
		error = "unknown target: " + spec;
		return false;
	}

	if (mode == MODE_MOVETO)
		finishMove(core, "replaced");
	else if (mode == MODE_FOLLOW)
		stopFollow(core, "replaced");

	startFollow(core, leader, targetID, requestId);
	return true;
}

void Companion::startFollow(ClientCore& core, bool leader, uint64 targetID, const String& requestId) {
	mover.clearPath();
	mover.setStopShort(followDistance);
	mover.setStopOnArrival(false);

	mode = MODE_FOLLOW;
	followLeader = leader;
	followTargetID = targetID;
	followTargetSeen = false;
	followState = "";
	followStateReason = "";
	lastTrailMs = 0;
	targetMissingMs = 0;
	holdingSinceMs = 0;
	recentCorrections.clear();

	WorldState* world = core.zone != nullptr ? core.zone->getWorld() : nullptr;
	uint64 id = leader && world != nullptr ? world->getLeaderID() : targetID;

	JSONSerializationType ev;
	if (!requestId.isEmpty())
		ev["id"] = requestId.toCharArray();
	ev["targetId"] = id;
	ev["targetName"] = world != nullptr ? world->getObjectName(id).toCharArray() : "";
	ev["leader"] = leader;
	ev["distance"] = followDistance;
	core.emitEvent("followStarted", ev);
}

void Companion::tickFollow(ClientCore& core, WorldState* world, uint64 now) {
	uint64 targetID = followLeader ? world->getLeaderID() : followTargetID;

	if (targetID == 0 || !world->isPresent(targetID)) {
		// Out of range, on another planet or logged off: we only know it is
		// gone. The server also destroys and re-creates an object at times
		// (a relog, a zone-in), so give it a moment to come back.
		if (!followTargetSeen) {
			setFollowState(core, world, "waiting", "notInRange", targetID, nullptr);
		} else if (targetMissingMs == 0) {
			targetMissingMs = now;
		} else if (now - targetMissingMs >= TARGET_MISSING_GRACE_MS) {
			stopFollow(core, "leaderLost");
		}

		return;
	}

	targetMissingMs = 0;

	ObjectPosition target;

	if (!world->getPosition(targetID, target))
		return;

	if (!mover.isPositionKnown())
		return; // the mover learns our position on its first tick

	const ObjectPosition& self = mover.getPosition();

	if (!mover.hasPath()) {
		// Start (or start again) from where the target stands now. Without a
		// trail we can only go there in a straight line, so it must be in our
		// frame: same building, or both outdoors.
		if (!target.sameFrame(self)) {
			setFollowState(core, world, "waiting", "differentFrame", targetID, &target);
			return;
		}

		followTargetSeen = true;
		mover.appendWaypoint(Mover::Waypoint(target));
		lastTrailPoint = target;
		lastTrailMs = now;
	} else {
		followTargetSeen = true;

		bool frameChange = !target.sameFrame(lastTrailPoint);
		bool cellChange = target.cellID != lastTrailPoint.cellID;
		float step = frameChange ? 0.f : Mover::distance2d(target, lastTrailPoint);

		if (step > TELEPORT_JUMP) {
			stopFollow(core, "leaderTeleported");
			return;
		}

		if (frameChange || cellChange || step >= TRAIL_MIN_STEP) {
			uint32 hopMs = frameChange ? (uint32) (now - lastTrailMs) : 0;

			mover.appendWaypoint(Mover::Waypoint(target, hopMs));
			lastTrailPoint = target;
			lastTrailMs = now;
		}
	}

	if (mover.getPathSize() > MAX_TRAIL_POINTS) {
		stopFollow(core, "trailTooLong");
		return;
	}

	// Close enough in a straight line: no need to walk the rest of the trail
	// (the target may have walked in a circle). Keep its position as the
	// start of the trail to come.
	if (target.sameFrame(self) && Mover::distance2d(target, self) <= followDistance)
		mover.trimPath(true);

	float trail = mover.getRemainingLength();

	if (trail > followFarDistance) {
		holdingSinceMs = 0;
		setFollowState(core, world, "behind", "", targetID, &target);
	} else if (mover.isMoving() || trail > followDistance + FOLLOW_SLACK) {
		holdingSinceMs = 0;
		setFollowState(core, world, "moving", "", targetID, &target);
	} else if (holdingSinceMs == 0) {
		holdingSinceMs = now; // a pause between two of the leader's steps is not a stop
	} else if (now - holdingSinceMs >= HOLDING_AFTER_MS) {
		setFollowState(core, world, "holding", "", targetID, &target);
	}
}

void Companion::setFollowState(ClientCore& core, WorldState* world, const char* state, const char* reason, uint64 targetID, const ObjectPosition* targetPos) {
	if (followState == state && followStateReason == reason)
		return;

	followState = state;
	followStateReason = reason;

	JSONSerializationType ev;
	ev["state"] = state;
	if (reason[0] != 0)
		ev["reason"] = reason;
	ev["targetId"] = targetID;

	if (targetPos != nullptr && mover.isPositionKnown() && targetPos->sameFrame(mover.getPosition()))
		ev["targetDistance"] = Mover::distance2d(*targetPos, mover.getPosition());

	ev["trailLength"] = mover.getRemainingLength();
	ev["trailPoints"] = (int) mover.getPathSize();
	core.emitEvent("followState", ev);
}

void Companion::stopFollow(ClientCore& core, const char* reason) {
	if (mode != MODE_FOLLOW)
		return;

	mover.clearPath();
	mover.setStopShort(0);

	JSONSerializationType ev;
	ev["reason"] = reason;
	ev["targetId"] = followLeader && core.zone != nullptr ? core.zone->getWorld()->getLeaderID() : followTargetID;

	if (mover.isPositionKnown())
		Mover::addPosition(ev, mover.getPosition());

	ev["travelled"] = mover.getTravelled();

	info() << "Stopped following: " << reason;
	core.emitEvent("followStopped", ev);

	mode = MODE_IDLE;
	followState = "";
	followStateReason = "";
}

bool Companion::sendGameCommand(ClientCore& core, Zone* zone, const String& name, const UnicodeString& arguments, const String& target, const String& requestId, const String& via) {
	if (control != nullptr)
		return control->enqueueCommand(name, arguments, target, requestId, via);

	if (zone == nullptr)
		return false;

	uint64 targetID = 0;

	if (!target.isEmpty()) {
		WorldState* world = zone->getWorld();

		if (world == nullptr || !world->resolveTarget(target, targetID))
			return false;
	}

	return zone->sendCommand(name, arguments, targetID, requestId) != 0;
}

bool Companion::setAssist(const JSONSerializationType& request, String& error) {
	bool turningOff = request.contains("on") && request["on"].is_boolean() && !request["on"].get<bool>();

	if (turningOff) {
		assistEnabled = false;
		return true;
	}

	if (request.contains("range") && request["range"].is_number())
		assistRange = Math::max(0.f, request["range"].get<float>());

	if (request.contains("rotation")) {
		if (!request["rotation"].is_array() || request["rotation"].empty()) {
			error = "rotation is empty";
			return false;
		}

		std::vector<Ability> next;

		for (auto& entry : request["rotation"]) {
			if (!entry.is_object()) {
				error = "rotation entries must be objects";
				return false;
			}

			Ability ability;
			ability.name = String(entry.value("name", std::string()).c_str()).trim().toLowerCase();

			if (ability.name.isEmpty() || ability.name.indexOf(' ') != -1) {
				error = "rotation ability needs a single command name";
				return false;
			}

			ability.args = String(entry.value("args", std::string()).c_str());
			ability.minIntervalMs = entry.value("minIntervalMs", 0);

			if (ability.minIntervalMs < 0)
				ability.minIntervalMs = 0;

			next.push_back(ability);
		}

		rotation.swap(next);
		rotationCursor = 0;
	}

	if (rotation.empty()) {
		error = "rotation is empty";
		return false;
	}

	assistEnabled = true;
	holdFire = false;
	return true;
}

void Companion::notePeace() {
	holdFire = true;
}

void Companion::mountWhenReady(uint64 vehicleId, const String& requestId) {
	pendingMountId = vehicleId;
	pendingMountRequest = requestId;
}

float Companion::assistStopRange(const WorldState::CombatView& self) const {
	float weapon = self.weaponMaxRange;
	float stop = 3.f;

	if (weapon > 1.f) {
		stop = self.weaponIdealRange > 1.f ? self.weaponIdealRange : Math::max(0.5f, weapon - 0.5f);

		// Stay a metre inside max. Stopping on the weapon's max range misses
		// once positions are truncated to the transform's 1/4 m.
		if (stop > weapon - 1.f)
			stop = Math::max(0.5f, weapon - 1.f);
	}

	if (assistRange > 0.f) {
		stop = assistRange;

		if (weapon > 1.f)
			stop = Math::min(stop, Math::max(0.5f, weapon - 0.25f));
	}

	return stop;
}

void Companion::stopEngagement(ClientCore& core, Zone* zone, const char* reason, bool sendPeace) {
	if (!engaged)
		return;

	uint64 target = engageTarget;
	WorldState* world = zone != nullptr ? zone->getWorld() : nullptr;
	uint64 leader = world != nullptr ? world->getLeaderID() : 0;

	if (sendPeace && swung && zone != nullptr)
		sendGameCommand(core, zone, "peace", UnicodeString(""), "", "companion", "assist");

	engaged = false;
	engageTarget = 0;
	swung = false;
	abilityWaiting = false;
	assistDriving = false;
	assistDestinationValid = false;
	mover.clearPath();

	if (mode == MODE_FOLLOW) {
		mover.setStopShort(followDistance);
		mover.setStopOnArrival(false);
	} else {
		mover.setStopShort(0);
	}

	JSONSerializationType ev;
	ev["reason"] = reason;
	ev["targetId"] = target;
	ev["leaderId"] = leader;
	core.emitEvent("engagementStopped", ev);
}

void Companion::tickAssist(ClientCore& core, Zone* zone, WorldState* world, uint64 now, const std::vector<CommandNote>& notes) {
	assistDriving = false;

	if (!assistEnabled) {
		if (engaged)
			stopEngagement(core, zone, "disabled", false);

		return;
	}

	for (auto& note : notes) {
		if (note.requestId != "assist")
			continue;

		abilityWaiting = false;

		for (auto& ability : rotation) {
			if (ability.name != note.command)
				continue;

			uint64 waitMs = note.ok && note.cooldown > 0.f ? (uint64) (note.cooldown * 1000.f) : 0;

			if ((uint64) ability.minIntervalMs > waitMs)
				waitMs = (uint64) ability.minIntervalMs;

			uint64 ready = now + waitMs;

			if (ready > ability.nextReadyMs)
				ability.nextReadyMs = ready;

			if (note.ok && ready > nextAbilityMs)
				nextAbilityMs = ready;
		}
	}

	if (abilityWaiting && now - abilitySentMs >= ABILITY_RESULT_TIMEOUT_MS)
		abilityWaiting = false;

	if (holdFire) {
		if (engaged)
			stopEngagement(core, zone, "peace", false);

		WorldState::CombatView leader;

		if (world->getCombatView(world->getLeaderID(), leader) && !leader.inCombat)
			holdFire = false;
		else
			return;
	}

	uint64 leaderID = world->getLeaderID();
	WorldState::CombatView self;
	WorldState::CombatView leader;
	WorldState::CombatView foe;
	world->getCombatView(world->getSelfID(), self);
	bool haveLeader = world->getCombatView(leaderID, leader);

	if (engaged) {
		const char* stop = nullptr;

		if (!self.present)
			stop = "targetLost";
		else if (!self.alive || self.posture == 13 || self.posture == 14)
			stop = self.posture == 14 ? "dead" : "incapacitated";
		else if (!haveLeader || !leader.inCombat)
			stop = "leaderPeace";
		else if (!world->getCombatView(leader.targetID, foe) || !foe.present)
			stop = "targetLost";
		else if (!foe.alive || foe.posture == 14)
			stop = "targetDead";
		else if (foe.player)
			stop = "playerTarget";
		else if (leader.targetID != engageTarget)
			stopEngagement(core, zone, "retarget", false);

		if (stop != nullptr) {
			bool peace = swung && self.alive && self.posture != 13 && self.posture != 14;
			stopEngagement(core, zone, stop, peace);
			return;
		}
	}

	bool leaderFighting = haveLeader && leader.inCombat && leader.targetID != 0 && leader.targetID != world->getSelfID();

	if (!leaderFighting || !world->getCombatView(leader.targetID, foe) || !foe.present || !foe.alive || foe.player)
		return;

	float range = assistStopRange(self);

	if (!engaged) {
		engaged = true;
		engageTarget = leader.targetID;
		swung = false;

		JSONSerializationType ev;
		ev["targetId"] = engageTarget;
		ev["targetName"] = world->getObjectName(engageTarget).toCharArray();
		ev["leaderId"] = leaderID;
		ev["range"] = range;
		core.emitEvent("engagementStarted", ev);
	}

	assistDriving = true;

	if (mode == MODE_MOVETO)
		finishMove(core, "replaced");

	ObjectPosition foePos;

	if (mover.isPositionKnown() && world->getPosition(engageTarget, foePos)) {
		const ObjectPosition& selfPos = mover.getPosition();

		if (selfPos.sameFrame(foePos)) {
			float dist = Mover::distance2d(selfPos, foePos);
			bool foeMoved = !assistDestinationValid || !assistDestination.sameFrame(foePos) || Mover::distance2d(assistDestination, foePos) > 1.5f;

			if (dist > range + 0.75f && (!mover.hasPath() || foeMoved)) {
				std::deque<Mover::Waypoint> path;
				path.push_back(Mover::Waypoint(foePos));
				mover.setPath(path, 0, range);
				assistDestination = foePos;
				assistDestinationValid = true;
			} else if (dist <= range + 0.75f) {
				mover.clearPath();
				assistDestinationValid = false;
			}
		}
	}

	if (self.posture != 0)
		return;

	ObjectPosition selfPos;
	bool inRange = false;

	if (mover.isPositionKnown() && world->getPosition(engageTarget, foePos)) {
		selfPos = mover.getPosition();

		if (selfPos.sameFrame(foePos))
			inRange = Mover::distance2d(selfPos, foePos) <= range + 0.75f;
	}

	if (!inRange)
		return;

	if (control != nullptr && control->queued() > 0)
		return;

	if (abilityWaiting || now < nextAbilityMs)
		return;

	// The ability packet carries the target id. The look-at update is so the
	// rest of the client (and other players) see who we are fighting. Send
	// it once, then swing even if the CREO6 echo has not come back yet.
	if (self.targetID != engageTarget && (lookAtSentFor != engageTarget || now - lookAtSentMs >= 2000)) {
		bool sent = false;

		if (control != nullptr)
			sent = control->enqueueTarget(engageTarget, "assist", "assist");
		else
			sent = zone->sendTargetUpdate(engageTarget);

		if (sent) {
			lookAtSentFor = engageTarget;
			lookAtSentMs = now;
			return;
		}
	}

	if (rotation.empty())
		return;

	int count = (int) rotation.size();

	for (int n = 0; n < count; ++n) {
		int index = (rotationCursor + n) % count;
		Ability& ability = rotation[index];

		if (now < ability.nextReadyMs)
			continue;

		UnicodeString args(ability.args.toCharArray());

		if (!sendGameCommand(core, zone, ability.name, args, String::valueOf(engageTarget), "assist", "assist"))
			return;

		rotationCursor = (index + 1) % count;

		if (ability.minIntervalMs > 0)
			ability.nextReadyMs = now + (uint64) ability.minIntervalMs;

		abilityWaiting = true;
		abilitySentMs = now;
		swung = true;
		return;
	}
}

const char* Companion::mountPhaseName() const {
	switch (mountPhase) {
	case MOUNT_CALLING: return "calling";
	case MOUNT_MOUNTING: return "mounting";
	case MOUNT_RIDING: return "riding";
	case MOUNT_DISMOUNTING: return "dismounting";
	case MOUNT_STORING: return "storing";
	case MOUNT_BLOCKED: return "blocked";
	default: return "idle";
	}
}

void Companion::emitVehicleFollow(ClientCore& core, const char* action, const char* reason, const WorldState::VehicleView& self, float distance) {
	JSONSerializationType ev;
	ev["action"] = action;
	ev["reason"] = reason;
	ev["deviceId"] = self.deviceId;
	ev["vehicleId"] = self.vehicleId;
	ev["mounted"] = self.mounted;
	ev["speed"] = self.speed;

	if (distance >= 0.f)
		ev["distance"] = distance;

	core.emitEvent("vehicleFollow", ev);
}

void Companion::tickMount(ClientCore& core, Zone* zone, WorldState* world, uint64 now, const std::vector<CommandNote>& notes) {
	holdForVehicle = false;

	if (!mountWithLeader) {
		autoVehicle = false;
		mountPhase = MOUNT_IDLE;
		return;
	}

	const uint8 RADIAL_GENERATE = 60;
	const uint8 RADIAL_STORE = 61;
	const uint64 MOUNT_COOLDOWN_MS = 2200;
	const uint64 CALL_TIMEOUT_MS = 20000;

	WorldState::VehicleView self;
	world->getOwnVehicle(self);

	uint64 leaderID = followLeader ? world->getLeaderID() : 0;
	bool leaderMounted = leaderID != 0 && world->isRiding(leaderID);
	bool following = mode == MODE_FOLLOW && followLeader;

	bool sawMountResult = false;
	bool mountFailed = false;

	for (const CommandNote& note : notes) {
		if (note.command != "mount")
			continue;

		sawMountResult = true;

		if (!note.ok && mountPhase == MOUNT_MOUNTING) {
			mountFailed = true;
			++mountAttempts;
		}
	}

	auto blocked = [&](const char* reason) {
		if (mountPhase != MOUNT_BLOCKED || mountBlockReason != reason)
			emitVehicleFollow(core, "blocked", reason, self, -1.f);

		mountPhase = MOUNT_BLOCKED;
		mountBlockReason = reason;
		holdForVehicle = false;
	};

	if (mountPhase == MOUNT_BLOCKED) {
		bool cleared = false;

		if (mountBlockReason == "combat" && !self.inCombat)
			cleared = true;
		else if (mountBlockReason == "indoors" && !self.indoors)
			cleared = true;
		else if (!leaderMounted)
			cleared = true;

		if (cleared) {
			mountPhase = MOUNT_IDLE;
			mountBlockReason = "";
			mountAttempts = 0;
		}
	}

	if (following && leaderMounted && mover.isPositionKnown()) {
		ObjectPosition leaderPos;

		if (world->getPosition(leaderID, leaderPos) && leaderPos.sameFrame(mover.getPosition())) {
			float distance = Mover::distance2d(leaderPos, mover.getPosition());

			if (!self.mounted && distance > followFarDistance && !leftBehindReported) {
				emitVehicleFollow(core, "leftBehind", "leftBehind", self, distance);
				leftBehindReported = true;
			} else if (self.mounted || distance < followFarDistance * 0.5f) {
				leftBehindReported = false;
			}
		}
	}

	if (leaderMounted && self.mounted)
		autoVehicle = true;

	bool manage = following || autoVehicle;

	if (!manage) {
		if (!self.mounted && self.vehicleId == 0 && !self.called)
			mountPhase = MOUNT_IDLE;

		return;
	}

	if (leaderMounted) {
		if (self.mounted) {
			holdForVehicle = false;

			if (mountPhase != MOUNT_RIDING) {
				returnToVehicle = false;
				mover.clearPath();

				if (mode == MODE_FOLLOW) {
					mover.setStopOnArrival(false);
					mover.setStopShort(followDistance);
				}

				emitVehicleFollow(core, "riding", "leaderMounted", self, -1.f);
				mountPhase = MOUNT_RIDING;
				mountAttempts = 0;
			}

			return;
		}

		if (mountPhase == MOUNT_BLOCKED)
			return;

		if (!self.haveDevice && self.vehicleId == 0) {
			blocked("noVehicle");
			return;
		}

		if (self.indoors) {
			blocked("indoors");
			return;
		}

		if (self.inCombat) {
			blocked("combat");
			return;
		}

		if (self.vehicleId == 0) {
			String pet = world->getPetMessageSince(mountActionMs);

			if (mountPhase == MOUNT_CALLING && (pet.indexOf("cant_call") != -1 || pet.indexOf("has_max") != -1)) {
				blocked("cannotCall");
				return;
			}

			if (mountPhase == MOUNT_CALLING && now - mountActionMs >= CALL_TIMEOUT_MS) {
				blocked("timeout");
				return;
			}

			// Status can flip to called before the creature baselines arrive.
			if (mountPhase != MOUNT_CALLING && !self.called) {
				if (self.deviceId != 0 && zone->sendObjectMenuSelect(self.deviceId, RADIAL_GENERATE)) {
					mountPhase = MOUNT_CALLING;
					mountActionMs = now;
					autoVehicle = true;
					emitVehicleFollow(core, "call", "leaderMounted", self, -1.f);
				}
			}

			holdForVehicle = mountPhase == MOUNT_CALLING;
			return;
		}

		float gap = 0.f;
		bool close = true;

		if (mover.isPositionKnown()) {
			ObjectPosition vehiclePos;

			if (world->getPosition(self.vehicleId, vehiclePos) && vehiclePos.sameFrame(mover.getPosition())) {
				gap = Mover::distance2d(vehiclePos, mover.getPosition());
				close = gap <= 6.f;
			}
		}

		if (!close) {
			holdForVehicle = false;

			if (!returnToVehicle) {
				ObjectPosition vehiclePos;

				if (world->getPosition(self.vehicleId, vehiclePos)) {
					std::deque<Mover::Waypoint> path;
					path.push_back(Mover::Waypoint(vehiclePos));
					mover.setPath(path, 0, 1.f);
					returnToVehicle = true;
				}
			}

			return;
		}

		if (returnToVehicle) {
			returnToVehicle = false;
			mover.clearPath();

			if (mode == MODE_FOLLOW) {
				mover.setStopOnArrival(false);
				mover.setStopShort(followDistance);
			}
		}

		// A second /mount while the first one succeeded dismounts. Wait for the
		// state bit unless the command failed or never answered.
		bool waiting = mountPhase == MOUNT_MOUNTING && !mountFailed && !sawMountResult && now - mountActionMs < 8000;

		if (waiting) {
			holdForVehicle = true;
			return;
		}

		uint8 posture = world->getSelfPosture();

		if (posture != 0 && posture != 10 && posture != 11) {
			if (now - standRequestedMs >= STAND_RETRY_MS && sendGameCommand(core, zone, "stand", UnicodeString(""), "", "companion", ""))
				standRequestedMs = now;

			holdForVehicle = true;
			return;
		}

		if (mountAttempts >= 3) {
			blocked("cannotMount");
			return;
		}

		bool due = mountPhase != MOUNT_MOUNTING || mountFailed || now - mountActionMs >= 8000;

		if (due && (mountPhase != MOUNT_MOUNTING || now - mountActionMs >= MOUNT_COOLDOWN_MS)) {
			if (sendGameCommand(core, zone, "mount", UnicodeString(""), String::valueOf(self.vehicleId), "companion", "mount")) {
				mountPhase = MOUNT_MOUNTING;
				mountActionMs = now;
				autoVehicle = true;
				emitVehicleFollow(core, "mount", "leaderMounted", self, gap);
			}
		}

		holdForVehicle = true;
		return;
	}

	// Leader is on foot. Put away a vehicle we took out to follow.
	leftBehindReported = false;

	if (!autoVehicle) {
		if (mountPhase != MOUNT_BLOCKED)
			mountPhase = MOUNT_IDLE;

		return;
	}

	if (self.mounted) {
		if (mountPhase != MOUNT_DISMOUNTING || now - mountActionMs >= MOUNT_COOLDOWN_MS) {
			if (sendGameCommand(core, zone, "dismount", UnicodeString(""), "", "companion", "dismount")) {
				mountPhase = MOUNT_DISMOUNTING;
				mountActionMs = now;
				emitVehicleFollow(core, "dismount", "leaderDismounted", self, -1.f);
			}
		}

		return;
	}

	if (mountPhase == MOUNT_DISMOUNTING && now - mountActionMs < MOUNT_COOLDOWN_MS)
		return;

	if (self.called || self.vehicleId != 0) {
		if (self.deviceId != 0 && (mountPhase != MOUNT_STORING || now - mountActionMs >= 3000)) {
			if (zone->sendObjectMenuSelect(self.deviceId, RADIAL_STORE)) {
				mountPhase = MOUNT_STORING;
				mountActionMs = now;
				emitVehicleFollow(core, "store", "leaderDismounted", self, -1.f);
			}
		}

		return;
	}

	if (mountPhase != MOUNT_IDLE) {
		emitVehicleFollow(core, "stored", "leaderDismounted", self, -1.f);
		mountPhase = MOUNT_IDLE;
		mountBlockReason = "";
		mountAttempts = 0;
	}

	autoVehicle = false;
}

JSONSerializationType Companion::snapshot(ClientCore& core) {
	JSONSerializationType json;
	json["autoJoin"] = autoJoin;
	json["assist"] = assistEnabled;
	json["mountWithLeader"] = mountWithLeader;
	json["mountPhase"] = mountPhaseName();

	if (assistEnabled) {
		JSONSerializationType assist;
		assist["range"] = assistRange;
		assist["engaged"] = engaged;
		assist["targetId"] = engageTarget;
		assist["holdFire"] = holdFire;
		json["assistState"] = assist;
	}

	Zone* zone = core.zone;
	WorldState* world = zone != nullptr ? zone->getWorld() : nullptr;

	json["leaderName"] = world != nullptr ? world->getLeaderName().toCharArray() : "";
	json["mode"] = mode == MODE_MOVETO ? "moveTo" : (mode == MODE_FOLLOW ? "follow" : "idle");

	if (mode == MODE_FOLLOW) {
		JSONSerializationType f;
		f["state"] = followState.toCharArray();
		f["leader"] = followLeader;
		f["targetId"] = followLeader && world != nullptr ? world->getLeaderID() : followTargetID;
		f["distance"] = followDistance;
		json["follow"] = f;
	}

	json["movement"] = mover.snapshot();

	return json;
}

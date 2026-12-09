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
}

Companion::Companion(ClientCore& core) : Logger("Companion") {
	autoJoin = core.options.get<bool>("/companion/autoJoin", true);
	inviteDelayMs = core.options.get<int>("/companion/inviteDelayMs", 750);

	lastZone = nullptr;
	lastGroupID = 0;
	joinSeenMs = 0;
	lastInviterID = 0;
	inviteSeenMs = 0;
	groupLostMs = 0;
	lostGroupID = 0;
	leaveRequestedMs = 0;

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
		inviteSeenMs = 0;
		groupLostMs = 0;
	}

	tickGroup(core, zone, world, now);
}

void Companion::tickGroup(ClientCore& core, Zone* zone, WorldState* world, uint64 now) {
	// ===== Invites =====
	uint64 inviterID = world->getSelfInviterID();

	if (inviterID != lastInviterID) {
		lastInviterID = inviterID;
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

JSONSerializationType Companion::snapshot(ClientCore& core) {
	JSONSerializationType json;
	json["autoJoin"] = autoJoin;

	Zone* zone = core.zone;
	WorldState* world = zone != nullptr ? zone->getWorld() : nullptr;

	json["leaderName"] = world != nullptr ? world->getLeaderName().toCharArray() : "";

	return json;
}

/*
 * Companion.h
 *
 * Henchman behaviour on top of the world model: joins the configured
 * leader's group on invite, reports when it leaves the group, and moves
 * the character (moveTo) through a Mover.
 *
 * Ticked from the stayConnected loop on the session thread. It outlives
 * the Zone (reconnects create a new one), so it keeps no pointers into it
 * between ticks.
 *
 * Options (top-level "companion" object):
 *   "autoJoin": true      accept a group invite from the leader ("leader" option
 *                         or setLeader), decline invites from anyone else
 *   "inviteDelayMs": 750  wait this long after an invite before answering
 * and "movement" (see Mover.h).
 *
 * Events: groupInviteHandled, groupJoined, groupLeft, moveStarted, moveDone,
 * positionCorrected (see Companion.cpp).
 */

#ifndef COMPANION_H_
#define COMPANION_H_

#include "engine/engine.h"
#include "engine/util/JSONSerializationType.h"

#include "Mover.h"

class ClientCore;
class Zone;
class WorldState;

class Companion : public Logger {
public:
	enum Mode {
		MODE_IDLE,
		MODE_MOVETO,
	};

private:
	// Settings
	bool autoJoin;
	int inviteDelayMs;

	Zone* lastZone;		// compared only, to notice a new session

	// Group tracking
	uint64 lastGroupID;
	uint64 joinSeenMs;		// groupJoined waits for the group's members
	uint64 lastInviterID;
	uint64 lastInviteCounter;
	uint64 inviteSeenMs;		// when lastInviterID was first seen, 0 = handled
	uint64 groupLostMs;		// when our group id went to 0, 0 = not pending
	uint64 lostGroupID;
	uint64 leaveRequestedMs;	// we sent leavegroup ourselves

	// Movement
	Mover mover;
	Mode mode;
	String moveRequestId;
	ObjectPosition moveDestination;
	uint64 standRequestedMs;

public:
	Companion(ClientCore& core);

	/** Call from the session loop (every 50ms or so) after WorldState::tick(). */
	void tick(ClientCore& core);

	/** We asked to leave the group, so the next groupLeft is ours. */
	void noteLeaveRequested();

	void setAutoJoin(bool enabled) {
		autoJoin = enabled;
	}

	/**
	 * The moveTo control request: {"x","y","z"?,"cellId"?} or
	 * {"points":[{"x","y","z"?,"cellId"?},...]} ("dx","dy" instead of x and y
	 * are relative to the point before), plus "speed"? (m/s, capped
	 * at the maximum). Walks a straight line to each point in turn; no
	 * pathfinding. A missing cellId means the cell we are in (0 outdoors), a
	 * missing z the z of the point before. Every point must be in the same
	 * frame as the one before it: all outdoors, or all in cells of one
	 * building we know.
	 *
	 * @return false (with error set) if the request cannot be done
	 */
	bool moveTo(ClientCore& core, const JSONSerializationType& request, const String& requestId, String& error);

	/** Stop moving (moveTo) and say why. */
	void stop(ClientCore& core, const String& reason);

	/** The "companion" part of the state event. */
	JSONSerializationType snapshot(ClientCore& core);

private:
	void tickGroup(ClientCore& core, Zone* zone, WorldState* world, uint64 now);
	void handleInvite(ClientCore& core, Zone* zone, WorldState* world, uint64 inviterID, uint64 now);

	void tickMovement(ClientCore& core, Zone* zone, WorldState* world, uint64 now);
	void finishMove(ClientCore& core, const char* result);
};

#endif /* COMPANION_H_ */

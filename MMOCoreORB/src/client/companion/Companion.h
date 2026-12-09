/*
 * Companion.h
 *
 * Henchman behaviour on top of the world model: joins the configured
 * leader's group on invite and reports when it leaves the group.
 *
 * Ticked from the stayConnected loop on the session thread. It outlives
 * the Zone (reconnects create a new one), so it keeps no pointers into it
 * between ticks.
 *
 * Options (top-level "companion" object):
 *   "autoJoin": true      accept a group invite from the leader ("leader" option
 *                         or setLeader), decline invites from anyone else
 *   "inviteDelayMs": 750  wait this long after an invite before answering
 *
 * Events: groupInviteHandled, groupJoined, groupLeft (see Companion.cpp).
 */

#ifndef COMPANION_H_
#define COMPANION_H_

#include "engine/engine.h"
#include "engine/util/JSONSerializationType.h"

class ClientCore;
class Zone;
class WorldState;

class Companion : public Logger {
	// Settings
	bool autoJoin;
	int inviteDelayMs;

	Zone* lastZone;		// compared only, to notice a new session

	// Group tracking
	uint64 lastGroupID;
	uint64 joinSeenMs;		// groupJoined waits for the group's members
	uint64 lastInviterID;
	uint64 inviteSeenMs;		// when lastInviterID was first seen, 0 = handled
	uint64 groupLostMs;		// when our group id went to 0, 0 = not pending
	uint64 lostGroupID;
	uint64 leaveRequestedMs;	// we sent leavegroup ourselves

public:
	Companion(ClientCore& core);

	/** Call from the session loop (every 50ms or so) after WorldState::tick(). */
	void tick(ClientCore& core);

	/** We asked to leave the group, so the next groupLeft is ours. */
	void noteLeaveRequested();

	void setAutoJoin(bool enabled) {
		autoJoin = enabled;
	}

	/** The "companion" part of the state event. */
	JSONSerializationType snapshot(ClientCore& core);

private:
	void tickGroup(ClientCore& core, Zone* zone, WorldState* world, uint64 now);
	void handleInvite(ClientCore& core, Zone* zone, WorldState* world, uint64 inviterID, uint64 now);
};

#endif /* COMPANION_H_ */

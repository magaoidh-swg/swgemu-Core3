/*
 * Mover.h
 *
 * Moves our own creature along a list of waypoints by sending the
 * DataTransform / DataTransformWithParent updates the real client sends,
 * paced so the server's checks accept them:
 *
 *  - one update every updateMs (default 350, at least 250): the server
 *    ignores updates less than 200ms apart (Transform::MIN_DELTA);
 *  - timestamps from our own clock, always rising (the server resets its
 *    copy to 0 at zone-in and after a teleport), 350-399ms apart while
 *    moving: with closer updates the server relays an extrapolated position
 *    (Transform::predictPosition) that overshoots corners by metres;
 *  - the movement counter rises with every update;
 *  - the distance covered never exceeds speed * time, and speed is
 *    runSpeed * speedFactor. checkSpeedHackTests compares the distance from
 *    the last validated position (refreshed at most once a second, by server
 *    clock) with runSpeed * 1.05..1.10, so the default factor of 0.9 leaves
 *    room for ~150ms of network jitter;
 *  - after the server moves us (DataTransform to our own creature: bounce-
 *    back, teleport) we take its position and send a TeleportAck, without
 *    which it ignores everything we send.
 *
 * Height: the client has no terrain or floor data. Outdoors the server snaps
 * us to the floor itself (findClosestWorldFloor), so z only matters inside
 * buildings, where the server takes our z as given and, when we change cell,
 * rejects a z more than 0.25m from the new cell's floor. Waypoints therefore
 * carry their z: copied from the leader's observed positions when following,
 * or given (else kept) by moveTo.
 *
 * A mounted player is still moved with DataTransform in world coordinates
 * (cell id 0), at the vehicle's run speed. DataTransformWithParent while
 * riding makes the server dismount. The world model reports that as cell 0.
 *
 * Inside a building every cell shares the building's frame, so we can walk
 * straight between points of different cells; the cell id switches when a
 * waypoint in the new cell is reached. Going in or out of a building changes
 * frame (building-relative <-> world); with no building transform the two
 * cannot be joined by a line, so the mover "hops" to the first point of the
 * new frame after waiting as long as the leader took for it (1 to 3s).
 *
 * Options (top-level "movement" object):
 *   "runSpeed": 5.376     m/s, CreatureObject::DEFAULTRUNSPEED
 *   "speedFactor": 0.9    fraction of runSpeed we move at
 *   "updateMs": 350       interval between updates while moving
 */

#ifndef MOVER_H_
#define MOVER_H_

#include <deque>

#include "engine/engine.h"
#include "client/zone/world/WorldState.h"

class ClientCore;
class Zone;

class Mover : public Logger {
public:
	struct Waypoint {
		ObjectPosition pos;
		uint32 hopMs;	// when this point is in another frame: how long the leader took to get there

		Waypoint() : hopMs(0) {
		}

		Waypoint(const ObjectPosition& p, uint32 hop = 0) : pos(p), hopMs(hop) {
		}
	};

	/** What happened during one tick() */
	struct TickResult {
		bool sessionReset;		// new zone-in / zone change: path dropped
		bool corrected;			// the server moved us somewhere else than we thought
		float correctionDistance;	// metres, -1 if the frame changed
		ObjectPosition correctedFrom;
		bool sent;				// a transform went out
		bool stopped;			// we came to a halt (stop update sent)
		bool hopped;			// moved into or out of a building

		TickResult() : sessionReset(false), corrected(false), correctionDistance(0), sent(false), stopped(false), hopped(false) {
		}
	};

private:
	// Settings
	float runSpeed;
	float speedFactor;
	int updateMs;

	// Session the state below belongs to (compared, never dereferenced)
	Zone* zone;
	uint32 sceneCount;

	bool positionKnown;
	ObjectPosition pos;
	float heading;
	float speed;		// speed of the current path, m/s
	uint32 moveCount;
	bool ackPending;
	uint64 clockBaseMs;
	uint64 lastSendMs;
	uint32 lastStamp;
	bool moving;		// the last update said speed > 0

	std::deque<Waypoint> path;
	float stopShort;	// halt this far (along the path) before its end
	bool hold;			// keep the path but do not move (e.g. while standing up)
	bool stopOnArrival;	// the step that reaches the end says speed 0 (a path that keeps growing: no)

	// Statistics for the current path
	float travelled;
	uint64 pathStartMs;
	uint32 updatesSent;

public:
	Mover(ClientCore& core);

	/** Move along these points, replacing any path; speed 0 = the maximum. */
	void setPath(const std::deque<Waypoint>& points, float speed = 0, float stopShortBy = 0);

	void appendWaypoint(const Waypoint& point);

	/** Keep only the last waypoint (or none), e.g. when close enough. */
	void trimPath(bool keepLast);

	void setStopShort(float metres) {
		stopShort = metres;
	}

	void setHold(bool value) {
		hold = value;
	}

	/**
	 * Whether the step that reaches the end of the path is sent as the stop.
	 * Yes for a fixed path; no for a trail that grows while we walk it, or
	 * we would flicker between running and standing at every step.
	 */
	void setStopOnArrival(bool value) {
		stopOnArrival = value;
	}

	/** Drop the path; the next tick sends a stop update if we were moving. */
	void clearPath() {
		path.clear();
	}

	TickResult tick(ClientCore& core, uint64 now);

	bool isPositionKnown() const {
		return positionKnown;
	}

	const ObjectPosition& getPosition() const {
		return pos;
	}

	bool isMoving() const {
		return moving;
	}

	bool hasPath() const {
		return !path.empty();
	}

	size_t getPathSize() const {
		return path.size();
	}

	/** Path length still ahead, in metres; a hop counts as the leader's distance estimate. */
	float getRemainingLength() const;

	float getMaxSpeed() const {
		return runSpeed * speedFactor;
	}

	/**
	 * Base run speed in m/s before speedFactor. Assist sets this from the
	 * creature's CREO 4 run speed times its speed multiplier.
	 */
	void setRunSpeed(float base);

	float getTravelled() const {
		return travelled;
	}

	uint64 getPathStartMs() const {
		return pathStartMs;
	}

	uint32 getUpdatesSent() const {
		return updatesSent;
	}

	JSONSerializationType snapshot() const;

	static float distance2d(const ObjectPosition& a, const ObjectPosition& b);
	static void addPosition(JSONSerializationType& json, const ObjectPosition& p);

private:
	bool send(Zone* zone, WorldState* world, uint64 now, float speed);
	float hopLength(const Waypoint& point) const;
	static uint32 hopWaitMs(const Waypoint& point);
};

#endif /* MOVER_H_ */

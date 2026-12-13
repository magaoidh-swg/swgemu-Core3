/*
 * Mover.cpp
 */

#include "Mover.h"

#include <cmath>

#include "client/ClientCore.h"
#include "client/zone/Zone.h"

namespace {
	const int MIN_UPDATE_MS = 250;		// the server drops updates < 200ms apart
	const int DEFAULT_UPDATE_MS = 350;
	const uint32 STAMP_STEP_MAX_MS = 399;		// Transform: (int) (delta * 0.005) stays 1
	const uint32 PREDICTION_FREE_DELTA_MS = 801;	// Transform::MAX_DELTA: no prediction beyond
	const uint32 MIN_HOP_MS = 1000;		// wait before changing frame (in/out of a building)
	const uint32 MAX_HOP_MS = 3000;		// the leader may have stood at the door for a while
	const float MAX_HOP_LENGTH = 10.f;	// cap on the distance we assume a hop covers
	const float ARRIVE_EPSILON = 0.05f;	// metres
	const float CORRECTION_THRESHOLD = 0.5f;	// smaller differences are rounding, not a correction
	const uint64 ACK_SETTLE_MS = 500;	// let the TeleportAck reach the server before moving on
}

Mover::Mover(ClientCore& core) : Logger("Mover") {
	runSpeed = core.options.get<float>("/movement/runSpeed", 5.376f);
	speedFactor = core.options.get<float>("/movement/speedFactor", 0.9f);
	updateMs = core.options.get<int>("/movement/updateMs", DEFAULT_UPDATE_MS);

	if (speedFactor <= 0.f || speedFactor > 1.f)
		speedFactor = 0.9f;

	if (updateMs < MIN_UPDATE_MS)
		updateMs = MIN_UPDATE_MS;

	zone = nullptr;
	sceneCount = 0;
	positionKnown = false;
	heading = 0;
	speed = getMaxSpeed();
	moveCount = 0;
	ackPending = false;
	clockBaseMs = System::getMiliTime() - 1000;
	lastSendMs = 0;
	lastStamp = 0;
	moving = false;
	stopShort = 0;
	stopOnArrival = true;
	hold = false;
	travelled = 0;
	pathStartMs = 0;
	updatesSent = 0;

	setLogLevel(static_cast<Logger::LogLevel>(ClientCore::getLogLevel()));
}

void Mover::setRunSpeed(float base) {
	if (base < 0.5f)
		return;

	bool usingMax = std::abs(speed - getMaxSpeed()) < 0.05f;
	runSpeed = base;

	if (usingMax || speed > getMaxSpeed())
		speed = getMaxSpeed();
}

float Mover::distance2d(const ObjectPosition& a, const ObjectPosition& b) {
	float dx = a.x - b.x;
	float dy = a.y - b.y;
	return std::sqrt(dx * dx + dy * dy);
}

void Mover::addPosition(JSONSerializationType& json, const ObjectPosition& p) {
	json["x"] = p.x;
	json["y"] = p.y;
	json["z"] = p.z;
	json["cellId"] = p.cellID;

	if (p.buildingID != 0)
		json["buildingId"] = p.buildingID;
}

void Mover::setPath(const std::deque<Waypoint>& points, float newSpeed, float stopShortBy) {
	path = points;
	stopShort = stopShortBy;
	stopOnArrival = true;

	float max = getMaxSpeed();
	speed = (newSpeed > 0.f && newSpeed < max) ? newSpeed : max;

	travelled = 0;
	pathStartMs = System::getMiliTime();
	updatesSent = 0;
}

void Mover::appendWaypoint(const Waypoint& point) {
	if (path.empty() && !moving) {
		travelled = 0;
		pathStartMs = System::getMiliTime();
		updatesSent = 0;
	}

	path.push_back(point);
}

void Mover::trimPath(bool keepLast) {
	if (path.empty())
		return;

	Waypoint last = path.back();
	path.clear();

	if (keepLast)
		path.push_back(last);
}

uint32 Mover::hopWaitMs(const Waypoint& point) {
	return Math::min(Math::max(point.hopMs, MIN_HOP_MS), MAX_HOP_MS);
}

float Mover::hopLength(const Waypoint& point) const {
	return Math::min(MAX_HOP_LENGTH, getMaxSpeed() * hopWaitMs(point) / 1000.f);
}

float Mover::getRemainingLength() const {
	float length = 0;
	ObjectPosition from = pos;

	for (const Waypoint& point : path) {
		if (point.pos.sameFrame(from))
			length += distance2d(from, point.pos);
		else
			length += hopLength(point);

		from = point.pos;
	}

	return length;
}

bool Mover::send(Zone* zone, WorldState* world, uint64 now, float sendSpeed) {
	// The server relays a moving player's position extrapolated ahead
	// (Transform::predictPosition, up to 6x the last step) unless the
	// timestamps of two updates are more than 800ms apart, or the step is
	// long for the time between them. Updates 350-399ms apart by our clock
	// are "long" enough, so others see where we really are. Updates come at
	// least updateMs apart by wall clock; the stamp step is capped at 399ms
	// in between, which only ever puts our clock behind, never ahead.
	uint64 elapsed = now - lastSendMs;
	uint32 stamp;

	if (lastStamp == 0 || !moving || elapsed >= (uint64) PREDICTION_FREE_DELTA_MS)
		stamp = (uint32) (now - clockBaseMs);
	else
		stamp = lastStamp + (uint32) Math::min(elapsed, (uint64) STAMP_STEP_MAX_MS);

	if (stamp <= lastStamp)
		stamp = lastStamp + STAMP_STEP_MAX_MS;

	if (!zone->sendDataTransform(stamp, ++moveCount, pos.cellID, pos.x, pos.z, pos.y, heading, sendSpeed))
		return false;

	lastStamp = stamp;
	lastSendMs = now;
	moving = sendSpeed > 0.f;
	++updatesSent;

	world->setSelfPosition(pos.x, pos.y, pos.z, pos.cellID, moveCount, (int) sendSpeed);

	return true;
}

Mover::TickResult Mover::tick(ClientCore& core, uint64 now) {
	TickResult result;

	Zone* current = core.zone;

	if (current == nullptr || !current->isSceneReady() || !current->isConnected())
		return result;

	WorldState* world = current->getWorld();
	uint32 scenes = world->getSceneCount();

	if (current != zone || scenes != sceneCount) {
		// New session or zone change: whatever we were doing is void, and the
		// server wants a TeleportAck before it takes our transforms again.
		if (zone != nullptr)
			result.sessionReset = true;

		zone = current;
		sceneCount = scenes;
		positionKnown = false;
		path.clear();
		moving = false;
		moveCount = 0;
		ackPending = true;
		lastSendMs = 0;
	}

	// ===== Corrections from the server =====
	ObjectPosition corrected;

	if (world->takeSelfCorrection(corrected)) {
		if (positionKnown) {
			result.correctionDistance = corrected.sameFrame(pos) ? distance2d(corrected, pos) : -1.f;

			if (result.correctionDistance < 0 || result.correctionDistance > CORRECTION_THRESHOLD) {
				result.corrected = true;
				result.correctedFrom = pos;
			}
		}

		pos = corrected;
		positionKnown = true;
		moving = false;

		if (corrected.counter > moveCount)
			moveCount = corrected.counter;

		ackPending = true;
	}

	if (!positionKnown || (!moving && path.empty())) {
		ObjectPosition self;

		if (world->getPosition(world->getSelfID(), self)) {
			pos = self;
			positionKnown = true;
		}
	}

	if (!positionKnown)
		return result;

	if (ackPending) {
		if (!path.empty() || moving) {
			current->sendTeleportAck(moveCount);
			ackPending = false;
			lastSendMs = now - updateMs + ACK_SETTLE_MS;
		}

		return result;
	}

	if (now - lastSendMs < (uint64) updateMs)
		return result;

	if (path.empty() || hold) {
		if (moving) {
			result.sent = send(current, world, now, 0.f);
			result.stopped = result.sent;
		}

		return result;
	}

	float allowance = getRemainingLength() - stopShort;

	if (allowance <= ARRIVE_EPSILON) {
		if (stopShort <= 0.f)
			path.clear(); // arrived

		if (moving) {
			result.sent = send(current, world, now, 0.f);
			result.stopped = result.sent;
		}

		return result;
	}

	uint64 elapsed = moving ? Math::min(now - lastSendMs, (uint64) updateMs * 2) : (uint64) updateMs;
	float budget = Math::min(speed * elapsed / 1000.f, allowance);

	ObjectPosition start = pos;
	bool moved = false;

	while (budget > 0.001f && !path.empty()) {
		Waypoint& next = path.front();

		if (!next.pos.sameFrame(pos)) {
			// Into or out of a building: jump to the first point on the other
			// side once the leader's time for it has passed.
			if (moved || now - lastSendMs < (uint64) hopWaitMs(next))
				break;

			pos = next.pos;
			path.pop_front();
			moved = true;
			result.hopped = true;
			break;
		}

		float d = distance2d(pos, next.pos);

		if (d <= budget) {
			pos = next.pos;
			budget -= d;
			travelled += d;
			path.pop_front();
		} else {
			float t = budget / d;
			pos.x += (next.pos.x - pos.x) * t;
			pos.y += (next.pos.y - pos.y) * t;
			pos.z += (next.pos.z - pos.z) * t;
			travelled += budget;
			budget = 0;
		}

		moved = true;
	}

	if (!moved) {
		if (moving && !result.hopped && now - lastSendMs >= (uint64) updateMs * 2) {
			// Waiting for a hop: stand still meanwhile
			result.sent = send(current, world, now, 0.f);
			result.stopped = result.sent;
		}

		return result;
	}

	if (start.sameFrame(pos)) {
		float dx = pos.x - start.x;
		float dy = pos.y - start.y;

		if (dx * dx + dy * dy > 0.0001f)
			heading = std::atan2(dx, dy);
	}

	// The last step of a path goes out as the stop (speed 0): the server
	// relays a standing position as it is, but extrapolates a short moving step.
	bool arriving = stopOnArrival && (path.empty() || getRemainingLength() - stopShort <= ARRIVE_EPSILON);

	result.sent = send(current, world, now, arriving ? 0.f : speed);

	if (arriving) {
		result.stopped = result.sent;

		if (stopShort <= 0.f)
			path.clear();
	}

	return result;
}

JSONSerializationType Mover::snapshot() const {
	JSONSerializationType json;

	json["positionKnown"] = positionKnown;

	if (positionKnown)
		addPosition(json, pos);

	json["moving"] = moving;
	json["speed"] = moving ? speed : 0.f;
	json["maxSpeed"] = getMaxSpeed();
	json["pathPoints"] = (int) path.size();
	json["remaining"] = getRemainingLength();
	json["moveCount"] = moveCount;

	return json;
}

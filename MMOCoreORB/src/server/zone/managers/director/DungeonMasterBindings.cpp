/*
				Copyright <SWGEmu>
		See file COPYING for copying conditions.
*/

// Lua globals for the dungeon master screenplay (custom_scripts/screenplays/
// dungeon_master): kill and revive a player, apply and clear a buff, set the
// weather, and check that a character name exists. Each returns true, or
// false and a short reason, so the module can report a refusal.

#include "DirectorManager.h"

#include "server/ServerCore.h"
#include "server/zone/Zone.h"
#include "server/zone/ZoneServer.h"
#include "server/zone/managers/planet/PlanetManager.h"
#include "server/zone/managers/player/PlayerManager.h"
#include "server/zone/managers/weather/WeatherManager.h"
#include "server/zone/objects/creature/CreatureObject.h"
#include "server/zone/objects/creature/buffs/Buff.h"
#include "server/zone/objects/creature/buffs/BuffType.h"
#include "server/zone/objects/player/PlayerObject.h"
#include "server/zone/objects/player/sui/SuiWindowType.h"
#include "templates/params/creature/CreatureAttribute.h"
#include "templates/params/creature/CreaturePosture.h"

namespace {
	int pushResult(lua_State* L, bool ok, const char* reason = nullptr) {
		lua_pushboolean(L, ok);

		if (reason == nullptr)
			return 1;

		lua_pushstring(L, reason);
		return 2;
	}

	CreatureObject* creatureArg(lua_State* L, int index) {
		if (!lua_islightuserdata(L, index) && !lua_isuserdata(L, index))
			return nullptr;

		SceneObject* object = (SceneObject*) lua_touserdata(L, index);

		if (object == nullptr || !object->isCreatureObject())
			return nullptr;

		return object->asCreatureObject();
	}

	// A DM buff name: "<stat>[=<amount>][@<seconds>]". The stat is a HAM attribute
	// (health, strength, constitution, action, quickness, stamina, mind, focus,
	// willpower) or a skill mod name. Amount defaults to 250, duration to 1800 s.
	struct DmBuff {
		String stat;
		int attribute = -1; // CreatureAttribute index, or -1 for a skill mod
		int amount = 250;
		int seconds = 1800;
	};

	bool isHamAttributeName(const String& name) {
		return name == "health" || name == "strength" || name == "constitution" || name == "action" || name == "quickness"
			|| name == "stamina" || name == "mind" || name == "focus" || name == "willpower";
	}

	bool isAllDigits(const String& text, bool allowSign) {
		if (text.isEmpty())
			return false;

		for (int i = 0; i < text.length(); ++i) {
			char c = text.charAt(i);

			if (i == 0 && allowSign && c == '-' && text.length() > 1)
				continue;

			if (c < '0' || c > '9')
				return false;
		}

		return true;
	}

	bool parseBuff(const String& raw, DmBuff& out) {
		String spec = raw.trim().toLowerCase();
		String rest = spec;

		int at = rest.indexOf('@');

		if (at >= 0) {
			String seconds = rest.subString(at + 1);

			if (!isAllDigits(seconds, false) || seconds.length() > 6)
				return false;

			out.seconds = Integer::valueOf(seconds);
			rest = rest.subString(0, at);
		}

		int eq = rest.indexOf('=');

		if (eq >= 0) {
			String amount = rest.subString(eq + 1);

			if (!isAllDigits(amount, true) || amount.length() > 6)
				return false;

			out.amount = Integer::valueOf(amount);
			rest = rest.subString(0, eq);
		}

		out.stat = rest.trim();

		if (out.stat.isEmpty() || out.stat.length() > 64 || out.seconds <= 0)
			return false;

		for (int i = 0; i < out.stat.length(); ++i) {
			char c = out.stat.charAt(i);

			if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
				return false;
		}

		if (isHamAttributeName(out.stat))
			out.attribute = CreatureAttribute::getAttribute(out.stat);

		return true;
	}

	// One buff id per stat, so a second apply replaces the first and clearBuff
	// with the same stat finds it.
	uint32 dmBuffCrc(const String& stat) {
		return String("dm_buff_" + stat).hashCode();
	}
}

int DirectorManager::dmKill(lua_State* L) {
	if (checkArgumentCount(L, 1) != 0) {
		printTraceError(L, "incorrect number of arguments passed to DirectorManager::dmKill");
		ERROR_CODE = INCORRECT_ARGUMENTS;
		return pushResult(L, false, "bad_argument");
	}

	ManagedReference<CreatureObject*> player = creatureArg(L, -1);

	if (player == nullptr || !player->isPlayerCreature())
		return pushResult(L, false, "not_a_player");

	auto zoneServer = ServerCore::getZoneServer();

	if (zoneServer == nullptr || player->getZone() == nullptr)
		return pushResult(L, false, "not_in_world");

	Locker locker(player);

	if (player->isDead())
		return pushResult(L, false, "already_dead");

	// The same path as the admin /killPlayer, with the player as its own attacker.
	zoneServer->getPlayerManager()->killPlayer(player, player, 1);
	player->notifyObservers(ObserverEventType::OBJECTDESTRUCTION, player, 0);

	return pushResult(L, true);
}

int DirectorManager::dmRevive(lua_State* L) {
	if (checkArgumentCount(L, 1) != 0) {
		printTraceError(L, "incorrect number of arguments passed to DirectorManager::dmRevive");
		ERROR_CODE = INCORRECT_ARGUMENTS;
		return pushResult(L, false, "bad_argument");
	}

	ManagedReference<CreatureObject*> patient = creatureArg(L, -1);

	if (patient == nullptr)
		return pushResult(L, false, "not_a_creature");

	// An NPC corpse cannot be brought back; spawn it again instead.
	if (!patient->isPlayerCreature())
		return pushResult(L, false, "players_only");

	if (patient->getZone() == nullptr)
		return pushResult(L, false, "not_in_world");

	Locker locker(patient);

	// What /gmrevive does for one patient, without its messages to the admin.
	ManagedReference<PlayerObject*> ghost = patient->getPlayerObject();

	if (ghost != nullptr) {
		if (ghost->getJediState() > 1)
			ghost->setForcePower(ghost->getForcePowerMax());

		if (patient->isDead())
			ghost->removeSuiBoxType(SuiWindowType::CLONE_REQUEST);
	}

	patient->healDamage(patient, CreatureAttribute::HEALTH, 5000);
	patient->healDamage(patient, CreatureAttribute::ACTION, 5000);
	patient->healDamage(patient, CreatureAttribute::MIND, 5000);

	for (int i = 0; i < 9; ++i)
		patient->setWounds(i, 0);

	patient->setShockWounds(0);
	patient->clearDots();
	patient->removeFeignedDeath();
	patient->setPosture(CreaturePosture::UPRIGHT);
	patient->notifyObservers(ObserverEventType::CREATUREREVIVED, patient, 0);
	patient->broadcastPvpStatusBitmask();

	if (patient->isPlayerCreature())
		patient->sendSystemMessage("You have been restored.");

	return pushResult(L, true);
}

int DirectorManager::dmApplyBuff(lua_State* L) {
	if (checkArgumentCount(L, 2) != 0) {
		printTraceError(L, "incorrect number of arguments passed to DirectorManager::dmApplyBuff");
		ERROR_CODE = INCORRECT_ARGUMENTS;
		return pushResult(L, false, "bad_argument");
	}

	ManagedReference<CreatureObject*> creature = creatureArg(L, -2);
	String name = lua_isstring(L, -1) ? String(lua_tostring(L, -1)) : "";

	if (creature == nullptr)
		return pushResult(L, false, "not_a_creature");

	DmBuff spec;

	if (!parseBuff(name, spec))
		return pushResult(L, false, "bad_buff_name");

	uint32 crc = dmBuffCrc(spec.stat);

	Locker locker(creature);

	if (creature->hasBuff(crc))
		creature->removeBuff(crc);

	ManagedReference<Buff*> buff = new Buff(creature, crc, (float) spec.seconds, BuffType::OTHER);

	Locker buffLocker(buff, creature);

	if (spec.attribute >= 0) {
		buff->setAttributeModifier((uint8) spec.attribute, spec.amount);
		buff->setFillAttributesOnBuff(true);
	} else {
		buff->setSkillModifier(spec.stat, spec.amount);
	}

	creature->addBuff(buff);

	return pushResult(L, true);
}

int DirectorManager::dmRemoveBuff(lua_State* L) {
	if (checkArgumentCount(L, 2) != 0) {
		printTraceError(L, "incorrect number of arguments passed to DirectorManager::dmRemoveBuff");
		ERROR_CODE = INCORRECT_ARGUMENTS;
		return pushResult(L, false, "bad_argument");
	}

	ManagedReference<CreatureObject*> creature = creatureArg(L, -2);
	String name = lua_isstring(L, -1) ? String(lua_tostring(L, -1)) : "";

	if (creature == nullptr)
		return pushResult(L, false, "not_a_creature");

	DmBuff spec;

	if (!parseBuff(name, spec))
		return pushResult(L, false, "bad_buff_name");

	Locker locker(creature);

	if (!creature->removeBuff(dmBuffCrc(spec.stat)))
		return pushResult(L, false, "no_such_buff");

	return pushResult(L, true);
}

int DirectorManager::dmSetWeather(lua_State* L) {
	if (checkArgumentCount(L, 2) != 0) {
		printTraceError(L, "incorrect number of arguments passed to DirectorManager::dmSetWeather");
		ERROR_CODE = INCORRECT_ARGUMENTS;
		return pushResult(L, false, "bad_argument");
	}

	String zoneName = lua_isstring(L, -2) ? String(lua_tostring(L, -2)) : "";
	String weather = lua_isstring(L, -1) ? String(lua_tostring(L, -1)).trim().toLowerCase() : "";

	auto zoneServer = ServerCore::getZoneServer();

	if (zoneServer == nullptr)
		return pushResult(L, false, "no_server");

	Zone* zone = zoneServer->getZone(zoneName);

	if (zone == nullptr || zone->isSpaceZone())
		return pushResult(L, false, "no_such_zone");

	auto planetManager = zone->getPlanetManager();
	ManagedReference<WeatherManager*> weatherManager = planetManager != nullptr ? planetManager->getWeatherManager() : nullptr;

	if (weatherManager == nullptr)
		return pushResult(L, false, "no_weather");

	// "auto" hands the weather back to the planet's own cycle.
	if (weather == "auto") {
		weatherManager->enableWeather(nullptr);
		return pushResult(L, true);
	}

	if (!isAllDigits(weather, false) || weather.length() > 1 || Integer::valueOf(weather) > 4)
		return pushResult(L, false, "bad_weather");

	weatherManager->setFixedWeather(Integer::valueOf(weather));

	return pushResult(L, true);
}

int DirectorManager::dmPlayerExists(lua_State* L) {
	if (checkArgumentCount(L, 1) != 0 || !lua_isstring(L, -1)) {
		printTraceError(L, "incorrect arguments passed to DirectorManager::dmPlayerExists");
		ERROR_CODE = INCORRECT_ARGUMENTS;
		lua_pushboolean(L, false);
		return 1;
	}

	String name = String(lua_tostring(L, -1)).trim();
	int space = name.indexOf(' ');

	if (space > 0)
		name = name.subString(0, space);

	auto zoneServer = ServerCore::getZoneServer();

	lua_pushboolean(L, zoneServer != nullptr && !name.isEmpty() && zoneServer->getPlayerManager()->getObjectID(name) != 0);

	return 1;
}

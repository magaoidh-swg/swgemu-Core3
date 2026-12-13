/*
 * CompanionSheet.cpp
 *
 * Fork (#104): a companion's character, for its owner.
 *
 * Why: the stock skills, character sheet, abilities, datapad and quest journal
 * windows only show the player's own character. The examine window shows any
 * object's attribute list, and SUI pages show whatever the server sends.
 *
 * What: buildSheet() reads a companion's character (overview, professions,
 * skill mods, experience, abilities, equipment, factions, waypoints,
 * schematics, quests, missions) into sections of rows. It is sent as the
 * companion's attribute list when its owner examines it (#106), and given to
 * Lua for the Character browser (#107). openCompanionDatapad (#108) opens the
 * companion's datapad container for its owner.
 *
 * How: rows hold a key that is either a client string id ("@skl_n:...") or
 * plain text, and a value. The client shows "@..." localized and text
 * literally. Owner only; nothing here is shown to anyone else.
 */

#include "CompanionManager.h"
#include "server/zone/ZoneServer.h"
#include "server/zone/managers/faction/FactionManager.h"
#include "server/zone/managers/player/PlayerManager.h"
#include "server/zone/managers/player/QuestInfo.h"
#include "server/zone/managers/skill/SkillManager.h"
#include "server/zone/objects/creature/CreatureObject.h"
#include "server/zone/objects/creature/variables/Skill.h"
#include "server/zone/objects/draftschematic/DraftSchematic.h"
#include "server/zone/objects/mission/MissionObject.h"
#include "server/zone/objects/player/PlayerObject.h"
#include "server/zone/objects/waypoint/WaypointObject.h"
#include "server/zone/packets/scene/AttributeListMessage.h"
#include "templates/faction/Factions.h"

#include <vector>

namespace {
	struct SheetRow {
		String key;		// "@file:id" (localized by the client) or plain text
		String value;	// may also be "@file:id"
		String group;	// professions: the profession a box belongs to
	};

	struct SheetSection {
		String id;
		String title;
		bool onExamine = true;
		std::vector<SheetRow> rows;
	};

	const float kSheetDistance = 64.f;
	const float kDatapadDistance = 16.f;

	void addRow(SheetSection& section, const String& key, const String& value, const String& group = "") {
		SheetRow row;
		row.key = key;
		row.value = value;
		row.group = group;
		section.rows.push_back(row);
	}

	String number(int value) {
		return String::valueOf(value);
	}

	String planetName(uint32 crc) {
		static const char* planets[] = {"corellia", "dantooine", "dathomir", "endor", "lok", "naboo",
			"rori", "talus", "tatooine", "yavin4", "tutorial", "dungeon1", nullptr};

		for (int i = 0; planets[i] != nullptr; ++i) {
			if (String(planets[i]).hashCode() == crc)
				return planets[i];
		}

		return "";
	}

	// Language and species boxes are in every skill list and say nothing.
	bool isListedSkill(const Skill* skill) {
		if (skill == nullptr || skill->isHidden())
			return false;

		const String& name = skill->getSkillName();

		return !name.beginsWith("social_language") && !name.beginsWith("species_") && !name.beginsWith("admin");
	}

	// The profession a box belongs to. Core3 makes a box's parent the box before it
	// (carbine_02 -> carbine_01), so walk up to the first skill that has a novice
	// box: every Pre-CU profession has one.
	String professionOf(const Skill* skill) {
		SkillManager* skills = SkillManager::instance();

		for (const Skill* node = skill; node != nullptr; node = node->getParent()) {
			if (skills->getSkill(node->getSkillName() + "_novice") != nullptr)
				return node->getSkillName();
		}

		return skill->getParentName().isEmpty() ? skill->getSkillName() : skill->getParentName();
	}

	void buildSheet(CreatureObject* companion, std::vector<SheetSection>& out) {
		PlayerObject* ghost = companion->getPlayerObject();

		// Overview
		SheetSection overview;
		overview.id = "overview";
		overview.title = "Overview";

		String species = companion->getSpeciesName();

		if (!species.isEmpty())
			addRow(overview, "Species", species.subString(0, 1).toUpperCase() + species.subString(1));

		const char* pools[] = {"Health", "Action", "Mind"};

		for (int i = 0; i < 3; ++i)
			addRow(overview, pools[i], number(companion->getHAM(i * 3)) + " / " + number(companion->getMaxHAM(i * 3)));

		addRow(overview, "Cash", number(companion->getCashCredits()));
		addRow(overview, "Bank", number(companion->getBankCredits()));

		uint32 faction = companion->getFaction();
		String factionName = "Neutral";

		if (faction == Factions::FACTIONIMPERIAL)
			factionName = "Imperial";
		else if (faction == Factions::FACTIONREBEL)
			factionName = "Rebel";

		if (faction != 0) {
			const char* statuses[] = {"on leave", "combatant", "special forces"};
			int status = companion->getFactionStatus();

			if (status >= 0 && status <= 2)
				factionName = factionName + " (" + statuses[status] + ")";
		}

		addRow(overview, "Faction", factionName);

		if (ghost != nullptr) {
			addRow(overview, "Badges", number(ghost->getNumBadges()));
			addRow(overview, "Waypoints", number(ghost->getWaypointListSize()));
			addRow(overview, "Schematics", number(ghost->getSchematics()->size()));
			int commands = 0;
			const AbilityList* owned = ghost->getAbilityList();

			for (int i = 0; i < owned->size(); ++i) {
				if (owned->get(i) != nullptr && !owned->get(i)->getAbilityName().beginsWith("private_"))
					++commands;
			}

			addRow(overview, "Abilities", number(commands));
		}

		out.push_back(overview);

		// Professions: one row per skill box, grouped by its profession.
		SheetSection professions;
		professions.id = "professions";
		professions.title = "Professions";

		const SkillList* skills = companion->getSkillList();

		for (int i = 0; i < skills->size(); ++i) {
			const Skill* skill = skills->get(i);

			if (!isListedSkill(skill))
				continue;

			String parent = professionOf(skill);

			addRow(professions, "@skl_n:" + skill->getSkillName(), "", "@skl_n:" + parent);
		}

		out.push_back(professions);

		// Skill mods
		SheetSection mods;
		mods.id = "skillmods";
		mods.title = "Skill mods";

		const SkillModList* modList = companion->getSkillModList();

		for (int i = 0; i < modList->size(); ++i) {
			int value = modList->getValueAt(i).getSkillMod();

			const String& mod = modList->getKeyAt(i);

			// private_* mods are the server's own bookkeeping; language_* are on everyone.
			if (value != 0 && !mod.beginsWith("private_") && !mod.beginsWith("language_"))
				addRow(mods, "@stat_n:" + mod, number(value));
		}

		out.push_back(mods);

		// Equipment: what it wears and wields.
		SheetSection equipment;
		equipment.id = "equipment";
		equipment.title = "Equipment";

		const VectorMap<String, ManagedReference<SceneObject*> >* slotted = companion->getSlottedObjects();
		SortedVector<uint64> listed;

		for (int i = 0; i < slotted->size(); ++i) {
			const String& slot = slotted->elementAt(i).getKey();
			SceneObject* item = slotted->elementAt(i).getValue().get();

			if (item == nullptr || listed.contains(item->getObjectID()))
				continue;

			if (slot == "inventory" || slot == "datapad" || slot == "bank" || slot == "mission_bag" || slot == "ghost"
				|| slot == "hair" || slot == "default_weapon")
				continue;

			listed.put(item->getObjectID());
			addRow(equipment, item->getDisplayedName(), "");
		}

		out.push_back(equipment);

		if (ghost == nullptr)
			return;

		// Experience
		SheetSection experience;
		experience.id = "experience";
		experience.title = "Experience";

		const auto* xp = ghost->getExperienceList();

		for (int i = 0; i < xp->size(); ++i) {
			if (xp->getValueAt(i) != 0)
				addRow(experience, "@exp_n:" + xp->getKeyAt(i), number(xp->getValueAt(i)));
		}

		out.push_back(experience);

		// Factions
		SheetSection factions;
		factions.id = "factions";
		factions.title = "Factions";

		FactionMap* factionMap = FactionManager::instance()->getFactionMap();

		for (int i = 0; factionMap != nullptr && i < factionMap->size(); ++i) {
			const String& name = factionMap->elementAt(i).getKey();
			int standing = (int)ghost->getFactionStanding(name);

			if (standing != 0)
				addRow(factions, "@faction/faction_names:" + name, number(standing));
		}

		out.push_back(factions);

		// Abilities: the commands its skills grant. Too many for the examine window.
		SheetSection abilities;
		abilities.id = "abilities";
		abilities.title = "Abilities";
		abilities.onExamine = false;

		const AbilityList* abilityList = ghost->getAbilityList();

		for (int i = 0; i < abilityList->size(); ++i) {
			const Ability* ability = abilityList->get(i);

			// private_* abilities are the skill boxes' internal markers, not commands.
			if (ability != nullptr && !ability->getAbilityName().beginsWith("private_"))
				addRow(abilities, "@cmd_n:" + ability->getAbilityName(), "");
		}

		out.push_back(abilities);

		// Waypoints. Never sent as waypoint objects: the client would file
		// them in the owner's own datapad.
		SheetSection waypoints;
		waypoints.id = "waypoints";
		waypoints.title = "Waypoints";
		waypoints.onExamine = false;

		for (int i = 0; i < ghost->getWaypointListSize(); ++i) {
			ManagedReference<WaypointObject*> waypoint = ghost->getWaypoint(i);

			if (waypoint == nullptr)
				continue;

			String name = waypoint->getCustomObjectName().toString();

			if (name.isEmpty())
				name = "Waypoint";

			String where = planetName(waypoint->getPlanetCRC());

			if (!where.isEmpty())
				where = where + " ";

			addRow(waypoints, name, where + number((int)waypoint->getPositionX()) + " " + number((int)waypoint->getPositionY()));
		}

		out.push_back(waypoints);

		// Schematics
		SheetSection schematics;
		schematics.id = "schematics";
		schematics.title = "Schematics";
		schematics.onExamine = false;

		const SchematicList* schematicList = ghost->getSchematics();

		for (int i = 0; i < schematicList->size(); ++i) {
			DraftSchematic* schematic = schematicList->get(i);

			if (schematic != nullptr)
				addRow(schematics, schematic->getObjectName()->getFullPath(), "");
		}

		out.push_back(schematics);

		// Quests (the journal's quests) and missions (in the datapad).
		SheetSection quests;
		quests.id = "quests";
		quests.title = "Quests and missions";

		PlayerManager* playerManager = companion->getZoneServer() != nullptr ? companion->getZoneServer()->getPlayerManager() : nullptr;
		int completed = 0;

		for (int i = 0; playerManager != nullptr && i < playerManager->getTotalPlayerQuests(); ++i) {
			bool active = ghost->hasActiveQuestBitSet(i);

			if (ghost->hasCompletedQuestsBitSet(i)) {
				++completed;
				continue;
			}

			if (!active)
				continue;

			QuestInfo* quest = playerManager->getQuestInfo(i);

			if (quest != nullptr)
				addRow(quests, quest->getQuestName(), "active");
		}

		SceneObject* datapad = companion->getSlottedObject("datapad");

		for (int i = 0; datapad != nullptr && i < datapad->getContainerObjectsSize(); ++i) {
			ManagedReference<SceneObject*> object = datapad->getContainerObject(i);

			if (object == nullptr || !object->isMissionObject())
				continue;

			MissionObject* mission = object.castTo<MissionObject*>();
			addRow(quests, mission->getMissionTitle()->getFullPath(), "mission, " + number(mission->getRewardCredits()) + " cr");
		}

		if (completed > 0)
			addRow(quests, "Completed quests", number(completed));

		out.push_back(quests);
	}

	// Plain text is shown literally after a leading quote; "@file:id" is localized.
	String attributeKeyPart(const String& text) {
		String clean = text;

		if (clean.beginsWith("@"))
			return clean;

		// The client splits the full key at the first dot.
		return "\"" + clean.replaceAll("\\.", ",");
	}

	CreatureObject* sheetCreatureArgument(lua_State* L, int index) {
		if (!lua_islightuserdata(L, index))
			return nullptr;

		return static_cast<CreatureObject*>(lua_touserdata(L, index));
	}

	const char* checkOwner(CreatureObject* owner, CreatureObject* companion, float distance) {
		if (owner == nullptr || companion == nullptr || owner == companion)
			return "Could not do that.";

		if (CompanionManager::instance()->getOwnerOid(companion->getObjectID()) != owner->getObjectID())
			return "That is not your companion.";

		if (owner->getWorldPosition().distanceTo(companion->getWorldPosition()) > distance)
			return "You are too far away.";

		return nullptr;
	}
}

// Called when `viewer` examines `target` (RequestBiographyCommand). When the
// viewer owns the companion, its sheet is sent as its attribute list, which
// the examine window shows. Does nothing otherwise.
void CompanionManager::sendCompanionSheet(CreatureObject* viewer, CreatureObject* target) {
	if (viewer == nullptr || target == nullptr || viewer == target)
		return;

	if (getOwnerOid(target->getObjectID()) != viewer->getObjectID())
		return;

	std::vector<SheetSection> sheet;

	if (viewer->isLockedByCurrentThread()) {
		Locker clock(target, viewer);
		buildSheet(target, sheet);
	} else {
		Locker lock(target);
		buildSheet(target, sheet);
	}

	AttributeListMessage* message = new AttributeListMessage(target->getObjectID());

	for (size_t i = 0; i < sheet.size(); ++i) {
		const SheetSection& section = sheet[i];

		if (!section.onExamine || section.rows.empty())
			continue;

		for (size_t j = 0; j < section.rows.size(); ++j) {
			const SheetRow& row = section.rows[j];
			// Professions: the profession is the heading, its boxes the rows.
			String category = row.group.isEmpty() ? section.title : row.group;

			message->insertAttribute(attributeKeyPart(category) + "." + attributeKeyPart(row.key), row.value);
		}
	}

	viewer->sendMessage(message);
}

// getCompanionSheet(owner, companion):
// { { id = "professions", title = "Professions", rows = { { key = "@skl_n:...", value = "", group = "@skl_n:..." }, ... } }, ... }
// or nil and a reason.
int CompanionManager::luaGetCompanionSheet(lua_State* L) {
	CreatureObject* owner = lua_gettop(L) >= 1 ? sheetCreatureArgument(L, 1) : nullptr;
	CreatureObject* companion = lua_gettop(L) >= 2 ? sheetCreatureArgument(L, 2) : nullptr;

	const char* refusal = checkOwner(owner, companion, kSheetDistance);

	if (refusal != nullptr) {
		lua_pushnil(L);
		lua_pushstring(L, refusal);
		return 2;
	}

	std::vector<SheetSection> sheet;

	if (owner->isLockedByCurrentThread()) {
		Locker clock(companion, owner);
		buildSheet(companion, sheet);
	} else {
		Locker lock(companion);
		buildSheet(companion, sheet);
	}

	lua_newtable(L);

	for (size_t i = 0; i < sheet.size(); ++i) {
		const SheetSection& section = sheet[i];

		lua_newtable(L);
		lua_pushstring(L, section.id.toCharArray());
		lua_setfield(L, -2, "id");
		lua_pushstring(L, section.title.toCharArray());
		lua_setfield(L, -2, "title");

		lua_newtable(L);

		for (size_t j = 0; j < section.rows.size(); ++j) {
			const SheetRow& row = section.rows[j];

			lua_newtable(L);
			lua_pushstring(L, row.key.toCharArray());
			lua_setfield(L, -2, "key");
			lua_pushstring(L, row.value.toCharArray());
			lua_setfield(L, -2, "value");

			if (!row.group.isEmpty()) {
				lua_pushstring(L, row.group.toCharArray());
				lua_setfield(L, -2, "group");
			}

			lua_rawseti(L, -2, j + 1);
		}

		lua_setfield(L, -2, "rows");
		lua_rawseti(L, -2, i + 1);
	}

	return 1;
}

// openCompanionDatapad(owner, companion): opens the companion's datapad
// (pets, vehicles, droids, missions) in a container window on the owner's
// client, like openCompanionInventory. Returns true, or false and a reason.
int CompanionManager::luaOpenCompanionDatapad(lua_State* L) {
	CreatureObject* owner = lua_gettop(L) >= 1 ? sheetCreatureArgument(L, 1) : nullptr;
	CreatureObject* companion = lua_gettop(L) >= 2 ? sheetCreatureArgument(L, 2) : nullptr;

	auto refuse = [L](const char* reason) {
		lua_pushboolean(L, false);
		lua_pushstring(L, reason);
		return 2;
	};

	const char* refusal = checkOwner(owner, companion, kDatapadDistance);

	if (refusal != nullptr)
		return refuse(refusal);

	if (owner->getClient() == nullptr)
		return refuse("Could not open that datapad.");

	auto open = [&]() {
		Reference<SceneObject*> datapad = companion->getSlottedObject("datapad");

		if (datapad == nullptr)
			return false;

		datapad->sendWithoutParentTo(owner);
		datapad->openContainerTo(owner);
		return true;
	};

	bool opened = false;

	if (owner->isLockedByCurrentThread()) {
		Locker clock(companion, owner);
		opened = open();
	} else {
		Locker lock(companion);
		opened = open();
	}

	if (!opened)
		return refuse("Could not open that datapad.");

	lua_pushboolean(L, true);
	return 1;
}

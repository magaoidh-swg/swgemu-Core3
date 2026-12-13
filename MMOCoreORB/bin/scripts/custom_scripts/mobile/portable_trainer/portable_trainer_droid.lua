-- The portable trainer droid (custom_scripts/screenplays/portable_trainer): a protocol droid a
-- player calls from the datapad for ten minutes. Anyone may talk to it; it asks
-- which profession, then trains like that profession's trainer. Not on the
-- planet map.
portable_trainer_droid = Creature:new {
	objectName = "@mob/creature_names:protocol_droid_3po",
	customName = "Trainer Droid",
	mobType = MOB_DROID,
	faction = "",
	level = 1,
	chanceHit = 0.25,
	damageMin = 0,
	damageMax = 0,
	baseXp = 0,
	baseHAM = 1000,
	baseHAMmax = 1000,
	armor = 0,
	resists = {-1,-1,-1,-1,-1,-1,-1,-1,-1},
	meatType = "",
	meatAmount = 0,
	hideType = "",
	hideAmount = 0,
	boneType = "",
	boneAmount = 0,
	milk = 0,
	tamingChance = 0,
	ferocity = 0,
	pvpBitmask = NONE,
	creatureBitmask = NONE,
	optionsBitmask = INVULNERABLE + CONVERSABLE,
	diet = NONE,

	-- The NPC protocol droid. The crafted one (3po_protocol_droid_crafted) is a
	-- DroidObject, which only talks to its owner through a personality chip.
	templates = { "object/mobile/3po_protocol_droid.iff" },
	lootGroups = {},

	primaryWeapon = "unarmed",
	secondaryWeapon = "none",
	conversationTemplate = "portableTrainerConvoTemplate",

	primaryAttacks = {},
	secondaryAttacks = {}
}

CreatureTemplates:addCreatureTemplate(portable_trainer_droid, "portable_trainer_droid")

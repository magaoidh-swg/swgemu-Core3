SkillTrainer = ScreenPlay:new {}

function SkillTrainer:getTrainerType(pPlayer, pNpc, pConvTemplate)
	local pGhost = CreatureObject(pPlayer):getPlayerObject()
	local isJediTrainer = false

	if (pGhost ~= nil and PlayerObject(pGhost):isJediTrainer(pNpc)) then
		return "trainer_jedi"
	end

	local trainerType = self:getTemplateTrainerType(pConvTemplate)

	-- The portable trainer droid teaches whichever profession this player chose.
	if (trainerType == self.PORTABLE_TYPE) then
		local chosen = readStringData(self:portableChoiceKey(pPlayer, pNpc))

		if (chosen ~= nil and chosen ~= "") then
			return chosen
		end
	end

	return trainerType
end

-- The trainer type written in the conversation template.
function SkillTrainer:getTemplateTrainerType(pConvTemplate)
	local convoTemplate = LuaConversationTemplate(pConvTemplate)
	local pScreen = convoTemplate:getScreen("trainerType")
	local screen = LuaConversationScreen(pScreen)

	return screen:getOptionLink(0)
end

-- Portable trainer droid (screenplays/portable_trainer): every profession
-- trainer but Jedi and Force sensitive.
SkillTrainer.PORTABLE_TYPE = "trainer_portable"
SkillTrainer.PORTABLE_TYPES = {
	"trainer_artisan", "trainer_brawler", "trainer_entertainer", "trainer_marksman", "trainer_medic", "trainer_scout",
	"trainer_1hsword", "trainer_2hsword", "trainer_architect", "trainer_armorsmith", "trainer_bioengineer",
	"trainer_bountyhunter", "trainer_carbine", "trainer_chef", "trainer_combatmedic", "trainer_commando",
	"trainer_creaturehandler", "trainer_dancer", "trainer_doctor", "trainer_droidengineer", "trainer_imagedesigner",
	"trainer_merchant", "trainer_musician", "trainer_pistol", "trainer_polearm", "trainer_politician",
	"trainer_ranger", "trainer_rifleman", "trainer_shipwright", "trainer_smuggler", "trainer_squadleader",
	"trainer_tailor", "trainer_unarmed", "trainer_weaponsmith",
}

function SkillTrainer:portableChoiceKey(pPlayer, pNpc)
	-- %.0f: a Lua number prints a 15-digit object id in exponent form.
	return string.format("%.0f:portableTrainer:%.0f", SceneObject(pPlayer):getObjectID(), SceneObject(pNpc):getObjectID())
end

-- The professions the droid offers this player: those it qualifies for and has
-- not finished, in PORTABLE_TYPES order (the conversation option index).
function SkillTrainer:getPortableProfessions(pPlayer)
	local list = { }

	for i = 1, #self.PORTABLE_TYPES, 1 do
		local trainerType = self.PORTABLE_TYPES[i]

		if (trainerSkills[trainerType] ~= nil and self:hasAllPrereqSkills(pPlayer, trainerType) and not self:hasSurpassedTrainer(pPlayer, trainerType)) then
			table.insert(list, trainerType)
		end
	end

	return list
end

-- The profession's name (skl_n), from its novice box: "crafting_artisan_novice"
-- is "@skl_n:crafting_artisan".
function SkillTrainer:getProfessionLabel(trainerType)
	local skills = trainerSkills[trainerType]

	if (skills == nil or skills[1] == nil) then
		return trainerType
	end

	return "@skl_n:" .. string.gsub(skills[1], "_novice$", "")
end

function SkillTrainer:getTeachableSkills(pPlayer, trainerType, qualifiedOnly)
	local teachableSkills = { }
	local skills = trainerSkills[trainerType]

	if (skills == nil or #skills == 0) then
		return teachableSkills
	end

	local skillManager = LuaSkillManager()

	for i = 1, #skills, 1 do
		if (not CreatureObject(pPlayer):hasSkill(skills[i])) then
			if (qualifiedOnly and skillManager:fulfillsSkillPrerequisitesAndXp(pPlayer, skills[i])) then
				table.insert(teachableSkills, skills[i])
			elseif (not qualifiedOnly and skillManager:fulfillsSkillPrerequisites(pPlayer, skills[i])) then
				table.insert(teachableSkills, skills[i])
			end
		end
	end

	return teachableSkills
end

function SkillTrainer:sendPrereqSui(pPlayer, pNpc, trainerType)
	local prereqSkills = self:getPrerequisiteTrainerSkills(trainerType)
	local sui = SuiListBox.new("SkillTrainer", "noCallback")
	sui.setTitle("@skill_teacher:no_qualify_title")
	sui.setPrompt("@skill_teacher:no_qualify_prompt")
	sui.setTargetNetworkId(SceneObject(pNpc):getObjectID())
	sui.setForceCloseDistance(10)

	for i = 1, #prereqSkills, 1 do
		local skillStringId = getStringId("@skl_n:" .. prereqSkills[i])
		sui.add(skillStringId, "")
	end

	sui.sendTo(pPlayer)
end

function SkillTrainer:sendSkillInfoSui(pPlayer, pNpc, skillName)
	local skillStringId = getStringId("@skl_n:" .. skillName)

	local skillManager = LuaSkillManager()

	if (skillName == nil or skillName == "") then
		printLuaError("Nil or empty skill name sent to SkillTrainer:sendSkillInfoSui for player " .. CreatureObject(pPlayer):getFirstName())
		return
	end

	local pSkill = skillManager:getSkill(skillName)

	if (pSkill == nil) then
		return
	end

	local skillObject = LuaSkill(pSkill)

	local pointsReq = skillObject:getSkillPointsRequired()
	local moneyRequired = skillObject:getMoneyRequired()
	local persuasion = CreatureObject(pPlayer):getSkillMod("force_persuade")

	if (persuasion > 0) then
		moneyRequired = moneyRequired - ((moneyRequired * persuasion) / 100)
	end

	local skillReqTable = skillObject:getSkillsRequired()
	local xpCost = skillObject:getXpCost()
	local xpType = skillObject:getXpType()

	local skillDesc = getStringId("@skl_d:" .. skillName)
	local suiPrompt = "You do not have this skill.\n\nDescription:\n" .. skillDesc
	local sui = SuiListBox.new("SkillTrainer", "noCallback")
	sui.setTitle(skillStringId)
	sui.setPrompt(suiPrompt)
	sui.setTargetNetworkId(SceneObject(pNpc):getObjectID())
	sui.setForceCloseDistance(10)

	sui.add("MONETARY COST", "")
	sui.add(" " .. moneyRequired .. " credits", "")

	sui.add("SKILL POINT COST", "")
	sui.add(" " .. pointsReq .. " points", "")

	sui.add("REQUIRED SKILLS", "")

	if (skillReqTable == nil) then
		sui.add(" none", "")
	else
		for i = 1, #skillReqTable, 1 do
			sui.add(" " .. getStringId("@skl_n:" .. skillReqTable[i]), "")
		end
	end

	sui.add("XP COST", "")
	sui.add(" " .. getStringId("@exp_n:" .. xpType) .. " = " .. xpCost, "")

	sui.sendTo(pPlayer)
end

function SkillTrainer:noCallback(pPlayer, pSui, eventIndex, ...)
end

function SkillTrainer:hasSurpassedTrainer(pPlayer, trainerType)
	local skills = trainerSkills[trainerType]

	if (skills == nil or #skills == 0) then
		return true
	end

	for i = 1, #skills, 1 do
		if (not CreatureObject(pPlayer):hasSkill(skills[i])) then
			return false
		end
	end

	return true
end

function SkillTrainer:hasAllPrereqSkills(pPlayer, trainerType)
	local prereqSkills = self:getPrerequisiteTrainerSkills(trainerType)

	if prereqSkills == nil then
		return true
	end

	for i = 1, #prereqSkills, 1 do
		if (not CreatureObject(pPlayer):hasSkill(prereqSkills[i])) then
			return false
		end
	end

	return true
end

function SkillTrainer:getPrerequisiteTrainerSkills(trainerType)
	local skills = trainerSkills[trainerType]
	local noviceSkill = skills[1] -- Novice line

	if (noviceSkill == nil or noviceSkill == "") then
		printLuaError("Nil or empty skill grabbed from trainerSkills table SkillTrainer:getPrerequisiteTrainerSkills for trainer type " .. trainerType .. " with table size of " .. #skills)
		return nil
	end

	local skillManager = LuaSkillManager()

	local pSkill = skillManager:getSkill(noviceSkill)

	if (pSkill == nil) then
		return nil
	end

	local skillObject = LuaSkill(pSkill)

	return skillObject:getSkillsRequired()
end

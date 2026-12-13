-- Companion training at profession trainers
--
-- Why:  a called companion learns skill boxes from the same trainers as its
--       owner, without the owner logging in as that character.
-- What: a trainer's greeting lists "Train <name>" for each called companion in
--       the owner's group beside the trainer, after the two stock options. The
--       companion screens (skills, confirm, learn, cancel) are handled by
--       Companions.onTrainerScreen (companions.lua).
-- How:  wraps the stock trainerConvHandler:runScreenHandlers
--       (screenplays/trainers/trainerConvHandler.lua, loaded earlier) instead of
--       editing it. The six companion_* screens must exist in every trainer
--       conversation; they are added in the stock
--       mobile/conversations/trainer/trainer_conv.lua, the one stock Lua edit
--       left (a conversation template cannot be registered twice).
--       Docs: docs/systems/companions.md.

function Companions.installTrainerHooks()
	if (trainerConvHandler == nil or trainerConvHandler._companionsWrapped) then
		return
	end

	local stockRunScreenHandlers = trainerConvHandler.runScreenHandlers

	function trainerConvHandler:runScreenHandlers(pConvTemplate, pPlayer, pNpc, selectedOption, pConvScreen)
		local screenID = LuaConversationScreen(pConvScreen):getScreenID()

		if (Companions.isCompanionTrainerScreen(screenID)) then
			local trainerType = SkillTrainer:getTrainerType(pPlayer, pNpc, pConvTemplate)
			local playerID = SceneObject(pPlayer):getObjectID()

			return Companions.onTrainerScreen(pConvTemplate, pPlayer, pNpc, selectedOption, pConvScreen, trainerType, playerID)
		end

		local pResult = stockRunScreenHandlers(self, pConvTemplate, pPlayer, pNpc, selectedOption, pConvScreen)

		-- The greeting: the stock options, then one per companion that can train here.
		if (screenID == "intro" and pResult ~= nil) then
			local listed, rows = pcall(Companions.eligibleCompanions, pPlayer, pNpc)

			if (listed and type(rows) == "table" and #rows > 0) then
				local screen = LuaConversationScreen(pResult)
				screen:removeAllOptions()

				for _, option in ipairs(Companions.trainerIntroOptions(rows)) do
					screen:addOption(option.text, option.link)
				end
			end
		end

		return pResult
	end

	trainerConvHandler._companionsWrapped = true
end

Companions.installTrainerHooks()

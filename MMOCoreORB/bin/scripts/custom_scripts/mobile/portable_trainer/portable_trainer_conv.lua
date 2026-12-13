-- The portable trainer droid's conversation: a stock trainer conversation of
-- type "trainer_portable" plus two screens the handler fills, choose_profession
-- and pick_profession (custom_scripts/screenplays/portable_trainer).
--
-- createTrainerConversationTemplate (mobile/conversations/trainer/trainer_conv.lua)
-- registers the template as soon as it is built, so the two screens are added by
-- wrapping addConversationTemplate for this one call. No stock file is edited.

local stockAddConversationTemplate = addConversationTemplate

addConversationTemplate = function(templateName, template)
	if (templateName == "portableTrainerConvoTemplate") then
		for _, screenId in ipairs({ "choose_profession", "pick_profession" }) do
			template:addScreen(ConvoScreen:new {
				id = screenId,
				leftDialog = "",
				stopConversation = "false",
				options = {}
			})
		end
	end

	stockAddConversationTemplate(templateName, template)
end

createTrainerConversationTemplate("portableTrainerConvoTemplate", "trainer_portable")

addConversationTemplate = stockAddConversationTemplate

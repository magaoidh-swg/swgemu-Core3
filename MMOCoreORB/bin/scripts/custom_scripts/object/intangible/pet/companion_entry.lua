-- A companion's datapad entry (screenplays/companions). The client draws it with
-- the generic pet control icon, as it draws NPC pets. The server keeps the data
-- item type (0x806, as object/intangible/data_item/data_item.iff), so the entry is
-- not a PetControlDevice; its radial is CompanionDatapadMenuComponent (set by the
-- screenplay) and its examine window CompanionEntryAttributeListComponent.

object_intangible_pet_companion_entry = object_intangible_pet_shared_pet_control:new {
	gameObjectType = 2054,
	attributeListComponent = "CompanionEntryAttributeListComponent",
}

ObjectTemplates:addTemplate(object_intangible_pet_companion_entry, "object/intangible/pet/companion_entry.iff")

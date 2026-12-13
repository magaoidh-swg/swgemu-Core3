-- The portable trainer droid's datapad entry (custom_scripts/screenplays/portable_trainer). The
-- client draws it with the protocol droid's control icon. The server keeps the
-- data item type (0x806), so the entry is not a PetControlDevice; its radial is
-- PortableTrainerMenuComponent, set by the screenplay.

object_intangible_pet_trainer_droid_entry = object_intangible_pet_shared_3po_protocol_droid_crafted:new {
	gameObjectType = 2054,
}

ObjectTemplates:addTemplate(object_intangible_pet_trainer_droid_entry, "object/intangible/pet/trainer_droid_entry.iff")

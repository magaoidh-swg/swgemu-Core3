/*
				Copyright <SWGEmu>
		See file COPYING for copying conditions.
*/

#ifndef COMPANIONENTRYATTRIBUTELISTCOMPONENT_H_
#define COMPANIONENTRYATTRIBUTELISTCOMPONENT_H_

#include "server/zone/objects/scene/components/AttributeListComponent.h"
#include "server/zone/managers/companion/CompanionManager.h"
#include "server/zone/objects/scene/SceneObject.h"

// Examine window of a companion's datapad entry (template
// object/intangible/pet/companion_entry.iff). The entry is named after the
// character; CompanionManager fills in what that character is and does.
class CompanionEntryAttributeListComponent : public AttributeListComponent {
public:
	void fillAttributeList(AttributeListMessage* alm, CreatureObject* creature, SceneObject* object) const override {
		if (alm == nullptr || object == nullptr)
			return;

		CompanionManager::instance()->fillEntryAttributes(alm, creature, object->getCustomObjectName().toString());
	}
};

#endif /* COMPANIONENTRYATTRIBUTELISTCOMPONENT_H_ */

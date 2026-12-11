/*
				Copyright <SWGEmu>
		See file COPYING for copying conditions.
*/

#include "CompanionControlTask.h"
#include "CompanionManager.h"

CompanionControlTask::CompanionControlTask(CreatureObject* companionCreature, CreatureObject* ownerCreature, int generation) : Task() {
	companion = companionCreature;
	owner = ownerCreature;
	this->generation = generation;
}

void CompanionControlTask::run() {
	try {
		CompanionManager::instance()->runControl(this);
	} catch (const Exception& e) {
		CompanionManager::instance()->error("companion control task failed: " + e.getMessage());

		if (CompanionManager::instance()->shouldReschedule(companion.get(), generation))
			schedule(100);
	} catch (...) {
		CompanionManager::instance()->error("companion control task failed");

		ManagedReference<CreatureObject*> companionCreature = companion.get();

		if (CompanionManager::instance()->shouldReschedule(companionCreature, generation))
			schedule(100);
	}
}

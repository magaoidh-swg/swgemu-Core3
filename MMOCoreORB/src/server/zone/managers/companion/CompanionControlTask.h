/*
				Copyright <SWGEmu>
		See file COPYING for copying conditions.
*/

#ifndef COMPANIONCONTROLTASK_H_
#define COMPANIONCONTROLTASK_H_

#include "server/zone/objects/creature/CreatureObject.h"

class CompanionControlTask : public Task {
public:
	ManagedWeakReference<CreatureObject*> companion;
	ManagedWeakReference<CreatureObject*> owner;
	int generation;

	CompanionControlTask(CreatureObject* companionCreature, CreatureObject* ownerCreature, int generation);

	void run();
};

#endif /* COMPANIONCONTROLTASK_H_ */

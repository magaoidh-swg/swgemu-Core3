/*
 * LuaArmorObject.h
 *
 * Screenplay wrapper for ArmorObject. Does not add persistent members.
 */

#ifndef LUAARMOROBJECT_H_
#define LUAARMOROBJECT_H_

#include "engine/engine.h"
#include "server/zone/objects/tangible/LuaTangibleObject.h"

namespace server {
namespace zone {
namespace objects {
namespace tangible {
namespace wearables {

	class ArmorObject;

	class LuaArmorObject : public LuaTangibleObject {
	public:
		static const char className[];
		static Luna<LuaArmorObject>::RegType Register[];

		LuaArmorObject(lua_State* L);
		~LuaArmorObject();

		int _setObject(lua_State* L);

		int setHealthEncumbrance(lua_State* L);
		int getHealthEncumbrance(lua_State* L);
		int setActionEncumbrance(lua_State* L);
		int getActionEncumbrance(lua_State* L);
		int setMindEncumbrance(lua_State* L);
		int getMindEncumbrance(lua_State* L);
		int setKinetic(lua_State* L);
		int getKinetic(lua_State* L);
		int setEnergy(lua_State* L);
		int getEnergy(lua_State* L);
		int setElectricity(lua_State* L);
		int getElectricity(lua_State* L);
		int setStun(lua_State* L);
		int getStun(lua_State* L);
		int setBlast(lua_State* L);
		int getBlast(lua_State* L);
		int setHeat(lua_State* L);
		int getHeat(lua_State* L);
		int setCold(lua_State* L);
		int getCold(lua_State* L);
		int setAcid(lua_State* L);
		int getAcid(lua_State* L);
		int setLightSaber(lua_State* L);
		int getLightSaber(lua_State* L);
		int setSpecialResists(lua_State* L);
		int getSpecialResists(lua_State* L);
		int setVulnerabilities(lua_State* L);
		int getVulnerabilities(lua_State* L);
		int setBaseProtection(lua_State* L);
		int getBaseProtection(lua_State* L);
		int setSpecialProtection(lua_State* L);
		int getSpecialProtection(lua_State* L);
		int setRating(lua_State* L);
		int getRating(lua_State* L);
		int setEffectivenessSlice(lua_State* L);
		int setEncumbranceSlice(lua_State* L);
		int addSkillMod(lua_State* L);

	private:
		ArmorObject* realObject;
	};

}
}
}
}
}

using namespace server::zone::objects::tangible::wearables;

#endif /* LUAARMOROBJECT_H_ */

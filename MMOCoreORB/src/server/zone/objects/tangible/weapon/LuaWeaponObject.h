/*
 * LuaWeaponObject.h
 *
 * Screenplay wrapper for WeaponObject. Does not add persistent members.
 */

#ifndef LUAWEAPONOBJECT_H_
#define LUAWEAPONOBJECT_H_

#include "engine/engine.h"
#include "server/zone/objects/tangible/LuaTangibleObject.h"

namespace server {
namespace zone {
namespace objects {
namespace tangible {
namespace weapon {

	class WeaponObject;

	class LuaWeaponObject : public LuaTangibleObject {
	public:
		static const char className[];
		static Luna<LuaWeaponObject>::RegType Register[];

		LuaWeaponObject(lua_State* L);
		~LuaWeaponObject();

		int _setObject(lua_State* L);

		int setMinDamage(lua_State* L);
		int getMinDamage(lua_State* L);
		int setMaxDamage(lua_State* L);
		int getMaxDamage(lua_State* L);
		int setAttackSpeed(lua_State* L);
		int getAttackSpeed(lua_State* L);
		int setWoundsRatio(lua_State* L);
		int getWoundsRatio(lua_State* L);
		int setHealthAttackCost(lua_State* L);
		int getHealthAttackCost(lua_State* L);
		int setActionAttackCost(lua_State* L);
		int getActionAttackCost(lua_State* L);
		int setMindAttackCost(lua_State* L);
		int getMindAttackCost(lua_State* L);
		int setArmorPiercing(lua_State* L);
		int getArmorPiercing(lua_State* L);
		int setDamageType(lua_State* L);
		int getDamageType(lua_State* L);
		int setForceCost(lua_State* L);
		int getForceCost(lua_State* L);
		int setBladeColor(lua_State* L);
		int getBladeColor(lua_State* L);
		int setPointBlankAccuracy(lua_State* L);
		int getPointBlankAccuracy(lua_State* L);
		int setPointBlankRange(lua_State* L);
		int getPointBlankRange(lua_State* L);
		int setIdealRange(lua_State* L);
		int getIdealRange(lua_State* L);
		int setIdealAccuracy(lua_State* L);
		int getIdealAccuracy(lua_State* L);
		int setMaxRange(lua_State* L);
		int getMaxRange(lua_State* L);
		int setMaxRangeAccuracy(lua_State* L);
		int getMaxRangeAccuracy(lua_State* L);
		int createChildObjects(lua_State* L);
		int addDot(lua_State* L);
		int getNumberOfDots(lua_State* L);
		int addSkillMod(lua_State* L);
		int setDamageSlice(lua_State* L);
		int setSpeedSlice(lua_State* L);

	private:
		WeaponObject* realObject;
	};

}
}
}
}
}

using namespace server::zone::objects::tangible::weapon;

#endif /* LUAWEAPONOBJECT_H_ */

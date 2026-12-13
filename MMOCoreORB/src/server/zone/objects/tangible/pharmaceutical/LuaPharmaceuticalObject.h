/*
 * LuaPharmaceuticalObject.h
 *
 * Screenplay wrapper for medicine packs. Does not add persistent members.
 */

#ifndef LUAPHARMACEUTICALOBJECT_H_
#define LUAPHARMACEUTICALOBJECT_H_

#include "engine/engine.h"
#include "server/zone/objects/tangible/LuaTangibleObject.h"

namespace server {
namespace zone {
namespace objects {
namespace tangible {
namespace pharmaceutical {

	class PharmaceuticalObject;

	class LuaPharmaceuticalObject : public LuaTangibleObject {
	public:
		static const char className[];
		static Luna<LuaPharmaceuticalObject>::RegType Register[];

		LuaPharmaceuticalObject(lua_State* L);
		~LuaPharmaceuticalObject();

		int _setObject(lua_State* L);

		int setEffectiveness(lua_State* L);
		int getEffectiveness(lua_State* L);
		int setMedicineUseRequired(lua_State* L);
		int getMedicineUseRequired(lua_State* L);
		int setDuration(lua_State* L);
		int getDuration(lua_State* L);
		int setAttribute(lua_State* L);
		int getAttribute(lua_State* L);
		int setAbsorption(lua_State* L);
		int getAbsorption(lua_State* L);
		int setRange(lua_State* L);
		int getRange(lua_State* L);
		int setArea(lua_State* L);
		int getArea(lua_State* L);
		int setRangeMod(lua_State* L);
		int getRangeMod(lua_State* L);
		int setHealthWoundHealed(lua_State* L);
		int getHealthWoundHealed(lua_State* L);
		int setHealthHealed(lua_State* L);
		int getHealthHealed(lua_State* L);
		int setActionWoundHealed(lua_State* L);
		int getActionWoundHealed(lua_State* L);
		int setActionHealed(lua_State* L);
		int getActionHealed(lua_State* L);
		int setMindWoundHealed(lua_State* L);
		int getMindWoundHealed(lua_State* L);
		int setMindHealed(lua_State* L);
		int getMindHealed(lua_State* L);

	private:
		PharmaceuticalObject* realObject;
	};

}
}
}
}
}

using namespace server::zone::objects::tangible::pharmaceutical;

#endif /* LUAPHARMACEUTICALOBJECT_H_ */

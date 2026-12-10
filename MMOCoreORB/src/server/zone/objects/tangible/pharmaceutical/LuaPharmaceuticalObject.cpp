/*
 * LuaPharmaceuticalObject.cpp
 *
 * Screenplay wrapper for medicine packs. Does not add persistent members.
 * Subclass setters no-op when the object is a different pack.
 */

#include "LuaPharmaceuticalObject.h"
#include "server/zone/objects/tangible/pharmaceutical/PharmaceuticalObject.h"
#include "server/zone/objects/tangible/pharmaceutical/StimPack.h"
#include "server/zone/objects/tangible/pharmaceutical/RangedStimPack.h"
#include "server/zone/objects/tangible/pharmaceutical/EnhancePack.h"
#include "server/zone/objects/tangible/pharmaceutical/WoundPack.h"
#include "server/zone/objects/tangible/pharmaceutical/CurePack.h"
#include "server/zone/objects/tangible/pharmaceutical/RevivePack.h"

const char LuaPharmaceuticalObject::className[] = "LuaPharmaceuticalObject";

Luna<LuaPharmaceuticalObject>::RegType LuaPharmaceuticalObject::Register[] = {
		{ "_setObject", &LuaPharmaceuticalObject::_setObject },
		{ "_getObject", &LuaSceneObject::_getObject },
		{ "setCraftersName", &LuaTangibleObject::setCraftersName },
		{ "getCraftersName", &LuaTangibleObject::getCraftersName },
		{ "setCraftersID", &LuaTangibleObject::setCraftersID },
		{ "getCraftersID", &LuaTangibleObject::getCraftersID },
		{ "setUseCount", &LuaTangibleObject::setUseCount },
		{ "getUseCount", &LuaTangibleObject::getUseCount },
		{ "setMaxCondition", &LuaTangibleObject::setMaxCondition },
		{ "getMaxCondition", &LuaTangibleObject::getMaxCondition },
		{ "setEffectiveness", &LuaPharmaceuticalObject::setEffectiveness },
		{ "getEffectiveness", &LuaPharmaceuticalObject::getEffectiveness },
		{ "setMedicineUseRequired", &LuaPharmaceuticalObject::setMedicineUseRequired },
		{ "getMedicineUseRequired", &LuaPharmaceuticalObject::getMedicineUseRequired },
		{ "setDuration", &LuaPharmaceuticalObject::setDuration },
		{ "getDuration", &LuaPharmaceuticalObject::getDuration },
		{ "setAttribute", &LuaPharmaceuticalObject::setAttribute },
		{ "getAttribute", &LuaPharmaceuticalObject::getAttribute },
		{ "setAbsorption", &LuaPharmaceuticalObject::setAbsorption },
		{ "getAbsorption", &LuaPharmaceuticalObject::getAbsorption },
		{ "setRange", &LuaPharmaceuticalObject::setRange },
		{ "getRange", &LuaPharmaceuticalObject::getRange },
		{ "setArea", &LuaPharmaceuticalObject::setArea },
		{ "getArea", &LuaPharmaceuticalObject::getArea },
		{ "setRangeMod", &LuaPharmaceuticalObject::setRangeMod },
		{ "getRangeMod", &LuaPharmaceuticalObject::getRangeMod },
		{ "setHealthWoundHealed", &LuaPharmaceuticalObject::setHealthWoundHealed },
		{ "getHealthWoundHealed", &LuaPharmaceuticalObject::getHealthWoundHealed },
		{ "setHealthHealed", &LuaPharmaceuticalObject::setHealthHealed },
		{ "getHealthHealed", &LuaPharmaceuticalObject::getHealthHealed },
		{ "setActionWoundHealed", &LuaPharmaceuticalObject::setActionWoundHealed },
		{ "getActionWoundHealed", &LuaPharmaceuticalObject::getActionWoundHealed },
		{ "setActionHealed", &LuaPharmaceuticalObject::setActionHealed },
		{ "getActionHealed", &LuaPharmaceuticalObject::getActionHealed },
		{ "setMindWoundHealed", &LuaPharmaceuticalObject::setMindWoundHealed },
		{ "getMindWoundHealed", &LuaPharmaceuticalObject::getMindWoundHealed },
		{ "setMindHealed", &LuaPharmaceuticalObject::setMindHealed },
		{ "getMindHealed", &LuaPharmaceuticalObject::getMindHealed },
		{ 0, 0 }
};

LuaPharmaceuticalObject::LuaPharmaceuticalObject(lua_State* L) : LuaTangibleObject(L), realObject(nullptr) {
#ifdef DYNAMIC_CAST_LUAOBJECTS
	realObject = dynamic_cast<PharmaceuticalObject*>(_getRealSceneObject());

	E3_ASSERT(!_getRealSceneObject() || realObject != nullptr);
#else
	realObject = static_cast<PharmaceuticalObject*>(lua_touserdata(L, 1));
#endif
}

LuaPharmaceuticalObject::~LuaPharmaceuticalObject() {
}

int LuaPharmaceuticalObject::_setObject(lua_State* L) {
	LuaTangibleObject::_setObject(L);

#ifdef DYNAMIC_CAST_LUAOBJECTS
	auto obj = dynamic_cast<PharmaceuticalObject*>(_getRealSceneObject());

	if (obj != realObject)
		realObject = obj;

	E3_ASSERT(!_getRealSceneObject() || realObject != nullptr);
#else
	auto obj = static_cast<PharmaceuticalObject*>(lua_touserdata(L, -1));

	if (realObject != obj)
		realObject = obj;
#endif

	return 0;
}

int LuaPharmaceuticalObject::setEffectiveness(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);

	if (auto pack = dynamic_cast<EnhancePack*>(realObject))
		pack->setEffectiveness(value);
	else if (auto pack = dynamic_cast<WoundPack*>(realObject))
		pack->setEffectiveness(value);
	else if (auto pack = dynamic_cast<CurePack*>(realObject))
		pack->setEffectiveness(value);
	else if (auto pack = dynamic_cast<StimPack*>(realObject))
		pack->setEffectiveness(value);

	return 0;
}

int LuaPharmaceuticalObject::getEffectiveness(lua_State* L) {
	if (auto pack = dynamic_cast<EnhancePack*>(realObject))
		lua_pushnumber(L, pack->getEffectiveness());
	else if (auto pack = dynamic_cast<WoundPack*>(realObject))
		lua_pushnumber(L, pack->getEffectiveness());
	else if (auto pack = dynamic_cast<CurePack*>(realObject))
		lua_pushnumber(L, pack->getEffectiveness());
	else if (auto pack = dynamic_cast<StimPack*>(realObject))
		lua_pushnumber(L, pack->getEffectiveness());
	else
		lua_pushnil(L);

	return 1;
}

int LuaPharmaceuticalObject::setMedicineUseRequired(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setMedicineUseRequired(value);
	return 0;
}

int LuaPharmaceuticalObject::getMedicineUseRequired(lua_State* L) {
	lua_pushinteger(L, realObject->getMedicineUseRequired());
	return 1;
}

int LuaPharmaceuticalObject::setDuration(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);

	if (auto pack = dynamic_cast<EnhancePack*>(realObject))
		pack->setDuration(value);

	return 0;
}

int LuaPharmaceuticalObject::getDuration(lua_State* L) {
	if (auto pack = dynamic_cast<EnhancePack*>(realObject))
		lua_pushnumber(L, pack->getDuration());
	else
		lua_pushnil(L);

	return 1;
}

int LuaPharmaceuticalObject::setAttribute(lua_State* L) {
	byte value = (byte) lua_tointeger(L, -1);
	Locker locker(realObject);

	if (auto pack = dynamic_cast<EnhancePack*>(realObject))
		pack->setAttribute(value);
	else if (auto pack = dynamic_cast<WoundPack*>(realObject))
		pack->setAttribute(value);

	return 0;
}

int LuaPharmaceuticalObject::getAttribute(lua_State* L) {
	if (auto pack = dynamic_cast<EnhancePack*>(realObject))
		lua_pushinteger(L, pack->getAttribute());
	else if (auto pack = dynamic_cast<WoundPack*>(realObject))
		lua_pushinteger(L, pack->getAttribute());
	else
		lua_pushnil(L);

	return 1;
}

int LuaPharmaceuticalObject::setAbsorption(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);

	if (auto pack = dynamic_cast<EnhancePack*>(realObject))
		pack->setAbsorption(value);

	return 0;
}

int LuaPharmaceuticalObject::getAbsorption(lua_State* L) {
	if (auto pack = dynamic_cast<EnhancePack*>(realObject))
		lua_pushnumber(L, pack->getAbsorption());
	else
		lua_pushnil(L);

	return 1;
}

int LuaPharmaceuticalObject::setRange(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);

	if (auto pack = dynamic_cast<RangedStimPack*>(realObject))
		pack->setRange(value);

	return 0;
}

int LuaPharmaceuticalObject::getRange(lua_State* L) {
	if (auto pack = dynamic_cast<RangedStimPack*>(realObject))
		lua_pushnumber(L, pack->getRange(nullptr));
	else
		lua_pushnil(L);

	return 1;
}

int LuaPharmaceuticalObject::setArea(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);

	if (auto pack = dynamic_cast<RangedStimPack*>(realObject))
		pack->setArea(value);
	else if (auto pack = dynamic_cast<CurePack*>(realObject))
		pack->setArea(value);

	return 0;
}

int LuaPharmaceuticalObject::getArea(lua_State* L) {
	if (auto pack = dynamic_cast<RangedStimPack*>(realObject))
		lua_pushnumber(L, pack->getArea());
	else if (auto pack = dynamic_cast<CurePack*>(realObject))
		lua_pushnumber(L, pack->getArea());
	else
		lua_pushnil(L);

	return 1;
}

int LuaPharmaceuticalObject::setRangeMod(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);

	if (auto pack = dynamic_cast<RangedStimPack*>(realObject))
		pack->setRangeMod(value);

	return 0;
}

int LuaPharmaceuticalObject::getRangeMod(lua_State* L) {
	if (auto pack = dynamic_cast<RangedStimPack*>(realObject))
		lua_pushnumber(L, pack->getRangeMod());
	else
		lua_pushnil(L);

	return 1;
}

int LuaPharmaceuticalObject::setHealthWoundHealed(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);

	if (auto pack = dynamic_cast<RevivePack*>(realObject))
		pack->setHealthWoundHealed(value);

	return 0;
}

int LuaPharmaceuticalObject::getHealthWoundHealed(lua_State* L) {
	if (auto pack = dynamic_cast<RevivePack*>(realObject))
		lua_pushnumber(L, pack->getHealthWoundHealed());
	else
		lua_pushnil(L);

	return 1;
}

int LuaPharmaceuticalObject::setHealthHealed(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);

	if (auto pack = dynamic_cast<RevivePack*>(realObject))
		pack->setHealthHealed(value);

	return 0;
}

int LuaPharmaceuticalObject::getHealthHealed(lua_State* L) {
	if (auto pack = dynamic_cast<RevivePack*>(realObject))
		lua_pushnumber(L, pack->getHealthHealed());
	else
		lua_pushnil(L);

	return 1;
}

int LuaPharmaceuticalObject::setActionWoundHealed(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);

	if (auto pack = dynamic_cast<RevivePack*>(realObject))
		pack->setActionWoundHealed(value);

	return 0;
}

int LuaPharmaceuticalObject::getActionWoundHealed(lua_State* L) {
	if (auto pack = dynamic_cast<RevivePack*>(realObject))
		lua_pushnumber(L, pack->getActionWoundHealed());
	else
		lua_pushnil(L);

	return 1;
}

int LuaPharmaceuticalObject::setActionHealed(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);

	if (auto pack = dynamic_cast<RevivePack*>(realObject))
		pack->setActionHealed(value);

	return 0;
}

int LuaPharmaceuticalObject::getActionHealed(lua_State* L) {
	if (auto pack = dynamic_cast<RevivePack*>(realObject))
		lua_pushnumber(L, pack->getActionHealed());
	else
		lua_pushnil(L);

	return 1;
}

int LuaPharmaceuticalObject::setMindWoundHealed(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);

	if (auto pack = dynamic_cast<RevivePack*>(realObject))
		pack->setMindWoundHealed(value);

	return 0;
}

int LuaPharmaceuticalObject::getMindWoundHealed(lua_State* L) {
	if (auto pack = dynamic_cast<RevivePack*>(realObject))
		lua_pushnumber(L, pack->getMindWoundHealed());
	else
		lua_pushnil(L);

	return 1;
}

int LuaPharmaceuticalObject::setMindHealed(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);

	if (auto pack = dynamic_cast<RevivePack*>(realObject))
		pack->setMindHealed(value);

	return 0;
}

int LuaPharmaceuticalObject::getMindHealed(lua_State* L) {
	if (auto pack = dynamic_cast<RevivePack*>(realObject))
		lua_pushnumber(L, pack->getMindHealed());
	else
		lua_pushnil(L);

	return 1;
}

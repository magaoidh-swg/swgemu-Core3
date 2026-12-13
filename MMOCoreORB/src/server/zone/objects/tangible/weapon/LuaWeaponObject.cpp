/*
 * LuaWeaponObject.cpp
 *
 * Screenplay wrapper for WeaponObject. Does not add persistent members.
 */

#include "LuaWeaponObject.h"
#include "server/zone/objects/tangible/weapon/WeaponObject.h"
#include "server/zone/managers/skill/SkillModManager.h"

const char LuaWeaponObject::className[] = "LuaWeaponObject";

Luna<LuaWeaponObject>::RegType LuaWeaponObject::Register[] = {
		{ "_setObject", &LuaWeaponObject::_setObject },
		{ "_getObject", &LuaSceneObject::_getObject },
		{ "setCraftersName", &LuaTangibleObject::setCraftersName },
		{ "getCraftersName", &LuaTangibleObject::getCraftersName },
		{ "setCraftersID", &LuaTangibleObject::setCraftersID },
		{ "getCraftersID", &LuaTangibleObject::getCraftersID },
		{ "setUseCount", &LuaTangibleObject::setUseCount },
		{ "getUseCount", &LuaTangibleObject::getUseCount },
		{ "setMaxCondition", &LuaTangibleObject::setMaxCondition },
		{ "getMaxCondition", &LuaTangibleObject::getMaxCondition },
		{ "setConditionDamage", &LuaTangibleObject::setConditionDamage },
		{ "getConditionDamage", &LuaTangibleObject::getConditionDamage },
		{ "setSliced", &LuaTangibleObject::setSliced },
		{ "isSliced", &LuaTangibleObject::isSliced },
		{ "setMinDamage", &LuaWeaponObject::setMinDamage },
		{ "getMinDamage", &LuaWeaponObject::getMinDamage },
		{ "setMaxDamage", &LuaWeaponObject::setMaxDamage },
		{ "getMaxDamage", &LuaWeaponObject::getMaxDamage },
		{ "setAttackSpeed", &LuaWeaponObject::setAttackSpeed },
		{ "getAttackSpeed", &LuaWeaponObject::getAttackSpeed },
		{ "setWoundsRatio", &LuaWeaponObject::setWoundsRatio },
		{ "getWoundsRatio", &LuaWeaponObject::getWoundsRatio },
		{ "setHealthAttackCost", &LuaWeaponObject::setHealthAttackCost },
		{ "getHealthAttackCost", &LuaWeaponObject::getHealthAttackCost },
		{ "setActionAttackCost", &LuaWeaponObject::setActionAttackCost },
		{ "getActionAttackCost", &LuaWeaponObject::getActionAttackCost },
		{ "setMindAttackCost", &LuaWeaponObject::setMindAttackCost },
		{ "getMindAttackCost", &LuaWeaponObject::getMindAttackCost },
		{ "setArmorPiercing", &LuaWeaponObject::setArmorPiercing },
		{ "getArmorPiercing", &LuaWeaponObject::getArmorPiercing },
		{ "setDamageType", &LuaWeaponObject::setDamageType },
		{ "getDamageType", &LuaWeaponObject::getDamageType },
		{ "setForceCost", &LuaWeaponObject::setForceCost },
		{ "getForceCost", &LuaWeaponObject::getForceCost },
		{ "setBladeColor", &LuaWeaponObject::setBladeColor },
		{ "getBladeColor", &LuaWeaponObject::getBladeColor },
		{ "setPointBlankAccuracy", &LuaWeaponObject::setPointBlankAccuracy },
		{ "getPointBlankAccuracy", &LuaWeaponObject::getPointBlankAccuracy },
		{ "setPointBlankRange", &LuaWeaponObject::setPointBlankRange },
		{ "getPointBlankRange", &LuaWeaponObject::getPointBlankRange },
		{ "setIdealRange", &LuaWeaponObject::setIdealRange },
		{ "getIdealRange", &LuaWeaponObject::getIdealRange },
		{ "setIdealAccuracy", &LuaWeaponObject::setIdealAccuracy },
		{ "getIdealAccuracy", &LuaWeaponObject::getIdealAccuracy },
		{ "setMaxRange", &LuaWeaponObject::setMaxRange },
		{ "getMaxRange", &LuaWeaponObject::getMaxRange },
		{ "setMaxRangeAccuracy", &LuaWeaponObject::setMaxRangeAccuracy },
		{ "getMaxRangeAccuracy", &LuaWeaponObject::getMaxRangeAccuracy },
		{ "createChildObjects", &LuaWeaponObject::createChildObjects },
		{ "addDot", &LuaWeaponObject::addDot },
		{ "getNumberOfDots", &LuaWeaponObject::getNumberOfDots },
		{ "addSkillMod", &LuaWeaponObject::addSkillMod },
		{ "setDamageSlice", &LuaWeaponObject::setDamageSlice },
		{ "setSpeedSlice", &LuaWeaponObject::setSpeedSlice },
		{ 0, 0 }
};

LuaWeaponObject::LuaWeaponObject(lua_State* L) : LuaTangibleObject(L), realObject(nullptr) {
#ifdef DYNAMIC_CAST_LUAOBJECTS
	realObject = dynamic_cast<WeaponObject*>(_getRealSceneObject());

	E3_ASSERT(!_getRealSceneObject() || realObject != nullptr);
#else
	realObject = static_cast<WeaponObject*>(lua_touserdata(L, 1));
#endif
}

LuaWeaponObject::~LuaWeaponObject() {
}

int LuaWeaponObject::_setObject(lua_State* L) {
	LuaTangibleObject::_setObject(L);

#ifdef DYNAMIC_CAST_LUAOBJECTS
	auto obj = dynamic_cast<WeaponObject*>(_getRealSceneObject());

	if (obj != realObject)
		realObject = obj;

	E3_ASSERT(!_getRealSceneObject() || realObject != nullptr);
#else
	auto obj = static_cast<WeaponObject*>(lua_touserdata(L, -1));

	if (realObject != obj)
		realObject = obj;
#endif

	return 0;
}

int LuaWeaponObject::setMinDamage(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setMinDamage(value);
	return 0;
}

int LuaWeaponObject::getMinDamage(lua_State* L) {
	lua_pushnumber(L, realObject->getMinDamage(false));
	return 1;
}

int LuaWeaponObject::setMaxDamage(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setMaxDamage(value);
	return 0;
}

int LuaWeaponObject::getMaxDamage(lua_State* L) {
	lua_pushnumber(L, realObject->getMaxDamage(false));
	return 1;
}

int LuaWeaponObject::setAttackSpeed(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setAttackSpeed(value);
	return 0;
}

int LuaWeaponObject::getAttackSpeed(lua_State* L) {
	lua_pushnumber(L, realObject->getAttackSpeed(false));
	return 1;
}

int LuaWeaponObject::setWoundsRatio(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setWoundsRatio(value);
	return 0;
}

int LuaWeaponObject::getWoundsRatio(lua_State* L) {
	lua_pushnumber(L, realObject->getWoundsRatio(false));
	return 1;
}

int LuaWeaponObject::setHealthAttackCost(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setHealthAttackCost(value);
	return 0;
}

int LuaWeaponObject::getHealthAttackCost(lua_State* L) {
	lua_pushinteger(L, realObject->getHealthAttackCost(false));
	return 1;
}

int LuaWeaponObject::setActionAttackCost(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setActionAttackCost(value);
	return 0;
}

int LuaWeaponObject::getActionAttackCost(lua_State* L) {
	lua_pushinteger(L, realObject->getActionAttackCost(false));
	return 1;
}

int LuaWeaponObject::setMindAttackCost(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setMindAttackCost(value);
	return 0;
}

int LuaWeaponObject::getMindAttackCost(lua_State* L) {
	lua_pushinteger(L, realObject->getMindAttackCost(false));
	return 1;
}

int LuaWeaponObject::setArmorPiercing(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setArmorPiercing(value);
	return 0;
}

int LuaWeaponObject::getArmorPiercing(lua_State* L) {
	lua_pushinteger(L, realObject->getArmorPiercing());
	return 1;
}

int LuaWeaponObject::setDamageType(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setDamageType(value);
	return 0;
}

int LuaWeaponObject::getDamageType(lua_State* L) {
	lua_pushinteger(L, realObject->getDamageType());
	return 1;
}

int LuaWeaponObject::setForceCost(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setForceCost(value);
	return 0;
}

int LuaWeaponObject::getForceCost(lua_State* L) {
	lua_pushnumber(L, realObject->getForceCost());
	return 1;
}

int LuaWeaponObject::setBladeColor(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setBladeColor(value);
	return 0;
}

int LuaWeaponObject::getBladeColor(lua_State* L) {
	lua_pushinteger(L, realObject->getBladeColor());
	return 1;
}

int LuaWeaponObject::setPointBlankAccuracy(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setPointBlankAccuracy(value);
	return 0;
}

int LuaWeaponObject::getPointBlankAccuracy(lua_State* L) {
	lua_pushinteger(L, realObject->getPointBlankAccuracy(false));
	return 1;
}

int LuaWeaponObject::setPointBlankRange(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setPointBlankRange(value);
	return 0;
}

int LuaWeaponObject::getPointBlankRange(lua_State* L) {
	lua_pushinteger(L, realObject->getPointBlankRange(false));
	return 1;
}

int LuaWeaponObject::setIdealRange(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setIdealRange(value);
	return 0;
}

int LuaWeaponObject::getIdealRange(lua_State* L) {
	lua_pushinteger(L, realObject->getIdealRange(false));
	return 1;
}

int LuaWeaponObject::setIdealAccuracy(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setIdealAccuracy(value);
	return 0;
}

int LuaWeaponObject::getIdealAccuracy(lua_State* L) {
	lua_pushinteger(L, realObject->getIdealAccuracy(false));
	return 1;
}

int LuaWeaponObject::setMaxRange(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setMaxRange(value);
	return 0;
}

int LuaWeaponObject::getMaxRange(lua_State* L) {
	lua_pushinteger(L, realObject->getMaxRange(false));
	return 1;
}

int LuaWeaponObject::setMaxRangeAccuracy(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setMaxRangeAccuracy(value);
	return 0;
}

int LuaWeaponObject::getMaxRangeAccuracy(lua_State* L) {
	lua_pushinteger(L, realObject->getMaxRangeAccuracy(false));
	return 1;
}

int LuaWeaponObject::createChildObjects(lua_State* L) {
	Locker locker(realObject);

	// giveItem does not create the saber crystal inventory. A second call
	// would insert another copy of every child on the template.
	if (realObject->getSlottedObject("saber_inv") != nullptr) {
		lua_pushboolean(L, true);
		return 1;
	}

	realObject->createChildObjects();
	lua_pushboolean(L, realObject->getSlottedObject("saber_inv") != nullptr);
	return 1;
}

int LuaWeaponObject::addDot(lua_State* L) {
	int type = lua_tointeger(L, -6);
	int attribute = lua_tointeger(L, -5);
	int strength = lua_tointeger(L, -4);
	int duration = lua_tointeger(L, -3);
	int potency = lua_tointeger(L, -2);
	int uses = lua_tointeger(L, -1);

	Locker locker(realObject);

	realObject->addDotType(type);
	realObject->addDotAttribute(attribute);
	realObject->addDotStrength(strength);
	realObject->addDotDuration(duration);
	realObject->addDotPotency(potency);
	realObject->addDotUses(uses);

	return 0;
}

int LuaWeaponObject::getNumberOfDots(lua_State* L) {
	lua_pushinteger(L, realObject->getNumberOfDots());
	return 1;
}

int LuaWeaponObject::addSkillMod(lua_State* L) {
	const char* name = lua_tostring(L, -2);
	int value = lua_tointeger(L, -1);

	if (name == nullptr)
		return 0;

	Locker locker(realObject);

	String modName(name);
	realObject->addSkillMod(SkillModManager::WEARABLE, modName, value, true);

	return 0;
}

int LuaWeaponObject::setDamageSlice(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setDamageSlice(value);
	return 0;
}

int LuaWeaponObject::setSpeedSlice(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setSpeedSlice(value);
	return 0;
}

/*
 * LuaArmorObject.cpp
 *
 * Screenplay wrapper for ArmorObject. Does not add persistent members.
 */

#include "LuaArmorObject.h"
#include "server/zone/objects/tangible/wearables/ArmorObject.h"
#include "server/zone/managers/skill/SkillModManager.h"

const char LuaArmorObject::className[] = "LuaArmorObject";

Luna<LuaArmorObject>::RegType LuaArmorObject::Register[] = {
		{ "_setObject", &LuaArmorObject::_setObject },
		{ "_getObject", &LuaSceneObject::_getObject },
		{ "setCraftersName", &LuaTangibleObject::setCraftersName },
		{ "getCraftersName", &LuaTangibleObject::getCraftersName },
		{ "setCraftersID", &LuaTangibleObject::setCraftersID },
		{ "getCraftersID", &LuaTangibleObject::getCraftersID },
		{ "setMaxCondition", &LuaTangibleObject::setMaxCondition },
		{ "getMaxCondition", &LuaTangibleObject::getMaxCondition },
		{ "setConditionDamage", &LuaTangibleObject::setConditionDamage },
		{ "getConditionDamage", &LuaTangibleObject::getConditionDamage },
		{ "setSliced", &LuaTangibleObject::setSliced },
		{ "isSliced", &LuaTangibleObject::isSliced },
		{ "setHealthEncumbrance", &LuaArmorObject::setHealthEncumbrance },
		{ "getHealthEncumbrance", &LuaArmorObject::getHealthEncumbrance },
		{ "setActionEncumbrance", &LuaArmorObject::setActionEncumbrance },
		{ "getActionEncumbrance", &LuaArmorObject::getActionEncumbrance },
		{ "setMindEncumbrance", &LuaArmorObject::setMindEncumbrance },
		{ "getMindEncumbrance", &LuaArmorObject::getMindEncumbrance },
		{ "setKinetic", &LuaArmorObject::setKinetic },
		{ "getKinetic", &LuaArmorObject::getKinetic },
		{ "setEnergy", &LuaArmorObject::setEnergy },
		{ "getEnergy", &LuaArmorObject::getEnergy },
		{ "setElectricity", &LuaArmorObject::setElectricity },
		{ "getElectricity", &LuaArmorObject::getElectricity },
		{ "setStun", &LuaArmorObject::setStun },
		{ "getStun", &LuaArmorObject::getStun },
		{ "setBlast", &LuaArmorObject::setBlast },
		{ "getBlast", &LuaArmorObject::getBlast },
		{ "setHeat", &LuaArmorObject::setHeat },
		{ "getHeat", &LuaArmorObject::getHeat },
		{ "setCold", &LuaArmorObject::setCold },
		{ "getCold", &LuaArmorObject::getCold },
		{ "setAcid", &LuaArmorObject::setAcid },
		{ "getAcid", &LuaArmorObject::getAcid },
		{ "setLightSaber", &LuaArmorObject::setLightSaber },
		{ "getLightSaber", &LuaArmorObject::getLightSaber },
		{ "setSpecialResists", &LuaArmorObject::setSpecialResists },
		{ "getSpecialResists", &LuaArmorObject::getSpecialResists },
		{ "setVulnerabilities", &LuaArmorObject::setVulnerabilities },
		{ "getVulnerabilities", &LuaArmorObject::getVulnerabilities },
		{ "setBaseProtection", &LuaArmorObject::setBaseProtection },
		{ "getBaseProtection", &LuaArmorObject::getBaseProtection },
		{ "setSpecialProtection", &LuaArmorObject::setSpecialProtection },
		{ "getSpecialProtection", &LuaArmorObject::getSpecialProtection },
		{ "setRating", &LuaArmorObject::setRating },
		{ "getRating", &LuaArmorObject::getRating },
		{ "setEffectivenessSlice", &LuaArmorObject::setEffectivenessSlice },
		{ "setEncumbranceSlice", &LuaArmorObject::setEncumbranceSlice },
		{ "addSkillMod", &LuaArmorObject::addSkillMod },
		{ 0, 0 }
};

LuaArmorObject::LuaArmorObject(lua_State* L) : LuaTangibleObject(L), realObject(nullptr) {
#ifdef DYNAMIC_CAST_LUAOBJECTS
	realObject = dynamic_cast<ArmorObject*>(_getRealSceneObject());

	E3_ASSERT(!_getRealSceneObject() || realObject != nullptr);
#else
	realObject = static_cast<ArmorObject*>(lua_touserdata(L, 1));
#endif
}

LuaArmorObject::~LuaArmorObject() {
}

int LuaArmorObject::_setObject(lua_State* L) {
	LuaTangibleObject::_setObject(L);

#ifdef DYNAMIC_CAST_LUAOBJECTS
	auto obj = dynamic_cast<ArmorObject*>(_getRealSceneObject());

	if (obj != realObject)
		realObject = obj;

	E3_ASSERT(!_getRealSceneObject() || realObject != nullptr);
#else
	auto obj = static_cast<ArmorObject*>(lua_touserdata(L, -1));

	if (realObject != obj)
		realObject = obj;
#endif

	return 0;
}

int LuaArmorObject::setHealthEncumbrance(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setHealthEncumbrance(value);
	return 0;
}

int LuaArmorObject::getHealthEncumbrance(lua_State* L) {
	lua_pushinteger(L, realObject->getHealthEncumbrance());
	return 1;
}

int LuaArmorObject::setActionEncumbrance(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setActionEncumbrance(value);
	return 0;
}

int LuaArmorObject::getActionEncumbrance(lua_State* L) {
	lua_pushinteger(L, realObject->getActionEncumbrance());
	return 1;
}

int LuaArmorObject::setMindEncumbrance(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setMindEncumbrance(value);
	return 0;
}

int LuaArmorObject::getMindEncumbrance(lua_State* L) {
	lua_pushinteger(L, realObject->getMindEncumbrance());
	return 1;
}

int LuaArmorObject::setKinetic(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setKinetic(value);
	return 0;
}

int LuaArmorObject::getKinetic(lua_State* L) {
	lua_pushnumber(L, realObject->getKinetic());
	return 1;
}

int LuaArmorObject::setEnergy(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setEnergy(value);
	return 0;
}

int LuaArmorObject::getEnergy(lua_State* L) {
	lua_pushnumber(L, realObject->getEnergy());
	return 1;
}

int LuaArmorObject::setElectricity(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setElectricity(value);
	return 0;
}

int LuaArmorObject::getElectricity(lua_State* L) {
	lua_pushnumber(L, realObject->getElectricity());
	return 1;
}

int LuaArmorObject::setStun(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setStun(value);
	return 0;
}

int LuaArmorObject::getStun(lua_State* L) {
	lua_pushnumber(L, realObject->getStun());
	return 1;
}

int LuaArmorObject::setBlast(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setBlast(value);
	return 0;
}

int LuaArmorObject::getBlast(lua_State* L) {
	lua_pushnumber(L, realObject->getBlast());
	return 1;
}

int LuaArmorObject::setHeat(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setHeat(value);
	return 0;
}

int LuaArmorObject::getHeat(lua_State* L) {
	lua_pushnumber(L, realObject->getHeat());
	return 1;
}

int LuaArmorObject::setCold(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setCold(value);
	return 0;
}

int LuaArmorObject::getCold(lua_State* L) {
	lua_pushnumber(L, realObject->getCold());
	return 1;
}

int LuaArmorObject::setAcid(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setAcid(value);
	return 0;
}

int LuaArmorObject::getAcid(lua_State* L) {
	lua_pushnumber(L, realObject->getAcid());
	return 1;
}

int LuaArmorObject::setLightSaber(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setLightSaber(value);
	return 0;
}

int LuaArmorObject::getLightSaber(lua_State* L) {
	lua_pushnumber(L, realObject->getLightSaber());
	return 1;
}

int LuaArmorObject::setSpecialResists(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setSpecialResists(value);
	return 0;
}

int LuaArmorObject::getSpecialResists(lua_State* L) {
	lua_pushinteger(L, realObject->getSpecialResists());
	return 1;
}

int LuaArmorObject::setVulnerabilities(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setVulnerabilities(value);
	return 0;
}

int LuaArmorObject::getVulnerabilities(lua_State* L) {
	lua_pushinteger(L, realObject->getVulnerabilities());
	return 1;
}

int LuaArmorObject::setBaseProtection(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setBaseProtection(value);
	return 0;
}

int LuaArmorObject::getBaseProtection(lua_State* L) {
	lua_pushnumber(L, realObject->getBaseProtection());
	return 1;
}

int LuaArmorObject::setSpecialProtection(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setSpecialProtection(value);
	return 0;
}

int LuaArmorObject::getSpecialProtection(lua_State* L) {
	lua_pushnumber(L, realObject->getSpecialProtection());
	return 1;
}

int LuaArmorObject::setRating(lua_State* L) {
	int value = lua_tointeger(L, -1);
	Locker locker(realObject);
	realObject->setRating(value);
	return 0;
}

int LuaArmorObject::getRating(lua_State* L) {
	lua_pushinteger(L, realObject->getRating());
	return 1;
}

int LuaArmorObject::setEffectivenessSlice(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setEffectivenessSlice(value);
	return 0;
}

int LuaArmorObject::setEncumbranceSlice(lua_State* L) {
	float value = lua_tonumber(L, -1);
	Locker locker(realObject);
	realObject->setEncumbranceSlice(value);
	return 0;
}

int LuaArmorObject::addSkillMod(lua_State* L) {
	const char* name = lua_tostring(L, -2);
	int value = lua_tointeger(L, -1);

	if (name == nullptr)
		return 0;

	Locker locker(realObject);

	String modName(name);
	realObject->addSkillMod(SkillModManager::WEARABLE, modName, value, true);

	return 0;
}

#!/usr/bin/env python3
"""Parser tests for the Lua API reference generator. Standard library only."""

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import generate_lua_api as gen


def analyze_source(text, name="sample.cpp"):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        src = root / "MMOCoreORB" / "src"
        src.mkdir(parents=True)
        (src / name).write_text(text, encoding="utf-8")
        return gen.analyze_tree(src, gen.default_overrides())


class RegisterTests(unittest.TestCase):
    def test_table_methods_and_call_order(self):
        source = r"""
const char LuaThing::className[] = "LuaThing";
Luna<LuaThing>::RegType LuaThing::Register[] = {
    { "getName", &LuaThing::getName },
    { 0, 0 }
};
int LuaThing::getName(lua_State* L) {
    if (checkArgumentCount(L, 2) == 1) {
        return 0;
    }
    int amount = lua_tointeger(L, -1);
    const char* label = lua_tostring(L, -2);
    lua_pushstring(L, label);
    return 1;
}
"""
        model = analyze_source(source)
        self.assertEqual(model["errors"], [])
        cls = model["classes"][0]
        self.assertEqual(cls["lua_name"], "LuaThing")
        method = cls["methods"][0]
        self.assertEqual(method["cpp_function"], "LuaThing::getName")
        self.assertFalse(method["signature"]["arguments_uncertain"])
        sig = method["signature"]["signatures"][0]
        self.assertEqual(sig["count"], 2)
        self.assertEqual([arg["type"] for arg in sig["arguments"]], ["string", "integer"])
        self.assertEqual(method["returns"]["types"], ["string"])
        self.assertTrue(method["safety"]["dereferences_before_null_test"] is False)

    def test_unparsed_register_entry_fails(self):
        source = r"""
Luna<LuaThing>::RegType LuaThing::Register[] = {
    { "ok", &LuaThing::ok },
    { not_a_valid_entry },
    { 0, 0 }
};
int LuaThing::ok(lua_State* L) {
    return 0;
}
"""
        model = analyze_source(source)
        self.assertTrue(any(err["kind"] == "register_table" for err in model["errors"]))

    def test_branching_argument_counts(self):
        source = r"""
int DirectorManager::spawnMobile(lua_State* L) {
    int numberOfArguments = lua_gettop(L);
    if (numberOfArguments != 2 && numberOfArguments != 3) {
        return 0;
    }
    if (numberOfArguments == 2) {
        int parent = lua_tointeger(L, -1);
        const char* zone = lua_tostring(L, -2);
    } else {
        bool extra = lua_toboolean(L, -1);
        int parent = lua_tointeger(L, -2);
        const char* zone = lua_tostring(L, -3);
    }
    lua_pushlightuserdata(L, 0);
    return 1;
}
void DirectorManager::initializeLuaEngine() {
    luaEngine->registerFunction("spawnMobile", spawnMobile);
}
"""
        model = analyze_source(source)
        self.assertEqual(model["errors"], [])
        glob = model["globals"][0]
        self.assertFalse(glob["signature"]["arguments_uncertain"])
        by_count = {sig["count"]: [a["type"] for a in sig["arguments"]] for sig in glob["signature"]["signatures"]}
        self.assertEqual(by_count[2], ["string", "integer"])
        self.assertEqual(by_count[3], ["string", "integer", "boolean"])

    def test_contiguous_indexes_without_gettop_are_not_a_guess(self):
        source = r"""
int LuaThing::teleport(lua_State* L) {
    uint64 parentID = lua_tointeger(L, -1);
    float y = lua_tonumber(L, -2);
    float z = lua_tonumber(L, -3);
    float x = lua_tonumber(L, -4);
    return 0;
}
const char LuaThing::className[] = "LuaThing";
Luna<LuaThing>::RegType LuaThing::Register[] = {
    { "teleport", &LuaThing::teleport },
    { 0, 0 }
};
"""
        model = analyze_source(source)
        self.assertEqual(model["errors"], [])
        method = model["classes"][0]["methods"][0]
        self.assertFalse(method["signature"]["arguments_uncertain"])
        sig = method["signature"]["signatures"][0]
        self.assertEqual([arg["type"] for arg in sig["arguments"]], ["number", "number", "number", "integer"])

    def test_forward_is_read_from_its_target(self):
        source = r"""
int DirectorManager::doThing(lua_State* L) {
	return ThingManager::luaDoThing(L);
}
int ThingManager::luaDoThing(lua_State* L) {
    if (checkArgumentCount(L, 2) == 1) {
        return 0;
    }
    int amount = lua_tointeger(L, -1);
    const char* label = lua_tostring(L, -2);
    return 0;
}
void DirectorManager::initializeLuaEngine() {
    luaEngine->registerFunction("doThing", doThing);
}
"""
        model = analyze_source(source)
        self.assertEqual(model["errors"], [])
        glob = model["globals"][0]
        self.assertFalse(glob["signature"]["arguments_uncertain"])
        self.assertEqual([sig["count"] for sig in glob["signature"]["signatures"]], [2])
        self.assertTrue(any("ThingManager::luaDoThing" in note for note in glob["signature"]["notes"]))

    def test_positional_reads_make_a_negative_guess_uncertain(self):
        source = r"""
int DirectorManager::setList(lua_State* L) {
    CreatureObject* who = creatureArgument(L, 1);
    if (!lua_istable(L, 2))
        return 0;
    lua_rawgeti(L, 2, 1);
    const char* first = lua_tostring(L, -1);
    return 0;
}
void DirectorManager::initializeLuaEngine() {
    luaEngine->registerFunction("setList", setList);
}
"""
        model = analyze_source(source)
        self.assertTrue(model["globals"][0]["signature"]["arguments_uncertain"])

    def test_non_literal_index_is_uncertain(self):
        source = r"""
int DirectorManager::odd(lua_State* L) {
    int idx = lua_tointeger(L, -1);
    int value = lua_tonumber(L, idx);
    lua_pushinteger(L, value);
    return 1;
}
void DirectorManager::initializeLuaEngine() {
    luaEngine->registerFunction("odd", odd);
}
"""
        model = analyze_source(source)
        self.assertTrue(model["globals"][0]["signature"]["arguments_uncertain"])

    def test_commented_register_function_is_ignored(self):
        source = r"""
void DirectorManager::initializeLuaEngine() {
    // luaEngine->registerFunction("nope", nope);
    /* luaEngine->registerFunction("alsoNo", alsoNo); */
    luaEngine->registerFunction("yes", yes);
}
int DirectorManager::yes(lua_State* L) {
    return 0;
}
"""
        model = analyze_source(source)
        self.assertEqual(model["errors"], [])
        self.assertEqual([item["lua_name"] for item in model["globals"]], ["yes"])

    def test_unparsed_register_function_fails(self):
        source = r"""
void DirectorManager::initializeLuaEngine() {
    luaEngine->registerFunction(computedName, yes);
}
"""
        model = analyze_source(source)
        self.assertTrue(any(err["kind"] == "register_function" for err in model["errors"]))


class SafetyTests(unittest.TestCase):
    def test_locker_deref_and_database(self):
        source = r"""
const char LuaCreatureObject::className[] = "LuaCreatureObject";
Luna<LuaCreatureObject>::RegType LuaCreatureObject::Register[] = {
    { "inflictDamage", &LuaCreatureObject::inflictDamage },
    { "healDamage", &LuaCreatureObject::healDamage },
    { "safeRead", &LuaCreatureObject::safeRead },
    { 0, 0 }
};
int LuaCreatureObject::inflictDamage(lua_State* L) {
    int destroy = lua_tonumber(L, -1);
    SceneObject* scene = (SceneObject*) lua_touserdata(L, -2);
    Locker locker(realObject);
    realObject->inflictDamage(scene, 0, 1, destroy);
    return 0;
}
int LuaCreatureObject::healDamage(lua_State* L) {
    int damageHealed = lua_tointeger(L, -2);
    int pool = lua_tointeger(L, -1);
    realObject->healDamage(realObject, pool, damageHealed, true, true);
    return 0;
}
int LuaCreatureObject::safeRead(lua_State* L) {
    if (realObject == nullptr)
        return 0;
    realObject->getX();
    lua_pushinteger(L, 1);
    return 1;
}
"""
        model = analyze_source(source)
        self.assertEqual(model["errors"], [])
        methods = {m["lua_name"]: m for m in model["classes"][0]["methods"]}
        self.assertTrue(methods["inflictDamage"]["safety"]["takes_locker"])
        self.assertTrue(methods["inflictDamage"]["safety"]["dereferences_before_null_test"])
        self.assertTrue(methods["inflictDamage"]["safety"].get("cross_lock"))
        self.assertFalse(methods["healDamage"]["safety"]["takes_locker"])
        self.assertTrue(methods["healDamage"]["safety"]["notes"])
        self.assertFalse(methods["safeRead"]["safety"]["dereferences_before_null_test"])

    def test_override_notes_are_applied(self):
        source = r"""
int DirectorManager::checkInt64Lua(lua_State* L) {
    if (checkArgumentCount(L, 1) == 1) {
        return 0;
    }
    uint64 data = lua_tointeger(L, -1);
    instance()->fatal(data >= 1, "no");
    return 0;
}
void DirectorManager::initializeLuaEngine() {
    luaEngine->registerFunction("checkInt64Lua", checkInt64Lua);
}
"""
        model = analyze_source(source)
        safety = model["globals"][0]["safety"]
        self.assertTrue(safety.get("can_fatal"))
        self.assertTrue(any("fatal" in note for note in safety["notes"]))


class ConstantTests(unittest.TestCase):
    def test_int_long_and_dynamic(self):
        source = r"""
void DirectorManager::initializeLuaEngine() {
    luaEngine->setGlobalInt("UPRIGHT", CreaturePosture::UPRIGHT);
    luaEngine->setGlobalLong("FACTIONREBEL", Factions::FACTIONREBEL);
    luaEngine->setGlobalInt(val, badge->getIndex());
}
"""
        model = analyze_source(source)
        by_name = {item["name"]: item for item in model["constants"] if item.get("name")}
        self.assertEqual(by_name["UPRIGHT"]["kind"], "int")
        self.assertEqual(by_name["UPRIGHT"]["expression"], "CreaturePosture::UPRIGHT")
        self.assertEqual(by_name["FACTIONREBEL"]["kind"], "long")
        dynamic = [item for item in model["constants"] if item.get("dynamic")]
        self.assertEqual(len(dynamic), 1)
        self.assertIsNone(dynamic[0]["name"])
        self.assertIn("invented", dynamic[0]["note"])


class IdlTests(unittest.TestCase):
    def test_lua_idl_class_is_used_when_registered(self):
        header = r"""
void DirectorManager::initializeLuaEngine() {
    Luna<LuaCellObject>::Register(luaEngine->getLuaState());
}
"""
        idl = r"""
@lua
class CellObject extends SceneObject {
    public CellObject() {
        cellNumber = 0;
    }
    @local
    public native void loadTemplateData(SharedObjectTemplate templateData);
    public int getCellNumber() {
        return cellNumber;
    }
    public void setCellNumber(int number) {
        cellNumber = number;
    }
}
"""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            src = root / "MMOCoreORB" / "src"
            src.mkdir(parents=True)
            (src / "DirectorManager.cpp").write_text(header, encoding="utf-8")
            (src / "CellObject.idl").write_text(idl, encoding="utf-8")
            model = gen.analyze_tree(src, gen.default_overrides())
        self.assertEqual(model["errors"], [])
        cls = model["classes"][0]
        self.assertEqual(cls["lua_name"], "LuaCellObject")
        self.assertEqual(cls["binding"], "idl")
        names = [method["lua_name"] for method in cls["methods"]]
        self.assertIn("getCellNumber", names)
        self.assertIn("setCellNumber", names)
        self.assertNotIn("loadTemplateData", names)
        getter = next(method for method in cls["methods"] if method["lua_name"] == "getCellNumber")
        self.assertFalse(getter["signature"]["arguments_uncertain"])
        self.assertEqual(getter["signature"]["signatures"][0]["count"], 0)
        self.assertEqual(getter["returns"]["types"], ["integer"])
        setter = next(method for method in cls["methods"] if method["lua_name"] == "setCellNumber")
        self.assertEqual(setter["signature"]["signatures"][0]["arguments"][0]["type"], "integer")

    def test_missing_idl_for_luna_register_fails(self):
        source = r"""
void DirectorManager::initializeLuaEngine() {
    Luna<LuaMissing>::Register(luaEngine->getLuaState());
}
"""
        model = analyze_source(source)
        self.assertTrue(any(err["kind"] == "luna_register" for err in model["errors"]))


class WriteTests(unittest.TestCase):
    def test_check_mode_writes_index(self):
        source = r"""
const char LuaThing::className[] = "LuaThing";
Luna<LuaThing>::RegType LuaThing::Register[] = {
    { "ping", &LuaThing::ping },
    { 0, 0 }
};
int LuaThing::ping(lua_State* L) {
    lua_pushboolean(L, 1);
    return 1;
}
void DirectorManager::initializeLuaEngine() {
    luaEngine->registerFunction("pingGlobal", pingGlobal);
}
int DirectorManager::pingGlobal(lua_State* L) {
    return 0;
}
"""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            src = root / "MMOCoreORB" / "src"
            out = root / "out"
            src.mkdir(parents=True)
            (src / "sample.cpp").write_text(source, encoding="utf-8")
            code = gen.main(["--src", str(src), "--out", str(out), "--check"])
            self.assertEqual(code, 0)
            index = json.loads((out / "index.json").read_text(encoding="utf-8"))
            self.assertEqual(index["classes"][0]["name"], "LuaThing")
            self.assertEqual(index["globals"][0]["name"], "pingGlobal")
            self.assertTrue((out / "classes" / "LuaThing.md").is_file())
            self.assertTrue((out / "constants.md").is_file())


if __name__ == "__main__":
    unittest.main()

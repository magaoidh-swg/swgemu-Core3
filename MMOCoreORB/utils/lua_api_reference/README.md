# Lua API reference generator

Reads the Core3 C++ source and `@lua` IDL classes and writes a JSON and Markdown
reference an agent can search. The generated tree is not committed. The image
build runs the generator and fails if a `Register[]` table or a `registerFunction`
call cannot be parsed.

```bash
python3 MMOCoreORB/utils/lua_api_reference/generate_lua_api.py \
  --src MMOCoreORB/src \
  --out MMOCoreORB/bin/doc/lua-api
```

`--check` parses and self-checks. With `--out` it also writes. A non-zero exit
means a registration could not be parsed.

Hand-written safety notes live in `safety_overrides.json` beside this script.
Mechanical defaults mark a function that dereferences `realObject` before a null
test, takes a `Locker`, or calls `destroyObjectFromDatabase`. Argument lists are
taken from `lua_to*` / `lua_gettop` / `checkArgumentCount` in call order. Where
that cannot be determined, the entry is marked `arguments_uncertain` instead of
inventing types or names.

Screenplay globals and constants are those registered inside
`DirectorManager::initializeLuaEngine`. Registrations on other Lua states
(templates, AI config, the client) are included with scope `other`.

## Image build

The Dockerfile is in the deployment repository, not this one. After the Core3
tree is present in the image, and before the image is packed, run:

```bash
python3 /core3/MMOCoreORB/utils/lua_api_reference/generate_lua_api.py \
  --src /core3/MMOCoreORB/src \
  --out /core3/bin/doc/lua-api
```

A non-zero exit fails the image build. The reference is then at
`/core3/bin/doc/lua-api/` (`index.md`, one JSON and one Markdown file per Lua
class, plus `globals` and `constants`).

Parser tests:

```bash
python3 -m unittest discover -s MMOCoreORB/utils/lua_api_reference -p 'test_*.py'
```

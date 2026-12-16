---
name: swg-core3-lua
description: What this magaoidh-swg Core3 fork adds to the shared core3-lua skill - custom_scripts placement and the deployed screenplays.lua, the wrapper guard and conversation-template wrap used here, fork bindings and fixes (dmObjectKinds, isServerControlled, getContainerObject, runLuaFunction not defined, File::exists), companion radial ids, datapad entries, and the Lua API reference. Use when writing or debugging screenplays, Lua bindings, conversation handlers, or anything that runs at login in this repository, after core3-lua.
---

# Core3 Lua and engine pitfalls (this fork)

The engine pitfalls true of any Core3 server are in the shared skill **`core3-lua`** (plugin
`core3` of [magaoidh-swg/swg-server-skills](https://github.com/magaoidh-swg/swg-server-skills),
enabled for this repository in `.claude/settings.json`; other harnesses:
`npx skills add magaoidh-swg/swg-server-skills`). Read it first: load order, one Lua state per
worker thread, wrapping stock functions, `DUPLICATE_CONVO`, exceptions through `pcall`, unloaded
container slots, the shared object wrappers, object ids, radial labels, client windows, droid
templates, link-dead sessions. The console (`runLuaFunction`, `reloadscreenplays`) is in the
shared skill **`core3-server`**.

What follows is what differs in this fork, or what only this project needs.

## Loading

- Fork content goes in `MMOCoreORB/bin/scripts/custom_scripts/` (skill `swg-workflow`). A new
  screenplay is an `includeFile` line in `custom_scripts/screenplays/screenplays.lua`, and the
  deployed copy of that file must get the same line (skill `swg-deploy`).
- **Wrapper guard.** Mark the wrap on the table so each Lua state wraps once, as the trainer
  conversation does here:
  ```lua
  if (trainerConvHandler == nil or trainerConvHandler._myWrapped) then return end
  local stock = trainerConvHandler.runScreenHandlers
  function trainerConvHandler:runScreenHandlers(...) ... return stock(self, ...) end
  trainerConvHandler._myWrapped = true
  ```
- **Adding screens to a conversation template you create:** wrap `addConversationTemplate` for
  that one call, so the template is complete when it is registered (it cannot be registered
  twice). Stock templates cannot be changed from `custom_scripts`.
- **Manager configs** are overridden from `custom_scripts/managers/<same path>`, loaded by the
  fork's `ServerRates::runCustomManagerConfig` (skill `swg-tuning`), not from a screenplay.

## C++ from Lua (fork bindings and fixes)

- **Check an object's type before wrapping it:** `dmObjectKinds(p)` (fork binding,
  `GameMasterBindings.cpp`) says what a pointer is. A wrapper of the wrong type
  (`CreatureObject(inventory)`) is an assertion that stops the server.
- **engine3 `File::exists()`** (false until the file is opened) kept every
  `custom_scripts/managers` override from loading until the fork fixed the probe; probe a path
  by opening it.
- **`LuaSceneObject::getContainerObject`** with an index past the end returns nil in this fork
  instead of throwing (`docs/process/custom-content-inventory.md`).
- **`runLuaFunction`** on a missing function prints `not defined` in this fork instead of
  panicking (`ServerCore.cpp`). Right after startup it can mean "not loaded yet".
- **`PlayerObject::isServerControlled()`** marks a server-driven companion. Gate every C++ hook
  for companions on it, so the hook is a no-op for real players.

## Client windows and radials here

- The companion player radial uses `SERVER_MENU1` to `SERVER_MENU10` (68 to 77) on a player
  character; the companion item radial uses 75 to 77 (`SERVER_MENU8` to `10`) on items. Ids
  past 77 are stock entries the client labels itself (78 is "Manage harvester").
- To show a companion's skills or gear, use the examine window (`AttributeListMessage`, keys
  `category.key`, a leading `"` for literal text, `@file:id` localized) or SUI pages.

## Templates

- A datapad entry that is not a pet control device: a server template with
  `gameObjectType = 2054` derived from a pet control shared template, and a Lua menu component
  set again at every login (the portable trainer droid does this).

## Where to look things up

- Every function Lua can call, fork bindings included: the Lua API reference
  (`docs/tooling/lua-api-reference.md`, generated to `bin/doc/lua-api/`).
- What the fork changed and why: `docs/process/custom-content-inventory.md`.
- Building, the test server and the headless client: skill `swg-build-test`.

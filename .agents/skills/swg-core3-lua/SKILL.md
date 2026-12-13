---
name: swg-core3-lua
description: Core3 (SWGEmu) Lua and engine pitfalls for the magaoidh-swg project - per-thread Lua states, custom_scripts load order and wrappers, C++ exceptions that escape pcall, unloaded container slots, object ids in Lua, conversation templates, droid vs NPC templates, and login-path hazards. Use when writing or debugging screenplays, Lua bindings, conversation handlers, or anything that runs at login.
---

# Core3 Lua and engine pitfalls

Each of these cost real debugging time here. Check the list before writing Lua.

## Loading

- **Order.** Stock scripts load first; `custom_scripts` loads last through the final
  `includeFile` in `screenplays/screenplays.lua`, `object/serverobjects.lua`,
  `mobile/serverobjects.lua` (after the stock conversations) and
  `loot/serverobjects.lua`. `includeFile` paths are relative to that category folder,
  so a custom file names itself `../custom_scripts/<category>/...`.
- **One Lua state per worker thread**, and `reloadscreenplays` re-runs every file.
  Keep state in screenplay data (`readScreenPlayData`/`writeScreenPlayData`, saved
  with the player) or shared memory (`readData`/`writeData`, `readStringData`/...,
  lost on restart). Never in a Lua table.
- **Wrapping stock behaviour.** Save the stock function, replace it, call through,
  and guard so the wrap happens once per state:
  ```lua
  if (trainerConvHandler == nil or trainerConvHandler._myWrapped) then return end
  local stock = trainerConvHandler.runScreenHandlers
  function trainerConvHandler:runScreenHandlers(...) ... return stock(self, ...) end
  trainerConvHandler._myWrapped = true
  ```
  Several systems may wrap the same function; each must call through.
- **Conversation templates cannot be registered twice** (`addConversationTemplate` sets
  `DUPLICATE_CONVO`). To add screens to a template you create, wrap
  `addConversationTemplate` for that one call. Stock templates cannot be changed from
  `custom_scripts`.
- `registerScreenPlay("Name", true)` calls `Name:start()` at load.
- **Manager configs are not screenplays.** `scripts/managers/*.lua` are run once by
  their C++ manager in a private Lua state and read as globals. Override them from
  `custom_scripts/managers/<same path>` (skill `swg-tuning`), not from a screenplay.
- **Screenplay tables can be retuned after they load**, e.g.
  `VillageJediManagerTownship.VILLAGE_PHASE_DURATION = ...` in a custom screenplay.
  Values already used at load (a scheduled server event) keep the old value until
  rescheduled.

## C++ from Lua

- **A C++ exception passes straight through `pcall`.** In a login hook
  (`PlayerTriggers.playerLoggedIn`, run from `notifyOnline`) it aborts
  `connectPlayer` and leaves the character half logged in, holding a client: the
  player sees "connecting" forever. Validate before calling bindings that can throw.
- **Unloaded container slots.** With `UnloadContainers`, an offline character's
  datapad or inventory contents are unloaded; at login a slot can read as nil from
  `getContainerObject(i)` although `getContainerObjectsSize()` counts it. Do not find
  an object by scanning a container: store its object id in screenplay data and look
  it up with `getSceneObject(oid)`, which loads it.
- **`SceneObject(p)`, `CreatureObject(p)` and the other wrappers return one shared
  object per type** (`managers/object/object_manager.lua`): the next call repoints
  every earlier result. Keep a wrapper only until the next call of the same kind, or
  build your own with `LuaSceneObject(p)`. A wrapper of the wrong type
  (`CreatureObject(inventory)`) is an assertion that aborts the server, not a Lua
  error; check the type first (`dmObjectKinds(p)` in the fork).
- **engine3 `File::exists()` is false until the file is opened** (it tests the file
  descriptor). Probe a path with `fopen`, or open it through a `FileReader` first,
  as stock code does. This kept every `custom_scripts/managers` override from loading
  until it was fixed.
- **Object ids are 15-digit numbers.** Format with `string.format("%.0f", oid)`;
  plain concatenation prints exponent form and breaks keys.
- **Console debugging:** `runLuaFunction Module:fn:arg1:arg2` (string args, the
  module table is `self`). It prints `not defined` for a missing function. Right
  after startup, `reloadscreenplays` can take a minute while screenplays are still
  starting; "not defined" then means "not loaded yet".
- **C++ reads of config.** `ConfigManager` flattens nested tables:
  `Core3.Rates = { X = 1 }` is read as `"Core3.Rates.X"`. Many getters cache the
  value on first read.

## Client windows

- **Radial labels from the server only for ids 68 to 77** (`SERVER_MENU1` to
  `SERVER_MENU10`). Other ids are stock entries the client labels itself (78 is
  "Manage harvester"). One object's radial has at most ten server-labelled entries.
- **The character windows cannot show another character.** Skills, character sheet,
  abilities, datapad and quest journal read the player's own objects only. Use the
  examine window (an `AttributeListMessage` for the object, keys `category.key`, a
  leading `"` for literal text, `@file:id` localized) or SUI pages.
- **Never send another character's waypoints**: the client files them into the
  player's own datapad.

## Templates and objects

- **Crafted droid templates spawn a `DroidObject`**, which talks only to its owner
  through a personality chip. A conversable NPC droid uses the NPC template
  (`object/mobile/3po_protocol_droid.iff`), not `*_crafted.iff`.
- A datapad entry that is not a pet control device: server template with
  `gameObjectType = 2054` (data item) derived from a pet control shared template, and
  a Lua menu component (`SceneObject:setObjectMenuComponent("MyMenuComponent")`,
  set again at every login).
- Radial ids: SERVER_MENU1 to 10 are 68 to 77 (`managers/radial/RadialOptions.h`). The
  companion player radial uses them on a player character; the companion item radial
  uses 75 to 77 (SERVER_MENU8 to 10) on items.

## Players and sessions

- Logging off outside a safe area keeps the character in the world, link dead, for
  `Core3.PlayerObject.LinkDeadDelay` (3 minutes), **and its dead session stays
  attached as its client**: `PlayerDisconnectEvent` marks it link dead before
  `disconnect()` can clear it. `getClient() != nullptr` does not mean someone plays it.
- Server-driven companions: `PlayerObject::isServerControlled()`. Gate every C++ hook
  on it, so the hook is a no-op for real players.

## Where to look things up

- Every function Lua can call: the Lua API reference (`docs/tooling/lua-api-reference.md`,
  generated to `bin/doc/lua-api/`).
- What the fork changed and why: `docs/process/custom-content-inventory.md`.

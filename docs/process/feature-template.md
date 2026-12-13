# Feature template and Definition of Done

Every feature or meaningful change on top of Core3 follows two rules (#96):

1. It is described as **Why / What / How**: in its issue, in a system doc under
   `docs/systems/`, and in a header at the top of its main Lua file.
2. Its content lives in **`custom_scripts/`**, loaded after the stock scripts, and
   does not edit stock files unless there is no override path.

## Core3 load order

- `DirectorManager` (`src/server/zone/managers/director/`) runs the screenplay Lua
  and registers the functions scripts can call (`spawnMobile`, `createObserver`,
  `createEvent`, `writeScreenPlayData`, ...). The full list is the
  [Lua API reference](../tooling/lua-api-reference.md).
- `bin/scripts/screenplays/screenplays.lua` loads the stock screenplays and, last,
  `../custom_scripts/screenplays/screenplays.lua`. The same last-line hook exists in
  `object/serverobjects.lua`, `mobile/serverobjects.lua` (after the stock
  conversations) and `loot/serverobjects.lua`.
- Anything in `custom_scripts` therefore loads after the stock version and can
  replace a stock table or function, or wrap it.
- Each worker thread has its own Lua state, and `reloadscreenplays` re-runs every
  file. Keep state in screenplay data or shared memory, not in Lua tables, and guard
  a wrapper so it wraps once per state (see the examples below).

## Placement

| Content | Goes in |
|---|---|
| New screenplay, or a screenplay override | `bin/scripts/custom_scripts/screenplays/<system>/`, included from `custom_scripts/screenplays/screenplays.lua` |
| Object template | `bin/scripts/custom_scripts/object/...`, included from `custom_scripts/object/serverobjects.lua` |
| Mobile, conversation template | `bin/scripts/custom_scripts/mobile/<system>/`, included from `custom_scripts/mobile/serverobjects.lua` |
| Loot | `bin/scripts/custom_scripts/loot/` |
| A change to stock behaviour | a wrapper in a custom screenplay that calls the stock function |
| C++ | only when no binding or engine behaviour exists; say why in How |
| Docs | `docs/systems/<system>.md`, linked from [docs/README.md](../README.md) |

`includeFile` paths are relative to the category folder of the file that started the
load (`scripts/screenplays/`, `scripts/object/`, `scripts/mobile/`), so a custom file
names itself as `../custom_scripts/<category>/...`.

The deployed image replaces `custom_scripts/screenplays/screenplays.lua` with its own
copy (`pjmagee/unraid`, `stacks/swgprecu/core3/lua/screenplays.lua`): a new include
line goes in both.

## System doc template

```markdown
# <System name>

Issue: #<n>.

## Why

The player-facing purpose: the problem solved or the fantasy supported. Why it is
in this fork rather than waited for upstream.

## What

The rules and behaviour players see, edge cases, and scope (in and out).
Screenplay names, templates, config keys and their defaults.

## How

| Part | File |
|---|---|
| ... | `MMOCoreORB/bin/scripts/custom_scripts/...` |

The DirectorManager functions and screenplay mechanisms used (observers, events,
screenplay data, shared memory), what persists and what does not, and why any C++
or stock-file edit was unavoidable.

## Testing

How it was checked: Lua tests, and the steps on the local test server.
```

## File header template

The first lines of a screenplay or other major Lua file:

```lua
-- <System name>
--
-- Why:  <one or two lines: the player-facing purpose>.
-- What: <the behaviour, the scope, what is not included>.
-- How:  <the mechanism: screenplay, wrappers, events, shared memory; the other
--       files of the system>. Docs: docs/systems/<system>.md.
```

## Example: a screenplay that wraps stock behaviour

From [the portable trainer droid](../systems/portable-trainer.md): the stock trainer
handler is wrapped, not edited, and the wrap happens once per Lua state.

```lua
-- custom_scripts/screenplays/portable_trainer/portable_trainer.lua
PortableTrainer = ScreenPlay:new { DURATION_MS = 10 * 60 * 1000 }

function PortableTrainer.installTrainerHooks()
	if (trainerConvHandler == nil or SkillTrainer._portableWrapped) then
		return
	end

	local stockGetInitialScreen = trainerConvHandler.getInitialScreen

	function trainerConvHandler:getInitialScreen(pPlayer, pNpc, pConvTemplate)
		if (PortableTrainer.templateType(pConvTemplate) == "trainer_portable") then
			return LuaConversationTemplate(pConvTemplate):getScreen("choose_profession")
		end

		return stockGetInitialScreen(self, pPlayer, pNpc, pConvTemplate)
	end

	SkillTrainer._portableWrapped = true
end

PortableTrainer.installTrainerHooks()
registerScreenPlay("PortableTrainer", true)
```

## Definition of Done

A feature is done when:

- [ ] Its issue states Why, What and How, and is on the org board.
- [ ] Its Lua and templates are under `custom_scripts/`; any stock-file or C++ edit
      is justified in How and listed in the
      [custom content inventory](custom-content-inventory.md).
- [ ] Its main Lua file starts with the header template.
- [ ] `docs/systems/<system>.md` exists or is updated, and `docs/README.md` links it.
- [ ] It builds (`ninja core3`), its Lua passes `luac5.3 -p` and its tests.
- [ ] It was tried on the local test server, and the PR says how.
- [ ] A new include line is also in the deployed copy of `screenplays.lua`.

# Game master

A stable Lua control surface for an agent on this private server. It does not
remove any power the engine grants. Free-form scripts go through
`GameMaster:call`, which is the checked path. Direct engine calls remain
available outside that path.

Until #112 the module was `DungeonMaster`, in `dungeon_master/`. The global
`DungeonMaster` is kept as an alias of `GameMaster` for one release.

The module is loaded from custom screenplays:

```lua
includeFile("../custom_scripts/screenplays/game_master/game_master.lua")
```

`includeFile` always prefixes `scripts/screenplays/`, so the `../custom_scripts/`
prefix is required. The deployed image may replace
`bin/scripts/custom_scripts/screenplays/screenplays.lua`. If it does, that
replacement must contain the line above or the module will not load.

## Calling it from the console

The console command is `runLuaFunction Module:function:arg:arg`. Arguments are
split on `:` and arrive as strings. Every entry point accepts that string form
and a native table form for scripts.

```
runLuaFunction GameMaster:spawn:mobile:corellia:rancor:1:2:3:90:0:beast
runLuaFunction GameMaster:say:beast:hold%3Astill
runLuaFunction GameMaster:move:beast:30:4:40:0
runLuaFunction GameMaster:kill:beast
runLuaFunction GameMaster:list
runLuaFunction GameMaster:sweep:pit
runLuaFunction GameMaster:eventStart:wave:beast:0|say|beast|ready;15000|despawn|beast|
runLuaFunction GameMaster:eventStop:wave
runLuaFunction GameMaster:call:MyModule:run
```

A colon that is part of the text is written `%3A` (for example `hold%3Astill`
is `hold:still`). `%25` is a percent sign, `%7C` is `|`, and `%3B` is `;`.
Decode `%25` first, so `%253A` is the four characters `%3A`, not a colon.

A reference is one string:

- `tag=beast` or a bare name that matches a tag this module recorded
- `id=12345` or a bare string of digits (a decimal object id)
- `player=Name` or a bare name that is not a tag (online player, first name)

Native calls pass a table: `GameMaster:spawn({zone = "corellia", template = "rancor", x = 1, z = 2, y = 3, tag = "beast"})`.

| Console function | String arguments after the name |
|---|---|
| `spawn` | kind (`mobile` or `object`), zone, template, x, z, y, heading, parent, tag, event, respawn. Outdoors (parent 0) z may be empty or `auto`: the ground at x, y. In a cell, z is required |
| `despawn` | ref, database (`1`/`true`), destructive (`1`/`true`) |
| `move` | ref, x, z, y, parent, dry, undo, and optionally `zone=<planet>` anywhere after the ref. z as for `spawn`, on the planet moved to. See [Moving to another planet](#moving-to-another-planet) |
| `follow` | ref, target |
| `patrol` | ref, points as `x,z,y;x,z,y` |
| `attack` | ref, target. An NPC is set on the target and starts combat (`engageCombat`, as Core3 screenplays do) |
| `say` | ref, text |
| `give` | ref, template or `credits=N`, item tag |
| `take` | ref, template or `credits=N` |
| `kill` | ref |
| `revive` | ref |
| `buff` | ref, buff name |
| `clearBuff` | ref, buff name |
| `group` | leader, member |
| `ungroup` | member |
| `tell` | player name, text |
| `weather` | zone, weather |
| `list` | event name, optional |
| `sweep` | event name, destructive |
| `eventStart` | id, anchor ref, steps `delay\|action\|ref\|text;...`. Each delay is in milliseconds after the previous step (`createEvent`) |
| `eventStop` | id |
| `undo` | none |
| `setBudget` | spawn limit, item limit (only raises the stored limit) |
| `call` | module, function, then args; `spawn_budget=N`, `item_budget=N`, `instruction_budget=N`, `dangerous=1`, `destructive=1` are options |

`GameMaster.event:start` is not a console name (`runLuaFunction` only
addresses `Module:function`). Use `eventStart` / `eventStop` from the console.
Scripts may call `GameMaster.event.start(spec)` and `GameMaster.event.stop(spec)`.

## Result format

Every entry point returns one JSON string and prints that same string on one
line prefixed `DM ` (space after DM):

```
DM {"ok":true,"action":"spawn","id":"123","tag":"beast"}
DM {"ok":false,"error":"player_not_loaded","name":"Someone"}
```

The console currently drops the Lua return value. Read the `DM ` line from the
log. `ok` is false on failure and `error` is a stable code: `bad_argument`,
`object_not_found`, `player_not_loaded`, `not_available`, `budget_exceeded`,
`destructive_refused`, `nothing_to_undo`, `not_enough_credits`, `not_ai`,
`zone_not_loaded`, `players_only`, `player_not_online`, `move_failed`,
`group_failed`, `spawn_failed`, `give_failed`, `nil_wrapper`, `wrong_type`,
`bad_pointer`, `instruction_budget`, `script_error`, `function_not_found`.

Mutating calls also write an audit line through `logLua` at level 3 (`LT_LOG`).
Move and credit changes include the previous position or the previous balance.
`dry = true` reports what would happen and does not call the mutating engine
function. `undo = true` on move, give, or take restores the previous position
or balance from the last inverse stored in shared memory. `GameMaster:undo`
does the same for that last record.

## Moving to another planet

`move` with a zone that is not the character's own moves a player to that
planet with the engine's `SceneObject:switchZone`, as stock screenplays do
(`jedi_trials.lua`, `corellianCorvette.lua`). The player sees the load screen.

```
runLuaFunction GameMaster:move:player=Name:3528:auto:-4804:0:zone=tatooine
GameMaster:_move({player = "Name", zone = "tatooine", x = 3528, y = -4804, z = "auto", parent = 0})
```

On the console the zone is the keyword argument `zone=<planet>`: the console
drops empty arguments (`a::b` arrives as `a`, `b`), so a zone in a fixed place
after empty dry and undo would land in the wrong slot.

- z empty or `auto` outdoors is the ground at x, y on the new planet. Parent
  defaults to 0 (outdoors) on a new planet; a cell id there needs a z.
- The reply adds `zone` (the planet moved to) and `from` (the planet left):
  `{"ok":true,"action":"move","id":"…","previous":{…},"zone":"tatooine","from":"naboo"}`.
  A move that stays on the planet (no zone, or the character's own) has no
  `zone` or `from` and is the teleport it always was.
- `undo = true` (or `GameMaster:undo`) moves the player back to the planet and
  the position they left, inside the cell they were in.
- Refused: a zone name that is not letters, digits and `_`, or a space zone
  (`bad_argument`, `field = "zone"`); a zone not loaded on this server
  (`zone_not_loaded`, with `zone`); an NPC or object (`players_only`); a
  character that is offline or link dead (`player_not_online`), since
  `switchZone` would put it in the world; no `isZoneEnabled` binding
  (`not_available`).
- `dry = true` returns the target, `zone` and `from` without moving.

## Tags

Everything this module creates is tagged. The tag is stored in shared memory
(`dm:rec:<tag>` is the record: id, zone, template, kind, event) and, when the
object is tangible, in `TangibleObject:setLuaStringData("dm_tag", tag)`.
Shared memory is process-wide, survives a screenplay reload, and dies with the
process. Do not keep tags in a Lua table: the next call may run on another
thread, which has its own Lua state.

`list` returns the records. `sweep` despawns them (optional `event` filter)
and drops the records. An AI mobile is first taken out of its fights with
`forcePeace` (off every opponent's defender list, so nobody stays in combat
because of it, #126), then removed with `AiAgent:doDespawn()`.
Anything else is removed with `destroyObjectFromWorld`. Neither deletes a
database row unless `database` or `destructive` is set.

## Events

`event.start` stores the steps as data in shared memory and schedules
`createEvent` against the fixed name `GameMaster:onEventStep`. The task
argument is the event id. A reload cannot leave a closure behind, because the
callback is that named function and the steps are read from shared memory when
it runs. The five-argument form of `createEvent` is used, so the timer is not
written to the database.

The anchor must be a live object. `createEvent` stores that object pointer.
`event.stop` marks the event stopped and calls `cancelEvent` for
`GameMaster` / `onEventStep`. A callback that already fired once after stop
returns without running a step.

## Budgets

Spawn and item counts live in shared memory (`dm:used:spawn`, `dm:used:item`,
limits `dm:lim:spawn` and `dm:lim:item`). The default limit is 50 of each.
`setBudget` and a higher `spawn_budget` / `item_budget` on `call` raise the
stored limit. They do not lower it. A `call` also applies a per-call cap, so
`spawn_budget = 1` stops the second spawn in that script even when the stored
limit is higher.

`call` installs an instruction hook (`debug.sethook`) and removes it before
returning, including when the script errors. The default budget is 100000
instructions. Pass `instruction_budget` to change it.

## What is refused, and how to override it

`destroyObjectFromDatabase` and `destroyBuilding` are refused unless the object
carries this module's tag or the call sets `destructive` (`destructive = true`
on a native table, or `destructive=1` on the console). `despawn` and `take`
only touch the world unless `database` or `destructive` is set, and the same
rule applies to a database delete.

`GameMaster:call(module, fn, ...)` or `GameMaster:call({module = ..., fn = ..., args = {...}, spawn_budget = N, item_budget = N, instruction_budget = N, dangerous = false, destructive = false})` runs the function under `pcall` with:

- the instruction budget, hook removed afterwards
- the spawn and item budgets
- wrapper constructors `CreatureObject`, `AiAgent`, `SceneObject`, `TangibleObject`, and `PlayerObject` that refuse nil and refuse a pointer of the wrong type (`CreatureObject(nil)` returns `nil_wrapper` and does not enter the engine)
- `os`, `io`, and `debug` absent unless `dangerous` is set

All other engine functions stay reachable. The module does not `require` or
reference companions or any other game system.

Kill, revive, buff, weather and the tell check use bindings from
`managers/director/GameMasterBindings.cpp`. Each returns `true`, or `false`
and a reason, which the module passes back as `error`. A server without a
binding still gets `not_available`.

| Power | Global | Notes |
|---|---|---|
| Kill a player | `dmKill(player)` | The admin `/killPlayer` path, the player as its own attacker. NPCs use `CreatureObject:inflictDamage(self, 0, 9999999, 1)`. Refuses `already_dead`. |
| Revive | `dmRevive(creature)` | What `/gmrevive` does for one player: full HAM, no wounds or DoTs, standing, clone window closed. An NPC is refused `players_only`; spawn it again instead. |
| Buff | `dmApplyBuff(creature, name)` | `name` is `<stat>[=<amount>][@<seconds>]`: a HAM attribute (`health`, `strength`, `constitution`, `action`, `quickness`, `stamina`, `mind`, `focus`, `willpower`) or a skill mod. Amount 250 and 1800 s by default. Applying the same stat again replaces it. |
| Clear a buff | `dmRemoveBuff(creature, name)` | The same stat as the buff; `no_such_buff` when there is none. |
| Weather | `dmSetWeather(zone, weather)` | `0` (clear) to `4` holds that weather and stops the planet's own changes; `auto` hands it back. Players see it within 3 s. |
| Tell check | `dmPlayerExists(name)` | `tell` refuses `no_such_player` instead of mailing a name nobody has. |

Group uses `forceGroupJoin(leader, member)` and `forceGroupLeave(member)`.
Both players must be online. Follow sets `AiAgent` movement state 3
(`FOLLOWING` in `AiAgent.idl`; that name is not a screenplay global). Patrol
clears points, adds each point with `addPatrolPoint(x, z, y, nil)`, and sets
movement state 4 (`PATROLLING`). An AI attack uses `setDefender`. A player
attack uses `engageCombat`. Say uses `spatialChat`. There is no private-tell
binding: an online player receives `sendSystemMessage`, and any other name
receives `sendMail` from `GameMaster`.

## Eval: a snippet with results (swg-gamemaster #22)

`runLuaFunction GameMaster:eval:<id>[:option...]` runs `/tmp/gm-eval/<id>.lua` and
writes `/tmp/gm-eval/<id>.json`. The caller, the `eval` tool of the game master's
`core3` driver (`drivers/core3/gm.ts` in `magaoidh-swg/swg-gamemaster`), writes the file,
sends the line and reads the result; `<id>` is letters, digits, `_` and `-`.

```json
{"ok": true, "mode": "change", "results": [ ... ], "output": ["printed lines"]}
{"ok": false, "error": "read_only", "method": "addCashCredits", "output": []}
```

Return values become JSON. A pointer becomes a description: id, template, name, zone,
position, parent and container; for creatures also level, HAM, credits and equipped
slots. Options:

| Option | Effect |
|---|---|
| `mode=read` | Methods matching a state-changing name (`set*`, `add*`, `remove*`, `destroy*`, `give*`, `award*`, `teleport*`, ...) and the matching globals raise `read_only` |
| `protect=A,B` | These characters can only be read (`protected_character`) |
| `allow_protected=1` | Lifts `protect` |
| `dangerous=1` | `os` and `io` are visible |
| `destructive=1` | `destroyObjectFromDatabase` and `destroyBuilding` of untagged objects are allowed |
| `instruction_budget=N`, `spawn_budget=N`, `item_budget=N` | Budgets for this snippet |

The snippet runs in its own environment: the checked wrappers, the spawn and item
guards, a captured `print`, and the helpers `inspect(target, depth)`, `find(target)`,
`datatable(path, first, count)` (`dmReadDataTable`: `datatables/...iff`, at most 1000
rows, `{columns, rows, total}`) and `str("@file:key")`. `os`, `io`, `debug`, `_G`,
`load`, `loadfile`, `dofile` and `require` are hidden unless `dangerous=1`. Every eval
writes an audit line and prints `DM {...,"id":"<id>"}`.

## Rules for free-form scripts

These are the hazards in the engine. The checked `call` path blocks the ones
it can. A script that calls the engine directly does not get those blocks.

- Do not wrap nil or a stale pointer. `CreatureObject(nil):getFirstName()` crashes the process. Most Luna wrappers do not null-check `realObject`. After `doDespawn` or `destroyObjectFromWorld` the pointer is dead.
- Do not pass a pointer of the wrong type. `CreatureObject(pBuilding)` is an unchecked static cast.
- `inflictDamage` locks the victim and then cross-locks the attacker. `healDamage` takes no lock.
- The engine has no instruction limit. `while true do end` blocks that thread forever. Use `GameMaster:call`, which installs a hook and removes it.
- `spawnMobile` and `spawnSceneObject` use persistence 0. They are gone at restart. `giveItem` into an inventory persists. `createEvent` with a sixth argument of true persists a timer; this module does not pass that argument. `destroyObjectFromDatabase` deletes a row, including a player character if you pass one. `destroyBuilding` destroys a structure.
- `DEAD` is not a screenplay global. `CreaturePosture::DEAD` is 14. The name `DEAD` is nil, and a numeric conversion of nil is 0, which is `UPRIGHT`. Use the numeric posture, or do not set a posture to mean dead.
- `checkInt64Lua` can `fatal()` and abort the process. Do not call it from a script.
- Do not register an observer, a hook, or an event at file load. A reload re-runs the file on each thread and does not cancel old timers. Store anything that must outlive one call in shared memory or on the object.
- `os`, `io`, and `debug` are open in screenplay states. `call` hides them unless the call is marked `dangerous`.

## Tests

```bash
lua5.3 MMOCoreORB/utils/game_master_tests/test_game_master.lua
luac5.3 -p MMOCoreORB/bin/scripts/custom_scripts/screenplays/game_master/game_master.lua
```

The tests stub the engine. They do not start the server.

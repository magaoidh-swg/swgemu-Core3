# Companions

A screenplay for calling another character on the same account. It is loaded
from `custom_scripts/screenplays/screenplays.lua`, which the server includes
last. Logging in builds a datapad entry for every other character on the
account. Call writes a request the companion manager tails. The manager
starts `core3client`, and when that character logs in this screenplay places
them beside the caller (or at a home the caller set) and puts them in the
caller's group.

The character list comes from `getAccountCharacters(accountId)` when that
binding exists. Until it does, the screenplay remembers names it has seen
log in. `createCompanionSession(accountId)` is used the same way: when it
exists, Call puts the session id on the request line and nowhere else.

## Request file

`/core3/bin/log/companion-requests.jsonl`, one JSON object per line.
Results come back on `/core3/bin/log/companion-results.jsonl` as
`{"id":"<same id>","ok":true|false,"detail":"<text>"}`.
The screenplay waits for that result in a `createEvent` argument, not in a
Lua table, because each server thread has its own Lua state.

`call` and `configure`:

```
{"id":"...","ts":0,"action":"call","accountId":1,"caller":"...","target":"...",
 "targetOid":"...","session":"...","profile":"combat","options":{...}}
```

`session` is omitted when `createCompanionSession` is not on the server.
`configure` has the same `profile` and `options` and no `session`. It is
written after the companion logs in if their skills could not be read at
Call time (they were not in memory). The manager should apply `configure`
to the companion it already started.

`profile` is `combat`, `entertainer`, `doctor`, or `idle`, taken from the
character's skills. Combat wins when the character also has entertainer or
doctor boxes. A combat medic who also has marksman or brawler is combat,
because those are combat professions. A doctor, medic, or combat medic
without a combat profession is doctor.

`options` for combat and doctor:

```
{"stance":"assist","followDistance":2,"range":3,
 "rotation":[{"name":"saber1hhit1","minIntervalMs":1000}]}
```

Doctor also sends `damageThreshold`, `woundThreshold`, `healMind`, and
`revive`. `range` is the equipped weapon's ideal range in metres.
The rotation is at most six commands the character can use, strongest
first, ending with that weapon's basic attack. The candidate names are the
`ROTATIONS` table at the top of `companions.lua`.

`options` for entertainer is `{"dance":"basic","music":null}` (either name
may be null). Idle is `{"phrases":["ping"]}`. Nothing starts performing
on call.

Other lines keep `id`, `ts`, `action`, `accountId`, `caller`, and `target`.
`stance` adds `"stance":"assist"|"passive"`. `perform` adds
`"kind":"dance"|"music"|"stop"`. Actions: `dismiss`, `follow`, `stay`,
`stance`, `join`, `leave`, `perform`.

## What the player sees

The datapad entry has Call, Dismiss, Join group, Leave group, Follow, Stay,
Assist, Passive, Set home, and Clear home. The client shows eight first-ring
entries and adds Destroy itself, so those commands are paired.

The companion's own character has one Companion entry (radial id 68). Its
children use ids 69 to 77 and only show for the character who called them.
Follow, Stay, and Dismiss are always there. Combat adds Assist and Passive.
Entertainer adds Dance and Play music for what the character can perform,
and Stop performing. Join group appears if they are not in the caller's
group. Dismiss removes them from the group and asks the manager to log them
out. The next Call places them again. A home set with Set home is kept
until Clear home.

## Tests

From this directory, in WSL:

```
lua companions.test.lua
luac -p companions.lua
```

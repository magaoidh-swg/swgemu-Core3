# Companions

A screenplay for calling another character on the same account. The server
spawns that character beside the player and drives it. This file asks for
the spawn, offers the radials, and tells the controller which attacks and
heals the character can use.

It is loaded from `custom_scripts/screenplays/screenplays.lua`. Logging in
builds a datapad entry for every other character on the account when
`getAccountCharacters` and `spawnCompanion` both exist. Until they do, no
datapad entry is created and nothing in this file raises.

Call runs `spawnCompanion(player, characterOid)`. A refusal is the reason
string from that call, shown to the player. After a successful spawn the
screenplay reads the character that was just loaded, then:

- `setCompanionRotation(companion, commands, range)` with the weapon
  rotation, strongest first, and the fighting distance in metres. An empty
  list means auto-attack only.
- `setCompanionHeals(companion, commands, 70)` with the heal commands the
  character actually has, best first. 70 is `Companions.HEAL_THRESHOLD`.
  A character with none gets an empty list.
- `setCompanionStance(companion, "assist")` for a combat profile and
  `"passive"` otherwise.

Training a box later refreshes the rotation and the heal list only. It does
not change stance or follow. Login does not configure anyone. A companion
the controller puts away while the owner is mounted, and brings back on
dismount, keeps the settings it already had.

The datapad entry has Call and Dismiss. The companion's own character has
one Companion entry (radial id 68) for its owner only, checked with
`getCompanionOwner`. Children use ids 69 to 77. Follow, Stay, and Dismiss
are always there while the companion is up. Combat adds Assist and Passive.
An entertainer adds Dance, Play music, and Stop performing for what that
character can perform. While `getCompanionState` says `dead`, the radial is
Revive and Dismiss only. Revive calls `reviveCompanion(owner, companion)`.

## Training at a profession trainer

`trainerConvHandler` is the conversation for every profession trainer built
by `createTrainerConversationTemplate`, including `jediTrainerConvoTemplate`.
There is no separate Jedi trainer handler in this tree. When the player has
no spawned companion in their group within 5 metres of the trainer (the
same distance a conversation allows), the intro options are unchanged:
`@skill_teacher:opt1_1` to `msg2_1`, then `@skill_teacher:opt1_2` to
`msg2_2`.

When there is at least one, the intro gains one `Train <name>` option per
companion after those two. The player picks a companion, then a skill box
of this trainer's profession that `skillManager:canLearnSkill` allows
(prerequisites, experience, and skill points on the companion), then
confirms. `awardSkill` runs on the companion, so the experience and skill
points are the companion's. The credit fee is taken from the player. The
player is told what was trained, or the reason a box cannot be: the missing
prerequisite, the experience they have and need, the skill points required,
or the credit cost. The last option on that screen ends the conversation.

The chosen companion and skill index are stored with `writeData` /
`readData`, the same shared memory the trainer already uses for
`trainerTeachSkill`. A skill list stops short of the 255 options a
conversation packet can carry.

## Tests

From this directory, in WSL:

```
lua companions.test.lua
luac -p companions.lua
luac -p ../../screenplays/trainers/trainerConvHandler.lua
luac -p ../../mobile/conversations/trainer/trainer_conv.lua
```

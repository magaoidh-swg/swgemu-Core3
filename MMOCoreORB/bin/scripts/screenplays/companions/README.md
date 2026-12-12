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

- `setCompanionRotation(companion, commands, range)` with the rotation and
  the fighting distance in metres. An empty list means auto-attack only.
- `setCompanionHeals(companion, commands, 70)` with the heal commands the
  character actually has, best first. 70 is `Companions.HEAL_THRESHOLD`.
  A character with none gets an empty list. Heals run in every profile.
- `setCompanionStance(companion, "assist")` for a combat profile and
  `"passive"` otherwise.

### Profile

The profile follows what the character holds in its right hand, because
certifications already decide what it can equip:

| Held | Profile |
|---|---|
| a weapon (`object/weapon/...`) | combat |
| an instrument (`.../instrument/...`) | entertainer |
| nothing, and it has unarmed specials or Force attacks | combat |
| nothing, and it can dance | entertainer |
| nothing, and it has heals | support |
| anything else | idle |

The profile sets the opening stance and the radial entries only.

### Rotation

`Companions.ROTATIONS` lists every damaging special of each weapon line,
taken from `bin/scripts/commands` and ordered by `damageMultiplier /
speedMultiplier`, best first. Every tier is there, so a novice uses its
novice specials and a master its master ones. Pistols, carbines and rifles
also get the Marksman shots any ranged weapon can use; lightsabers get the
saber throws and slashes. The rotation keeps the first six the character
has. The controller fires the first one the server accepts and falls back
to the plain attack, so the list is a priority order.

A character with Force attacks (`Companions.FORCE_ATTACKS`) keeps the last
slot for the best of them; with no weapon specials, Force attacks fill the
list. Rocket launchers and particle beams have no specials and use the
plain attack. Left out: commands with no damage (aim, warning and threaten
shots) and `snipershot`, a fixed 135 that does not scale with the weapon.

Professions whose combat is not weapon specials are not driven yet: Squad
Leader group commands, Brawler warcry and intimidate, Creature Handler pets,
Ranger traps, Combat Medic and Commando thrown items, and doctor
enhancements (magaoidh-swg/swgemu-Core3#40).

### Refresh

Training a box, and every Follow, Stay, Assist or Passive order, re-reads
the rotation and the heal list from the weapon in hand, so a companion
handed a new weapon uses it at once. That does not change stance or follow.
Login does not configure anyone. A companion the controller puts away while
the owner is mounted, and brings back on dismount, keeps the settings it
already had.

The datapad entry has Call and Dismiss. The companion's own character has
one Companion entry (radial id 68) for its owner only, checked with
`getCompanionOwner`. Children use ids 69 to 77. Follow, Stay, and Dismiss
are always there while the companion is up. Combat adds Assist and Passive.
An entertainer adds Dance, Play music, and Stop performing for what that
character can perform. Open inventory (id 77) calls
`openCompanionInventory(owner, companion)`, which opens the companion's
inventory window on the owner's client within 16 m; the server then lets
that owner, and only that owner, move items in and out. Equipment is not
opened. While `getCompanionState` says `dead`, the radial is Revive and
Dismiss only. Revive calls `reviveCompanion(owner, companion)`.

### Pets

Nothing in this file: the controller handles them. A companion with
Creature Handler calls the highest-level adult creature pet on its datapad
that its `tame_level`, `keep_creature` and `tame_aggro` allow, when it is
called and when it comes back after its owner dismounts. The call is a
normal pet call (15 s outside cities and camps, cancelled by combat); a
refused call is tried again every 30 s out of combat. Its pets are ordered
onto whatever the companion attacks, and follow it otherwise, if they were
trained in that command, as voice orders require. Dismiss stores them.

The owner can move items in and out of the inventory only within 16 m.
No-trade items cannot move between the two characters, as in the trade
window.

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

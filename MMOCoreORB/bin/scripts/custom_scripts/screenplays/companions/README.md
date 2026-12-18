# Companions

A screenplay for calling another character on the same account. The server
spawns that character beside the player and drives it. This file asks for
the spawn, offers the radials, and tells the controller which attacks and
heals the character can use.

It is loaded from `custom_scripts/screenplays/screenplays.lua`, with
`companion_trainer.lua` (trainer hooks) after it. System overview:
`docs/systems/companions.md`. Logging in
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

### Profession actions

Abilities that are not weapon specials or heals are in `Companions.ACTIONS`:
each entry names the command, when the controller uses it, on whom, and how
long it waits before trying the same entry again. `buildActions` keeps the
entries the character has and `setCompanionActions` hands them over.
`CompanionManager::runActions` runs at most one per tick, before heals and
attacks, in this order:

| When | Used on | Examples |
|---|---|---|
| `ownerdead` | a dead owner or group member within 32 m | Doctor `reviveplayer` (needs a resuscitation kit in the inventory) |
| `ownerdown` | a fallen one more than 8 m away | Medic `dragincapacitatedplayer` |
| `incap` | itself, while incapacitated | Teras Kasi `forceofwill`, Jedi `regainconsciousness` |
| `low` | itself, in combat below 40% health | Jedi `avoidincapacitation` |
| `opener` | the target being fought | Brawler `intimidate`, `warcry`, `taunt`; Squad Leader `volleyfire`; Jedi `forceknockdown`, `forcethrow`, `forceweaken`, `forceintimidate`, `drainforce`; Combat Medic `applypoison`, `applydisease` (packs from the inventory) |
| `combat` | itself (or the owner) in combat | `berserk`, `rally`, `formup`, `steadyaim`, Ranger `rescue` on the owner, Jedi armour, shield, absorb, feedback, speed, `transferforce` to the owner, `stopbleeding`, Creature Handler `enragepets`, `emboldenpets` |
| `peace` | itself between fights | `centerofbeing`, `powerboost`, `boostmorale`, Force resists, `channelforce`, battle fatigue self-heals |
| `ownerbuff` | the owner, after "Buff me", each once within 90 s | Doctor `healenhance` for the six stats |
| `performing` | itself, while dancing or playing | `flourish` 1 to 8, stage effects at level 3 then 1 |

The commands enforce their own costs, cooldowns and states; a refused one
waits its interval. Squad Leader commands need the group's leader:
`SquadLeaderCommand::checkGroupLeader` accepts a companion whose owner
leads the group.

Left out on purpose: Smuggler `feigndeath` (the next hit leaves the
character incapacitated with no recovery and nobody to stand it up), Marksman `aim`, `warningshot`, `threatenshot`,
`takecover` and tumbles (no damage, posture moves), `snipershot` (fixed
135), Teras Kasi `meditate` and Jedi `forcemeditate` (sitting states the
controller would stand up from), `forcerun` (travel), `jedimindtrick` and
the animal powers (crowd control nobody asked for), Squad Leader `retreat`
(moves the group), Ranger `conceal` and `areatrack`, Scout `maskscent`,
`forage` and `harvestcorpse`, Medic `diagnose` and `medicalforage`, Doctor
`extinguishfire`, Creature Handler `tame`, and the crafting, Politician,
Image Designer and Bio-Engineer lines (nothing to do in a fight).

### Equip

"Equip..." lists the weapons, armour and clothing at the top of the
companion's inventory (`getCompanionEquippable`). The chosen item is
equipped by `companionEquip`, which runs the client's own transfer command
as the companion, so certification, race and faction rules apply. The
rotation is re-read afterwards.

### Radial ids

The radial root is 68. Each action keeps one child id in every state, so a
selection made just before the companion died or changed weapon cannot
land on another action: Follow and Revive 69, Stay 70, Dismiss 71, Assist
and Dance 72, Passive and Play music 73, Stop performing 74, Buff me 75,
Open inventory 76, Equip... 77. Combat and entertainer entries never show
together.

The client shows server-written labels only for ids 68 to 77
(`SERVER_MENU1` to `SERVER_MENU10`); higher ids are stock entries with their own
labels. The companion radial uses all ten, so new entries go elsewhere: the
datapad entry has Call 44, Dismiss 59 and Character... 68.

### Voice orders

Nothing in this file: the server handles them. The owner can say a pet's
voice word aloud instead of using the radial, with no training. It reaches the
owner's own companions within 40 m (`CompanionManager::handleOwnerSpeech`,
called from spatial chat). The whole line must be the word; trailing `!`, `.`,
`?` or `,` are ignored.

| Say | Order |
|---|---|
| `follow`, `follow me`, `heel`, `come` | Follow |
| `stay`, `wait`, `hold`, `hold position` | Stay |
| `attack`, `guard`, `guard me`, `assist`, `defend` | Assist |
| `stop`, `passive`, `stand down`, `stop attacking` | Passive |

The owner is told "Your companion is following." or similar. Spoken orders
do not re-read the rotation; the radial orders do. `setCompanionStance`
also accepts `guard` for `assist`.

### Refresh

Training a box, and every Follow, Stay, Assist or Passive order, re-reads
the rotation and the heal list from the weapon in hand, so a companion
handed a new weapon uses it at once. That does not change stance or follow.
Login does not configure anyone. A companion the controller puts away while
the owner is mounted, and brings back on dismount, keeps the settings it
already had.

The datapad entry has Call while the companion is away, and Dismiss and
Character... while it is out (#105). Character... opens SUI lists of the
companion's character from `getCompanionSheet(owner, companion)`: overview,
professions and their boxes, skill mods, equipment, experience, factions,
abilities, waypoints, schematics, quests and missions, and Open datapad
(`openCompanionDatapad`, a container window like Open inventory). Examining the
companion shows the same sheet in its examine window (C++, #106). The companion's own character has
one Companion entry (radial id 68) for its owner only, checked with
`getCompanionOwner`. Children use ids 69 to 77. Follow, Stay, and Dismiss
are always there while the companion is up. Combat adds Assist and Passive.
An entertainer adds Dance, Play music, and Stop performing for what that
character can perform. Open inventory calls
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
There is no separate Jedi trainer handler in this tree. `companion_trainer.lua`
wraps its `runScreenHandlers`; the stock file is not edited. The six
`companion_*` screens are in the stock `trainer_conv.lua` (a template cannot be
registered twice, so there is no override path). When the player has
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

From this directory, in the build container (`MMOCoreORB/utils/local_test_server/dev.sh sh`;
there the commands are `lua5.3` and `luac5.3`):

```
lua companions.test.lua
luac -p companions.lua
luac -p companion_trainer.lua
luac -p ../../../screenplays/trainers/trainerConvHandler.lua
luac -p ../../../mobile/conversations/trainer/trainer_conv.lua
```

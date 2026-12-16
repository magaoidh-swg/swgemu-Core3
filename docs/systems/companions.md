# Companions

Issues: the "Companions" items on the [org board](https://github.com/orgs/magaoidh-swg/projects/1).

## Why

A small server has few players to group with. A player can play their other
characters at their side, as SWTOR does: the server drives them, so one client and
one person run a whole group.

## What

A player calls another character of their own account as a companion. The server
puts the real character in the world with no client connection and drives it:

- follow or stay, join the owner's group, assist (only while the owner is fighting)
  or passive. It fights only enemies within the engage range of the owner that still
  have the owner, the companion or a group member on their defender list, and leaves
  combat by itself (as a player's `/peace`) 3 s after nothing near is fighting the party.
  An enemy the companion kills is also taken off the owner's and the group's players'
  defender lists, so they leave combat too (#109: Core3 does this for the killer only);
- a rotation of special attacks, healing, and entertainer performances;
- trade with its owner only, and its inventory opens for its owner from its radial;
- a Creature Handler calls its best creature pet, which fights what the companion fights;
- each profession's other abilities: revive and drag the owner, openers, combat and
  peace buffs, Squad Leader group commands, doctor buffs on request, flourishes;
- equips weapons and armour the owner puts in its inventory;
- put away when the owner mounts and returned on dismount;
- death without cloning, revived by the owner;
- dismissed and saved when the owner logs out, disconnects or changes planet, and when
  it leaves the owner's group (a disband, a kick, or the owner leaving);
- never duels, and cannot be challenged;
- items in its inventory get "Equip on \<name\>", "Use for \<name\>" (when the item has
  a Use for the companion: generate a vehicle from a deed, eat...) and "Take" on the
  owner's radial;
- can be called right after its own logout: a character still link dead in the world
  (logged off outside a safe area) has its logout finished by the call;
- learns skill boxes at profession trainers ("Train \<name\>" in the trainer's greeting).

Player interface (screenplay):

- Datapad entry for every other character of the account: Call while it is away;
  Dismiss and Character... while it is out (#105).
- Radial on the companion, for its owner: Follow, Stay, Dismiss; Assist and Passive
  for combat professions; Dance, Play music and Stop performing for entertainers;
  Open inventory; Equip...; Buff me for doctors; Revive when it is down. These use
  all ten radial slots the client labels from the server (ids 68 to 77).
- Seeing the companion (#104). The client's skills, character sheet, abilities,
  datapad and quest journal windows only ever show the player's own character, so:
  - **Examine** the companion: its examine window lists its character, grouped:
    overview (species, health, action, mind, credits, faction, badges and counts),
    each profession with its skill boxes, skill mods, equipment, experience,
    factions, quests and missions (#106). Others examining it see the stock window.
  - **Character...** (datapad entry) opens SUI lists: professions (then a profession's boxes),
    skill mods, equipment, experience, factions, abilities, waypoints, schematics,
    quests and missions, and **Open datapad**, which opens the companion's datapad
    (pets, vehicles, droids, missions) in a container window (#107, #108).
    Waypoints are listed, not opened: the client would file another character's
    waypoints in the player's own datapad.
  - Mail, the planet map and communities are not about one character and are left out.
- Voice orders: saying a pet's word aloud (follow, stay, attack or guard, stop)
  orders the owner's companions within 40 m, with no training.
- The profile follows the item in hand (weapon: combat, instrument: entertainer).
  The rotation lists every special of the weapon line, ranked by damage per time,
  plus Force attacks; the heal list comes from the character's abilities.

Config:

| Key | Default | |
|---|---|---|
| `Core3.CompanionManager.MaxCompanionsPerOwner` | 3 | companions called at once |
| `Core3.CompanionManager.EngageRange` | 64 | metres from the owner an enemy is fought |
| `Core3.CompanionManager.MountMode` | `immersive` | `immersive`: ride beside the owner on their own vehicle or a "Loaner swoop"; `simple`: vanish while the owner rides |

## How

**C++ (required).** Driving a character with no client, its combat, movement and
trades, needs engine access no Lua binding has.

- `MMOCoreORB/src/server/zone/managers/companion/`: `CompanionManager` (records,
  spawn and dismiss, the 100 ms control task, combat, actions, trades, mounts, the
  item radial) and its Lua bindings: `getAccountCharacters`, `spawnCompanion`,
  `dismissCompanion`, `getCompanions`, `getCompanionOwner`, `getCompanionState`,
  `setCompanionMode`, `setCompanionStance`, `setCompanionRotation`,
  `setCompanionHeals`, `companionPerform`, `reviveCompanion`,
  `openCompanionInventory`, `setCompanionActions`, `companionBuffOwner`,
  `getCompanionEquippable`, `companionEquip`, `getCompanionSheet`, `openCompanionDatapad`.
- `CompanionSheet.cpp`: the companion's character as sections of rows, for the
  examine window and `getCompanionSheet`.
- Small guards elsewhere, each a few lines: `PlayerObjectImplementation.cpp` (logout,
  link dead), `PlayerManagerImplementation.cpp` (death, experience, trades),
  `SelectCharacterCallback.h` (a companion logging in is dismissed first),
  `ItemDropTradeCallback.h`, `MountCommand.h`, `DismountCommand.h`, the ground and
  space zone components (planet change), `ServerCore.cpp` (shutdown),
  `ContainerComponent::checkContainerPermission` (the owner opens the companion's
  inventory), `RadialManagerImplementation.cpp` (item entries, radial ids 75 to 77),
  `DuelCommand.h` and `CombatManager::requestDuel` (no duels),
  `SquadLeaderCommand::checkGroupLeader` (a companion whose owner leads),
  `PlayerObjectMenuComponent.cpp` (calls the Lua table `CompanionPlayerMenu` for
  radial ids 68 to 77 on a player character), `ComponentManager.cpp` and
  `CompanionEntryAttributeListComponent.h` (the datapad entry's examine window),
  `RequestBiographyCommand.h` (examining your own companion sends its sheet).

**Lua (`custom_scripts`).**

| Part | File |
|---|---|
| Datapad entries, radials, profiles, rotations, actions, voice orders, trainer screens | `MMOCoreORB/bin/scripts/custom_scripts/screenplays/companions/companions.lua` (details: its `README.md`) |
| Tests (`lua5.3 companions.test.lua`) | `.../custom_scripts/screenplays/companions/companions.test.lua` |
| Trainer greeting and companion screens, wrapping the stock `trainerConvHandler` | `.../custom_scripts/screenplays/companions/companion_trainer.lua` |
| Datapad entry template `object/intangible/pet/companion_entry.iff` | `.../custom_scripts/object/intangible/pet/companion_entry.lua` |

**Stock Lua edit (flagged).** `mobile/conversations/trainer/trainer_conv.lua` adds six
empty `companion_*` screens to every trainer conversation. A conversation template
cannot be registered twice (`CreatureTemplateManager::addConversationTemplate` sets
`DUPLICATE_CONVO`), and the stock templates are built before `custom_scripts` loads,
so there is no override path. See [the inventory](../process/custom-content-inventory.md).

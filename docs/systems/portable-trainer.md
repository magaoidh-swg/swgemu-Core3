# Portable trainer droid

Issue: #91.

## Why

Training means travelling to one trainer per profession. On a small server with
companions to train as well, that is a lot of walking for no play. A droid any
player can call brings every trainer to them.

## What

- Every character has a **Trainer Droid** entry in its datapad, made at login
  (new and existing characters).
- **Call** (radial 44) puts a protocol droid beside the player for 10 minutes.
  **Store** (59) sends it away sooner. A second Call replaces the first droid.
  Not while in combat, mounted, or in space.
- **Anyone** can talk to a droid. It lists the professions the player qualifies
  for and has not finished, then trains like that profession's trainer: learn a
  box, skill info, not enough credits, and "Train \<companion\>" for a called
  companion in the player's group.
- **Not offered:** Jedi and Force sensitive. They keep their own trainers.
- Droids are not saved. A server restart clears them; the datapad entry stays.

Out of scope: crafting or buying the droid, a per-player cooldown.

## How

| Part | File |
|---|---|
| Datapad entry, Call/Store radial, the 10-minute event, trainer hooks | `MMOCoreORB/bin/scripts/custom_scripts/screenplays/portable_trainer/portable_trainer.lua` |
| Datapad entry template (`object/intangible/pet/trainer_droid_entry.iff`) | `MMOCoreORB/bin/scripts/custom_scripts/object/intangible/pet/trainer_droid_entry.lua` |
| Mobile `portable_trainer_droid` | `MMOCoreORB/bin/scripts/custom_scripts/mobile/portable_trainer/portable_trainer_droid.lua` |
| Conversation `portableTrainerConvoTemplate` | `MMOCoreORB/bin/scripts/custom_scripts/mobile/portable_trainer/portable_trainer_conv.lua` |

- **Load order.** All of it is in `custom_scripts`, loaded after the stock
  scripts: the screenplay from `custom_scripts/screenplays/screenplays.lua`, the
  templates from `custom_scripts/object/serverobjects.lua` and
  `custom_scripts/mobile/serverobjects.lua`. The deployed image replaces the
  custom `screenplays.lua` and must keep the include line.
- **Datapad entry.** A data item (game object type 0x806) whose client template is
  the protocol droid's pet control icon. Its radial is the Lua menu component
  `PortableTrainerMenuComponent`, set at login. It is not a pet control device.
- **Droid.** `spawnMobile` of the NPC protocol droid (`3po_protocol_droid.iff`),
  invulnerable and conversable. Not the crafted droid template: that one spawns a
  `DroidObject`, which talks only to its owner through a personality chip.
  `createEvent` removes it after 10 minutes. The droid's id is shared memory per
  player (`<player>:portableTrainer:droid`).
- **Conversation.** A stock trainer conversation of type `trainer_portable` with
  two extra screens, `choose_profession` and `pick_profession`. They are added by
  wrapping `addConversationTemplate` for that one call, so the stock
  `trainer_conv.lua` is untouched.
- **Trainer hooks.** The screenplay wraps three stock functions, which load
  earlier: `SkillTrainer:getTrainerType` returns the profession the player chose
  at this droid (shared memory `<player>:portableTrainer:<droid>`);
  `trainerConvHandler:getInitialScreen` starts the droid on `choose_profession`;
  `trainerConvHandler:runScreenHandlers` fills `choose_profession`, and on
  `pick_profession` stores the choice and continues as that trainer.
- **No C++.**

## Testing

On the local test server (`MMOCoreORB/utils/local_test_server`) with the headless
client: call the droid from the datapad entry (`radial`, entry 44), `talk` to it,
`choose` a profession, then a skill.

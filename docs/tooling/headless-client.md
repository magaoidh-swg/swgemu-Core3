# Headless client (`core3client`)

`MMOCoreORB/src/client`. Built with `-DENABLE_BUILD_CLIENT=ON`.

Upstream's client can log in, select a character and exit. Ours stays in the world
and is driven by another program.

| Feature | What it does |
|---|---|
| Long-running session | `stayConnected` keeps the character in the world, with reconnect and a clean logout. |
| World state | Tracks its own character, nearby creatures, the group and a named leader from baselines and deltas. |
| JSON events and control | `--json-events` writes state changes to stdout; `--control-stdin` reads commands (protocol v3): command queue, chat, target, movement, group, equip, assist, attack, vehicle, mount, logout. |
| Group | Accepts an invite from its leader and leaves on request. |
| Movement and follow | Moves its own character at a believable pace and follows the leader along the leader's trail, indoors and out. |
| Gear, performance, assist | Equips items, reports entertainer performance state, attacks the leader's target. |
| Vehicles | Calls, mounts and rides a vehicle, and mounts when the leader does. |

## Test tool

The client was built to run companion characters; server-driven companions
replaced it for that (#48). It is kept so a coding agent can log a test character
in and check a change in game: call a companion, fight, read system messages, talk
to a trainer. Use a dedicated test account, never a player's or the owner's own
account or characters: the QA account on the local test server, and on the live server
its test account, which is how a change is verified there (skill `swg-build-test`).
`qa.py` takes the server and account from environment variables. Nothing deploys it.

For testing it also has:
- a `radial` command, which picks a server radial entry on an object (`item`: one of
  our own objects by id or name; `target`: an object in the world by id). Entry 44
  calls a companion from its datapad entry;
- conversation events (`conversationStarted`, `conversationMessage`,
  `conversationOptions`, `conversationEnded`); choose an option with the
  `npcconversationselect` command and the option's index;
- `combatSpam` events, which name the ability used (`cbt_spam:bodyshot_hit`).
- `menu` (`item` or `target`): asks for an object's radial and emits a `menu` event
  with its entries (id, parent, label);
- `suiPage` events for SUI windows (page id and every text: title, prompt, list
  rows), answered with `suiReply` (`pageId`, `event` 0 for OK or 1 for Cancel, `args`:
  a list box's selected row). `qa.py` steps `sui <row text>`, `suiok`, `suicancel`;
- `attributes` events (an examine window's attribute list) and `containerOpened`
  events (a container window the server opened);
- a `ticket` command that files a help ticket;
- a `mail` command (`{"cmd":"mail","to":"Name","subject":"...","text":"..."}`) that sends
  a mail, body up to 4000 characters.

Known gaps:
- It does not acknowledge a teleport within the same zone, so the server ignores its
  commands after one. Walk instead, or teleport across zones.
- Choosing a conversation option checks the distance in 3D: stand within 5 m, at
  the NPC's height.
- A command's target given by name is not resolved; pass the object id.

See [local-test-server.md](local-test-server.md) for running it against a test server.

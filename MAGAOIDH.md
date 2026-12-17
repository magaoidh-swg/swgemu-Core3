# What this fork adds

This repository is a fork of [swgemu/Core3](https://github.com/swgemu/Core3) for one
private Pre-CU server.

| Branch | Holds |
|---|---|
| `unstable` | Upstream's branch, kept identical to it. Nothing of ours is committed there. |
| `magaoidh` | The default branch: every change of ours on top of `unstable`. Pull requests go here. |

The `engine3` submodule points at our fork of engine3, branch `magaoidh`, which
differs from upstream by one build fix (`#include <sstream>` in `String.cpp`).
Nothing from either fork is proposed upstream.

## Systems

Each system has a Why / What / How doc in [docs/](docs/README.md).

| System | In short | Doc |
|---|---|---|
| Companions | Call another character of your account; the server drives it at your side | [docs/systems/companions.md](docs/systems/companions.md) |
| Portable trainer droid | A datapad entry calls a droid that trains every profession but Jedi | [docs/systems/portable-trainer.md](docs/systems/portable-trainer.md) |
| Game master | The agent's Lua control module and eval (Lua with JSON results), moving a player to another planet, server events to the agent, agent manager overrides, item stat setters, group join, fixed weather | [docs/systems/game-master.md](docs/systems/game-master.md) |
| Tells and mail to the agent | Staff `/tell` or mail the agent; a REST API carries them, with a key of its own that opens nothing else | [docs/systems/agent-chat.md](docs/systems/agent-chat.md) |
| Server rates and profile | `Core3.Rates.*` and a Lua profile: fast progression, generous loot and crafting, the village in 3-day phases, features on | [docs/systems/server-rates.md](docs/systems/server-rates.md) |
| Headless client | `core3client`, kept as the in-game test tool | [docs/tooling/headless-client.md](docs/tooling/headless-client.md) |

## How new work is done

Every feature follows [docs/process/feature-template.md](docs/process/feature-template.md):

- described as **Why / What / How** in its issue, its system doc and its Lua header;
- Lua and templates in **`MMOCoreORB/bin/scripts/custom_scripts/`**, which loads after
  the stock scripts. Stock files are not edited unless there is no override path, and
  C++ only when no binding exists;
- listed in [docs/process/custom-content-inventory.md](docs/process/custom-content-inventory.md).

Every pull request that adds, moves or removes a feature updates its system doc and
the inventory.

Coding agents: [AGENTS.md](AGENTS.md) and the skills in `.agents/skills/` (Claude Code:
`.claude/skills/`) say how to work here, build and test, and deploy.

## Building and testing

[docs/building.md](docs/building.md),
[docs/tooling/local-test-server.md](docs/tooling/local-test-server.md).

## Not in this repository

- Deployment, server configuration (for example the character limits and the XP
  multiplier) and the image build: `pjmagee/unraid`, `stacks/swgprecu`.
- The game master agent and its provisioning Lua: `magaoidh-swg/swg-gamemaster`.
- Planning: the [org board](https://github.com/orgs/magaoidh-swg/projects/1). Game,
  companion, server and deploy issues are filed here; game master issues in
  `magaoidh-swg/swg-gamemaster`.

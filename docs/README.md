# Fork documentation

What this fork of Core3 adds, how it is built, and how new work is done. Start at
[MAGAOIDH.md](../MAGAOIDH.md) for the overview.

## Systems

| System | Doc |
|---|---|
| Companions: other characters of the account, driven by the server | [systems/companions.md](systems/companions.md) |
| Portable trainer droid | [systems/portable-trainer.md](systems/portable-trainer.md) |
| Dungeon master: the agent's control module and eval, server events, agent overrides, item stats, group join, weather | [systems/dungeon-master.md](systems/dungeon-master.md) |
| Tells to the agent | [systems/agent-chat.md](systems/agent-chat.md) |
| Server rates and profile (fast progression for 1-5 players) | [systems/server-rates.md](systems/server-rates.md) |

## Process

| | |
|---|---|
| Why / What / How, placement in `custom_scripts`, header template, Definition of Done | [process/feature-template.md](process/feature-template.md) |
| Everything custom, where it lives, and the stock edits kept on purpose | [process/custom-content-inventory.md](process/custom-content-inventory.md) |

## Tooling and building

| | |
|---|---|
| Building in WSL, and the server image | [building.md](building.md) |
| Local test server | [tooling/local-test-server.md](tooling/local-test-server.md) |
| Headless client (`core3client`), the in-game test tool | [tooling/headless-client.md](tooling/headless-client.md) |
| Lua API reference generator | [tooling/lua-api-reference.md](tooling/lua-api-reference.md) |

Code-level detail stays next to the code: the companion screenplay's `README.md`,
the dungeon master's `README.md`, and the `README.md` of each `utils/` tool.

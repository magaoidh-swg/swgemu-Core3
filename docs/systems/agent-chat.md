# Tells to the agent

## Why

Staff in game talk to the dungeon master agent the way they talk to anyone: with
`/tell`. The agent is not a character, so the server routes those tells to it.

## What

- **Config:** `Core3.AgentChat` with `Name` (empty: off), `MinAdminLevel` (default 1)
  and `ConnectedSeconds` (default 60).
- **Tells:** staff `/tell <Name>` to reach the agent. The name is not a character; a
  real character with that name still gets its tells.
  - Staff get "sent", or "offline" when the agent has not polled within `ConnectedSeconds`.
  - Everyone else gets "no person by that name".
- **Name reserved:** new characters, renames and pets cannot take it.
- **Server events:** `AgentChat::postEvent` queues a line from `Server` (account and
  admin level 0): logins, badges, deaths, help tickets, city landings and a dm turn,
  from the `gm_events` screenplay through `dmAgentEvent`, and help tickets from
  `CreateTicketMessageCallback`. Only while the agent is connected, so a stopped agent
  does not come back to a backlog. See [dungeon-master.md](dungeon-master.md).
- **REST API** (needs `ENABLE_REST_SERVER`):
  - `GET /v1/chat/agent/inbox/?after=<id>&wait=<s>` is a long poll of at most 25 s.
    It drops messages up to `after` and keeps at most 200. A newer poll ends an
    older one's wait. An `after` the server never issued, as after a restart,
    counts as 0.
  - `POST /v1/chat/agent/reply/ {to, body}` sends the UTF-8 body as tells from that
    name. Short lines are packed together and long ones cut at spaces, into tells
    of at most 240. A body that needs more than 16 tells is refused and nothing is
    sent. It answers `delivered: false` when the character is offline.

## How

C++ only (chat routing and the REST server have no Lua side):
`MMOCoreORB/src/server/chat/AgentChat.*`, `AgentChatSplit.cpp`,
`ChatManagerImplementation.cpp`, `managers/name/NameManager.cpp`,
`MMOCoreORB/src/server/web/RESTServer.cpp`. The agent's side is the `swg-chat`
channel in `magaoidh-swg/openclaw-swg`.

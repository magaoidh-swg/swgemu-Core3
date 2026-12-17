# Tells and mail to the agent

## Why

Staff in game talk to the game master agent the way they talk to anyone: with
`/tell`, or with mail for a longer message. The agent is not a character, so the
server routes those tells and mails to it.

## What

- **Config:** `Core3.AgentChat` with `Name` (empty: off), `MinAdminLevel` (default 1)
  and `ConnectedSeconds` (default 60).
- **Tells:** staff `/tell <Name>` to reach the agent. The name is not a character; a
  real character with that name still gets its tells.
  - Staff get "sent", or "offline" when the agent has not polled within `ConnectedSeconds`.
  - Everyone else gets "no person by that name".
- **Mail (#110):** staff mail `<Name>` to hand the agent a longer message, such as a
  list of things to do. The mail reaches the agent as one message, under the same
  rules as a tell. A real character with that name still gets its mail.
  - Staff get "Your mail was passed to <Name>", "<Name> is offline. Your mail was not
    delivered" when the agent has not polled within `ConnectedSeconds`, or "too long"
    for a body over the client's limit (`PM_MAXSIZE`, 4000 characters). The subject
    is cut to 200 characters.
  - Everyone else gets "There is no player named", as for any unknown name.
  - The inbox entry's `text` is `mail from <name>: <subject>`, a newline and the
    body, so a reader that knows only tells shows it whole. It also has
    `"kind": "mail"` and `"subject"`. Tells have no `kind`.
  - The agent answers by tell (the reply endpoint), or by mail through the game
    master module when the answer is long or the sender is offline.
- **Name reserved:** new characters, renames and pets cannot take it.
- **Server events:** `AgentChat::postEvent` queues a line from `Server` (account and
  admin level 0): logins, badges, deaths, help tickets, city landings and a dm turn,
  from the `gm_events` screenplay through `dmAgentEvent`, and help tickets from
  `CreateTicketMessageCallback`. Only while the agent is connected, so a stopped agent
  does not come back to a backlog. With the game master service reading the inbox,
  an event reaches an agent only as a turn of a name that chose that kind on the
  service's Names page: a death, a badge, a help ticket, or a login with something
  open (swg-gamemaster #264). A logout, a city landing and the dm turn start nothing
  there. See [game-master.md](game-master.md).
- **REST API** (needs `ENABLE_REST_SERVER`):
  - **Keys (#120):** every request carries `Authorization: Bearer <key>`. The master key
    `Core3.RESTServer.APIToken` opens every endpoint. `Core3.RESTServer.AgentChatToken`
    (optional, 15+ characters, not equal to the master key) opens only the two endpoints
    below, so a reader of the inbox does not hold a key that can also delete objects,
    change configuration, kick or ban, or run console commands. On any other endpoint it
    gets 403 `Invalid API Token`, and the log says `agent chat key refused for <endpoint>`
    and `AUTHFAIL <endpoint>`. Unset: only the master key works, exactly as before. Too
    short or equal to the master key: ignored, with an error line at start.
  - `GET /v1/chat/agent/inbox/?after=<id>&wait=<s>` is a long poll of at most 25 s.
    It drops messages up to `after` and keeps at most 200. A newer poll ends an
    older one's wait. An `after` the server never issued, as after a restart,
    counts as 0.
  - `POST /v1/chat/agent/reply/ {to, body}` sends the UTF-8 body as tells from that
    name. Short lines are packed together and long ones cut at spaces, into tells
    of at most 240. A body that needs more than 16 tells is refused and nothing is
    sent. It answers `delivered: false` when the character is offline.

## How

C++ only (chat and mail routing and the REST server have no Lua side: a mail
goes from the client packet straight to `ChatManager::sendMail`, with no Lua event):
`MMOCoreORB/src/server/chat/AgentChat.*`, `AgentChatSplit.cpp`,
`ChatManagerImplementation.cpp`, `ChatPersistentMessageToServerCallback.h` (mail), `managers/name/NameManager.cpp`,
`MMOCoreORB/src/server/web/RESTServer.cpp` (the endpoints, and the chat key in `checkAuth`:
an exact match on the two endpoint keys, because the endpoint patterns are unanchored
regular expressions).

The agent's side is in `magaoidh-swg/swg-gamemaster`, and it has two readers of the
inbox, of which only one may read it at a time: the OpenClaw channel plugin
`plugins/swg-emu-precu`, for an agent host, or the game master service itself with
`tellIntake` on (`drivers/core3/intake.ts`, `chat.ts`).

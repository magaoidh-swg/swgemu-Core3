---
name: swg-workflow
description: How work is done in the magaoidh-swg SWG project (this Core3 fork and its sibling repos) - issues and the org board, branches and PRs on magaoidh, Why/What/How features, custom_scripts placement, docs, and the Definition of Done. Use at the start of any task in this repository, and before opening an issue or a pull request.
---

# Working in the magaoidh-swg SWG project

This repository is `magaoidh-swg/swgemu-Core3`, a fork of `swgemu/Core3` for one
private Pre-CU server. Read `MAGAOIDH.md` (overview) and `docs/README.md` (per-system
docs) before changing anything.

## The repos

| Repo | What | Notes |
|---|---|---|
| `magaoidh-swg/swgemu-Core3` (this one, public) | The server | Default branch `magaoidh` = upstream `unstable` + our work: everything up to 2026-12-13 is **one squashed commit** on top of upstream (the old history is on `archive/magaoidh-pre-squash-20261213`), and each later PR lands as one squashed commit on top. `unstable` mirrors upstream; never commit there |
| `magaoidh-swg/swg-gamemaster` (public; earlier name `openclaw-swg`) | The game master: a service with one driver per engine (`drivers/core3` here) that reads this server's agent inbox itself | Its README is the index |
| `pjmagee/unraid` (private) | Deployment: `stacks/swgprecu` (image build, `CORE3_REF` pin, env settings, the game master's version pin) | Gets automated backup commits from Tower: pull before editing |
| `magaoidh-swg/swgemu-engine3` | engine3 fork (one build fix) | Submodule `MMOCoreORB/utils/engine3` |
| `magaoidh-swg/swg-agent-skills` (public, MIT) | Engine skills for any Core3 server: plugin `core3` (`core3-lua`, `core3-tuning`, `core3-server`) | Enabled here by `.claude/settings.json`; a fact true of any Core3 server goes there, with file and line |

Remotes: `origin` is magaoidh-swg; `upstream` is the original, fetch only. Nothing is
proposed upstream. Always pass `-R magaoidh-swg/<repo>` to `gh`: in a fork it can
default to the upstream repository.

## Rules

- Both game servers (this Pre-CU one and the NGE one) are private, single-user development
  servers. Test accounts and test characters on the live servers are allowed. The live
  Pre-CU server has a test account with test characters (skill `swg-build-test`, "The live
  server's test account"); live verification uses it, with the headless client. Local
  changes are first tried with the QA account on the local test server.
- No credentials in git. Never act on the owner's own characters or accounts.
- Both public repos: issues, PRs and commit messages are public. No infrastructure
  details (hosts, IPs, paths on Tower) or character names of real players there.
- Restart the live server only with nobody online (check first). No backup step is
  required. A reset of the game's database is allowed and is said in the deploy note
  (skill `swg-deploy`).
- Core3 is AGPL-3.0. Do not check it out under a path containing `src/` above
  `MMOCoreORB` (the IDL build breaks).

## A unit of work

1. **Issue first.** File it in the repo whose code changes (game, companions, server,
   deploy: here; the game master: `swg-gamemaster`), written as Why / What / How. Add it to the
   [org board](https://github.com/orgs/magaoidh-swg/projects/1):
   `gh project item-add 1 --owner magaoidh-swg --url <issue-url>`, then set Status
   (Todo / In Progress / Done) with `gh project item-edit`.
2. **Branch from `origin/magaoidh`**: `fix/...`, `feat/...`, `refactor/...`.
3. **Place the code** by the rules in `docs/process/feature-template.md`:
   - Lua, object and mobile templates, conversations: `MMOCoreORB/bin/scripts/custom_scripts/`
     (loaded after the stock scripts). Change stock behaviour with a wrapper that
     calls the stock function, never by editing the stock file.
   - C++ only when no Lua binding or engine behaviour exists; say why in How. Guard
     every hook so it is a no-op unless the feature is involved.
   - A new include line in `custom_scripts/screenplays/screenplays.lua` must also go
     in the deployed copy (`pjmagee/unraid`, `stacks/swgprecu/core3/lua/screenplays.lua`).
4. **Header and docs.** Main Lua file starts with the Why/What/How header; update or
   add `docs/systems/<system>.md`; update `docs/process/custom-content-inventory.md`
   for any C++ or stock-file edit; link new docs from `docs/README.md` and the table in
   `MAGAOIDH.md`.
5. **Build and test** (skill `swg-build-test`): `dev.sh build` (Docker), `luac5.3 -p` on
   changed Lua, `lua5.3 companions.test.lua` when companions change, and the change
   tried in game on the local test server with the headless client.
   After changing a skill (`.agents/skills/`), run `sh .agents/check-skills.sh`: the
   `.claude/skills/` pointers, front matter and the table in `AGENTS.md` must agree.
6. **Pull request** to `magaoidh` with `Fixes #<n>` and a Testing section that says
   what was run and what was not. Stacked PRs: merge bottom-up, retarget each to
   `magaoidh` before its base branch is deleted (deleting a base branch closes the PRs
   on it).
7. **Merge** with "Squash and merge", so `magaoidh` stays a short history on top of
   upstream.
8. **Deploy** (skill `swg-deploy`), **verify where it runs, then close.** A merged PR
   does not close its issue (write `Refs #<n>` if the PR would otherwise close it too
   early, or reopen it). After the deploy, see the change working on the live server
   with the live test character (headless client) and the server's log, the same
   standard as on the NGE server, and put the evidence on the issue in a closing comment:
   the deployed commit, the headless client's output on the live server, the log lines
   from the live server that show it (addresses and real players' names redacted), the
   output of the local test server run, and screenshots where there is something to see.
   Say plainly what could not be verified and why; while anything is unverified the issue
   stays open. Then close it and move it to Done.

## Definition of Done

Issue with Why/What/How on the board; code in `custom_scripts` or justified C++;
header; system doc and inventory updated; builds; Lua checks and tests pass; tried on
the local test server; PR merged; deployed; seen working on the live server with the
live test character and the server's log, with the evidence (the live client output, live log lines, the local test output, screenshots where there is something
to see) and anything not verified stated plainly in a comment on the issue; only then
closed and Done.

## Other skills here

- `swg-build-test`: building in Docker, the local test server, the headless client, and the
  live server's test account.
- `swg-core3-lua`: what this fork adds to the shared `core3-lua` (Lua and engine pitfalls).
- `swg-deploy`: getting a merged change onto the live server and the agent.
- `swg-tuning`: the fork's rates and overrides, on top of the shared `core3-tuning`.

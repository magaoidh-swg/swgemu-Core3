# Agent guide: magaoidh-swg Core3

This is `magaoidh-swg/swgemu-Core3`, our fork of SWGEmu Core3 for one private Pre-CU
server, and the main repository of the magaoidh-swg SWG project. Branch `magaoidh` is
upstream `unstable` plus our work.

## Skills

Load the skills in `.agents/skills/` (Claude Code: `.claude/skills/`, which point to
the same files). Start with `swg-workflow` for any task here.

| Skill | Use it for |
|---|---|
| [`swg-workflow`](.agents/skills/swg-workflow/SKILL.md) | How work is done: repos, issues and the org board, branches and PRs, Why/What/How, `custom_scripts` placement, docs, Definition of Done |
| [`swg-build-test`](.agents/skills/swg-build-test/SKILL.md) | Building in Docker, Lua checks, the local test server, in-game tests with the headless client, the live server's test account |
| [`swg-core3-lua`](.agents/skills/swg-core3-lua/SKILL.md) | What this fork adds to the shared `core3-lua`: `custom_scripts` placement, fork bindings and fixes (`dmObjectKinds`, `isServerControlled`), companion radials, the Lua API reference |
| [`swg-deploy`](.agents/skills/swg-deploy/SKILL.md) | Getting merged work onto the live server, and what its game master needs |
| [`swg-tuning`](.agents/skills/swg-tuning/SKILL.md) | What this fork adds to the shared `core3-tuning`: `Core3.Rates`, `LootFlatChances`, manager overrides through `runCustomManagerConfig`, the agent's overrides |

**Shared skills.** What is true of any Core3 server (Lua and engine pitfalls, where each stock
rate lives, building and the console) is in the plugin `core3` of
[magaoidh-swg/swg-agent-skills](https://github.com/magaoidh-swg/swg-agent-skills): skills
`core3-lua`, `core3-tuning` and `core3-server`. Load them with the fork's skills above.

- Claude Code: `.claude/settings.json` offers the plugin `core3@swg-agent-skills` when you
  trust the folder. By hand: `claude plugin marketplace add magaoidh-swg/swg-agent-skills`, then
  `claude plugin install core3@swg-agent-skills`.
- Codex: `codex plugin marketplace add magaoidh-swg/swg-agent-skills`, then
  `codex plugin add core3@swg-agent-skills`.
- Any other harness: `npx skills add magaoidh-swg/swg-agent-skills`.

A fact true of any Core3 server goes to swg-agent-skills (with file and line), not here.

**Pointers.** Claude Code reads `.claude/skills/`, every other harness `.agents/skills/`. Each
pointer repeats its skill's front matter and names the real file. After adding, renaming or
changing the description of a skill, run `sh .agents/check-skills.sh`; it fails when a pointer,
the front matter or the table above disagree.

## Always

- Read `MAGAOIDH.md` and `docs/README.md` first.
- New Lua and templates go in `MMOCoreORB/bin/scripts/custom_scripts/`; stock files are
  not edited unless there is no override path (`docs/process/feature-template.md`).
- Pass `-R magaoidh-swg/swgemu-Core3` (or the right repo) to `gh`; this is a fork.
- This repository is public: no credentials, infrastructure details or real players'
  character names in commits, issues or PRs.
- Restart the live server only with nobody online (check first). No backup step is
  required. A reset of the game's database is allowed and is said in the deploy note.
- Both game servers (this Pre-CU one and the NGE one) are private, single-user development
  servers. The live Pre-CU server has a test account with test characters, and live
  verification uses them with the headless client (`swg-build-test`, "The live server's
  test account"). Never act on the owner's own characters or accounts.
- An issue closes only after its change is deployed and seen working on the live server
  with the live test character and the server's log, the same standard as on the NGE
  server, with the evidence on the issue (the live client output, live log lines, the local
  test output, screenshots where there is something to see) and anything not verified said
  plainly (`swg-workflow`, step 8).

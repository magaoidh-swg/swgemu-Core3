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
| [`swg-build-test`](.agents/skills/swg-build-test/SKILL.md) | Building in WSL, Lua checks, the local test server, in-game tests with the headless client |
| [`swg-core3-lua`](.agents/skills/swg-core3-lua/SKILL.md) | Core3 Lua and engine pitfalls: load order, wrappers, exceptions through pcall, unloaded containers, templates, link-dead sessions |
| [`swg-deploy`](.agents/skills/swg-deploy/SKILL.md) | Getting merged work onto the live server and the OpenClaw agent |
| [`swg-tuning`](.agents/skills/swg-tuning/SKILL.md) | Where every gameplay rate and feature switch lives, and how to change one |

## Always

- Read `MAGAOIDH.md` and `docs/README.md` first.
- New Lua and templates go in `MMOCoreORB/bin/scripts/custom_scripts/`; stock files are
  not edited unless there is no override path (`docs/process/feature-template.md`).
- Pass `-R magaoidh-swg/swgemu-Core3` (or the right repo) to `gh`; this is a fork.
- This repository is public: no credentials, infrastructure details or real players'
  character names in commits, issues or PRs.
- Restart the live server only with nobody online and after a backup.

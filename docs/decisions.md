# Decisions log

Everything the maintainers and contributors have told their agents about the project goes
here, so every person and every agent works from the same rules. Newest first. If this file and
older wording elsewhere disagree, this file wins until the other doc is updated.

**Adding an entry** (any human, any agent, in the same PR as the work it affects):
- the date (YYYY-MM-DD) and who said it (maintainer, or the contributor's GitHub handle),
- their words, quoted, or a faithful summary when the message is long,
- **Means:** what it changes, and which docs or issues were updated to match.

Don't edit or delete old entries. If a decision is reversed, add a new entry that says so.

---

### 2026-11-27 · maintainer · Run CI only when necessary
> also CI shouldnt be ran too much only when necessary since i dont want to wait on it too much and also dont wanna get limited by github

**Means:** the workflow runs on non-draft PR pushes that change code or build files, on `v*`
tags and on manual dispatch, not on every branch push, docs-only changes or merges to main.
Packaging and artifact upload happen only on tags and manual runs. Agents build, test and
format locally, iterate in draft PRs and push once (AGENTS.md step 6, plan section 8).

### 2026-11-27 · maintainer · Coop, playing with stock players, mtriggers with the srconfigs base set
> also the client should support coop too, and someone on the p2sr client should be able to still play with someone who isnt on the client, and something like mtriggers which are in SAR should be in the client too, but obviously with an easier way to make them and the way they work etc, one thing is that the mtriggers from srconfigs which are basically the base mtriggers should be included with the client in some way but in a  way that they can be updated and stuff

**Means:** coop (CM and fullgame, host and guest) is a goal, and the client must stay
network-compatible with a partner on the stock game: everything it adds in coop is local
(plan section 1, "Coop"). Mtriggers become built-in triggers with an in-game editor; the base
set from p2sr/portal2-mtriggers (the srconfigs submodule, Unlicense) ships pinned to a commit and
updates into the user data folder without overwriting the user's own triggers (plan section 1,
"Triggers"). New tasks: 2.11 coop RE (#27), 2.12 triggers core (#28); 3.12 coop and 3.13 trigger
editor and base set are in the plan and get issues with the rest of Wave 3. #3 and #8 gained the
`entity_input`, `portal_placed` and `cm_flags` events and coop fields in `game_state`.

### 2026-11-27 · maintainer · The client never modifies game files
> also the client shouldnt modify game files, everything should be outside of the game or done at runtime

**Means:** nothing in the Portal 2 install is written, replaced or deleted, by the client, its
scripts or an agent. Binaries live in the client's own folder, user data (config, store, mods,
demos, cache) in the user data folder; every change to the game is made at runtime in memory.
The optional DXVK upgrade loads from the client folder instead of replacing the game's DLL.
`scripts/install.ps1` installs into the client folder. Updated: plan section 2 ("The game
install is never modified"), section 3 (DXVK upgrade), section 4 (mod folder), AGENTS.md hard
rules, CONTRIBUTING.md.

### 2026-11-27 · maintainer · In-game tests run in the background; write everything down
> also when it comes to testing the client ingame you should do it so i cant interrupt it, eg tests you run and stuff should be always done in the background, shouldnt lock my cursor and etc, note this down too, basically note down every message i say so other ppl working can know about it too, and their agents should also write down everything

**Means:** agents test the game off-screen or unfocused, never take the mouse, keyboard or
focus, and read results from logs (AGENTS.md, "Testing in the game"). New task 1.8 (#26) builds a
background game test runner. This file exists, and every agent records its human's
instructions here (AGENTS.md hard rule, plan section 8).

### 2026-11-27 · maintainer · Merge the skeleton and continue
> Merge, then continue

**Means:** PR for task 0.1 merged once CI was green on both OSes; Wave 0 work continues in
parallel.

### 2026-11-27 · maintainer · Leaderboards and watching runs inside the client
> another thing is that leaderboards should be included in the client, and also the ability to watch runs from the leaderboard, the leaderboard is at preview.portal2.sr, with the old ones being board.portal2.sr, im not sure if the new one has an api yet though, anyway after you note this down in the plan you can start making the client

**Means:** plan section 5 and tasks 2.10 and 3.11. The new boards' API is at
`preview.portal2.sr/api/v1`; the old boards are the fallback. Implementation started.

### 2026-11-27 · maintainer · Mods
> another thing is that the client should have modularity, by default it should have everything thats necessary and stuff for speedrunning, but users should be able to write their own mods that can interface cleanly with the client etc, so if someone wants to write some stupid mod that shouldnt be included in the client but they still should have the freedom to use it and distribute it then that can be done

**Means:** plan section 4: content mods and native mods over a versioned C API
(`sdk/p2sr_mod.h`), loaded from their own folder, distributed by their authors. Tasks 1.7, 2.9,
3.10. Mod SDK licensing waits on the maintainer (#20).

### 2026-11-27 · maintainer · Windows and Linux, performance, Vulkan, REA
> one thing is, it should be both windows and linux, also the client should have very good performance, my p2boost plugin exists which can be an inspiration/even copied, that uses the vulkan renderer, which is also on both windows and linux so it could be good, and also seems more performant and modern, anyway p2boost is somewhat broken/still iffy on verification, but yeah, point is client should be as performant as possible, change the plans and such accordingly, also REA (reverse engineer anything) should be used for reverse engineering

**Means:** both OSes in CI from day one; Vulkan (`-vulkan`, DXVK) is the only renderer;
p2boost may be copied; its performance fixes ship as `pending_approval` until verifiers approve
them; all reverse engineering goes through REA with a note per signature. Plan sections 2, 3, 6.

### 2026-11-27 · maintainer · Name and visibility
> just call the repo client, the project is named "P2SR Client"

Repository visibility: private.

**Means:** repository `client`, product name "P2SR Client", private for now.

### 2026-11-27 · maintainer · Plan, repo and multi-agent process
> okay so i want you to make a plan for this and open a github repo for it on my github, make the whole process of creating this project as efficient as possible, so its done as quickly as it can be done, use multiple agents, all of this should be in the plan, so other people can contribute with their ai models too, the codestyle should follow my project p2boost, dont start writing anything yet, just set these up, the mockups should be there too

**Means:** `docs/plan.md` (waves, contracts, one issue per agent), `AGENTS.md`, issue
templates, `docs/style.md` following p2boost, mockups in `docs/mockups/`.

### 2026-11-27 · maintainer · Mockups
> yea i wanna see that visual mockup

**Means:** the main menu, CM browser and HUD mockups in `docs/mockups/`.

### 2026-11-27 · maintainer · A real client, loaded before the engine, professional look
> no i wouldnt want it to be a launcher app, like i want it to be a custom client, maybe just something that loads and instantly injects, i dont want it to be a server plugin cuz thats kinda ass, and also i want it all to be professional looking not look like some shitty videogame cheat, so yea idk

**Means:** our boot binary loads the core before the engine (plan section 2, "How it loads");
no launcher app, no server plugin, no injector. The UI follows the mockups' calm, professional
style.

### 2026-11-27 · maintainer · The goal
> so i want to make a custom client for portal 2 focused on speedrunning, mainly challenge mode but should support fullgame too, i basically want it to be a lightweight version of the portal 2 client with all the extra fuss removed and only necessary shit, and i also want it to include many stuff that is useful to speedrunners, mainly features from the plugin SAR, now obviously i dont want that just copied, i want a client that is super user friendly but also fast and clean looking, i want you to just make a plan/ideas first

**Means:** plan section 1. Challenge Mode first, fullgame supported; a lean front end; SAR-like
features written from scratch (SAR is reference only, AGENTS.md).

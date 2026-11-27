# P2SR Client: project plan

P2SR Client is a speedrun-focused client for Portal 2. Challenge Mode first, fullgame supported.
It replaces the stock front end with a fast, clean shell and ships the tools runners need,
without being a launcher, an injector, or a server plugin.

This document is the single source of truth for **what** gets built, **in what order**, and
**how work is split** so many people, each with their own AI model, can build it in parallel
without stepping on each other. How to write the code is in [style.md](style.md).
How to pick up and ship a task is in [AGENTS.md](../AGENTS.md) and [CONTRIBUTING.md](../CONTRIBUTING.md).

---

## 1. Product

### Goals
- **Instant**: boot straight into our menu. No intro videos, no menu background map, no workshop UI.
- **Professional**: one design system, quiet HUD, no "cheat menu" look. See [mockups](mockups/).
- **Runner-first**: CM chamber browser with PBs and WR gaps, instant restart, attempt history,
  PB ghost, auto demos, autosplits and load removal for fullgame.
- **Honest**: a clear Run mode vs Practice mode. Run mode locks out anything not legal for runs
  and says so on screen.

### Non-goals (for now)
- Leaderboard submission or any timing that claims to replace SAR for verified runs.
  That needs verifier approval and comes after the client is solid.
- Linux, other Source games, a launcher window.

### Mockups
| Screen | Preview | Source |
|---|---|---|
| Main menu | [main.png](mockups/main.png) | [Main.dc.html](mockups/Main.dc.html) |
| Challenge Mode browser | [challengemode.png](mockups/challengemode.png) | [ChallengeMode.dc.html](mockups/ChallengeMode.dc.html) |
| In-run HUD | [hud.png](mockups/hud.png) | [Hud.dc.html](mockups/Hud.dc.html) |

The `.dc.html` files open directly in a browser (`support.js` renders them). All numbers in them
are sample data.

---

## 2. Architecture

### How it loads
`portal2.exe` is a thin wrapper that loads `bin/launcher.dll` and calls `LauncherMain`.
We ship our own executable that does the same thing, with our core loaded first:

```
p2sr.exe
 ├─ 1. LoadLibrary( p2sr_core.dll )   installs early hooks before the engine exists
 ├─ 2. LoadLibrary( bin/launcher.dll )
 └─ 3. LauncherMain( ... )            engine boots with the client already inside
```

- Run via Steam launch options: `"<path>\p2sr.exe" %command%`, or directly with Steam running
  (`steam_appid.txt` = `620`).
- No server plugin, no injector process, no launcher window.
- Fallback (later, optional): a proxy DLL that the game loads on its own.
- The core DLL must **not** be called `client.dll` (that name belongs to the game).
- Rendering goes through the D3D9 device either way: with the native renderer, and with
  `-vulkan`, where DXVK still exposes D3D9 to the game. One Present/Reset hook covers both.

### Binaries
| Target | Type | Purpose |
|---|---|---|
| `p2sr.exe` | 32-bit exe | Boot: resolve game dir, set DLL search path, load core, call `LauncherMain` |
| `p2sr_core.dll` | 32-bit dll | Everything else |
| `ui_sandbox.exe` | 32-bit exe (dev only) | Runs the RmlUi UI in a plain window with fake data. No game needed |
| `p2sr_tests.exe` | 32-bit exe (dev only) | Unit tests for game-independent logic |

### Source layout (mirrors p2boost)
Every `src/` subfolder is an include directory, so includes are bare filenames
(`#include "hook.h"`), exactly as in p2boost.
```
src/
  boot/        p2sr.exe: game dir discovery, LauncherMain call, crash-safe startup
  core/        dll entry, Client class, feature table, events, console output, config, version
  memory/      hooks, patterns, VMT, modules, x86 helpers   (seeded from p2boost)
  engine/      interfaces, SDK types, console, cvars, game context (seeded from p2boost)
  platform/    D3D9 present/reset hook, window + raw input, file paths
  ui/          RmlUi integration: D3D9 render backend, system/file interfaces, font loading
  ui/theme/    RCSS design system (tokens, components), RML documents per screen
  data/        SQLite store (attempts, PBs, splits), config files, CM map table
  features/    timer/  cm/  demos/  hud/  practice/  fullgame/  menu/  settings/
  fixes/       load-time and front-end trimming (skip videos, no bg map, mounts)
tests/         unit tests (timer math, splits, store, demo header parsing, config)
tools/ui_sandbox/   standalone UI host with fake data providers
docs/          plan.md, style.md, contracts.md, mockups/
scripts/       build.ps1, format.ps1, install.ps1, package.ps1, verify-build.ps1
third_party/   RmlUi, FreeType, SQLite (vendored, pinned)
```

### Core contracts (frozen in Wave 0, see `docs/contracts.md`)
Parallel work is only safe if everyone codes against the same small set of interfaces.
Wave 0 writes these headers and the doc that explains them. After that, changing one is a
`contract` issue, never a drive-by edit.

- **`core/client.h`**: the `Client` class (p2boost's `Plugin` pattern). Every feature is a member
  object with `bool install( ... )`, idempotent `void remove( )`, `installed( )` and `set_enabled( )`.
  `install_features( )` wraps each call in `require( ok, "message" )`, so a failed feature stays
  off and is listed by `p2sr_status` instead of crashing the game. A feature table (like
  `fix_table.h`) records each feature's name, default and whether it is allowed in Run mode.
- **`core/events.h`**: typed game events with listeners as plain function pointers plus a
  `void* context` (p2boost's callback style): `map_loaded`, `level_start`, `level_end`,
  `cm_timer_start`, `cm_timer_stop`, `player_spawn`, `restart`, `demo_start`, `demo_stop`,
  `mode_changed`, `frame`.
- **`engine/game_state.h`**: read-only snapshot per tick: map, ticks, player pos/vel, inputs, paused/loading.
- **`ui/ui.h`**: open/close a screen, bind a data model, push a toast, HUD layer access.
- **`data/store.h`**: attempts, PBs, splits, sessions. Pure C++ API, SQLite hidden behind it.
- **`core/config.h`**: typed settings with defaults, profiles (CM / Fullgame / Practice), change events.

Anything a feature needs from the game goes through `engine/` and `core/events.h`.
Features never sig-scan or hook on their own; they ask the engine layer for a new event or getter.

### Third-party
| Library | Why | License |
|---|---|---|
| RmlUi | HTML/CSS-style game UI, our menus and HUD | MIT |
| FreeType | font rendering for RmlUi | FTL |
| SQLite | local run history | Public domain |

Hooking, patterns and VMT code come from p2boost (same author, same license), not a new dependency.

---

## 3. Delivery plan: waves

The work is split into **waves**. Everything inside a wave can run in parallel; a wave starts
when the tasks it depends on are merged, not when the whole previous wave is done.
Each task is a GitHub issue labelled `agent-ready` with its scope, contracts and acceptance criteria.

```
Wave 0  Foundation (1 agent, serial)         ───────────────┐
                                                             ▼
Wave 1  Boot · Render+RmlUi · Engine bridge · Data · Theme   (5 agents in parallel)
                                                             ▼
Wave 2  Menu shell · Timer · Demos · HUD · Settings · Trims   (6 agents in parallel)
                                                             ▼
Wave 3  CM browser · Attempts/PBs · Restart · Ghost · Practice · Fullgame · LiveSplit
                                                             ▼
Wave 4  HUD editor · Leaderboard lookup · Coop · Packaging · Polish
```

### Wave 0: Foundation (one agent, do this first, nothing else starts before it lands)
| # | Task | Output |
|---|---|---|
| 0.1 | Repo skeleton | CMake 3.24 + presets (`vs2022-x86`), C++17, `/W4 /WX /permissive-`, static CRT, `scripts/*.ps1` (build, format, package, install), CI on `windows-2022` with format check, empty targets for all 4 binaries. Same shape as p2boost |
| 0.2 | Seed from p2boost | `src/memory/` and `src/engine/` base copied in and building; unused p2boost-specific bits removed |
| 0.3 | Freeze contracts | Headers listed in section 2 with stub implementations + `docs/contracts.md` |
| 0.4 | Vendor third-party | RmlUi + FreeType + SQLite in `third_party/`, building as static libs |
| 0.5 | Test harness | `p2sr_tests.exe` with the same test style as p2boost, wired into CI |

### Wave 1: Platform (5 parallel tracks)
| # | Track | Needs game? | Done when |
|---|---|---|---|
| 1.1 | **Boot exe**: find game dir, set DLL path, load core, call `LauncherMain`, pass through args, add `-novid` | yes | Game boots via `p2sr.exe`, core logs "loaded before engine" |
| 1.2 | **Render + RmlUi backend**: D3D9 Present/Reset hook, RmlUi render interface for D3D9, input routing | yes (also in sandbox) | A test RML document draws over the game and in `ui_sandbox` |
| 1.3 | **Engine bridge**: interfaces, game events from section 2, `game_state` snapshot | yes | Events fire with correct data in a CM run; logged in console |
| 1.4 | **Data layer**: SQLite schema, `store.h` impl, config + profiles | no | Unit tests pass for insert/query PBs, attempts, splits |
| 1.5 | **Design system**: RCSS tokens and components from the mockups (buttons, cards, toggles, tables, kbd hints, panels) | no (sandbox) | Component gallery in `ui_sandbox` matches mockups |

### Wave 2: Product shell (6 parallel tracks)
| # | Track | Depends on |
|---|---|---|
| 2.1 | **Main menu** screen + takeover of stock menu, no background map | 1.1, 1.2, 1.5 |
| 2.2 | **Timer core**: CM IGT, splits, PB/gold comparison, pure logic + unit tests | 1.3, 1.4 |
| 2.3 | **Demos**: auto record, naming, PB flagging, demo index in store | 1.3, 1.4 |
| 2.4 | **HUD system**: HUD layer, element registry, timer/speed/inputs/status elements | 1.2, 1.5, 2.2 for timer element |
| 2.5 | **Settings screen**: searchable settings with descriptions, profiles, bind editor | 1.4, 1.5 |
| 2.6 | **Front-end trims**: skip intro, no workshop/puzzlemaker UI, mount trimming, fast-load preset | 1.1 |

### Wave 3: Runner features
| # | Track | Depends on |
|---|---|---|
| 3.1 | **CM browser** screen (chapter tabs, chamber table, detail panel) | 2.1, 2.2, 1.4 |
| 3.2 | **Attempts & PBs**: attempt tracking, history graph data, session stats | 2.2, 1.4 |
| 3.3 | **Instant restart** + auto-restart-when-behind | 2.2, 1.3 |
| 3.4 | **PB ghost**: record positions per tick, replay as ghost | 2.2, 2.3 |
| 3.5 | **Run/Practice mode** enforcement + legal badge | 1.3, core feature flags |
| 3.6 | **Practice tools**: savestates, bookmarks, trigger view, segment loops | 3.5 |
| 3.7 | **Fullgame**: autosplitter, load removal, categories | 2.2, 1.3 |
| 3.8 | **LiveSplit bridge** (server protocol) | 2.2 |

### Wave 4: Polish and release
HUD drag-and-drop editor · CM leaderboard lookup (read-only) · coop timer sync ·
installer/package script · update check · performance pass · docs.

### Issue status
Waves 0 to 2 are already filed as issues. Wave 3 and 4 issues get written once Wave 1 lands,
so their specs can name real headers instead of guesses.

### Critical path
`0.x → 1.2 → 2.1 → 3.1` is the longest chain (render, menu, CM browser). Put the strongest
agent/reviewer on 1.2. Everything off the critical path can slip without delaying a usable build.

### Milestones
| Milestone | Contents | Result |
|---|---|---|
| **M0 Foundation** | Wave 0 | Builds in CI, contracts frozen |
| **M1 Boots** | Wave 1 | Game boots through `p2sr.exe` with our UI drawn |
| **M2 Usable CM** | Wave 2 + 3.1–3.3 + 3.5 | Run CM from our menu with timer, PBs, restart, demos |
| **M3 Feature complete** | rest of Wave 3 | Practice, fullgame, ghost, LiveSplit |
| **M4 Release** | Wave 4 | Packaged, documented, ready for testers |

---

## 4. How the multi-agent workflow runs

The goal is maximum parallelism with minimal merge pain. The rules that make that work:

1. **Contracts first.** Wave 0 freezes the shared headers. Parallel tracks only meet at those
   interfaces, so they don't need to talk to each other.
2. **One issue = one agent = one branch = one PR.** Issues are written to be self-contained:
   any model can pick one up cold using only the issue, `AGENTS.md`, `docs/style.md` and
   `docs/contracts.md`.
3. **Declared file scope.** Every issue lists the folders it may touch. Two open issues never
   share a folder. That is what prevents merge conflicts, not luck. The two files every task
   would otherwise touch are split up front by Wave 0: each `src/<area>/` has its own
   `sources.cmake` (explicit file list, no glob) included by the root `CMakeLists.txt`, and each
   area has its own `tests/test_<area>.cpp` already registered in `tests/test_main.cpp`.
4. **Game-free where possible.** Logic lives behind pure C++ APIs with unit tests; UI is built in
   `ui_sandbox` with fake data. Issues are labelled `headless` (any machine, any agent) or
   `needs-game` (Windows + Portal 2 to verify). Most of the work is `headless`.
5. **Parallel locally with worktrees.** One person can run several agents at once:
   `git worktree add ../client-<issue> -b <issue>-<slug>` per agent.
6. **Small PRs, fast merges.** A PR should be reviewable in minutes. CI (build + tests + format
   check) must be green. Contract changes need a separate `contract` issue approved first.
7. **Spec gaps become issues, not guesses.** If an agent finds the spec is missing something,
   it opens a `question` issue and keeps to its scope.

### Labels
| Label | Meaning |
|---|---|
| `agent-ready` | Fully specified, can be picked up now |
| `blocked` | Waiting on another issue (linked in the body) |
| `in-progress` | Claimed; assignee is working on it |
| `headless` / `needs-game` | Whether verifying requires Portal 2 |
| `wave-0` … `wave-4` | Delivery wave |
| `area:<name>` | boot, core, memory, engine, platform, ui, data, features, fixes, tooling, docs |
| `contract` | Changes a frozen interface; needs approval before code |
| `question` | Spec gap or decision needed |

---

## 5. Risks
| Risk | Mitigation |
|---|---|
| Game update breaks patterns | Patterns centralised in `engine/`; features disable themselves cleanly when a lookup fails |
| D3D9 hook instability | 1.2 owns all render hooks; others draw only through `ui/` |
| Merge conflicts between agents | Frozen contracts + declared file scope + small PRs |
| Spec drift across models | `AGENTS.md`, `style.md`, `contracts.md` are mandatory reading; CI format check |
| Run legality | Run mode feature flags from day one; leaderboard claims are an explicit non-goal |
| Leaked Valve source contamination | Forbidden outright (see `AGENTS.md`); only public SDK headers and our own reverse engineering |

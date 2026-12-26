# P2SR Client: project plan

P2SR Client is a speedrun-focused client for Portal 2 on **Windows and Linux**. Challenge Mode
first, fullgame supported. It replaces the stock front end with a fast, clean shell, ships the
tools runners need, and makes the game **run as fast as it possibly can**, without being a
launcher, an injector, or a server plugin.

This document is the single source of truth for **what** gets built, **in what order**, and
**how work is split** so many people, each with their own AI model, can build it in parallel
without stepping on each other. How to write the code is in [style.md](style.md).
How to pick up and ship a task is in [AGENTS.md](../AGENTS.md) and [CONTRIBUTING.md](../CONTRIBUTING.md).

---

## 1. Product

### Goals
- **Fast**: performance is a feature. Our own code costs close to nothing per frame, and we
  ship p2boost's performance work on top, so the client is faster than the stock game.
- **Instant**: boot straight into our menu. No intro videos, no menu background map.
- **Both platforms**: Windows and Linux are both first-class. A feature isn't done until it
  works on both.
- **Professional**: one design system, quiet HUD, no "cheat menu" look. See the [mockups](mockups/).
- **Runner-first**: CM chamber browser with PBs and WR gaps, instant restart, attempt history,
  PB ghost, auto demos, autosplits and load removal for fullgame.
- **Honest**: a clear Run mode vs Practice mode. Run mode locks out anything not legal for runs
  and says on screen exactly how legal the current setup is.
- **Moddable**: out of the box the client has everything a speedrunner needs. Anyone can write
  their own mods against a stable, documented API, use them, and distribute them, without
  those mods ever being part of the client. See [section 4](#4-mods).

- **Connected**: the CM leaderboards live inside the client. See every chamber's board, your
  rank and gap to WR, and watch any run on the board in-game with one click.
  See [section 5](#5-leaderboards-and-watching-runs).

- **Coop**: single-player and coop, CM and fullgame. A client player plays with anyone,
  including a partner on the stock game. See [Coop](#coop).
- **Triggers**: mtriggers (custom split triggers) built in, easy to make in-game, with the
  community's base set from srconfigs shipped and kept up to date. See [Triggers](#triggers-mtriggers).

### Coop
- **Every coop mode**: coop CM and coop fullgame, as host or as guest, splitscreen and online.
- **Plays with the stock game.** A P2SR Client player must be able to host or join a partner
  who runs the unmodified game (or SAR). So the client never changes anything a partner can
  see on the network: no protocol changes, no extra network messages a stock game would choke
  on, no server-side gameplay changes in Run mode, same game version and same content mounts.
  Everything the client adds in coop is local.
- **Host and guest.** As host, the client sees the server, so every timer and trigger works.
  As a guest of a stock host, it works from what the game sends the client; any feature that
  truly needs the server says so (shown in `p2sr_status` and the settings, never a silent wrong
  time). Task 2.11 finds out with REA what a guest can see.
- **Both on the client**: extra features (shared timer and splits, partner's PB comparison) only
  turn on after both sides detect each other through a channel a stock partner ignores; task
  2.11 picks the channel. Without it, each player times locally.

### Triggers (mtriggers)
SAR's custom categories ("mtriggers") split a chamber into segments: rules such as "entity X
received input Y", "player entered this box", "map loaded", "CM flags touched". The client has
the same power with a much easier workflow.
- **Rules**: start, split and stop rules per map, of these kinds: load, entity input
  (targetname + input), zone (box with center, size, angle), portal placed in a zone, CM flags,
  and simple conditions (player in coop, category). This is a superset of SAR's
  `sar_speedrun_cc_rule` kinds, so every existing mtrigger converts without loss.
- **Our format**: one readable file per map (`<map>.triggers.json`) with named splits, so a
  file is easy to review, diff and share. Pure logic in `features/triggers/` with unit tests,
  driven by the engine bridge's `entity_input`, position and flags events.
- **Making triggers in-game** (practice mode): an editor where you stand where a split should be
  and press a key to drop a zone, drag its edges with the mouse, pick an entity input from a list
  of the inputs that just fired, rename and reorder splits, and test the set immediately. Zones
  and entity names are drawn in the world while editing. No console commands needed.
- **The base set from srconfigs**: the community's mtriggers
  ([p2sr/portal2-mtriggers](https://github.com/p2sr/portal2-mtriggers), a submodule of
  [p2sr/srconfigs](https://github.com/p2sr/srconfigs), Unlicense) ship with the client,
  converted to our format by an importer that reads `sar_speedrun_cc_*` files. The shipped set
  is pinned to an upstream commit. An updater (worker thread, opt-out) fetches newer upstream
  commits into `<user data>/triggers/base/` and converts them, so trigger fixes reach players
  without a client release. Your own triggers and edits live in `<user data>/triggers/user/`
  and override the base set per map, so an update never overwrites your work.
- **Legality**: triggers only time; they never change gameplay, so they're allowed in Run mode.
  Split times from triggers are personal and are not used for board submissions.

### Non-goals (for now)
- Submitting runs to the leaderboard, or any timing that claims to replace SAR for verified runs.
  That needs verifier approval and comes after the client is solid (see section 5).
- Other Source games, a launcher window, the native D3D9 / OpenGL renderers.
- Portal 2 mods with their own client, such as Portal Stories: Mel. The client targets Portal 2
  only for now; game profiles stay a struct so a mod profile can be added later.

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

### Platforms and renderer
| | Windows | Linux |
|---|---|---|
| Game binary | `portal2.exe` (32-bit PE) | `portal2_linux` (32-bit ELF) |
| Compiler | MSVC (VS 2022), Win32 | Clang or GCC, `-m32` |
| Renderer | `-vulkan`: `shaderapivk.dll` → `dxvk_d3d9.dll` → `vulkan-1.dll` | `-vulkan`: chain to be confirmed with REA in task 0.7 |

**Vulkan only.** Like p2boost, we target the `-vulkan` renderer on both platforms and nothing
else. It is the faster path (p2boost measured it removing a native-D3D9 first-portal hitch), it
exists on both OSes, and it means one render path to optimise and maintain. At startup the core
checks the expected module chain. If the chain doesn't match, render features stay off and
`p2sr_status` says why. The boot step adds `-vulkan` automatically.

**One render backend.** The game talks to DXVK through the D3D9 API, so we hook the D3D9 device
DXVK exposes (Present/Reset) and draw our UI through it. That is the same approach p2boost's
gamma pass uses, so it is already proven on Windows. Task 0.7 confirms with REA that Linux
exposes the same D3D9 interface. If it doesn't, task 1.2 falls back to hooking `vkQueuePresentKHR`
and using RmlUi's Vulkan renderer on both platforms, still a single backend.

### How it loads
The client is loaded **before the engine** on both platforms. There is no server plugin and no
injector process.

```
Windows                                   Linux
p2sr.exe                                  p2sr (wrapper)
 ├─ LoadLibrary( p2sr_core.dll )           ├─ set LD_PRELOAD=p2sr_core.so
 ├─ LoadLibrary( bin/launcher.dll )        └─ exec the original %command%
 └─ LauncherMain( ... )                        (core initialises from its constructor,
                                                before launcher.so loads)
```

- **Starting it:** the installer's shortcuts (desktop and Start menu on Windows, applications menu
  entries on Linux) run `p2sr.exe` / `p2sr` directly; it finds the game through Steam's library
  files and adds `-vulkan`. Portal 2's own Steam entry and launch options are left alone; a player
  may add the client to Steam as a non-Steam game.
- **Windows:** our exe repeats what `portal2.exe` does before `LauncherMain`, with our core loaded first.
- **Linux:** `LD_PRELOAD` from a wrapper is the standard, robust way to load first. It keeps
  Valve's start script and the Steam Runtime environment intact. Task 1.6 confirms this works
  inside the Steam Linux Runtime container. If it doesn't, the fallback is the Windows approach:
  `dlopen` `launcher.so` and call `LauncherMain`.
- The core library must **not** be called `client.dll` / `client.so`; those names belong to the game.
- **The client lives outside the game.** `p2sr` and `p2sr_core` sit in their own folder, not in
  the Portal 2 install. The boot binary finds the game through Steam's library files (or the
  `%command%` Steam passes it, when given one), so nothing has to be copied next to `portal2.exe`.

### The game install is never modified
The client never writes, replaces, renames or deletes anything in the Portal 2 install: no
patched binaries, no swapped DLLs, no edited `.cfg`, `gameinfo.txt` or VPK files, no files of
ours dropped into the game folders. Everything the client changes, it changes **at runtime, in
memory**, and it is gone when the game closes. Uninstalling means removing the client's folder and its shortcuts.

One exception (maintainer, 2026-12-11, #1018): a demo the player records with the game's own
`record` command lands where the engine puts it, usually the game folder. Once the engine has
closed that file, the client appends the file's Plugin Demo Data signature to it, finishing a file
the engine itself just wrote. The client never creates, replaces or deletes anything else in the
install, and never touches any other existing file there.

| What | Where |
|---|---|
| Binaries (`p2sr`, `p2sr_core`) | The client folder, wherever the user puts it. `scripts/install.ps1` defaults to `%LOCALAPPDATA%\Programs\P2SR Client` / `~/.local/share/p2sr-client` |
| User data: `settings.ini` (player choices), `state.ini` (what menus remember), `custom_actions.json` (the player's custom actions), `hud_layouts.json` (the HUD layouts per mode), SQLite store, logs; an older `config.ini` is converted once and kept in `backups/` | `%APPDATA%\P2SR Client` / `$XDG_DATA_HOME/p2sr-client` (`-p2sr_data <path>` overrides, for a portable setup) |
| Mods | `<user data>/mods/<mod id>/` |
| Recorded demos, downloaded demos, board and update caches | `<user data>/demos/`, `<user data>/cache/` (`update_check.json`, `update_releases.json` among them) |
| Workshop maps the player downloaded | `<user data>/workshop/maps/workshop/<number>/<name>.bsp`, a search path except in the official coop maps |
| Our UI, fonts, client config | The client folder or user data, mounted into the game at runtime as a search path |

Things the game itself needs to see (our demos for `playdemo`, our UI assets) are reached by
adding search paths or redirecting file paths at runtime, never by copying into the install.
The game's own writes in normal play (its `config.cfg`, its screenshots) are the game's business;
the client writes nothing there itself. It only has the game write its `config.cfg` with the game's own
writer when the player changed something in it (`src/engine/bridge/game_config.h`).
Tasks 1.1, 1.6 and 2.3 confirm the runtime mechanism (DLL search path, file-system search
path, where `record` writes) with REA.

### Binaries
| Target | Windows | Linux | Purpose |
|---|---|---|---|
| Boot | `p2sr.exe` | `p2sr` | Start the game with the core loaded first |
| Core | `p2sr_core.dll` | `p2sr_core.so` | Everything else |
| UI sandbox (dev) | `ui_sandbox.exe` | `ui_sandbox` | Run the RmlUi UI in a plain window with fake data. No game needed |
| Tests (dev) | `p2sr_tests.exe` | `p2sr_tests` | Unit tests for game-independent logic |

### Source layout (mirrors p2boost)
Every `src/` subfolder is an include directory, so includes are bare filenames
(`#include "hook.h"`), exactly as in p2boost. Platform-specific code lives in files named
`*_windows.cpp` / `*_linux.cpp` next to a shared header. Nothing outside `src/os/` uses
`#ifdef _WIN32`.
```
src/
  os/          the only OS-specific layer: module enumeration, memory protection, threads,
               paths, dynamic loading, window and input, compiler words, asm thunks per compiler
  boot/        p2sr.exe (Windows) and p2sr wrapper (Linux)
  util/        general helpers that don't know the client: text, files, SHA-256, BLAKE3, Ed25519, JSON,
               the job queue, SPSC ring, callbacks, clocks and tick conversions; depends only on os/
  util/memory/ hooks, patterns, VMT, x86 helpers, PE and ELF image parsing (seeded from p2boost)
  core/        library entry, Client class, feature table, events, test mode, version
  engine/      interfaces, SDK types, console output, cvars, game context, game profiles per OS (seeded from p2boost)
  platform/    renderer chain check, D3D9 (DXVK) present/reset hook
  ui/          RmlUi integration: render backend, system/file interfaces, font loading
  ui/theme/    RCSS design system (tokens, components)
  ui/screens/  RML documents per screen
  data/        SQLite store (attempts, PBs, splits), config (`config.cpp`), CM map table
  features/    boards/  challenge_mode/  console/  coop/  custom_actions/  demo_files/  demos/
               fullgame/  game_options/  hud/  import/  loading/  menus/  modpacks/  practice/
               recorded_partner/  run/  settings/  triggers/  update_check/  viewsnaps/
               (the engine side of coop lives in engine/bridge/coop_*)
  fixes/       performance fixes (ported from p2boost)
  frontend/    front-end trims: no intro, no background map, stock menu hidden
  mods/        mod loader, manifest parsing, the C API implementation, mod manager backend
  leaderboard/ board client: JSON models, request queue, cache, demo downloads
sdk/           the public mod SDK: p2sr_mod.h (C API), docs, CMake helper for mod authors
examples/mods/ example mods that double as API tests (content-only and native)
tests/         unit tests, one file per area
tools/ui_sandbox/   standalone UI host with fake data providers
docs/          plan.md, style.md, contracts.md, re/ (reverse-engineering notes), mockups/
scripts/       PowerShell 7 (pwsh) scripts that run on both OSes: build, format, package, install, bench
third_party/   RmlUi, FreeType, SQLite (vendored, pinned)
```

### Core contracts (frozen in Wave 0, see `docs/contracts.md`)
Parallel work is only safe if everyone codes against the same small set of interfaces.
Wave 0 writes these headers and the doc that explains them. After that, changing one is a
`contract` issue, never a drive-by edit.

- **`core/client.h`**: the `Client` class (p2boost's `Plugin` pattern). Every feature is a member
  object with `bool install( ... )`, idempotent `void remove( )`, `installed( )` and `set_enabled( )`.
  `install_features( )` wraps each call in `require( ok, "message" )`, so a failed feature stays
  off and is listed by `p2sr_status` instead of crashing the game.
- **`core/feature_table.h`**: one row per feature (like p2boost's `fix_table.h`): name, default,
  help text, and a **run status**: `allowed`, `pending_approval` (timing-neutral, not
  yet verified) or `practice_only`. The Run-mode badge is computed from this table.
- **`core/events.h`**: typed game events with listeners as plain function pointers plus a
  `void* context` (p2boost's callback style): `map_loaded`, `level_start`, `level_end`,
  `cm_timer_start`, `cm_timer_stop`, `player_spawn`, `restart`, `demo_start`, `demo_stop`,
  `mode_changed`, `frame`. Dispatching an event never allocates.
- **`engine/game_state.h`**: read-only snapshot per tick: map, ticks, player pos/vel, inputs, paused/loading.
- **`ui/ui.h`**: open/close a screen, bind a data model, push a toast, HUD layer access.
- **`data/store.h`**: attempts, PBs, splits, sessions. Pure C++ API, SQLite hidden behind it.
- **`core/config.h`**: typed settings with defaults, one value each in every game mode, change events.
- **`os/os.h`** and **`os/abi.h`**: everything platform-specific the rest of the code needs,
  behind one API, plus the calling conventions and a few compiler words. Written by task 0.6, frozen when it lands.

- **`sdk/p2sr_mod.h`**: the public mod API (section 4). Unlike the internal contracts above, this
  one is a promise to people outside the project: versioned, append-only, never broken within
  a major version.

Anything a feature needs from the game goes through `engine/` and `core/events.h`.
Features never sig-scan or hook on their own; they ask the engine layer for a new event or getter.
Only `engine/`, `platform/`, `fixes/` and `frontend/` scan and hook. What they look for is declared once,
for both OSes, with the game class it belongs to in `source_sdk/`.

### Third-party
| Library | Why | License |
|---|---|---|
| RmlUi | HTML/CSS-style game UI, our menus and HUD | MIT |
| FreeType | font rendering for RmlUi | FTL |
| SQLite | local run history | Public domain |

Hooking, patterns, VMT, console and performance fixes come from p2boost (same author, same
license), not a new dependency.

---

## 3. Performance

Performance is a requirement, not a polish step. Two parts:

### 3.1 Our own cost stays near zero
| Rule | Budget / check |
|---|---|
| No work when nothing is visible | Hidden UI and disabled features cost one branch per frame |
| No allocation on the frame path | Event dispatch, HUD update and timer tick allocate nothing in steady state |
| HUD rendering | Under 0.1 ms CPU per frame at 1080p with every HUD element on; redraw only on change |
| UI documents | Built once and updated through data bindings, never rebuilt per frame |
| Disk and SQLite | Never on the game thread; writes are queued to a worker |
| Hooks | Only where needed, never in hot engine paths unless that hook is itself a performance fix |
| Startup | Core init under 50 ms; no network on the startup path |

Every PR that touches a per-frame path reports before/after numbers from `scripts/bench.ps1`
(task 2.8). A regression needs a written reason, or it doesn't merge.

### 3.2 The game itself runs faster
p2boost's fixes (frame limiter overshoot, projected shadow cache, flashlight buckets, XInput
throttle, occlusion skip, partner view, queued frames, shadow depth reuse, multicore rendering,
and the rest) are **ported into `src/fixes/`**. They keep p2boost's design:
each fix is one class, one feature-table row, signature-checked and fail-closed. p2boost's
`technical.md` comes along as `docs/performance.md`.

- **Windows first, then Linux.** The fixes are proven on Windows. Each one gets Linux signatures
  through its own REA-backed task.
- **Run legality is explicit.** Every ported fix started as `pending_approval` in the feature
  table, with the Run-mode badge saying so while one was active. Verifiers set conditions on
  five of them; #580 met those, and since then every performance row is `allowed` (decisions
  log, 2026-12-03). A single `p2sr_performance 0|1` switch still turns them all off at once.
- **Measured, not assumed.** p2boost's benchmark harness (`bench.ps1`) is ported to run on both
  OSes. Any new fix comes with numbers, the same way p2boost's do.
- **DXVK upgrade.** p2boost's tested DXVK build (3.0.2) is an option, *Newer DXVK* (#383): the
  core loads it from the client folder while `p2sr.exe` starts, before `launcher.dll` and so
  before the game asks for its own copy. The game's `bin/dxvk_d3d9.dll` is never replaced (see
  "The game install is never modified"). Windows first; Linux in #389.

---

## 4. Mods

The client ships everything a speedrunner needs. Anything else (a joke HUD, a personal stat
tracker, a community tool) can be a **mod**: written by anyone, loaded by the client, distributed
however its author likes, never merged into the client.

### Two kinds of mods
| Kind | What it is | Can do | Risk |
|---|---|---|---|
| **Content mod** | A folder of RML/RCSS/fonts/images plus a manifest. No code | Themes, HUD layouts, new HUD elements and screens bound to data the client already exposes | None. Data only |
| **Native mod** | A `.dll` / `.so` built against `sdk/p2sr_mod.h` | Everything a content mod can, plus its own logic: listen to events, read game state, register commands and settings, store data, publish values for HUD elements | Runs in-process, like any native plugin |

### The mod API (`sdk/p2sr_mod.h`)
- **A plain C API.** Mods may be built with a different compiler or compiler version than the
  client (MSVC, Clang, GCC), so the boundary is a C ABI: plain structs and function pointers,
  no C++ types, no exceptions, no allocation across the boundary. Thin C++ helpers for mod
  authors can sit on top of it in the SDK.
- **One entry point.** A mod exports `p2sr_mod_init( const p2sr_api_t* api, p2sr_mod_t* mod )`.
  The client passes a versioned table of functions; the mod registers what it provides.
- **Versioned and append-only.** `P2SR_API_VERSION` is `major.minor`. Within a major version,
  functions are only ever appended and struct layouts never change. A mod built for 1.2 loads
  on 1.5. A mod built for a newer minor or another major is refused with a clear message.
- **What the API exposes** (v1):
  - lifecycle: init, shutdown, per-frame (opt-in)
  - every event in `core/events.h`, read-only `game_state`
  - console commands and cvars, auto-prefixed with the mod id
  - settings with descriptions, shown in the Settings screen under the mod's name
  - UI: register RML documents and HUD elements, publish named values for data bindings, toasts
  - storage: a per-mod key/value store and a per-mod data folder
  - logging through `[p2sr:<mod id>]`
- **What it doesn't expose:** hooks, signature scanning and raw engine interfaces. Mods that
  need the game to do something new ask for it through an API issue, so the client stays the
  one owner of every hook (the same rule internal features follow). Native code can still do
  whatever it wants in-process; that is their call, and it shows up in run legality below.
- **The client uses it too.** At least one first-party feature (the LiveSplit bridge, 3.8) is
  built as a mod against the public API, so the API is proven by real use and can't rot.

### Loading, managing, legality
- Mods live in `<user data>/mods/<mod id>/`, outside the game install, with a `mod.json` manifest: id, name, version,
  author, API version, platforms, native library name per OS (if any), and the run status the
  author claims (`practice_only` or `allowed`).
- A **Mods screen** (inside Settings) lists every mod: enable/disable, load errors, version, author.
- **Fail closed:** a mod with a bad manifest, wrong API version or missing binary for this OS
  isn't loaded and shows why. A mod's failures never disable client features.
- **Safe mode:** launch with `-p2sr_safe` to start with every mod disabled.
- **Run legality:** a content mod whose files aren't on the approved list marks the run unverified
  (#1758). While a native mod is loaded no attempt counts, and the badge says "Run · unverified
  mods", unless it's first-party or on a verifier-approved list (a later decision). A mod that
  declares itself `practice_only` gets no events or commands in Run mode.
- **Distribution is the author's business:** a mod is a folder or a zip. A mod index or browser
  is a possible later feature, not part of this plan.

### Decision for the maintainer
The client is GPL-3.0. Without an explicit exception, closed or differently licensed mods that
link against the API could be considered derivative works. To give mod authors real freedom,
the plan is: **publish `sdk/` under MIT** and add a **GPL section 7 additional permission**
that lets mods use the API under any license. This needs the maintainer's sign-off (task 1.7).

---

## 5. Leaderboards and watching runs

### Sources
| Board | Base | Status | Use |
|---|---|---|---|
| **New boards** | `https://preview.portal2.sr/api/v1` (moving to `board.portal2.sr` at launch) | Live JSON API (portal2-cm-boards-v2) | Primary source |
| **Old boards** | `https://board.portal2.sr` | Live until retired | Fallback only, until the new boards launch |

The base URL is a setting, not a constant, because the new boards change domain at launch.
The new boards' server is the portal2-cm-boards-v2 project, which this project's maintainer also
works on, so missing endpoints can be added there instead of worked around here.

Endpoints the client reads (checked 2026-11-27):
| Need | New boards (`/api/v1`) | Old boards |
|---|---|---|
| Chapters and maps | `GET /chapters`, `GET /chapter/{id}/maps`, `GET /maps` | built-in map table |
| A chamber's board | `GET /map/sp/{steam_map_id}`, `GET /map/coop/{steam_map_id}`: rank, points, score (centiseconds), player name and avatar, `demo_id`, `youtube_id`, `autorender_id` | `GET /chamber/{id}/json` |
| A player | `GET /profile/{profile_number}` (points, places and ranks, for the main menu's player card), `GET /profile/points_peak/{profile_number}` (the most points ever, which keep the Legends role), `GET /profile/scores/{profile_number}` | not used |
| A player's runs on a map (PB history, #166) | `GET /changelog?profile_number={id}&chamber={steam_map_id}&limit=64` | not used |
| A run's demo | `GET /demos/{demo_id}/file` (`.dem`, attachment) | `GET /getDemo?id={changelog_id}` (redirects to the file) |
| Auto-submit (later) | `POST /api-v2/{validate-user, current-pb, top-scores, auto-submit}` with the player's submit key (SAR-compatible) | same |

### What the client does
- **Boards in the CM browser.** The detail panel shows the live top of the board, the places
  around you, your rank, and your gap to WR. These replace the sample numbers in the mockups.
  "You" is the Steam ID the game is running as; reading boards needs no login.
- **Watch any run.** Every board entry with a demo has a **Watch** button. The client downloads
  the demo to a cache, plays it in-game with our playback controls (play/pause, seek, speed,
  frame step, the runner's inputs on the HUD), and returns to the CM browser when it ends.
- **Watch the video** opens the autorender or YouTube link in the browser when there is one.
- **Race a board run (Wave 3+).** The PB ghost (3.4) also accepts a board demo, so you can race
  the WR's ghost.
- **Submit (Wave 4, gated).** Auto-submit through the boards' SAR-compatible `/api-v2` with the
  player's submit key, only once verifiers approve the client for submissions.

### Rules
- **Never on the game thread.** Requests and downloads run on the network worker; results are
  cached in the store with a time-to-live, so the CM browser opens instantly and works offline.
- **Good citizen.** `User-Agent: P2SR-Client/<version>`, gzip, conditional requests, no
  background polling faster than every few minutes, no second request for the same thing within a few
  seconds unless a button asks for it, demo cache with a size limit.
- **HTTP lives in `os/`.** WinHTTP on Windows, libcurl (from the Steam Runtime) on Linux,
  behind `os/http.h`. No TLS or HTTP library gets vendored.
- **Mods can read boards** through the mod API (read-only, cached).

---

## 6. Reverse engineering

All binary analysis of Portal 2 (engine, client, server, launcher, shaderapivk, DXVK, on both
OSes) is done with **REA** (Reverse Engineer Anything): the `rea` MCP server and the
`reverse-engineer-anything` skill.

- **Every signature, offset and vtable slot has a note.** `docs/re/<topic>.md` records the
  module, the function, the signature for each OS, how it was found, and REA's evidence. A
  signature added without a matching note doesn't merge.
- **Windows and Linux are compared in REA.** The Linux build has symbols in some modules, which
  makes it the easiest place to name functions. REA's cross-binary compare then finds the
  Windows counterparts, and the other way round.
- **Evidence travels with the PR.** Export REA evidence bundles to `research/rea/` (gitignored)
  and summarise them in the `docs/re/` note, so reviewers and other agents can check the claim
  without redoing the work.
- **Tasks that need RE carry the `needs-re` label.** Contributors whose agent has no REA access
  pick other tasks.
- **Clean sources only.** We never use leaked Valve code; see `AGENTS.md`.

---

## 7. Delivery plan: waves

The work is split into **waves**. Everything inside a wave can run in parallel; a wave starts
when the tasks it depends on are merged, not when the whole previous wave is done.
Each task is a GitHub issue labelled `agent-ready` with its scope, contracts, OS coverage and
acceptance criteria.

```
Wave 0  Foundation: skeleton · seed p2boost · contracts · vendor · tests · os layer · renderer RE
                                                             ▼
Wave 1  Boot (Win) · Boot (Linux) · Render+RmlUi · Engine bridge · Data · Theme · Mod API design
                                                             ▼
Wave 2  Menu shell · Timer · Demos · HUD · Settings · Trims · Perf fixes (Win) · Bench harness ·
        Mod loader · Leaderboard client · Coop RE · Triggers core
                                                             ▼
Wave 3  CM browser · Attempts/PBs · Restart · Ghost · Run/Practice · Practice tools ·
        Fullgame · LiveSplit (as a mod) · Perf fixes (Linux signatures) · Mod SDK + examples ·
        Boards + watch runs · Coop · Trigger editor + base set
                                                             ▼
Wave 4  HUD editor · Leaderboard lookup · DXVK upgrade · Packaging · Polish
```

### Wave 0: Foundation
0.1 landed first; 0.2–0.5 and 0.7 then ran in parallel; 0.6 followed 0.2 and 0.3. With 0.6
landed, `util/memory/` and `engine/` build on both OSes.

| # | Task | Output |
|---|---|---|
| 0.1 | Repo skeleton | CMake 3.24 + presets `vs2022-x86` and `linux-x86` (Ninja, Clang `-m32`), C++17, warnings as errors on both compilers, static runtime (`/MT`, `-static-libstdc++ -static-libgcc`), per-area `sources.cmake`, pwsh 7 scripts, CI matrix (`windows-2022` + `ubuntu` with multilib), empty targets for all binaries |
| 0.2 | Seed from p2boost | `src/util/memory/` and `src/engine/` copied in and building on Windows; p2boost-only bits removed |
| 0.3 | Freeze contracts | Headers listed in section 2 with stub implementations + `docs/contracts.md` |
| 0.4 | Vendor third-party | RmlUi + FreeType + SQLite in `third_party/`, building as static libs on both OSes |
| 0.5 | Test harness | `p2sr_tests` in p2boost's style, one file per area, run on both OSes in CI |
| 0.6 | OS layer + Linux port of util/memory/ | `src/os/`: module enumeration (PE/ELF), memory protection, calling-convention aliases, per-compiler asm thunks; `util/memory/` tests pass on Linux |
| 0.7 | Renderer and loader RE (REA) | `docs/re/renderer.md` and `docs/re/loader.md`: the Vulkan module chain and D3D9 device on both OSes, what `portal2.exe` does before `LauncherMain`, how the Linux start script and Steam Runtime launch the game |

### Wave 1: Platform (7 parallel tracks)
| # | Track | OS | Done when |
|---|---|---|---|
| 1.1 | **Boot (Windows)**: find game dir, load core, call `LauncherMain`, add `-novid -vulkan` | Windows | Game boots via `p2sr.exe`, core logs "loaded before engine" |
| 1.6 | **Boot (Linux)**: `LD_PRELOAD` wrapper (fallback: `dlopen` + `LauncherMain`), works in the Steam Runtime | Linux | Same, on Linux through Steam |
| 1.2 | **Render + RmlUi backend**: renderer chain check, Present/Reset hook, RmlUi render interface, input routing | both | A test RML document draws over the game on both OSes and in `ui_sandbox` |
| 1.3 | **Engine bridge**: game events from section 2 and the `game_state` snapshot, signatures for both OSes | both | Events fire with correct data in a CM run on both OSes |
| 1.4 | **Data layer**: SQLite schema, `store.h` impl, config | both (headless) | Unit tests pass on both OSes |
| 1.5 | **Design system**: RCSS tokens and components from the mockups | both (sandbox) | Component gallery in `ui_sandbox` matches the mockups |
| 1.8 | **Background game test runner** (#26): `scripts/game_test.ps1` starts the game through our boot binary off-screen and unfocused, never captures the mouse or keyboard, runs a scripted check via `-p2sr_test`, reads results from our log and closes the game | both | A smoke test (boot, load a CM map, quit) runs on both OSes while the user keeps using their desktop |
| 1.7 | **Mod API v1 design**: `sdk/p2sr_mod.h`, `mod.json` schema, versioning rules, `docs/modding.md`, licensing exception text for sign-off | both (headless) | Header compiles as C with MSVC, Clang and GCC; maintainer approves API and license |

### Wave 2: Product shell, performance, mods, boards, coop and triggers (12 parallel tracks)
| # | Track | Depends on |
|---|---|---|
| 2.1 | **Main menu** screen | 1.1, 1.2, 1.5 |
| 2.2 | **Timer core**: CM IGT, splits, PB/gold comparison, pure logic + unit tests | 1.3, 1.4 |
| 2.3 | **Demos**: auto record, naming, PB flagging, demo index in store | 1.3, 1.4 |
| 2.4 | **HUD system**: HUD layer, element registry, timer/speed/inputs/status elements | 1.2, 1.5, 2.2 for timer element |
| 2.5 | **Settings screen**: searchable settings with descriptions, bind editor | 1.4, 1.5 |
| 2.6 | **Front-end trims**: skip intro, no background map, stock menu hidden, no puzzlemaker UI | 1.1, 1.6 |
| 2.7 | **Port p2boost performance fixes (Windows)**: every fix from p2boost's `src/fixes/` and its performance features, `pending_approval` run status (`allowed` since #580), `p2sr_performance` switch | 0.6, 1.3 |
| 2.8 | **Benchmark harness**: port `bench.ps1` to pwsh 7 on both OSes (net console, ABBA rounds, confidence intervals) | 1.1, 1.6 |
| 2.9 | **Mod loader**: discover and validate mods, load native libraries, implement the v1 API over the internal contracts, safe mode, Mods screen backend | 1.7, 1.3, 1.4, 1.2 |
| 2.11 | **Coop RE (REA)**: what a guest of a stock host can see (entity inputs, positions, CM timer, flags), how splitscreen and online coop differ, a detection channel between two client players that a stock game ignores; `docs/re/coop.md` | 0.7, 1.3 |
| 2.12 | **Triggers core**: rule model, `<map>.triggers.json` format, matcher driven by engine events, importer for SAR's `sar_speedrun_cc_*` syntax, tested against the whole portal2-mtriggers set | 1.3, 1.4, 2.2 |
| 2.10 | **Leaderboard client**: `os/http.h` (WinHTTP / libcurl), `src/leaderboard/` models for the new and old boards, worker queue, store cache with TTL, demo download cache; tested against recorded JSON | 0.6, 1.4 |

### Wave 3: Runner features
| # | Track | Depends on |
|---|---|---|
| 3.1 | **CM browser** screen (chapter tabs, chamber table, detail panel) | 2.1, 2.2, 1.4 |
| 3.2 | **Attempts & PBs**: attempt tracking, history graph data, session stats | 2.2, 1.4 |
| 3.3 | **Instant restart** + auto-restart-when-behind | 2.2, 1.3 |
| 3.4 | **PB ghost**: record positions per tick, replay as ghost | 2.2, 2.3 |
| 3.5 | **Run/Practice mode** enforcement + legal badge from the feature table | 1.3, 0.3 |
| 3.6 | **Practice tools**: savestates, bookmarks, trigger view | 3.5 |
| 3.7 | **Fullgame**: autosplitter, load removal, categories | 2.2, 1.3 |
| 3.8 | **LiveSplit bridge** (server protocol; LiveSplit One on Linux), built as a first-party mod on the public API | 2.2, 2.9 |
| 3.9 | **Performance fixes on Linux**: Linux signatures for every ported fix, one REA note each | 2.7 |
| 3.10 | **Mod SDK + examples**: SDK package with CMake helper, a content-only example (a HUD theme) and a native example (a custom HUD value), Mods screen UI | 2.9, 2.5 |
| 3.12 | **Coop**: coop CM and fullgame as host and guest, with a stock partner and with a client partner (shared timer and splits), splitscreen and online | 2.11, 2.2, 2.3 |
| 3.13 | **Trigger editor + base set**: in-game editor (drop and drag zones, pick fired entity inputs, rename, reorder, test), world overlay, shipped base set pinned to a portal2-mtriggers commit, updater into user data, user overrides, Triggers screen in Settings | 2.12, 1.2, 2.5, 3.5 |
| 3.11 | **Boards + watch runs**: board panel in the CM browser (top, around you, rank, WR gap), Watch button (download, `playdemo`, playback controls, return to browser), Watch video link | 2.10, 3.1, 2.3 |

### Wave 4: Polish and release
HUD drag-and-drop editor · race a board run as a ghost · auto-submit (only after verifier
approval) · optional DXVK upgrade · installer/package for both OSes ·
update check · docs.

### Issue status
Waves 0 to 2 and wave 3 are filed as issues (wave 3 as #91–#106); wave 4 issues get written
when wave 3 is nearly done, so their specs can name real headers instead of guesses.

### Critical path
`0.1 → 0.7 → 1.2 → 2.1 → 3.1` is the longest chain (renderer RE, render, menu, CM browser). Put
the strongest agent and reviewer on 0.7 and 1.2. Everything off the critical path can slip
without delaying a usable build.

### Milestones
| Milestone | Contents | Result |
|---|---|---|
| **M0 Foundation** | Wave 0 | Builds and tests in CI on both OSes, contracts frozen, renderer and loader understood |
| **M1 Boots** | Wave 1 | Game boots through our boot binary with our UI drawn, on both OSes |
| **M2 Usable CM** | Wave 2 + 3.1–3.3 + 3.5 + 3.11 | Run CM from our menu with timer, PBs, restart, demos, live boards, watching runs, and p2boost's speed on Windows |
| **M3 Feature complete** | rest of Wave 3 | Practice, fullgame, ghost, LiveSplit, full performance on Linux, mod SDK |
| **M4 Release** | Wave 4 | Packaged for both OSes, documented, ready for testers |

---

## 8. How the multi-agent workflow runs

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
   `needs-game` (Portal 2 needed to verify). Most of the work is `headless`.
5. **Both OSes, split when it helps.** Issues carry `os:both`, `os:windows` or `os:linux`. An
   `os:both` engine task can deliver one OS and open a linked "port to <os>" issue, so a Windows
   contributor and a Linux contributor can work at the same time.
6. **Parallel locally with worktrees.** One person can run several agents at once:
   `git worktree add .claude/worktrees/<issue> -b <issue>-<slug>` per agent.
7. **Small PRs, fast merges.** A PR should be reviewable in minutes. CI (format check, build and
   tests on both OSes) must be green when a change needs it (AGENTS.md, step 5). It runs on ready (non-draft) PRs that
   change code or build files and don't say `[skip ci]`, on release tags and on demand; never on docs-only changes or
   on main after a merge (a daily run on main only refreshes the compiler cache,
   [releasing.md](releasing.md#ci-builds-and-the-compiler-cache)). Agents check locally first and push once. Contract changes need a separate `contract` issue approved first.
8. **Spec gaps become issues, not guesses.** If an agent finds the spec is missing something,
   it opens a `question` issue and keeps to its scope.
9. **Everything the humans say is written down.** Every instruction, preference or decision a
   maintainer or contributor gives their agent goes into [`docs/decisions.md`](decisions.md),
   in the same PR, so every other contributor and agent works from the same rules.
10. **Testing never gets in the user's way.** In-game tests run in the background: the game
    starts off-screen or unfocused, never grabs the cursor or keyboard, and results come from
    logs, not from driving the user's desktop. See AGENTS.md, "Testing in the game".

### Labels
| Label | Meaning |
|---|---|
| `agent-ready` | Fully specified, can be picked up now |
| `blocked` | Waiting on another issue (linked in the body) |
| `in-progress` | Claimed; assignee is working on it |
| `headless` / `needs-game` | Whether verifying requires Portal 2 |
| `os:both` / `os:windows` / `os:linux` | Which platforms the task covers |
| `needs-re` | Needs reverse engineering with REA |
| `performance` | Affects frame time; needs bench numbers in the PR |
| `wave-0` … `wave-4` | Delivery wave |
| `area:<name>` | os, boot, core, memory, engine, platform, ui, data, features, fixes, frontend, mods, leaderboard, coop, triggers, tooling, docs |
| `contract` | Changes a frozen interface; needs approval before code |
| `question` | Spec gap or decision needed |

---

## 9. Risks
| Risk | Mitigation |
|---|---|
| Linux renderer chain differs from Windows | Task 0.7 confirms it with REA before render work starts; Vulkan-direct fallback planned |
| `LD_PRELOAD` blocked or stripped by the Steam Runtime container | Task 1.6 tests inside the runtime; `dlopen` + `LauncherMain` fallback |
| Game update breaks signatures | Signatures centralised in per-OS game profiles with `docs/re/` notes; features fail closed |
| Linux and Windows drift apart | CI builds and tests both; `os:` labels; follow-up port issues are linked |
| Performance fixes block run legality | `pending_approval` status, a clear badge and one switch to turn them off until approved; verifiers approved them after #580 |
| Our own overhead creeps up | Per-frame budgets in section 3.1, bench numbers required on `performance` PRs |
| Mod API breaks existing mods | C ABI, append-only within a major version, first-party mod and examples built in CI against it |
| A native mod crashes or slows the game | Safe mode, per-mod enable/disable, mods excluded from bench baselines, badge shows mods are loaded |
| GPL scares off mod authors | MIT SDK plus a GPL section 7 mod exception, signed off in task 1.7 |
| Board API changes or moves domain | Configurable base URL, models tested against recorded JSON, old-boards fallback; board changes coordinated in portal2-cm-boards-v2 |
| Board unreachable | Cached results with TTL, offline-first CM browser, every network failure is a quiet "offline" state, never an error dialog |
| Merge conflicts between agents | Frozen contracts + declared file scope + small PRs |
| Spec drift across models | `AGENTS.md`, `style.md`, `contracts.md` are mandatory reading; CI format check |
| Leaked Valve source contamination | Forbidden outright (see `AGENTS.md`); only public SDK headers, REA work and p2boost |

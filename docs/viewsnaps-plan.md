# Viewsnaps: plan

Status: approved 2026-12-17 (see `docs/decisions.md`). Implemented now on the `viewsnaps`
branch; all viewsnap PRs target it, and it merges to main only after the maintainer tests it
(same pattern as `perf-latency`). The tasks below are issues V1-V8; delete this file when done.

**Notes.** `docs/decisions.md` still lists `raw_mouse_thread` as `pending_approval`, while
`src/core/feature_table.h` marks it allowed; the entry is stale (not changed here).

## Goal

A viewsnap turns one small mouse movement into an exact view change: from a view the player can
reach the same way every time (looking straight up or down, or along a known yaw), one mouse
count up and one count right lands the view on a chosen pitch and yaw. Runners use them for
precise portal shots in about fifteen maps. Today they need SAR and srconfigs' `viewsnap.cfg`;
the client's SAR import skips them ("Viewsnaps are SAR's."). The client should do the same thing
natively: routes per map, a key to arm the next snap, a hint on the HUD, and no console.

## How a snap works

A snap never sets the view. The client changes only settings the rules allow, and the player's
own mouse moves the view:

1. **Arm.** The client saves `sensitivity`, `m_yaw`, `m_customaccel` and `m_rawinput` (each as
   the engine's own text, so a restore gives back exactly what the player had, #1396), then sets
   them for the step as srconfigs' `viewsnap.cfg` does:
   - `sensitivity` so one vertical count turns the pitch by the step's pitch change
     (`|to_pitch - from_pitch| / 0.022`). Pitch always uses 0.022: the game bounds `m_pitch` to
     ±0.022 without `sv_cheats` (docs/viewsnaps-audit.md), and srconfigs divides by 0.022 too;
   - `m_yaw` so one horizontal count turns the yaw by the yaw change (shortest way round,
     `|delta_yaw| / sensitivity`, against the sensitivity as the game keeps it), with the signs
     chosen as srconfigs chooses them, so the movement is always the one the hint shows;
   - `m_customaccel 0`, and `m_rawinput 1` because the divider acts on the raw read only. Reset
     mouse puts both back as the player had them;
   - the **count divider** to a large number (srconfigs' default is 500), so the game sees one
     count only after the mouse moved that many raw counts. The player has time to stop. A
     snap never has a divider of its own (#1326): it is always the Automatic divider's or the
     Count divider row's.
   - An **axis lock** (#1326), on a snap or a mini-snap: *Both axes*, *Yaw only* (pitch locked:
     sensitivity 0.0001, the game's least, and `m_yaw` carries the yaw turn, srconfigs'
     `sens_horiz_only`) or *Pitch only* (yaw locked: `m_yaw 0`, srconfigs' `sens_vert_only`).
     The hint says "Pitch locked" or "Yaw locked". A srconfigs turn step is pitch locked too.
     Pitch held at 0.0001 still turns 0.0000022 degrees a game count; with Automatic divider on
     its divider is the larger of the yaw axis's and the Count divider row's, so stray vertical
     hand movement barely reaches it, as srconfigs' one divider on both axes does. Nothing takes
     counts away: every lock is a setting or a DPI (#1396).
   - A **mini-snap** (srconfigs' `minisnap`, kind `mini`) is srconfigs' algorithm exactly: with
     the size (srconfigs' sixth argument, 2 by default; kept in the step's `turn`), pitch takes
     `ceil(|dP| / size)` counts and yaw `round(|dY × pitch counts / dP|)`, at least 1, so a count
     turns at most `size` degrees of pitch. A mini-snap with no pitch change takes its counts
     from the yaw and leaves pitch free, turning as much a count, as srconfigs does. Its divider
     with Automatic divider on is per axis at the player's own speed; off, srconfigs' one
     `round(sensitivity / own)` on both axes. They keep moving and bhopping and aim by eye. Its
     hint reads "Mini-snap · about 20° up 95° right · keep moving".
2. **Snap.** The player looks up or down to the clamp (or the known yaw), then moves the mouse
   until one count on each axis lands.
3. **Next / reset.** Next arms the following step of the route; reset restores every saved value.
   They are kept through a crash and shared with the custom actions (`settings/held_values.h`).

### Where the divider lives

Features don't hook. The game's raw mouse read already goes through the platform layer:
`platform/raw_mouse.*` hooks `CInputSystem::GetRawMouseAccumulators` (slot 50), installed at every
start by `fixes/latency/mouse_reads.cpp` whether or not the "Mouse on its own thread" row is on. The divider
belongs there, after `RawMouseLatch::read`:

- `RawMouse::set_count_divider( std::uint32_t x, std::uint32_t y )` (1 1 = off) and
  `count_divider( )`. The divider is a mouse at a lower DPI, X and Y apart as some mice allow
  (#1396): its bins are `n` raw counts wide on each axis, with the hand in the middle of one when
  the divider is set, and the game counts since then are the bins the hand moved across,
  `floor((total + n/2) / n)` of the net raw counts. Each read hands out what its sum changes that
  by. So the same hand movement gives the same counts however the reads split it, a hand back
  where it started gives every count back, and k counts need the hand k bins out, half a bin
  either way. SAR's `sar_dpi_scale` instead carries a remainder per read toward zero, so a
  reversal inside a read changes its result and the first count needs a whole `n`. Setting the
  divider starts afresh.
- 1 on both axes is one compare per read; nothing allocates. The game calls slot 50 only with
  `m_rawinput 1`, which arming sets (and Reset mouse puts back as it was).
- The pure arithmetic is a small class next to `RawMouseLatch` so its tests run on both OSes.
- The feature reaches it through `Fixes` (an accessor, no contract change).

**Linux (#1289).** The game reads the mouse through SDL there, from the engine client
(`GetMouseDelta`, slot 161) and whatever `m_rawinput` is, so the same divider hooks that read
(docs/re/raw_mouse.md, "Linux: the count divider's read"). It works with the mouse thread off too.

### Automatic divider

A Settings row, "Automatic divider" (the feature's section; "Auto count divider" at first, decision of 2026-12-17, #1296).
Normal mouse look is never divided: the divider is 1 and the player's own sensitivity and `m_yaw`
stand, exactly 1:1. Only while a snap is armed, the client picks the divider per axis so the snap
fires after exactly the physical mouse distance the player would move to turn that angle at their
own settings: raw counts = `|angle per game count| / (own sensitivity × m_yaw)` for x and
`/ (own sensitivity × 0.022)` for y, rounded, at least 1 (`auto_dividers` in `snap_math.h`). An
axis the step doesn't turn stays at 1; pitch held at 0.0001 takes the larger of the yaw's and the
row's (`snap_dividers`). Each axis's value is a whole number of raw counts a game count: a mouse
with its own X and Y DPI does the same, so it is on by default (decision of 2026-12-18). Example: 90° of yaw at sensitivity 2, `m_yaw 0.022` needs
2045 counts. With the row off, srconfigs' one value applies to both axes: the Count divider row for a snap,
`round(turn / (0.022 × own))` for a turn and `round(sensitivity / own)` for a mini-snap.
Changing either row while armed arms the step again with the new divider; reset, disarm and a
crash restore as for any snap.

### Angle decay

srconfigs turns on `sar_patch_minor_angle_decay` on Windows, because the view drifts slightly
from the clamp and the snap then lands a little off. The client's rows `no_minor_angle_decay`
and `no_small_angle_decay` (#1285, docs/re/angle_decay.md) do what SAR's minor and small
patches do, are allowed in runs and are on by default (#1396). On Linux only the small one
applies: the game computes the pitch in float itself there (#1289). The major one
(`sar_patch_major_angle_decay`) is banned and is never built. The game's own ApplyMouse still
turns the view through a rotation matrix each frame the mouse moves, so the last float bits of
a landed angle are the game's.

## Run mode

| Piece | Status | Why |
|---|---|---|
| Viewsnaps (arm, next, prev, reset, divider) | `allowed` | Every value it sets is Functional and legal (sensitivity and m_yaw non-NaN, m_rawinput any, sar_dpi_scale any). |
| Arming at a load (Arm when the map loads, on by default) | Run mode: challenge mode only | Automation may only run non-functional commands in a run, except in CM, where functional values that could be set by hand before the run may be. Matches the Load rules' "movement rows change at a load only in Practice and CM". |
| Angle decay fix (minor, small) | `allowed` | SAR's minor and small patches are allowed Functional commands on rules.portal2.sr. The major patch stays unbuilt. |
| "Record snap from this view" | `practice_only` | A route-building tool; reads the view, changes nothing. |

The scripting rule holds by design: each bind (arm, next, prev, reset) sets only Functional values
at once, with no delay and no Action command. The client never moves the view, never calls
`setang` and never presses `+left`/`+right`. `run/rules.h` already requires the mouse values
to be finite; arming never makes them otherwise (tests check zero changes and 180-degree wraps).
`docs/verification.md` gets an entry describing the divider for the verifiers.

## Data model

```cpp
// features/viewsnaps/routes.h
enum class snap_kind_t : std::uint8_t { snap, turn, fixed, mini };
enum class axis_lock_t : std::uint8_t { both, yaw_only, pitch_only };  // snap and mini only
struct snap_step_t {
	float       m_from_pitch, m_from_yaw;  // the reproducible view
	float       m_to_pitch, m_to_yaw;
	snap_kind_t m_kind;
	axis_lock_t m_lock;
	std::string m_hint;       // shown while armed, e.g. "Look up, 1 up 1 right"
};
struct snap_route_t {
	std::string              m_map;       // e.g. "sp_a2_column_blocker"
	place_filter_t           m_places;    // CM, not CM, a fullgame category (Load rules' filter)
	std::string              m_name;
	std::vector< snap_step_t > m_steps;
	bool                     m_builtin;   // from the base set, not the player's own file
};
```

- **Routes are stored as the trigger sets are** (#1306): one `<map>.viewsnaps.json` per map
  (`{ "version", "credit", "routes" }`), never read per frame. The base set is read once at start. The player's files are
  read again when Settings › Viewsnaps opens, when an import is previewed, and before one is written or deleted. One that
  can't be read isn't used: Settings › Viewsnaps, and `p2sr.log` at the start, name it with the reason.
  - **Base set:** `src/features/viewsnaps/base/`, shipped as `<core folder>/viewsnaps/base/`, is
    handled as the trigger base sets are (docs/triggers.md, "The base set"; #1369). It was
    converted from srconfigs' `viewsnap.cfg` (Unlicense, `p2sr/srconfigs`, file
    `srconfigs/viewsnap.cfg`) by `tools/viewsnaps_import`, credits srconfigs and the commit in
    each file, and `upstream.json` names that commit; srconfigs itself is neither shipped nor kept.
    Regenerate with `viewsnaps_import tests/fixtures/sar_import/srconfigs/srconfigs/viewsnap.cfg
    src/features/viewsnaps/base <commit> <committer date, unix seconds>`; a test fails when the
    shipped files differ from that.
    - **Installed:** at start a worker (`viewsnaps::BaseInstaller`) copies the shipped set into
      `<user data>/viewsnaps/base/`, replacing it as a whole when it differs, unless the installed
      set came online from a later commit. The client reads that folder; the shipped one only
      while nothing is installed yet or the shipped commit is later (`base_to_read`, chosen once
      per start).
    - **Updated online:** then, unless **Keep community routes up to date**
      (`viewsnaps_base_updates`, Settings › Viewsnaps, on by default) is off, the same worker asks
      GitHub for srconfigs' latest commit at most once a day (`<user data>/viewsnaps/update.json`).
      A later commit's `viewsnap.cfg` is downloaded from `raw.githubusercontent.com`, converted
      with `parse_srconfigs_routes` and replaces `viewsnaps/base/` as a whole; it is read from the
      next start. A download that fails leaves the installed set as it was, and `p2sr_status` says
      why on its `viewsnaps update:` line. The GitHub request, the daily interval, `update.json`,
      `upstream.json` and replacing a set file by file are shared with the triggers in
      `util/upstream.h` (docs/triggers.md, "Updating online").
    - `viewsnaps/user/` is never read or written by either.
  - **Player routes:** `<user data>/viewsnaps/user/<map>.viewsnaps.json`. A map's routes are a
    set, as a trigger set is (#1315): the player's file for the map replaces its base file as a
    whole (an empty file too), else the base file is used; never both. An edit in the route
    editor panel or Record snap writes the whole set as the player's file, so the first edit of
    a base set makes it their own; Reset to community deletes only their file. The base files change
    only with a client update, and a player's file is never touched by one. Share (the shared
    Share panel, kind `viewsnaps`) exports a map's set as a code or file and imports one for the
    map loaded, which replaces the player's own; the panel says so when there is one. Format
    version 3 (#1326): a step's `kind` is
    `snap`, `turn`, `fixed` or `mini` and its `lock` `both`, `yaw` or `pitch`; a version 2
    file's `full`, `pitch_only` and `yaw_only` kinds read as a snap with that lock and its
    `divider` is dropped, and the file is rewritten once at start. A version 1 file (from when
    the player's routes sat beside the base ones) also gets the base routes it didn't replace
    appended. The converter locks an axis a srconfigs snap doesn't turn. Routes an older version kept in the config
    (`viewsnaps.routes`) join their map's set at the next start, silently; those whose file can't be changed then
    wait there.
    - **Only a file that is as the client left it is changed** (#1918). Before each write or delete the client reads it
      again, and waits up to half a second for one that another program holds. One that can't be read in full, or that a
      newer client made, stays as it is and the edit is refused; only an import may replace it, and says so before. One
      that changed meanwhile is taken in, and the player makes the edit again on what it holds now. Routes that can't be
      saved are used until the game closes.
    - **A file is for the map it is named after,** whatever map its routes name. The game names a workshop map
      `workshop/<number>/<file>`, and a new version of it gets another number: its routes go by the file alone
      (`route_map`), so the new version has them. Two workshop maps with the same file name therefore share their routes:
      nothing tells them from two versions of one map. One with the file name of a map of the game's has its routes in
      `workshop_<file>`, as that chamber's fit nothing there.
  - **Which route a map arms** is kept per map in `viewsnaps.picks` (`picks_setting`; one
    `<map> <key>` line each, the key from `pick_key`, matched by `pick_matches`) and set with
    `Viewsnaps::pick`; it is chosen on Settings, not in the route editor. Route choices come only
    from the route data (#1326): a map's route row offers its routes, each choice's id the pick
    key after its prefix (`viewsnap_crazy_box=hard` for a srconfigs choice route); the row follows
    each edit and import at once. With no pick the first route in the file that holds arms. A pick goes
    by the route's name: a new route gets a free one, a rename takes the pick along and is refused a
    name that another route of the same place or the map's picked route has, and a deleted route takes
    its pick with it. The old `viewsnap_crazy_box` and
    `viewsnap_secret_panel` settings are gone; a value they kept moves into the picks once.
    - A reset or an import that takes the picked route away leaves the map's line in the setting, so that the choice
      comes back with the community's route. It never goes to another one: before a route with that name is saved,
      whether made, renamed or imported, the line is taken out (#1918).
    - `route_for` finds the route that arms where the player is, and so what the route editor and Settings › Viewsnaps
      call in use. On a map that isn't loaded, that is every route that arms in one way or another it is played
      (`routes_in_use`). It is found again at each load, and when Practice is switched in the level.
- The place filter reuses Load rules' place and category (`import/load_rule.h` and
  `features/load_rules/`), so srconfigs' `cm_only`, `non_cm_only` and `cat_only` map one to one. For a route, Practice
  counts as the mode the chamber was loaded in (`route_conditions`).
- **SAR import:** `sar_dpi_scale` becomes the divider row; `viewsnap`, `viewsnap_delta`,
  `minisnap`, `sens_horiz_only(_snap)`, `set_sens` inside a bind become a "Viewsnap" bind with
  that step; `viewsnap_next`/`viewsnap_prev`/`reset_sens` become the feature's binds; per-map
  routes in `sar_on_load` become player routes (or match a built-in one and are dropped);
  `viewsnap_dpi_scale` and `viewsnap_show_info` map to the rows below; `viewsnap_enable_on_load` sets Arm when the map loads; `viewsnap_crazy_box` and
  `viewsnap_secret_panel` set the route row that offers `<svar>=<value>`, so the pick lands in
  `viewsnaps.picks`.
  The "Viewsnaps are SAR's." skips in `sar_tables.h` go.

## UI (no console)

- **Session settings > Viewsnaps and Settings > Viewsnaps** (the same settings):
  Viewsnaps (on by default since #1396), Automatic divider, Count divider (number, default
  500, shown only while the automatic one is off), Arm when the map loads (on by default, #1396), Show
  the hint (on by default since #1396), and one route choice row per map with several
  routes (Session shows only the map loaded). With Arm when the map loads on, a challenge
  mode load arms the route's first snap, in Practice too; nothing else arms at a load (#1314), and a demo's load arms
  nothing. It needs a key for Arm
  next snap, its own or that of a custom action that runs it (#1853): without one a load, and Try snap in the route
  editor, arm nothing and say why. Switched off, it puts back a snap that a load armed, and so does the next load that
  arms none. It arms at the map load itself
  (the client's level init), before any
  frame of the map reads the mouse, so the player's first input, and anything the mouse moved
  during the load, is already divided; the restart told at the level start after it leaves the
  snap armed (#1378).
- **Binds (Controls):** Arm next snap, Previous snap, Reset mouse. They show in the one key list
  with every other job. With no route for the map, Arm says "No viewsnaps for this map" as a toast.
- **HUD hint:** a HUD editor element in the theme's style: the step ("2 of 3"), the hint and the
  movement; it fades in when armed and out at reset, and costs nothing while hidden. Times and
  angles go through the shared formatters.
  Since #1368 a card like the attempt element's, in the bottom left corner by default (the status
  chips' margins): the snap's kind and "1 / 2" on the title row, then a row each for Move, a
  mini-snap's Aim and the Lock, and one short warning line (mouse smoothing, zoom). While nothing is armed and
  the map has a route, the card says that a viewsnap is available, with the route's name and the key that arms it, or
  that Arm next snap has no key; not again in that level once the route's last snap was armed. Like srconfigs the client never detects
  that a snap landed: no
  "landed" message, no automatic next snap and no bar toward the target (that would be an aim
  assist); the player presses Arm next snap, Previous snap or Reset mouse. A restarted map or a
  reset run (restart, auto restart, loading the run's start) disarms the snap and puts the
  player's mouse values back at once, as Reset mouse does. Nothing runs per frame
  while a snap is armed. Turning the feature on changes nothing until a snap
  arms; the Session rows show the binds under the
  switch and the Count divider only while Automatic divider (on by default) is off.
- **Route editor** (an in-game panel like the trigger editor's, #1300; it replaced V7's Settings
  page): opened from Edit viewsnaps on Session settings' Tools heading and the
  Route editor bind (#1325), in Run mode as in Practice. It shows the map loaded now only: where its
  set comes from ("Your own routes for this map", "The community routes: an edit makes them your
  own"), Reset to community (Delete all without community routes; it asks first, with what goes), every route of
  the set editable, a route's steps as rows (from, to, kind, axis lock, hint), New route, Share.
- **Record snap from this view** (Run mode and Practice: it only reads the view): a button on
  the panel and a bind. First press
  stores the current view as "from", second as "to", and the step is added to the route being
  edited. Angles come from the engine's game state (`engine/game_state.h` already has `m_angles`).
- `p2sr_test_snap` (`tests/in_game/`) says how the mouse is set, for the game tests only.
- The wiki gets a "Viewsnaps" page and the Controls, Settings and Moving-from-SAR pages change.

## Tests

- **Unit (headless, both OSes):** the divider's carry (positive and negative counts, a scale
  change clears it, `n == 1` passes through, wrap); the snap math for every srconfigs route
  (the angle after one count is within 0.0001 degrees of the target in float, pitch clamp at
  ±89, yaw wrap across 180, pitch-only and yaw-only steps); the srconfigs parser on the vendored
  file (every route found, filters right); the SAR import mapping (`test_sar_import`).
- **ui_sandbox:** the page, the rows and the HUD hint in each state, captured and self-reviewed
  against the other screens.
- **One hidden game run** (`tests/game/viewsnaps.ps1`, Windows): load a map with a route, arm,
  send counts through the platform's test hook (never real input), check the logged view is the
  target, reset, check the saved values are back; a demo's load after challenge mode arms nothing.

## Tasks

Two open tasks never share a scope folder. Wave A runs in parallel; each later wave needs the
one before merged.

### Wave A

**V1. Vendor srconfigs' viewsnap routes** · `headless` `os:both` `area:docs`
- Goal: bring srconfigs' `viewsnap.cfg` (Unlicense) into the repo as data, unchanged.
- Scope: `third_party/srconfigs/`, `THIRD_PARTY_NOTICES.md`, `third_party/CMakeLists.txt` (copy
  to the output).
- Consumes / provides: nothing / the file in the build output.
- Acceptance: the file and its licence are in the build output; notices list it.
- Depends on: none.

**V2. Count divider on the raw mouse read (Windows)** · `os:windows` `needs-game` `area:platform`
- Goal: a count divider with carry in `RawMouse`'s slot 50 hook, off by default.
- Scope: `src/platform/raw_mouse.*`, `docs/re/raw_mouse.md`, `tests/test_fixes.cpp`;
  one accessor line in `src/fixes/fixes.h`.
- Consumes / provides: `RawMouseLatch` / `RawMouse::set_count_divider`, `count_divider`.
- Acceptance: unit tests for the carry pass; with the divider at 1 the game's counts are
  unchanged (same frames, with and without the thread row); at 500 one game count needs 500
  raw counts; `p2sr_status` shows the divider.
- Also: the divider has its own n per axis (the auto divider, #1296) with exact carry.
- Notes: lands for Windows now, separately from Linux port #1165; coordinate on the shared files.
- Depends on: none.

**V3. Snap math, routes and the srconfigs parser** · `headless` `os:both` `area:features`
- Goal: the pure code: step to settings values, `snap_route_t`, a parser for srconfigs'
  `viewsnap` aliases and `sar_on_load` route blocks.
- Scope: `src/features/viewsnaps/` (new; `snap_math.h`, `routes.*`, `srconfigs_routes.*`),
  `tests/test_viewsnaps.cpp`.
- Acceptance: the unit tests in "Tests" for math and parser pass on both OSes.
- Depends on: none (reads a test fixture copy until V1 lands).

**V4. Angle decay fixes (minor, small)** · `needs-re` `needs-game` `os:windows` `area:fixes`
- Goal: find with REA what makes the view drift at the pitch clamp and after small turns, and add
  fix rows that stop it the way SAR's two Functional patches do (`allowed`, on by default since
  #1396). Never the
  major patch.
- Scope: `src/fixes/visuals/angle_decay.*`,
  `docs/re/angle_decay.md`, the feature table row (append).
- Acceptance: a hidden run holding the clamp for 60 s logs no pitch drift with the row on and the
  stock drift with it off; Linux port issue linked.
- Depends on: V2 merged (both touch `src/fixes/fixes.h`).

### Wave B

**V5. Viewsnaps feature** · `needs-game` `os:windows` `area:features`
- Goal: the "Automatic divider" row (see "Automatic divider"; reworked to a per-axis divider
  while armed by #1296), plus arm, next, prev, reset, saved values with crash restore, auto-arm at load with the Run
  mode rule, the binds, the Settings rows, the HUD hint, the feature table row
  (`allowed`), the `docs/verification.md` entry, the wiki pages, `p2sr_snap` for
  the test.
- Scope: `src/features/viewsnaps/`, `src/core/feature_table.h` and `client*.cpp` (append),
  `src/features/settings/feature_settings.cpp` (rows), `src/features/hud/` (one element),
  `docs/verification.md`, `tests/game/viewsnaps.*`.
- Acceptance: the hidden game run above; auto divider leaves aiming 1:1 and divides an armed snap per axis; arming in Run mode outside CM at load does nothing; in
  CM it arms; reset and a killed game both restore the values; ui_sandbox captures.
- Depends on: V1, V2, V3.

### Wave C

**V6. SAR import: viewsnaps** · `headless` `os:both` `area:features`
- Goal: the mapping in "Data model", replacing the skips.
- Scope: `src/features/import/`, `tests/test_sar_import.cpp`.
- Acceptance: srconfigs' own setup imports with routes, binds and rows, no viewsnap skips left;
  Undo removes them.
- Depends on: V5.

**V7. Viewsnaps page and "Record snap from this view"** · `headless` (ui_sandbox) + one game check
- Goal: the route page and the practice-only recorder.
- Scope: `src/features/viewsnaps/` (page files), `tests/test_viewsnaps.cpp`.
- Depends on: V5. Must not be open together with another task in `features/viewsnaps/`.

**V8. Linux: divider and decay** · `needs-re` `os:linux` `area:platform`
- Goal: the divider on Linux's SDL mouse path and V4's fixes for Linux.
- Scope: `src/platform/` (Linux files), `src/fixes/visuals/angle_decay.*`, the RE notes.
- Depends on: V2, V4, V5 (all merged). Not on #1165, which touches the same files: one after the other.

## Open questions

1. **Moderators / verifiers:** does a client count divider count as `sar_dpi_scale` (Functional,
   any value)? Viewsnaps are `allowed` in the feature table: the divider is held to what a mouse
   DPI change does (decision of 2026-12-18). Still open: is a per-axis divider (the auto divider)
   the same as a mouse with its own X and Y DPI to the verifiers?
2. **Moderators:** is arming at a load in a CM run fine when the same values could be set by hand
   before the run? And is pressing Arm next mid-run one key press with only Functional commands,
   so legal in every category?
3. **Moderators:** must runs show anything (a demo marker or the status line) when a snap was
   armed, or is the settings change in the demo enough?
4. **Verifiers:** the client's angle decay fixes must match SAR's minor and small patches. Who
   checks them, and against which test?
Maintainer questions, answered 2026-12-17 (defaults chosen):

5. srconfigs' routes ship built in (V1 vendors them; srconfigs is Unlicense).
6. Sign convention: srconfigs' "always one up, one right" kept.
7. V2 lands for Windows now, separately from Linux port #1165.
8. Arming only warns about `m_filter` and zoom, never forces. V8 (Linux) is filed `os:linux` and
   left for the Linux port owners (PortalRex), not us.

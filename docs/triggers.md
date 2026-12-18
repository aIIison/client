# Trigger files (mtriggers)

Custom split triggers ("mtriggers") split a single map into named segments. The client keeps
each category in a readable JSON file, `<map>.triggers.json`, and converts to and from SAR's
`sar_speedrun_cc_*` commands so the community set
([p2sr/portal2-mtriggers](https://github.com/p2sr/portal2-mtriggers), Unlicense) carries over
without loss. The code is in `src/features/triggers/`; `triggers.h` is the API.

## Where files live and which one wins

| Folder | What it holds |
|---|---|
| `<user data>/triggers/base/<map>.triggers.json` | The base set, installed from the client folder at every start or downloaded online (see [The base set](#the-base-set)); `upstream.json` next to them names its commit |
| `<user data>/triggers/user/<map>.triggers.json` | Your own sets and edits; never touched by the client |

When a map loads, the client reads the **user** file for that map if there is one, otherwise
the **base** file. A user file replaces the base file for that map as a whole; the two are
never merged. If the user file exists but can't be read, the error is reported and the base
file is *not* used instead, so a broken edit is noticed rather than silently ignored. A
category that covers several maps (`"maps"`) is written once per map, under each map's name.

## The base set

The client ships the community set from
[p2sr/portal2-mtriggers](https://github.com/p2sr/portal2-mtriggers) (Unlicense), pinned to one
upstream commit, in its own folder as `triggers/base/<map>.triggers.json` next to the core,
with `upstream.json` naming that commit and its committer date (unix seconds). The recorded
partner's per-map gate lists (`<map>.gates.json`, docs/recorded_partner.md) ship in the same
folder. They aren't trigger sets: nothing here reads or installs them, and rebuilding the base set
keeps them.

- **Making it.** `scripts/triggers_base.ps1` checks the upstream repository out at the pinned
  commit (in the ignored `.tools/portal2-mtriggers`), runs `tools/triggers_import` (built with the
  client) over it and rewrites `src/features/triggers/base/`. The tool runs every category file
  through `import_upstream`, which is `import_sar` plus each set's `source` (upstream, commit and
  the file's path upstream), and writes one file per map plus `upstream.json` with `write_base`
  (the script passes the commit's date from `git show -s --format=%ct`). To take upstream
  fixes, bump `-Commit` in the script, run it, update `THIRD_PARTY_NOTICES.md`, and commit the
  result. With that checkout present, the full-set test checks the shipped files are exactly
  what the importer makes of it.
- **Shipping it.** The build copies the folder next to the core, and `scripts/package.ps1` and
  `scripts/install.ps1` ship it with `ui/`.
- **Installing it.** At startup a worker thread (`BaseInstaller`, never the game thread) brings
  `<user data>/triggers/base/` up to the shipped set: a map's file is written when it is
  missing, can't be read, or comes from another commit than the shipped one, and when the
  commit changes, maps the shipped set doesn't have are removed. Files already current are left
  alone, and `triggers/user/` is never read or written. Maps loaded before the worker finished
  (only on the very first start) find their set from the next map load on.
- **Newer commits never go back.** When the installed set came from an online update with a
  later committer date than the shipped one, the shipped set is left out (`p2sr_status` adds
  `(downloaded)`). A client shipping a later commit than the download replaces it.
- **When it fails.** If the base folder can't be made or a file can't be written, the sets in
  `triggers/user/` still load, and `p2sr_status` says why on its `triggers base:` line; when all
  is well that line reads `152 sets at a3c5992, 0 updated this start`.

### Updating online

After installing, the same worker checks upstream for a newer commit (`update_base`), unless
**Settings → Timer & splits → Custom splits → Update the community trigger sets** (`triggers_base_updates`, on by
default) is off; then the client makes no request at all.

- **At most once a day.** `<user data>/triggers/update.json` keeps the time of the last check.
  A check that fails still counts, so a network that is down isn't asked at every start.
- **What it asks.** GitHub's API for the latest commit of the default branch
  (`/repos/p2sr/portal2-mtriggers/commits/HEAD`). When its committer date is later than the
  installed set's, it lists that commit's files (`/git/trees/<commit>?recursive=1`, two API
  requests in all, well inside GitHub's limit for clients without a token) and downloads every
  category `.cfg` from `raw.githubusercontent.com` at that commit. Paths with anything but
  letters, digits, `_`, `-`, `.` and `/`, or with `..`, are refused.
- **How it installs.** The files go into `triggers/base.download/`, are converted with
  `import_upstream` and written with `write_base` into `triggers/base.new/`, which then replaces
  `triggers/base/` as a whole (the old folder comes back if that rename fails). So a set dropped
  upstream goes too, and a map loading during the swap of a few milliseconds finds no base file
  only for that load.
- **When it fails.** A failed request, an unreadable answer, a file that doesn't convert or a
  folder that can't be renamed leaves `triggers/base/` exactly as it was, and the temporary
  folders are removed. `p2sr_status` says why on its `triggers update:` line, which otherwise
  reads `up to date`, `updated to <commit>`, `checked within the last day` or `off`.
- **Stopping.** Quitting cancels a download in flight; the next due check starts over.
- **Shared.** The request for the latest commit, the daily interval, `update.json`,
  `upstream.json`, the worker and the folder swap live in `util/upstream.h`; the viewsnap base
  routes use the same (docs/viewsnaps-plan.md).

## Making and managing sets in game

Everything here is in `src/features/triggers/`: `trigger_editor.h` is the editing logic (pure,
unit tested), `trigger_tools.h` the editor panel, the world overlay and `p2sr_trigger`, and
`triggers_page.h` the Triggers page.

### The trigger editor (Practice mode)

The `trigger_editor` feature is practice only and has no on/off row in Settings (#1088): it does
nothing until its bind or button opens it, so it is always on. In Run mode the binds and
`p2sr_trigger` refuse with the practice tools' message, and switching to Run mode while editing
stops the edit.

The two keys are binds on the Controls page (*Triggers → Trigger editor*), for `p2sr_trigger edit`
and `p2sr_trigger zone`. F7 and F8 are only their defaults (moved over once from the old key
settings, `game_options/old_keys.h`).

- **F7** (`p2sr_trigger edit`) opens the editor panel on the loaded map's
  set: your own file if there is one, else the base set, else a new set named after the map.
  A user file that can't be read is not replaced; the editor says why.
- **F8** (`p2sr_trigger zone`, *Drop a split zone*) drops a zone where you stand (64 × 64 × 80 units, from your
  feet up), named `Split <n>`, starting an edit if none runs. The panel has the same button.
- In the panel, the game shows through on the left. Click near a handle of the selected zone
  (the small boxes on each face and at its centre) and drag: a face moves along its axis while
  the opposite face stays, the centre moves the zone across the floor. Clicking
  another zone, a map trigger a rule is tied to, or a label selects its rule and scrolls the list
  to it: a label first, then the nearest box (one you stand in counts where the view leaves it). A
  map trigger without a rule only says what it is and what it sends; empty world selects nothing. *Turn left* and *Turn right* rotate the zone by 15 degrees.
- *Inputs* opens a panel of its own beside the editor's, with the newest distinct entity inputs
  since the edit started (the button counts them while it is closed, and it stays open or closed
  for the session; Esc closes it first). Clicking one adds an `entity` rule for it (by target name, or by class when the entity has
  no name; with its parameter). As a coop guest of a stock host entity inputs only run on the
  host's server ([docs/re/coop.md](re/coop.md)), so the list says so and stays empty; zones
  still work.
- *Add crouch-fly split* adds a split named `Crouch fly <n>` that fires when you start to crouch fly.
- Rules can be renamed (rules that wait for one with `after` follow the new name), moved up
  and down, removed (rules that waited for it no longer wait), and set to Start, Split or Stop.
- Every rule of the set is listed, whatever the level holds. An entity rule whose entity isn't
  there when the panel opens (a trigger that removed itself, a rule from another map) says *Map
  trigger not in this level*: nothing of it is drawn, and it can be edited like any other. An
  entity that can't be seen but that another one's output names counts as there.
- **Save and test** validates the set and writes `<user data>/triggers/user/<map>.triggers.json`
  in the format below (never anything under `triggers/base/`). The matcher reads the map's set
  again at once, so the next attempt uses it. *Hide* (or Esc) closes the panel and keeps
  editing; *Stop editing* drops unsaved changes. A restart keeps the edit; loading another map
  ends it.

**Share** (#616) exports the edited set as a share code or a file and imports one for the
loaded map. A code is `p2sr.triggers.<version>.<data>.<check>`: the set in this format, in
URL-safe base64, and its CRC-32, so a code cut short is refused rather than read in part; a file
in `<user data>/shared/` holds the same code. The importer previews the set in the editor,
refuses a set that isn't for the loaded map, a broken one or a newer one (by the code's version
or the set's), and saves it like **Save and test**, so it is the player's own file afterwards.
`features/share/` holds the code and the panel, which the HUD layout editor shares.

For development and test scripts, `p2sr_trigger edit|zone [name]|crouchfly|inputs|pick <n>|rename
<name>|action start|split|stop|rotate <degrees>|list|save|done|view 0|1` does the same on the
selected rule; players use the keys and the panel.

### The world overlay and the trigger view

While editing, every zone, portal and jump rule of the set is drawn in the world with its
name: zones in mint, portal zones in orange, the selected rule in the accent blue with its handles. With
the `trigger_view` row on (practice only; *Settings → Practice → Trigger tools → Show triggers*), the loaded map's set is drawn
the same way while not editing, from the map's load, hit or not. The overlay uses the engine
bridge's world drawing, whose shapes stay until cleared: it is redrawn only when a map loads or
the set, the selection or a switch changes, and cleared when the level ends, so nothing of a
map shows over the menu, a loading screen or the next map. It does no work per frame, and with
both rows off nothing is drawn at all. Walls don't hide the lines (world_draw.h).
`p2sr_trigger state` prints what the view holds and draws, for the game tests
(`tests/game/trigger_view.cfg`).

**The map's own triggers (#429).** An entity rule fires on a map entity's input, so the view
also draws the map entities it is tied to, as boxes from their collision bounds, in the accent
blue and labelled with the rule's name: the rule's own entity when it has a box (a door, a
trigger), and every entity with a box whose outputs send that input to it (the trigger or
button the player touches), followed back through entities without a box (a relay) up to three
steps. Names match without case and with a trailing `*`, as the engine does. With *Settings →
Triggers → Show every map trigger* on, every other `trigger_*` entity is drawn too, grey and
without a label, so it never crowds the splits' names; it also works on a map without a set.
The entities are read from the server once the level starts (and after a restart), only while
the view or the editor is on, and forgotten when the level ends; positions aren't followed
after that, so a moving trigger stays where it started. Only entities with an edict are seen:
a relay without one (most `logic_*` entities) breaks the chain back to the trigger. A coop
guest has no server, so it draws its zones only; on Linux the entity fields aren't checked yet
(#442) and the view draws zones only. `p2sr_trigger state` says which and why, and lists each
tied entity (`tests/game/map_triggers.cfg`). Offsets: [re/map_triggers.md](re/map_triggers.md).

The HUD's splits panel lists the loaded set's split rules, in order, from the level's start:
the ones this attempt reached with their time and delta, the others with the comparison's
time. A restart clears the marks until the next attempt starts. Without a set it lists the
comparison's splits and this attempt's, as before.

### The Triggers page (Settings)

Lists every map with a set in user data: which set is active (*Your set* or *Base set*), the
base set's commit, and *Loaded now* for the current map. Both buttons work in Run mode too:

- **Revert to base** deletes only your file for that map; the base set (if any) is active
  again, at once for the loaded map.
- **Export for SAR** writes your set in SAR's syntax (`export_sar`) to
  `<user data>/triggers/export/<map>.cfg`.

## The format

```json
{
  "version": 1,
  "name": "Doors",
  "maps": [ "mp_coop_doors" ],
  "default_action": "split",
  "conditions": { "categories": [ "cm" ] },
  "source": { "upstream": "p2sr/portal2-mtriggers", "commit": "a3c5992...", "file": "portal2/coop/01_team-building/01_doors.cfg" },
  "rules": [
    { "name": "Start", "kind": "load", "action": "force_start" },
    { "name": "Ground Blue", "kind": "zone", "center": [ 0, 0, 0.031 ], "size": [ 65536, 65536, 50 ], "angle": 0, "player": 0 },
    { "name": "Portal", "kind": "portal", "center": [ -10272.05, -544.03, 64.15 ], "size": [ 127.9, 1, 127.99 ], "angle": 0 },
    { "name": "End Trigger Blue", "kind": "entity", "target_name": "team_door-team_proxy", "input": "OnProxyRelay1" },
    { "name": "Flags Blue", "kind": "flags", "player": 0 },
    { "name": "End", "kind": "end", "action": "stop" }
  ]
}
```

### The set

| Key | Required | Meaning |
|---|---|---|
| `version` | yes | The format version; this client reads 1. A newer file is refused, not guessed at |
| `name` | yes | The category name, shown in the timer and used for PBs |
| `maps` | yes | Every map file name the category applies to (alias maps such as `st_a1_tramride` and `sp_a1_tramride`) |
| `default_action` | no (`split`) | The action of rules that don't set one |
| `conditions` | no | When the set applies: `coop` (`true` only in coop, `false` only in single player; absent for both) and `categories` (e.g. `["cm"]`; absent or empty for every category) |
| `source` | no | Where the set came from: `upstream` repository, `commit`, and `file` path inside it |
| `rules` | yes | The rules, in order; names are unique within a set |

Sets imported from portal2-mtriggers get `"conditions": { "categories": [ "cm" ] }`, because
that set only switches itself on in challenge mode.

### Rules

Every rule has a `name` and a `kind`, and may have:

| Key | Meaning |
|---|---|
| `action` | `start` (only when not running), `force_start` (start over even when running), `split`, `stop`, `pause`, `resume`; absent means the set's `default_action` |
| `player` | `0` (blue, or the first splitscreen player) or `1` (orange, or the partner); absent means either. Ignored when the event doesn't say which player it was (entity inputs) |
| `after` | The name of another rule in the set; this rule only fires after that one fired in the same run |
| `cycle` | `[ start, every ]`: the rule's tick moves forward to the next tick that ends a cycle of `every` ticks counted from `start`, as in SAR |

| Kind (SAR's name) | Fires when | Its keys |
|---|---|---|
| `load` (`load`) | The level starts | |
| `entity` (`entity`) | An entity receives an input | `target_name` and/or `class_name` (at least one), `input` (required), `parameter` (optional; when present it must match exactly). Names match exactly; a trailing `*` matches the rest of a name (`door_*`) |
| `zone` (`zone`) | A player is inside the box | `center` and `size` (three numbers each; size is the full width on each axis), `angle` (degrees about the vertical axis) |
| `portal` (`portal`) | A portal is placed inside the box | as `zone`, plus `portal`: `"blue"` (primary) or `"orange"` (secondary); absent for either |
| `jump` (`jump`) | A player jumps (the jump button goes down while on the ground) inside the box | as `zone` |
| `flags` (`flags`) | A player touches the challenge mode end flags | |
| `end` (`end`) | The level ends | |
| `crouch_fly` (`fly`) | A player crouch flies | |

A point exactly on a box's edge is outside it, as in SAR. Each rule fires at most once per
run; starting a run (or a new level) makes every rule ready again.

`crouch_fly` fires when the fly starts, not while it lasts. The server sees it, so a coop guest of
a stock host can't split on it. The editor's *Add crouch-fly split* adds one.

### Coop checkpoints

Two split rules named for the same place and one player each, `Ground Blue` and `Ground Orange`
(or `Blue Start` and `Orange Start`), are one checkpoint, "Ground" (#723, `data/checkpoints.h`). Its
time is the later hit. The rules, the splits the store keeps, the timer events and the coop link
stay one per player; the HUD, the comparisons, the checkpoints' golds and the sum of best use the
checkpoints. A rule without its other half stays a split of its own.

## SAR's syntax

`import_sar` reads what the community set uses:

```
sar_speedrun_cc_start "Doors" map=mp_coop_doors action=split
sar_speedrun_cc_rule "Start" load action=force_start
sar_speedrun_cc_rule "Ground Blue" zone center=0,0,0.031 size=65536,65536,50 angle=0 player=0
sar_speedrun_cc_finish
sar_on_load cond "var:__mtriggers_enable=1 & map=mp_coop_doors" sar_speedrun_category "Doors"
```

- `sar_speedrun_cc_start` gives the name, `map=a|b` and the default `action`.
- Each `sar_speedrun_cc_rule` gives a name, SAR's type name, and `key=value` options:
  `targetname`, `classname`, `inputname`, `parameter`, `center`, `size`, `angle`, `portal`,
  `player`, `ccafter` (or SAR's own `after=<category> - <rule>`), `cycle=<start>,<every>`,
  `action`, and `map` when it equals the category's maps.
- The `sar_on_load cond "...map=..." sar_speedrun_category` hookup must name the same maps.
  `var:__mtriggers_enable=1 &` in it becomes the `cm` category condition.
- Anything else (another command, an unknown option, a rule for other maps than its
  category) is refused with its line number, never dropped silently.

`export_sar` writes a set back in the same form. Import followed by export gives the same
commands with the same options (their order may differ). Every category file in the pinned
portal2-mtriggers commit round-trips; the tests check the copies in `tests/data/triggers/`,
and the whole set when a checkout is in `.tools/portal2-mtriggers`.

## Split times for a recorded run (#256, #356)

A comparison against a run from a chamber's board (the WR, or a run chosen with *Compare*
on the CM browser's Board tab, #304; "Board run" with no run picked measures against the WR)
takes that run's split times from the first of these that has them:

1. **The boards' segments.** The new boards read each run's SourceAutoRecord split data when
   they render its demo and publish it at `changelog/<id>/segments`: a list of
   `"<Category> - <Rule>"` names with the ticks (60 a second) spent in each, summing to the
   score. `boards::match_segments` takes the name after the set's name (else after the first
   " - "), matches it exactly to a split rule of the chamber's set, and gives that
   rule the segments' running total. Each rule is matched once; segments named for rules the
   set doesn't have (an older or newer mtriggers file, the closing "Flags") only add their
   ticks. An import of the player's runs also keeps the time from the last split to the finish, as a
   best segment named after the set's stop rule, so a run's best segments add up to its time, and folds each coop pair of
   splits into its checkpoint ([below](#coop-checkpoints)). When no name matches but there is one segment per split rule plus the closing one,
   they are taken in order, unless the run's demo can replay every rule of the set (load and
   zone rules, such as a player's own zones): then the demo gives the exact times instead of a
   guess (#918), or the set has one coop player's rules, whose order changes from run to run
   (#1112). Older runs and runs without SAR data answer `null`.

   A coop run ([#1112](https://github.com/aIIison/client/issues/1112)) has two changelog ids,
   `cl_id1` and `cl_id2` in its board row, and both answer the same list. Each player's split is
   its own segment, in the order the run reached them, with a `splits` list holding the same
   name and ticks again. Doors' #1 run (changelog 370127, `tests/fixtures/leaderboard/segments_370127.json`):

   ```json
   [{"name": "Doors - Ground Blue",   "ticks": 141, "splits": [{"name": "Doors - Ground Blue", "ticks": 141}]},
    {"name": "Doors - Ground Orange", "ticks": 8,   "splits": [...]},
    {"name": "Doors - Portal",        "ticks": 92,  "splits": [...]},
    ...
    {"name": "Doors - Flags Orange",  "ticks": 59,  "splits": [...]},
    {"name": "Doors - Flags Blue",    "ticks": 3,   "splits": [...]},
    {"name": "Doors - End",           "ticks": 0,   "splits": [...]}]
   ```

   Today's categories name a player's split as the set's rule does ("Ground Blue"). Runs read
   with older categories say "Ground B" and "Ground O", or "<rule> - Blue"; those match the
   rule for that colour. Their "Flags 1" and "Flags 2" name the first and second player to
   reach the flags, not a colour, so they match nothing and those players' pills stay muted
   rather than show the wrong player's time.
2. **The run's demo**, replayed with the zone rules (below).
3. **The run's path.** A demo that replays no split still says where the runner was on each
   tick. The timer keeps that path (`timer::path_point_t`, at most 8192 points) and, once per
   game tick, finds the point nearest the player around the last one matched
   (`timer::match_path`); the pace is the attempt's time minus that point's, and the HUD shows
   it as the delta while no split delta is known.
4. Otherwise only the run's final time.

The fetch goes through the leaderboard's request queue and cache, the matching and the demo
work run on `boards::RunReader`'s worker, and the timer reloads the comparison when
`Boards::runs_revision()` moves, so a run that arrives mid-attempt is used at once. Any board
entry's run is read the same way (`Boards::fill_run`).

`demos::read_positions` reads where the recording player's origin (feet) was on each packet frame
(each frame's first command info holds the view origin, 4 bytes in), and
`triggers::replay_splits` runs the map's set over those positions: the level starts on the
first tick and zone rules are matched tick by tick as in the game. Split times count from
the set's load start rule.

Only load and zone rules can be judged from positions. A set that starts or splits on
anything else (entity inputs, portals, jumps, crouch flying, flags, the level end) gives no
splits at all rather than a wrong subset. Flags and end rules that only stop the run are
skipped, since the final time comes from the boards. A demo's view origin is the player's
feet, the same point the triggers match, so the positions replay as they are.

The boards download the run's demo through the Board tab's Watch path, and a worker
(`boards::RunReader`) reads and replays it with the map's set (your own file, else the base
set), so the game thread never reads a file. The result is kept per map and run
(`boards::RunCache`), and the timer takes it through `timer_sources_t::m_board_run` when an
attempt starts. Recorded runs hold a position every second tick, so a replayed split can be a
tick off the live one. In the pinned community set only Propulsion Flings
(`sp_a3_speed_flings`) splits on zones alone, which is why the boards' segments come first;
the Board tab says where a run's splits came from.

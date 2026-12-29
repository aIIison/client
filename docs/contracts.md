# Core contracts

These are the shared interfaces every parallel task codes against (plan section 2), written by
task 0.3 (#3). Read this file before you code against any of them.

**Changing one.** A refactor that behaves the same may change a header listed here, in the same PR
as everything that uses it and its section below. A change in what it promises needs an approved
issue labelled `contract` first: other behaviour, another limit, something new that others will
rely on. `sdk/p2sr_mod.h` is never refactored: mods that others built use it as it is.

What a header promises is its **public surface**: types, enums, constants, free functions
and public members. Classes that another task implements (`Config`, `Store`, `Ui`) keep their
storage behind a private `impl_t` that the implementing task owns, so filling in the stub never
needs a contract change. `os/os.h` and `os/abi.h` joined this list with task 0.6 (#17), and
the public mod API `sdk/p2sr_mod.h` (#20) has its own, stricter rules (plan section 4).

Rules that hold for every contract:
- **Portable.** Every header here compiles on Windows (MSVC) and Linux (Clang, `-m32`) and
  includes no platform, engine, RmlUi or SQLite headers.
- **Game thread.** Unless a function says otherwise, call it on the game's main thread.
- **No allocation on the frame path.** Event dispatch, game state reads, config reads and HUD
  value updates never allocate.
- **Plain data at the edges.** Event payloads and the game state are trivially copyable structs
  with no `std` types, so the mod API (#20) can expose them to C.
- **Fail closed.** A stub or a failed install returns a safe default (`false`, `0`, empty,
  `invalid_*`) and never crashes.
- **User data, never the game folder.** `Config` and `Store` take the user data folder from the
  caller (`startup_t::m_user_data`); nothing is written into the Portal 2 install.

| Header | What it is | Implemented by | Consumed by |
|---|---|---|---|
| `core/client.h` | the `Client` that owns every feature | 0.3 (#3); features add themselves | boot (#6, #19), every feature |
| `core/feature_table.h` | feature rows, run status, run mode | 0.3 (#3) | `Client`, run/practice mode (3.5), settings (#15), fixes (#21), trims (#16), mod loader (#23) |
| `core/events.h` | typed game events and the listener table | 0.3 (#3); fired by the engine bridge (#8) | timer (#12), demos (#13), HUD (#14), triggers (#28), coop (#27, 3.12), mod API (#20, #23) |
| `engine/game_state.h` | the per-tick snapshot | engine bridge (#8) | timer (#12), HUD (#14), triggers (#28), ghost (3.4), mod API (#20) |
| `engine/game_profile.h` | whether the running game is Portal 2 | 0.3 (#3), in `engine/game_profile.cpp` | the fixes' install, `source_sdk/` |
| `core/config.h` | typed settings, change listeners | data layer (#9), in `data/config.cpp` | settings screen (#15), HUD (#14), every feature, mod API (#20) |
| `data/store.h` | attempts, PBs, splits, sessions, demo index, board cache, mod key/values | data layer (#9), in `data/store.cpp` | timer (#12), demos (#13), CM browser (3.1), attempts (3.2), main menu (#11), leaderboard (#24), mod API (#20) |
| `ui/ui.h` | screens, data models, toasts, the HUD layer | render + RmlUi (#7), in `ui/ui.cpp` | main menu (#11), HUD (#14), settings (#15), CM browser (3.1), mod API (#20), `ui_sandbox` |
| `os/os.h` | pages, protection, modules, dynamic loading, paths, threads | 0.6 (#17), in `os/os_windows.cpp` and `os/os_linux.cpp` | `util/memory/`, `engine/`, boot (#6, #19), mod loader (#23), leaderboard (#24), every area that needs the OS |
| `os/abi.h` | calling conventions, compiler words, the register thunk | 0.6 (#17) | every hook and engine call, `util/memory/`, `engine/`, `platform/`, `fixes/`, `frontend/` |
| `os/http.h` | one blocking HTTP GET or POST for worker threads | 2.10 (#24), POST by #939, in `os/http_windows.cpp` and `os/http_linux.cpp` | leaderboard (#24), later network features |

---

## `core/client.h`

The client, in p2boost's `Plugin` pattern without the server-plugin ABI: the core library is
loaded before the engine by our own boot binary. There is one instance, `g_client`; tests make
their own.

- `bool startup( const startup_t& )`: `startup_t` carries the user data folder and safe mode.
  Calls `install_features( )`, which wraps every install in `require( ok, "reason" )` or
  `require( feature_t, ok, "reason" )`. A failure is recorded and the feature stays off; it
  never stops the others. Returns false only without a user data folder.
- `void shutdown( )`: removes features in an explicit, commented order (features first, then
  the UI, then the store so queued writes land); safe to call twice. The destructor calls it.
- Services: `events( )`, `config( )`, `store( )`, `ui( )`, and `game_state( )` (read-only).
- Parts: `game( )`, `loading( )`, `settings( )`, `mods( )`, `run( )`, `tools( )`, `hud( )`, `menus( )`,
  `demos( )`, `coop( )` and `imports( )`, each the struct that owns its area's features
  (`src/core/client/x_part.h`). They and the helpers `client.h` marks as theirs are for
  `src/core/client/` and tests, not for features.
- Run mode: `mode( )`, `set_mode( run_mode_t )` reapplies every feature and fires `mode_changed`.
- Features: `feature( )`, `set_feature( )` (bounded by the row's maximum; refuses to switch on a
  feature that failed to install), `feature_available( )`, `feature_active( )`, `run_status( )`
  (the strictest active status, what the Run-mode badge shows).
- `print_status( print_fn_t, void* context )`: the text of `p2sr_status`, one line per call:
  version, mode, run status, every feature row with its value and state, then every install
  failure under `issues:`. The engine layer registers the console command and prints the lines
  once the console is connected (#8, #17); tests read them directly.
- `errors( )`: the install failures, in order.

**Adding a feature to the client** edits its part and `client.cpp`, not `client.h`: the feature's
member in `x_part.h`, one `require( feature_t::x, ... )` line in an install function of the part
(`client.cpp` calls them in order), one `remove( )` line in `client_shutdown.cpp` at the place its
dependencies demand (with a comment saying why), and one
`x( ).m_x.set_enabled( feature_active( feature_t::x ) )` line in `apply_enabled_state( )`.

## `core/feature_table.h`

The rows of the features that don't bring their own yet. A new feature is a class derived from `Feature`
(`core/feature.h`), which carries its row; `feature_rows( )` and `feature_count( )` have both kinds, the table's first.
The table shrinks as features move, and no row is added to it any more.

One row per switchable feature, like p2boost's `fix_table.h`:
`enum class feature_t` plus `feature_table[]` with a `static_assert` that keeps them in sync.
Each `feature_info_t` row holds the name (used by `p2sr_feature` and the settings), the default
value, the maximum (1 for a switch, higher for a rate such as `partner_view_fps`), the help text,
the **run status**, the group and the **Run mode minimum** (`m_run_minimum`, #580): for a rate row
whose low values the verifiers don't accept, the lowest non-zero value Run mode allows. Below it
the row is off in Run mode, as if it were 0. It is 0 (no limit) for every row but
`shadow_depth_fps` and `partner_view_fps` (#1011), whose minimum is 30. `m_minimum` is the lowest value, which counts
as off, and `m_grouped_in` the switch in Settings that stands for the row and a few more.

- `run_status_t`: `allowed`, `pending_approval` (timing-neutral but not yet approved by
  verifiers, e.g. modpacks) or `practice_only` (changes gameplay; always off in
  run mode). `feature_active` is false in Run mode for a `practice_only` row and for a value
  under the row's Run mode minimum.
- `run_mode_t`: `run` or `practice`.
- `feature_group_t`: `client`, `practice`, `performance` (what `p2sr_performance 0|1` switches),
  `frontend`.
- Free functions: `default_features( )`, `feature_info( )`, `feature_active( which, value,
  available, mode )`, `strictest_run_status( values, available, mode )`, `run_status_name( )`,
  `run_mode_name( )`.

The table had a row for every feature the plan names. p2boost's performance fixes (names, defaults, maxima and help
copied from p2boost, `pending_approval` at first and `allowed` since verifiers approved them after #580) and the other
fixes have moved to their classes, and so has what belongs to a run or to practice. A task implements its rows; it
doesn't rename them or change their run status, default or maximum: that needs a `contract`
issue, and a run status change also needs the verifiers.

## `core/events.h`

Typed game events. `event_t` lists them, and each has a plain payload struct named
`<event>_event_t` with a `static constexpr event_t type`:

| Event | Payload | Fires when |
|---|---|---|
| `map_loaded` | map | a map finished loading |
| `level_start` | map, tick | the player can move |
| `level_end` | map, tick | map change, disconnect, quit to menu |
| `cm_timer_start` | tick | the game's CM timer starts |
| `cm_timer_stop` | tick, ticks counted, finished | the game's CM timer stops |
| `player_spawn` | player, tick | a player spawns |
| `restart` | map, tick | the level restarts (any way) |
| `demo_start` | demo name, tick | any demo recording starts, ours or SAR's |
| `demo_stop` | demo name, ticks recorded | it stops |
| `mode_changed` | mode, previous | run/practice switch (fired by `Client`) |
| `frame` | frame number, frame time, `const game_state_t*` | every frame, after the state refresh |
| `entity_input` | target name, class name, input name, parameter, tick | an entity receives an input on the server (triggers, #28) |
| `portal_placed` | player, portal (0 primary, 1 secondary), position, tick | a portal is placed |
| `cm_flags` | player, tick | a player touches the CM end flags |
| `timer_start` | timer (CM or fullgame), map, category, tick | one of the client's timers starts a run (fired by the timer, #169) |
| `timer_split` | timer, name, index, time, segment, trigger | the running timer splits; `trigger` when a split trigger fired it |
| `timer_reset` | timer, time | the running timer stops without finishing |
| `timer_finish` | timer, time in ticks, seconds per tick, seconds | the running timer reaches the end of its run |
| `client_shutdown` | none | the game quits: the client's `Shutdown` is about to run and the bridge's hooks come out right after; listeners (the fixes) take their own hooks out now. Internal, not in the mod API (#234) |
| `coop_level_resume` | map, tick | in a coop session out of challenge mode, the first time in a level that `ss_force_primary_fullscreen` goes to 0 after `stop_transition_videos_fadeout` ran: where the rules start timing a coop level (#392). Host and guest. Not in the mod API |
| `coop_level_transition` | map, tick | in a coop session out of challenge mode, `playvideo_end_level_transition` runs (once per level): where the rules stop timing a coop level (#392). Host and guest. Not in the mod API |
| `server_tick` | tick | the server simulated a tick, before anything of the next one. Not on a coop guest. Not in the mod API |
| `crouch_fly` | player, tick | a player starts to crouch fly: the game counts them as in a funnel's beam, but they are in none. Once per fly (triggers, #653). Not in the mod API |

Players are 0 for the local player (or splitscreen slot 0) and 1 for the partner (or slot 1).
Strings and pointers in a payload are borrowed for the duration of the call.

`Events` keeps listeners as a function pointer plus a `void* context` (p2boost's callback
style) in fixed tables of `max_listeners` (128, #2206) per event:
`add_listener< payload_t >( fn, context )`, `remove_listener< payload_t >( fn, context )`,
`remove_listeners( context )`, `dispatch( payload )`. Adding, removing and dispatching never
allocate; a listener may remove itself during dispatch. `available( event )` /
`set_available( event, bool )` let the producer say which events it can fire this session: a
coop guest of a stock host can't see server-only events, and a feature that needs one says so
in `p2sr_status` instead of timing wrong. Events start unavailable until the engine bridge sets
them.

## `engine/game_state.h`

`game_state_t`, the read-only snapshot the engine bridge fills once per tick: map (fixed
buffer), tick, seconds per tick, loading, paused, challenge mode, demo recording and playback,
whether the server is in this process, coop role (`none`, `host`, `guest`), splitscreen, the
local player and the partner. Each `player_state_t` has position, velocity, angles, held
buttons (`button_*` bits, the public SDK's `IN_*` values), analog movement, grounded, ducked,
`m_known`, false when the client can't see that player (e.g. a stock host never sends the
partner's position), and `m_buttons_seen`, every button held in any user command since the last
snapshot (so a one-command press such as a scroll-wheel jump isn't lost; appended in #145). It is trivially copyable and standard layout (both `static_assert`ed). Read
it through `Client::game_state( )` or the `frame` event.

## `engine/game_profile.h`

`game::detect( modules )` tells the running game from its loaded client module, and `game::active( )` says
whether that was Portal 2. Until it was, nothing of the game is looked up. Only Portal 2 ships (decisions log,
2026-11-27).

The header holds no signatures (#1795): they are declared with the game's classes in `source_sdk/`
and aren't frozen. One that a system doesn't have makes whatever needs it stay off and say why.
Every signature has a `docs/re/` note.

## `core/config.h`

Typed settings that carry their own description, so the settings screen (#15) and mods list
them without hand-written rows.

- `setting_info_t`: name, owner (`"client"` or a mod id), section, label, one-sentence
  description, `setting_type_t` (`toggle`, `integer`, `decimal`, `text`, `key`, `choice`),
  default, minimum, maximum, default text, and a choice setting's list.
- `setting_info_t::m_store` (appended, `setting_store_t::settings` by default): `settings` for a
  player's choice, `state` for what the client remembers. It picks the file the value goes to,
  and the Settings list shows only `settings` values.
- `Config`: `load( folder )` (reads `settings.ini` and `state.ini`, or once an older `config.ini`,
  which the first save converts and moves to `backups/`; a bad line is skipped and the rest
  load; a value that doesn't fit its setting is written back until the setting changes; a
  missing or unusable file keeps the defaults; values for settings not added yet are
  applied when they are), `save( )` (writes only the values that differ from their defaults, only
  when something changed, on a worker; the Client's alone to call, never a feature's), `add( info )`,
  `find( name )`, `count( )`, `info( id )`, typed getters `toggle` / `integer` / `decimal` /
  `key` / `text`, typed setters that reject a wrong type or an out-of-range value instead of
  clamping, `reset( id )`, and `add_listener` / `remove_listener` (function pointer plus
  context, called after a value changes).
- A stand-in value (#620): `set_override( id, value )` makes a toggle, integer or decimal setting
  read as another value until `clear_override( id )`, without changing the saved one, which
  `saved( id )` reads and the setters, `reset` and `save` keep working on. `overridden( id )` says
  whether there is one. Listeners are called when the value read changes.
- Values by place: `variant_count( id )`, `variant( id, index, setting_variant_t& )` and
  `set_variants( id, list, count )` keep a setting's values for places (opaque words to `Config`,
  interpreted by `features/settings/row_places`), written beside the setting as
  `name @ place = value` lines.
- Skipped lines (appended in #1352, read-only, under the approved settings file contract change
  #1318): `skipped_count( )` and `skipped( index )` give one text per line the
  last `load` skipped (file, line, why, and the `.bad-` copy kept), for the log and `p2sr_status`.
- File order: `set_file_order( fn, context )` lets `features/settings` give each setting its page,
  section and rank in `settings.ini`, so `data/` never learns the Settings pages.

Every setting has one value, the same in every game mode; there are no setting profiles (#337).
What differs by mode is the HUD, through per-mode HUD layouts (#336). A config file written
with profiles still loads: its challenge mode values are kept and the next save drops the
sections.

Each feature adds its settings while it installs. The model, the file format and the save
worker are implemented in `data/config.cpp` and `data/config_file.cpp` (task 1.4, #9).

## `data/store.h`

The run history, with the database hidden. Writes are queued to the store's worker; reads come
from an in-memory cache the worker keeps current, so the game thread never waits on disk.
Records are fixed-size plain structs (`attempt_t`, `split_t`, `demo_t`, `pb_t`), so handing one
to the worker never allocates; only the list of an attempt's splits does, until the queue has
room for as many. Times are game ticks; timestamps are UTC unix seconds; `no_time` (-1) means
none.

- Lifecycle: `open( folder )`, `close( )`, `opened( )`, `revision( )` (bumped when cached results
  change, so a screen rebuilds only then).
- Writes: `begin_session( )`, `record_attempt( attempt, splits, count )`, `record_demo( )`,
  `forget_demo( )`.
- Reads for the mockups: `chamber( map, category )` gives PB, attempts, finished, last attempt,
  session attempts and session best (CM browser table and detail, main menu, HUD, timer);
  `history( ... )` the last finished times for the attempt bars; `pb_splits( )` and
  `gold_splits( )` for the HUD; `session( )` and `recent_pbs( )` for the main menu; `demos( )`
  for the demo index. WR and board rank come from the leaderboard cache.
- The player's board PBs (#182): `set_board_pbs( category, pbs, count )` replaces a category's
  `board_pb_t` records (map, time, when set); count 0 clears them. `features/boards` pushes the
  player's `/profile/scores` times into `"cm"`. They live in memory only and a closed store
  ignores them. `chamber( )` then gives the local PB (`m_local_pb_ticks`, the best finished
  run-mode attempt), the board PB (`m_board_pb_ticks`) and, in `m_pb_ticks`, the better of the
  two; it is true for a chamber with only a board time. A change bumps `revision( )`.
  `pb_splits( )` stays local-only: an imported board PB has no attempt behind it.
- The player's own data imported from the boards (#523, appended):
  `import_board( category, pbs, history, golds )`, each list a `rows_t` (first row and count), writes the
  player's board PBs (`board_pb_t`), their PB history (`pb_t`, with the appended `m_board` set) and
  the best segments of their board runs (`board_gold_t`: map and `split_t`) to disk, marked as from
  the boards (schema 3: a `source` column on `pb_history` and `golds`, and a `board_pbs` table). It
  replaces an earlier import's rows, so importing again never doubles one; a local gold as good or
  better stays, and a later local run that beats an imported time wins as usual. The imported PB
  counts in `chamber( )`'s `m_board_pb_ticks` like `set_board_pbs`' times; `pb_history( )` and
  `recent_pbs( )` return the imported rows with `m_board` set, newest first by when they were set;
  `gold_splits( )` includes the imported golds.
- Where reset attempts ended (#618, appended): `reset_segments( map, category, counts, capacity )`
  fills `counts[ n ]` with the reset attempts that reached n splits (run and practice, so they add
  up to `m_attempts - m_finished`); attempts that reached `capacity - 1` or more count in the last.
  It returns the furthest segment with a reset plus one (capped at `capacity`), 0 without a reset.
  From the cache, at most `max_store_splits + 1` entries; no schema change.
- Splits imported from another timer (#1244, appended): `import_splits( import, pb_splits,
  golds, history )`, each list a `rows_t`, writes one category's imported run data:
  a `splits_import_t` (source such as `"livesplit"`, map, category, PB ticks, attempt and finished
  counts), its PB splits, best segments and PB history, in their own tables (schema 4:
  `split_imports` and `split_import_rows`). Importing the same source and category again replaces
  the earlier import; `remove_splits_import( source, category )` removes one (a null category:
  every import of that source) and leaves the player's own rows untouched. Reads merge it:
  `chamber( )` adds its attempt counts and takes the faster of its PB and the others in
  `m_pb_ticks` (`m_local_pb_ticks` stays the player's own); `pb_splits( )` gives its splits only
  while its PB is faster than the local one; `gold_splits( )` keeps the faster gold per split;
  `pb_history( )` and `recent_pbs( )` include its rows (`m_board` false). Removing an import also
  removes the attempts `import_attempts` brought for it.
- Attempts imported from another timer (#1255, appended): `import_attempts( source, attempts,
  attempt_count, splits, split_count )` writes `imported_attempt_t` records (an `attempt_t`, a
  session number within the import, and where its reached splits sit in `splits`) as attempts
  marked with their source, in sessions of their own (schema 5: a `source` column on `attempts` and
  `sessions`). They replace the source's earlier attempts for each map and category they name, and
  `import_splits` for a category drops its old ones too. An attempt starting within
  `import_overlap_seconds` of one the player recorded for the same chamber is left out, so an
  attempt is never counted twice. They count everywhere the player's own attempts do (`chamber( )`'s
  counts, `history( )`, `reset_segments( )`), but never set a PB, a gold or the current session's
  numbers. `history( )` keeps the newest by start time. Any thread may call it.
- Deleting one of the player's own runs (#1950, appended): `runs( map, category, runs, capacity )`
  gives the finished run-mode attempts played here as `run_t` records (id, ticks, start, whether it
  is the local PB), fastest first, at most `max_store_history`. `forget_run( id )` deletes one with
  its splits, queued like every write and in one transaction. The chamber's PB, its local
  `pb_history` rows and the golds that the run had set are worked out again from the attempts that
  are left, resets included, by the code that writes a new attempt's. Imported rows, other golds,
  other categories and the demo files stay. An id that is gone, or of a reset, a practice or an
  imported attempt, does nothing. An id is good until the next change of `revision( )`; a run that got
  the id of a deleted one since is not deleted in its place. No schema change.
- Leaderboard cache: `cache_response( )` and `cached_response( )`, the latter for the network
  worker only.
- Each mod's key/value namespace: `mod_set( )`, `mod_get( )`.

Implemented by task 1.4 (#9) over SQLite in `<user data>/history.db`. `Client::startup( )`
creates the user data folder; if the store can't open, `p2sr_status` lists "run history
unavailable", and a damaged file that was moved aside is listed with where it went.

## `ui/ui.h`

The UI layer with RmlUi and the renderer behind it. Every call is on the game thread; bound
values are read once per frame and only the ones marked dirty are pushed.

- `available( )`: the backend is drawing; otherwise every call is a safe no-op.
- Screens: `add_screen( id, document )`, `open( id )`, `close( id )`, `close_all( )`,
  `showing( id )`. An open screen takes mouse and keyboard until it closes.
- Removing screens (#767, appended): `remove_screen( id )` closes the screen if open, unloads its
  document and forgets the id, so opening it again does nothing until it is added again. Adding
  an id that is already there replaces that screen the same way (one entry per id). The mod
  loader removes a mod's screens when it unloads.
- Data models: `create_model( name )`, `destroy_model( )`, `bind_toggle` / `bind_integer` /
  `bind_decimal` / `bind_text` (pointers into the producer's own storage), `bind_list( name,
  fields, rows, row_size, row_count )` for tables such as the chamber list and the attempt bars
  (rows are plain structs described by `ui_field_t` offsets), `bind_event( name, fn, context )`,
  `dirty( model, name )`, `dirty_all( model )`.
- `toast( text, kind )`.
- HUD layer: `add_hud_element( id, document )`, `remove_hud_element( )`,
  `set_hud_element_visible( )`, `set_hud_element_position( id, x, y )` (fractions of the
  screen), `set_hud_visible( )`, `hud_visible( )`. The HUD system (#14) owns the element
  registry and saved positions on top of these.
- HUD layout editor (#189, appended): `set_hud_element_anchor( id, x, y )` picks the point of
  the element (fractions of its own size) that `set_hud_element_position` places, top-left by
  default; the UI keeps that point in place when the content or the screen changes size.
  `hud_element_size( id, width, height, screen_width, screen_height )` gives the content's and
  the screen's size in pixels, measured on frames drawn while a screen is open.
- HUD element style (#512, appended): `set_hud_element_style( id, scale, opacity, panel )` gives
  any element, whoever owns its document, the HUD editor's common options (#500): a scale (0.25
  to 4, 1 the document's own size) about its anchor point, which stays put; an opacity (0 to 1)
  multiplied into its show and hide fade; and `panel` false puts `.hud-bare` on its body, which
  strips the background and border of its `.hud-panel` and `.tag.hud` and gives the text a
  shadow. Changes tween in 0.12 s; an unchanged style costs nothing per frame (an opacity below
  1 keeps the element drawn through its fade layer). `hud_element_size` reports the scaled size.
  False for an id this `Ui` didn't add or a value out of range. `HudRegistry` applies it to every
  element; the mod API doesn't change.
- Theming (#126): `add_stylesheet( id, path )` applies an RCSS file after the client's theme
  to every document, screens, HUD elements and toasts, current and future; adding an id again
  replaces it and `remove_stylesheet( id )` restores the documents. `add_font( path )` loads a
  TrueType face every document can use by family name; it stays until the game closes.
- Paths: relative to the UI folder, or absolute. `/p2sr/theme/<file>` names the client's theme
  folder from any document, so a mod's documents can link the templates and stylesheets.

`available( )` is true once the render hook has attached the backend to the game's device (or
in `ui_sandbox`); until then, and when the renderer isn't found, every call is a safe no-op.

## `os/os.h`

Everything platform-specific the rest of the client needs, in namespace `p2sr::os`. It is the
only place a platform header is included; the build picks `os_windows.cpp` or `os_linux.cpp`.
Strings are UTF-8 and paths use `/` on both OSes; the Windows side converts to UTF-16 and `\`
at the API boundary. Functions that can fail return `false`, `0` or null and never throw.

- Pages: `protection_t` (`none`, `read`, `read_write`, `execute`, `read_execute`,
  `read_write_execute`; copy-on-write reports as writable, guard and unmapped pages as `none`)
  with `readable( )`, `writable( )`, `executable( )`; `region_t` (base, size, protection);
  `query( address, region )` (VirtualQuery, or `/proc/self/maps` on Linux: it reads a file, so
  never per frame; an unmapped address yields the unmapped run around it);
  `protect( address, size, protection, old )` (whole pages; fails without a change when the
  pages differ, so `old` always restores them); `flush_instruction_cache( )`, `page_size( )`,
  `allocate_pages( )` and `free_pages( )`.
- Modules, never loading or unloading one and never changing its reference count:
  `module_info_t` (base, size, path) and `for_each_module( fn, context )`;
  `find_module( name )` by file name or full path; `module_containing( address )`;
  `module_path( base )`; `module_export( base, name )`, a symbol of that module itself and
  never one of its dependencies. The base is where the headers are mapped: the `HMODULE` of a
  PE image, the first `PT_LOAD` segment of an ELF object; the size spans the whole image.
- Libraries the client owns: `load_library( path )`, `free_library( )`, `library_symbol( )`.
- `executable_path( )`, `current_thread_id( )` (never 0), `debug_print( text )` (the debugger
  on Windows, stderr on Linux).

Parsing a mapped image (PE or ELF headers, sections, pattern scans) is portable code in
`util/memory/image.h` and `util/memory/pattern.h`, not part of this contract.

## `os/http.h`

Added by task 2.10 (#24) next to `os/os.h`, which stays unchanged. In namespace `p2sr::os`:

- `http_available( )`: WinHTTP on Windows (always there); on Linux, libcurl loaded once at
  runtime with `dlopen` (`libcurl.so.4` from the Steam Runtime, else `libcurl-gnutls.so.4`).
  Nothing is linked or vendored, so no TLS library ships with the client.
- `http_get( http_request_t )` performs one GET and **blocks**: it is for worker threads, never
  the game thread. The body streams to a sink callback in chunks; an optional progress callback
  and an `std::atomic_bool` cancel flag can stop it. It sends `User-Agent` and the conditional
  headers it is given (`If-None-Match`, `If-Modified-Since`), accepts gzip and deflate and
  decodes them before the sink, follows redirects, and applies one timeout to connecting and to
  any stall while receiving.
- `http_response_t` carries `http_status_t` (`ok`, `not_modified`, `http_error`,
  `network_error`, `timeout`, `cancelled`, `unavailable`), the status code, the bytes delivered,
  `ETag` and `Last-Modified`, and a short error text. Only a 2xx body reaches the sink.
- `http_post( http_post_t )` (contract #939, approved 2026-12-09) performs one POST the same way. `m_request` gives the
  URL, `User-Agent`, timeout, sink, progress and cancel; its conditional headers aren't sent. `m_content_type` is the
  `Content-Type` header, `m_body` and `m_body_size` the body, borrowed for the call. It never follows a redirect (#2189):
  a 3xx is an `http_error` with its code, so a secret in the body reaches no other address.
- `http_status_name( )` for logs.

Asynchronous use (a queue, a worker, caching) is portable code in the feature that needs it; see
`leaderboard/leaderboard.h`.

## `os/abi.h`

The calling conventions of 32-bit x86 on each OS and a few compiler words, the one place macros are allowed
besides build defines. They have MSVC's names. On Windows the game is built with MSVC, so `__thiscall`,
`__stdcall` and `__fastcall` are the compiler's own words. On Linux it is built with GCC, where every function is
cdecl and a member function takes `this` as its first stack argument, so the build defines all three as nothing
(`p2sr_configure_target` in `CMakeLists.txt`). A target that isn't built that way doesn't compile.

- `__thiscall`: an engine member function called through a pointer
  (`using fn_t = int( __thiscall* )( void* self, int )`).
- `__stdcall`: COM (D3D9) and Win32; nothing on Linux, where DXVK-native's COM is cdecl.
- Free functions, varargs and console callbacks are cdecl, the default on both, so they need no word.
- `__fastcall` and `__edx`: a static callback that replaces a member function,
  written `static int __fastcall Paint( void* self, __edx, int mode );`. On MSVC `__edx` is an unused `void*`, on Linux
  a type that takes no room among the arguments. Chain to the original through a `__thiscall` pointer. Only the game
  may call such a function: GCC may inline a call of ours, and as that call has no `__edx`, every argument after `self`
  then lands one parameter too early. A test that calls one itself hides it from the compiler (`hidden_table` in
  `tests/fake_object.h`).
- `__noinline`: a function the compiler must not inline.
- `__register_thunk( name, dispatch )` and `os::registers_t`: a naked thunk, written once per
  compiler (MSVC `__asm`, GCC/Clang AT&T), for a patched call site with no usable calling
  convention. It saves every general register, aligns the stack for GCC-built code, calls
  `extern "C" void dispatch( os::registers_t* )`, restores the registers (including
  any the dispatch changed) and returns. Use it at namespace scope; the dispatch name must be
  unique in the program.

Any other compiler, or a non-x86 target, is a build error.

## `sdk/p2sr_mod.h`

The public mod API: append-only within a major version (plan section 4, docs/modding.md). Each
append is approved by the maintainer for its issue:
- 1.1 (#169): the client's timers (`TIMER_*` events, `timer_ticks`, `set_status`).
- 1.2 (#1018, approved for that issue): demo data in the speedrun moderators' Plugin Demo Data
  format. `register_demo_data( mod, name, version )` claims a PLUGIN_DATA name (1 to 16
  printable ASCII, not `SAR` or `P2SR`, one per library, unique), `write_demo_data( mod, data,
  size )` writes one message (at most `P2SR_DEMO_DATA_MAX` bytes; refused when not recording or
  when Run mode keeps the mod off), `set_demo_data_callback( mod, callback, context )` is called
  at each demo file's start, where a mod writes its state, and `demo_recording( mod )`. The
  client signs every demo; mods never write the signature or another name's data.

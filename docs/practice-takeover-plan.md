# Instant restarts, takeover and the route line: plan

Plan of 2026-12-23. Built: all of it but cubes in single player (issues 1 and 3 to 8; what differs from the plan is
under "As built"). The rest comes from reading our code and docs, no game was run. What isn't proven is marked **guess** or **to check**. p2-practice (by
PortalRex) has all three features. It has no licence, so it is a reference for behaviour only: its code and text are
never copied, and its author can be asked.

## Goal

A runner practises one chamber without waiting:
1. **Instant restarts:** the restart key puts the level back to its start in an instant.
2. **Takeover:** the WR plays up to a point, counts down, and hands them the player with the run's position, aim, speed
   and portals. A retry goes back there.
3. **The route line:** a line in the world shows where that run goes next.

**One run for everything.** The route line uses the run the splits compare against (`timer_compare`: PB, WR or a run
picked on the board), as the ghost does. A takeover always plays the WR, and while it is on the splits, the ghost and
the route line use the WR too (`Timer::compare_with_record`); the player's own choice stays saved and is back when it
ends.

**Rules.** Instant restarts and takeover move the player, so they are practice only, like `savestates` and
`recorded_partner` (`docs/verification.md`, "Practice"). An attempt with either never counts: `Timer::counts`
(`src/features/run/timer.h`) is false in Practice, and `LeaderboardGuard` (`src/frontend/`) then stops the game's own
upload. No new guard is needed. The route line is practice only too (Decided, 1).

## What exists and is reused

| Piece | Where | For |
|---|---|---|
| Instant savestates: save and load between two frames | `EngineBridge::request_savestate`, `src/engine/bridge/savestate_service.cpp`, `src/engine/savestates/` | 1, 2 |
| The attempt and split triggers kept with a savestate | `Practice::keep_with_savestate`, `bring_back` (`src/features/practice/practice.cpp`) | 2 |
| The one place the restart key and auto-restart go through | `Restart::restart_chamber` (`src/features/run/restart.cpp`) | 1 |
| A player driven from a demo, and given back | `Replay::start`, `follow`, `view`, `release`, its clock kept with a savestate: `save_clock`, `load_clock` (`src/features/recorded_partner/replay.h`) | 2 |
| A run's path, for PB, WR and board run alike | `Ghost`'s samples (`src/features/run/ghost.h`) | 3 |
| Where on a run's path a player is | `timer::match_path` (`src/features/run/comparison.h`) | 3 |
| Soft ribbons in the world, dimmed behind walls | `WorldDraw::add_ribbon` (`src/engine/world/world_draw.h`) | 3 |
| Portals and doors in a demo; splits on a recorded path | `src/features/demo_files/demo_gates.h`; `triggers::replay_splits` (`src/features/triggers/triggers.h`) | 2 |

`TestDrive` (`test_drive.h`, test mode only) already drives a person's player with a `Replay`, in single player too:
`tests/game/test_drive_sp.cfg` finished Triple Laser in 570 ticks, the board says 571 (`docs/re/demo_playback.md`).

## 1. Instant restarts

### What the player sees

- In a game started with instant savestates, in Practice, the **Restart** key (`p2sr_restart`) and auto-restart put the
  level back at once, without a loading screen, from the first restart on. Nothing has to be saved first: every load of
  a level keeps its start.
- **Session settings > Savestates & bookmarks > Instant restart**, on by default. The row is there because the state
  costs memory. Without instant savestates it says what they need, as the savestate controls do.
- **A real restart** stays available: **Restart** in the pause menu loads the level again (its note says so), and
  Controls > Practice gets a **Reload level** bind (`p2sr_restart full`).
- **It isn't jarring.** The player lands a few seconds before the moment they can go: the drop in coop, the opening of
  the arrival elevator's door in single player. The rest of the wait is skipped. **Lead-in**, a row under it, sets the
  time: 1 to 6 s or **Whole start**, 3 s by default, which leaves time to place oneself for an elevator door prewalk.
  The picture and the sound fade in shortly.
- The state isn't one of the nine slots, so no key or row can overwrite or load it.

Today a challenge mode restart takes 0.6 to 0.7 s with the client's faster loads (`docs/performance.md`). A savestate
load takes 10 to 24 ms, or 29 to 46 ms when another savestate was the last one saved or loaded
(`docs/re/savestates.md`), after 4 frames of waiting for the engine's threads (`drain_frames`).

### When the state is made

**On every load of a level in Practice, as the player arrives** (#1954; at first it was the first restart, a real one).
1. **The arrival:** nobody hears the level start until the state of its untouched start is made, behind the loading
   screen. A restart loads it at once, also before anyone knows when the player can go.
2. **While the level is first played, the client notes when the player could go**, as a server tick from the level's
   start: the drop in coop, the elevator door in single player.
3. **The next restart makes the landing**, a lead-in before that moment. It loads the arrival, shows its picture, and
   the game runs on under it, fast and silent, exactly to the landing's tick. There a second state is made and the
   player gets their controls. A restart that has to load the level does the same behind the loading screen.
4. **Every later restart loads the landing.** Keys held at that moment count at once (#1402), so a prewalk can be held
   from the first frame. Another lead-in makes another landing from the arrival.

**The demo:** `Demos` starts recording at `level_start` (`src/features/demos/demos.cpp`). A state must not hold a
half-written file, so the recording starts only after the state is made or loaded: each attempt gets a demo of its own.

**To check first (issue 2):** which entity or output gives the door and the drop on every map (coop's drop is known:
`docs/re/coop_spawn.md`), and that the maps' starts, with their doors, dialogue and droppers, are the same after the
wait
at 10 times the speed. If not on some map, the wait there runs at normal speed that one time.

### What a restart does

`Restart::restart_chamber` asks a new source first ("is there a level-start state here?") and runs the console command
when there is none. The bridge then does around the load what `LevelShutdown` and a reload do:

| Step | How | Who needs it |
|---|---|---|
| The attempt ends as a reset | `m_cm_timer.level_end`, then `level_end` | timer, attempts, demos (filed as a reset), ghost, coop link, HUD |
| The state loads | `savestates::restore` | sounds stop, held keys stay held (#1402), as with any savestate |
| Trackers start over | `m_cm_timer` and `m_level` as saved | the timer starts from the game's own count |
| `restart`, then `level_start` | the order of a real restart, sent by hand: the state was made after them | ghost, triggers, viewsnaps (mouse put back, armed again), fixes |
| `cm_timer_start` | from the next server tick, as always | timer, ghost, recorded partner, auto-restart |

- `src/core/events.h` already names "our instant restart" as a source of `restart`, so no contract changes.
- **`map_loaded` is not sent:** no map was loaded, and its listeners read files. Those that clear at `level_end` what
  only `map_loaded` fills would stay empty: `Crosshair` (`m_in_map`), `RemoteView` (`m_coop_map`) and maybe others.
  Issue 3 goes through all of them.
- **Random and scripted things** come back with the state, so each instant restart probably plays them the same way
  (**guess**: a seed taken from the wall clock wouldn't). A run gets no such thing: hence Reload level.

### When there is no state, or it goes

| Case | What happens |
|---|---|
| Instant savestates off, Run mode, the row off, a coop guest | restarts exactly as today |
| Not enough memory | `prepare` (`snapshots.cpp`) refuses when less than the state plus 1 GB is free. One notice says so; restarts are real ones |
| Practice switched on in the middle of a level | the first restart is a real one, and keeps the start |
| Another map, a changed video mode | the states are dropped (as every savestate); the next load of a level makes new ones |
| The level loads again (a death, Reload level) | the states are dropped, and that load keeps its start |
| The level goes while its start is made | nothing is kept |
| Another lead-in is chosen | the next restart makes its landing from the arrival |
| Another partner's run | the same, unless the run may have begun before the arrival: then the level loads |
| A save is loaded, or the player walks in from the level before, outside challenge mode | no start is kept; the first restart is a real one and keeps it |
| The load fails | the console command runs in the same frame, so the key always restarts |

**Settings go back with a savestate.** Console variables and key binds are game memory; what is kept is only held keys
and the frame clock (`kept_memory.h`). I found nothing that keeps settings (**to check**). Every restart would undo a
new sensitivity. So a change on a settings screen, a modpack change or another robot marks the state as old: the next
restart is a real one and makes a new state.

**Memory.** Each savestate takes 325 to 375 MB on Windows and 490 to 630 MB on Linux in WSL (`docs/re/savestates.md`).
So on Windows: about 350 MB for the arrival, 700 MB with a landing, 1 GB with one slot of the player's as well. After the
player used a slot of theirs, the next restart takes the 29 to 46 ms.

### As built

- **Wait after a restart** is a number, 0 to 15 s, 3 by default. More than the level has gives its whole start, so
  there is no choice of its own for that. Coop has none: the start is kept on the tick both robots drop,
  1.2 s into the run's timer, so nobody waits in the tube.
- **The moment to go** comes from the entity inputs in `docs/re/savestates.md`, "When the player can go"
  (`src/features/run/start_moment.cpp`), and from the player walking off. Before it was seen once, a restart goes to the
  arrival.
  A teleport or noclip while a start is watched tells nothing. The moment and the landing both count from the server
  tick the player came in at.
- **Everyone hears one start.** While the start is made, the bridge holds the level back (`StartHold`): the game counts as
  loading, and `restart`, `level_start`, `player_spawn` and `cm_timer_start` come once it is kept, as after each load.
- **A start is kept on its exact tick, also with slow frames.** It is asked for before the level's first frame. Up to its
  tick each frame runs the ticks it is told to, however long it takes (`host_framerate`, `Rush::step`), and there the game
  stands still while the engine's threads go idle (`drain_frames`).
- **The game's picture is held on screen** while a landing is made without a loading screen, and fades into the game's
  own at the end (`Ui::hold_picture`). A landing up to 4 ticks after the arrival isn't made: the restart starts at the
  arrival, as on most elevator maps with 3 s.
- **An instant restart tells `restart` too when the level had just loaded** (`LevelTracker::restarted`). The folder demos
  may be written to goes with the state, as the game's search paths do.
- **A changed setting doesn't make the state old:** the player's options and binds are put back after every load
  (`put_options_back`), after an instant restart `sv_cheats` and `host_timescale` too, as a real one keeps them. Another
  wait or modpack does.
- **Every load of a level drops the state,** also one of the same map, and its memory is free at once, as when the row
  goes off or Run mode comes on. It could be kept: a savestate works after its level ended (`docs/re/savestates.md`,
  "The paint blobs' threads").
- **Measured** (`tests/game/instant_restart.ps1`, Release, Windows): from the key to playing 38 to 73 ms, instead of
  345 to 812 with a load. The restart that makes a landing 2 s into the start takes 0.15 to 0.23 s, or 1.0 s at 28
  frames a second. The arrival and the landing are on the same tick at 30, 60 and 300 frames a second, and a held key
  counts from the first server tick.
- **What it costs a load** (measured with #1954): the save itself 49 to 65 ms and 347 to 365 MB on `sp_a1_intro3`, 58 to
  63 ms and 408 MB on `sp_a4_finale1`, 54 to 57 ms and 372 MB on `mp_coop_doors`; a landing takes as much once more. A
  whole reload isn't longer for it: 377 to 422 ms with it, 474 to 538 where the save is refused, one of each.
- **Solo Co-op:** the moment to go is the drop, with a recorded partner and without one. A start is kept for the run
  start it was seen with (`EngineBridge::run_start`): with another partner's run, or none, a restart goes to the arrival,
  and when to go is seen anew. The landing also waits for the run to begin and the robots to drop, which isn't on the same tick each time.
- **The partner starts its run anew** at each landing, 72 ticks into it, as it can't do anything before the drop: it needs
  no clock of its own for the hidden slot, so those stay nine.
- **Measured in Solo Co-op** (the same test, `-Partner`): from the key to the landing 41 to 46 ms, 106 to 154 the time
  it is made, instead of 461 to 536 with a load; the partner starts its run on the run's own tick each time.
- **Two hidden slots** after the nine: the arrival's, and one that the landing shares with a takeover's lead-in. A
  takeover keeps no level start.

**New code:** two hidden slots after the nine (`slot_limit` in `savestates.h` to 11; `slot_mask_t` has 32 bits).
`RecordedPartner`'s nine clocks (`m_saved`) grow too. The player's commands still take 1 to 9.

## 2. Takeover

### What the player sees

- **The Practice screen** (challenge mode): **Take over** beside From the beginning, with **Take over at**, the run's
  timeline and **Lead-in** (0 to 5 s, 1 by default). While it is on, both numbers are in **Session settings > Savestates
  and restarts** too, in the place of Wait after a restart.
- **The timeline** (`src/ui/elements/timeline_element.h`) shows the run's speed from start to end: what is skipped, what
  the player watches (the lead-in) and what they play. Any tick of it can be the point: by dragging, by - and + (a tenth
  of a second), typed, or by `,` and `.` (one tick). What happens in the run is marked, and Page Up and Page Down go from
  one to the next. Next to it stand how long ago the last of those was, and the runner's speed.
- **The point** belongs to the map it was picked on; a run without one starts in its middle. The latest is half a second
  before the end. At 0 the whole run plays, and the key picks the moment.
- **Controls > Practice > Take over:** starts at the chosen point; pressed while the run is still playing, it takes that
  very moment as the point, which the timeline then shows; after the handover it is the retry.
- **On screen:** the run plays in the player's own view. A HUD line in our style shows the point's name and counts down;
  at 0 the player has control. No sound in the first version.
- **After it** the HUD's timer, splits and delta go on against the run. The gap is 0 at the handover, so the delta is
  what the player won or lost from that point. From the second try on, the line shows the try and the best gap at the
  finish for that point; it goes with the handover, so nothing stands under the crosshair while the player plays.
- While a takeover is on, **Restart** retries from the point, and auto-restart waits: the attempt's time is the run's.
  It ends with the button, a map change, leaving Practice, a demo of the chamber, the chamber out of challenge mode, or
  when the player dies while the run plays.
- While the run plays, the practice tools (savestates, bookmarks, noclip, timescale) say to wait.
- With the HUD off there is no cover, so the run plays up to the point at its own speed.
- A WR without a demo says so on the Practice screen.

### How it works

1. **The level starts again** by feature 1, or by a real restart without instant savestates.
2. **The run plays the player:** a `Replay` in Exact drives them from the run's start, as `TestDrive` does. It shoots
   the run's portals itself, and places one that landed elsewhere. Because the run is really played, the game's own
   timer, our splits, doors and buttons are right by themselves: nothing has to be set to a time.
3. **Up to the lead-in it goes fast** (10 ticks a frame, uncapped), with the picture covered by a page of its own
   (`src/ui/screens/hud/takeover_cover.rml`).
4. **At the lead-in** normal speed returns. With instant savestates the state is saved now, in the second hidden slot,
   with the timer, the triggers and the replay's clock.
5. **At the point** `Replay::release` gives the controls back, at the start of a frame: single player runs two ticks a
   frame (`docs/re/demo_playback.md`), so half a frame would mix both. A point right after a portal trip moves to just
   before it.
6. **A retry** loads that state (tens of ms) and plays only the lead-in. Without savestates it is steps 1 to 5 again:
   0.7 s plus a tenth of the time up to the point.

**The lead-in's state, as built** (`src/features/takeover/takeover_retry.cpp`): the run slows down half a second before
the lead-in, still behind the cover, and the state is made in the last frame before it: a retry plays the lead-in as
chosen, and with 0 the player has the controls at once. The Take over key and Restart both go back to it. It is for one
point and one lead-in; another one loads the chamber and makes its own. It goes when the level ends or loads again (a
death too), when the takeover ends and with Practice. Without memory a notice says so once, and retries play the run
again. The state also keeps what the run changed on the player, so they can be hurt again after a retry's handover.
The client's demo of the attempt ends before the state is made, so there is none to watch after the finish. While another
tool or the player's own `record` writes a demo, no state is made. A retry keeps the game's speed as it is.

**Measured** (`tests/game/takeover_retry.ps1`, Release, Windows): 50 of 50 retries on sp_a1_intro5 handed over on one
tick and place, as did 6 on sp_a3_crazy_box, which has paint. The state takes about 60 ms to make and 340 to 370 MB,
and loads in 17 to 24 ms, 4 frames after the key.

### The points

Found once when the demo is read, on its thread: its portals placed, what the player picks up, doors and fizzlers
(`demo_gates`), portal trips and stops of half a second or more (from the path), and the chamber's split triggers with
their own names (`replay_splits`). A split's name wins over a door's, a door's over a portal's. Points within a third of
a second become one, none lies in the last half second, and there are at most 32. Splits, stops and the zones' names go
beyond p2-practice. A demo shows a door only while its player could see it, so some are missed; `demo_gates` was written
for coop demos (issue 4 checks single player ones).

### What is uncertain, and how to find out cheaply

| Risk | Check |
|---|---|
| Exact in single player is proven on one chamber | issue 2: `p2sr_test_drive` over 15 to 20 board demos, hidden, comparing the finish |
| **Cubes in single player:** `demos::read_carried` gives nothing for a single player demo, so a cube flies by our physics | the same runs, half of them cube chambers. If they drift, the cube issue under 8 reads the objects from the demo |
| Replaying at 10 times the speed | the same script with `hurry` on; else 4 times |
| A run with noclip, or on a changed map | the finish check of the first play: more than a few ticks off says "This run can't be replayed here" |

## 3. The route line

**What the player sees:** One soft ribbon near the floor along the run's way, from just behind the player to 8 s ahead,
fading out at its far end. It breaks at portal trips and goes on where the run came out. It has the ghost's colours:
accent for the PB, gold for the WR, mint for a board run (`race_colour`). Walls dim it, as everything we draw in the
world. No crosses, no shot marks, no labels. **Session settings > Tools > Route line**, off by default, with a
bind through the row's menu like any row.

- `Ghost` holds the run's samples for each tick, from the PB's ghost file or the board run's demo. A new
  `route_line.cpp` beside it thins them once after they load: points within 3 units of a straight line go, and a jump is
  a break. The samples must load when either the ghost or the line is on.
- **It follows the player, not the clock:** each tick `match_path` says which point of the run the player is at, and the
  line starts there. A slower player still has the line in front of them. Off the route (160 units) it stays at the last
  point. After a restart, savestate or takeover it looks again.
- **Cost:** `WorldDraw` has 256 shapes for everything in the world, the trigger view included. The line takes at most
  48; a longer way is thinned harder. Nothing is allocated after the load, and nothing is drawn while it is off.
- **Later, if wanted:** colour by speed, which is cheap (`add_ribbon` takes a colour at each end). Not by gap: the HUD's
  delta says that better. The line needs challenge mode, as the ghost does.

## Reverse engineering

None for the first versions, unless issue 2 finds a map whose door or drop no entity output tells. Only if cubes drift:
which field of a single player demo says what the player holds. Fields are read by name from the demo's own tables, so
that needs no signature.

## Where it works

- **Single player:** all three, on both OSes from the same code. On Linux savestate loads take 0.24 to 0.4 s in
  WSL; no real computer was measured.
- **Solo Co-op:** all three, the route line and the takeover for the robot the player controls.
- **Online coop:** the route line for host and guest. Instant restart for a host only after #1626; no takeover.

**With the recorded partner** the run starts at the run's own server tick, and the wait goes by at 10 times the speed
(`RunStartHold`). There the state is made a lead-in before the wait is over, as in single player.

**Takeover in Solo Co-op, as built** (`src/features/takeover/`, `tests/game/takeover_coop.ps1`):
- **With a recorded partner** the partner plays the other half of the WR: two runs don't fit together. The partner is
  Exact while the run plays (`Replay::keep_in_step`). At the handover what the
  runner had done by then counts as done, and it goes on by the player's Partner timing.
- **Without one** both robots play the WR, each its own demo, and both are the player's at the handover: they
  start with the robot they controlled and may switch. A WR without both demos is refused.
- **Switch robot** is refused while the run plays, so no savestate of a lead-in has the wrong robot at the controls.
- The partner's clock is kept with the lead-in's state, beside the player's nine slots.
- Measured on `mp_coop_doors` and `mp_coop_fling_3`, as either robot: 10 retries and a full restart hand over on the
  run's tick (a frame of two ticks can make it one early), 3 units off at most, and the partner is on the same tick.

**Set up in the Practice screen, as built** (`src/features/practice/takeover_card.*`, `tests/game/takeover_menu.ps1`):
- The Practice screen's Takeover block picks the start, the point and the lead-in, in the settings the rest
  uses. `Takeover::look_ahead` reads the picked chamber's run while no level is there, in Run mode too, or over a paused
  map, beside the run of a takeover in play; `start_ahead` makes the level's first start a takeover. Start does
  nothing, and says why, while that run can't be played.
- The run is the WR, for a loaded map or not. While the block has a takeover picked, a recorded partner's part of the
  card shows and reads the WR too (`RunPart::run_to_play`).

## Issues

In this order, each merged alone. 1, 2 and 4 share no folder and can run side by side; 3 comes after 1 and 2, and the
rest
one by one. All are `os:both` unless said, and each updates the wiki page of what it adds and `docs/map.md`.

**1. The route line.** Size M, no RE. Section 3 without colour by speed.
- Scope: `src/features/run/` (`route_line.*`, `ghost.*`), `src/engine/world/world_draw.h` (a layer), a row appended to
  `core/feature_table.h` (allowed, `docs/contracts.md`), `session_rows.h`, `core/client/run_part.cpp`, `tests/`.
- Accepted when: it shows for PB, WR and board run with the ghost off; breaks at portals; never takes more than 48
  shapes; costs one branch a frame when off; fades in and out.
- Checked by: unit tests (thinning, breaks, following a slow, lost and restarted player), one hidden game run.

**2. Checks for the level-start state and single player replays.** Size S, `needs-game`, `os:windows`, no RE.
- Scope: `tests/game/`, `docs/re/savestates.md`, `docs/re/demo_playback.md`.
- Accepted when it gives: the moment the player can go, and what tells it, on every challenge mode map; whether the
  wait at 10 times the speed ends in the same state on them; 50 loads of a state made 3 s before that moment on 3
  chambers without a crash; the save's time and size; the ticks off at the finish of 15 to 20 single player demos, at
  both speeds.

**3. Instant restart, single player.** Size M, after 1 and 2, no RE. Section 1.
- Scope: `src/engine/bridge/`, `src/engine/savestates/savestates.h`, `src/features/run/restart.*`,
  `src/features/practice/`, `src/features/recorded_partner/recorded_partner.h`, `core/client/`, the row, the bind, the
  pause menu's note, `tests/`.
- Accepted when: key and auto-restart use it; the player lands the chosen lead-in before the door or the drop, in the
  untouched start place, and held keys count at once; the events come in a real restart's order; each attempt counts
  once and
  has its own demo; each row of "When there is no state" holds; slots 1 to 9 are untouched; nothing is uploaded.
- Checked by: unit tests (the events' order, when a state is old), a hidden run of 20 restarts, one with a forced memory
  failure.

**4. The run's points.** Size S to M, `headless`, no RE. Scope: a new `src/features/takeover/run_points.*`, `tests/`.
- Accepted when: made-up demos give the expected points, names and merges in unit tests, and each board demo in
  `P2SR_TEST_DEMOS` gives 1 to 32.

**5. Instant restart in Solo Co-op.** Size S, after 3, no RE. Scope as 3, and `src/features/recorded_partner/`.
- Accepted when: 20 restarts of a partner chamber keep the partner on its run, without the wait (hidden run, its log).

**6. Takeover, single player.** Size L, after 3 and 4, no RE. Section 2 without its own state.
- Scope: `src/features/takeover/`, its line in `src/features/hud/`, session rows, a bind, `core/client/`, `tests/`.
- Accepted when: at the handover the position is within 1 unit, the aim within 0.1 degrees, speed and both portals the
  run's; timer, splits and delta are right; "Your point" works; a run that can't be replayed says why.
- Checked by: unit tests (the steps with a fake game), `ui_sandbox` (section and HUD line), a hidden run that logs the
  handover against the demo. How it feels needs a person.

**7. Takeover's instant retry.** Size S, after 6, no RE. The state at the lead-in; tries and best gap. Scope as 6.
- Accepted when: 50 retries in a hidden run land on the same tick and place; another point, run or lead-in makes a new
  state; without memory a retry is as in 6.

**8. Takeover in Solo Co-op.** Size M, after 5 and 7, no RE. Scope as 6. Accepted when the handover holds for either
robot with the partner on its run (hidden run). **Cubes in single player** get an issue of their own in
`src/features/demo_files/` (size M, perhaps `needs-re`) if issue 2 shows that they drift.

**Left out**, as nobody asked: a library of runs and setups, handover sounds, marks for portals and shots.

## Decided

The maintainer settled these on 2026-12-23 (`docs/decisions.md`):
1. **The route line is practice only.** The written rules don't settle it, and a line ahead of the player shows more
than
   a ghost does. If runners want it in Run mode, the moderators are asked first.
2. **Restart in the pause menu is a real restart**, so everyone finds one without a bind. The key stays instant.
3. **The restart key retries from the point during a takeover.** The pause menu's Restart goes back to the level's
start.
4. **Instant restarts are on by default** in a game with instant savestates. The memory is only used when it is free.
5. **An instant restart keeps a lead-in**: the player lands shortly before the drop or the elevator door, not in the
   middle of the action, with time to set up a prewalk. How much is a row.

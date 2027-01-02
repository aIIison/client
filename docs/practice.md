# Instant restarts and takeover

Two tools of Practice that stand on the instant savestates ([re/savestates.md](re/savestates.md)).
**An instant restart** puts the level back at once, without a loading screen, a moment before the
player can go. **A takeover** plays a run in the player's own view up to a point, then gives them
the controls.

## Instant restarts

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

### When there is no state, or it goes

| Case | What happens |
|---|---|
| Instant savestates off, Run mode, the row off, a coop guest | a restart loads the level |
| Not enough memory | `prepare` (`snapshots.cpp`) refuses when less than the state plus 1 GB is free. One notice says so; restarts are real ones |
| Practice switched on in the middle of a level | the first restart is a real one, and keeps the start |
| Another map, a changed video mode | the states are dropped (as every savestate); the next load of a level makes new ones |
| The level loads again (a death, Reload level) | the states are dropped, and that load keeps its start |
| The level goes while its start is made | nothing is kept |
| Another lead-in is chosen | the next restart makes its landing from the arrival |
| Another partner's run | the same, unless the run may have begun before the arrival: then the level loads |
| A save is loaded, or the player walks in from the level before, outside challenge mode | no start is kept; the first restart is a real one and keeps it |
| The load fails | the console command runs in the same frame, so the key always restarts |

### What to know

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

## Takeover

### How it works

1. **The level starts again** by an instant restart, or by a real restart without instant savestates.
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

**The lead-in's state** (`src/features/takeover/takeover_retry.cpp`): the run slows down half a second before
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
for coop demos.

### In Solo Co-op

The code is in `src/features/takeover/`, its game test is `tests/game/takeover_coop.ps1`.

- **With a recorded partner** the partner plays the other half of the WR: two runs don't fit together. The partner is
  Exact while the run plays (`Replay::keep_in_step`). At the handover what the
  runner had done by then counts as done, and it goes on by the player's Partner timing.
- **Without one** both robots play the WR, each its own demo, and both are the player's at the handover: they
  start with the robot they controlled and may switch. A WR without both demos is refused.
- **Switch robot** is refused while the run plays, so no savestate of a lead-in has the wrong robot at the controls.
- The partner's clock is kept with the lead-in's state, beside the player's nine slots.
- Measured on `mp_coop_doors` and `mp_coop_fling_3`, as either robot: 10 retries and a full restart hand over on the
  run's tick (a frame of two ticks can make it one early), 3 units off at most, and the partner is on the same tick.

### On the Practice screen

The code is in `src/features/practice/takeover_card.*`, its game test is `tests/game/takeover_menu.ps1`.

- The Practice screen's Takeover block picks the start, the point and the lead-in, in the settings the rest
  uses. `Takeover::look_ahead` reads the picked chamber's run while no level is there, in Run mode too, or over a paused
  map, beside the run of a takeover in play; `start_ahead` makes the level's first start a takeover. Start does
  nothing, and says why, while that run can't be played.
- The run is the WR, for a loaded map or not. While the block has a takeover picked, a recorded partner's part of the
  card shows and reads the WR too (`RunPart::run_to_play`).

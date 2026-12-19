# Recorded partner for a full coop run: plan

Status: proposed 2026-12-19, for the maintainer's review. Nothing here is built, and no issue is
opened until the plan is approved. Once approved, it replaces the waiting and skipping in
[recorded_partner_adaptive.md](recorded_partner_adaptive.md) (#955) and the Wait for me and Skip
ahead to me parts of [recorded_partner.md](recorded_partner.md). The tasks below are issues
RP1 to RP11; delete this file when the last one merges.

## Goal

A runner practises a whole Cooperative: All Main Courses (AMC) run alone. The other robot is a
recorded partner that plays its half of a real run, from the Calibration Course through the hub
and courses 1 to 5. It behaves the way a consistent real partner does: it keeps to its own timing
where the run doesn't depend on the runner, it waits where the game makes both robots meet, and
it never runs through a door that isn't open. The runner can start at any level, retry any
section, and see where they were late against the partner.

Today's partner (`src/features/recorded_partner/`) is built for one challenge mode chamber. It
plays a board run's demo on that chamber's clock, and it waits and skips on heuristics. Both
parts break once the runner plays differently from the recording, and nothing of it covers the
hub, the cutscenes or the level changes of a full run.

## What matters to runners

### How an AMC run goes

- **The route** ([W2], [R1]): `mp_coop_start` (Calibration), then the hub (`mp_coop_lobby_3`),
  then each course from the hub, back to the hub after each one:
  - Course 1: doors, race_2, laser_2, rat_maze, laser_crusher, teambts.
  - Course 2: fling_3, infinifling_train, come_along, fling_1, catapult_1, multifling_1,
    fling_crushers, fan.
  - Course 3: wall_intro, wall_2, catapult_wall_intro, wall_block, catapult_2, turret_walls,
    turret_ball, wall_5.
  - Course 4: tbeam_redirect, tbeam_drill, tbeam_catch_grind_1, tbeam_laser_1, tbeam_polarity,
    tbeam_polarity2, tbeam_polarity3, tbeam_maze, tbeam_end.
  - Course 5: paint_come_along, paint_redirect, paint_bridge, paint_walljumps,
    paint_speed_fling, paint_red_racer, paint_speed_catch, paint_longjump_intro.

  That is 40 levels plus five hub visits, about 45 level loads. Course 6 (Art Therapy) isn't
  part of it; using it or its buttons needs a session reset [W1], [R2].
- **Timing** ([R1], [R3]):
  - The run starts in `mp_coop_start` when the players are sent to the droppers
    (`teleport_start.Enable`).
  - It ends in `mp_coop_paint_longjump_intro` on `vault-movie_outro.PlayMovieForAllPlayers`.
  - Each level is timed from the first `ss_force_primary_fullscreen` to
    `playvideo_end_level_transition`. Coop is timed per level "so network conditions don't affect
    the run" [R3].
  - Loads don't count. The client's fullgame timer already has this category (`coop_amc`) and
    Solo Co-op (`solo`), in `src/features/fullgame/fullgame.h`.
- **Where the robots meet:**
  - A level ends only when both robots are at its exit. Whoever is first waits there.
  - The airlocks between a level's rooms work the same way: their doors are team doors, whose
    proxies the client already sees (`team_door-team_proxy OnProxyRelay1` to `4`,
    [recorded_partner_adaptive.md](recorded_partner_adaptive.md)).
  - The entity class behind this (a both-teams trigger) is from memory, not from a page that
    loaded. RP1 confirms it from the maps themselves.
- **Cutscenes and the hub:**
  - The opening and closing movies play for both players [C1].
  - GLaDOS's lines and the hub's course sequences are scripted on the world's clock, the same
    for both.
  - The Hub 5 cutscene may be skipped with `restart_level` at 73 ticks or later in the hub [W1],
    [W3].
- **Tricks that need the partner:**
  - The only coop tricks the wiki lists are the Hub 5 skip and Faith Plate Abuse, where the
    partner blocks a fling so the runner goes straight up. Faith Plate Abuse is used in
    Multifling, Fling Crushers and Advanced Polarity [W3].
  - Most of the partner's part is ordinary coop work:
    - portals the other robot places for a fling;
    - buttons held while the other goes through;
    - cube and ball hand-offs, such as Bridge Testing's ball [recorded_partner.md](recorded_partner.md);
    - presses that must come together, such as Fling Crushers' first door, which needs both
      presses within 2 s (#1000);
    - a countdown ping before a timed move.
- **Solo-able and coupled stretches:**
  - Walking, gel and long movement stretches are close to independent. So are the hub's walks
    between courses.
  - Portal set-ups, held buttons and hand-offs are tightly coupled.
  - No page gives a count. A rough estimate is that about half the maps have at least one
    tightly coupled moment.
- **Rules that touch practice** ([R2], [W1], [W4]):
  - Coop runs record demos; for AMC, both partners submit their demos for the top 50.
  - TAS tools, teleports and `net_fake*` are banned.
  - SAR's `ghost_sync` must not be used for lineups or pause abuse.
  - A recorded partner is a practice tool only.

### How runners practise coop alone today

- **The Solo Co-op category** ([S], [R2], [W5]): one runner plays both robots in split screen
  and swaps which one they control with `in_forceuser` (`sv_cheats 1`), one robot at a time.
  The client already supports it: `p2sr_switch_robot`, Solo Co-op sessions, and its fullgame
  category.
- **Single chambers:** runners use `changelevel` inside a coop session, since `map` starts a new
  session. This comes from a search snippet of a speedrun.com forum thread; the thread itself
  didn't load.
- **SAR's ghosts** ([C2] to [C5]), read as a reference only:
  - A ghost is a drawn position replay. It doesn't touch the world.
  - `ghost_sync` pauses at a map change until every ghost is on the same map, then counts down
    3 s [C3]. It is a meeting point at the level's start only.
  - A demo ghost takes slot 0 of a demo only [C4].
- **SAR's TAS player** ([C6]): `sar_tas_play_single` drives one split-screen slot from a script
  while the person plays the other. That is the nearest thing to a recorded partner. It plays
  open-loop by tick: when the person is early or late, the scripted robot goes on regardless.

So today nothing a runner uses waits for them where the game makes the robots meet, and nothing
covers a full run.

### What a practice partner must give (N1 to N7)

| | Need | Why |
|---|---|---|
| N1 | The same partner timing every attempt | Coop practice is learning your half against a fixed other half. A partner that drifts teaches nothing |
| N2 | It meets the runner where the game makes both robots meet (exits, airlocks, the hub's course doors), whoever is first | That is how every coop run plays: the first one waits |
| N3 | It waits for the runner's part when its run truly needed it (the runner's portal it goes through, the runner's button that opens its door), and never goes through something that isn't open | A real partner does, and the world stays believable |
| N4 | Lateness stays local: being 3 s late in one room doesn't make the partner late for the rest of the level | A real partner meets you at the next airlock on time |
| N5 | Start at any level of the run, or any hub visit | Runners drill single levels and courses |
| N6 | Retry a section in a key press, from the last meeting point | The tight parts are short; a full level restart wastes time |
| N7 | Feedback: how late or early the runner was at each meeting point and each thing the partner waited for | It plays the role of a partner's callouts |

## The current partner, and why wait and skip are bad

### What it is today

- **Source:** a challenge mode board run, one per chamber. The partner plays the demo of the
  runner who was its robot. Each chamber's run is picked on its own: the Board tab's run, else
  the WR (`partner_run.cpp`, `recorded_partner.cpp:132`).
- **How it plays:** it is placed on its run every server tick, the way p2-practice plays a
  partner (#1108, #1129). The game's movement for it stays on (#1139), and it runs the run's own
  commands for its view, shots and uses. When those don't land, the run's outcomes are done for
  it (#1004, #1007).
  - So it is a real second player. It presses buttons, places portals, carries and catches
    objects, and touches triggers.
  - Being placed, it goes through anything: it never collides its way off its run.
- **Clock:** one clock per chamber. It is the server's tick since our challenge mode timer
  started, lined up with the run's timer start (`Replay::timer_started`, `on_timer_start` at
  `recorded_partner.cpp:363`).
- **Waiting and skipping:** Wait for me and Skip ahead to me, both off by default (decision of
  2026-12-12; `recorded_partner.cpp:39` and `:53`, default 0).

### Why waiting is bad

1. **The dependencies are guessed from timing, not known.**
   - `run_holds` (`replay.cpp:719`) makes a hold at a door, fizzler or mover whenever the run's
     path came within `gate_reach` (128 units, `replay.h:503`) of it after it opened.
   - Before each of the partner's portal shots, it also holds for every portal or named pickup
     of the other robot in the 90 ticks before (`depends_window`, `replay.h:561`).
   - Neither rule knows who opened the door or whether the shot needed the other's portal. A
     door the partner opened itself, or one that opened on the world's clock, makes a false wait.
   - A real dependency whose gate the recording player's client never saw (out of its PVS, or
     logic-only entities, which aren't in a demo) makes no wait. The partner then goes through a
     closed door.
   - Every map found so far needed a new rule:
     - lower-case `open` (#1000);
     - a dropper's cube still falling (#1026);
     - twin levers and Bridge Testing's ball cycle (#1032);
     - Fling Crushers' per-map gate list, added and then reversed (2026-12-10).
2. **Whether a gate opened is matched by input name.** `opens` (`replay.cpp:558`) checks a list of
   inputs per kind (`Open`, `Disable`, `SetAnimation open`, a proxy relay…). An opening through
   any other input isn't heard, and the hold then waits until it gives up.
3. **Lateness piles up for the rest of the level.**
   - Each tick held adds one to a single `m_shift` (`held_tick`, `replay.cpp:1076`, `:1106`).
     The partner's run tick is `run_start + (server_tick - start_tick) - shift + skipped`
     (`Replay::run_tick`, `replay.cpp:1052`).
   - Nothing ever takes the shift back. After a 3 s wait at airlock 1, every later step of the
     partner is 3 s late, even where the runner has caught up. The runner then waits for the
     partner at every later meeting place (N4).
   - With Skip ahead off, the default, it only grows.
4. **Giving up walks through the closed door.** A hold whose gate doesn't open in our game lets
   go 60 s after the run's own wait there (`hold_give_up`, `replay.h:611`, applied at
   `replay.cpp:1094`). The placed partner then plays its run straight through the closed door
   (N3).
5. **The wait is tuned for doors on one map's clock.**
   - The partner waits until the gate has been open "as long before as in the run", capped at 40
     ticks (`gate_settle`, `replay.h:515`).
   - A hold in the air moves back to the last moment on the ground (`hold_tick`,
     `replay.cpp:605`).
   - Each rule fixed one map's case (#964).

### Why skipping is bad

1. **It fires on a proximity guess.**
   - The runner has to stay within 256 units of a future hold's gate, or of the partner's place
     there, for 3 s (`skip_hold`, `replay.cpp:976`; `skip_reach` and `skip_after`,
     `replay.h:707`–`710`).
   - Only door, fizzler and mover holds count. It never skips to the runner's portals, to a
     pickup, or to the level's exit when the exit has no hold.
2. **It rarely gets anywhere.**
   - `skip_landing` (`replay.cpp:1006`) stops 30 ticks before the partner's first shot or use on
     the way, and before any gate no hold waits for.
   - It also stops early enough for any later pickup to have lain still that long (#1026).
   - A skip that gains under 60 ticks doesn't happen (`skip_least`, `replay.h:713`) and is tried
     again every 3 s.
   - Most segments have a shot or a use, so the runner stands at the door while the partner
     walks its whole way. Nothing says why.
3. **It pops.** A skip is a teleport with no velocity (`replay.cpp:1172`), which the "no pops"
   rule forbids for anything that appears or moves.
4. **It loses the world's state.**
   - Holds passed by the skip are marked open (`replay.cpp:1177`) without their effects.
   - The world's clocks don't skip: dropper cubes and Bridge Testing's ball cycle (#1026,
     #1032).
   - `skipped` and `waited` are kept apart, and only the time waited is reported.

### Both

- **Savestates.** A savestate load goes back on the server's clock, but nothing in the partner
  hears it.
  - `m_shift`, `m_skipped` and the holds' `m_open` keep their values, and only `start` resets
    them (`replay.cpp:888`–`903`). The comment at `replay.cpp:1056` says a savestate doesn't go
    back to a hold.
  - So after any wait, loading an earlier savestate puts the partner at the wrong point of its
    run, and it doesn't wait again at a door the load closed.
  - This is read from the code, not seen in a game run.
- **Tested against the recording itself.** Every game test drives the runner's robot from the
  other half of the same run, held still for a fixed time (`p2sr_test_drive_hold`). A runner who
  takes a different line, places portals elsewhere or comes back late a second time isn't tested.
- **Stale docs:**
  - [recorded_partner.md](recorded_partner.md) ("Skipping ahead to the player") and the
    decisions index say Skip ahead to me is on by default, but the code has it off.
  - The feature table's `recorded_partner` text still says the partner "is moved back when it
    strays", though pull-backs were removed in #1129.

### Why it can't do a full run

- **It is challenge mode only.** The Practice screen starts every chamber with a partner in
  challenge mode (wiki: Practice-mode), and the partner's clock starts at the challenge mode
  timer (`cm_timer_start_event_t`).
- **Each chamber is a different run**, by different runners on challenge mode routes. A
  challenge mode demo ends at the flags, so the partner stops there. Whether it is then inside
  the exit's both-robots trigger isn't known (RP5 checks it).
- **Calibration and the hub have no partner.** They have no board run.
- **Cutscenes, hub visits and level changes** aren't handled at all.
- **Downloads are slow at the wrong moment.** Each map's demo downloads when the map loads
  (`arm_map`, `recorded_partner.cpp:134`), so the partner can miss the start of a level.

### What stays

- Placement every tick with the run's commands and outcomes. It is the result of #1108 to #1139,
  it matches p2-practice, and it gives a partner that really presses, shoots and carries.
- The demo readers: commands, positions, entities, portals, presses, carried objects and
  signals.
- Catch alignment for objects on the world's clock (`flight_start`, #1032).
- The session that follows chamber changes (#854).
- You play Blue or Orange (#855).
- Pings and taunts (#856).
- The Practice and Board UI (#857, #1100).

## The design: meeting points

**In short:**
- The partner plays a per-level track and keeps its recorded timing, like a consistent real
  partner.
- It meets the runner at the **meeting points** the map itself defines: the level's start, its
  airlocks and team doors, the hub's course doors and the exit. Whoever is first waits there, as
  in a real run.
- When the game's own both-robots trigger fires, the partner's clock lines up with its
  recording again, so lateness never carries past a meeting point.
- Between meeting points it waits only for **known dependencies**: those the map's logic and
  the recording's own record of who did what prove. It never goes through anything that isn't
  open.
- A full AMC is a chain of these tracks, one per level and hub visit, from one **partner set**.

### Alternatives

| Option | Fidelity | Use to a runner | Cost | Verdict |
|---|---|---|---|---|
| Inputs alone, on the run's clock (#797 to #853) | drifts within seconds; shots miss | low | done and replaced | rejected: #1108 and #1129 measured it |
| Placement on one clock per level, no waits (today, waits off) | exact while the runner matches the run | good for drilling the run's exact timing; breaks as soon as the runner is late (closed doors, missing portals) | done | kept as the base of playback, not as the whole answer |
| Placement plus guessed holds and skips on one shifted clock (today, waits on) | depends on per-map rules | late runners pile up delay; skips rarely help | high, and grows with every map | **rejected**: see above |
| Every partner action set off by a world event (a full event script per map) | high where scripted | high | an author per map, 45 maps; breaks on route changes | rejected as the main model. The map-derived dependencies below are the part of it that pays |
| A partner that finds its own way (navigation, AI) | not a real run | low | very high | rejected |
| Segment recordings with meeting points, each segment on its own clock (**chosen**) | exact within a segment; meeting points are where real runs sync anyway | high: N1 to N7 | moderate. Uses the map's entity lump (already read, #1146) and today's playback | **chosen** |
| SAR-style ghosts or `ghost_sync` | the partner doesn't touch the world | none for coop work | n/a | rejected; reference only |

### Meeting points

A **meeting point** is a place both robots must reach before the game goes on:
- the level's start;
- every airlock or team door;
- each of the hub's course entrances;
- the level's exit;
- the end of a scripted sequence that holds both players (a course intro, a hub cutscene).

They come from the map, not from the demo:
- RP1 reads each AMC map's entity lump, which the client already parses (`demos::read_map_io`,
  #1146). It finds the triggers and logic that need both robots, each with its box and the
  outputs it fires.
- The table ships as `src/features/triggers/base/<map>.meetings.json`, beside the trigger sets,
  and is reviewed map by map.
- A map whose logic can't be read automatically gets its entries by hand in the same file.

For each meeting point `m`, the partner's track holds:
- `arrive(m)`: the track tick at which the partner's recorded path entered `m`'s box and stayed
  inside;
- `meet(m)`: the track tick at which both recorded robots were inside, plus the trigger's own
  delay. That is when the game went on in the recording. It comes from both robots' positions
  in the track (see "Partner sets").

Live, `m` is met when its trigger's output reaches its target. The client already hears that as
the target's `entity_input` event, by name. The box is only for showing it and for Catch up.

### The partner's clock

The track has one anchor at a time: `(anchor_track, anchor_server)`.

    track_tick = anchor_track + (server_tick - anchor_server) - waited_since_anchor

- **The level's start** sets the anchor to the track's start, and our level start's server tick.
- **Reaching a meeting point first.** The partner plays up to `arrive(m)` and stands there,
  inside the box, with today's idle look (`Replay::idle`). Its clock stays at `arrive(m)` until
  `m` is met.
- **When `m` is met** in our game at server tick `S`, the anchor becomes `(meet(m), S)` and
  `waited_since_anchor` goes back to 0.
  - If the partner was the late one, it is already at or near `arrive(m)`. It goes on from
    `meet(m)`, skipping only the recording's own wait for its old partner. That is a few ticks of
    standing, eased over `idle_ease`. No teleport.
  - If the runner was the late one, the partner has stood since `arrive(m)` and goes on at once.
  - Either way, from here on the partner is exactly as far behind the meeting as in its
    recording (N4).
- **A savestate load** puts back the anchor and waits saved with it (RP8). A restart sets the
  level-start anchor.

### Between meeting points: known dependencies only

Inside a segment the partner keeps its recorded time (N1). It waits only where one of these
holds, each found once when the track is built and never guessed from timing:

| Dependency | Known from | The partner waits | Until |
|---|---|---|---|
| D1. It goes through the runner's portals | the track: a step too fast to walk, from one of the other robot's portals to the other (#965's crossing check) | just before the crossing | both of the runner's portals are within `portal_reach` of the recording's |
| D2. A door, fizzler or mover on its path that the runner opened | the map's I/O chain from a button or trigger to that entity (as `demo_rules.cpp` follows senders), and which robot worked that button in the recording (`outcomes_from`'s presses) | at the last moment on the ground before its path reaches the entity | the entity gets the input that chain sends |
| D3. Its half of a both-robots press | the map's both-players logic, from RP1 (Fling Crushers' first door) | before its own press | the runner's half came within the logic's own window |
| D4. An object the runner brings it | the track: an object the other robot carried last, before the partner takes it | where it waits for it in the recording | the object is within reach (today's catch rule) |

Everything else, including a door that the partner opens itself or that opens on the world's
clock, is never waited for. If the partner's own press doesn't land, the run's outcomes do it, as
today.

**A dependency that never comes** (the runner took another route): the partner doesn't give up
and walk through. After 10 s, a cue says what it waits for ("Partner waiting for your portal").
The next meeting point still lines it up again, and Catch up (below) can move it there.

**Removed** (RP5): `run_holds`' proximity and time-window holds (`gate_reach` door holds without a
known opener, `depends_window`, `hold_after_open`, `gate_settle`), `hold_give_up`, `skip_hold`,
`skip_landing`, `skip_ahead`, `m_skipped`, the Wait for me and Skip ahead to me rows and their
help, the per-map `*.gates.json` lists (replaced by `*.meetings.json`), and
`recorded_partner_adaptive.md`.

### Early and late

| The runner is… | What happens | Why |
|---|---|---|
| late at a meeting point | the partner waits inside it; the HUD shows its wait growing | what a real partner does |
| late for a dependency | the partner waits before it; the wait counts as late | the same |
| early at a meeting point | the runner waits; the HUD counts down to the partner's `arrive(m)` ("Partner in 1.2") | the run's partner wasn't faster than that, so waiting is the faithful result |
| early for a dependency | nothing; the partner comes at its time | its half is fixed (N1) |
| far ahead, or the partner stuck on a dependency that never comes | Catch up, on a key bind | the runner decides; nothing jumps by itself |

### Catch up

A practice bind, also a button on the pause menu's practice panel. It works only while the runner
is inside the next meeting point's box and the partner hasn't reached it:
- The partner goes to `arrive(m)`, as at the end of its segment:
  - its own portals are put where they were at `arrive(m)` (today's `place_portal` through
    `NewLocation`);
  - what it carried then goes into its hands;
  - the dependencies it passes are done with.
- Nothing it did earlier in the segment matters any more: the runner is already past it.
- The move is shown as a short fade of the partner's model where the engine allows it (RP3),
  otherwise as an instant move with a notice. It is never automatic.
- **Why only to a meeting point:** that is the one place where the world the runner needs no
  longer depends on what the partner skipped. This is the condition today's skip tries to guess
  with `skip_lead` and pickup checks.

### Cutscenes, level changes and the hub

- **Level changes:**
  - The exit is a meeting point. When it is met, the game changes level, and the next level's
    track is already loaded (RP4 preloads the whole set).
  - A track that ends before its exit box keeps the partner inside the box, at the nearest point
    to its last place. Challenge mode tracks end at the flags, so this is how they reach the exit
    (RP7).
- **Scripted sequences:**
  - While the game holds a player in a sequence (a camera view, or frozen; RP3 finds how to
    read that), the partner isn't placed. The game moves it.
  - The sequence's end is a meeting point (RP1), and the partner lines up again there.
  - Course intros and GLaDOS's lines run on the world's clock from the level's start, so the
    level-start anchor already matches them.
- **The hub:**
  - Each visit is its own track, keyed by visit (1 to 5), since the hub's state and route differ
    every time.
  - The Hub 5 skip (`restart_level` at 73 ticks or more) restarts the visit's track at the
    restart and keeps its key.
- **Calibration:** the run's start (`teleport_start.Enable`) is a meeting point. The partner set
  starts there.

### What the runner sees (N7)

- **Meeting points:**
  - At each meeting point, a pill like a split: how much later or earlier the runner got there
    than the recording's runner did, in the shared time format.
  - Arriving first: "Partner in 1.2", counting down.
  - Arriving late: no message, the pill says it.
- **Dependencies:** the partner's wait at each one ("Waited 0.40 for your portal"), shown once
  the wait ends. Under 0.10 it isn't shown.
- **The run-finished panel:**
  - challenge mode: today's "Recorded partner waited" row;
  - fullgame: a row per level, the time the partner waited there.
- **Splits:** meeting points can be used as splits, compared against the partner set's other
  robot (RP9).

## A full AMC practice session, from the player's side

1. **Practice screen**, Coop tab, **Full run with a recorded partner** (RP6):
   - **Partner set:** the sets the client has, their runners and AMC time, and where each comes
     from (yours, imported, boards).
   - **You play:** Blue or Orange, as today.
   - **Start at:** a list in route order (Calibration, Hub 1, Doors… Hub 5, Course 5's last
     level), as course groups with level names, never map names. Only levels the set has are
     offered.
   - **Start in practice.**
2. **Starting a level:**
   - The client starts a Solo Co-op campaign session, not challenge mode, on that level.
   - It sets the coop progress the level or hub visit expects, in memory only (RP3).
   - The partner's tracks are already read, and the fullgame timer runs per level as in an AMC
     run.
3. **Playing:**
   - The partner plays its half: it waits at airlocks and exits when the runner is late, and
     meets the runner there when the runner is early.
   - Level changes are the game's own, and the next level's partner is ready at its spawn.
   - The hub, cutscenes and the Hub 5 skip play as in a run.
4. **Retrying** (RP8):
   - **Retry from meeting point** (a bind, and the practice panel): loads the savestate the
     client took when the last meeting point was met, with the partner's anchor.
   - **Restart level:** as today, from the level's start.
   - **Loop segment:** today's segment loops get meeting points as their ends, so a tight
     section repeats by itself.
5. **Choosing another level:** the pause menu's chamber list (today's `changelevel` that keeps
   Solo Co-op) goes to any level of the set, with its partner.
6. **The end:** the run-finished panel shows the levels' times against the set's own, and the
   partner's waits.

Challenge mode chambers keep working: a chamber is a one-level set from its board run, with the
same meeting points. That means the start, the airlocks and the flags in place of the exit.

## Partner sets: format and sources

### A set

A **partner set** is an ordered list of tracks keyed by `(map, visit)`, where `visit` counts hub
visits and is 1 elsewhere. Each track points at its source demos and the robot the partner plays.
The set is a small JSON file in the client's user data folder (`partner_sets/<id>.json`), never in
the game folder:

```json
{ "version": 1, "name": "AMC 2:41:07 (A & B)", "category": "coop_amc", "partner": "orange",
  "tracks": [
    { "map": "mp_coop_start", "visit": 1, "demos": [ "amc_orange.dem", "amc_blue.dem" ] },
    { "map": "mp_coop_lobby_3", "visit": 1, "demos": [ "amc_orange_2.dem", "amc_blue_2.dem" ] } ] }
```

- **The demos stay the source of truth.** They are signed and verifiable, and they are never
  changed.
- **The track** is what the client reads from them on the loader thread:
  - the partner's commands and moments;
  - the other robot's moments (for `meet(m)` and D1);
  - portals, presses, carried objects and signals;
  - the meeting points' `arrive` and `meet` ticks, and the dependencies D1 to D4.
- **The cache.** The track is kept as a binary file next to the set, rebuilt when a demo or the
  reader's version changes. Reading 45 demos is then done once.
- **Per frame**, the partner only reads the track, as today.

### Where a set comes from

| Source | What it gives | Fidelity | Notes |
|---|---|---|---|
| **Yours, recorded in Solo Co-op** (RP2, RP11) | both robots from one split-screen demo, if a split-screen demo has both slots' commands and views as the reader suggests (`demos::read_usercmds` keeps the slot) | exact, your own route | the Solo Co-op way (`p2sr_switch_robot`) records a whole AMC by one person |
| **Yours, recorded with a partner online** | your demo has your robot; theirs has the partner's | exact | each player records their own demo, as the rules ask. The partner's demo is imported. Sharing it through the coop link is an open question |
| **Built up over passes** (RP11) | play blue against a set, record; then play orange against your new blue | exact, and it improves as you do | the client offers "Make a set from this session's demos" after a practice run |
| **Imported community demos** (RP4) | a folder of an AMC run's demos, both robots' or the host's alone | the partner's own demo is exact. From the host's demo alone, the partner's positions come from entity updates, with gaps where it was out of the host's view; its portals and presses are read the same way | speedrun.com links demos per run with no API to fetch them, so the player picks a folder. Top 10 runs link the host's demos; for AMC, both partners submit theirs for the top 50 [W1], [R2] |
| **Challenge mode board runs** (today's) | one chamber each, mixed runners | exact for that chamber, a challenge mode route, ending at the flags | the per-chamber fallback; no calibration or hub |

### Run mode and rules

- **Run mode:** the recorded partner is already `practice_only`, and so is everything here.
  Outside Practice the partner stops (`on_mode`, `recorded_partner.cpp:369`).
- **Sets and comparisons:** a set's times can be a comparison in practice. Practice attempts
  with a partner are never PBs, as for any attempt that touched practice mode (`timer.h:615`).
- **Rules:** the partner set uses no TAS, timescale or `ghost_sync`-like pause in a run. It is
  practice only, and the demos it records carry practice mode in their stamp like any other
  (`demo_stamps.h`).
- **The game folder:** sets, caches and imported demos live in the user data folder. A player's
  own `record` files stay where the game writes them, signed as today. Nothing else is written
  there.

## Engine and RE needs

| Need | Label | What |
|---|---|---|
| E1. Both robots from a Solo Co-op demo | `needs-game` (one recording), then `headless` | record a split-screen session with both robots moving, and check that slot 1's commands and each packet's second command info are there and read |
| E2. A player held by a sequence | `needs-re` `os:both` | how the server marks a player frozen or under a camera view (`m_fFlags` bits, the view entity), read through the existing data-map getter (`EngineBridge::server_entity`), and that placing such a player is skipped. Documented in `docs/re/coop_campaign.md` |
| E3. Coop progress for a hub visit | `needs-re` `os:both` | where the game keeps which courses and levels are done for the hub, and how to set it for one session in memory only, never into the player's profile or the game folder. Today's reset goes through the lobby (2026-12-01), which is the model |
| E4. The level change | `needs-re` `os:both` | what sends the coop level change after the exit's both-robots trigger, so that a placed partner standing in the box counts, and that a `restart_level` in the hub keeps the session's partner |
| E5. A soft move for Catch up | `needs-re`, optional | whether the partner's model can fade (render alpha on a player) without changing what the game sends |

E1 to E4 come before the waves that use them. Every signature or field gets its note in
`docs/re/`, per AGENTS.md. The feature code stays OS-free; the engine getters work on both OSes,
or come with a linked `os:linux` port issue.

## Tasks

Two open tasks never share a scope folder. Wave A runs in parallel; each later wave needs the
tasks it names merged. Every task removes what it makes obsolete in the same PR, updates the wiki
pages that name a changed row or screen (Practice-mode, Settings, Coop, Challenge-mode), and adds
its decisions entry when the maintainer decides something on the way.

### Wave A

**RP1. Meeting points and both-robots logic from the maps** · `headless` `os:both` `area:triggers`
- **Goal:** for every AMC map (calibration, hub, courses 1 to 5) and every coop challenge mode
  chamber, list the meeting points and the both-robots logic. Each entry has its box, its kind
  (start, airlock, hub door, exit, sequence end, both-press), the output target and input that
  tells it was met, and the window of a both-press.
- **Scope:**
  - `src/features/triggers/meetings.*` (new);
  - `src/features/triggers/base/<map>.meetings.json` (new);
  - `scripts/triggers_base.ps1` (keep them on a rebuild);
  - `tests/test_meetings.cpp`;
  - `docs/re/coop_meetings.md`: per map, what was found and what was set by hand.
- **Consumes / provides:** `demos::read_map_io` / `triggers::meetings_t`, `read_meetings(map)`.
- **Acceptance:**
  - Unit tests on entity-lump fixtures pass.
  - Every shipped file reads.
  - Lasers lists airlock 1 and the exit, and Fling Crushers lists its first door as a
    both-press with its window.
  - The doc lists all 45 levels and hub visits with their counts.
- **Verification:** `headless`. Map files are read from the player's game install, read-only;
  only the derived JSON is committed.
- **Depends on:** none.

**RP2. Both robots from one demo** · `headless` (+ one `needs-game` recording) `os:both` `area:features`
- **Goal:**
  - Read both robots' commands and moments from a Solo Co-op split-screen demo (E1).
  - Read the other robot's moments, crouch, portals and presses from an online demo's entity
    updates, with the gaps marked.
- **Scope:** `src/features/demos/` (readers only), `tests/test_demo_*.cpp`, `tests/data/` (a
  small built demo), `docs/re/demo_playback.md`.
- **Consumes / provides:** the demo readers / `demos::read_robot_track(data, robot)`.
- **Acceptance:**
  - Unit tests on built demos pass.
  - On a recorded Solo Co-op demo (local, not committed), both robots' paths match their
    `p2sr_status` positions within 1 unit.
  - On a board run's host demo, the guest's path matches the guest's own demo within 16 units
    outside the gaps.
- **Depends on:** none.

**RP3. Coop campaign engine needs (E2 to E5)** · `needs-re` `needs-game` `os:both` `area:engine`
- **Goal:** the getters and events for a frozen or camera-held player, setting coop progress for
  one session in memory, the exit's level change with a placed partner, and, if cheap, a
  player's render alpha.
- **Scope:**
  - `src/engine/` (bridge, getters, per-OS signatures);
  - `docs/re/coop_campaign.md`;
  - `tests/game/coop_campaign_*.cfg`.
- **Consumes / provides:** none / `EngineBridge::player_held`, `set_coop_progress` (or a
  documented reason it can't be done safely), and the level change event in `core/events.h` if
  it is new. A change to a frozen contract goes through a `contract` issue first.
- **Acceptance:**
  - Hidden game runs on Windows show the held state during the Calibration intro and a hub
    sequence.
  - A hub visit started with progress set shows the right course doors open.
  - Nothing under the game folder changes: the test compares its file list before and after.
  - Linux has the same notes, or a linked `os:linux` port issue.
- **Depends on:** none.

### Wave B

**RP4. Partner sets** · `headless` `os:both` `area:features`
- **Goal:** the set model, `(map, visit)` keys, the track cache, and building a set from a folder
  of demos: order by the demos' maps and ticks, pair each robot's halves, find hub visits.
  Preloading a whole set on the loader thread.
- **Scope:** `src/features/partner_sets/` (new), `src/core/client*.cpp` (append: install),
  `tests/test_partner_sets.cpp`.
- **Consumes / provides:** RP2's readers, RP1's meetings / `PartnerSets`, `track_t` with
  `arrive` and `meet` per meeting point and D1 to D4.
- **Acceptance:**
  - Unit tests: a folder of built demos makes the right ordered set.
  - A cache is rebuilt when a demo changes.
  - `meet(m)` agrees with the recording's trigger output tick within 2 ticks on Lasers' WR
    demos.
- **Depends on:** RP1, RP2.

**RP5. Meeting-point playback** · `needs-game` `os:windows` (Linux port linked) `area:features`
- **Goal:** the anchor clock, waits at meeting points and D1 to D4, the dependency cue, and
  re-anchoring when a meeting point is met. Remove everything listed under "Removed", for
  challenge mode chambers first, with board runs as one-level sets.
- **Scope:**
  - `src/features/recorded_partner/`;
  - `tests/test_partner_*.cpp`;
  - `tests/game/partner_meet_*.cfg`;
  - the feature table's `recorded_partner` text (wording only);
  - `docs/recorded_partner.md` (rewrite the waiting parts);
  - deleting `docs/recorded_partner_adaptive.md`;
  - the wiki's Practice-mode and Settings pages.
- **Acceptance:** hidden game runs on Lasers and Laser Crusher, with the runner driven late in
  three ways:
  - held 5 s before airlock 1: the partner waits there, then plays every later step on the
    recording's time from the airlock (its exit arrival within 2 ticks of the recording's after
    the meeting);
  - its portals placed 2 s late: the partner waits only before the crossing;
  - a route that never opens a dependency: a cue after 10 s, and no move through a closed door.
  A test driving the runner early shows the countdown and no wait.
- **Depends on:** RP1 (RP4 not needed: board runs as one-level sets).

### Wave C

**RP6. AMC practice session** · `needs-game` `os:windows` `area:features`
- **Goal:** the Practice screen's Full run with a recorded partner: set, You play, Start at in
  route order. Starts a Solo Co-op campaign session at any level or hub visit, with progress set
  (RP3) and the set preloaded (RP4). The pause menu's chamber list goes to any level of the set.
- **Scope:**
  - `src/features/practice_screen/`;
  - `src/ui/screens/practice/`;
  - `src/features/recorded_partner/session.*` (new: the set's session, split out of
    `recorded_partner.cpp`);
  - ui_sandbox samples;
  - the wiki's Practice-mode page.
- **Acceptance:**
  - ui_sandbox captures of the new card.
  - Hidden runs starting at Doors, at Hub visit 3, and at Course 4's first level each start
    with the partner on its track.
  - A full Course 1 plays through its six levels with a driven runner.
- **Depends on:** RP3, RP4, RP5.

**RP7. Cutscenes, level changes and the hub** · `needs-game` `os:windows` `area:features`
- **Goal:**
  - No placement while a player is held by a sequence, and lining up at its end.
  - The exit box for tracks that end early.
  - Hub visits, and the Hub 5 skip.
- **Scope:** `src/features/recorded_partner/` (not `session.*`), `tests/game/partner_amc_*.cfg`.
- **Acceptance:** a hidden run from Calibration through Hub visit 1 into Doors with a driven
  runner. The partner isn't placed during the intro, both reach each exit, and the levels
  change. The Hub 5 skip keeps the partner.
- **Depends on:** RP5, RP6 (they share the session's events).

**RP8. Retry from a meeting point** · `needs-game` `os:windows` `area:features`
- **Goal:**
  - An automatic instant savestate when a meeting point is met (both robots, #771).
  - Retry from meeting point, as a bind and a practice panel button.
  - The partner's anchor and waits saved and loaded with any savestate, which fixes today's
    savestate case.
  - Segment loops between meeting points.
- **Scope:** `src/features/practice/`, the partner's savestate hook in
  `src/features/recorded_partner/replay.*` (only the anchor save and load), the wiki's
  Practice-mode page.
- **Acceptance:**
  - A hidden run waits at airlock 1, retries from the level start's meeting point, and the
    partner waits again at the airlock.
  - A savestate loaded after a wait puts the partner on the saved anchor.
- **Depends on:** RP5. It shares `recorded_partner/` with RP7, so it goes after RP7 merges, or
  the two agree on the one function.

**RP9. Sync feedback** · `headless` + ui_sandbox `os:both` `area:features`
- **Goal:** the meeting point pills, the countdown, the dependency waits, the finish panel's
  per-level waits, and meeting points as splits against the set's other robot.
- **Scope:**
  - `src/features/hud/` (one element);
  - `src/features/cm/cm_finish*`;
  - `src/features/fullgame/fullgame_hud.*`;
  - `src/ui/`;
  - ui_sandbox samples;
  - the wiki's Timer and Coop pages.
- **Acceptance:**
  - ui_sandbox captures in the shared formats, with fades and no pops.
  - Unit tests for the deltas.
- **Depends on:** RP5.

### Wave D

**RP10. Catch up** · `needs-game` `os:windows` `area:features`
- **Goal:**
  - The Catch up bind and button.
  - The move to `arrive(m)`, with the end state of its portals and what it carries.
  - The fade, if RP3 found one.
- **Scope:** `src/features/recorded_partner/`, `tests/game/partner_catch_up.cfg`, the wiki.
- **Acceptance:** a hidden run where the partner is held 10 s and the runner waits in airlock 1.
  Catch up puts the partner there with its portals where the recording had them, and the
  airlock opens.
- **Depends on:** RP7, RP8.

**RP11. Make a set from your own runs** · `needs-game` `os:windows` `area:features`
- **Goal:**
  - "Make a partner set" from a Solo Co-op session's demos (both robots) or a practice session's
    demos (the robot you played) combined with an existing set.
  - Name and pick sets on the Practice screen.
  - Import a folder.
- **Scope:** `src/features/partner_sets/`, `src/features/practice_screen/` (the picker rows only,
  after RP6), the wiki's Practice-mode page.
- **Acceptance:**
  - A Solo Co-op Course 1 recorded in a hidden run becomes a set.
  - Practising orange against it plays its blue.
- **Depends on:** RP4, RP6.

## Open questions

1. **Replace the two rows?** The plan removes Wait for me and Skip ahead to me. Waiting at
   meeting points and known dependencies is always on, the HUD reports it, and Catch up is a
   bind. Is an option to play strictly on the recording's clock (no waits, as with waits off
   today) still wanted for timing drills?
2. **Catch up:** a bind only, as proposed, or also automatic after the runner has waited some
   seconds in a meeting point? Is a move of the partner's model acceptable when no fade is
   possible?
3. **Where sets come from first:**
   - Own Solo Co-op recordings and a folder import are proposed.
   - Should two client players in online coop be able to send each other their demos over the
     coop link after a session? That sends files to another person.
   - Should challenge mode board runs stay the per-chamber fallback inside a full run, with
     mixed runners and challenge mode routes?
4. **Starting at a hub visit** needs the coop progress set for the session (E3). If that can
   only be done by writing the player's progress, should starting mid-run be limited to course
   starts after the lobby's own reset?
5. **A branch or main?** Like viewsnaps and perf-latency, should this go on its own branch and
   merge after you test it?
6. **The sources for the route section** are pages read on 2026-12-19. Two claims are from
   memory and left for RP1 to confirm: the exit and airlocks use a both-robots trigger, and
   about half the maps are tightly coupled.

## Sources

- [S] speedrun.com categories, API: https://www.speedrun.com/api/v1/games/portal_2/categories.
  The rules page and the forum threads "Best way to practice Coop" and "How to set up Solo
  Co-op" refused automated reads.
- [R1] https://raw.githubusercontent.com/p2sr/rules/main/content/index/06_games/00_portal-2.md
- [R2] https://rules.portal2.sr/ and
  https://raw.githubusercontent.com/p2sr/rules/main/content/index/06_games/00_portal-2.cats
- [R3] https://raw.githubusercontent.com/p2sr/rules/main/content/index/04_timing.md
- [W1] https://wiki.portal2.sr/Coop_Run
- [W2] https://wiki.portal2.sr/List_of_Co-op_maps
- [W3] https://wiki.portal2.sr/List_of_Tricks
- [W4] https://wiki.portal2.sr/SAR
- [W5] https://wiki.portal2.sr/Solo_Co-op
- [C1] SAR, `src/Features/Speedrun/CategoriesPreset.cpp` (reference only)
- [C2] SAR, `docs/cvars.md`
- [C3] SAR, `src/Features/Demo/NetworkGhostPlayer.cpp`
- [C4] SAR, `src/Features/Demo/DemoParser.cpp`
- [C5] SAR, `src/Features/Demo/DemoGhostPlayer.cpp`
- [C6] SAR, `src/Features/Tas/TasPlayer.cpp`

SAR is at https://github.com/p2sr/SourceAutoRecord. It was read as a description of behaviour;
no code was taken.

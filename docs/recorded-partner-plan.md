# Recorded partner for a full coop run: plan

Status: approved by the maintainer on 2026-12-19, with the answers in "Decisions on the open
questions" below. The work goes on the `recorded-partner` branch and merges to main after the
maintainer has tried it, as viewsnaps did. It has two parts, each with its own issues (see
"Tasks"):
- **Part 1, the recorded partner** (RP1 to RP9): meeting points, the partner's clock, partner
  sets and a full AMC practice session. It replaces the waiting and skipping in
  `recorded_partner_adaptive.md` (#955) and the Wait for me and
  Skip ahead to me parts of [recorded_partner.md](recorded_partner.md).
- **Part 2, fullgame boards from speedrun.com** (FB1 to FB4): browse single player and coop
  fullgame boards in game, watch a run, and download a coop run's demos as a partner set. It
  stands on its own and is useful without part 1.

Delete this file when the last of these issues merges.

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
    `recorded_partner_adaptive.md`).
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
| N5 | Start at the run's start, any course's start or any level in a course | Runners drill single levels and courses |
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
- When the partner can't get to a meeting point by itself, because it waits for something the
  runner skipped, it **catches up** there on its own with a fade.
- A full AMC is a chain of these tracks, one per level and hub visit, from one **partner set**.
- For timing drills, **Strict** turns all of this off: the partner plays its recording on its own
  clock and ignores the runner.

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
- The table ships as `src/features/meetings/base/<map>.meetings.json`, in its own folder like
  the trigger sets' base files, and is reviewed map by map.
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
- **A savestate load** puts back the anchor and waits saved with it (RP5). A restart sets the
  level-start anchor.

### Between meeting points: known dependencies only

Inside a segment the partner keeps its recorded time (N1). It waits only where one of these
holds, each found once when the track is built and never guessed from timing:

| Dependency | Known from | The partner waits | Until |
|---|---|---|---|
| D1. It goes through the runner's portals | the track: a step too fast to walk, from one of the other robot's portals to the other (#965's crossing check) | just before the crossing | both of the runner's portals are on the recording's surfaces over its portals (#1464: on the plane, the openings overlapping) |
| D2. A door, fizzler or mover on its path that the runner opened | the map's I/O chain from a button or trigger to that entity (as `demo_rules.cpp` follows senders), and which robot worked that button in the recording (`outcomes_from`'s presses) | at the last moment on the ground before its path reaches the entity | the entity gets the input that chain sends |
| D3. Its half of a both-robots press | the map's both-players logic, from RP1 (Fling Crushers' first door) | before its own press | the runner's half came within the logic's own window |
| D4. An object the runner brings it | the track: an object the other robot carried last, before the partner takes it | where it waits for it in the recording | the object is within reach (today's catch rule) |

Everything else, including a door that the partner opens itself or that opens on the world's
clock, is never waited for. If the partner's own press doesn't land, the run's outcomes do it, as
today.

**A dependency that never comes** (the runner took another route): the partner doesn't give up
and walk through. After 10 s, a cue says what it waits for ("Partner waiting for your portal").
Once the runner is inside the next meeting point, the partner catches up there by itself (below).

**Removed** (RP5): `run_holds`' proximity and time-window holds (`gate_reach` door holds without a
known opener, `depends_window`, `hold_after_open`, `gate_settle`), `hold_give_up`, `skip_hold`,
`skip_landing`, `skip_ahead`, `m_skipped`, the Wait for me and Skip ahead to me settings, rows
and help, the per-map `*.gates.json` lists (replaced by `*.meetings.json`), and
`recorded_partner_adaptive.md`. Partner timing (Meeting points or Strict, below) takes the two
rows' place.

### Early and late

| The runner is… | What happens | Why |
|---|---|---|
| late at a meeting point | the partner waits inside it; the HUD shows its wait growing | what a real partner does |
| late for a dependency | the partner waits before it; the wait counts as late | the same |
| early at a meeting point | the runner waits; the HUD counts down to the partner's `arrive(m)` ("Partner in 1.2") | the run's partner wasn't faster than that, so waiting is the faithful result |
| early for a dependency | nothing; the partner comes at its time | its half is fixed (N1) |
| at the next meeting point while the partner waits for a dependency the runner skipped | the partner catches up there by itself, with a fade | it could never get there otherwise; nothing it skipped matters to the runner any more |

### Catch up

Automatic only; there is no bind or button. It happens only at a meeting point:
- **When:** the runner has been inside the next meeting point's box for 1 s, and the partner is
  stopped before it on a dependency (D1 to D4) that the runner has gone past. A partner that is
  simply on its way is never moved: the runner waits for its `arrive(m)`, as in the table above.
- **What:** the partner goes to `arrive(m)`, as at the end of its segment:
  - its own portals are put where they were at `arrive(m)` (today's `place_portal` through
    `NewLocation`);
  - what it carried then goes into its hands;
  - the dependencies it passes are done with.
- **How it looks:** the partner's model fades out where it stands and fades in at `arrive(m)`
  (RP3 finds how to fade a player's model, E5). Nothing pops: no instant move is ever shown. A
  quiet notice says "Partner caught up".
- **Why only to a meeting point:** that is the one place where the world the runner needs no
  longer depends on what the partner skipped. This is the condition today's skip tries to guess
  with `skip_lead` and pickup checks.

### Strict

**Partner timing** has two choices, in the Practice screen's partner rows, the Settings page
and the full run's partner screen:
- **Meeting points:** everything above.
- **Strict** (the default for now, decisions.md 2026-12-19): the partner ignores the runner. It plays its recording on its own clock from the
  level's start (the level-start anchor only): no waits at meeting points or dependencies, no
  lining up again and no catch up. It is for timing drills against the run's exact half. A
  dependency the runner misses stays missed, and the partner goes through it as recorded (it is
  placed, as today with waits off). The meeting point pills still show how early or late the
  runner was.

### Cutscenes, level changes and the hub

- **Level changes:**
  - The exit is a meeting point. When it is met, the game changes level, and the next level's
    track is already loaded (RP4 preloads the whole set).
  - A track that ends before its exit box keeps the partner inside the box, at the nearest point
    to its last place. Challenge mode tracks end at the flags, so this is how they reach the exit
    (RP5).
- **Scripted sequences:**
  - While the game holds a player in a sequence (a camera view, or frozen; RP3 finds how to
    read that), the partner isn't placed. The game moves it.
  - The sequence's end is a meeting point (RP1), and the partner lines up again there.
  - Course intros and GLaDOS's lines run on the world's clock from the level's start, so the
    level-start anchor already matches them.
- **The hub:**
  - Each visit is its own track, keyed by visit (1 to 5), since the hub's state and route differ
    every time.
  - The hub is played only in a full run started at Calibration, where the game's own coop
    progress, after the same reset as a Solo Co-op run, gives each visit the run's state. It is
    never a start point (see "Starting points").
  - The Hub 5 skip (`restart_level` at 73 ticks or more) restarts the visit's track at the
    restart and keeps its key.
- **Calibration:** the run's start (`teleport_start.Enable`) is a meeting point. The partner set
  starts there.

### Starting points

A session starts at one of these, never in the middle of the hub:
- **Calibration:** the whole run, through the hub and every course.
- **A course's start:** its first level.
- **Any level in a course.**

A session started at a course or a level ends at that course's last exit, with the run-finished
panel; the hub after it isn't played, because its state would depend on the player's own coop
progress. The client sets no coop progress and writes nothing for a start: it starts a Solo Co-op
session on the level as the pause menu's chamber list does today, so the game install and the
player's files stay as they are.

### What the runner sees (N7)

- **Meeting points:**
  - At each meeting point, a pill like a split: how much later or earlier the runner got there
    than the recording's runner did, in the shared time format.
  - Arriving first: "Partner in 1.2", counting down (not in Strict).
  - Arriving late: no message, the pill says it.
- **Dependencies:** the partner's wait at each one ("Waited 0.40 for your portal"), shown once
  the wait ends. Under 0.10 it isn't shown.
- **Catch up:** the fade and "Partner caught up".
- **The run-finished panel:**
  - challenge mode: today's "Recorded partner waited" row;
  - fullgame: a row per level, the time the partner waited there.
- **Splits:** meeting points can be used as splits, compared against the partner set's other
  robot (RP9).

## A full AMC practice session, from the player's side

1. **Choosing a partner.** On the Full game screen, with Cooperative: All Main Courses picked:
   - **Practise with a recorded partner** opens the partner screen (RP7);
   - or, on the category's **Board** tab (FB4), **Practise with this run** on a run downloads its
     demos and opens the partner screen with that run as the set.
2. **The partner screen** (RP7):
   - **Partner set:** the sets the client has, their runners and time, and where each comes from:
     a speedrun.com run, an imported folder, or your own demos.
   - **You play:** Blue or Orange, as today.
   - **Start at:** Calibration, each course's start, or any level in a course, in route order as
     course groups with level names, never map names. Only levels the set has are offered.
   - **Partner timing:** Meeting points or Strict.
   - **Start in practice.**
3. **Starting:**
   - At Calibration, the client starts a Solo Co-op campaign session after the same coop reset
     as a Solo Co-op run.
   - At a course or a level, it starts a Solo Co-op session on that level (RP6).
   - The set's tracks are already read, and the fullgame timer runs per level as in an AMC run.
4. **Playing:**
   - The partner plays its half: it waits at airlocks and exits when the runner is late, meets
     the runner there when the runner is early, and catches up when it could never get there.
   - Level changes are the game's own, and the next level's partner is ready at its spawn.
   - In a full run, the hub, cutscenes and the Hub 5 skip play as in a run.
5. **Retrying** (RP8):
   - **Retry from meeting point** (a bind, and the practice panel): loads the savestate the
     client took when the last meeting point was met, with the partner's anchor.
   - **Restart level:** as today, from the level's start.
   - **Loop segment:** today's segment loops get meeting points as their ends, so a tight
     section repeats by itself.
6. **Choosing another level:** the pause menu's chamber list, as today; the session gives
   whichever level of the set loads its partner.
7. **The end:** the run-finished panel shows the levels' times against the set's own, and the
   partner's waits.

Challenge mode chambers keep working as today, from the Practice screen: a chamber is a
one-level set from its board run, with the same meeting points. That means the start, the
airlocks and the flags in place of the exit.

## Partner sets: format and sources

### A set

A **partner set** is an ordered list of tracks keyed by `(map, visit)`, where `visit` counts hub
visits and is 1 elsewhere. Each track points at its source demos and the robot the partner plays.
The set is a small JSON file in the client's user data folder (`partner_sets/<id>.json`), never in
the game folder:

```json
{ "version": 1, "name": "AMC 25:00.150 (A & B)", "category": "coop_amc", "partner": "orange",
  "source": { "kind": "speedrun", "run": "yow3q00z" },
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
| **A speedrun.com run** (FB2, FB4, RP4) | the demos the run's submission links, downloaded into the user data folder (`run_demos/<run id>/`) | exact; both robots' own demos when both partners linked theirs, else the host's alone | the default source for AMC. Part 2 says which runs can be downloaded |
| **Yours, recorded in Solo Co-op** (RP2, RP4) | both robots from one split-screen demo, if a split-screen demo has both slots' commands and views as the reader suggests (`demos::read_usercmds` keeps the slot) | exact, your own route | the Solo Co-op way (`p2sr_switch_robot`) records a whole AMC by one person. A Solo Co-op board run is the same kind of demo |
| **Built up over passes** (RP4, RP7) | play blue against a set, record; then play orange against your new blue | exact, and it improves as you do | the partner screen offers your last practice session's demos as a set |
| **An imported folder** (RP4, RP7) | a folder of a run's demos, both robots' or the host's alone | the partner's own demo is exact. From the host's demo alone, the partner's positions come from entity updates, with gaps where it was out of the host's view; its portals and presses are read the same way | the fallback when a run's demos can't be downloaded (an archive the client can't open, a host it doesn't know), and for a partner's demos from an online session |
| **Challenge mode board runs** (today's) | one chamber each | exact for that chamber, a challenge mode route, ending at the flags | challenge mode only, as today. A full run never mixes them in |

### Run mode and rules

- **Run mode:** the recorded partner is already `practice_only`, and so is everything here.
  Outside Practice the partner stops (`on_mode`, `recorded_partner.cpp:369`). Browsing the
  fullgame boards and watching a run are allowed in every mode, like the challenge mode boards.
- **Sets and comparisons:** a set's times can be a comparison in practice. Practice attempts
  with a partner are never PBs, as for any attempt that touched practice mode (`timer.h:615`).
- **Rules:** the partner set uses no TAS, timescale or `ghost_sync`-like pause in a run. It is
  practice only, and the demos it records carry practice mode in their stamp like any other
  (`demo_stamps.h`).
- **The game folder:** sets, caches and downloaded or imported demos live in the user data
  folder. A player's own `record` files stay where the game writes them, signed as today.
  Nothing else is written there. A downloaded demo is played from the user data folder, as board
  runs' demos are today.

## Engine and RE needs

| Need | Label | What |
|---|---|---|
| E1. Both robots from a Solo Co-op demo | `needs-game` (one recording), then `headless` | record a split-screen session with both robots moving, and check that slot 1's commands and each packet's second command info are there and read (RP2) |
| E2. A player held by a sequence | `needs-re` `os:both` | how the server marks a player frozen or under a camera view (`m_fFlags` bits, the view entity), read through the existing data-map getter (`EngineBridge::server_entity`), and that placing such a player is skipped. Documented in `docs/re/coop_campaign.md` (RP3) |
| E3. Coop progress for a hub visit | dropped | Starting points are course starts and levels only (decision of 2026-12-19), so nothing sets coop progress |
| E4. The level change | `needs-re` `os:both` | what sends the coop level change after the exit's both-robots trigger, so that a placed partner standing in the box counts, and that a `restart_level` in the hub keeps the session's partner (RP3) |
| E5. A fade for Catch up | `needs-re` `os:both`, required | how to fade the partner's model out and in (render alpha or render mode on a player) without changing what the game sends. Catch up has no other way to move without a pop (RP3) |

E1, E2, E4 and E5 come before the waves that use them. Every signature or field gets its note in
`docs/re/`, per AGENTS.md. The feature code stays OS-free; the engine getters work on both OSes,
with a linked `os:linux` port issue (RP3L).

## Part 2: fullgame boards from speedrun.com

The challenge mode browser has a Board tab for each chamber (#857, #1100). Part 2 gives the
Full game screen the same for speedrun.com's fullgame boards: browse a category's runs, watch one,
and, for coop, practise with one as the partner set. It reuses the challenge mode board's rows,
panel and watch flow, and it is useful on its own, before part 1 lands.

### What speedrun.com gives (read on 2026-12-19)

- **The API** ([A1], [A2]): REST v1 at `https://www.speedrun.com/api/v1`, read-only and
  anonymous, no key. Portal 2 is game `om1mw4d2` (abbreviation `portal_2`).
- **The fullgame categories** the client already has (`fullgame.h`) map to:

  | Client category | speedrun.com category | Variable = value |
  |---|---|---|
  | `sp` Single Player: No SLA | Single Player `jzd33ndn` | `9l7x7xzn` = `z196dyy1` (No SLA, the default) |
  | `sp_sla` Single Player: SLA | Single Player `jzd33ndn` | `9l7x7xzn` = `p12r4mdl` |
  | `coop_amc` Cooperative: All Main Courses | Cooperative Game `l9kv40kg` | `38dj54e8` = `mln3x8nq` (the default) |
  | `coop_any` Cooperative: Any% | Cooperative Game `l9kv40kg` | `38dj54e8` = `81074vpl` |
  | `coop_all` Cooperative: All Courses | Cooperative Game `l9kv40kg` | `38dj54e8` = `4lxwjer1` |
  | `solo` Solo Co-op | Solo Co-op `prkl4wdn` (miscellaneous) | none; filter `e8mqoden` Dual Control |

  Single Player also has a filter variable `r8rooe08` (Quicksaves). Chapters and courses are
  level boards and stay out of this part.
- **A board:** `/leaderboards/om1mw4d2/category/<cat>?var-<var>=<value>&top=<n>&embed=players`.
  `/runs?game=…&category=…&status=verified` mixes the coop subcategories, so the board endpoint
  is the one to use.
- **A run:** `id`, `weblink`, `times.primary_t` (seconds), `date`, `players` (a coop run is one
  run with both runners: a user with an id, or a guest by name), `videos.links[].uri`, and
  `comment`, free text. `splits` was empty on all 40 runs read. Which runner played which robot is
  written only in the comment ("Blue demos: … Orange demos: …"), so the client reads it from the
  demos themselves.
- **Demos are external links, never attached files.** Neither API v1 nor the site's own v2
  (`GetRun`) has a file or attachment field; the demo links are written into the run's
  `comment`. The rules allow only Google Drive and MediaFire for demos, zipped for MediaFire, and
  ask both partners of an AMC run in the top 50 for theirs [R2], [R4].
- **What could be downloaded** (the top 20 of AMC and of Single Player No SLA, checked by
  fetching each link's first bytes without a login):
  - AMC: 8 runs link every demo as one file (7 Google Drive, 1 Dropbox); 5 link one partner's
    as a file and the other's as a Drive folder; 7 link Drive folders only. None had no link.
  - Single Player: 10 files, 10 Drive folders, none missing.
  - Archives are mostly `.zip`, some `.rar` and `.7z`; folders hold loose `.dem` files named the
    way `sar_autorecord` names them, sometimes in `blue` and `orange` subfolders, often with VPKs
    beside them.
  - Google Drive: `drive.google.com/uc?export=download&id=<id>` redirects to
    `drive.usercontent.google.com/download?id=<id>&export=download`. Files over about 25 MB get
    a virus-scan warning page instead; adding `&confirm=t` returns the file. A public folder's
    files can be listed through `drive.google.com/embeddedfolderview?id=<id>` with no login, but
    that page is not an API and may change.
  - Dropbox: `?dl=1` returns the file.
- **Rate limit and terms** ([A3], [A1]): 100 requests a minute per IP; over it, HTTP 420. Clients
  should send a descriptive `User-Agent`, use `embed` and pages of up to 200. Answers carry
  `cache-control: public, max-age=300`. The data is licensed CC BY-NC 4.0, so the client names
  speedrun.com and the runners wherever it shows a board or a run. speedrun.com's own terms page
  couldn't be read by a tool; see "Still open".

### How the client uses it

- **One speedrun.com client** (FB1) on a worker thread, like `Leaderboard`: at most one request a
  second (far under the limit), a `User-Agent` naming the client and its version, answers cached
  in the user data folder (`cache/speedrun/`) for at least the 5 minutes the API asks, and never a
  request from the game thread or per frame. Offline, it shows the last cached board with a quiet
  note, as the challenge mode boards do.
- **Run demos** (FB2): from a run's comment, the client finds links to Google Drive files and
  folders, Dropbox and MediaFire, downloads them into `run_demos/<run id>/` in the user data
  folder, opens `.zip` archives with the zip reader the update check already has (moved to
  `util/`), keeps only `.dem` files, and sorts them by map and order from the demos themselves
  and by robot from the demo's own player. It never runs or opens anything else, never writes
  outside that folder, and caps the size of a download. A run whose demos are in a `.rar` or
  `.7z`, behind an unknown host, or missing, says so on its row ("Demos in a .rar: extract them
  and import the folder") and points to the fallbacks: an imported folder or your own demos.
- **Watch** (FB3, FB4): plays the run's demos in order, one after another, and comes back to
  the board at the end, as the challenge mode board's watch does for one demo.
- **The Board tab** (FB4): on the Full game screen, for the selected fullgame category, the
  challenge mode board's rows: place, runners (coop pairs in their robots' colours), time in the
  shared format, date, and a quiet mark for the demos (downloadable, link only, none) and the
  video. A row's actions are Watch, and for a coop category Practise with this run (shown once
  part 1's partner screen provides it, RP7).

## Tasks

Two open tasks never share a file. Where several tasks work in one folder, each names its own
files. Every task may append its own lines to the registration lists: `src/*/sources.cmake`,
the tests' CMake list, `src/core/feature_table.h`, the install calls in `src/core/client*.cpp`
(not `client_run.cpp`, which #1415 has) and ui_sandbox's sample list. Every task removes what it
makes obsolete in the same PR, updates the wiki pages that name a changed row or screen
(Practice-mode, Settings, Coop, Challenge-mode, Fullgame), and adds its decisions entry when the
maintainer decides something on the way. Every issue targets the `recorded-partner` branch.

Waves map to labels: wave A is `wave-1`, B `wave-2`, C `wave-3`. Wave A runs in parallel; a later
task needs the tasks it names merged into `recorded-partner`.

| Task | Issue | Wave | Depends on |
|---|---|---|---|
| RP1. Meeting points and both-robots logic from the maps | #1417 | A | none |
| RP2. Both robots from one demo | #1418 | A | none |
| RP3. Coop campaign engine needs (E2, E4, E5), Windows | #1419 | A | none |
| RP3L. Linux port of RP3 | #1423 | A | RP3 |
| RP4. Partner sets | #1424 | B | RP1, RP2 |
| RP5. The partner's clock: meeting points, dependencies, catch up, Strict | #1425 | B | RP1, RP3 |
| RP6. The full run session | #1427 | C | RP3, RP4, RP5 |
| RP7. The partner screen | #1430 | C | RP4, RP6, FB4 |
| RP8. Retry from a meeting point | #1428 | C | RP5 |
| RP9. Sync feedback | #1429 | C | RP5 |
| FB1. speedrun.com fullgame boards client | #1420 | A | none |
| FB2. A run's demos: find, download, unpack, sort | #1421 | A | none |
| FB3. Watch a list of demos in order | #1422 | A | none |
| FB4. Board tab on the Full game screen | #1426 | B | FB1, FB2, FB3 |

### Part 1, wave A

**RP1. Meeting points and both-robots logic from the maps** · `headless` `os:both` `area:triggers`
- **Goal:** for every AMC map (calibration, hub, courses 1 to 5) and every coop challenge mode
  chamber, list the meeting points and the both-robots logic. Each entry has its box, its kind
  (start, airlock, hub door, exit, sequence end, both-press), the output target and input that
  tells it was met, and the window of a both-press.
- **Scope:** `src/features/meetings/` (new, with `base/<map>.meetings.json`),
  `scripts/meetings_base.ps1` (new), `tests/test_meetings.cpp` (new),
  `docs/re/coop_meetings.md` (new).
- **Consumes / provides:** `demos::read_map_io` / `meetings::meetings_t`, `read_meetings(map)`.
- **Acceptance:**
  - Unit tests on entity-lump fixtures pass.
  - Every shipped file reads.
  - Lasers lists airlock 1 and the exit, and Fling Crushers lists its first door as a
    both-press with its window.
  - The doc lists all 45 levels and hub visits with their counts, and confirms or corrects the
    two claims from memory (the both-robots trigger class, how many maps are tightly coupled).
- **Verification:** `headless`. Map files are read from the player's game install, read-only;
  only the derived JSON is committed.

**RP2. Both robots from one demo** · `headless` `needs-game` (one recording) `os:both` `area:features`
- **Goal:**
  - Read both robots' commands and moments from a Solo Co-op split-screen demo (E1).
  - Read the other robot's moments, crouch, portals and presses from an online demo's entity
    updates, with the gaps marked.
  - Tell which robot a demo's recording player is.
- **Scope:** `src/features/demos/` (readers only), `tests/test_demo_robot_track.cpp` (new),
  `tests/test_demo_files.h` (append builders), `docs/re/demo_playback.md`.
- **Consumes / provides:** the demo readers / `demos::read_robot_track(data, robot)`,
  `demos::recording_robot(data)`.
- **Acceptance:**
  - Unit tests on built demos pass.
  - On a recorded Solo Co-op demo (local, not committed), both robots' paths match their
    `p2sr_status` positions within 1 unit.
  - On a board run's host demo, the guest's path matches the guest's own demo within 16 units
    outside the gaps.

**RP3. Coop campaign engine needs (E2, E4, E5)** · `needs-re` `needs-game` `os:windows` `area:engine` `area:coop`
- **Goal:** the getter for a frozen or camera-held player, the exit's level change with a placed
  partner (and `restart_level` in the hub keeping it), and a fade of a player's model.
- **Scope:** `src/engine/coop_campaign.*` (new), `src/engine/engine_bridge.*` (append getters),
  `src/engine/engine_signatures.h` (append), `src/engine/signatures_windows.cpp`,
  `docs/re/coop_campaign.md` (new), `tests/game/coop_campaign_*` (new).
- **Consumes / provides:** none / `EngineBridge::player_held`, `set_player_fade` (or a
  documented reason it can't be done, raised on the issue before going on, since Catch up needs
  it), and the level change event in `core/events.h` if it is new. A change to a frozen contract
  goes through a `contract` issue first.
- **Acceptance:**
  - Hidden game runs on Windows show the held state during the Calibration intro and a hub
    sequence.
  - A placed partner standing in an exit box with the runner lets the level change; a
    `restart_level` in the hub keeps the session.
  - The partner's model fades out and in over 0.3 s in a hidden run (logged alpha), and the
    game sends nothing new.
  - Nothing under the game folder changes: the test compares its file list before and after.

**RP3L. Linux port of RP3** · `needs-re` `needs-game` `os:linux` `area:engine`
- **Goal:** RP3's signatures and fields on Linux. Left for the Linux port owners, like the other
  Linux ports.
- **Scope:** `src/engine/signatures_linux.cpp` (RP3's entries), the Linux section of
  `docs/re/coop_campaign.md` (after RP3 merges).
- **Acceptance:** RP3's game tests pass on Linux.

### Part 1, wave B

**RP4. Partner sets** · `headless` `os:both` `area:features`
- **Goal:** the set model, `(map, visit)` keys, the track cache, and building a set from a folder
  of demos: order by the demos' maps and ticks, pair each robot's halves, find hub visits. The
  folder can be a downloaded run (`run_demos/<run id>/`), an imported folder, or the player's own
  Solo Co-op or practice demos. Preloading a whole set on the loader thread.
- **Scope:** `src/features/partner_sets/` (new), `tests/test_partner_sets.cpp` (new); its install
  appended in `src/core/client.cpp`.
- **Consumes / provides:** RP2's readers, RP1's meetings / `PartnerSets`, `track_t` with
  `arrive` and `meet` per meeting point and D1 to D4, `build_set(folder)`, `sets()`.
- **Acceptance:**
  - Unit tests: a folder of built demos makes the right ordered set; a folder with one robot's
    demos makes a host-only set with its gaps.
  - A cache is rebuilt when a demo changes.
  - `meet(m)` agrees with the recording's trigger output tick within 2 ticks on Lasers' WR
    demos.

**RP5. The partner's clock: meeting points, dependencies, catch up, Strict** · `needs-game` `os:both` `area:features`
- **Goal:** the anchor clock, waits at meeting points and D1 to D4, the dependency cue,
  re-anchoring when a meeting point is met, the exit box for tracks that end early, automatic
  Catch up with RP3's fade, Partner timing (Meeting points or Strict, the default), the
  partner's anchor and waits saved and loaded with any savestate, and the seams the session
  needs (placement off while held, a track per `(map, visit)`). Challenge mode chambers first,
  with board runs as one-level sets. Remove everything listed under "Removed".
- **Scope:**
  - `src/features/recorded_partner/`;
  - `src/features/practice_screen/` and `src/ui/screens/practice/practice.rml` (the partner
    rows only: the two rows go, Partner timing comes);
  - `tests/test_partner_gates.cpp` (replaced by `tests/test_partner_clock.cpp`);
  - `tests/game/partner_*` (the waiting and skipping tests go, `partner_meet_*` come);
  - the feature table's `recorded_partner` text (wording only);
  - `docs/recorded_partner.md` (rewrite the waiting parts), deleting
    `docs/recorded_partner_adaptive.md`;
  - the wiki's Practice-mode and Settings pages.
- **Consumes / provides:** RP1's meetings, RP3's held state and fade / `Replay` with
  `anchor()`, `set_anchor()`, `set_placed(bool)`, `load_track(map, visit)`, and meeting events.
- **Acceptance:** hidden game runs on Lasers and Laser Crusher, with the runner driven late in
  three ways:
  - held 5 s before airlock 1: the partner waits there, then plays every later step on the
    recording's time from the airlock (its exit arrival within 2 ticks of the recording's after
    the meeting);
  - its portals placed 2 s late: the partner waits only before the crossing;
  - a route that never opens a dependency: a cue after 10 s, no move through a closed door, and
    a catch up with the fade once the runner is in the next meeting point.
  - A test driving the runner early shows the countdown and no wait.
  - In Strict, the same late runs show no wait and the partner on the recording's clock.
  - A savestate loaded after a wait puts the partner on the saved anchor.

### Part 1, wave C

**RP6. The full run session** · `needs-game` `os:both` `area:features` `area:coop`
- **Goal:** a session that plays a partner set: start at Calibration (after the same coop reset
  as a Solo Co-op run), at a course's start or at any level in a course, as a Solo Co-op session
  on that level; preload the set (RP4); give each level that loads its track, keyed by hub visit;
  no placement while a player is held, lining up at the sequence's end; the Hub 5 skip; a course
  or level start ends at the course's last exit.
- **Scope:** `src/features/partner_session/` (new), `tests/game/amc_session_*` (new); its install
  appended in `src/core/client_engine.cpp`.
- **Consumes / provides:** RP3, RP4, RP5 / `PartnerSession::start(set, robot, start_point)`,
  `start_points(set)`.
- **Acceptance:**
  - Hidden runs starting at Doors, at Course 4's start and at Course 4's third level each start
    with the partner on its track.
  - A hidden run from Calibration through Hub visit 1 into Doors: the partner isn't placed during
    the intro, both reach each exit, and the levels change.
  - The Hub 5 skip keeps the partner.
  - A full Course 1 plays through its six levels with a driven runner and ends at its last exit.
  - Nothing under the game folder changes.

**RP7. The partner screen** · `headless` (ui_sandbox) `needs-game` `os:both` `area:ui`
- **Goal:** the Full run with a recorded partner screen: Partner set (downloaded speedrun.com
  runs, imported folders with an Import folder button, your own Solo Co-op and last practice
  session demos), You play, Start at, Partner timing, Start in practice. It opens from the Full
  game screen's coop categories and from the Board tab's Practise with this run (the actions FB4
  leaves for it).
- **Scope:** `src/features/partner_screen/` (new), `src/ui/screens/partner/` (new),
  `tools/ui_sandbox/sample_partner.*` (new), the wiki's Practice-mode and Fullgame pages; FB4's
  actions provided by an append in `src/core/client_menu.cpp`.
- **Consumes / provides:** RP4, RP6, FB4's actions / the screen.
- **Acceptance:**
  - ui_sandbox captures of the screen, self-reviewed against the other screens, with fades and
    no pops.
  - A hidden run picks a downloaded run's set and starts at Course 1's start with the partner on
    its track.
  - A run with no downloadable demos offers Import folder and your own demos.

**RP8. Retry from a meeting point** · `needs-game` `os:both` `area:features`
- **Goal:** an automatic instant savestate when a meeting point is met (both robots, #771); Retry
  from meeting point as a bind and a practice panel button; segment loops between meeting points.
- **Scope:** `src/features/practice/`, `src/features/pause/` and `src/ui/screens/pause/` (the
  practice panel's button only), `tests/game/meeting_retry*` (new), the wiki's Practice-mode page.
- **Consumes / provides:** RP5's meeting events and saved anchor / the bind and button.
- **Acceptance:**
  - A hidden run waits at airlock 1, retries from the level start's meeting point, and the
    partner waits again at the airlock.
  - A segment loop between two meeting points repeats.

**RP9. Sync feedback** · `headless` (ui_sandbox) `os:both` `area:ui`
- **Goal:** the meeting point pills, the countdown, the dependency waits, "Partner caught up",
  the finish panel's per-level waits, and meeting points as splits against the set's other
  robot.
- **Scope:** `src/features/hud/partner_sync.*` (new element), `src/features/cm/cm_finish*`,
  `src/ui/screens/cm_finish/`, `src/features/fullgame/fullgame_hud.*`,
  `tools/ui_sandbox/sample_cm_finish.*`, `tests/test_partner_sync.cpp` (new), the wiki's Timer
  and Coop pages.
- **Acceptance:**
  - ui_sandbox captures in the shared formats, with fades and no pops.
  - Unit tests for the deltas.

### Part 2, wave A

**FB1. speedrun.com fullgame boards client** · `headless` `os:both` `area:leaderboard`
- **Goal:** read speedrun.com's fullgame boards for the client's fullgame categories (the table
  above): a board's runs with their runners, times, dates, video links and comments, and one run
  by id. One worker thread, one request a second at most, a `User-Agent` with the client's
  version, answers cached in `cache/speedrun/` in the user data folder for at least 5 minutes,
  stale answers shown offline with a note.
- **Scope:** `src/features/speedrun/` (new), `tests/test_speedrun.cpp` (new, with recorded API
  answers).
- **Consumes / provides:** `os/http.h`, `util/json.h`, `util/job_queue.h` / `speedrun::Boards`
  with `board(category)`, `run(id)`, `take_result()`.
- **Acceptance:**
  - Unit tests on recorded answers: the AMC and No SLA boards parse with both coop runners,
    guests included; a 420 answer backs off; a cached board is used within its time and when
    offline.
  - No request runs on the game thread (a test transport counts them).

**FB2. A run's demos: find, download, unpack, sort** · `headless` `os:both` `area:leaderboard`
- **Goal:** from a run's comment, find its demo links (Google Drive files and folders, Dropbox,
  MediaFire); download them into `run_demos/<run id>/` in the user data folder; open `.zip`
  archives; keep only `.dem` files; sort them by map and order and by robot, read from the demos
  themselves; report what couldn't be fetched and why.
- **Scope:** `src/features/run_demos/` (new); `src/util/zip.*` (new: the update check's zip
  reader, moved); `src/features/update_check/update_package.cpp` (uses it);
  `tests/test_run_demos.cpp` (new).
- **Consumes / provides:** `os/http.h`, the demo readers / `run_demos::fetch(run)`, progress,
  cancel, and a result with the sorted demos or the reason.
- **Acceptance:**
  - Unit tests with a fake transport: a Drive file, a Drive file behind the virus-scan page, a
    Drive folder listing, a Dropbox link, a `.rar` (reported, not opened), an unknown host
    (reported, never fetched), a zip with a path outside its folder (refused), a download over
    the size cap (stopped).
  - Nothing is written outside `run_demos/<run id>/`.

**FB3. Watch a list of demos in order** · `needs-game` `os:both` `area:features`
- **Goal:** `boards::DemoWatch` plays a list of demos one after another, as one watch, and comes
  back to its screen after the last, or when the player leaves.
- **Scope:** `src/features/boards/demo_watch.*`, `tests/game/watch_demo_list*` (new).
- **Consumes / provides:** the game's demo playback / `DemoWatch::play_list(paths, title)`.
- **Acceptance:** a hidden run plays three of the client's own demos in order and comes back to
  the Demos screen once; leaving in the second stops the list.

### Part 2, wave B

**FB4. Board tab on the Full game screen** · `headless` (ui_sandbox) `needs-game` `os:both` `area:ui` `area:leaderboard`
- **Goal:** the Full game screen's Board tab for the selected fullgame category, with the
  challenge mode board's rows and panel: place, runners, time, date, demos and video marks, a
  "From speedrun.com" credit and a link to the run. Watch downloads the run's demos (FB2) and
  plays them in order (FB3). For coop categories, two actions for part 1: Practise with this run
  and Practise with a recorded partner, shown only when the client provides them.
- **Scope:** `src/features/fullgame_screen/`, `src/ui/screens/fullgame/`,
  `src/features/boards/board_panel.*`, `tools/ui_sandbox/sample_fullgame.*`,
  `tests/game/fullgame_board*` (new), the wiki's Fullgame page; its wiring appended in
  `src/core/client_screens.cpp`.
- **Consumes / provides:** FB1, FB2, FB3, the board panel / the tab, and the two optional actions
  in `fullgame_actions_t`.
- **Acceptance:**
  - ui_sandbox captures of the tab for AMC and No SLA, self-reviewed against the challenge mode
    board, with fades and no pops.
  - A hidden run opens the AMC board and watches a run with downloadable demos.
  - A run without downloadable demos says why on its row.

## Decisions on the open questions (2026-12-19)

1. **Wait for me and Skip ahead to me** go. Partner timing has Meeting points and Strict, where the
   partner ignores the runner and plays its recording on its own time. Strict is the default
   for now (decisions.md, "Strict is the default Partner timing").
2. **Catch up** is automatic only, with no bind or button, and happens only at meeting points,
   with a fade and never a pop.
3. **Partner sources:**
   - AMC sets come from speedrun.com: the client downloads a run's demos by itself (part 2).
   - In-game fullgame boards for single player and coop fullgame categories, like the challenge
     mode boards: browse runs, then practise with a coop run as the partner set, or watch it.
   - Challenge mode keeps a board run per chamber, as today.
   - When a run's demos can't be downloaded: an imported folder, or your own Solo Co-op demos.
   - Downloaded demos live in the user data folder, never the game folder.
   - Sharing demos over the coop link was not asked for and isn't planned.
4. **Starting points:** Calibration, a course's start, or any level in a course; never the
   middle of the hub. So nothing sets coop progress, and E3 is dropped.
5. **Branch:** the work goes on `recorded-partner`, made from main, and merges after the
   maintainer has tried it.
6. **The two claims from memory** stay for RP1 to confirm.

### Still open (not blocking)

- **speedrun.com's terms of use** couldn't be read by a tool (the page renders in a browser
  only). The API documentation allows anonymous reads within the rate limit, and the data is CC
  BY-NC 4.0, so the client credits speedrun.com and the runners. The maintainer may want to
  read the terms once in a browser; nothing here depends on more than the API's own
  documentation.
- **`.rar` and `.7z` archives** aren't opened: there is no reader in the client, and vendoring
  one needs its own issue (and a licence check: unrar's licence isn't GPL compatible). Such runs
  use the fallbacks for now.
- **Google Drive folders** are listed through a page that isn't an API. If it changes, those runs
  fall back to an imported folder until FB2 is updated.

## Sources

- [S] speedrun.com categories, API: https://www.speedrun.com/api/v1/games/portal_2/categories.
  The rules page and the forum threads "Best way to practice Coop" and "How to set up Solo
  Co-op" refused automated reads.
- [A1] https://github.com/speedruncomorg/api (README: read-only, anonymous; CC BY-NC 4.0)
- [A2] https://www.speedrun.com/api/v1/games/om1mw4d2,
  `/games/om1mw4d2/categories`, `/categories/<id>/variables`, `/leaderboards/om1mw4d2/category/<id>`,
  `/runs/<id>`, and the v2 `GetRun`
- [A3] https://raw.githubusercontent.com/speedruncomorg/api/master/throttling.md
- [R1] https://raw.githubusercontent.com/p2sr/rules/main/content/index/06_games/00_portal-2.md
- [R2] https://rules.portal2.sr/ and
  https://raw.githubusercontent.com/p2sr/rules/main/content/index/06_games/00_portal-2.cats
- [R3] https://raw.githubusercontent.com/p2sr/rules/main/content/index/04_timing.md
- [R4] https://github.com/p2sr/rules/blob/main/content/index/05_proof-standards.md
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

# Recorded partner for a full coop run: plan

**Superseded on 2026-12-21 for how the partner plays** by
[partner-body-plan.md](partner-body-plan.md): "The design: adaptive timing" up to and including
"Review after hand play", and the tasks RP1, RP5 and AT1 to AT9, are history. **Not planned for
now** (2026-12-21): the full run (AMC) with a recorded partner, so the full run session, partner
sets and the coop campaign's engine needs (RP3, RP3L, RP4, RP6, RP7) are history too. Still
current here: part 2. PB7 deletes the superseded sections.

Status: approved by the maintainer on 2026-12-19, with the answers in "Decisions on the open
questions" below. On 2026-12-20 the maintainer rejected the meeting point clock: the partner's
timing now adapts to what its run really depended on ("The design: adaptive timing", tasks AT1
to AT5). The work goes on the `recorded-partner` branch and merges to main after the
maintainer has tried it, as viewsnaps did. It has two parts, each with its own issues (see
"Tasks"):
- **Part 1, the recorded partner** (RP1 to RP9, AT1 to AT9): adaptive timing from the
  recording's links, meeting points as the map's joins, partner sets and a full AMC practice
  session. It replaces the waiting and skipping in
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
where the run doesn't depend on the runner, it waits where its next move needs the runner's part
or the game makes both robots meet, it keeps what the runner still needs, and it never runs
through a door that isn't open. The runner can start at any level, retry any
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

## The design: adaptive timing

Decided on 2026-12-20 (decisions.md, "Partner timing adapts to real dependencies"). It replaces
the meeting point clock of RP5 (#1425, #1440) and the D1 to D4 waits. Strict stays as the
second choice, renamed Exact playback ("Settings"). Tasks AT1
to AT6 built it. AT7 to AT9 correct its holds, its slow-down and its tests, after the review of
2026-12-20 ("Review after hand play"); where a rule below says AT7 or AT9, the code follows it
once that task is merged.

**In short:**
- The partner plays its track on its recorded time. It is never stopped because of where it is.
- It stops only at a **link**: a moment where, in the recording, one robot used something the
  other one made. Links are read from the recording of both robots, once, when the track is
  built. Each link has one **block tick**, the last safe moment before the partner would use
  the thing (or would take away what the runner still needs).
- At a block tick the partner looks at **our game's state**, not at remembered events: are the
  runner's portals where they serve, is the door open, is the cube there, has the runner gone
  through. If yes, it plays on. If no, it stands there.
- The partner never re-enacts the recording's own standing around for its old partner while it
  is late: once the link is free, a stretch of loitering before a block tick is skipped, but
  only as far as the recording's own time. On time, it loiters as recorded.
- This is the **Adapts to you** choice of Partner timing, the default. A runner who plays the
  recording's half on time sees the recording's partner tick for tick, because no link ever
  blocks. The other choice, **Exact playback**, never looks at links at all ("Settings").
  Meeting points as a mode goes.
- Meeting points stay as the map's facts: they give the join links, the
  sync pills and splits, and the places Catch up goes to.

### Why the meeting point clock was wrong

Two failures, both read from the code and the world record demos (`board_<id>.dem`):

- **Laser Crusher** (orange 156179, blue 156180; run start 384). Orange enters the team door's
  box at tick 868. At 876, standing in the box, it shoots orange portal 2 at (1920 -1376 56).
  Blue comes through orange's portals at 884 and is in the box at 885; the door opens at 885.
  The old clock stopped orange at `arrive` (868) until the meeting was met. So orange never
  got to 876, blue had no portal to come through, and the meeting was never met. The cause is
  the rule itself: it froze the partner at a place, before things it did there that the runner
  needed.
- **Flings** (orange 131850, blue 131849; run start 331). Orange goes through blue's portals at
  928: in at blue portal 2 (placed 893 at (-64 -155 184)), out at blue portal 1 (placed 921 at
  (318 -384 704)). The old wait ended only on a `portal_placed` event whose portal number
  equalled the recording's (`opens`, `event.m_portal + 1 == gate.m_portal`) and whose place
  `serves` the recording's. So a runner who shot the same two walls with the other button of
  the portal gun was never heard, and a portal that already stood there before the event
  listener looked (after a restart of the waits, a retry or a loaded savestate) was never seen.
  The recording's entry is the secondary portal, which a runner often shoots as the primary.
  The causes are in the rule: it matched a colour the game doesn't care about, and it latched
  events where it should have read the state.

### Alternatives

| Option | Verdict |
|---|---|
| Inputs alone, on the run's clock (#797 to #853) | rejected: drifts within seconds (#1108, #1129) |
| Placement on one clock, no waits (the old Strict) | kept as the base of playback and as the **Exact playback** choice: a runner who wants to learn the recording's own timing needs a partner that never moves from it |
| Guessed holds and skips on one shifted clock (#955) | rejected: per-map rules, piled-up lateness |
| Waits at the map's meeting points plus D1 to D4 (RP5) | **rejected** on 2026-12-20: it stops the partner at places, so it can stop it before something the runner needs (Laser Crusher), and its matches were events and colours (Flings) |
| A script per map | rejected: an author per map |
| Links from the recording's own cause and effect, checked against the game's state (**chosen**) | no per-map data beyond the meetings files, no deadlock by construction (below) |
| A general time warp (the partner faster or slower between links) | rejected: nothing needs it. A recorded partner can't honestly be faster than its run, and a slower one only makes the runner wait. The two cases that matter are covered: standing at a block tick, and skipping the recording's loitering |

### Words

- **Track tick:** a tick of the partner's recording (the server's tick in the run).
- **Server tick:** a tick of our game.
- **Outcome:** something the partner did to the world in the recording (`partner_outcome_t`:
  press, release, use, pickup, drop, portal). Outcomes land in our game as today (#1004).
- **Production:** something a robot makes that the other can use: a portal pair, a pressed
  button, an open gate, an object in a place, its own body in a place.
- **Consumption:** the moment the other robot uses it.
- **Gate:** a door, fizzler or moving part the demos saw change (`demos::gate_t`).
- **Join:** a meeting point of the map (`meetings::meeting_t`): airlock, exit, hub door,
  sequence end.
- **Grounded tick:** a moment of the partner's track where it stands or lands:
  `|velocity.z| <= standing_speed`, or the velocity's z of the moment before is below 0 and
  this one's is 0 or more (a bunny hop's landing between two moments). Velocities come from
  `moment_velocity`.

### Links

A link is found offline and never changes. Every link has:

| Field | Meaning |
|---|---|
| `m_kind` | portal, gate, join, press, object, contact, carrier |
| `m_side` | `wait`: the runner made it, the partner uses it. `hold`: the partner made it, the runner uses it, and the partner would end it. `ready`: the partner makes something that ends by itself |
| `m_made` | track tick the production was complete in the recording (`p`) |
| `m_used` | track tick of the consumption in the recording (`c` for a wait; the runner's first use `k` for a hold or ready) |
| `m_end` | hold only: the track tick the partner ends its production (`e`) |
| `m_block` | the block tick (`b`); -1 for a committed link (below) |
| `m_loiter` | first tick of the loitering before `b`; `b` when there is none |
| `m_lag` | server ticks the live event must be old before `b` may play |

**The block tick** is `block_tick(limit)`: the last grounded tick `t` with `lo <= t < limit`,
where `lo` is one past the partner's last outcome before `limit`. `limit` is `c` for a wait and
the partner's own outcome for ready and press. For a hold it is the partner's **act that ends
the production** (AT7), not `e`, the tick the demo shows it ended: for a portal or carrier pair
ended by a new shot, the command tick of that shot (the last press of the closing portal's
button in the partner's commands in `[e - outcome_early - shot_span, e]`); otherwise, and for a
gate hold, `e - outcome_early`. The demo shows the end a packet after the act, and in our game
the outcome lands up to `outcome_early` before `e`: a block tick between the act and `e` stands
the partner just after it ended what it holds, for good (Vertical Flings, 865 against the shot
at 864, "Review after hand play").
- It is the latest safe place: the partner has done everything it did before the consumption,
  and it stands on ground.
- **Committed:** when there is no grounded tick in that range, the recorded partner was already
  in the air, past its last own action, when the production came (a blind timed trick).
  `m_block` is -1: the partner doesn't wait, as a real partner who has jumped can't. If the
  link isn't free at `c`, it is counted as missed (feedback) and the placed partner plays on.
- **Committed, too:** a portal or carrier wait, or a gate wait on a moving part, a projector or
  a door, whose block tick comes more than `outcome_late` (a guest's packet step, 6) before `p`. The
  partner was in the air from `b` to `c` (`b` is the last grounded tick before `c`) and left the
  ground before the runner's portals stood, trusting them to come in time: it was in the air when the production came. Standing at `b`
  would make it late by `p - b` behind a runner on time, every time (#1516). Bridge Repulsion's
  orange is in the air from 613 for blue's portal of 649 and through it at 658; standing at its
  block put it 12 ticks late, and blue's pair was gone when it reached the bridge at 676.
  Cooperative Bridges' blue leaves the ground at 768 for orange's pair of 790; as the runner of
  a test drive it stood there, came late to orange's bridges, and orange's holds waited for
  uses that came too late. Within a packet step (Bridge Testing's orange: ground at 1702,
  blue's portal 1703) the moments can't say which came first, and the partner waits. A gate
  wait on a moving part or a bridge is the same jump: Propulsion Retrieval's orange leaves the
  ground at 832 over the panels blue's button turns, which move at 864 and catch it at 882.
  Standing at 832 made the driven runner 35 ticks late, the panels turned under it and their hurt
  trigger killed it. A door is the same (#1541): Turret Walls' orange leaves the ground at 1352
  over the turrets toward `@exit_door`, which opens at 1361; standing at 1352 held it 8 ticks behind
  a runner exactly on time. A fizzler wait keeps its block.
- **A hold is never committed (AT7).** A hold with no grounded tick between the runner's use
  and the limit is not a link: the recorded partner was in the air until it ended the thing, so
  there is nothing to hold and nothing to report. (As a committed link it could only show
  "Partner didn't wait for you to come through", and did so on world record pace: Vertical
  Flings, the trip at 793.)
- **Why no deadlock.** A blocked partner stands at the earliest unfree link's `b`. Every
  outcome of its recording before that link's consumption is at or before `b`, so it has
  happened in our game. Whatever the recording's runner needed from the partner before making
  its production is therefore there. And a hold never blocks before the partner's last outcome
  ahead of `e`, nor after the act that ends it (AT7). So a runner who plays the recording's route can always make the next thing. A
  runner on another route is the Catch up case.

**Loitering:** `m_loiter` is the earliest tick `s >= lo` such that the partner's place stays
within `loiter_reach` (32, a hull's width) of its place at `b` for all of `[s, b]`.

**Lag** says how old the live event must be:
- wait on a gate or join: `min(max(b - p, 0), settle_cap)`. The recorded partner moved on
  `b - p` ticks after the gate opened; a door needs time to swing. The cap (60 ticks) bounds the
  case where the recorded partner came long after the opening.
- wait on a portal, object or contact, and ready: 0.
- hold (AT7): a hold is free when the runner's use is over, and never later than the recording
  had it. A portal trip has no length, so a portal hold has lag 0 and counts trips instead: it
  is free once the runner has made `m_uses` trips through the pair, the number the recording's
  runner made up to `b` (one nearly everywhere; two on Bridge Testing when `b` is after the
  second). A gate or carrier hold's use lasts (a doorway crossed, a bridge walked), and the game
  doesn't say when it is over: its lag is `b - k`, the recording's own margin from the use's
  start to the partner's last standing place.
  Before AT7 the lag was `e - k` for every hold. The block tick is before `e`, so that held the
  partner `e - b` ticks at its block behind a runner exactly on time, and as long after a late
  runner's use (Flings: the partner came in 21 ticks behind a runner exactly on the record).

#### The kinds, how each is found, and how it is checked live

"Runner" below is the other robot of the recording when found, and our player when checked.
All positions are feet; a hull is 32 wide (`hull_half` 16) and `hull_height` 72 tall.

**1. Portal, wait** (the partner goes through the runner's portals).
- *Found:* a step of the partner's moments faster than `fastest` per tick, from within
  `gate_reach` of one of the runner's open portal gates (entry) to within `gate_reach` of
  another of the runner's (exit), `entry != exit` (today's #965 check). `p` is the later of
  the two gates' `m_open`, `c` the step's first tick. One link holds both gates.
- *Live:* read the runner's two `prop_portal`s (`linked_portal` for portal 1 and 2 of its slot,
  then `server_entity`). The link's production is there when both are placed and, for one of
  the two ways to pair them, one `serves` the entry gate and the other the exit gate.
  `serves` is today's: within `portal_surface_reach` of the recording's plane, the centres less
  than `portal_width` apart across and `portal_height` apart up and down (decision of
  2026-12-19, #1464). **Which of the two portals is which doesn't matter**, and it is the
  state that counts: a portal shot long before is there, a portal moved away is not.
  A link of one portal (kind 11's wait before the partner's sprayer press) needs that one alone.
- *Why this is right in general:* the placed partner walks its own path. What it needs is a
  linked pair of the runner's with an opening over each end of its crossing. The game links a
  pair by owner, not by colour.

**2. Portal, hold** (the runner goes through the partner's portals).
- *Found:* the same step test on the runner's moments against the partner's portal gates.
  `k` is the first such step for that placement of the pair. `e` is the earlier `m_close` of
  the two gates after `k` (a new shot, a fizzler it walks through, anything). No close, no
  link. Later trips through the same placement add no link; those up to `b` are counted in
  `m_uses` (AT7).
- *Live:* from the tick the partner's pair stands in our game, watch the runner's position:
  a step faster than `fastest` from within `gate_reach` of one of the partner's live portals
  to within `gate_reach` of the other is a use; the `m_uses`th frees the link on that tick.

**3. Gate, wait** (a door, fizzler or moving part on the partner's path).
- *Found:* for each opening of a gate after the run's start (`m_open > run_start`): `c` is the
  first tick at or after `m_open` the partner's hull meets the gate. The gate's volume is its
  map box when the map's entity of that name is a brush (`map_io_entity_t::m_box`), else the
  ball of `gate_reach` (128, a test chamber door's width) around `m_position`. A fizzler also
  stops the partner's portal shot: `c` is the shot's command tick when that is earlier, the
  fizzler was off then, and the straight line from its eye to where the portal went crosses a
  brush of the fizzler's name. Its lag is 1: a fizzler has no swing. No such tick, no link.
  - Not a link when a join's met input leads to the gate in the map's outputs (the join link
    covers it).
  - Not a link when the partner opened it itself. *Who opened it* is the **last activation
    before `m_open`** among the gate's sources. The sources are every button and every trigger
    with a box from which the map's outputs lead to the gate, through any inputs
    (`buttons_behind`, widened to triggers; a visited list, the same `max_depth`). A button's
    activation is its `press_change_t` going down, the runner's when it is in the runner's
    robot track's presses, the partner's when a partner outcome names it. A trigger's is the
    first tick a robot's hull is in its box. Ticks within `outcome_late` of each other count
    as the same moment, and the runner's wins a tie.
  - A gate with sources but none activated, or with no button or trigger behind it at all (a
    laser catcher, a timer), is a link: nobody's body or press opens it, so waiting for its
    state can't block the partner from its own part.
- *Live:* the gate's own state, the same way the demo saw it. Our entity is the one at the
  recording's index when its name matches, else the one of that name (looked up once a level).
  - door: `EngineBridge::server_entity_field( index, "m_nSequence" )` is one of the values the
    recording's door had from `m_open` until it closed or, when later, until `c`: the partner went
    through, so it was open. A door's open animation can go on to an open idle that the demo
    reader takes for its closing (Propulsion Crushers' `@exit_door`: 1 at 1202, 2 at 1310, blue
    through at 1381; standing for 1 alone, the drive stood for good);
  - fizzler: `m_bDisabled` is 1;
  - moving part: it has left its rest place (today's `watched_t`);
  - bridge, funnel or laser projector (`CBaseProjector` and its children): `m_bEnabled` is the
    value the recording's had; gel sprayer (`CPaintSprayer`): `m_bActive` likewise. Both are
    networked, so `demos::gates_from` reads them like a fizzler's `m_bDisabled`. For these two
    `c` is the first tick the partner uses what they make: stands on the bridge or rides the
    funnel (kind 10's test, without a portal), or makes a gel move (kind 11).
- *Why:* the rule is "never pass a gate our game hasn't opened", and it reads what the gate
  is, not which input a map happened to use (`opens`' name list goes).

**4. Gate, hold** (the runner passes a gate the partner holds open).
- *Found:* a partner `press` outcome at `q` whose button comes up again with a partner
  `release` or `pickup` outcome (within `outcome_late` of the button's up change) at `e`; a
  gate the button leads to that opened in `[q, e]`; the runner's hull meets that gate at
  `k` in `[q, e]`.
- *Live:* the runner's hull meets the same gate volume.

**5. Gate, ready** (the partner opens something that closes by itself).
- *Found:* a partner `use` outcome at `q`; a gate it leads to that opened within `settle_cap`
  after `q` and closed again at a tick with no partner outcome within `outcome_late`; the
  runner's hull met the gate at `k` while it was open. The block tick is before `q`.
- *Live:* the runner is no farther from the gate's `m_position` than the recording's runner
  was at `q`, plus `hull_half`.
- *Why:* a real partner presses a timed button when the other is in place, not on a clock.

**6. Join, wait** (airlock, hub door, sequence end, exit).
- *Found:* for each `track_meeting_t` (unchanged: `m_arrive`, `m_meet`): `p = m_meet`; `c` is
  the first tick after `m_meet` the partner is out of its box, or one past the track's end.
  When earlier, `c` is the first tick from the meet (and the door's opening) on that the
  partner's hull meets a door the join's met input leads to (kind 3's volume), provided it
  stood on ground in the box before that (#1546). A box ends at its door, and the hull is in
  the box until it is a half width past it: Cooperative Polarity's `team_door` box ends at
  y -1808, where `@exit_door` stands, and the box's last grounded tick (820, feet at y -1816)
  stood orange halfway through the closed door whenever the player came late. With the door,
  `c` is 769 and `b` 766, in the box, clear of the door.
  `b` is the last grounded tick in `[max(lo, m_arrive), c)`, so the partner stands **inside**
  the box, after everything it did there and before its door. An exit's `b` is the track's last
  tick (a track that ends at the flags stands in the exit box as today, `m_placed`).
- *Live:* the meeting's `m_target` got `m_input` (the `entity_input` event) since the level
  started. This one is an event because it happens once; it is kept with savestates.

**7. Press, wait** (the partner's part of a press that needs every robot's).
- *Found:* a **press group** is a logic entity that fires only when all its inputs are true
  (`logic_coop_manager`, `logic_branch_listener`) with the buttons whose outputs set those
  inputs true and false again. RP1 lists each as a `both_press` meeting with every button in
  `presses` (two or more), and twin levers stay (`press_pairs`). A link is a partner press of
  a group button at `q` when the group fired at or after `q` and the recording's runner
  pressed another of its buttons. The block tick is before `q`. Buttons are told apart by entity
  and place, not name (Buttons' four are all `race_buttons`); the runner's is its last one down at
  `q`, else its first after. A press lasts as long as the group's window, or the button's own
  `Delay` when the group has none.
- *Live:* when the recording's runner had its button down at `q`: free while our logic has
  heard the runner's part and not its undoing (today's D3). A listener without a name is heard
  by the branch the runner's button sets (`SetValue` 1, undone by 0). When the recording's runner
  pressed after `b` (the partner goes first and the button comes up on a timer): free when
  the runner is no farther from that next button of its own than the recording's runner was
  at `b`, plus `hull_half` (kind 5's rule); twin levers take the distance at `q`. No window is tuned: the map's own timers decide
  whether the group fires.

**8. Object, wait** (the partner takes what the runner or the world brought).
- *Found and live:* as today (D4): an object the runner carried last before the partner's
  pickup; free when our object is within `match_reach` of the recording's place. Catches of
  objects on the world's clock (`flight_start`, #1032) stay as they are.
- *Found, brought by the world:* an object no runner carried that moved on its own before the
  pickup (`m_coming`) and isn't a catch, and that came within `match_reach` of where the partner
  took it at least `catch_lead` (30) ticks before. `p` is that tick; live as above. A dropper on
  a timer from the map's spawn runs on our game's clock, which is off the run's by how long each
  game took to load: Catapult Catch's cube lay at the dropper's foot from the run's 507, in a
  test drive about 60 ticks later. Without the wait orange grabbed the cube still falling in the
  dropper, which the dropper then dissolved; with it, it waits for the cube as a player does
  (51 ticks in a test drive) and picks it up. One still falling into the
  partner's hands (Propulsion Retrieval's at 1000) comes within reach later than that and stays
  a pickup put in place (#1009).

**9. Contact** (one robot stands on the other, or they meet in the air).
- *Found, standing:* the demo's own `m_hGroundEntity` of a robot is the other robot (networked
  for both players in either demo; no geometry is guessed).
  - partner on runner, wait: `c` is the first tick of the stretch; live: the runner is within
    `hull_half` across and `hull_half` up or down of the recording's runner at `c`.
  - runner on partner, hold: `k` is the stretch's first tick, `e` the first tick after it the
    partner is more than `hull_half` from where it stood; live: the same test between our two
    robots.
- *Found, a bump:* a stretch of ticks where the two hulls touch (under `hull_half * 2` apart on
  both axes across, under `hull_height` up or down) while the partner has no ground entity and
  no funnel (`m_hTractorBeam`). `c` is the stretch's first tick, and the block tick is the
  last grounded tick before it, so the partner never stops in the air.
  - *Live:* the runner is no farther from the recording's runner's place at `c` than the
    recording's runner was at the block tick, plus `hull_half` (the ready rule of kind 5: the
    partner starts its jump or fling when the runner is as far along its own as it was).
  - Every touch in the air is a link, whether or not it changed the partner's flight: the
    recording can't tell a bump that carried the partner from one that didn't, and waiting for
    the runner to be in place is right in both cases.
- Two robots walking side by side touch on the ground with neither standing on the other:
  not a link. That includes a strafe pressed against the other robot: the placed partner
  plays it on its recorded path whether or not the player is there, so its run doesn't need
  the player for it (Cooperative Polarity's orange walks through `@exit_door` from 795 to 851
  pressed against blue's side, 32 units apart, both on the world; #1546). A partner standing on
  the runner does need it, and waits for it there, as above.

**10. Carrier** (a light bridge or funnel through a robot's portals that the other stands on
or rides). AT5 adds it; nothing else depends on it.
- *Found:* all from networked fields, no boxes. A robot **uses** a bridge on a tick its
  `m_hGroundEntity` is a `CProjectedWallEntity`, and a funnel on a tick its `m_hTractorBeam`
  is a `CTrigger_TractorBeam` that a `CProjectedTractorBeamEntity` names in
  `m_hTractorBeamTrigger`. The projected entity's `m_hSourcePortal` is the portal it comes
  out of (none for the stretch from the projector itself). The carrier is the other robot's
  when that portal is one of the other robot's.
  - wait (the partner on the runner's): `p` is the later `m_open` of the runner's two portal
    gates, `c` the first tick of the use.
  - hold (the runner on the partner's): `k` is the first tick of the runner's use for that
    placement of the pair, `e` the earlier `m_close` of the partner's two gates after `k`. No
    close, no link.
- *Live:* wait: as kind 1 with those two gates (a linked pair of the runner's serving both
  places, either colour); lag as for a gate, since a bridge takes time to reach. Hold: the
  runner's ground entity is a projected bridge, or its funnel a projected funnel's, whose
  `m_hSourcePortal` is one of the partner's live portals (`server_entity_field`).

**11. Gel** (the partner's move needs gel that the runner brought). AT6 adds it.
- *What is certain.* Gel reaches a surface from a sprayer, straight or through portals. A
  sprayer a robot switches is a gate (kind 3, `m_bActive`). Gel through the partner's own
  portals needs nothing: the placed partner's portals are real in our game. What is left is
  gel the runner's portals carried.
- *Found:* a **gel move** of the partner, in a map with an `info_paint_sprayer`:
  - speed gel: six or more moments in a row on the ground (`m_hGroundEntity` set, not a
    robot, no funnel) with the speed across above 280 and not falling (by more than 4).
    `c` is the stretch's first moment, the place the feet there.
  - bounce gel, made exact in AT6: between two moments `a` and `c` at most 4 ticks apart,
    the speed up is at most 4 at `a` and above 150 at `c`, and `c`'s is 150 or more above the
    highest of the moments in the 5 ticks before; no portal trip from 3 ticks before `a` to 1
    after `c`, no funnel, not in a `trigger_catapult` or `trigger_push` box, not standing on
    the other robot at `a`; the jump key in the last 3 moments only with a rise of 300 or
    more (a jump alone is 222, a jump off bounce gel goes higher); then 2 or more moments
    within 8 ticks off the ground, rising, and slowing by 5 to 15 a tick (gravity, 10), the
    first of them allowed to rise still (a moment's velocity is from the moments around it,
    so a bounce between two shows in both: Come Along 904). The
    place is the feet at `a`. The false gains it rules out, named from the demos:
    - a step up a ledge: 4 or 8 units in a tick (a gain of 240 or 480) with the robot still
      on the ground: the flight after rules it out.
    - a robot standing up in the air: its feet drop 18 units for one moment, which reads as
      a fall then a gain of about 530 (Multifling 1510, Infinifling 788, Catapult 2 1418,
      Turret Ball 750, Crazy Box 1135, Rat Maze 1145): measured against the fastest of the
      5 ticks before, not the last moment, it isn't a gain.
    - a guest's frozen moments at a map's end (0 to 300, then 0 with no ground): the flight.
    Over the 94 demos of a full run and every chamber's world record board demos (both
    robots) it fires only in gel chambers: Paint Come Along 904, Paint Redirect 829 (blue) and
    860 (orange), Long Jump Intro 1475, Bridge Gels (139238) 822. The speed rule fires only in the three speed
    gel chambers. A wall bounce (sideways) is not found, so it gets no link.
- *Source* (#1521): the gel a runner brings doesn't land where the recording's did. In Vault
  Entrance the driven runner switched the sprayer on and placed its pair within 5 units of the
  WR's, and no gel came to the partner's place or its path; Propulsion Retrieval was the same.
  Gel blobs don't land the same way twice, so the link waits on what brought the gel: the last
  sprayer of the move's gel (the map's `PaintType`, bounce when unset) switched on before `c`
  (kind 3 gate, `m_bActive`), and the runner's portal in its stream while it ran (ahead of the
  sprayer, within `gate_reach` of the line its `angles` aim along; the last one placed before the
  sprayer stopped or `c`) with that portal's pair then. `p` is when the last of them stood; the
  lag is as for a gate. Read from the world record demos: Vault Entrance blue, `paint_speed_2`
  (on 1788) down into orange's floor portal and out of its wall portal; Propulsion Retrieval
  blue, `paint_sprayer2` (on 672) into orange's floor portal, out of its wall portal (727), then
  through blue's own pair; Propulsion Crushers blue, `paint_sprayer1` through blue's own
  portals: the sprayer alone. Gel through the partner's own portals needs nothing more.
- *The partner's own press* (#1521): in both Vault Entrance and Propulsion Retrieval blue
  presses the sprayer's unnamed `prop_under_button` with its `use` key (the game state's
  buttons show it at 1748 and 633, the button's `press` sequence starts at 1749 and 634; in
  Vault Entrance through orange's portals, one by blue and one beside the button). The press
  wasn't a partner outcome because the demo reader dropped every unnamed button: it reads them
  all now (`read_presses`), so they are presses of both robots like any other (`same_button`
  tells an unnamed one by its place). The button calls `OnPressed` when its press animation
  ends, about 39 ticks later (REA, server.dll: `Use` presses only for a player, the press
  keeps that player as the activator). When the partner's press or use of a button leading to
  the gel link's sprayer comes up to `settle_cap` before the sprayer came on, a **kind 1 wait
  on one portal** stands before it: the runner's portal of the stream's pair placed first,
  alone (`m_gates[ 1 ]` empty; live, either of the runner's portals serving it). The sprayer
  runs for a while only, so pressed before the runner got that far its gel misses the pair for
  good. It isn't committed when the partner is in the air (it doesn't fly into it): Retrieval's
  blue hops and presses in the air, so it stands at its last landing, 612.
  *How long it may wait* (#1531): the press doesn't need the portal, only that the pair stands
  while the sprayer runs. The map stops the sprayer on a timer after the press: Retrieval's
  button starts `paint_sprayer2` and stops it 2.5 s later (on 672 to 822 in the recording),
  Vault Entrance's `relay_paint_start_2` 1.3 s later (1788 to 1866). The recording's `m_close`
  is that timer, so a sprayer that never stops gets no wait. When the recording's portal came
  after the block (Retrieval: 635 against 612, which would hold the partner 23 ticks behind an
  on-time runner), the link is free too once the runner stands within `path_reach` (64) of its
  recorded place at the block minus half of what the stream outlasted the pair
  (`( m_close - p ) / 2`, Retrieval (822 - 727) / 2 = 47: its place at 565). It is the
  runner's place on its path, not its distance to the portal, which it shoots from afar
  (Retrieval's orange walks away from it). The link is kept once free and watched from the
  start, since the runner passes that place long before the block. Vault Entrance's portal
  came at the block, so it waits on the portal alone, which costs an on-time runner nothing.
  Measured with the runner held 300 ticks: in Vault Entrance from 1739, blue stood 231 ticks
  and the run finished. In Retrieval from 532 (150 into the run), blue stood 168 and the run
  finished. Held from 622 (240 into the run, after the runner's place at 565 and 10 ticks
  after blue's block), blue sprays before the pair and stands at the gel link for good. No
  rule can catch that runner without costing an on-time one: at the block the two are alike.
  An unnamed button's outcome is listened for and done for the partner like a named one:
  `find_script` takes ours at the run's index (a map's entity has the same one in every game
  of it) when it stands where the run's did.
- *Live:* the source ran: our sprayer's `m_bActive` set (`server_entity_field`) while the
  runner's live pair serves the recording's places (as kind 1; no pair of the runner's: the
  sprayer alone). Or, as a fast pass, `EngineBridge::paint_at( place, power )`, the gel on the
  surface under the place, equals the kind the move needs (AT6 found the engine's own paint
  query with REA; no hook, docs/re/paint.md). Kept once seen, and watched from the level's start,
  not only near the block tick: the sprayer runs on the runner's clock, often long before the
  partner comes. A move with no sprayer switched on before it (gel from a pipe on from the
  start) waits on `paint_at` alone; pipe gel reads right (Propulsion Crushers' places read bare
  at the start, speed later).
- *Fail closed:* without `paint_at` (Linux until #1518) gel links are not waited for either,
  as an unreadable gate: `p2sr_status` says so, and the placed partner keeps its path as in
  Exact playback.

**What is not a link, and why.** Anything the partner made itself or the world does on its own
clock. Lasers need no kind: a laser door is a gate with no button behind it (kind 3). Faith
plates are the world's.

### Every mechanic, by kind

| Mechanic | Covered by |
|---|---|
| The runner's portals the partner goes through | 1 |
| The partner's portals the runner goes through, then the partner shoots again or fizzles them | 2 |
| Floor button, pedestal, lever the runner works for the partner's door | 3 |
| Cube or sphere the runner puts on a button | 3 (the button's press is the runner's) |
| Floor button the partner stands on while the runner passes | 4 |
| Timed pedestal button the partner presses for the runner | 5 |
| Airlocks, team doors, hub doors, the exit, a held sequence's end | 6 |
| Two or more buttons that must be down together or within their timers, twin levers | 7 |
| Cube, sphere, turret hand-offs and catches | 8, and today's catch alignment |
| Laser into a catcher that opens a door | 3 (no button behind it: state only) |
| Fizzler that goes off | 3 |
| Moving stairs, panels, platforms | 3 |
| One robot as the other's platform; a bump or boost in the air | 9 |
| Bridge or funnel through the other robot's portals | 10 (wait and hold) |
| Bridge, funnel, laser or gel sprayer the runner switches on | 3 (`m_bEnabled`, `m_bActive`) |
| Gel the runner's portals carry to where the partner uses it | 11 |
| Faith plates, crushers, droppers, GLaDOS's lines | none: the world's clock |

### The partner's clock

`Replay` keeps one track position, `m_track` (a `double`, in track ticks), and one
`link_state_t` per link. Nothing else: the anchor, `m_shift` and the hold list go.

Each server tick, in order:
1. **Watch.** For each link that is not free and whose `m_block` is within `ramp_ticks` (30)
   ahead of `m_track` or behind it, for each hold or ready link whose production stands, and
   for each gate or carrier wait with `m_lag > 0` from its `p` on (its lag is the gate's or the
   bridge's age, so an on-time runner's door or bridge has it by the time the partner comes
   near: Turret Walls' `@exit_door` otherwise held the robot 43 ticks in the turrets' fire,
   #1516, and its carrier wait on blue's bridge, watched only from 30 ticks before its block,
   held it 30 ticks, #1541): run its live
   check. Pairs stay watched near their block: watched from `p`, Cooperative Bridges' driven
   blue went on early and its partner stood for good at its carrier hold. `m_since` becomes this
   server tick when the check first passes, and -1
   again when a state check stops passing (events and uses stay).
2. **Free.** A link is free once `m_since >= 0` and `server_tick - m_since >= m_lag`. Free is
   kept; a freed link is never looked at again.
3. **Skip loitering.** If the next link ahead is free and `m_track` is in
   `[m_loiter, m_block)`, `m_track` becomes `min(m_block, on_time)`, where `on_time` is the
   track tick the recording's clock gives (the run's start plus the server ticks since the
   level's start): the skip takes back lateness and never puts the partner ahead of its
   recording. A runner on time never sees a skip, so the partner is tick for tick. The places
   are within 32 units, and the pose eases over `idle_ease`, so nothing pops.
4. **Rate.** 0 while the first unfree link at or ahead of `m_track` with `m_block >= 0` has
   `m_block <= m_track`: the partner stands on the ground there with today's idle look
   (`Replay::idle`, which eases the pose). Else 1, and never past `m_block`. When a blocked link
   frees, the rate is 1 at once and the idle look eases out as today. The last command of a
   track that ends at the flags (`m_placed`) runs with the recording's velocity (it touches the
   flags, Double Lift, #1516) before the partner stands in its box.
   There is no slow-down before a block tick (AT9). Until AT9 the rate fell to
   `max(d / ramp_ticks, 0.1)` over the last 30 ticks before an unfree link. A link is also
   unfree there when the recording's own runner made or used the thing inside those 30 ticks,
   so the slow-down cost a runner on the record's pace about 22 ticks on Vertical Flings (847
   against 823 with the holds already corrected; 825 without it), and it is what made the partner drift in slow motion in front
   of the player on Flings.
   **Laser phase (#1529).** A laser traces its beam only on its think, every
   `portal_laser_normal_update` (0.05 s, 3 ticks, docs/re/lasers.md), so what a laser does
   through something the partner holds (a reflection cube's beam burning turrets) depends on
   which of its ticks the beam is traced on. The demos' strikes (`m_vEndPoint` changes in a
   packet one tick after the one before, `demos::read_laser_strikes`, from both demos) within
   `laser_reach` (48 units) of what the run held name the ticks `T` it mattered. In the
   `phase_lead` (60) track ticks before each `T`, once our object is in the partner's hands (a
   slow-down before that missed Turret Ninja's catch in flight), our same-named laser's `m_nNextThinkTick` gives
   the track tick played just before its next think; if that isn't `T - 1 (mod 3)` the rate is at
   most 2/3 until it is: at most 2 ticks later, and nothing slows when the phase already holds.
   Turret Ninja: the orange partner's cube lit turret_1 but missed turret_2 (whose explosion is
   the second half of `counter_kill_all_turrets`) whenever the track ran a tick off the WR's
   phase. Exact playback doesn't slow.
5. **Play.** `m_track += rate`. The partner is placed at `path_at( moments, m_track )` (the
   `double` form). Every whole track tick passed runs its commands, outcomes, signals and drops
   once, in order, as today.

- **The level's start:** `m_track` is the run's start; every link state is cleared.
- **A committed link** (`m_block == -1`) never slows the partner. At `m_used` it is marked
  missed if its check doesn't pass.
- **The cue:** a link blocked for `cue_after` (600 server ticks) shows what the partner waits
  for, by kind: "Partner waiting for your portal", "… for the door", "… for you", "… for your
  press", "… for the cube", "… for you to come through", "… for you to pass".
- **Lateness stays local (N4):** a late runner makes the partner late by exactly its wait.
  The partner takes it back wherever its recording loitered for its old partner, which is
  where a real partner has slack too.

### Early, late, different, never

| The runner… | What happens |
|---|---|
| makes it earlier than the recording | the check passes when the partner gets near; no slow-down. Its loitering there is skipped only as far as the partner is late; it is never ahead of its recording |
| makes it later | the partner stands at the block tick and goes on once it is there (a door or a bridge: `m_lag` after) |
| makes it differently but so that it serves (another colour, another spot on the same opening, a button pressed by a cube) | the same as made: the state is what counts |
| makes it elsewhere, or never | the partner stands; the cue after 10 s; Catch up once the runner is in the next join |
| does something the recording didn't | nothing: there is no link for it. If it undoes the partner's work, the outcomes are done again as today |
| is at a join first | the runner waits; "Partner in 1.2" counts down to the partner's `m_arrive` as today |
| needs the partner's thing later than the recording | a hold keeps it until the runner has used it: the partner goes on the tick the runner is through its portals; for a door it holds or a bridge, the recording's margin after the use began |
| and the partner both need the same thing (a door the runner opens for both) | the partner's link is its own; the runner's passing is not looked at |
| dies and respawns | link states stay; state checks read the world as it is |
| leaves the partner where the game kills it (a turret, #1516) | the recording never died, so nothing of the death is played: from the death (its `m_lifeState` no longer alive, after it first lived) its clock stands, and once the game respawns it the next tick puts the partner back at the track's place where it died (a teleport), with its link states as they were. Played on while dead, it passed the triggers on its way without touching them and came back past them: Turret Walls' orange, killed by the turrets in about one run in three with the exact drive, came back in its exit box past the finish's trigger and the run never finished (#1541). The test drive's player is the same |

### Loads, restarts, savestates, Retry and Loop

- **Level start or restart:** `Replay::start` clears `m_track` and every `link_state_t`.
- **A savestate** saves `m_track` and the link states (`clock_save_t`); a load puts them back.
  State checks then read the loaded world by themselves; the kept ones (a join met, the
  runner's use of a hold, a heard press) come from the save.
- **A level change:** a new track with its own links.
- **Portal and gate entity indices** are looked up at the level's start and after a savestate
  load, never per tick.

### Catch up

As decided on 2026-12-19, restated on links: automatic, only at a join, with the fade.
- **When:** the partner has been blocked (rate 0) on a link, `m_track` is before the next
  join's `m_arrive`, and the runner has been in that join's box for `catch_up_ticks` (1 s).
- **What:** the partner fades out, `m_track` becomes that join's `m_arrive`, every link with
  `m_block` before it is freed, its portals and what it carries are put as at that tick
  (today's code), and it fades in. Without a fade source there is no catch up.

### What the runner sees (N7)

Unchanged from #1429 except for the words: the join pills and splits, the countdown, "Partner
caught up", and the wait pills, now one per link kind ("Waited 0.40 for your portal", "… for
the door", "… to let you through"). A missed committed link shows "Partner didn't wait for
your portal" once.

### Settings

The **Partner timing** row stays (Practice screen, Settings, the session rows), setting
`recorded_partner_timing`, with two choices:

| Choice | Value | What the partner does |
|---|---|---|
| **Adapts to you** (default) | `adaptive` | everything in this section |
| **Exact playback** | `strict` (today's value, kept) | plays its run on its own clock from the start: `m_track` advances one per tick, no link is built into a wait or a hold, nothing is skipped, no Catch up. Its portals, presses and pickups still happen in our game at their recorded ticks. At the track's end it stands in the exit box (`m_placed`, as today) |

- Row help, the only text a player needs: "Adapts to you: the partner waits where its run
  needed you, and keeps what you still need. Exact playback: the partner repeats its run tick
  for tick and never waits."
- A saved `meetings` reads as `adaptive`; a saved `strict` stays. The default changes from
  `strict` to `adaptive`.
- Exact playback is today's Strict with nothing added or taken, so its code path is the base
  of both: Adapts to you is that path plus the links. Changing the row while the partner
  plays takes effect at the next level start.
- Why two modes: adapting changes when the partner acts, and a runner drilling the exact
  timing of a record needs it not to. Why no time warp: "Alternatives".
- The name "Meeting points" as a mode and the word "Strict" go from every text.

### Data, and where it lives

| Thing | Where | Made by | Used by |
|---|---|---|---|
| Both robots' moments, portals, presses, gates, outcomes, held and taken objects | `replay_demo_t`, `demos::robot_track_t` (exist) | the demo readers, loader thread | `build_links` |
| The map's outputs and boxes | `demos::map_io_t` (exists) | `demos::read_map_io` | `build_links` |
| Joins | `meetings::meetings_t`, `track_meeting_t` (exist, unchanged) | `track_meetings` | `build_links`, sync HUD, Retry |
| A gate's entity index and the values it had while open | `demos::gate_t::m_entity` (now for every kind), new `m_values[ 4 ]`, `m_value_count`, `m_prop` | `demos::gates_from` | kind 3's live check |
| `link_t`, `link_kind_t`, `link_side_t`, `block_tick`, `build_links( demo, meetings, io, runner )` | `src/features/recorded_partner/partner_links.{h,cpp}` (new) | loader thread | `Replay` |
| `replay_demo_t::m_links` (by `m_block`, committed ones by `m_used`) | `replay.h` | `build_links` | `Replay` |
| `link_state_t { m_since, m_free, m_blocked (server ticks), m_missed }` | `partner_clock.h` | `Replay`, per tick | `Replay`, sync HUD, `clock_save_t` |
| `EngineBridge::server_entity_field( index, name, value )` | `src/engine/` (AT1) | the entity's data map, as `portal_fields` reads its fields | `replay_sources_t::m_field` |
| A robot's ground entity, funnel and portal trips per tick; projected bridges' and funnels' `m_hSourcePortal` | `demos::robot_track_t` (new fields), `demo_carriers.*` (AT5) | the demo readers (`m_hGroundEntity`, `m_hTractorBeam`, `m_iEntityPortalledNetworkMessageCount`) | kinds 9, 10, 11 |
| `EngineBridge::paint_at( place, power )` | `src/engine/` (AT6) | the engine's paint query, by REA | kind 11 |
| The runner's and the partner's live portals | `linked_portal`, `server_entity` (exist) | engine | kinds 1, 2, 10 |
| The runner's live position | `m_watched` (exists) | `Replay::watch` | kinds 2, 4, 5, 9 |

Data map fields `server_entity_field` reads, confirmed with REA on 2026-12-20 in the Windows
`server.dll` (the name's string and the field type in the class's static data map table;
`docs/re/entity_fields.md` in AT1 carries the note): `m_nSequence` integer (5),
`m_flPlaybackRate` float (1), `m_bDisabled` boolean (6), `m_bEnabled` boolean (6), `m_bActive`
boolean (6). Handles (`m_hGroundEntity`, `m_hTractorBeam`, `m_hSourcePortal`) are type 13 in
the public SDK and are confirmed the same way by AT1. Linux: no `server.so` was at hand; the
same search there (the name string, then the 4 bytes before each pointer to it in the data
map tables) is AT1's Linux step, and a wrong type fails closed.

`link_t` also holds what its check needs: two `demos::gate_t` (entry and exit, or the gate), the
join's index, the press's target, input and window, the object's or contact's place, and for
ready the recording's distance.

Constants, all in `partner_links.h` or already in `replay.h`, none per map: `fastest`,
`gate_reach`, `portal_surface_reach`, `portal_width`, `portal_height`, `standing_speed`,
`match_reach`, `outcome_late`, `hull_half`, `hull_height`, `idle_ease`, `catch_up_ticks`
(exist); `ramp_ticks` 30 (how near its block tick a link is watched), `settle_cap` 60, `loiter_reach` 32, `cue_after` 600 (new).

### Fail closed, and performance

- **No map file or no meetings file:** kinds 3 to 7 can't be built. The partner plays with the
  kinds it has, and `p2sr_status` says which are missing and why.
- **Only the partner's demo** (no demo of the runner's): the runner's moments come from
  entity updates with gaps. A link whose evidence falls in a gap isn't found; `p2sr_status`
  gives the track as partial.
- **A field the game doesn't have** (`server_entity_field` false): that gate's link is marked
  unreadable at the level's start, is never waited for, and is listed in `p2sr_status`.
- **Per tick:** no allocation, lock, disk or formatting. At most the links within
  `ramp_ticks` of the track and the standing holds are checked, each with one or two entity
  reads. Links, states and indices are sized when the track is taken. With the partner off,
  nothing runs.

### Removed

From `src/features/recorded_partner/`: `dependency_t`, `dependency_kind_t`, `build_track`'s
D1 to D4, `runner_opened`, `opens` (both forms) and `moved_to`, `hold_tick`, `replay_hold_t`
and the hold list with `make_waits`, `wait`, `insert_hold`, `hold_at`, `waiting_at`,
`held_tick`, `gate_opened`'s hold matching, `Replay::portal`'s hold matching, `met`'s anchor
change, `m_anchor_run`, `m_shift`. `Replay::hold( tick, ticks )` stays for tests as a link
freed after that many blocked ticks. The `meetings` value and the words "Meeting points" (as
a mode) and "Strict". In the docs: that wording in `docs/recorded_partner.md` and on the
wiki's Practice-mode and Settings pages.

Kept and renamed: `set_strict` and `m_strict` become `set_exact` and `m_exact` (Exact
playback); `tests/game/partner_meet_strict.cfg` becomes `partner_exact.cfg` and asserts no
blocked tick and no link state with the runner held back.

Kept: placement and outcomes, `track_meetings`, `serves`, `press_pairs`, catch alignment,
Catch up and its fade, clock savestates, the sync HUD, Retry and Loop.

### Cutscenes, level changes and the hub

- **Level changes:**
  - The exit is a join. When it is met, the game changes level, and the next level's track is
    already loaded (RP4 preloads the whole set).
  - A track that ends before its exit box keeps the partner inside the box, at the nearest
    point to its last place. Challenge mode tracks end at the flags, so this is how they reach
    the exit.
- **Scripted sequences:**
  - While the game holds a player in a sequence (a camera view, or frozen; RP3 finds how to
    read that), the partner isn't placed. The game moves it.
  - The sequence's end is a join (RP1).
  - Course intros, GLaDOS's lines and spawn timers (droppers) run on the world's clock from the
    map's spawn. The track's start does **not** match it: the track starts with our timer, and
    the world is off the run's by how much later the run's timer started after the spawn than
    ours did ("The exact drive after AT9").
- **The hub:**
  - Each visit is its own track, keyed by visit (1 to 5), since the hub's state and route differ
    every time.
  - The hub is played only in a full run started at Calibration, where the game's own coop
    progress, after the same reset as a Solo Co-op run, gives each visit the run's state. It is
    never a start point (see "Starting points").
  - The Hub 5 skip (`restart_level` at 73 ticks or more) restarts the visit's track at the
    restart and keeps its key.
- **Calibration:** the run's start (`teleport_start.Enable`) is a join. The partner set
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

### Checked against the world record demos

Read on 2026-12-20 from the board demos with the client's own readers (`P2SR_TEST_DEMOS`, the
client's demo cache). AT2's tests assert these.

| Chamber (partner, runner) | What the recording shows | Links |
|---|---|---|
| Laser Crusher (orange 156179, blue 156180) | orange in the team door box 868, shoots portal 2 at 876; blue through orange's portals 884; met 887; orange's pair never closes | join `team_door` with `876 < b`, `b` inside the box; no portal hold; no portal wait |
| Flings (orange 131850, blue 131849) | blue through orange's pair (placed 509, 545) at 619, pair closes 709; airlock 2 arrive 748, met 766; orange through blue portal 2 (893) to blue portal 1 (921) at 928 | portal hold `k` 619, `e` 709, `b` 685, one trip, lag 0 (AT7; lag 90 before); join `airlock_2`; portal wait `p` 921, `c` 928, either colour |
| Flings (blue 131849, orange 131850) | blue through orange's pair at 618; orange through blue's pair (893, 921) at 929, blue shoots portal 2 again at 979 | portal wait `c` 618; portal hold `k` 929, `e` 979, `b` 972, lag 0 (AT7) |
| Bridge Testing (orange 129453, blue 129454) | orange through blue portal 1 (1663) to blue portal 2 (1703) at 1708; blue through orange's pair (2119, 2169) at 2235 and 2353, pair closes 2471; blue through the next pair at 2579, never closed | portal wait `p` 1703, `c` 1708; one portal hold `k` 2235, `e` 2471, `b` 2452, two trips (2235 and 2353) counted, lag 0 (AT7; measured) |
| Fling Crushers (orange 124194, blue 124195) | both press at 682 (window 2 s); orange through blue portal 2 (842) to blue portal 1 (941) at 958; team door arrive 1123, met 1138 | press before 682; portal wait `p` 941, `c` 958; join `team_door` |
| Buttons (orange 111780, blue 111781) | blue through orange's pair (669, 748) at 755, pair closes 954; entry airlock 823; blue presses `race_buttons` at 1023 and 1104, orange uses its own 17 and 14 ticks later | portal hold `k` 755, `e` 954, `b` 919, lag 0 (AT7); join `entry_airlock`; a press group of four (below) |
| Vertical Flings (orange 95164, blue 95163; run start 419) | blue through orange's pairs at 765, 793 and 836; orange moves a portal at 783, 835 and 867 (the demo's ticks; the shots' commands are about 3 earlier); `@exit_door` opens 1175; exit 1276 | portal hold `k` 765, `b` 780; no link for 793 (orange is in the air until its shot); portal hold `k` 836, `b` 862, before the shot's command at 863 (measured with AT7; 865, after the shot, before it); gate wait `@exit_door`, `b` 1172; join `exit` |

Over the 108 board demos of the cache, each with its run's other demo when there (AT7's
`hold world records` test): 63 holds, each with `k <= b <` its limit `<= e` and lag `<= b - k`.

More checks, same day, same readers, plus the 94 demos of one full run by both robots (the
client's `run_demos`, every coop chamber):

| Rule | What the demos show |
|---|---|
| Door, who opened it (kind 3) | Fling Crushers: `transition_exit_doorway_1` opens 687, the last activation behind it is the both-press at 681/682, so it is the press link's, not a gate link. `transition_exit_doorway_2` opens 966 and the fizzlers `crusher_7-trigger_hurt*` go off 975 with orange's `use button_timer` reported at 968: within `outcome_late`, orange's. `@exit_door` opens 1135, the team door's met input 1138: the join's. Flings: `airlock_2-door1` opens 799 after the join's met 766. Buttons: `paneldoor` 774, `entry_airlock-door1` 860 after arrive 823. In every case the last activation before the opening names the right robot, and an outcome can be reported up to `outcome_late` after its effect |
| Press group (kind 7) | Buttons' map: four `prop_button`s named `race_buttons`, each setting its `timer_N_branch` to 1 on `OnPressed` and 0 on `OnButtonReset`, and a nameless `logic_branch_listener` whose `OnAllTrue` drops the cube. RP1 saw only `logic_coop_manager` pairs, so the meetings file has no entry. The group rule above covers it; #1417 adds listeners to RP1 and the entry to `mp_coop_race_2.meetings.json` |
| Standing on the other robot (kind 9) | `m_hGroundEntity` names the other player: Come Along (126673) orange on blue at 1244 and 1256; Laser + Funnel (187336) blue on orange at 1121; in the full run, Fling Crushers and Catapult 2 |
| Touching in the air (kind 9) | hull touches away from the exit walk: Multifling (139388) 664 to 667 and 956 to 960, Turret Ball 784 to 787, Laser + Funnel 1082 to 1088, Paint Come Along 632 to 642; AT2's test asserts which have the partner off the ground. Touches on the ground beside each other (Flings 1091 to 1102, Fling Crushers 1192 to 1204, Buttons 1330 to 1342: both walking to the exit) are not links. Whether a touch in the air changed the flight was not measured, which is why every one is a link |
| Bridge through the other's portals (kind 10) | `m_hGroundEntity` is a `CProjectedWallEntity` whose `m_hSourcePortal` is the other robot's: Wall Block (111165) blue at 650 on orange's (a hold when orange is the partner), orange at 1063 on blue's; Turret Walls (106472) orange at 1165; Catapult 2 (84831) orange at 714, blue at 1065 and 1119; Wall Intro (158704) blue at 819, 867, 1239. On a robot's own portals' bridge (Catapult Wall Intro) there is no link |
| Funnel through portals (kind 10) | a robot's `m_hTractorBeam` is set, and a `CTrigger_TractorBeam` has `m_bFromPortal` 1, in the same full run demos (`mp_coop_tbeam_redirect`, `_drill`, `_laser_1`, `_polarity2`, `_polarity3`, `_maze`, `_end`). The board demos alone had no funnel through a portal. AT5 matched it tick by tick: the robot's `m_hTractorBeam` is the `m_hTractorBeamTrigger` of the stretch out of the portal (docs/re/demo_carriers.md); `_maze` and `_catch_grind_1` ride no funnel through a portal |
| Gel is used (kind 11) | the full run bounces with its falling speed mirrored (Paint Redirect 829: -843 to 843; Long Jump Intro 1475: -599 to 599) and runs on the ground at up to 1137 across (Speed Fling, Speed Catch, Long Jump Intro), so gel decides moves and must be covered |
| Gel, what the demo says | nothing directly: `m_PaintedPowerType`, `m_bBouncedThisFrame`, `m_fBouncedTime` and `m_flMaxspeed` of the players never change in any demo, and the only game event in the demos is `player_team`. So a gel move is found from the motion. The speed rule fires in the three speed gel chambers and nowhere else in 94 demos. The bounce rule, made exact in AT6 (kind 11), fires only in gel chambers: its test asserts zero gel moves in every board demo of a map without a sprayer |

**Not validated here, and where it is:** the live `paint_at` query on Linux (#1518) and the Linux field types (AT1). Everything else above was read
from real demos or the real map.


### Review after hand play (2026-12-20)

**What was seen.** Playing a fling chamber as blue against the recorded orange, Adapts to you:
right after the player had come through orange's portals, orange stopped in front of them. The
expectation was that it goes on and waits where both robots are needed (decisions.md, "The
partner goes on once the player has used its part").

**Which chamber.** The report named Vertical Flings. The maintainer's own recordings of that
session are four attempts of Flings (the chamber with the airlock; Vertical Flings has none), so
both were reproduced. All runs hidden, build 075f6f80, with both board demos.

**Flings, what the recordings show.** Orange's portal hold link: `k` 619, `e` 709, `b` 685,
lag 90. The player went through orange's pair 7 to 9 ticks after the record's blue. The link was
free only 90 ticks later, so orange slowed from track tick 655 (the 30 ticks before its block),
drifted through its landing in slow motion for about a second, right where the player lands, and
fizzled its portals about 30 ticks late. Nothing the player could have done avoids it: with a
runner exactly on the record the link is free at 709 and the block is 685, and the sweep's run
finished on 800 against the record's 779.

**Vertical Flings, reproduced with a player that is not placed** (the game's own physics, moved
by `p2sr_test_teleport`). Orange's links: portal hold `p` 751, `k` 765, `e` 783, `b` 780; a
committed portal hold `k` 793; portal hold `p` 835, `k` 836, `e` 867, `b` 865; gate wait
`@exit_door`, `b` 1172.
- The player dropped into orange's first pair at about the record's pace lands on the floor
  before orange's floor portal comes (782), and steps off. Orange shoots portal 2 to (352 64) at
  833, shoots it back to the ceiling at run tick 864, and then stands at 865 "for you to come
  through", for good. It waits for a trip through a pair it has just ended itself: the live check
  wants a step between the two places the recording's pair had, and that pair no longer exists.
  The block tick is after the shot because the limit was `e`, the demo's tick for the new
  portal (867), while the shot's command is at 863 and lands in our game at 864.
- The 30 ticks in which the check could pass at all (834 to 864) ask the player to be as fast as
  the record there.
- The player absent: orange stands at 780 and goes on when the player comes through. That hold
  is right.
- On the record's own pace, the committed hold at 793 shows "Partner didn't wait for you to come
  through" in every sweep run.

**The causes, as a class.** Not one link: every hold, and the last 30 ticks before every block.
1. *The hold's lag counted to the end* (`e - k`) while the block tick is before the end. Every
   hold stood the partner `e - b` ticks behind a runner on time, and `e - k` after a late
   runner's use (`e - k`: Flings 90, Buttons 199, Bridge Testing 236 ticks).
2. *The hold's block tick could come after the partner's own ending act.* Then the partner ends
   the thing and waits for its use.
3. *A committed hold* can't hold anything. It only produced a false notice.
4. *The slow-down* started whenever a link was unfree 30 ticks before its block, also when the
   recording's own runner made or used the thing inside those 30 ticks. On the record's pace the
   partner lost about 22 ticks on Vertical Flings.
5. *The tests couldn't see any of it.* The sweep's driven player is a second replay placed on
   the record's path that waits for the partner itself: it is never late on its own, never off
   the path, and when the partner is slow it politely waits, so the run still "finishes". The
   late test for Flings even asserted the stall ("until blue has come through and the run's 90
   ticks after").

**Verdict.** The base of the design holds: the partner plays its recording, stops only at a link,
and reads our game's state there. Waits (the player's portals, doors, cube, press) and joins are
what the maintainer's model asks for: something only the player can give, or a place the game
needs both. The hold half was specified wrong in the three ways above, the slow-down made the
partner slower than its own recording, and the method of testing rewarded both. The corrected
rules are in "Links" (limit, "A hold is never committed", Lag), kind 2 and step 4 of the clock;
each replaces a rule, none is added for a map. A prototype of them (limit at the shot, lag
`b - k`, no slow-down; not merged) gave: Flings on 779 (779); Vertical Flings on 825 (823), and
in the scenario above orange stood at 862, before its shot, went on when the player was put
through the pair, shot, and stood at `@exit_door`.

**Against the maintainer's model** (the partner does its own run and waits only where the game
needs both robots, or for something only the player can give), what the design still does
differently, and why:

| Where | What it does | Kept? |
|---|---|---|
| Holds (kinds 2, 4, 10) | the partner stands although it needs nothing, so it doesn't take away what the player is about to use | **Kept, corrected.** Without holds the partner shoots its portals away on the record's clock and nobody slower than the record gets through them. After AT7 the player sees a hold only when they are later than the partner's last standing place, and it ends the tick they are through. Deleting portal and carrier holds instead is the one product choice left open: simpler, but practice then only works at the record's pace |
| The lag of a gate, join, carrier or gel wait (`b - p`, at most a second) | the partner goes on up to a second after the door is open | Kept: a door swings, a bridge travels. It costs an on-time runner nothing |
| Checks that want the player near a recorded place (kind 5 ready, kind 7 press-after, kind 9 contact, the gel portal's `path_reach`, #1531) | they pass only for a player on the recording's line | Not changed here and not trusted: AT8's tests measure them. A player elsewhere gets the cue and Catch up at the next join |
| Checks on geometry (kind 1 `serves`, kind 8, 10, 11) | the player's portal or cube has to serve the partner's recorded path | Inherent: the partner is placed on that path |
| Committed waits (jumps the recording trusted) | the partner doesn't adapt at all | Inherent: a partner in the air can't wait |
| After a link frees | the rhythm is the recording's again, so what the partner does next can still be too early for a slower player (the floor portal of Vertical Flings comes at 782 whether the player is falling yet or not) | Inherent to a recording; the next hold catches it where the game allows |

**The rules added overnight (#1516 and after).** Two were patches on the slow-down and go with it
(AT9): the Rate clause for a link that will be free in time, and the exit join's rate exception.
The others ("Committed, too", gate waits watched from `p`, pairs watched near their block, the
gel portal's `path_reach`) describe real facts of the recordings, but they were measured with the
adaptive drive, behind a partner the lag and the slow-down had already made late. They stay, and
no further rule of that kind is added before AT8's tests exist and AT9's sweep is read.

#### Testing off the recording

Three kinds of player, all hidden runs through `scripts/game_test.ps1` (AT8):
- **Exact:** the driven player plays the record and never waits (`p2sr_test_drive_adaptive 0`).
  Adapts to you must then equal Exact playback: the partner never stands, and the run ends within
  `outcome_late` of the record. This is the test "a runner on time sees the recording tick for
  tick" always claimed and never had.
- **Late:** the exact drive held N ticks near the start (`p2sr_test_drive_hold <slot> 30 120`):
  a player 2 s behind the record everywhere. Every chamber finishes, no stand for good, nothing
  missed.
- **Not placed:** no drive. The player is the game's own, moved by `p2sr_test_teleport`, and the
  log is checked. The Vertical Flings scenario above, orange recorded, in seconds after
  `level_start`: 5.3 `p2sr_test_teleport 608 64 60 0` (above orange's first floor portal);
  6.7 `p2sr_test_teleport 576 280 -150 0` (off the floor); 15.7
  `p2sr_test_teleport 160 -96 -150 0` (onto the floor portal). Expected lines: "stands at track
  tick … for its portal hold link", then "goes on from track tick …", then "stands at track tick
  1172 … for its gate wait link (@exit_door)". Dropped at 9 s instead of 5.3 it is the absent
  player: "stands at track tick 780", then "goes on".
- Other colour: `p2sr_test_drive_swap_portals` (exists). Another spot on the same surface: the
  game's `portal_place` cheat command is to be tried first (not verified); a test command is
  asked for only if it can't. Another order: the player in the next join's box while the partner
  stands (Catch up).

**Not verified in this review:** which of the two chambers the report meant (both fail, for
causes 1 and 2); the session's own log (the recordings were read instead); trip counting and lag
0 for portal pairs (the prototype ran `b - k`); any chamber other than Flings and Vertical
Flings, and blue as the partner on Flings, with the corrected rules; Linux.

#### The exact drive after AT9 (#1541)

AT9's exact runs (orange as the partner) left two chambers unfinished and short stands at doors.
Read from hidden runs with each robot's health logged every 0.25 s, and from the runs' logs.

- **Turret Walls: a death.** Orange is shot to 10 hp in the last turret corridor in two runs out
  of three and killed in the third (the WR's orange finished on 10 hp; the turrets' spread is
  random). Killed, it was still placed along its track: its body went through the finish's
  trigger dead, so it didn't count, and after the respawn it was put back in its exit box, past
  that trigger, and the run never finished. Fixed in the clock: from the death its clock stands,
  and the respawn puts it back where it died ("Early, late, different, never"). Killed on purpose
  in the corridor, the run finishes (WR + 189, the respawn's time). Unrelated, it also stood 30
  ticks at its carrier wait on blue's bridge (lag 60, watched only from 30 ticks before its
  block): carrier waits are now watched from `p` like gate waits (step 1), and it no longer
  stands there.
- **Catapult Catch: the world's clock.** Both games count server ticks from the map's spawn: the
  dropper's cube (the map's `logic_auto` fires the dropper 5 s after the spawn) lay at the
  partner's place on server tick 501 in the run and on 499 in ours. But the run's timer started
  on server tick 298 and ours on about 112 (99 to 170 over runs: our own load), so on the track
  the cube comes about 186 ticks later than the run's 501. The partner waits for it (kind 8, as a
  player would) and then comes to blue's portal 2 too late: the exact drive's blue moves it on
  the record's tick 648. A runner on the record's pace can't get the cube on the record's tick in
  our game either, so no drive that never waits finishes this chamber, and nothing in the
  partner can bring the world's clock back without holding our player's start (the run's own
  start came after its guest had loaded). Not the harness: a player's session in our client
  starts through the same `p2sr_practice_partner` path, its timer on server tick 93 to 118 in
  every run, while the world records' own timers start on 282 (Turret Walls), 298, 331 (Flings),
  384 (Laser Crusher) and 419 (Vertical Flings): an online session's timer starts once its
  guest has loaded, so real runs start at different map times. Kind 8 covers the cube: the
  partner waits for it and takes it. What is left is the runner's: blue's portal 2 is needed
  ~186 ticks later than on the record, and a runner who never waits moves it away. The start is
  not held (maintainer, 2026-12-20); a player who keeps the portal finishes.
- **Short stands at doors.** The doors were not late. Our door read open one tick before the
  demo shows it: Vertical Flings' `@exit_door` (demo 1175, ours 1174), Turret Walls' `@exit_door`
  (1361, 1360). The stand comes from the
  recording: the partner's block tick is before the opening (Vertical Flings 1172, Turret Walls
  1352, Propulsion Retrieval 882, Bridge Testing's `camera_door_4` 2032 against 2033). The
  recorded partner left the ground before the door opened, trusting the runner to open it, and
  a door wait kept its block, so the partner stood the gap behind a runner exactly on time (Vertical Flings 2, Turret Walls 8, Propulsion
  Retrieval 6 of its 8). The rest is a door or panel later in
  our game: Bridge Testing's `camera_door_4` opens 4 ticks late after the partner's own lever
  press at 2002 didn't move the lever and was pressed again at 2007; `camera_door_7` and
  Propulsion Retrieval's panels `rot_door_floor_2` and `_3` read open or moving 2 ticks after the
  demo's tick (not found why; not a constant: Vertical Flings' door reads a tick early; the 4
  ticks are the game's own and stay). Door waits are now committed like the others ("Committed,
  too"): Turret Walls' (9 ticks) no longer stands. Those within a packet step (Vertical Flings 3,
  Propulsion Retrieval 6, Bridge Testing 1) still wait, by the same rule.
- **Vertical Flings blue, late:** "stood for good" was its stand in the exit box in a run that
  finished; the test no longer counts that stand when the run finished.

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
   - **Start in practice.**
3. **Starting:**
   - At Calibration, the client starts a Solo Co-op campaign session after the same coop reset
     as a Solo Co-op run.
   - At a course or a level, it starts a Solo Co-op session on that level (RP6).
   - The set's tracks are already read, and the fullgame timer runs per level as in an AMC run.
4. **Playing:**
   - The partner plays its half: it waits where its next move needs the runner (a portal, a
     door, an airlock, the exit), keeps its portals and buttons until the runner has used them,
     and catches up when it could never get there.
   - Level changes are the game's own, and the next level's partner is ready at its spawn.
   - In a full run, the hub, cutscenes and the Hub 5 skip play as in a run.
5. **Retrying** (RP8):
   - **Restart level:** as today, from the level's start.
   - The player's own savestates and segment loops, as today. No automatic savestate at
     meeting points (removed on 2026-12-21).
6. **Choosing another level:** the pause menu's chamber list, as today; the session gives
   whichever level of the set loads its partner.
7. **The end:** the run-finished panel shows the levels' times against the set's own, and the
   partner's waits.

Challenge mode chambers keep working as today, from the Practice screen: a chamber is a
one-level set from its board run, with the same links and joins. That means the start, the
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
  - the other robot's moments, portals and presses (for the links);
  - portals, presses, carried objects and signals;
  - the joins' `m_arrive` and `m_meet` ticks, and the links.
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
| RP5. The partner's clock (challenge mode part merged; replaced by AT2 to AT4) | #1425 | B | RP1, RP3 |
| RP5b. The partner's clock for the campaign | #1446 | C | RP1, RP3, RP6, AT3 |
| AT1. Engine: an entity's field by name | #1495 | A | none |
| AT2. Links from the recording | #1496 | A | none |
| AT3. The adaptive clock | #1497 | B | AT1, AT2 |
| AT4. Two choices: feedback words, docs, wiki | #1498 | C | AT3 |
| AT5. Carriers: bridges and funnels through the other robot's portals | #1499 | C | AT3 |
| AT6. Gel the runner brings | #1503 | C | AT3, AT5 |
| RP6. The full run session | #1427 | C | RP3, RP4, RP5 |
| RP7. The partner screen | #1430 | C | RP4, RP6, FB4 |
| RP8. Retry from a meeting point (removed 2026-12-21) | #1428 | C | RP5 |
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
  `m_arrive` and `m_meet` per join and the links, `build_set(folder)`, `sets()`.
- **Acceptance:**
  - Unit tests: a folder of built demos makes the right ordered set; a folder with one robot's
    demos makes a host-only set with its gaps.
  - A cache is rebuilt when a demo changes.
  - `meet(m)` agrees with the recording's trigger output tick within 2 ticks on Lasers' WR
    demos.

**RP5. The partner's clock** · merged for challenge mode (#1425, #1440)
- Its placement seams, exit box, Catch up with the fade and clock savestates stay. Its anchor
  clock, meeting point waits, D1 to D4 and Strict as the default are replaced by AT2 to AT4. The campaign part
  is RP5b (#1446), after AT3.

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
  session demos), You play, Start at, Start in practice. It opens from the Full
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
- **Removed on 2026-12-21:** the maintainer saw no use for automatic savestates at meeting
  points; the pause entry, the two binds and their savestate slot went. Kept below as history.
- **Goal:** an automatic instant savestate when a meeting point is met (both robots, #771); Retry
  from meeting point as a bind and a practice panel button; segment loops between meeting points.
- **Scope:** `src/features/practice/`, `src/features/pause/` and `src/ui/screens/pause/` (the
  practice panel's button only), `tests/game/meeting_retry*` (new), the wiki's Practice-mode page.
- **Consumes / provides:** the joins' met events and the saved clock / the bind and button.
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

### Adaptive timing (AT1 to AT6)

The issues hold the full acceptance lists; the design section above is the spec. AT1 and AT2
run in parallel, then AT3, then AT4 and AT5 in parallel, then AT6.

**AT1. Engine: an entity's field by name** (#1495) · `needs-game` `os:both` `area:engine`
- **Goal:** `EngineBridge::server_entity_field( index, field, value )`, from the entity's data
  map, no hook and no signature.
- **Scope:** `src/engine/engine_bridge.*` (append), `tests/test_engine.cpp` (append),
  `tests/game/entity_field.cfg`, `docs/re/entity_fields.md`.
- **Acceptance:** unit test on a fake data map; a hidden run reads `@exit_door`'s
  `m_nSequence` changing on Laser Crusher and a fizzler's `m_bDisabled` on Flings.

**AT2. Links from the recording** (#1496) · `headless` `os:both` `area:features`
- **Goal:** `build_links`: kinds 1 to 9 with their block ticks, loitering and lag.
- **Scope:** `src/features/recorded_partner/partner_links.*` (new), `replay.h` (`m_links`
  only), `src/features/demos/demo_gates.*` (`m_entity` for every kind, the open values),
  `tests/test_partner_links.cpp` (new).
- **Acceptance:** a unit test per rule and counter-example, and the table "Checked against the
  world record demos" asserted on the board demos: Laser Crusher's join after the shot at 876,
  Flings' portal hold (619, 709) and portal wait (921, 928), Bridge Testing, Fling Crushers,
  Buttons.

**AT3. The adaptive clock** (#1497) · `needs-game` `os:both` `area:features` `area:coop`
- **Goal:** `m_track`, `link_state_t`, the live checks, the slow-down, loitering skipped, holds,
  Catch up and savestates on links; everything under "Removed" removed; the Partner timing
  row with its two choices, Adapts to you (default) and Exact playback.
- **Scope:** `src/features/recorded_partner/`, the Partner timing row and setting in
  `src/features/settings/`, `src/features/practice_screen/` and `practice.rml`,
  `tests/test_partner_clock.cpp`, `tests/game/partner_*`.
- **Acceptance:** unit tests for every rule of "The partner's clock"; hidden runs: Laser
  Crusher with the runner held 300 ticks at 870 (orange shoots at 876, stands in the box, both
  finish), Flings with the runner's portal buttons exchanged (no blocked tick), Flings with the
  portals already standing, Flings with the runner late through orange's portals; Exact
  playback with the runner held 300 ticks on Laser Crusher: no blocked tick, the partner's
  ticks equal the recording's.

**AT4. Two choices: feedback words, docs, wiki** (#1498) · `headless` `os:both` `area:ui`
- **Goal:** the cue, wait pills and missed notice by link kind; `docs/recorded_partner.md` and
  the wiki's Practice-mode, Settings and Coop pages rewritten for Adapts to you and Exact playback.
- **Scope:** `src/features/hud/partner_sync.*`, its ui_sandbox sample,
  `tests/test_partner_sync.cpp`, `docs/recorded_partner.md`, the wiki.
- **Acceptance:** unit tests of the texts, self-reviewed ui_sandbox captures, the row's two
  choices and help as in "Settings", no player-facing text naming Strict or Meeting points as
  a mode.

**AT5. Carriers** (#1499) · `headless` `needs-game` `os:both` `area:features`
- **Goal:** kind 10, wait and hold, from `m_hGroundEntity`, `m_hTractorBeam` and the projected
  entities' `m_hSourcePortal`; the robot track's ground entity, funnel and portal trip fields
  (kind 9 reads them too).
- **Scope:** `src/features/demos/demo_carriers.*` (new), `demo_robot_track.*` (the new
  fields), `partner_links.*` (kind 10), `docs/re/demo_carriers.md`,
  `tests/game/partner_links_carrier.cfg`.
- **Acceptance:** unit tests asserting the bridge rows of "Checked against the world record
  demos" (Wall Block 650 and 1063, Catapult 2 714, 1065, 1119, Wall Intro 819), a funnel case
  from a full run's demo, and a hidden run with the runner's portals 300 ticks late.

**AT6. Gel the runner brings** (#1503) · `needs-re` `needs-game` `os:both` `area:engine` `area:features`
- **Goal:** kind 11: `EngineBridge::paint_at`, the gel move rules, the link.
- **Scope:** `src/engine/` (the getter, its signatures for both OSes, `docs/re/paint.md`),
  `partner_links.*` (kind 11), `tests/test_partner_links.cpp`, `tests/game/partner_links_gel.cfg`.
- **Acceptance:** the bounce rule made exact first: a test over the cached demos with zero
  gel moves in every map without a sprayer and the listed ones found (Paint Redirect 829,
  Long Jump Intro 1475, the three speed chambers); `paint_at` read in a hidden run on painted
  and bare floor; a hidden run where the runner's gel portal is 300 ticks late. Until the
  first passes, bounce links stay off and `p2sr_status` says so.

### Adaptive timing, after the review (AT7 to AT9)

"Review after hand play (2026-12-20)" is the reason; "Links", kind 2 and "The partner's clock"
hold the rules. AT7 and AT8 run in parallel (different folders), then AT9. PRs go into the
`recorded-partner` branch.

**AT7. A hold ends with the runner's use** (#1534) · `needs-game` `os:both` `area:features`
- **Goal:** the hold's limit at the partner's ending act, lag 0 with trips counted for a portal
  pair and `b - k` for a gate or carrier hold, and no committed holds.
- **Scope:** `partner_links.*`, `partner_clock.cpp` (the portal hold's check only),
  `src/features/hud/partner_sync.*` (a text nothing shows any more), `tests/test_partner_links.cpp`,
  `tests/test_partner_clock.cpp`, `tests/test_partner_sync.cpp`.
- **Acceptance:** unit tests on the board demos (Vertical Flings 765/780, 836 before the shot,
  nothing for 793; Flings 619/685, lag 0; every hold `b <` limit `<= e`, lag `<= b - k`); hidden
  runs: Flings with the exact drive on time (no stand at the hold, 779 within 2) and held 120
  ticks before its trip (orange goes on within 2 ticks of the trip); the Vertical Flings scenario.

**AT8. Game tests off the recording** (#1535) · `needs-game` `os:both` `area:features`
- **Goal:** the three players of "Testing off the recording" as kept tests.
- **Scope:** `tests/game/partner_full_runs.ps1` (`-Drive exact|adaptive`, `-Late <ticks>`, a
  "Behind" column), `tests/game/partner_off_recording.ps1` and its scenarios (new),
  `tests/game/partner_links_flings_late.cfg` (its expectation). Nothing under `src/`.
- **Acceptance:** the exact run fails when the partner stood or ended more than `outcome_late`
  behind the record; the late run fails on no finish, a stand for good or a missed outcome; the
  unplaced scenarios check the log and exit non-zero on a failed expectation; the PR says what
  each shows before AT7 (the reproduction).

**AT9. No slow-down before a block tick** (#1536) · `needs-game` `os:both` `area:features` · after AT7 and AT8
- **Goal:** rate 0 or 1 (step 4); the two patches on the slow-down deleted with it.
- **Scope:** `partner_clock.cpp` (the rate), `replay.h` (`slowest_rate`),
  `tests/test_partner_clock.cpp`.
- **Acceptance:** unit tests of the rate; AT8's sweeps over every board pair on both sides:
  exact, the partner never stands and no run ends more than 6 ticks behind the record; late by
  120, every run finishes with no stand for good. A chamber failing only when late gets its own
  issue, naming the link and the check.
- **Measured** (#1540, Windows, hidden, exact drive unless named; before AT9 in brackets): Flings
  779 both sides, Vertical Flings blue 823, orange 825 with a 2-tick stand at `@exit_door` (the
  driven blue's `race_button_1` lands 3 ticks late; [825 slowing]); `-Late 120` Flings 898 / 899,
  Vertical Flings 945 / 943. Orange partner: Laser Crusher 564 (565), Turret Ninja 796 (795),
  Bridge Testing 1988 with 7 ticks at two gate waits [1992], Propulsion Retrieval 903 [932];
  Turret Walls and Catapult Catch don't finish, as before AT9. The full sweep is deferred.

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

1. **Wait for me and Skip ahead to me** go. Since 2026-12-20 so does Meeting points as a mode.
   Partner timing keeps two choices: Adapts to you (default, "The design: adaptive timing")
   and Exact playback (the old Strict, renamed).
2. **Catch up** is automatic only, with no bind or button, and happens only at joins (meeting
   points), with a fade and never a pop.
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

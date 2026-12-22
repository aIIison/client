# Recorded partner: a partner with a body (plan)

Status: plan of 2026-12-21, asked for by the maintainer (decisions.md, "The recorded partner
plays like a real player"). It replaces everything about **how the partner plays** in
[recorded-partner-plan.md](recorded-partner-plan.md): "The design: adaptive timing", "Links",
"The partner's clock", "Review after hand play" and the tasks RP1, RP5, AT1 to AT9. The full
run session, partner sets and the fullgame boards in that file are not touched by this plan.
Work goes on the `recorded-partner` branch; PRs into it merge without waiting for CI.

Delete this file when PB7 merges.

## Audit: what the partner is today

- **It has no body.** Every tick it is put on its recorded place with `SetAbsOrigin`
  (`Replay::place`, `replay.cpp:991`). Nothing checks that the place is free. It goes through
  closed doors, stands on bridges that aren't there and crosses portals that aren't there.
- **The player can't touch it.** `clear_of` (`replay.cpp:202`) shoves the partner out of the
  player's box every tick. The player can't block it, stand on it or be blocked by it in a way
  that means anything.
- **Cause and effect is guessed, not real.** Because the body goes anywhere, a second system
  has to guess when it should stand: 11 kinds of "links" (`partner_links.cpp`, 1160 lines) read
  from the recording who used what of whom, and a clock (`partner_clock.cpp`, 764 lines) that
  stops at them. Each kind has its own search, its own live check and its own thresholds.
- **Every gap in the guessing became a patch.** Committed and trusted links, watch windows,
  lag, the join-door rule (#1546), the exit-join block, door waits timed from the opening
  (#1543), the death stand (#1541). None names a map, but each was added for one chamber.
- **When a guess is missing, the partner ghosts.** In the air it can't stand, so a missing
  portal is "missed" and the partner flies through the wall anyway.
- **What is sound and stays:** the track and its placement, the partner's own shots, uses and
  presses (outcomes), reading both robots from the recording, live state checks instead of
  events, one clock saved in savestates, and Exact playback.

## The design in one paragraph

The partner gets a body. Its recording stays its plan, but each tick it takes the next step of
that plan **only if our game's world lets a body take it**: the way is free, there is a floor
where the recording had one, the portal it went through is there, the funnel is there. If not,
it stands where it is, like a player who sees the door is shut. It can only
stand on the ground, so before it leaves the ground it looks at the whole jump. If the world
breaks a jump it is already in, it is let go: it falls for real, and stays where that leaves
it. The other direction is read from the recording: where its runner used something of
the partner's, one scan of the recording finds every such touch and ties the partner's acts to
it (Rule 5, relations): it keeps the thing until our runner has touched it, it stays in step
with our runner's flight where the run's partner acted during it, and it hands over only when
our runner is in place.

That covers:

| The maintainer's case | What happens |
|---|---|
| Player in the partner's way | the partner stops against the player, and goes on when the way is free |
| Partner in the player's way | the game blocks the player: the partner is a solid player and is no longer shoved aside |
| Partner needs a bridge through the player's portal | no bridge, no floor: it stands at the edge |
| Player's bridge across the partner's path | the bridge blocks it |
| Partner goes through the player's portals | no portal there: it stands in front of the wall, or before the jump |
| Player needs the partner's portals, bridge, funnel, button, body | keep (Rule 5): the partner doesn't end them before the player has used them |
| Door only both robots open | the door is shut, so the partner stands at it. No meeting data is asked |
| The player takes a portal away while the partner flies to it | the partner misses for real and falls |
| The player hits their head on the partner's bridge, and only then the partner moves its portal (Cooperative Bridges) | keep: the hit is a touch of the bridge; the partner stands before its shot until the player has touched it |
| The player stays in the partner's portal and the partner shoots it away some ticks later | keep: the partner shoots when our player has been in it as long as the run's had |
| The partner stands in the player's flight to block them | keep: it stays until the player has hit it |
| The partner jumps into the player's flight, or catches the falling player with a portal (Vertical Flings), with both feet on the ground at some point of that flight | sync: it stands until our player is on the run's flight path, then keeps pace with them |
| The partner is in the air itself when it does so (Multifling's catapult, Funnel Catch's last shot) | ready: it stands before its own jump until our player is where the run's was at some time from that jump to the touch |
| A ball handed over by grab (Team Retrieval) | keep: it stands with the ball until the player has taken it |
| A ball thrown to the player | ready when the player stands (it throws once the player is where the run's was), sync when the player is in the air |
| A ball the player hands or throws to the partner | the partner's own need: today's object wait |
| Prewalk and wallstrafe at the end door | the shut door doesn't block while the recording's door was shut, so the partner prewalks as recorded. A late player: it stands at the tick its door opened and leaves at its recorded speed the tick ours opens. The player can strafe off its body |

## Words

- **P**: the partner. **R**: the runner (the human).
- **Track tick** `t`: a tick of P's recording. `p(t)`: where `Replay::place` puts P for it.
- **On the ground** at `t`: `demos::ground_at( P's robot track, t + 1 ) != -1`: the packet of a
  server tick shows what ran up to the tick before it. A guest's own demo has a packet only every 3
  or 4 ticks, so a guest's ground comes from the host's demo of the run, which has one every tick
  (`demos::take_grounds`). A robot on stairs, a slope or a lift stands while it moves up and down.
- **World ground**: ground entity 0. It can't be missing, so it is never checked. Next to a portal
  a robot stands on the portal's own copy of the world round it, an entity (`CPSCollisionEntity`);
  the robot track reads that as 0 too.
- **Step** `t`: the move from `p(t-1)` to `p(t)`.
- **Flight**: a longest run of ticks not on the ground. Its **takeoff** `a` is the on-ground
  tick before it, its **landing** `L` the on-ground tick after it (none when the track ends in
  the air). A funnel ride is part of a flight.
- **P's trips**: the steps its path jumps on (`path_t::m_portal`). Not the ticks of `m_trips`:
  those come a packet later and count the other robot's trips too.
- **P goes past a door** or moving part on the step its path passes the gate's middle in x or in
  y, within `gate_reach` of it. **Its state** there is the gate change before that step (the
  first of those with the same value), until the next change to another value. The gate's own
  `m_open` and `m_close` don't say it: they take turns with the changes, so an airlock door first
  seen as it is set shut counts as open until it opens (Flings, Buttons), and an
  exit door's open idle counts as its closing (Propulsion Crushers).
- **Stand**: P stays placed at `p(t)` with the standing commands it has today (`Replay::idle`).
- **Released**: P is not placed and gets no commands. The game's own movement owns its body.

## Rule 1: the step check (every tick)

P takes step `t` only if every line that applies passes. All are read from our game now.

| # | Applies when | Passes when |
|---|---|---|
| S1 portal | P's path jumps on the step | **pair serves**: some robot's two live portals are both placed, one within reach of the recorded entry portal and the other of the recorded exit portal. The recorded portals are `portal_near` at the moments either side of the jump, at the tick of the first, tried for owner 1 and 2; the nearer pair counts. None there: not checked. The reach and the test are today's `Replay::portals_serve`, run for both slots instead of the runner's only |
| S2 way: R | `players_collide( )` (PB1), also near portals | **sweep free**: a hull moved from `p(t-1)` to `p(t)` doesn't hit R. On an S1 step P is at `p(t)` at once: a hull standing there isn't in R |
| S2 way: things | not S1, and no live linked portal's middle is within `portal_zone` of `p(t-1)` or `p(t)` | **sweep free**: a hull moved from `p(t-1)` to `p(t)` hits none of the **blockers** |
| S3 floor | P is on the ground at `t` and its recorded ground is not the world | **floor there**: a slab moved down under `p(t)` hits anything |
| S4 funnel | `t` is in a funnel use of P (`m_carriers`) whose portal the recording has | **carrier serves**: today's live check of a carrier wait (kind 10: the portals its recorded stretch came out of are served, and its projector's gate, if it has one, passes) |

Gel under a move isn't checked at its exact spot (once S5): gel lands elsewhere each run, and in
Vault Entrance none came to the recorded place though the runner did everything right, so P would
stand there for good. The gel link waits for what brings the gel, and stays whole.

**Blockers** (S2), and nothing else:
1. R's player entity.
2. Every live `projected_wall_entity` (a light bridge).
3. The live entities of every recorded gate of kind door or mover that is at `t` in a state P
   goes past it in: from the change that let P by, not a later one that came while P was already
   in the door (its open idle after its opening), or P would walk into a shut door during the
   recorded opening and then count as already in it. Their entity indices are looked up by name
   once at level start, as `Replay::look_up` does for gate links today, with the
   `phys_bone_follower` entities they own: a door whose model moves collides through those alone,
   and they have no name. A door of ours that has been in that state for as long as the run's had
   (give or take `max_step` ticks) isn't in the way: the run's partner went past it half open too,
   and its track, filled in between packets, may graze a panel.

Each of them is swept on its own. What P starts in never holds it (it could not get out), and
doesn't hide the others.

Why only these: they are the things that can differ from the recording. The world can't, and a
track's own error (a guest's positions are filled in between packets) would otherwise block P
for good against a wall it only grazes. Loose objects don't block P (as today).

**The hulls** (constants in `partner_body.h`, one comment each):
- sweep: x and y from `-body_half` to `body_half` (13: the player's 16 less 3 for the track's
  error); z from `body_lift` (19: one above the game's step height, so stairs and floors are
  never hit) to 71, or to 35 when the track moment is ducked. Blocked means `m_hit` and not
  `m_start_solid`.
- against R z starts at 0, or P coming down on R would be in their head before it counts; at
  `body_lift` when P's recorded ground at `t` is R. What is left of P's width, at most 3 units,
  is pushed sideways off R when P is placed (`beside`), never up or down: the game holds a player
  another one is placed in. R moves on in the same tick: they are only in the way when P's step
  hits them where they are and still does with its end taken back by R's own move. So one who flies
  ahead of P as fast isn't (Behind the Scenes at 727), nor one who comes at P (Bridge Catch at 969).
- floor: only entities, since the recorded ground is one: with the world, a hull as wide as the
  player would start in the wall P stands at. x and y the player's width and the track's error over
  it (19: its last unit on an edge holds it), z 0 to 1, moved from `p(t) + (0 0 floor_over)` (18,
  the game's step height) to 18 under the lower of `p(t)` and `p(t-1)`, against
  everything but P: a plate that takes P up 12 a tick is still under `p(t-1)` when the step is asked
  for, as it moves in the same tick. Asked under `p(t)` alone, P went on 2 ticks late, fell behind
  the plate and was crushed under it (Propulsion Retrieval). There is a
  floor when it hits. Starting in something says nothing (a door beside it, the column of the
  button it stands on): then the player's own width (16) decides, then the sweep's, and starting in
  that counts too. Not farther down: a floor lying lower is another one, and a missing one
  over it would go unnoticed. A bridge only `floor_under` (8) down, as another may lie 14 under a
  missing one; one out of a portal is there too when that portal serves (S1).
- a floor P lands on from the air isn't checked on its first `max_step` steps, unless it is a
  bridge: a moving part (Funnel Maze's ramp) comes a tick or two later or earlier than the run's,
  and a touch of 2 ticks in the air (Separation at 542) has nothing under it in our game. At the
  takeoff (Rule 3) it is asked as ever. A part may come up to 5 ticks late (Propulsion Retrieval: a
  button of the map thinks every 6 ticks), so Rule 4 can't let P fall at once for a floor.
- a floor's last `max_step` ticks aren't checked: without the host's demo, P may already be on the
  next one.
- a floor P stood on within `portal_zone` of a linked pair's portal may be at the pair's other end,
  where no trace from here finds it. Such a floor has that pair, as a trip: it is there when the
  hull hits, or when the pair serves; and its verdict is the trip's.
- `portal_zone` 72: a portal's half height 54, plus the hull's 16, plus 2.

**What S3 gives for free:** a bridge out of anyone's portal, a lift that isn't back yet, a cube
P stood on, and R's head when the recording's P stood on the runner.

## Rule 2: stand or go

Each server tick, for the track tick `T` P is on (`Replay::advance`, where the rate is chosen):

1. A tie (Rule 5) or a kept link ("What stays of the links") says stand → stand.
2. `T` is on the ground:
   - `T`'s floor (S3) goes away under P → **release** at once, also while a tie or a kept link holds
     it there. One that wasn't there yet since P came down on it (a lift the player's button starts)
     is waited for, for `outcome_late` (6) ticks.
   - step `T+1` fails → **stand**, with that line as the reason.
   - `T+1` is not on the ground (takeoff) → Rule 3. It says stand, or go.
   - else go.
3. `T` is not on the ground (in a flight):
   - step `T+1` fails → **release** (Rule 4).
   - else go.

When the game ran several ticks in one frame, each step is checked in turn and P stops at the
first one that fails. The step a tick ended on is asked for on that tick, as its command goes out
then. It isn't asked again on the next: P's own shot in that command may have moved the pair it
goes through.

## Rule 3: the jump check (at takeoff)

A flight's **items** are found once, when the track is built (loader thread):

| Item | For |
|---|---|
| trip | each of P's trips in `(a, L]` |
| funnel | each funnel use of P that starts in `(a, L]` |
| floor | `L`, when P's recorded ground at `L` is not the world |
| gate | each recorded gate of kind door or mover P goes past in `(a, L]` |

Each item gets one **verdict**, also at build, from the recording alone:

| Item | **required** when | else |
|---|---|---|
| trip, or floor in a portal | both recorded portals of the pair were already placed there at `a` (their gate's `m_open <= a`) | trusted |
| funnel, or floor on a bridge | the portal its recorded stretch came out of (`carrier_use_t::m_source`, none when straight from the projector) and that portal's partner were placed at `a`, and its projector, if it changed, was on | trusted |
| floor on R | the recording's R at `a` was within 32 units of where it was at `L` | trusted |
| floor that is a moving part, or hangs on one (`moveparent`: a plate is often a brush on it) | the last change that set the part going by `L` was at or before `a`. Ours is there too when it has been moving for as long as the run's had, as a gate's | as a gate's |
| floor on anything else | never | ignored |
| gate | its state there began at or before `a`. Ours is there when it has been in that state for as long as the run's had at `a + 1`, the first step, less `max_step` ticks (a press and the packet that shows its door are that far off): a door that only begins to open has the same value, and is still in the way | trusted; ignored when P's own press or use after `a` opened it |

A pair of P's own whose last portal came after `a` is **ignored**: P places it itself in the
air, so it neither can be there at the takeoff nor has anything to do with where R is.

An item the recording can't describe (no recorded portal within `gate_reach`, R's track in a
gap) is **ignored**, and logged once.

At takeoff, with our game's state now:
- a **required** item whose live check fails (the same check as S1, S4, S3; a gate's is below) →
  **stand**.
- a **trusted** item whose live check fails, while R isn't **in time** (Rule 5) at `a` for the tick the
  recording's R had made it (a floor on R: the item's own tick; a
  moving part: the change that set it going), with the ticks from there to the item
  as slack → **stand**, reason "ready". One place, R's at `a`, isn't enough: the player waits where
  the act is done, not where the run's R was passing.
- a light bridge across the flight that the recording's R had ended by then (their next shot, their
  death), and ours is still there and R isn't in time to end it → **stand**, reason "bridge".
- a trusted item that needs a portal R only places once P is through another one of theirs, itself
  placed for this jump: once that one is there R is at it, wherever they shoot from → **go**
  (Vertical Flings 718).
- R stands still in our game in the way of a step of the flight, and not where the recording's R
  stood at `a` → **stand**, reason "runner". One who moves will have moved on.
- else **go**.

**A gate passes** when ours has the value its recorded state has (a door's playback rate of 0
doesn't count: it is a shut door's as well as an open one's), or when the hull's sweeps along P's
steps up to and past it (from the tick the run's got into that state), against its entities alone,
are free and the last one doesn't start in one. So a door that is open
already, or that P only jumps by, doesn't hold P, and one still opening as in the run doesn't
either. A mover's "has the value" is that it moved, and one P's flight lands on must have.

Why: what the recording's partner could already see when it jumped, ours has to see too. What
came only after it had jumped, it trusted its partner for; ours trusts too, once the player
stands where the run's player was meanwhile. A trusted jump can fail for real (Rule 4), as it does for
two humans.

## Rule 4: release

**P can't be killed** (Exact too): its `m_takedamage` is 0 while it plays. A turret's spread is
random, and a run it kills the partner in is a run the player resets. A death the recording has
itself is part of the route (Bridge Repulsion's and Propulsion Crushers' blue die on purpose, to
be back at the spawn). It is played like the rest of the track: P is placed where the run's was, the
respawn included.

**Release** when a step fails in a flight, or the floor P stands on goes (Rule 2). A body that is
still on the ground as its flight begins doesn't take off instead: it stands at its takeoff. Released:
- P is not placed, from that tick on, so it keeps its speed. Its commands hold crouch and nothing
  else, with the view it had. Its outcomes don't fire. Its clock stands.
- The game moves it: it falls and slides.

**It takes its jump up again** in the air, whatever it was released for, as soon as nothing is in
the way any more: of the same flight's ticks, up to the one it would be at by now, the one whose
place is nearest to where the game carried it, when that is within `jump_reach` (64), the way there
is free and Rule 2 lets it go on from there. One that is on the ground again takes it up at the
flight's landing, where it came down as high as the run's did: a bridge that came a few ticks late
still catches it, as it would a player. That is no second try: two robots that bump in the air
lose a few ticks and fly on. Where the recording's robots touched in the air (their boxes within
`robots_touch`, 8) R is in nobody's way: P flies on through.

**Otherwise it falls like a player**, comes to rest and stays there. The HUD says what was missing.
Nothing brings it back: in challenge mode the player resets after a broken jump. A run start, a
restart or a savestate load puts it back on its track.

On the record's pace P never falls, and a player who is only late finds it standing at its takeoff,
not falling: a fall there is a fault of the jump check (Rule 3).

## Rule 5: relations

One scan of the recording, at build, replaces the hold links. It has three steps: P's things,
R's touches of them, and the ties each touch puts on P's clock. Nothing in it knows a mechanic
beyond the two tables.

**P's things.** Each has the act of P that made it and, when P ended it, the act that ended it.
An act's tick is its command's (`shot_act`, `press_act`).

| Thing | Made by | Ended by |
|---|---|---|
| P's portal pair, as it stands | the shot that placed the later of the two | P's next shot of either |
| R's own portal pair | R's shots, so it has no sync | P's portal placed over either of its two: it opens on R's portal (on its surface, the openings overlapping) on the very tick R's closes. A pair P never ends isn't a thing |
| a bridge or funnel stretch out of a portal of either pair | as that portal's pair | as that portal's pair |
| a gate P holds open (today's gate hold: press, release) | the press | the release |
| P's body, where it is | coming there: the first tick of its stay within `hull_half` of its place at `k` | moving more than `hull_half` away |
| an object P holds, or let go of and still moving (`carried_t`, up to `m_rest`) | the pickup; once let go, the drop | P moving more than `hull_half` from where R took it |

**R's touches.** A touch has a first tick `k` and a last tick `k_end`. The same test runs on the
recording and on our game. One touch of a bridge or of P's body lasts while R is on it, or in the
air with that thing still straight below it: hopping along a bridge is one touch. Contacts with
the same thing and no other ground between them are one touch, a funnel's too. A trip through
portals is a touch of its own.

| Touch | In the recording | In our game |
|---|---|---|
| through P's portals, or R's own | a step `mark_trips` marks: around a tick of R's `m_trips`, one that is shorter through a pair than straight, or that no player makes (a trip between two near portals is no faster than a fling) | `runner_went_through`, as today |
| on or against P's bridge | R's ground is the stretch, or **a hit** on its box | `runner_on_partner_bridge( )`, or a sweep of R's box grown by `touch_live` (2) from its place last tick to now, against only the live bridges out of P's portals, that hits or starts solid |
| in P's funnel | R's funnel is the stretch | PB6's read |
| through P's gate | R meets the gate's volume (as the gate hold finds it today) | the same test |
| on or against P's body | R's ground is P, or **a hit** on P | today's on-top test, or R in the air with its box within `touch_live` of P's |
| takes P's object | R picks up an entity of P's `carried` at a tick in its `[m_picked, m_rest]` (R's `carried`, or `taken`) | R's `m_hAttachedObject` is that entity |

**A hit:** R is in the air at a moment `m1` of its track (`ground_at == -1`, `funnel_at == -1`),
its moments around it at most `hit_gap` (4) ticks apart and none of the steps a portal trip; R's
box at `m1` (x, y ±16; z 0 to 72, or 36 ducked) is within `hit_reach` (8) of the thing's box; R
came toward the thing at `bump_loss` (100 units a second) or more on the step to `m1`; and within
`hit_gap` ticks that speed drops by `bump_loss` or more. Speeds are those of the box's middle (a
crouch in the air moves the feet 18 units, not the middle): the change of place over the ticks
between, times 60. "Toward the thing" is the axis on which the two boxes are farthest apart; a R
inside the thing's box (a bridge that isn't square to the world has a box bigger than it) is asked
on every axis. Gravity takes 10 a tick, so 100 over at most 4 ticks is only a collision. A bridge
stretch's box over time comes from the demo: `CProjectedWallEntity` sends its box in the world.

Without "came toward it" the record demos give false hits: a guest's speeds are off by up to 200
from step to step, so an R that stood still beside P, or was leaving it, "lost" 100. The two
numbers were tried on all record pairs: within 4 units instead of 8 real hits go missing (Fling
Block's at 730), within 16 there are "hits" without contact; at 150 instead of 100 the catapult
block in Multifling goes missing, at 80 four more bumps come in.

**On the way out P's body isn't a thing.** Robots crowd at the exit. A hit on P or a stand on P
counts only if either robot still does something after it (a portal, a button, an object). In the
record pairs this takes out seven chance bumps and two chance landings, in seven chambers, and
none that was meant. A boost off P after the last act of both would be missed; no record has one.

**The ties.** Each touch gives at most one of each. "On the ground" is P's, as in "Words".

| Tie | When | What P does |
|---|---|---|
| **keep** | P ended the thing at `e > k` | `b` is P's last on-ground tick in `[k, e)`. P stands at `b` until our R's touch of the thing has ended; or, when the run's R was still touching at `b` (`k_end > b`), until our R is as far along the touch as the run's R was at `b` (**along**, below) or its touch has ended, whichever is first. A portal pair is kept once, and asks as many trips as the run's R made up to `b` (`m_uses`, trips only) |
| **sync** | the run's R was in a flight at `k`, or landed from it then (`a_R`: its last on-ground tick before), and the thing was made in `(a_R, k]` | `b` is P's first on-ground tick after `a_R` and before the act that made it, or `a_R` itself when it has no other. At every on-ground tick `T` of P in `[b, k]` it goes only while `T <= u`. `u` is how far our R is along the run's flight in `[a_R, k]` (**along**, below), from when it is in the air and nearer to that flight than to all of the run's way before it: a hop before it may come by the same places (Bridge Fling 933 to 978). R out of reach of the stretch it is on: the match is lost. A ground contact on the path doesn't end it, so any rhythm of hops will do; R on the ground and no nearer to it than to its takeoff starts again |
| **ready** | the run's R was on the ground at `k`, and the thing is an object P let go of that R took before it came to rest; or a keep or a sync has no on-ground tick for P to stand on, because it did the act (`e`, or the making) in the air; or R goes through a pair once more after the keep's `b` and before `e` | `b` is P's last on-ground tick before that act: before the throw, or the takeoff of the flight the act is in. P stands at `b` until our R is **in time** (below) for the touch, with what the thing lasts after it (`e - k_end`) as slack |

A touch gives no ready tie for its keep when it has a sync: the sync already holds P's takeoff. No
tie at all is left only for a thing made before R's flight and not ended after the touch (nothing
to wait for), and, logged once with the touch's tick, when P never stood before its act.

**Along:** where our R is on a stretch of the run's R's track: the nearest place in the first part of
it within `ready_reach` (128), between its packets too (they are up to 11 ticks apart), on a portal
trip into the one portal and on from the other; two places as near, the later one. From then on it
only moves forward, within the next half second of track. How far the run's R was is only known at a
packet, so a tie asks for the last one up to P's tick (`known_at`). The run's R's track is one tick later than P's (`runner_lag`,
measured in all 96 record demos): a packet shows the tick before it.

**Got to** a stretch: our R isn't nearer to a place of the run's R's in the second before it. 128
units reach far past where a slow or turning R was, so "somewhere within them" said yes to one still
on their way there. Sync, ready and in time all ask this one test (`got_to`).

**In time** for something the run's R did by a tick `t`, asked at P's tick `T`: our R is along that
track somewhere from `T` to `t`, or behind `T` by less than the slack, and has got to it (a little
short will do, `loiter_reach`, where the run's R waited). One who is behind and stands
still, where the run's R was moving, isn't on their way. Within 128 units alone let P jump up to 14
ticks before R's portal was there (Funnel Catch 716).

`a_R` counts a landing the demo has for a single packet: most record movement ends in hops. Every
tie also has the run's R's first on-ground tick after `k` and its place there (`m_landing`).

**The measure** is the record's pace: both push along a way they know and trust the other to be there.
A wait ends at once when what it waits for is there, and in doubt P goes. None is added for a player
who is behind.

What the three mean, in the player's words:
- keep: it doesn't take away what you are still using, or haven't used yet.
- sync: where the run's partner did something during your flight, ours waits until you are on that
  flight and then does it as far into it.
- ready: it throws, or jumps, when you are somewhere the run's player was between then and the
  touch.

Today's ready gate link (kind 5, a timed button for R) stays as it is built.

**What the scan doesn't find** (its report over all record pairs, #1562):
- What else a pair of R's own was for. P's shot takes one of R's portals down 38 times in the pairs.
  13 times R had gone through that pair itself, and each has its tie (10 keeps, and 3 readys where P
  shot in the air); no R stood on a bridge or in a funnel out of one. Gel, a laser or an object that
  goes through R's pair isn't a touch, so nothing keeps the pair for it.
- A chance bump before the way out can't be told from a block. The pairs have one, Multifling 954:
  the runner comes out of a floor portal beside P and brushes past. The next rule covers it.

**A keep of a pair ends** when the pair was up and R's own shot took it down: nothing is left to
keep.

**A tie also ends when the player did without it:** R stands within `ready_reach` of a place the
run's R reached only after the touch (from its landing, `m_landing`, on). Past a later touch they are
past this one too.

**One try.** Once P has ended a thing it doesn't put it back for a player who missed it: in challenge
mode they reset. A run through all chambers without a reset would need it; a first version is in
#1587's commits (`de1d1f46`).

## What stays of the links

P's own needs are now Rules 1 to 3, and what R needs from P is Rule 5. The links that stay are
P's acts that run out by themselves, and the few needs a body can't see. Adaptive already doesn't
stand for a portal (both of a pair), carrier, door or mover wait: beside the body's own check they
stood the partner a second time, some in the air, and it came too late for what followed.

| Kind (`link_kind_t`) | Side | Verdict |
|---|---|---|
| portal | wait | **delete** (S1, trip item); one portal of the runner's before a press of P that starts a gel sprayer stays (Propulsion Retrieval, Vault Entrance): the gel passes it, no body does |
| portal | hold | **replaced** by Rule 5's ties |
| gate | wait, gate kind door or mover | **delete** (S2, gate item) |
| gate | wait, any other gate kind (fizzler, projector, sprayer) | keep, unless the gate changed only after the partner's last tick on the ground before it: from there nobody could see it, so whether to jump is the body's and the ties' to say. (A press or an object made that late goes by how near the runner is.) A fizzler also stops P's shot through it (Gel Maze 1228) |
| gate | hold | **replaced** by Rule 5's ties |
| gate | ready | keep |
| join | wait | **delete** (the shut door blocks: S2) |
| press | wait | keep; a group's buttons may share one name (Buttons 1023 to 1118). The groups are read from the map's outputs (`demos::press_groups`) |
| object | wait | keep |
| contact | wait | **delete** (S3 on R; a touch in the air is a sync tie, Rule 5) |
| contact | hold | **replaced** by Rule 5's ties |
| carrier | wait | **delete** (S3, S4, funnel and floor items) |
| carrier | hold | **replaced** by Rule 5's ties, a funnel's too |
| gel | wait | keep, whole: the sprayer with the runner's pair in its stream, or the paint there as a fast pass |

Kept links keep their rules as they are in the code: block tick, lag. How near R has to be for one
that is made after its block tick is measured at that tick, where P asks. The laser beat
(`Replay::off_phase`) stays.

**Meeting points go, with all that used them.** They were a list per map of where the game waits for
both robots. A shut door says the same by itself, and what one robot needs from the other is Rule 5.
Their last use, Catch up, put a stuck partner at the next one: a teleport that hides why it was
stuck (the first sweeps of PB4 and of the relations used it in 11 and 13 of 96 runs). A partner that
stands says what it needs and stands until it is there; nothing moves it on.

Deleted with the kinds above: everything in `partner_links.cpp` and `partner_clock.cpp` that
only they use, among it the committed rule for waits, the watch windows, the "missed" pass with its HUD row, the
join-door rule, the exit-join block, `values_until` and `trip_stop`. `clear_of` stays: Exact places
with it.

## Exact playback

Not changed at all: the old placement with `clear_of`, no Rules 1 to 4, no links. Without the
engine's trace (PB1 not found on this OS), Adaptive falls back to Exact and `p2sr_status` says
why.

## What stays placed (known limits, each logged, none faked)

- A faith plate and a funnel's direction are not checked: P follows its track there. A touch
  in the air is timed by sync but not checked: if the player isn't there, P flies its track.
- A hit slower than `bump_loss`, and a bridge that isn't square to the world (its box is then
  bigger than it), are read wrong. Every tie is logged with its kind and tick when it is built.
- Lasers, turrets, crushers and goo don't hurt P: on its track it goes on. One that kills P in the
  recording does it by the track alone.
- A door that never changed in the recording isn't a blocker.
- P's own shots, uses, presses and held objects land as today (outcomes).
- The gel under a move isn't checked at its exact spot (Rule 1): with none there, P moves as if
  it were.

## Performance and saving

- Per server tick, only while an Adaptive partner plays: one short sweep each for R, the bridges
  and every gate P goes past in its state now, one floor trace, and the four portals' fields. At a takeoff where P stands: the flight's items (a few), each
  tick it stands.
- Flights, items and verdicts are built on the loader thread. Nothing allocates per tick.
- `clock_save_t` gains why P was released.

## How it is tested

A player driven along the recording the partner comes from proves little: it is never late on
its own, never elsewhere, never in the way. So, from cheap to dear:
1. **The simulator** (PB10): both tracks of a record pair played against each other without the
   game, the player's with random delays, hundreds of times per chamber and side. It finds
   waits that never end, things taken away too early and stands nobody needs, in seconds.
2. **Other people's runs** (PB11): in the game, the partner plays the record and the player is
   driven by a slower run of someone else on the same chamber. The driven player has a body too
   (Rules 1 to 4), so the two really meet, block and carry each other.
3. **One case each** (PB3 to PB9's game checks): a player put in the way, absent, late.
4. **A person playing it.** Only that tells how it feels.

## Tasks

Order: PB0, PB1 and PB2 at once. Then PB3. Then side by side: PB4 (started on PB3's branch), and
PB6, PB8 and PB9 as **one change** (the partner plays every tie, the old holds go), once PB0 is in.
PB10 beside them. PB5 comes after both, so the old code is deleted once. PB11 once PB4 is in, PB7
last. Every PR targets
`recorded-partner` and merges without waiting for CI. Every task: unit tests, one hidden game run per acceptance check
(`scripts/game_test.ps1`), `docs/recorded_partner.md` updated for what it changes.

### PB0: relations: the scan, over every record pair (#1562)

- **Goal:** Rule 5's things, touches and ties, found from the demos of every chamber's record
  pair without the game, and a report that shows where the rule has a hole. Nothing plays the
  ties yet.
- **Scope:** `src/features/demos/demo_carriers.h`, `demo_carriers.cpp` and their test file;
  `docs/re/demo_carriers.md`; new `src/features/recorded_partner/partner_relations.h`,
  `partner_relations.cpp`; `replay.h` (`m_ties` and its include only); `src/features/sources.cmake`;
  new `tests/test_partner_relations.cpp` (registered in `tests/tests.h`, `tests/test_main.cpp`).
- **Steps:**
  1. Demo: `read_carriers` gets one more out parameter, `std::vector< bridge_box_t >& boxes`,
     with `struct bridge_box_t { std::int32_t m_tick; std::int32_t m_until; std::int32_t
     m_projected; std::int32_t m_source; vector_t m_mins; vector_t m_maxs; };`: each stretch of
     ticks a `CProjectedWallEntity` had the same box in the world. The box is the class's
     networked world box (expected props: `m_vWorldSpace_WallMins`, `m_vWorldSpace_WallMaxs`;
     check the names in a demo's send table and write them into `docs/re/demo_carriers.md`).
     If the class sends no world box, stop and say so on the issue.
  2. `partner_relations.h`: constants `hit_reach` 8, `bump_loss` 100, `hit_gap` 4 (`touch_live` 2 is the live test's, PB8);
     `enum class thing_kind_t { portals, bridge, funnel, gate, body, object }`;
     `struct touch_t { thing_kind_t m_kind; std::int32_t m_first; std::int32_t m_last; … what
     its live test needs (the pair's gates, the stretch's source portal, the gate, the entity) }`;
     `enum class tie_kind_t { keep, sync, ready }`;
     `struct tie_t { tie_kind_t m_kind; touch_t m_touch; std::int32_t m_block; std::int32_t
     m_end; std::int32_t m_takeoff; m_landing; vector_t m_landing_place; std::int32_t m_uses; }`;
     `void build_relations( replay_demo_t& demo, const demos::map_io_t* io,
     const demos::robot_track_t& runner, const demos::robot_track_t& partner )` filling
     `demo.m_ties`, sorted by `m_block`. All six kinds of touches, all three kinds of ties. A sync
     tie holds `a_R`; a ready tie trusts the run's R's places from `m_block` to `k`
     (`m_touch.m_first`). After `build_body`. Loader thread.
  3. The portal and gate touches are found by the code that finds the portal hold and the gate
     hold today, called or copied here (PB8 deletes the old ones); the bridge, funnel and body stands from `demo.m_carriers` and the
     runner's `m_grounds`; the hits by one function used for bridge and body; the object
     touches from both robots' `carried` and `taken`.
  4. The report: a test that runs when `P2SR_TEST_DEMOS` and `P2SR_TEST_GAME` are set, as the
     world record tests in `tests/test_partner_links.cpp` do. For each pair, both sides, it prints
     every tie (kind, thing, `k`, `b`, `e`, `a_R`), every touch without a tie and why, and every
     **unexplained wait**: a stretch of 30 ticks or more in which P stood on the ground within 32
     units and which no tie's `b` or window lies in, with what R did in the 30 ticks before P
     moved again (took off, landed, portal placed, press, pickup, drop, trip).
- **Acceptance:**
  - [ ] unit, demo: a made-up entity stream gives the bridge's box and its ticks.
  - [ ] unit, a hit: R rising under P's bridge and stopped → a bridge touch; R walking under it
        → none; R rising past it without losing speed → none; R flying into a standing P and
        stopped → a body touch; the robots walking side by side → none.
  - [ ] unit, touches: one test per row of the touch table, from a made-up recording.
  - [ ] unit, ties: one test per row of the tie table, and one each for "no on-ground tick"
        (ready, before P's jump), an object taken in the air (sync, not ready) and one taken at rest (neither).
  - [ ] the report over every record pair, both sides, with a short reading of it: for
        Cooperative Bridges, Vertical Flings, Multifling, Funnel Catch, Team Retrieval and Fling
        Block, which tie stands for the trick, or that there is none and what the demo shows
        there; and the unexplained waits grouped by what R did.
- **Verification:** headless. **OS:** both. **Depends on:** nothing.

### PB1: engine: a hull trace, whether the robots collide, a field inside a struct (#1548)

- **Goal:** the three engine reads the body needs.
- **Scope:** `src/engine/`, `docs/re/` (new `traces.md`; `entity_fields.md`), `tests/test_engine.cpp`,
  `tests/game/` (new cfgs only).
- **Provides:**
  - `struct sweep_t { bool m_hit; bool m_start_solid; float m_fraction; std::int32_t m_entity; };`
  - `bool EngineBridge::sweep( const vector_t& from, const vector_t& to, const vector_t& mins,
    const vector_t& maxs, const std::int32_t* only, std::size_t count, std::int32_t skip,
    sweep_t& out ) const noexcept`: the server's `IEngineTrace::TraceRay` with a swept box and
    `MASK_PLAYERSOLID`. With `only`: trace type entities only, and an entity is hit only when its
    index is in `only`. With `only` null: everything, but entity `skip` is never hit. `m_entity`
    is the hit entity's index (0 the world, -1 none). False when the interface isn't found.
    Layouts of `Ray_t`, `trace_t` and `ITraceFilter` from the public Alien Swarm SDK headers,
    checked with REA. The filter is our own class; an entity's index comes from
    `IHandleEntity::GetRefEHandle`.
  - `bool EngineBridge::players_collide( ) const noexcept`: whether the game's movement lets one
    robot block the other now. RE: find what Turret Assassin's `coop_man_collision` changes
    (`docs/re/traces.md`) and what the player movement reads; return that state.
    True when it can't be read.
  - `server_entity_field` takes a dotted name through embedded structs
    (`m_PortalLocal.m_hTractorBeam`).
- **Acceptance:**
  - [ ] unit: the filter hits only listed indices; a dotted name walks an embedded data map.
  - [ ] game (Windows, hidden): on Doors, a sweep from the partner's box through the other
        robot's with `only` = that robot hits it; with `only` empty it doesn't.
  - [ ] game: a sweep across a light bridge with `only` = the bridge's entity hits it.
  - [ ] game: on Turret Assassin, `players_collide( )` is true at spawn and false after
        `coop_man_collision` fired.
  - [ ] game: `m_PortalLocal.m_hTractorBeam` of a player in a funnel is the funnel's trigger.
  - [ ] `docs/re/traces.md` has the interface, the slot, the layouts and the REA evidence.
- **Verification:** needs-game. **OS:** windows (Linux port: PB1L). **Labels:** `needs-re`,
  `area:engine`. **Depends on:** nothing.

### PB1L: Linux port of PB1 (#1549)

- **Goal:** `sweep`, `players_collide` and the dotted field on Linux.
- **Scope:** `src/engine/` (Linux signature and interface files), `docs/re/traces.md`.
- **Acceptance:** PB1's game checks pass on Linux.
- **Verification:** needs-game. **OS:** linux. **Labels:** `needs-re`, `blocked`. **Depends on:** PB1.

### PB2: the body's rules, as pure code (#1550)

- **Goal:** Rules 1 and 3 as functions over the recording and a small interface to the game,
  with unit tests. Nothing calls them yet.
- **Scope:** new `src/features/recorded_partner/partner_body.h`, `partner_body.cpp`; new
  `tests/test_partner_body.cpp`; `src/features/sources.cmake`, `tests/tests.h`,
  `tests/test_main.cpp` (register only). No other file.
- **Provides** (names fixed):
  - constants: `body_half` 13, `body_lift` 19, `body_top` 71, `body_top_ducked` 35, `floor_over` 18,
    `floor_under` 8, `portal_zone` 72, `ready_reach` 128.
  - `enum class body_reason_t { none, portals, runner, door, bridge, floor, funnel, ready }`.
  - `struct body_world_t`: function pointers plus a context, one per live read: `m_sweep` (as
    `EngineBridge::sweep`), `m_pair_serves( entry, exit )`, `m_carrier_serves( use )`,
    `m_gate_open( state )` (the `gate_change_t` of the state P went past the gate in),
    `m_portal_near( place, reach )`, and the data `m_runner`
    (`player_state_t`), `m_runner_entity`, `m_players_collide`, `m_bridges` (indices, count),
    `m_gate_entities` (per recorded gate: indices, count).
  - `void build_body( replay_demo_t& demo, const demos::robot_track_t& partner,
    const demos::robot_track_t* runner )`: fills `demo.m_on_ground` (one bit per tick),
    `demo.m_flights` (`flight_t { m_takeoff, m_landing, m_first_item, m_item_count }`),
    `demo.m_items` (`body_item_t { m_kind, m_tick, m_verdict, … }`, every need of the path, also
    those outside flights: `step_blocked` reads them) and `demo.m_runner_moments` (R's track, for
    "ready"). Loader thread.
  - `was_near( moments, from, to, place, reach )`: a place is within reach of one a robot had in
    those ticks ("ready", also the ties').
  - `on_ground_ticks( moments, track, out )` and `flights_from( on_ground, out )`: the on-ground
    ticks and the flights of either robot (Rule 5 needs the runner's).
  - `body_reason_t step_blocked( const replay_demo_t&, std::int32_t t, const body_world_t& )`:
    Rule 1 for step `t`.
  - `body_reason_t flight_blocked( const replay_demo_t&, const flight_t&, const body_world_t& )`:
    Rule 3.
- **Acceptance** (unit tests, each with a made-up track and a fake `body_world_t`):
  - [ ] S1: a trip step passes only with a pair near both recorded portals, for either owner.
  - [ ] S2: R in the way gives `runner`; with `m_players_collide` false it passes; a listed gate
        entity gives `door`, the same gate closed in the recording at `t` is not a blocker; a
        bridge gives `bridge`; a step within `portal_zone` of a live linked portal isn't swept.
  - [ ] S2 hull: the sweep is asked with the lifted, narrowed hull, ducked when the moment is.
  - [ ] S3: recorded ground on the world asks no trace; on a bridge or on R it asks one and
        gives `floor` when it misses.
  - [ ] S4: `funnel` when its check fails.
  - [ ] flights: takeoff and landing ticks of a made-up track, a funnel ride inside one flight.
  - [ ] verdicts: every row of Rule 3's table, one test each, among them a portal placed after
        takeoff (trusted) and before (required).
  - [ ] `flight_blocked`: required and missing → its reason; trusted, missing and R far →
        `ready`; trusted, missing and R near → none; ignored → none.
- **Verification:** headless. **OS:** both. **Depends on:** nothing.

### PB3: the partner stands where its body can't go (#1551)

- **Goal:** Rules 1 to 3 run in the game under Adaptive. In a flight a failed step still plays
  on as today (release is PB4).
- **Scope:** `src/features/recorded_partner/`, `tests/test_partner_clock.cpp`,
  `tests/test_partner_sync.cpp`, `tests/game/` (new cfgs, `partner_off_recording.ps1`),
  `src/ui/screens/hud/partner_sync.rml` and its strings, `docs/recorded_partner.md`.
- **Steps:**
  1. `replay_sources_t` gains `m_sweep` and `m_players_collide`; `recorded_partner.cpp` wires
     them to `EngineBridge`. Without `m_sweep`, the timing is Exact and `p2sr_status` says
     "recorded partner: no hull trace on this OS, timing is Exact".
  2. `build_track` calls `build_body` after `build_links`.
  3. `Replay` fills a `body_world_t` from its sources: `m_pair_serves` is `portals_serve`'s test
     run for both slots; `m_carrier_serves` is the kind 10 branch of `Replay::passes`, moved
     into a function; `m_gate_open` is its kind 3 branch, but asks for the change's own prop and
     value, not the gate's `m_values` (a mover: moved, as today); bridges are found by class in
     the same once-a-second scan that finds the live portals (`live_portal`); gate entities in
     `look_up`.
  4. `Replay::advance`: after the link stop, Rule 2. The rate is 0 while it says stand. Rule 2's
     choice (go, stand and why, release) is a free function over the track, the tick and
     `body_world_t` in `partner_body.h`, so the simulator (PB10) runs the same code.
  5. Under Adaptive `place` no longer calls `clear_of`.
  6. The cue shows the reason at once (not after `cue_after`), with these words:
     `portals` "Partner waits for your portals", `runner` "You are in the partner's way",
     `door` "Partner waits at a shut door", `bridge` "A bridge is in the partner's way",
     `floor` "Partner has nothing to stand on", `funnel` "Partner waits for the funnel",
     `ready` "Partner waits for you to be in place".
  7. `p2sr_status` prints `partner body: on track`, or `stands (<reason>)`.
- **Acceptance:**
  - [ ] unit: the clock stands on each reason and goes on the tick the fake world passes.
  - [ ] game, runner left at spawn on Flings (copy `partner_off_recording_absent.cfg`): the
        partner ends standing with reason `portals` or `door`, and is never inside the airlock
        door.
  - [ ] game, on Flings the runner is teleported onto the partner's path 60 ticks ahead of it
        (`p2sr_test_teleport`): the status goes `stands (runner)`, the two boxes never overlap,
        and it goes on when the runner is teleported away.
  - [ ] game, the chamber of `partner_links_carrier.cfg` with the runner left at spawn: the
        partner stands with reason `floor`, on the ground.
  - [ ] game, `partner_full_runs.ps1` (the driven runner on the record's pace): every chamber
        that finished before still finishes, and no run shows a stand longer than 2 ticks.
- **Verification:** needs-game. **OS:** both (Linux falls back to Exact until PB1L).
  **Depends on:** PB1, PB2.

### PB4: release (#1552)

- **Goal:** Rule 4.
- **Scope:** as PB3.
- **Steps:**
  1. P takes no damage: `m_takedamage` 0 while a Replay plays it, written again whenever the game
     set it back (a spawn does), and as it was once the partner is turned off. The write is
     `give_chapter_setup`'s, for either robot.
  2. Release as Rule 4 says; `command_for` gives only crouch while released; `Replay::place` and the
     outcomes return early.
  3. Take the jump up again in the air as Rule 4 says.
  4. Delete `m_dead` and the death stand, and every other rule for a dead partner: nothing kills it.
  5. `clock_save_t` gains the field in "Performance and saving".
  6. Cue while released: what was missing ("Partner fell: no portals"). Status: `partner body:
     released`.
- **Acceptance:**
  - [ ] unit: a failed step in a flight releases, and it stays released; one whose way is free again
        in the air takes its jump up; a savestate taken while released loads released.
  - [ ] game, Vertical Flings (copy `partner_off_recording_vertical_flings.cfg`), the runner
        standing in place but never shooting: the partner jumps, the status goes `released` and
        stays so, it comes to rest and is never inside a wall.
  - [ ] game: turrets, crushers and goo don't kill the partner (Turret Walls, Turret Ninja blue 1209,
        Gel Maze orange 1084), and the player still dies there.
  - [ ] game: the two recordings with a death go on from its respawn: Bridge Repulsion blue (680, back
        at 746) and Propulsion Crushers blue (972, back at 1038).
  - [ ] game: `partner_full_runs.ps1` as in PB3, without one release on the record's pace.
- **Verification:** needs-game. **OS:** both. **Depends on:** PB3.

### PB5: remove the links the body replaced, and the meeting points (#1553)

- **Goal:** the delete rows of "What stays of the links", the meeting points with Catch up, and
  everything only they used.
- **Scope:** `src/features/recorded_partner/`, `tests/test_partner_links.cpp`,
  `tests/test_partner_clock.cpp`, `tests/game/partner_links_*.cfg`, `docs/recorded_partner.md`; for
  the meeting points `src/features/meetings/`, `tools/meetings_import`, `scripts/meetings_base.ps1`,
  `src/features/hud/partner_sync*`, `src/features/cm/cm_finish*`, their `.rml`, `CMakeLists.txt`,
  `src/core/client_run.cpp`, `docs/re/coop_meetings.md`, their tests and `tests/game/partner_meet_*`.
- **Steps:** delete each kind and side marked delete in `build_links` and `Replay::passes`,
  then every function, field, constant, test and cfg the compiler or a search shows unused,
  among them the list under the table. If a kept kind turns out to use something on that list,
  keep it and say so in the PR.
  Meeting points: delete Catch up and `next_meeting`, then the track's meetings, the folder, the
  importer and the 48 files. What reads the run's end from them (Exact's end, the CM end) takes it
  from the recording.
- **Done ahead of the rest:** the press groups are read from the map's outputs
  (`demos/map_presses.*`), so nothing kept reads a meetings file. The meeting points are gone from
  the screen: the HUD pill keeps what the partner waits for, and the Splits tab lists its waits in
  order.
- **An object P takes in the air** (Funnel Drill blue 876, Bridge Catch orange 964) is no wait: the
  first is a cube its own button dropped, the second has its ready tie at the jump.
- **Acceptance:**
  - [x] no code path builds or checks a deleted kind and side; `link_kind_t::join` is gone.
  - [x] a search for `meeting` finds nothing in `src/`, `tests/`, `scripts/` and `tools/`.
  - [x] `ui_sandbox` captures of the HUD pill and the Splits tab without them.
  - [ ] game: `partner_full_runs.ps1` and `partner_off_recording.ps1` pass as after PB4.
  - [x] the PR lists the line counts of `partner_links.cpp` and `partner_clock.cpp` before and
        after.
- **Verification:** needs-game. **OS:** both. **Depends on:** PB4.

### PB6: the partner holds its funnel for the player (#1554)

- **Goal:** a carrier hold on a funnel is read live, like a bridge's.
- **Scope:** `src/features/recorded_partner/`, `tests/test_partner_clock.cpp`, `tests/game/`.
- **Steps:** in the carrier hold's live check (`partner_clock.cpp:405`, marked shortcut), read
  R's `m_PortalLocal.m_hTractorBeam` (PB1), then that trigger's projected stretch's
  `m_hSourcePortal`, as `runner_on_partner_bridge` does for a bridge. Remove the shortcut
  comment.
- **Acceptance:**
  - [x] unit: the hold stands while R rides a funnel out of P's portal and frees when R left it.
  - [ ] game: one hidden run on a funnel chamber where the record's runner rides the partner's
        funnel; the hold shows in `p2sr_status` and frees.
- **Verification:** needs-game. **OS:** both. **Depends on:** PB1, PB5.

### PB7: the sweep, the docs, the wiki (#1555)

- **Goal:** proof on every chamber, and the docs say what is true.
- **Scope:** `tests/game/`, `docs/`, the wiki, `src/features/recorded_partner/` (fixes only).
- **Steps:**
  1. The simulator (PB10) passes on every pair, both sides.
  2. `partner_full_runs.ps1` over every coop chamber, both sides, Adaptive: once with the record's
     own player on its pace, once with each of PB11's other runs. A run on the record's route that
     doesn't finish is fixed at its cause in the rules of this plan, never with a case for a map;
     the fix and its reason go into this file first. A player on another route isn't supported: a
     split is listed and not fixed, once a look at it shows that the routes really differ. Only failed chambers are run again after a fix, with five
     others that use the same rule. Every reason of `body_reason_t` and every tie kind (keep,
     sync, ready) that no run reached gets a run in `partner_off_recording.ps1`.
  3. Partner timing's description: "Adaptive: the partner has a body. It waits for what it
     needs from you, and you can block it. Exact: its recording, tick for tick."
  4. `docs/recorded_partner.md`: rewrite the timing parts to this plan. In
     `recorded-partner-plan.md` delete the sections this plan replaces. Delete this file.
  5. Wiki: the page that describes Partner timing; and what PB5 took off the screen, the meeting
     points and "Partner in", on Coop, Practice-mode and the Timer page, with new pictures of the
     HUD element and the Splits tab (`partner-sync-hud.png`, `partner-sync-finish.png`).
- **Acceptance:**
  - [ ] the sweep's table (chamber, side, finished, ticks against the record) is in the PR.
  - [ ] every `body_reason_t` and every tie kind has a game run that reaches it and leaves it.
  - [ ] no doc names a deleted link kind.
- **Verification:** needs-game. **OS:** both. **Depends on:** PB9, PB10, PB11.

### PB8: relations: play keep (#1557)

- **Goal:** the partner plays PB0's keep ties, in place of the hold links.
- **Scope:** `src/features/recorded_partner/`; `tests/test_partner_relations.cpp`,
  `tests/test_partner_links.cpp`, `tests/test_partner_clock.cpp`; `tests/game/` (new cfgs).
- **Steps:**
  1. `Replay`: one `tie_state_t` (`partner_relations.h`) per tie, kept in `clock_save_t`. Each server tick the live test of
     every tie whose thing is up runs; `advance` stands at a keep tie's `m_block` as Rule 5
     says. Cue words: "Partner keeps this for you". Status: `stands (keep: <thing kind>)`.
  2. Delete the hold side of the portal, gate, contact and carrier links in `build_links` and
     `Replay::passes`, and what only they used.
  3. `build_track` calls `build_relations` after `build_body`. Every tie is logged once when
     built: kind, thing, `k`, `b`, `e`.
- **Acceptance:**
  - [x] unit, keep: P stands at `b` until the live touch ended; with the run's R still touching
        at `b`, until the live touch is `b - k` ticks old or has ended; a pair touched twice asks
        two trips; a hop on the bridge doesn't end the touch.
  - [x] unit: every test of a deleted hold link has a keep test that asserts the same stand.
  - [ ] game, Cooperative Bridges with the runner left at spawn (`partner_off_recording.ps1`):
        `p2sr_status` shows `stands (keep: bridge)` before the partner's shot in the second
        room; the runner teleported against the bridge from below frees it.
  - [ ] game: `partner_full_runs.ps1` passes as after PB6.
- **Verification:** needs-game. **OS:** both. **Depends on:** PB0, PB6.

### PB9: relations: play sync and ready (#1560)

- **Goal:** the partner plays PB0's sync and ready ties.
- **Scope:** `src/features/recorded_partner/`, `tests/test_partner_relations.cpp`,
  `tests/test_partner_clock.cpp`, `tests/game/` (new cfgs).
- **Steps:**
  1. `Replay` keeps `u` for each sync tie, as Rule 5 says.
  2. `advance`: at an on-ground tick `T` from a sync tie's `m_block` to its touch, stand unless
     `T <= u`. At a ready tie's `m_block`, stand until our R is in time for the touch.
  3. Cue words: sync "Partner waits for your jump", ready "Partner waits for you to be in
     place". Status: `stands (sync)`, `stands (ready)`.
- **Acceptance:**
  - [x] unit, sync: P stands at `b` until the fake R is in the air on the run's path, then goes
        tick for tick; another rhythm of hops on the path counts; a jump elsewhere doesn't; R
        leaving the path makes P stand again; P late goes at once.
  - [x] unit, ready: P stands at `b` until R is in time for the touch.
  - [x] game, Vertical Flings with the runner left at spawn (`partner_off_recording.ps1`): the
        partner stands with sync at 726, and goes on with the runner once they fly.
  - [ ] game, Multifling and Funnel Catch with the runner left at spawn: the PR lists the ties
        the log shows at the catapult block and at the last shot. The scan
        gives a ready tie there (Multifling 662, orange as partner; Funnel Catch 716, blue).
  - [ ] game, Team Retrieval with the runner left at spawn: the partner stands with a keep or
        ready tie on the ball, and the PR says which.
  - [ ] game: `partner_full_runs.ps1` passes as after PB8.
- **Verification:** needs-game. **OS:** both. **Depends on:** PB8.

### PB10: the simulator: record pairs played without the game (#1564)

- **Goal:** the partner's rules tried against hundreds of late players per chamber in seconds.
- **Scope:** new `tests/partner_sim.h`, `tests/partner_sim.cpp`, `tests/test_partner_sim.cpp`
  (registered in the test build, `tests/tests.h`, `tests/test_main.cpp`). A bug it finds in the
  rules is fixed in `src/features/recorded_partner/` in its own PR.
- **Steps:**
  1. Two tracks of one record pair, one tick at a time. P moves by the real code: Rule 2's
     function (PB3) and the ties (PB0). R moves along its own track and stands only where a
     delay is due, or where it needs something of P's that isn't there yet (PB0's scan with the
     robots swapped gives R's touches; the thing is there once P's track is past the act that
     made it, and gone once it is past the act that ended it).
  2. The world is a `body_world_t` made from the recording: a portal is up from its shot's tick on
     its owner's track until that owner's next shot of it; a bridge or funnel with its pair; a
     gate is open once each robot whose press or place opened it (both when the map doesn't say)
     is past `m_open` on its own track; the sweep tests boxes against R's box, the shut gates'
     volumes and the bridges' boxes.
  3. Delays: seeded, so a failure repeats. Per pair and side: none; R absent from the start; and
     200 runs with 1 to 5 stands of 10 to 600 ticks at random on-ground ticks of R.
  4. Failures: with no delay, any stand of P longer than 2 ticks; P falls in a jump that R isn't in
     the way of; neither robot moves for 600 ticks before both are at the end; R reaches a touch
     whose thing P has already ended; P takes a step whose need isn't there. Each prints the map,
     side, seed, tick and reason.
  5. Pairs run on several threads; all of them together take about a minute. Behind
     `P2SR_TEST_DEMOS`, as the other record tests; a small made-up pair runs always.
- **Acceptance:**
  - [ ] unit: a made-up pair with a missing tie fails as "already ended"; with the tie it passes.
  - [ ] every record pair, both sides: a table of passes and failures by reason in the PR, and an
        issue or a rule fix for each cause.
- **Verification:** headless. **OS:** both. **Depends on:** PB0, PB2, PB3.

### PB11: game runs against other people's runs (#1565)

- **Goal:** the game sweep plays the partner against a player who isn't its recording's.
- **Scope:** `tests/game/partner_full_runs.ps1`, `tests/game/` (new cfgs),
  `src/features/recorded_partner/test_drive.*`, `docs/recorded_partner.md`.
- **Steps:**
  1. The test drive's Replay plays with the body and the ties (Adaptive), so the driven player is
     never placed through anything. `-Drive body`, the new default; `exact` stays.
  2. `partner_full_runs.ps1 -Player <board demo id>` drives the player with another run's demo.
     The table of runs gains, per chamber and side, two other board runs of the same map at about
     1.2 and 1.5 times the record's time whose demo is up. Demos come from the board as the
     record's do and are never committed.
  3. A run is **finished**, **split** (the two runs' routes differ: the partner ends standing for
     something the other run never does; the table says for what) or **failed** (anything else:
     a stand whose need is there, a death loop, a crash). Only failed counts against the partner.
  4. Speed: done. Both partner scripts play one server tick a frame, uncapped (`game_test.ps1
     -Fast`: `host_framerate 0.01666667`), about 5 times real time; `-RealTime` turns it off.
     `host_timescale` isn't used: at 10 it ran up to 10 ticks in a frame and changed the outcomes.
     One game per side stays: no console command changes the partner's robot in a running game.
     Six of them run at once (`-Jobs`).
- **Acceptance:**
  - [ ] game: Doors, Flings and Cooperative Bridges, both sides, with one other run each: the
        table's row and the reason of every split.
  - [x] the time of one chamber before and after step 4: Doors, one side, 38 s before, 9 s after.
- **Verification:** needs-game. **OS:** both. **Depends on:** PB4.

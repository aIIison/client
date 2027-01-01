# Recorded partner: playing like with a real player

Practise a coop chamber alone, with the other robot played back from the demo of a board run. The
code is `src/features/recorded_partner/`; the demo readers it uses are in `src/features/demos/`.
Practice only, as Solo Co-op is.

- **One player, one `Replay`** (`replay.h`): it reads a demo, puts it on the server's clock and feeds
  it to one split-screen player through the engine's command source. `RecordedPartner` owns the
  partner's Replay and keeps the session, the board's demo, the settings, the scoreboard name and
  what the HUD shows. The test mode's drive ("Testing", below) has Replays of its own.
- **Each tick the partner is placed where its run was,** and the game then runs the run's command from
  there: its view, shots, uses, crouch and next step are the game's own.
- **It has a body:** it takes the next step only if our game lets one. If not it stands there, and
  goes on the moment it can. It keeps what the player still needs of it, and waits for the few things
  it can't see for itself.

What the game does with a second split-screen player, its pings and what a demo says of them is in
[re/coop.md](re/coop.md#a-recorded-partners-timing-pings-and-taunts-848) and
[re/demo_playback.md](re/demo_playback.md).

## Words

- **P**: the partner. **R**: the runner, our player. "The run's R" is the one in the recording.
- **Track tick** `t`: a tick of P's recording, on the run's server clock. `p(t)`: where P is placed
  for it (`path_at`).
- **On the ground** at `t`: P has a ground entity in the packet of `t + 1`, which shows what ran up to
  the tick before it. A guest's demo has a packet only every 3 or 4 ticks, so its ground comes from
  the host's demo of the run (`demos::take_grounds`). A robot on stairs, a slope or a lift is on the
  ground while it moves up and down.
- **At rest in a funnel** (`rests_at`): P hangs still in a funnel that ends at a wall or a ceiling, and
  its crouch key and its body agree (a crouch it has begun goes on by itself and can take it through a
  portal there). It can wait here, so everything below takes it as on the ground, with the funnel for
  its floor. Only where P's place says how far along R is, or what they touch, it isn't: they hang there
  together. **In a portal's hole** nothing is under it either: it rests there once it hasn't moved for
  `still_ticks` (10). The packets don't show its crouch there, so its key has to have been as it is for
  `crouch_most` (30) ticks instead.
- **World ground**: ground entity 0. It can't be missing, so nothing checks it. Next to a portal a
  robot stands on the portal's own copy of the world round it (`CPSCollisionEntity`), which the track
  reads as 0 too.
- **Step** `t`: the move from `p(t-1)` to `p(t)`.
- **Flight**: a longest run of ticks not on the ground. Its **takeoff** `a` is the ground tick before
  it, its **landing** `L` the one after (none when the track ends in the air). A funnel ride is part of
  a flight, up to where P is at rest in it.
- **Stands**: P stays placed at `p(t)` and gets no commands but its crouch and view.
- **Released**: P isn't placed and gets no commands; the game's movement has it.

## What a recording holds

Each runner of a coop board run uploads their own demo. The partner plays the demo of the player who
was its robot (`Boards::partner_demo`), and reads the other one's too when the board has it.

| What | Where in the demo | Notes |
|---|---|---|
| Inputs, every tick | `dem_usercmd`: angles, moves, buttons, impulse, mouse | each with its `tick_count`, the server tick the client meant it for |
| The server's tick | `NET_Tick`, at the start of every packet | the same ticks in both runners' demos |
| Position and view | each packet's command info | the recording player's own, as their client predicted it |
| Pings and taunts | the packets' messages and entities | their menu key is recorded, the pick isn't |
| The other robot, portals, doors, buttons, objects, bridges, funnels, lasers | the packets' entity updates | what the player's client was sent |

The host's demo has a packet every tick, and its commands' `tick_count` is the server's tick. The
guest's has one every 3 or 4 ticks, starts 170 to 270 ticks later (it joins after the load), and the
server ran its commands a round trip after their `tick_count`.

## The timeline: the server's clock

Everything is on the run's server clock: `to_run_clock` puts a command on the tick the run's server
ran it (its `tick_count` plus the demo's lag) and a packet's position on the tick of the command before
it, as that is what the client had predicted up to. A guest's positions take their packets' server ticks
(`demos::take_server_ticks`): its client's clock runs a few ticks off the server's. A packet without one
has no place in the run.

- **The lag** (`demos::command_lag`): every packet names the newest command the server had by then. The
  fewest ticks late in each second of packets, and the median of those over the run. A host's demo and
  a Solo Co-op recording have 0.
- **The run's start** is where its own challenge mode timer started (`fNumSecondsTaken`). A guest's demo
  can lack it, or have only one from before a restart: then the other robot's demo of the same run
  gives it (`share_timer`; the same run when the last packets are within a second, `same_run`). With
  neither, it is the last packet's tick less the 16 a board demo goes on after its run (`demo_tail`) and
  the run's time, or the first packet; the first packet too for a guest that recorded on for longer.
- **Our run starts at the run's server tick.** A map's own timers and moving things (droppers, lasers,
  panels) run from its load, not from the start: with ours at another tick each of them is that far off
  the run's (Catapult Catch's cubes, 186 ticks). The game starts a coop run once both players are in, in
  Solo Co-op 100 to 120 ticks after the load; the records' second player took 240 to 600. So the start
  is held until the run's tick (`EngineBridge::set_run_start`, [re/coop.md](re/coop.md)), and the wait goes
  by at ten ticks a frame. A run that started sooner than ours isn't waited for, nor a demo that is
  still being downloaded.
- **Our game's side:** our timer's start stands for the run's start (`timer_started`). From there each
  tick of the track is where the run's timer had counted as many ticks as ours (`timer_ticks`), less
  what P has waited.
- **Between two packets** the path is a curve through both with the velocity at each (`path_at`,
  `moment_velocity`), on no axis past either: one who stopped at a wall doesn't go into it. Across a portal each side goes on with its own velocity. Which steps are portal
  trips comes from the robot's own trip count (`mark_trips`): around it, a step that is shorter through a
  pair than straight, as a trip isn't always faster than a player. With packets lost, the count can come one packet after
  the step. A gap of more than 30 ticks (a load) isn't filled in.

## Loading a track

`Replay::load` reads it on a thread of its own, so nothing here runs in a frame: P's demo, then the
other robot's (the timer, gates, carriers, laser strikes, outcomes, its robot's track and P's ground),
then the map file from the game's own folder, read only. From these it finds, in this order:

1. what P's path needs of the world: flights and their items (`build_body`);
2. the links: what P waits for that its body can't see (`build_links`);
3. the ties: what R uses of P's (`build_relations`).

R's track is their own demo's, carried on with what P's demo saw of them after it ended
(`continue_track`). Without that demo it is P's view of them, which has gaps. Without the map file
there are only the object links.

## Placement

- **Every server tick** `Replay::place` puts P at its place for that tick, with the run's velocity,
  through `EngineBridge::place_player`. The game's movement stays on: the command it then runs makes the
  next step, the crouch and the touches on the way, as the run's player had them. Turned off, a crouch
  never finishes and P ends each tick one behind.
- **A step longer than `jump_reach`** (64 units a tick: a portal, going back) is a teleport, drawn
  without the motion in between.
- **In a jump of its run** P counts as one who jumped (`EngineBridge::set_player_jumped`), even where its own jump
  didn't: only then does the game leave out a crouch key held in the air.
- **Crouched in the air where its run stood** (`stands_up`), as after a release, its crouch is over at once, if there is
  room for the whole body. Without a jump that isn't done within 3 ticks of a crouch of its run or in a portal's hole.
- **Its crouch key** counts only from just before its run crouched: one that lagged pressed it up to 16 ticks earlier.
- **Leaving the ground** P gets the rise its run has over the next step (`give_rise`): the game puts a
  player just over the floor who isn't rising fast back down.
- **Fails closed:** without the engine's placement or command source there is no partner, and
  `p2sr_status` says why. A placement the game refuses mid-run stops it with a notice.
- **The view** is set each frame where the client draws P (`EngineBridge::set_view_angles`,
  `drawn_tick`, `view_between`): both robots belong to one client, and P's model and gun aim with that
  client's view of it. It is the packets' view, evenly from one to the next, at once across a portal.
  `player_tick` is P's newest command's tick; the server sometimes runs one fewer than ticks.

## Partner timing

`recorded_partner_timing`, on the Practice screen and in Session settings. A change while P plays takes
effect at the next level start.

- **Adaptive** (`adaptive`, the default, and any other saved value): everything below.
- **Exact** (`strict`, the saved value): the run on its own clock. No links, ties or body: P walks
  through shut doors, is put beside a player in its way (`clear_of`) and never waits, so no wait is
  shown. After its recording's last command it stands where it is. Its outcomes, portals and objects are
  the same, and nothing kills it either.

Without the hull trace (`EngineBridge::sweep`; its signature not found) the timing is Exact, and
`p2sr_status` says so.

## The partner's clock

`Replay::advance`, once per server tick. P's track runs at one tick per tick or not at all; there is no
slowing down before a wait.

1. **Ties** follow what R does (`watch_ties`), and **links** near P's place are watched until they pass
   for as long as their lag says.
2. **Lateness is taken back** where the recording loitered: with the next link free, P skips from where
   its run stood waiting (within `loiter_reach`, 32) towards that link's block tick. Never past the
   recording's own time and never past a tie.
3. **The floor** under P gone: it is released, also while something else holds it there.
4. **Each step** is asked for in turn: a tie, then a link, then the body. The first that says no stops P
   there. The step a tick ended on is asked for on that tick, as its command goes out then, and not again
   on the next: P's own shot in that command may have moved the pair it goes through. A P that stood gets no
   commands, so it goes on a tick after its wait ends, with the run's next one: that may be the press it waited for.

A player who does the run's half on time sees the run's partner tick for tick. A late one makes P late by
exactly its waits.

**The laser beat** (`off_phase`). A laser thinks every 3 ticks, and what it touches depends on which tick
that is. When what P holds is about to turn a laser on something the run struck, P plays at 2/3 speed,
at most `phase_lead` (60) ticks before, until our laser's think falls where the run's did. Only once P
has our object in its hands.

**Standing** (`idle`): no commands but crouch and view. A crouch it has begun waits with it, as far as its
run's was there (`keep_crouch`): its run may have jumped before it was whole. It looks where its run looked,
or at R within 512 units, turning at most 1.5 degrees a tick; once it goes on, its view eases back over 15
ticks. While it carries something it keeps looking where its run did: the object turns with its view, off the
button it holds down with it (Wall Intro).

## The partner's body

`partner_body.{h,cpp}`: `build_body` finds what the path needs, `next_step` decides one step over a
`body_world_t` that `Replay::body_world` fills from our game.

### The step check

P takes step `t` only if every line that applies passes, read from our game now.

| What | Applies when | Passes when |
|---|---|---|
| **portals** | P's path jumps on the step | some robot's two live portals are both placed, one within reach of the recorded entry, the other of the recorded exit (`portals_serve`), or further along the same surfaces with P's way to them free ("Beside its path"). No recorded portal there: not checked |
| **runner** | the robots collide, also near portals | a hull moved from `p(t-1)` to `p(t)` doesn't hit R; on a portal step, a hull at `p(t)` isn't in R |
| **bridge, door** | not a portal step, and no live linked portal within `portal_zone` of either end | the same hull hits none of our light bridges, and none of the doors and moving parts P goes past in the state they are in at `t` |
| **floor** | P is on the ground at `t`, and not on the world, nor on a door's leaf (under that is the floor of its doorway) | a slab moved down under `p(t)` hits anything but P |
| **funnel** | P rides a funnel at `t` whose portal the recording has | the portals its stretch came out of at `t` serve (one it moved under the ride, as Turret Warehouse's Orange does at 1209, a little before or after that too), and its projector is on |

The bridges, the doors and R are all that blocks P, as only those can differ from the recording. The
world can't, and the error of a track filled in between packets would hold P at a wall it only grazes.
Loose objects don't block it. What P starts in never holds it, or it could not get out, and doesn't
hide the others.

**Doors.** P goes past a door on the step its path passes the door's middle, within `gate_reach`. Flings,
Laser Crusher and Multifling have two end doors of one name, one behind the other: each is gone past at its
own middle (`middles_of`), as the run may end between them. The door's state there is its last change before
that step (its animation, its rate, whether it moves), not its open and close times: those take turns with the
changes, and an open idle counts as a close. A door of ours that has been in that state as long as the run's
had, give or take `door_late` (2) ticks, isn't in the way; in the air, where P can't wait for it, `max_step`
(4). A door whose model moves collides through the `phys_bone_follower` entities it owns, which have no name,
so those are swept too.
A moving part that comes down to P, which then steps onto it, has to be low enough for that step (`still_over`): P put
into its side is crushed (Rat Maze's crusher, when R pressed its button a few ticks late).
A moving part that P fell straight down past is the floor that opened under it (`m_dropped`): P stands on it until ours
has been open as long. The lifts at the end of the old Aperture levels open only once both players stand in theirs.

**The hulls**, and why (the constants are in `partner_body.h`):
- **The sweep** is 13 to each side (`body_half`: the player's 16 less 3 for the track's error), from 19
  up (`body_lift`: one over the step height, so stairs and floors are never hit) to 71, or 35 crouched.
  Blocked means it hits something it didn't start in.
- **At a door** that it is about to walk into (the sweep above hits it on one of the next steps, before the door's middle)
  P stops at the player's full 16 (`walks_into`). With 13 it stood 3 units inside the shut leaf, where the game calls it
  stuck. A leaf that only the full width grazes doesn't hold it.
- **Against R** it starts at the feet, or P coming down on R would be in their head first; at
  `body_lift` when P stood on R in the run. What is left of P's width is pushed off R sideways
  (`beside`), never up or down. R is in the way when P's step hits them where they are and still does with
  R's own move in the tick taken off its end: one who flies ahead as fast isn't, nor one who comes at P.
- **A floor P steps onto** from another one is never trusted to R: P stands on the one it has until it is there (a bridge
  of R's that comes up under its feet).
- **The floor's slab** is as wide as the player and the track's error (19), moved from 18 above
  (`floor_over`) to 18 under the lower end of the step: a plate that carries P up moves in the same tick,
  and a hop that lands between two packets has none on the floor (Team Retrieval's 926 is 9 over it).
  Starting in something says nothing (the door beside it): then the player's own width decides, then the
  sweep's. A bridge is looked for only 8 deep (`floor_under`), as another one may lie 14 under a missing
  one; one out of a portal is also there when that portal serves, as it lies as far off the run's as that.
- **The player in its place** isn't that floor, unless the run's R was: walking through where a bridge out of a portal is
  to come, they hide that it isn't there yet. The pair says whether it is. A floor nothing else tells of is taken as there.
- **A floor P lands on** isn't checked on its first `max_step` steps unless it is a bridge: a moving part
  comes a tick or two off the run's. Nor on its last `max_step`: P may already be on the next one. A bridge out of a
  portal P shoots as it lands (Bridge Fling's Blue at 714) may come as late as that shot and `max_step` more.
- **A floor beside a linked portal** (`portal_zone`, 72: a portal's half height, the hull's half width
  and 2) may be at the other end, where no trace from here finds it: it is there too when that pair
  serves.

**Beside its path** (`partner_aside.{h,cpp}`, #1605). R's portal may stand on the recorded wall, floor or
ceiling, but further along it than `serves` accepts. P's place is then its recorded one and an
offset, always level (`portal_shift`), and every line above is asked for where P is.
- **Out and back** at walking speed (`walk_step`, 175 units a second), as late as that allows: the offset is
  the entry's shift where P's hull is last clear of the entry's plane (`m_clear`). On the trip's step it
  becomes the exit's, stays until P is clear of that wall (`m_clear_after`), then goes to 0. P shoots and
  uses things on its path (`m_acts`).
- **Too little time:** on the ground its track stands and it walks (`aside`; that isn't a wait, and the
  chat says nothing). In the air it drifts as far as it can.
- **It looks first** (`way_free`): before it leaves its path, and at the last place it can stand on
  (`m_stand`), the whole way there, through and back is swept against everything, the world too, with a
  floor wherever it walks. Not free: it keeps to its path and stands there for `portals`, and asks again
  every `ask_again` (30) ticks or as soon as a portal moves. A shot that would have to be made beside the
  path makes it not free, as it would land elsewhere; so does an entry too far to reach in the air.
- There is no upper limit to the shift: the way decides. A portal on another surface, or on a slanted
  one, isn't there.
- When that place is also where it is last clear of the wall, and the run had the pair for `outcome_late`
  (6) ticks by then, P waits there for a missing pair too, not a tick before the portal.

**The gel** under a move isn't checked: gel lands elsewhere each time, and P would wait for a drop that
never comes. The gel link waits for what brings it.

### Stand or go

For the track tick `T` P is on, after the ties and links:

- **On the ground**, `T`'s floor goes away: released at once. One that hasn't been there since P came
  onto it (a lift the player's button starts) is waited for, `outcome_late` (6) ticks.
- **At rest in a funnel**, the funnel goes away: released at once, unless step `T+1` is free.
- **Step `T+1` needs what R made only at that very step** (a bridge P lands on as R shoots its portal,
  Bridge Fling): our game doesn't have it yet. P goes on for as long as R in time couldn't have made it either,
  if R is in time for it ("Ties"). Not through a portal, which has to be there, and not to take a jump up again.
- **On the ground**, step `T+1` fails: stand, with that line as the reason. `T+1` is off the ground: the
  jump check. Else go. With R in the way of a jump, what the jump is missing is the reason: P couldn't go
  without that if R made room either.
- **In the air**, step `T+1` fails: released. Else go.

### The jump check

P can only stand on the ground, so it looks at the whole jump at its takeoff (`takeoff`). A flight's
items are found at load: every portal trip and funnel in it, every door it goes past, and its landing
when that isn't the world. Each has a verdict, from the recording alone:

| Item | **required**: the run's P saw it before it jumped | **trusted**: R made it only after that |
|---|---|---|
| a trip, a floor in a portal | both portals of the pair were there at `a` | else |
| a funnel, a floor on a bridge | the portals it came out of were there at `a`, and its projector was on | else |
| a floor on R | the run's R at `a` was within 32 of where it was at `L` | else |
| a floor that is a moving part, or hangs on one (`moveparent`) | what set the part going came at or before `a` | else |
| a door | its state there began at or before `a` | else |
| any other floor (the recording doesn't say when it came) | | always, until P lands |

**Ignored:** a pair of P's own that it finishes in the air, a door P's own press opens in the air, any
other floor when P pressed, used or shot something in the air and R placed no portal after that (`brings_itself`), and
what the recording can't describe, which is logged once.

P stands at the takeoff when
- a required item isn't there now. A door is, when ours has the recorded state, or when the hull's
  sweeps along the steps past it are free, up to the landing or the end of that state: one that is open already
  doesn't hold P. A moving part is, when
  ours has been on its way as long as the run's;
- a trusted item isn't there and R isn't **in time** ("Ties") to make it (reason `ready`; the item's own, as "Waiting for
  the door", when P plays this part a second time and R is past every place the run's R had until it made it). Not asked for
  one that needs a portal R only places once P is through another they made for this jump: with that one
  there, R is at it. R may be as late as the run had ticks left before P needed it, less `outcome_late` (6), which our
  game may take for it. A moving part needs all of those ticks to come. Up to `max_step` (3) of them always count
  (`most_late`);
- a light bridge is across the flight that the run's R had ended by then, and ours won't be gone in time;
- R stands still in the way of a step of the flight, and not where the run's R stood at `a`. One who
  moves will have moved on.

So what the run's partner could see, ours has to see. What it trusted its partner for, ours trusts them
for once they are in place. A trusted jump can fail, as between two people.

### The fall

**Released** (`let_go`), P keeps its speed and the game moves it, crouched and with the view it had. Its
clock stands and its outcomes don't fire. A body still on the ground when its flight begins isn't
released: it stands at its takeoff.

- **It takes its jump up again** in the air (`takes_up`) once nothing is in the way any more: at the tick
  of the same flight whose place is nearest to where the game carried it, within `jump_reach` and never
  further on than it would be by now. Back on the ground it does so where it landed as the run's did (a
  bridge that came a few ticks late), also when it was released on that landing itself. Two robots that bump lose a few ticks and fly on. Where the run's
  robots touched in the air, R is in nobody's way.
- **A lift that isn't where the run's was** (Repulsion Jumps, a player who fell after P had jumped for it): P lies on
  ours, or under it, and rides along. It goes on with its run at the first place of the ride (`nearest_riding`) that
  ours takes it to going the same way: as high as the run's was, within one tick's rise. One that sinks past there
  first has to turn.
- **Otherwise it stays down** where it comes to rest, and it says in the chat what was missing. In challenge mode
  the player resets then anyway. A run start, a restart or a savestate load puts it back on its track. Only a P that
  may recover gets up by itself ("Recoveries").

On the record's pace P never falls. A late player finds it standing at its takeoff: a fall there is a
fault of the jump check.

### Nothing kills it

Its `m_takedamage` is 0 while its run plays (Exact too) and as the game had it once the partner is off
(`EngineBridge::set_player_damage`). A turret's spread is random, and a run in which the partner dies is
a run lost. No hit reaches it at all (`UnhurtRobots`), or the game plays its death before it asks whether it can be
hurt: pressed against an end door as it opens, it exploded again and again (docs/re/coop.md).

A run whose partner dies itself is played like any other: P is placed on through it and at the respawn,
and its portals close as the game closes a dead robot's (`demos::robot_track_t::m_deaths`,
`close_portal_command`). For a P that may recover, that death is no fall: from it to the respawn nothing in our game
releases it (`dead_at`).

## Ties

What R uses of P's. `partner_relations.{h,cpp}`: `build_relations` finds R's touches of P's things at
load, and says for each where P may stand so that our player can still make it. The same functions play
them (`Replay::watch_ties`, `standing_tie`) and test them.

**P's things**, each with the act that made it and the one that ended it:

| Thing | Made by | Ended by |
|---|---|---|
| P's portal pair | the shot that placed the later of the two | P's next shot of either |
| R's own pair | R, so it has no sync | P's portal placed over one of its two; a pair P never ends isn't a thing |
| a bridge or funnel out of either pair | as that pair | as that pair |
| a gate P holds open | the press | the release |
| a gate P opens for a time | the use | itself: its button's time is over (`OnButtonReset`, `Delay`) and closes it, or the map's logic closes it as the run had it |
| a gate a laser opens, once the object P laid down is in the laser | the drop | P taking the object up again |
| P's body, where it stands | the first tick within 16 units of its place at the touch | moving further away |
| an object P holds, or let go of and still moving | the pickup, or the drop | P moving more than 16 units from where R took it |

**R's touches.** One touch lasts from its first tick `k` to its last, with hops in between while the
thing is straight below R. The recording and our game are asked the same:

| Touch | In the recording | In our game |
|---|---|---|
| through a pair | a trip of R's with that pair's portals near both ends | R went through it |
| on or against a bridge | R's ground is the stretch, or a hit on its box | `m_hGroundEntity`, or a sweep of R's box, grown by 2, from its last place |
| in a funnel | R's funnel is the stretch | `m_PortalLocal.m_hTractorBeam` |
| through a gate | R meets the gate's place | the same |
| on or against P | R's ground is P, or a hit on P | on top of P, or in the air within 2 units of it |
| takes an object | R picks up what P's hands had | `m_hAttachedObject` |

**A hit** is a collision the recording doesn't name: R in the air, its box within `hit_reach` (8) of the
thing's, coming toward it at `bump_loss` (100 units a second) or more, and that speed gone within
`hit_gap` (4) ticks. Gravity takes 10 a tick, so only a collision does that. On the way out, with
neither robot doing anything after it, a bump off P isn't a tie: robots crowd at the exit. Walking side against side is
told apart from that by what it gives: about 250 units a second where a walk is 175. In the records it is always the last
second of a run, 42 ticks or more (Doors, Lasers, Laser Crusher, Funnel Drill, Cooperative Polarity), and a bump 6.

**The ties.** A touch gives at most one of each:

| Tie | When | What P does |
|---|---|---|
| **keep**: "Keeping this for you" | P ended the thing after the touch began | stands on its last ground tick before that act, until R's touch is over, or as far along as the run's R was at that tick. A pair asks for as many trips as the run's R had made |
| **sync**: "Waiting for your jump" | R touched it in a flight, and P made it during that flight | from the first ground tick after R's takeoff (none at rest in a funnel) to the touch, it is never further than R is along that flight. Hanging still, at the end of a funnel or in a portal's hole, R could wait as on the ground (`could_wait`): the flight begins as they leave it |
| **ready**: "Waiting for you to get in place" | P threw R an object; or it opened a gate that closes by itself; or it did the act of a keep or sync in the air, with no ground to stand on; or R goes through a pair once more after the keep | stands on its last ground tick before the act until R is in time for the touch |
| **beside**: "Waiting for you to get in place" | the two walked side against side on the ground (`side_by_side`), and one of them was still over 1.1 times a walk after 20 ticks: it pushed itself along the other | stands on the first tick of that until R is as far along, stands against P, or is past its end |

- **The measure** is the record's pace: both push along a way they know and trust the other to be there. A
  wait ends at once when what it waits for is there, and in doubt P goes. None is added for a player who
  is behind.
- **Along:** the nearest place on that stretch of the run's R's track within `ready_reach` (128), from
  then on only forward and within the next half second of it. On a sync's flight only once R is in the
  air and nearer to that flight than to the way before it: a hop before may come by the same places.
  One who stands still nearer to the touch than to the takeoff made the flight before P was there, and waits for P's
  act: P goes at once.
  Any rhythm of hops will do. The run's R's track is one tick later than P's (`runner_lag`), and a tie
  asks for its last packet up to P's tick (`known_at`): between two nobody knows how far they were.
- **The tick R is measured at.** While P's clock asks for the step after its tick `T`, the newest command
  the server has run for either robot is that of `T-1` (`body_world_t::m_behind`). R's live place is compared
  with the run's at that tick, in the ties and the jump check. Compared with `T`, one who is exactly on
  time looks a tick late, P waits a tick for nothing and the two are a tick apart from then on.
- **In time** for something the run's R did by a tick `t`: our R is somewhere on their track from P's tick
  to `t`, or behind it by less than the slack, the ticks between that and P's need. A ready tie's slack is how long the
  thing lasted after the touch (`m_slack`). For a bridge that comes where the run's R had just been it is only the ticks
  since then: one who is later has it over their head. One who is behind
  and stands still where the run's R moved isn't on their way. And R has to have **got to** that place
  (`got_to`): one who was nearer to it in the second before only came by it.
- **A keep of a button** that P holds down with an object in its hands: P stands on its last tick whose view leaves the
  object where the run's lay on the button (`stays_on`). A turn takes it off only some ticks later, so on the last tick
  before that it would slide off while P waits.
- **R's own pair** counts from the run's start, or from when the last portal of theirs was gone from one of its places:
  a player may place it and go through it sooner than the run's did (`there_from`).
- **A keep of a pair ends** when the pair was up and R's own shot took it down.
- **A tie ends too** when R did without it: they stand near where the run's R came only after the touch,
  and nowhere near where it was before. A sync is about the way to the touch, so for it that is from the touch on.
  One who plays a recorded run too may stand there in the air, before a floor that is still to come.
- **One try**, unless P may recover: what it has ended it doesn't put back. In challenge mode the player resets. One
  that may recover makes it again ("The player's next try").
- **Not readable in our game** (a field or the sweep missing): its keeps hold nothing, and the log says so.
- **Logged at load:** a touch that got no tie, with its tick and why. Mostly things made before R's flight
  and not ended after the touch: there is nothing to wait for.

## Links

What P waits for that its body can't see. `partner_links.{h,cpp}`:
`build_links` reads them at load, `Replay::passes` asks each one in our game.

| Kind | P waits for | Goes on when |
|---|---|---|
| `portal` | one portal of R's, before a press of P's that starts a gel sprayer for a moment: the gel goes through it, no body does | the portal is there, or R is as near that place of their run as then |
| `gate` | a fizzler R switched off, before P goes through or shoots through it; a projector R switched on, before P uses its bridge or funnel | the gate has the values it had, for as long as the link's lag |
| `press` | R's part of a press that needs every robot's ("Presses made together") | R's button went down, or R is as near it as the run's was |
| `object` | an object R brought, or one the world drops on its own clock, before P takes it | ours is within 96 of its place, or as near it as the run's was at the block tick, or R is as near it as the run's was. One still on its way then has to be as far on it as the run's was (the lag) |
| `gel` | gel under a move only gel makes: a bounce (not while it crouches, when gel throws nobody up: the other robot's body did), a run faster than walking | the sprayer runs with R's pair in its stream, or the paint is there |

- **Each has** the tick it was made (`m_made`), the tick it was used (`m_used`), and its **block tick**
  (`m_block`): P's last ground tick before that use, after P's last outcome and never before the run's
  start. P stands there. In the air since its last act there is nowhere to wait: no link, whether to jump
  is then the body's and the ties' to say.
- **Made only after the block tick,** nobody could see it from there, and waiting for it would hold up
  a player who is on time. How near R was then says the same: a press and an object go by that distance
  (`as_near`). A gate has no such place, so it is no link; whether to jump is the body's and the ties' to say.
- **Who made it** decides whether P waits: a gate whose last button or trigger was P's own is no link.
  R's wins a tie within 6 ticks. Buttons and triggers are followed through the map's outputs
  (`map_io.h`), up to 8 deep.
- **The lag** (gates and gel, at most 60 ticks) is how long the thing had been so when P came. A door's
  swing is why. A fizzler P only shoots through is off at once.
- **An object R brought** counts from when the run's R let go of it, if that was before the block tick, and ours isn't
  there while our R still holds it (`m_let_go`). P looks out for it from when it stands there for it (`m_loiter`), so
  a late P sees the throw as it comes and takes its delay back. P waits before its use press for it, so a throw is
  caught by that press (Team Retrieval's ball).
- **An object out of a dropper** that P catches in flight comes when somebody sets the dropper off, and a late R does so
  late: P waits until ours of its name is made, and as old as the run's was then (`dropper_link`).
- **Unreadable** in our game: not waited for, and logged.

Each time P stands at one the log says so ("stands at track tick 1069 ... for its press link"), and
again when it goes on.

## The run's outcomes

What the run's P did to the world: buttons it pressed, objects it picked up and dropped, portals it
placed. Its commands do most of it by themselves. What didn't happen in our game within a few ticks is
done for P on that entity, so no chamber needs a rule of its own (`outcomes.cpp`).

**Reading them:**
- **Buttons** (`demos::read_presses`): a floor or wall button (`CPropFloorButton`) or a used one
  (`CBaseAnimating`, `CDynamicProp`) whose `m_nSequence` leaves its rest goes down, and comes up when it
  returns. One tapped between two packets shows only in `m_nNewSequenceParity`, up by two.
  A guest's demo has them on its packets, up to 5 ticks late, so they go by the host's (`take_presses`).
- **Whose:** a floor button is P's when the middle of P, or what it holds, was within 96 units
  (`touch_reach`) and nearer than the other robot. A used one, when it went down up to 12 ticks (`use_lead`) after P's `+use`, the
  nearest within 192 units of its eye (`use_reach`), also through portals. An unnamed button goes by its
  entity and place.
- **Objects** (`demos::read_carried`): the first packet in hand and the first out of it. One made during
  the run (a dropper's cube) has no place in the demo, so while held it is taken to be 64 units in front
  of the eye (`guess_held_path`). Where the demo can't say where it was, as while it goes through a portal, it is as
  far in front of the eye as the last packet had it that shows both on one side (`held_in_front`).
- **Portals:** the run's own portal gates with their place and facing.

**Live** (`Replay::outcomes`):
- **Listening.** 30 ticks before (`outcome_arm`) a VScript line adds outputs to our entity
  (`OnPressed`, `OnUnPressed`, `OnPhysGunPickup`, `OnPhysGunDrop`) that fire `FireUser4` on an
  `info_target` named `p2sr_outcome` with `p2sr <slot> <the run's entity> <1 or 0>`
  (`relay_command`, `relay_heard`). The `entity_input` event carries it, so it needs no hook of its own.
- **Landed:** heard from 6 ticks before the run's moment to 6 after (`outcome_early`, `outcome_late`).
- **Done for it** otherwise, with P as the activator (`deliver_command`): `PressIn`, `PressOut`, `Use`, or
  P's `ForceDropPhysObjects`. A pickup or drop that is already so (the game's own
  `m_hAttachedObject`, not what is near it) counts as landed.
  Two don't wait those 6 ticks (`due_tick`). A floor button is done the tick after the run's: P's own foot
  was never later in the records, and a longer wait mixes up one let go of and pressed again. A portal is
  there the tick after its shot or not at all, so once P's own shot of it is made (`shot_made`) a miss is
  put right on the next tick.
- **Missed:** passed over, or nothing of ours to do it on.
- **A use names its thing:** the server uses what the command says its client found, so P's command names
  our entity and our portal for the run's (`use_ours`, [re/input_hud.md](re/input_hud.md)).
- **A guest's shots and uses** go on the ticks its server ran them on, with their own view, moved there at
  the load (`time_presses`; the demo's lag is one figure for the run): a shot on the tick before its portal
  is in the host's demo, which has every tick; a use on the tick before the host's demo shows what it does
  (a button down, a lever moving, an object picked up or let go), by the nearest of the press and the
  commands that name what is used, which can come before or after the use; any other as far between its
  packets as its command (`demos::ran_tick`). Presses are taken in the order they were sent, as a client's
  clock can go back over ticks. A key held until the gun fires again is pressed again for that portal.
- **A guest's jump key** goes on the first tick its path is off the ground (`time_presses` too),
  where its own demo says it jumped (`m_InAirState`). On its command's own tick P was often still landing:
  the jump never counted, and without one the game doesn't leave the crouch key out in the air
  ([re/demo_playback.md](re/demo_playback.md#the-crouch-key-in-the-air-m_inairstate)).
- **A guest's view past a portal** (`turn_views`): its client goes on for some ticks with the view from before it, until
  it knows of the trip, and the run's server turned those commands. Ours doesn't, as P is put past the portal, so they
  are turned at the load, by what the packets' view says. Rat Maze's orange (981 to 983) else aims back at the wall, and
  the game's hold takes the cube there and turns it around.
- **The log** names each one, and at the run's end how many happened, were done for it and were missed.

**What it holds.** The game's own hold carries our object. It is put back where the run's was once it was
more than 128 units off (`held_reach`) for 4 ticks (`held_grace`), and on the tick P is teleported itself:
the object would stay on the other side of the portal, a tick late for a fizzler or a laser there. It isn't moved while the hold has
it, as a moved object turns with the view instead of with what it touches. Where the recording can't
say where it was, it goes in front of P's eye, as far off as the run's (`held_in_front`). It is then turned as the
run's was in its nearest packet on that side (`angles_at`): Rat Maze's cube comes out of the pair the other way round,
passes under the laser 18 ticks later and has to send it to the catcher, which opens the exit door. An object P
hands over stays in its hands until R takes it (`hands_over`); one it threw to R flies the run's way (Flings' cube).
P never takes one out of R's hands, unless the run's P did (`handed_over`): there R still holds it at P's pickup in
the demo, or let go of it at most a packet before, as the two demos can show it that far apart, and ours is within
`match_reach` of that place. The game lets a use take what the other player holds, so P's use presses for it are left
out until R lets go (`takes_theirs`). So is every use its run made with the object in hand, once R took ours, also
after R put it down: P's hands are empty by then, and the use would take it back. An Exact P does as its run did.

**What it drops** is moved along the run's path, from the tick after the last packet in hand to its rest
(`drops_from`), as our physics carries it on differently. Ours is the entity of the run's index when it is
carriable and near enough (96 units; 512 for a dropper's cube that comes later), else the nearest
carriable one within 96 (`match_entity`). None: left alone, as is every object P never had in its hands.

**What the map lets fall** (a dropper's cube or ball) lands a little differently each time in the game, and
a route can need the way it went in the run: where it lands and how it rolls is chance. So one that starts
to fall in our game goes the run's way, whoever set it off (`falls.cpp`): its falls are the cubes and balls
either demo shows going down 64 units or more from where they lay or were made, to where they lay still, were
taken or were lost from sight (`falls_from`). Ours is on one when it is within 48 units of it at the same
height and as fast; of several the one nearest in the run's time. It is as long into its fall as the
run's was that long after it left its place, as the doors that let it go push both about before; within
15 ticks of the run's own tick it is on that tick. What it is off the way at first goes in 15 ticks. It is
the game's again at the way's end, as fast as the run's was there (one that fell into a portal flies on), in
a player's hands, where R stands in its way, and when it is somewhere else than its fall has it: thrown, through a
portal, or put on the flight of a catch. What falls while the
run's start is still held goes its way too (Laser Crusher's and Fling Crushers' cubes).

**What it catches in flight** comes on a clock of the map's own that started at the load, not at the run's
start. Where the run's object was when the demo first saw it fly, ours of that name is put with the run's
speed (`fly`, `flight_start`), unless it is within 48 units already. A catch is one that flew 256 units or
more and started far from P (`catch_hold`), and that R didn't have last: what they bring comes when they do,
and P waits for it ("Links").

## The run's portals

Every portal of the run lands where the run's did: P's own shot when it comes within 48 units
(`portal_reach`), the same one of the pair, else the run's is placed for it (`Replay::place_portal`).

- **Placing it** is `prop_portal`'s `NewLocation` input with the run's place and facing: the last step of a
  shot's placement, without the shot ([re/portal_placement.md](re/portal_placement.md)). At once when P's
  own shot of it was made and it isn't there, or went elsewhere (`misplaced`); 6 ticks after the run's
  moment when P made no shot. In time for P's own next step through that portal when that comes sooner (`m_needed`,
  `due_tick`): P never falls for a shot of its own.
- **It leaves the run's room beside it** (`takes_room`). In the run the game pushed P's portal aside from one of R's that
  stood there. When R is late theirs isn't up yet, and P's lands a few units over its place: R's own shot would then
  take P's down. So P's is put at the run's place. Seen on Rat Maze: P's at 543 is pushed 4.5 units from orange's of 454.
  It stays where it landed when a portal of R's is there already, or when a live one is in the way at the run's place
  (`place_free`): the game pushed P's clear of that one, and `NewLocation` pushes nothing.
- **It spares a portal of R's it still needs** (`Replay::spare_portals`, #1606). R's portal may stand where P's
  shot lands; the shot would take it down. When P's track still goes through that pair, P aims at the
  nearest place on the same surface that overlaps none of R's portals or its own other one (`place_clear`:
  beside, over or under it, with something solid behind the whole portal), and that is then the run's place
  for it. With no such place, or for a shot through a portal, P shoots as in the run. So it does when R's
  portal stood there in the run too (P's shot took it down, as on Funnel Maze and Maintenance, or a late R
  is about to move it) or when P needs its own portal there before its first trip through that pair (`first_trip`). Seen in Team Retrieval.
  - **When P is the late one,** R's pair may be up before P's own shot at that place, which came first in the run (Team
    Retrieval's blue: its shot at 543, orange's over it at 572, its trip through orange's pair at 758). P spares it all
    the same: else it stands for a pair that it shot down itself. Seen in `tests/game/partner_late_shot.cfg`.
  - **One that fits beside it** isn't in the way: R's portal within 16 units of where the run had it as P made that
    shot, and still up after it. The run shows that there is room for both, and the game moves the new one clear. Shot
    beside the run's place it can come out turned and take R's portal down after all (Crazier Box's 630).
- **Which portal:** the `prop_portal` of P's gun's linkage group with that number (`linked_portal`),
  whether or not it was ever placed. When the game doesn't say, the one within 8 units of where our game
  last placed it. With neither it is missed, and logged.
- **A shot waits** up to 4 ticks while R is going into the pair it would move (`shot_until`,
  `going_into`): a tick or two off the run's order, R would come out of the wrong portal. No longer than
  P's own next step through that portal allows. Not in Exact.

## Presses made together

Some doors open only when every robot presses: a group whose buttons all feed one thing, read from the
map's outputs ([re/coop_presses.md](re/coop_presses.md)), and twin levers that hold only while they swing
(`presses.cpp`).

- **The other robot pressed first** in the run: P's press waits for theirs (a `press` link).
- **Twins** are two movers whose moves are as long, within 4 ticks (`twin_slack`), opened within 30 of
  each other, at least one by P's use. What opened after the lever isn't what that use was for: the levers did it (the
  door of Fan).
- **Until the two have moved together** (`Replay::press_together`) P's own is pressed again with `Open`, 10 ticks apart:
  when it didn't move 4 ticks after its press, 3 times at most, and each time the player's moves later than the run's
  lead and 10 ticks allow, however late and however often that is.
- **Two buttons of P's own** in one group (the race of Buttons needs all four within 8 s): the second only counts while
  the first still does (`m_press_spans`). The first can run out in our game while P waits before the second for a player
  who is late. P then stops before the second one and uses the first again ("Its own work undone").

## Pings, countdowns and taunts

A pick from the radial menus isn't recorded, but what the game sent about it is: `demos::read_signals`
reads the runner's own out of the packets, and P sends each on its run tick as the second split-screen
player's own command (docs/re/coop.md, "A partner's pings, countdowns and taunts in its demo").

| In the demo | What P sends |
|---|---|
| a countdown, or a ping with a delay: its `AddLocator` message | `cmd<N> signify <name> -1 <delay> <position> <normal>` |
| a plain ping: only its player's pointing condition | a `look` ping where the run's view points at that tick, found with a VScript trace from P's eye |
| a taunt: the taunting condition and `m_szTauntForce` | `cmd<N> taunt <name>` |

One more than 3 ticks late is skipped.

No board demo with a ping is at hand, so `tests/game/recorded_partner_pings.cfg` runs on a demo recorded
here: a Solo Co-op run whose recording player is orange and pings and taunts, saved as the file the client
takes for the board's download, `<data>/cache/demos/board_<id>.dem`.

## Recoveries

`Replay::go_back` puts P where the run was at an earlier tick, and P plays on from there while our game goes
on. It does so by itself after its own fall, when the player needs another try with something it made, when the object it
carries is lost, and when its own work is gone (below). A full run turns this on (`Replay::set_recovers`), and
`p2sr_test_partner_recover` does for a chamber. Off, P plays as if this section didn't exist. An Exact partner never
goes back.

- **The track goes back, our game and our timer don't.** On the next server tick P is put at the target, stands
  there for that tick, and then gets the run's next command. The server tick that stands for the run's start
  stays, so P is as late as it went back. It can also go back from a fall, or after its run's end.
- **What the run did from the target on is still to come:** its outcomes, what it carried and let go of,
  its presses made together, and the gates it waits for. What a press link took from the player once stays as it was.
  A tie about something they have behind them is over. One about what they haven't used yet holds P as if for the first
  time; after its own fall one they did use stays used.
- **What is so already isn't done again** (`already_so.cpp`). It is asked when the run presses the button for
  it, and again when it would be done for P:
  - a portal within `portal_reach` of the run's place isn't shot or placed;
  - a button that is down isn't pressed or used. Down is any animation (`m_nSequence`) but the one it had
    when the level started. One that comes up by itself is timed, so it is used again. One that can't be
    read is left alone, as a second use could undo the first. Seen in game: a floor button reads 1 up and 3 stood on, a
    pedestal's 0 up and 2 or 3 down;
  - a floor button that is still down after the run left it isn't forced up, as it may be the player's, unless the
    game pressed it for P (`PressIn`);
  - an object in P's hands isn't picked up. One that lies where the run's carry took it (within
    `match_reach`, and nearer to that than to where it was taken) isn't carried again. One that isn't known as that object
    has to lie in its very place (within 48), and never counts when it is known as another object of the run's: that
    lies on the button beside it (`laid_near`). Nor is one
    that the player holds, or put down elsewhere: it is theirs. Nor is one that lies where a later carry took it, when that was done before P went back.
- **A press counts for the first thing it did.** A second tap for the same lever or cube is left out with the
  first. A batch's newest command is asked for first, so the ticks before it are decided with it, in order.
- **Up to where it had played it is silent** (`m_said_until`): no ping, taunt or countdown comes twice. A death of its run
  does take down again what it shot once more. No loitering is skipped there (`m_redo_until`); after it P takes the
  lateness back as always.
- **A savestate** keeps where P plays a second time and what was done by then, its presses made together too, so a load does nothing twice.

**Seen in game** (`tests/game/partner_recover_back.cfg`, hidden, Windows): on Buttons, Orange went back 224 ticks after both
of its timed buttons, shot its three portals and used the buttons again, and both finished 225 ticks late. No lever was read
in game yet.

### Its own fall

`own_fall.cpp` says when it gets up, where to and how often; `way_back.{h,cpp}` is the way there. A jump it can take
up again comes first ("The fall").

- **When:** it lay still on the ground for 30 ticks (`settle_ticks`), or 180 ticks after its release
  (`fall_most`) when it never comes to rest. On a lift on its way it doesn't lie still. Neither counts while it lies there for something the player is still to bring
  (`waits_for_runner`): portals, a door, a floor or a funnel isn't there, the player is where the run's was before that
  tick and nowhere the run's was later, and nothing P did itself is gone (`own_part_gone`), nor a thing of P's that the
  player stands before and needs first (`missed_use`): for that P gets up, and goes back for "The player's next try".
  Once it is there P takes its jump up again, or sets off when it can't.
- **Where to** (`find_target`): the last tick up to its fall at which the run stood on a floor that is there in our
  game now. Not in the middle of a carry, unless P holds that object: without it, to where it waits for the next one
  (`m_wait_at`). Nor between two trips through portals, where it only grazes the floor, nor just after a jump, which the
  packets show a few ticks late (`jumped`). Nor where the ground went with a pair (`ground_there`): away from the live
  portals nothing is under it, or it would stand in a wall, in what was a portal's hole. When its way needs a portal
  of its own that is gone, from before it shot that one, and the same for a pair it still has to keep for the player:
  else it would stand for nothing. A missing portal of the player's doesn't move it, as P can't make it. Never before
  the run's last respawn.
  It is asked once more when P gets there, and P goes on to an earlier tick when something left
  meanwhile (`most_moves`, twice): on foot when it came on foot and finds a way, else unseen.
- **The way:** on foot where it can ("On foot"). Else by the fade: 18 ticks fading out where it lies, then the teleport,
  6 ticks unseen, and 18 fading in. While the player stands in its place it waits unseen for up to 60 ticks
  (`room_ticks`), then comes in beside them. It is held still all the way, also in a funnel or a portal loop. Its clock
  goes back only at the end, so our timer and what is pressed meanwhile change nothing. What the player does meanwhile
  counts for its ties and links (`watch_runner`), but not a touch of its body.
- **What it holds** stays where it fell, unless the run holds it at the target too. A savestate knows what P put down in
  the middle of a carry (`m_let_go`): loaded, P takes it up again.
- **Its tries:** two from the same tick, then two that each begin one more of its own acts further back
  (`tries_in_place`, `most_tries`). After those it **rests** at the first tick, in sight, and tries once more
  when a portal of either player's comes up or moves, when what it misses changes, or after 30 s (`rest_ticks`). When
  what it fell for changed before the rest, it tries at once, but not twice in a row. If it can't go on from where it
  rests any more, or the floor there left, it goes over to the tick it can.
- **Its tries are counted for each place it fell at** (falls within `goal_reach`, 6 ticks, are one place), until its track
  is past all it plays a second time.
- **The fade** is the optional source `m_fade`, the client's `EngineBridge::set_player_fade`. Without one P teleports in
  the same phases, and the log says so once; when the game can't be drawn so (`p2sr_status` says why) it teleports too. Whatever ends the way (a release, a start, a load, a refused teleport) shows P again.
- **A savestate** made on the way is one of a P that fell: loaded, it lies there and sets off again. Its number of tries
  is kept. One made while it was unseen says so, as the game brings it back unseen: the load shows it.

`tests/game/partner_recover_fall.cfg` takes a portal from under Orange's jump on Team Retrieval. It goes back, shoots them again
and finishes.

### On foot

Whatever it goes back for, P walks there when it can, and fades when it can't. The fade can take over at any tick of the
walk, so the walk never gets P stuck. `way_ground` is the ground, `way_search` finds the way, `way_walk.cpp` walks it.

- **The ground** (`m_ways`) is built with the track, only with recovery on: every place of both robots on the ground or up
  to 64 over it, as they hop most of the time, one per cell of 32 units and no more than 8192. Left out are trips through
  portals, places it was dead at or resting in a funnel, and gaps in the recording. A place only the player had been
  to counts once P's run has come to that tick.
- **A piece** of the way joins two places up to 64 apart and 18 up or down (`way_piece`). It is free when a player's
  whole body gets through, or a crouched one, with the world's own floor under it every 16 units. In its way is
  everything but the two robots, what either holds and what dissolves: walls, doors, cubes. So is a floor that isn't the
  world's (a bridge, a lift), a linked portal within 72, and the box of any fizzler or faith plate, also one that is
  off. No answer from the game means not free. All these are left out of one sweep (`EngineBridge::sweep_past`), so what
  is behind them still counts.
  - Where the floor between its ends isn't even (a kerb, a stair, a dip), the body is asked for along that floor, its
    head over the higher side of each step. More than 18 between its highest and lowest floor isn't free.
- **The search** tries 32 pieces a tick for at most 60 ticks, while P stands and turns toward its target. From a floor
  that isn't the world's there is no way. A way of more than 300 ticks is none.
- **The walk** goes from corner to corner at 175 units a second, P's view turning up to 6 degrees a tick, with its feet
  on the floor that is there: up a step in one tick, as a player is. P begins to crouch 24 ticks before a low piece, and
  doesn't go on it before the game has it crouched. The rest of the piece it is on is asked for again on every tick. A
  player in its way, or what they hold, is given 60 ticks to leave. At the end P turns to where its run looked, and only
  then does its clock go back.
- **The fade takes over** where it is when something came into its way, when the player stays in it, or 600 ticks after it
  set off.
- **Where to** is asked again when it is there, as after the teleport. It walks on to an earlier tick twice at most, and
  fades after that.
- **The player makes it after all:** P walks back over the ground it came by to the place it left, and plays on.
- **A savestate** keeps no way. Loaded, a P that fell lies where it was on its way then, and gets up again. Any other P
  is back at the place it left at once, in sight, though it was seen on its way as the savestate was made. What it set
  off for is counted anew (the player's 60 or 300 ticks, a cube's 30), and then it sets off again.

With "Recording details" on, the log says at the load how much ground there is, and for each search how many pieces it
tried, in how many ticks, and what they cost. `m_walks` and `m_fades` of `way_counts_t` count both.

**Seen in game** (`tests/game/partner_recover_walk.cfg`, hidden, Windows): on Buttons, Orange walks back for its next cube
in 57 ticks. In the other scripts it fades: some 2900 units to go, a portal beside its way, or no ground of its own to
its target. The ground is 218 places on Buttons and 150 on Team Retrieval, 3 to 5 KB. The searches there took
one tick each, for 5 to 19 pieces, and 0.1 to 0.4 ms.

### The player's next try

`player_uses.{h,cpp}`. The run's uses (`m_uses`) are R's touches of what P made ("Ties"), each with the landing before it
and the one after it. In play P knows which they are done with (`m_used_to`), and looks at the next one only, with those
that share its landing.

- **P goes back for them** when that use's thing was made and is gone, and the player waits for it: known,
  touching nothing of P's, and within `ready_reach` of where the run's R was from the landing before the use to the use.
  - In the air they still wait (`follow_wait`): one who hops, or hangs in an entry tube after a respawn. The wait begins
    anew when a flight takes them further than `ready_reach` from their last place on the ground, or from where it last
    began anew. One in the air since they touched the thing doesn't wait.
  - One who plays a recorded run may stand in the air for good, before a floor that is gone. Still for 10 ticks they count
    as on the ground (`m_runner_still`).
  - One who stands in a door that has shut again waits for it, and isn't using it.
  - For how long: 60 ticks (`need_tried`) in a row when they tried it, died or fell back since it was made, else 300
    (`need_waited`). A death or a fall back counts for every later use too, until P makes its thing anew. After two goes
    without such a sign, 30 s (`need_rested`): slower, but never for good.
  - P finishes the step it is in. It leaves from a floor, with no act of its own in the next 30 ticks (`act_ahead`), or
    from where it stands: the act it stands before won't come. That says when it leaves, not how long they wait, as a run
    hops all the time.
  - A carry it is on it finishes. Where it stands or rests it leaves in the middle of one too: it puts the object down
    there, which is put in its place for the pickup when P comes to that again ("A lost cube"). When P turns round it takes
    the object up again. One that the player took meanwhile stays theirs.
- **A player who is only late never starts it** where a keep holds P: until they touch the thing P stays before the act
  that ends it, so it is there, however long they take and whatever they do.
  - A thing used twice with other ground in between has two keeps. With recovery on, the first touch doesn't end the
    second one as long as they are on the run's way from the one to the other (`uses_again`).
  - After a **ready** tie, or none, P can end the thing before they used it: P jumped as they got in place, and they didn't
    go. They can't make that use without P, so for one who then stands there P does come back, after 300 ticks.
- **Is it there** (`use_there`): a pair, or the pair a bridge or funnel comes out of, is up where the run had it or within
  `portal_reach`; a gate reads one of its open values; P's body stands where they used it, also in a rest; the object
  exists. What can't be read, a moving part too, counts as there.
- **What P's button gave them** (`given_objects.{h,cpp}`) counts too (`add_given`): a cube or ball that fell out of a
  dropper within 120 ticks (`drops_within`) of P's press, and that the run's R took. P knows ours by its fall
  (`drop_given`), or by the player taking it where the run's R did (`take_given`). One they catch as it comes by has a
  ready tie too, at P's last place on the ground before the press. It is lost (`given_lost`) when it is no more, or when
  they came too late to catch it (`not_caught`) and it lies out of `own_reach` of where the run's R did. It counts too when
  it lay in the dropper from the map's start. Once they stand
  before the use again, at a place the run left before its own was gone, they aren't done with it any more
  (`follow_gone`), and P goes back to its press. Seen on Red Racer.
- **What they are done with** is asked every 10 ticks they are on the ground, from where the run's R was within
  `ready_reach`: uses the run had behind it whenever it was there are done, and those it had yet to land from are not, so
  one who fell back needs them again. Where the run came by before and after a use, it stays as it was. A use they touched
  is done where they land as the run did (`landing_ticks`, and not from under it, `landing_climb`), with those the run had
  landed from on the way there. On another route nothing changes.
- **In doubt** (`doubt_uses`): at a place where the run waited for a thing and came by again later, one who fell back looks
  like one who is done. When P's track and they have both stood still for 300 ticks (`need_waited`) and that thing is
  gone, they need it again.
- **After a death** (`player_spawn_event_t`) they are done with what the run had done when it first came by there, or with
  nothing. When the run's R died too (`m_runner_deaths`), came back there, and ours had done as much by then, it is the
  run's own death: they are done with all the run had done by it, and it is no sign that they need anything.
- **Where to:** 12 ticks (`use_lead`) before the act that made it, of a pair the first shot of a portal that is gone, then
  as for a fall (`find_target`). Also from before a death of its run since: the player may need what it made by then.
- **They make it after all:** as long as P is on its way it is asked each tick. When the thing is back, or they are past
  it, P turns round, comes to the place it left and goes on, and nothing of its run comes again.
- **There again,** P's keep holds the thing for the next try as for the first, and where they have to be for it is
  waited for again. That goes on for as long as they try.
- **What P needs there may be the player's to make again:** a timed door that their button opened, which has shut since.
  P stands at its takeoff before it. On their way to that button they are told to get in place; past it they are told what
  is missing ("Waiting for the door"). P goes on as soon as they are back in place for it. No other target helps when that
  door lies between the act and what made it: seen on Buttons, where Orange has to pass it between the pair's two shots.
- **They are done with it, and P isn't there yet** (`catch_up`): P stands (not at a tie) or rests before the tick it left.
  Once the player is past what P went back for, with it or without, and needs nothing else of that part of its run, P
  goes on after 60 ticks (`need_tried`), the same way. One who is only late isn't past it, however long they take.
  They need something else while the next thing is gone, or a later one stands again and that part would end it
  (`still_theirs`).
  - **To where it left,** or the last tick before it that P can stand on. When it left in the middle of a carry, to
    before the pickup. When our game has lost something the run still
    had there (`lost`: a portal that a shot of the second time took away, a timed button that ran out), only to 12 ticks
    before that act, and P does it again.
  - **What it leaves out** counts as done, as it was the first time (`leave_out`). With no place to stand on before a lost
    act, that act is done for P.
- **After its run's end** and in a rest P still looks after them. The end is told once. When its way from there is cut
  short, by a load or because it plays in Exact since, P is put back where its run had ended.
- **A savestate** keeps what they are done with, their signs and how often P went. The wait begins anew after a load.

**Seen in game** (hidden, Windows, Buttons, Blue driven, the partner Orange), each finished:
- `tests/game/partner_recover_fling.cfg`: Blue misses and stands past its button. Orange comes back and says "Waiting for
  the door"; Blue goes back to its button, Orange makes the pair again, and Blue flings through it.
- `partner_recover_ahead.cfg`: the same, but Blue gets on without the pair. Orange goes on to where it had left.
- `partner_recover_death.cfg`: Blue dies and hangs in the entry tube. Orange comes back 60 ticks after that, waits for Blue to
  get in place, and makes the pair again.

### A lost cube

`lost_object.cpp`. A cube or ball P carries, or let go of, is gone from our game: dissolved, or its dropper gave another.

- **When it is lost:** it was found in our game before (in its hands, or on the flight it catches it on), and is no more while the run still had it for more than 30 ticks
  (`lost_ticks`), up to the end of its way once dropped. A run ends its cubes in fizzlers too, and that is no loss.
- **P goes back for it** after 30 server ticks to before its pickup (`redo_carry`). When P carried it there itself, to
  before the first of those carries (`first_carry`): the next one starts where that one did. Never past P's respawn. The
  chat says "Trying that again".
- **The old index is forgotten** (`forget_gone`), as another entity may have it by now. What the map does with an object
  (its relay) is set up on the next one, once.
- **It waits for the next one** at the last tick on a floor before it presses for it, or before its flight comes
  (`m_wait_at`), with a reason of its own, `object`, until one of these is there (`next_object`):
  - a free one within `match_reach` of where the run took it, whoever brought it;
  - one that falls as the run's did ("Falls"): P goes on in step with it, and it waits for P on its way down;
  - the one it had, lying elsewhere: it is put there for P;
  - for one it catches, a free one of that name.
- **The first time** it stands there too when the run's object had come to lie there by then and none of ours does, or the
  player still holds it. One that still moved in the run then, or that the player has put elsewhere, isn't asked for.
- **One the player brings in the run** (`given_by_runner`, `brought`) is P's: put down within `own_reach` of where the
  run took it, it is put there for P, and further off P waits for it.
- **What the player had in hand last is theirs** (`m_runners`), until P takes it from where the run took it, or it is gone.
  P never moves it, never takes it, and goes on without it as with a carry that is done. One the run's P took out of their
  hands it takes there too, each time it plays that pickup ("What it holds").
- **Its tries** are those of a fall: two, then two from an act of its further back, then P rests before the pickup, says "I
  can't go on from here", and tries once more after 30 s or when a portal comes up or moves. The next object from a
  dropper is no change: it came each time. They are counted at the pickup, and don't end while the object is lost.
- When its dropper gives no other one, P keeps standing for it. The player can bring one.
- **One the map has only once** (`find_only_ones`: no template of the map has its name, or it has none, as the cubes that
  Lasers and Rat Maze have from the start) isn't gone back for: P goes on without it. The painted cube at the start of
  the last level bounces about by itself and can be in the goo before P gets there. P waits for no such one that is gone
  either (`gone_for_good`): not when it comes there later or a second time, nor as its own work that is undone. What it
  was for may then stay shut, and P says what it stands for.

### Its own work undone

`undone_work.cpp`. P stands for a portal, a door, a floor, a funnel or a cube, and nothing the player has to do explains it.

- **When:** it stood for 10 s (`cue_after`) in a row, without a tie or a link (`m_alone_since`; what it stood at one
  before, or before it went back, doesn't count). Then every 10 ticks it looks for the last
  thing it did itself up to here that the run still had at this tick and our game hasn't:
  - a portal that is gone, or stands elsewhere;
  - a button that came up, one that the run had let come up by then isn't;
  - a cube it had put down that lay still there in the run, and doesn't in ours. What the player took is theirs, and what
    the run's own object did afterwards counts.
- **A pair of the player's** that is missing, or the player to stand on, is theirs to bring: P waits. For a pair of its own
  only its portals count.
- **A button that comes up by itself** runs out in our game while P only waits for a late player. So it counts only when what
  P stands for (the door, the moving part, the projector) moved within 120 ticks of its press in the run, or shut within
  120 of its coming up. A door that opened later than that from it and the player's press together, and then stayed open,
  isn't known as its work: P waits there. What stays as P left it (a portal, a lever, a cube) counts however long before
  the door it was.
- **For a dropper with a button** that it pressed itself, P presses it again when no cube comes. Not while the player
  has any object: the dropper would take that one away.
- **The first of two buttons that ran out** ("Presses made together", `ran_out_before`) it presses again at once, before
  the second. One of its presses that it makes again later starts from the first too.
- **With none of those** it is the player's part. P waits, and a player who is only late never makes it go back.
- **Where to:** 12 ticks (`use_lead`) before that act, or before the cube's pickup. Its tries and its rest are those of a
  fall, counted where it stood. The rest ends at once when what it stood for is there, or something else is missing, but
  not for a player who walks by.

**Seen in game** (`tests/game/partner_recover_cube.cfg`, hidden, Windows): on Buttons, Orange's cube dissolves in its hands.
Orange goes back, stands before the dropper with "Waiting for the cube", takes its next cube, and both finish. With a
player who falls at 40% of the same chamber's run (`amc_full_run.ps1 -Death`), Orange's first button runs out while it
waits before its second: it presses both again, and both finish. Not seen in game yet: the rest of its own work undone,
which only the unit tests cover.

## The session

- **It starts** on the Practice screen (Solo Co-op, practice mode), where **With recorded partner** is a coop
  chamber's default, and belongs to the player, not to one map: every coop map that loads arms the
  partner for it. It always plays the WR, whatever the splits compare against, and so does a takeover. When the WR was
  beaten while the chamber was played, the partner reads the new one as the chamber loads for a takeover
  (`takeover_run_differs`).
  A chamber without a demo of P's robot says so and plays without a partner.
- **Next chamber** on the run-finished panel leaves the map for the menu first, which ends a session, so
  it starts the next chamber with a partner again (`left_to_menu`).
- **It needs challenge mode**, except in a full run (below), which is what the Practice screen starts with its Challenge
  mode switch off. In a coop chamber played alone out of challenge mode the Session settings switch is locked.
- **It ends** when a single-player map, a level out of challenge mode or the menu loads, the mode goes to
  Run or the feature is turned off.
- **You play** (Blue or Orange): P plays the other robot. The setting holds P's robot
  (`recorded_partner_robot`; `orange`, the default, is You play Blue). Playing orange goes through
  `p2sr_switch_robot` at the level's start: the spawn, the triggers, the view and the ghost are orange's,
  the time and splits the run's. Changed while a session's chamber runs, it starts that chamber again
  (`RecordedPartner::start`) with the robots swapped (`RecordedPartner::frame`).
- **The scoreboard** shows an orange P under its runner's name, through the engine's `name2`, given back
  when the session ends ([re/coop.md](re/coop.md#the-second-players-name-855)). A blue P is the first
  player, whose name is the player's own Steam name: left alone.
- **Savestates:** each slot keeps the clock, the state of the links and ties, and whether P was off its
  track and why. Loading one puts them back.

### A full run

The Full game screen opens `partner_screen::PartnerScreen` for All Main Courses: the player's robot, where the run starts,
the download of its demos (`partner_sets/`) and Start. The Practice screen starts one at the picked chamber when its
Challenge mode switch is off.

`partner_session::PartnerSession` plays Cooperative: All Main Courses level after level, out of challenge mode. It is
practice alone: the fullgame timer is off meanwhile, and nothing of the player's saved coop progress is written.

- **Which run a level plays** is `RunPlan`'s: the level's own segment (`partner_sets/`), and in the hub the visit's. A
  visit's number is the course played last plus one. The hub loaded again before Course 5 is visit 6, so its restart is
  never an instant one.
- **Where it ends:** a session from a course ends as the hub loads, one from the Calibration Course as the credits do.
  Any other map, the menu and Run mode end it too.
- **A pick with Select chamber**, on the Practice screen, goes on from there while You play stays the same
  (`PartnerSession::start`). In a session of one course, a level of another course goes on as if
  the session had started there, so it ends with that course. In a whole run the hub then opens the course after it.
  With the other robot it is a new session, None plays the chamber alone, and Challenge mode has the WR's partner.
- **Its partner** is always adaptive and may go back in its run. You play, Partner timing and the boards aren't read:
  the session hands each level's demo over (`RecordedPartner::expect_level`, `play`).
- **The demos** of a level and the next one are in memory. One that isn't read when its level starts holds the run's
  start for 5 s at most. Then the level goes without a partner, which is said, and its restart tries again.
- **Its clock:** without a challenge mode timer the hold on the run's start tells when that came (`RunStartWatch`). It
  comes on the recorded run's server tick, or the partner's clock goes from where it did come.
- **The end of the recorded run** is in the lift, before the map puts the robot into the tube for the ride out
  (`last_in_lift`). Played on, P would be out of the lift, and with a late player the exit would never have both.
- **The level's end** (`RecordedPartner::let_go`): the partner's robot gets its controls and its damage back, and is
  placed again only once the next level has started. That is so from the first of these on: the relay an exit runs
  through (`ends_level`; Vault Entrance has none), the game holding both robots, `coop_level_transition`. The relay is heard before it opens a
  floor or blows the robots up. A robot held alone isn't placed, and goes on with its run afterwards.
- **The hub** is told how many courses the run has finished (`EngineBridge::set_finished_courses`), and the session's
  first level clears `glados_spoken_flags2`, so each reveal plays. In visit 5 the recorded players restart it. Once the
  partner's run there is over, the client says that the run restarts the hub here.
- **A coop lobby or an invite** ends the session and leaves its map first, and opens at the main menu
  (`coop_lobby::LobbyGate`). If the map isn't left within 20 s it doesn't open, and the player hears why. A match session
  that is there anyway ends the session with the next frame and leaves the map, too. Both hold until the player has left
  the split-screen game, also after the partner stopped. Why:
  [re/coop_campaign.md](re/coop_campaign.md#do-the-marks-outlive-the-map).

## What the player sees

- **In the chat** P says why it waits or fell, as a line of its own (`RecordedPartner::chat`, words in
  `partner_sync`). The line is local, never sent to a server, and carries the runner's name for either
  robot, in P's robot's colour. Each line comes once a wait; a wait that goes on again for less than 0.10
  is still the same one. Nothing is said when a wait ends, at a restart or in Exact:
  - why its body stands, from 0.10 s on: "Waiting for your portals", "You're in my way", "Waiting for the
    door", "A bridge is in my way", "I have nothing to stand on", "Waiting for the funnel", and the ties'
    three. When the object it takes next isn't there: "Waiting for the cube". Once it fell, what was missing: "Fell, no portals", "Fell, you were in my way", "Fell, the
    door was shut", "Fell, a bridge was in my way", "Fell, nothing to stand on" or "Fell, no funnel";
  - after 10 s at a link (`cue_after`), what for: "Waiting for your portals", "for the fizzler", "for
    your bridge", "for your press", "for the cube", "for the gel";
  - as it goes back for the player: "Coming back for you", once each time;
  - as it gets up after a fall, or goes back for its cube or its own work: "Trying that again", once a try. When it rests: "I can't go on from here. Restart level
    gets us both going". What is missing is in the "Fell, ..." line before it.

  With the client's chat off (its feature or the HUD), the line is only in the console: the client has no
  way to print into the game's own chat.
- **On the run-finished panel** the Splits tab lists P's waits in order: what for, our run's time when
  it was over, how long.
- **In `p2sr_status`:** `partner body: on track`, `stands (<reason>)` (a keep with its thing: `stands (keep: funnel)`),
  `released (<reason>)`, `comes back (walks)` or `(fades)`, `comes back for the player (walks)` or `(fades)`, `rests
  (<reason>)`, `exact`, or `none`. The log's detail lines name each stand, fall and jump taken up again with its track
  tick and server tick.
- **Session settings > Recorded partner:** the partner's switch (`tool_recorded_partner`), You play and Partner
  timing.
- **The Practice screen** has a Recorded partner part on a coop map: You play, Partner timing, the run it
  plays with its runners and time, and its demo's state. Showing it starts the download. Without a demo (none, a failed
  download, or a board that can't be reached) Start plays alone; while the demo is on its way it starts, and P joins once
  it is there. With a partner online there is no recorded one.
  With Challenge mode off the part is about the full run's level: its runners and time, how far the run goes on, and the
  download of the run's demos, which only a press starts. Start plays alone until every level it goes on through is
  here. Partner timing is gone, as that partner is always adaptive. In the hubs and in Art Therapy, where the run can't
  start, one line says so.
  In Practice, except with a partner online, the pause menu's Select chamber opens the same screen
  over the paused map. What is chosen there is written only as a chamber starts, because a new You play would start
  the paused one again at once.
- **Who was which robot:** where the board doesn't say it, the downloaded demo's sign-on does
  (`Boards::learn_robots`).

## Testing

A player driven along the recording P comes from proves little: it is never late on its own, never
elsewhere, never in the way.

- **Unit tests**
  (`tests/test_partner_{body,clock,given_objects,links,lost_cube,own_fall,player_uses,recovery,relations,sync,walk,way}.cpp`):
  each rule on recordings made in the test, with a fake game. With `P2SR_TEST_DEMOS` (a folder of `board_<id>.dem`) and
  `P2SR_TEST_GAME` they also read the record demos; "partner relations record pairs" prints the ties of every pair and
  side, and fails when a link or tie would stand P in the air.
- **`tests/game/partner_full_runs.ps1`**: each chamber's record on both sides, one hidden game each. On
  the record's pace a stand of more than 2 ticks, a fall or a finish more than 6 ticks behind fails.
  - **The driven player has a body** (`-Drive body`, the default): it takes the next step of its run only
    where our game lets it. `-Drive exact` places it on its run's clock, through whatever is there. It
    knows of the other robot only what its own demo saw, plays its run and nothing else, walks through
    the partner, and gets no cube that isn't where its run found it. It can die. With a body it spares the
    partner's portals it still needs as P spares R's ("The run's portals"): a person sees them too.
    One that died where its run died goes on from that run's respawn and counts apart; any other death of it fails the run.
  - **When our run starts** is the game's own doing, once both players' statistics came. The Start column says when that
    wasn't the run's tick: the map's timers don't fit the run then, and a run that failed so is worth another game.
  - **`-Late <ticks>`** makes it late for everything by as much; with **`-LateAt`** it waits later in the run, as with an
    object in its hands.
  - **`-InWay`** lets it stand in P's way: it stops at P and makes no room. A run that ends with the two standing for
    each other isn't P's fault and says "look".
  - **`-BothSpeeds`** plays each game fast, a tick a frame, and in real time at up to 999 frames a second. The two have
    to end the same way.
  - **`-Player`** drives it by someone else's slower run. Only the record's route has to work: the runs on
    another one are listed in the script (`$otherRoute`, `$unsure`) and may end as **split**, the partner
    standing for something that run never gives. **FAIL** and **fell** count against the partner.
- **`tests/game/partner_off_recording.ps1`**: a player who does something else: absent, in the way, in
  place but not shooting.
- **`tests/game/amc_full_run.ps1`**: the full run's 40 levels on their own segments (`src/data/partner_segments.cpp`),
  on both sides, one hidden game each, started through the session. The driven player has a body, and both may go back. A
  level works when the game goes on to the next map by itself and P let its robot go.
  - **The driven player stands for a person who knows the run** (`p2sr_test_drive_recover`): they wait for P, get up after
    a fall, and go back for what P still needs of them, by the rules P has. One who runs on to the run's end without P
    says nothing about P: nobody plays so.
  - **They get out of P's way** (`TestDrive::make_room`): when P has stood for them for `blocked_ticks` (60), they go back to
    where their run last stood clear of P's next steps, and come on 60 ticks later.
  - **`-Late <ticks>`** makes the player late for everything by as much. **`-Death`** lets them fall once, 40% into the
    run (`-DeathAt`).
  - **The table** says how often each of the two fell and P went back. That fails nothing.
  - It takes a folder with the runs' demos: `tests/game/amc_session_download.cfg` makes one, with the partner screen's
    own Download.
- **What a player would notice at once** fails a game of both scripts (`TestDrive::watch_partner`). Each server tick of a
  game in test mode looks at P where our game has it, against the run's tick it stands for (`Replay::player_tick`):
  - crouched in the air for more than 3 ticks, and no crouch of its run within 3 ticks;
  - what R held the tick before is in P's hands, and its run took nothing out of R's hands within 12 ticks;
  - a hit that would kill P came (`UnhurtRobots::deadly_hits`), also one that was kept from it: it stands where a robot
    dies. Hits in a row count once, and one where its run died doesn't. Windows only
    ([#2437](https://github.com/aIIison/client/issues/2437)).

  The log has a line for each, `test_drive: FAULT on <map> at run tick <tick>: <what>`, and the result repeats it. A
  `NOTE` line fails nothing and is in the Notes column: P's full width (16, where its body has 13) is in a door for more
  than 3 ticks. It knows only the doors on P's way. A crouch and a door count only while P is on its run.
- **`tests/game/amc_session.ps1`**: a full run's parts, one hidden game each: starts, the Hub 5 skip, one run from the
  Calibration Course through the hub to the end of Course 1 with a driven player, going on after a savestate, a restart
  or a pick, a start from the partner screen, and a coop lobby, an invite and a match session during the run. None of
  those three is real: `p2sr_test_lobby host|invite|session|off` stands in. It takes a folder with the run's demos.
  `p2sr_test_full_run <map> <blue|orange> [drive]` starts a session in test mode, and `p2sr_status` shows it.
- **`tests/game/partner_*.cfg`, `recorded_partner_*.cfg`**: one case each, what to expect at the top.
- **A person playing it** is the only test of how it feels.

**Commands** for these tests; `p2sr_practice_partner <map>` starts a chamber with a partner as the
Practice screen does, the others exist only with `-p2sr_test`:

| Command | Does |
|---|---|
| `p2sr_test_drive <0\|1> <demo> [run ticks] [other demo]`, `off` | drives a player from a demo from the next level start of its map (single player too), with the other robot's demo of the run read too as P's is. A relative path is in the user data folder. Without the run's timer the start comes from `run ticks`, else from P's clock when it is the same run |
| `p2sr_test_drive_hold <0\|1> <ticks into the run> <ticks>` | makes the driven player wait there |
| `p2sr_test_drive_miss <0\|1> <ticks into the run> <back to> [then back to]` | lets the driven player fall there, once. 120 ticks after it landed it is on its run again at `back to`, stands there for 300 ticks, in that try only, and goes on, from `then back to` when that is given. One that died goes on from where its run first stood near its respawn, the same way; one that died where its run did (`run_respawn`) at once from that run's own respawn |
| `p2sr_test_drive_adaptive <0\|1>` | the driven players have a body, as P has |
| `p2sr_test_drive_recover <0\|1>` | those with a body go back in their run as P does. `p2sr_test_drive_miss <0\|1> <ticks into the run>` lets such a one fall there, and it gets up by itself |
| `p2sr_test_drive_in_way <0\|1>` | they stop at P and make no room for it |
| `p2sr_test_drive_swap_portals <0\|1>` | they shoot each portal with the other button |
| `p2sr_test_partner_hold <ticks into the run> <ticks>` | makes P stand there |
| `p2sr_test_partner_recover <0\|1>` | P may go back in its run, from the next level start on |
| `p2sr_test_partner_back <ticks into the run>` | sends P back there |
| `p2sr_partner_gates` | prints the run's gates |

A drive (`TestDrive`) prints every 5 s how far its player is from the run, compares the drawn view and the
crouch each frame and the drawn motion every 1/60 s, and writes the frames to
`logs/test_drive_<player>.csv`. The drawn view is read out of the world-to-screen matrix, which in Solo
Co-op is the other player's, so there only the server's side is compared.

## Limits

- **No real network.** Both robots are split-screen players of one client: no latency, no prediction.
- **P plays a run, it doesn't improvise.** With a player who takes another route it stands for something
  they never do. The status and the HUD say for what.
- **Not checked:** where a faith plate or a funnel sends P (it follows its track there), loose objects in
  its way, a door that never changed in the recording, the gel under a move.
- **Read wrong:** a hit slower than `bump_loss`, and one on a bridge that isn't square to the world (its
  box is bigger than it). A chance bump before the way out can't be told from a block.
- **Not kept:** a pair of R's own for the gel, laser or object that goes through it when P shoots it away.
- **A moving part's second move** in a run isn't checked at the takeoff.
- **Between a guest's packets** the path is filled in.

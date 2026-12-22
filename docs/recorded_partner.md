# Recorded partner: playing like with a real player

The plan for practising a coop map with a partner played back from a board run's demo
(#848). Today's feature (#797, `src/features/recorded_partner/`) starts Solo Co-op on one map. The
other robot runs the demo's recorded inputs through the engine's command source (#796) for its
view, shots and uses, and each server tick it is placed where its run was, with the game's own
movement for it off, the way p2-practice plays a partner (#1108, #1129, below). Without the
engine's placement it doesn't play at all, and `p2sr_status` says why. It follows the session's chamber
changes (#854), and the player picks their robot (#855). What it drops lands where the
run's did (#914). This document covers what each build-out step changes and
why. The steps are separate issues, listed at the end. The game behaviour it relies on is in
[docs/re/coop.md](re/coop.md#a-recorded-partners-timing-pings-and-taunts-848) and
[docs/re/demo_playback.md](re/demo_playback.md).

## What a recording holds

Each runner of a coop board run uploads their own demo. The partner plays from the demo of the
player who was its robot, as `Boards::partner_demo` picks it today. The measurements are from
board demos copied out of the archive (docs/re/coop.md, "A recorded partner's timing").

| What | Where in the demo | Notes |
|---|---|---|
| Inputs, every tick | `dem_usercmd`: angles, moves, buttons, impulse, mouse (#795) | each carries its `tick_count`, the server's tick the client meant it for |
| The server's tick | every packet starts with `NET_Tick` | the same ticks in both runners' demos |
| Position and view | each packet's command info | the recording player's own view, as their client predicted it |
| Key binds of the radial menus | `dem_consolecmd` `+mouse_menu`, `+mouse_menu_taunt` | the ping or taunt picked from them is **not** recorded |
| The other robot, portals, cubes | the packets' entity updates | read for the runner's taunts (#856) and what they carried (#914) |

The host's demo has a packet every tick, and its commands' `tick_count` equals the server's tick.
The guest's demo has a packet every 3 or 4 ticks, starts 170 to 270 server ticks later than the
host's (it joins after the load), and its commands run 0 to 5 ticks ahead of the last packet
(median 1 to 2). The run's server ran a guest's commands later than their `tick_count`, a
round trip after it (#912, below).

## The timeline: the server's clock

**Before #852:** the server's tick since the level started was lined up with the demo's own tick,
counted back from the demo's end by the run's final time. A demo's own ticks don't follow the
server's one for one: the difference changes while the game waits for the start
(docs/re/demo_playback.md, "Switching sides"). Within a run it is nearly steady, but the demo's
end sits 1 or 2 ticks off it, one run in 30 moved by 20 ticks, and a demo that starts less than
its run's time before its end had its start clamped to its first tick (Catapults' WR: 9 ticks
early).

**Since #852:** the partner's command for a server tick is the recorded command whose
`tick_count` is the same distance into the run. The run's start is on the server's clock too: the
last packet's `NET_Tick` less the run's final time and the 16 ticks it records on, as `WatchedRun`
(`src/features/demos/watched_run.cpp`) already counts a coop board run. In Solo Co-op the
level's start is ours. Every recorded command then runs on the server tick it was made for, with
no demo-tick conversion. Pull-backs use the same clock: a packet's position is keyed by the
`tick_count` of the last command before it, as the position a client records is its own
prediction up to that command (not the server's position at the packet's `NET_Tick`, which is
behind it by the guest's lead).

In the game (Windows, the test's player standing still, so the partner gets stuck where the run
needed the other robot) the pull-backs on Catapults' WR went from 108 to 95, the first 60 ticks
into the run instead of 20. On Doors, whose demo's two clocks agree, nothing changed (65 and 68).
Most pull-backs come from the world not being the run's, which steering (#853) is for: with it,
Catapults went from 95 to 16 (below).

**A guest's demo without the timer (#954).** The partner's run starts where the run's challenge
mode timer did (#916, below). A guest's demo usually carries that timer (the host player's
`fNumSecondsTaken`), but not always. On Laser Crusher's WR (9.41, Nate & Lathil), the guest's demo
begins at server tick 412, after the timer started at 384, and has no timer value at all. Its run
was then placed by the run's time before the demo's last packet, clamped to its first packet:
412. That put the partner 28 ticks (0.47 s) ahead of the run. It landed at 1.80 s on our timer
instead of with the other robot, and reached the flags 26 ticks early. With a player in the other
robot, anything there that waits on the partner could finish early too.

Since #954 the partner also gets the other robot's demo of the run (`Boards::partner_demo` keeps
one download per robot). It takes the start of the other demo's timer when that demo had the timer
later than its own (`share_timer`): both demos have the same server ticks, and the two are of the
same run when their last packets are within a second (`same_run`). A guest's demo seldom has the
timer after its first second, so it can miss a restart: Turret Assassin's WR (111200, 111201) has a
timer from 339 in orange's demo, last at 345, and the run's own from 349 in blue's (#1553). Of the
48 records, that is the only pair whose demos disagree. Laser Crusher's two demos show that they
share the ticks: both robots touch
the ground at server tick 522 to 523, 138 to 139 ticks into the run. Without the other demo, or
with one of another run, the partner keeps the old placement.

In the game (Windows, hidden run of `tests/game/test_drive_laser_crusher.cfg`: blue driven from
Nate's demo, the recorded partner orange from Lathil's):

| Laser Crusher | Before | After |
|---|---|---|
| Partner's run start | 412 (first packet) | 384 (the host's timer) |
| Orange lands (eye below 100 units), ticks into our timer | 108 (1.80 s) | 136 (2.27 s) |
| Blue lands | 133 | 133 |
| Flags: orange, blue (server ticks) | 651, 677 | 676, 676 |
| Run time | 564 ticks (9.40) | 564 ticks (9.40); the board's 9.41 |
| Pull-backs | 9 | 5 |

In the WR orange lands a tick after blue (by its positions every 3 ticks); here 3 ticks after. The
Lasers WR's guest demo has its own timer and is unchanged: start 321, 1096 ticks, the same portals.

## Behaving like a real player

| What it does today | Why | Fix |
|---|---|---|
| Starts off its run by a few ticks | the demo-tick timeline (above) | the server's clock (#852) |
| Drifts, then jumps back | small differences add up; a pull-back is a teleport with the recorded velocity | steer instead of jump (#853, below) |
| Misses buttons | drift at the moment of `+use`, or a press on the wrong tick | the server's clock; a hard sync on each `+use` (#853) |
| Portals land elsewhere | a portal's trace starts at the eye: a few units or a tenth of a degree off moves the portal or fails it | a hard sync on each shot (#853) |
| Drops a cube in the wrong place | our physics carries it on after the drop | the run's path from the drop to its rest (#914, below) |

Steering, pull-backs and hard syncs below were removed by #1129: placement on its run every tick
replaced them ("1:1 with p2-practice", near the end). They stay here as the record of why.

**Steering (since #853):** within the pull-back distance, each tick sets the partner's velocity
to the recorded one plus the distance left over 4 ticks (`steer_velocity`), through the engine's
teleport with only a velocity. It gets there without a visible jump. Beyond the pull-back distance
it still moves back at once, as before, and only that counts as a pull-back. Where the recorded
path crosses a portal (a step faster than a player can move) it isn't steered: the portal moves
it, and a portal it missed leaves it beyond the distance. The recorded path between a guest's
packets (every 3 or 4 ticks) is filled in along a straight line (`path_at`), for both the steering
and the pull-backs.

**Hard syncs (since #853):** when the engine asks for a recorded command that presses `+attack`,
`+attack2` or `+use` (held in it, not in the command before), the partner is first put on the
recorded path where the command before left it, with the command's own view angles, and its
velocity. Its command then runs, so the shot or use starts from the recorded eye. Each command
syncs once, though a batch's older commands come again. A batch of several new commands is synced
for its pressing command before any of them runs; in Solo Co-op a batch holds one.

In the game (Windows, the WR's orange partner, the test's player standing still as in #852;
`tests/game/recorded_partner_catapult_1.cfg` and `recorded_partner_laser_crusher.cfg`):

| Run | Jumps back before | After | Partner's portals before | After |
|---|---|---|---|---|
| Catapults | 95 | 16 | blue at (-2912.0, 256.0, 127.6), run tick 508; blue at (-2816.0, 287.2, 127.4), 657 | 3 hard syncs; blue at (-2912.0, 256.0, 127.6), 508; orange at (-3149.2, 83.8, -2.1), 597; none from the press at 656 |
| Laser Crusher | 98 | 10 | blue at (3040.0, -1254.2, -72.0), 627 | 3 hard syncs; blue at (3040.0, -1255.5, -72.0), 627 |

The run's own portals aren't in what the client reads of a demo (above), so they can't be
compared directly. The shots both runs fired land on the same spot (within 1.3 units). On
Catapults the synced partner also placed the orange portal at 597 that the drifted one missed,
and its press at 656 placed no portal where the drifted one re-placed its blue one; which of the
two the run did needs the run's portals from the packets.

**Where it looks (since #931):** each frame the partner's own view on the client is set to its
run's view where the client draws it, as the test drive's is (`Replay::view`, below). The server
already had the right view, from the replayed commands. But in Solo Co-op both robots are
split-screen players of one client, and the partner's model and portal gun, as the other robot
sees them, aim with that client's view of it, which nothing had set. It stayed where it was at
the start, so the partner faced and aimed in one direction the whole run.
`EngineBridge::set_view_angles` acts for the other split-screen player through
`SetActiveSplitScreenPlayerSlot` ([engine_events.md](re/engine_events.md)).

In test mode the partner checks its view once a tick against its run's view
(`check_view`): on the server (its last command's), on the client, and the eye angles the server
sent for it. For each it gives the mean and the most apart, the mean pitch and yaw offset, and
which shift of up to 4 ticks comes closest (a lag). It prints them when the partner stops
(`tests/game/test_drive_coop.cfg` turns it off at the end). Lasers, the WR's orange partner
(hidden run, uncapped):

| Partner's view, against its run's | Before | After |
|---|---|---|
| On the server | 0.42 degrees apart on average; no offset, closest with no shift | 0.40; the same |
| On the client (what its model aims with) | 60.0 on average, 172 at most; it never moved | 0.00 |
| Eye angles the server sent | 4.4 on average; closest one tick earlier (3.1) | the same |

The most apart on the server, 60 degrees, is likely a single tick at a portal crossing, where
the run's view turns at once. The sent eye angles arrive a snapshot later and at 11 bits. The
game's result (1097 ticks before, 1096 after) and every portal of both robots stayed the same.

**What to send instead of inputs:** if a shot still lands elsewhere (the player's portals or a
moving surface changed the world), placing the recorded portal outright needs the run's portal
positions. Those are in the demo's entity updates, which the client doesn't read. The hard syncs
come first. Reading portals from the packets is a later step, only if the hard syncs aren't
enough in practice.

## Ping

A real partner's inputs reach the server late. On the host's screen this shows as:

- the partner's actions take effect a few ticks after its client made them;
- after a late packet, several of its commands run on one tick.

What the game makes of it on the server side is already measured. The guest's clock runs 0 to 8
ticks ahead of the server, and the coop spawn fix (#624, docs/re/coop_spawn.md) puts its respawn
and drop on the server's clock.

**Decision: the partner runs each command when the run's server did (#912).** #852 took a
command's `tick_count` for the tick it reached the run's server. For the host it is; for a guest
it isn't: the server ran a guest's commands a round trip later, 3 ticks on Buttons' and 4 to 6
on Lasers' orange board runs (docs/re/coop.md, "A guest's commands run a round trip late"). Its
recorded positions are already on the server's clock, so the partner pressed early against its
own path: before the fix, a shot or a use was synced to the eye from 4 to 7 ticks before the
run's and missed (Buttons' second room), and a cube was dropped from there. Every packet a demo
got names the newest command the server had by then, so the demo says its own lag:
`demos::command_lag` takes the fewest ticks late in each second of packets and their median over
the run, and `to_run_clock` puts each command that much after its `tick_count`. The guest's
positions take their packets' server ticks (`demos::take_server_ticks`): its client's clock runs
a few ticks off the server's. A host's demo,
and every Solo Co-op recording, measures 0. A demo whose packets name none of its commands runs
as before. The player's own side still gets no latency: in Solo Co-op both robots are local
split-screen players, and a delay of the player's own commands would only add input lag (Limits).

In the game (Windows, the test's player standing still), with the orange board runs above: on
Buttons (3 ticks late) every orange portal the partner can make lands where the run's did, the
second room's floor portal 0.6 units off where it was about 10 before; the shot through blue's portals
needs blue's. On Lasers (4 ticks late) all four orange portals land exactly, the first of them
where it used to land 70 units off, and the reflection cube is picked up again and carried
through the chamber, where before it stayed 2000 units away. Each sync moves the partner at most 8
units. Left over: each cube the partner drops comes to rest 35 to 40 units further along its
carrying direction than the run's, which stopped where it was let go. The run's server moved
the guest's cube differently (it switched between its two carrying modes before each drop).
#914 puts the dropped object on the run's recorded path (below).

Approach informed by PortalRex/p2-practice (reference only, no code taken): its partner never
replays commands; it places the robot, its portals and what it carries from the run's recorded
server state, so a guest's latency never arises there. Ours keeps replaying the recorded inputs
(#796, #852), so it lines them up with the server's clock instead.

## What the partner drops

**Before #914:** the partner carried and dropped objects with its inputs alone. Our server let
the cube go on along the carry, where the run's server stopped it where it was let go (the guest's
cube was switched to the other carrying mode before each drop, docs/re/coop.md, "What a coop
player carries, in its demo"). On Lasers that left the reflection cube 36 and 42 units from the
run's, off the laser's socket.

**Since #914:** when the partner's demo loads, `demos::read_carried` reads what its runner carried
from the demo's entities: the object, the last packet it was in hand, and its path (position and
angles at each packet) from there until it slept, the other player took it or 10 seconds passed.
`drops_from` makes each one a drop on the run's clock: from the tick after the last packet in hand
to its rest. At a drop's first tick the partner finds our object (`match_entity`): the entity in
the run's own index, when it is a carriable class within 96 units of where the run had it, else
the nearest carriable one within that; none, and the drop is left alone. Each tick until its rest
it is moved onto the run's path, with the run's angles and the path's velocity (the step between
two packets, in between filled in along a straight line), and still at its end, through the
engine's teleport (`EngineBridge::move_entity`, the slot the partner's own pull-backs use). It
moves only what the run's partner carried, and only while the run's object settles. A restart or
a savestate to an earlier tick looks for the objects again. Without the engine's teleport the drop
goes where the inputs put it, and `p2sr_status` says so once.

In the game (Windows, `tests/game/recorded_partner_drops.cfg`, the WR's orange partner on Lasers,
the test's player standing still; where our cube rests just before the partner picks it up again,
against where the run's slept):

| Drop | Before | After |
|---|---|---|
| First, the run's at (-1792.2, -190.3, -557.5) | (-1814.3, -162.4, -557.5), 35.7 units off | (-1792.1, -190.3, -557.6), 0.1 units off |
| Second, the run's at (213.9, -154.2, -557.5) | (253.3, -168.1, -557.5), 41.8 units off | (213.9, -154.2, -557.6), 0.1 units off |

Our cube is the run's entity (104) both times, found 9.4 and 4.7 units from the run's at the
drop. After the first drop the laser now reaches its socket (`lgrid_laser_socket_7_light` on and
the socket counter up), until the partner picks the cube up again as the run did: in each of
three runs with the fix, and in neither of two without it. The second drop powers nothing either
way.

Approach informed by PortalRex/p2-practice (reference only, no code taken), which places the
objects a partner carries from the run's recorded state.

## Chamber changes

**Before #854:** the partner stopped on any map load that wasn't its map.

**Since #854:** the partner belongs to the session, not to one map. A session starts with
**With a recorded partner** on the Practice screen (Solo Co-op, practice mode, the feature on).
While it is on, every coop map that loads arms the partner for that map, its run chosen as for
the first: the Board tab's run for that map, else the WR. That covers:

- the game's own transition and a `changelevel`;
- a chamber picked from the pause menu's chamber list (its `changelevel` keeps Solo Co-op);
- a restart, the same map (unchanged);
- **Next chamber** on the run-finished panel. It leaves the map for the menu first, which ends a
  session, so the panel's Next starts the next chamber with a recorded partner again when the
  session was ended by that menu and no map loaded since (`left_to_menu`). Without that, Next at
  the menu would open the coop lobby, as Solo Co-op has no partner there.

The session ends when a single-player map or the menu loads, the mode goes to Run, the feature
is turned off, or the Practice screen starts a map without a partner. The menu ends it only once
a level of it has started, as the Practice screen's own start passes the menu before its load. A
map without a demo of the partner's robot says so and plays without a partner. The session goes
on, so the next chamber has one again.

In the game (Windows, `tests/game/recorded_partner_chambers.cfg`): the WR's orange partner on
Doors, the chamber finished and Next chamber to Buttons, then `changelevel` to Lasers. Each map
read its own run's demo (419, 1081 and 1108 commands) and the partner moved through it.

## Playing as orange

The player picks their own robot (#855): Settings > Practice > Recorded partner, **You play** (Blue or
Orange). The partner plays the other robot from the demo of the runner who was that robot. The
setting key stays `recorded_partner_robot` and keeps its meaning, the partner's robot (`orange`,
the default, is "You play Blue"), so a saved config keeps the same partner. Playing orange goes
through `p2sr_switch_robot` (`in_forceuser`) at the level's start, so the player's robot is the
second split-screen player. What follows from that:

- **Spawn and team triggers:** the player is the orange robot's entity, with its spawn, the team
  filters and the orange triggers and splits.
- **View:** the full-screen view follows the controlled robot (#772).
- **HUD and timer:** a coop run's time and splits belong to the run, not to one robot: the timer
  compares against the run as a whole (the board's splits fold each player's half into one
  checkpoint). The ghost is the one per-robot comparison: it follows the controlled robot, so
  playing orange races the orange runner's demo.
- **Scoreboard:** an orange partner is the second split-screen player, which joins as `split`.
  Once the level has it, it is renamed after the runner (the name in the partner demo's header)
  through the engine's `name2` setting, kept out of the game's config while renamed and given back
  when the session ends ([docs/re/coop.md](re/coop.md#the-second-players-name-855)). A blue
  partner is the first player, whose name is the player's own Steam name: it isn't renamed, as
  changing `name` goes to Steam and the registry.

In the game (Windows, `tests/game/recorded_partner_orange.ps1`): playing orange with the WR's
blue partner, on Doors and then Behind The Scenes in one session, the player was the second
split-screen player (`in_forceuser 1`) at the orange spawn and stayed there while the blue partner
played its run, the orange ground split fired, the ghost raced the orange runner's demo and the
timer compared against the WR, and the player's arrival on the flags finished Doors. Playing blue,
the WR's orange partner was listed under its runner on the scoreboard, and `name2` had its old
value again after the session.

## Pings, countdowns and taunts

**What the game does:** the radial menus (`+mouse_menu`, `+mouse_menu_taunt`) send the choice to
the server as a client command. A ping or countdown is
`signify <name> <entity> <delay> <x> <y> <z> <nx> <ny> <nz>`, a taunt `taunt <name>`
(`CRadialMenu_SendCommand`). The server's `CPortal_Player::ClientCommand` handles them: it fires
`portal_player_ping`, starts the locator, and plays the taunt.

**What the recording holds:** the menu keys only. Across 300 coop board demos, 13 opened the
ping menu and 8 the taunt menu, and none holds a `signify` or `taunt` command. A client command
sent to the server isn't recorded. The choice does reach every client as the server's
`portal_player_ping` event and as the robot's taunt animation, in the packets' game events and
entity updates.

**Played (#856):** when the partner's demo loads, `demos::read_signals` reads its runner's
pings, countdowns and taunts out of the packets (docs/re/coop.md, "A partner's pings, countdowns
and taunts in its demo"), and the partner sends each at the same run tick as the second
split-screen player's own command:

| In the demo | What the partner sends |
|---|---|
| a countdown, or a ping with a delay: its `AddLocator` (user message 40) | `cmd<N> signify <name> -1 <delay> <position> <normal>` |
| a plain ping: only its player's pointing condition, for a second | a `look` ping where the run's view points at that tick, found by a VScript trace from the partner's eye and sent back as the partner through a `point_clientcommand` |
| a taunt: the taunting condition and `m_szTauntForce` | `cmd<N> taunt <name>` |

`<N>` is the partner's split-screen player (2 when the player is blue). A signal more than 3 ticks
late (after a jump) is skipped; a restart or a pull-back to an earlier tick plays them again from
there. A demo that isn't a two-player coop demo, or that can't be read to the end, gives none.
The **Partner pings and taunts** row turns them off.

**Checking it:** `tests/game/recorded_partner_pings.cfg`. No board run with a partner who pinged
turned up among the cached ones, so it was checked (Windows) with a demo recorded here: its
recording player set to orange and saved as the board demo's cache file
(`<data>/demo_cache/board_<id>.dem`, which the client takes as downloaded). A look ping at run
tick 290, a plain ping at 353 and a `laugh` taunt at 657 each played as player 2; with the row
off, none did.

## Settings and UI

Settings > Practice > Recorded partner, as now, with:

| Row | Kind | Default | Notes |
|---|---|---|---|
| You play | Blue / Orange | Blue | the partner plays the other robot; stored as the partner's robot (#855) |
| Partner pings and taunts | toggle | on | the runner's pings, countdowns and taunts (#856) |
| Partner timing | Adaptive / Exact | Adaptive | whether the partner waits where its run needed you (#1498); also on the Practice screen |

The pull-back distance and the pull-back notices went with the pull-backs (#1129).

- **Practice screen (since #857):** on a coop map, a Recorded partner part of the card above
  **With a recorded partner**: You play (Blue / Orange, the same setting as the Settings row) and
  the run the partner plays (the Board tab's chosen run, else the WR): its runners and time, and
  its demo's state (waiting for the board, downloading, ready, no demo of the partner's robot,
  couldn't be downloaded). Showing it starts the demo's download, so the start is quicker.
- **Board tab and finish screen board (since #857, per player since #1100):** while a recorded
  partner is offered, each player of a coop run with a demo has **Practice with this partner**
  (the target icon after their Watch and Video). It makes that run the chamber's chosen one (as
  Compare does, so the timer compares against it too), sets You play to the other robot, and
  starts the chamber with that player as the recorded partner. When the board doesn't say who was
  which robot (older runs: no `p1_is_host`), the client first downloads that player's demo and
  reads its sign-on (`Boards::demo_robot`, the same reading that fixes a run's roles once any of
  its demos is downloaded); the chamber starts when it has, or a notice says it couldn't tell.
  From the finish screen the chamber starts once the map is left, like its other actions.

## Driving a player in test mode

Since #915 one player's replay is its own unit, `Replay` (`src/features/recorded_partner/replay.h`).
It covers everything above that concerns one player: the server's clock with the guest's lag,
placement on its run, signals and drops. The partner plays through one Replay, and keeps
for itself the session, the boards' demo, the settings, the scoreboard name and the notices.
The engine bridge keeps a command source per player, so two Replays can drive both players at once.

The test mode's `p2sr_test_drive` drives one player with a Replay of its own (`TestDrive`),
for the showcase video and the game tests. It exists only under `-p2sr_test`:

```
p2sr_test_drive <0|1> <demo file> [run ticks]   (a relative path is in the user data folder)
p2sr_test_drive off
```

- It starts at the next level start of the demo's map and lets go on any other map.
- It never takes the recorded partner's player.
- A missing file, or a demo without inputs and positions, is refused with a console line.
- **The run's clock (#916).** The run starts where its own challenge mode timer did:
  `demos::read_runner` reads the first player's `fNumSecondsTaken` from the demo's packets
  ([demo_playback.md](re/demo_playback.md#the-runs-own-timer-and-crouch-in-a-demo)).
  - When our timer starts, that server tick stands for the run's start, so the run's elevator
    and the time before its first move play too.
  - Each tick after that, the run is where its timer had counted as many ticks as ours
    (`Replay::timer_ticks`), so the two timers stay together.
  - The recorded partner does the same with its demo.
- Without the run's timer, the start comes from `run ticks` when given (as the partner's from
  the board; the partner takes the other robot's demo's timer first, #954). Without them, a demo whose
  last command lies within a second of the partner's is of the same coop run and shares the
  partner's clock, as both runners' demos have the same server ticks. It does so too when the
  partner's run had its timer later than the demo itself (#1553). Otherwise the run starts at the
  demo's first packet.
- **The view (#916, #919).** Each frame the client's view is set to the run's view where the
  client draws its player (`Replay::view`, `EngineBridge::set_view_angles`,
  `IVEngineClient::SetViewAngles`).
  - That is the angles of the run's packets, which carry a portal's turn and the server's own
    view changes. Between a guest's packets, its command's angles are used.
  - The client draws its player between the last two positions it got, a server step (two ticks
    in single player) behind the newest. The view goes with it: the run's view a step behind the
    player's newest command, plus the time since that came, between the run's ticks
    (`drawn_tick`, `view_between`). Where the run crossed a portal in that step, the view is the
    newest, as the client shows the player past it at once.
  - Before #919 the view was set only on frames where the server's tick moved, for the tick
    after: it turned in 30 Hz steps and four ticks ahead of the player on the screen.
  - Between two packets at most `max_step` apart, the view goes evenly from one packet's view to
    the next's (#922); across a portal it is the next packet's at once. Single player's packets
    come every two ticks, and the command between two of them holds the view of the packet
    before: going through it, the view moved for one tick and stood still for the other (about
    22 ms of each 33 ms step, then 11 ms still). Packets further apart are filled in with the
    commands' angles.
- **Steering and crouching (#916, #919).** Steering keeps the player's own vertical velocity and
  pulls it toward the path. Before #916 it set the run's recorded velocity outright. Moments are 2
  to 4 ticks apart, so that velocity held a jump's upward speed a tick before the jump. It lifted
  the player off the ground without the jump, and a crouch held then finished in mid-air, which the
  game doesn't allow from the ground.
  - What a tick's steering added to the vertical velocity comes off it again the tick after
    (`steer_velocity`'s `steered_up`). Before #919 each tick's pull piled onto the last: an
    undamped spring that bobbed the player 4 to 8 units above and below the run in the air.
- **The player's tick (#919).** The server sometimes runs one fewer command than ticks, so the
  player's position is that of its newest command, a tick behind the server's
  (`Replay::player_tick`). Steering, pull-backs and the view go by it. Before, at a fling's
  1700 units a second that tick looked like 28 units of drift, and the player was pulled back
  every ten ticks or so, each time standing still on the screen for two ticks.
- **Hard syncs (#919)** put the player on the run only when it is more than a unit away
  (`sync_reach`). A teleport isn't drawn in between, so the eye stood still for two ticks at
  each one; a run that fires every few ticks synced every few ticks, each within a unit.

Every 5 seconds of the run it prints where its player is against the run. Each frame it compares
the view the client drew with the run's where it was drawn, and its player's crouch with the run's
player's (within 3 ticks). Each tick it measures how much its player's height against the run
changed on the server (a steady drive keeps it). It prints a crouch the run's player didn't have,
and the totals when the run ends or the drive stops. Then it compares the motion on the screen
with the run's: every 1/60 s, how far the drawn eye moved up and across and how far the view
turned, against the run over the same time (`compare_motion`; steps across a portal aren't
counted). Frame to frame, it counts the times the drawn view stood still inside a turn: still
frames between turning ones, while the run turned before and after (#922). It writes each frame
to `logs/test_drive_<player>.csv` in the user data folder.
The drawn eye and view come out of the world-to-screen matrix (`EngineBridge::drawn_view`).
Solo Co-op draws the other player's view last, so in coop only the server's height is measured.

In the game (Windows):

- **Coop** (`tests/game/test_drive_coop.cfg`): the WR on Lasers (board 18.28), blue driven from
  its runner's demo and the recorded partner playing orange.
  - Both runs start at the run's timer start, server tick 321.
  - The drive was 0.0 to 1.2 units off the run at each check. Both robots placed their portals,
    the partner's cube lit the first laser socket, and both reached the end flags.
  - The game's own result was 1096 ticks (18.26): the board's 1097 less one tick. Before #916 it
    was 17.80. The run started 21 ticks late, at its last packet less its time.
  - Crouch: none where the run's player had none.
  - #919, uncapped: the game's result was 1096 ticks before and after. The player's height
    against the run changed 0.92 units a tick on the server (root mean square), 1.52 before; 2
    hard syncs teleported it instead of 9, and it was pulled back 4 times (2 before). Both
    robots placed the same portals. The drawn view is orange's (see above), so it isn't compared.
- **Single player** (`tests/game/test_drive_sp.cfg`): a board run of Triple Laser in challenge
  mode (board 9.51).
  - The run now starts at its timer's start, server tick 96, with the arrival elevator.
    Before #916 it started at 250: packets before 150 open with `svc_Sounds`, not `NET_Tick`, so
    their ticks weren't read, and the player was moved out of the elevator at the bottom.
  - Our elevator is about 100 units behind the run's when the run's first command comes. The
    drive pulls the player back 4 times on the way down, then it is 1.6 units off.
  - It placed the run's portals and finished the chamber at 570 ticks (9.50): the board's 571
    less one tick.
  - Crouch: 4 frames, all where the run's player crouched too (the two portal crossings).
  - #919, uncapped: 571 ticks (570 before). The drawn view was 0.16 degrees from the run's where
    it was drawn on average and 2.1 at most (5.1 and 172 before). Every 1/60 s the drawn eye's
    move was 1.44 units off the run's up and down (2.44 before) and 2.05 across (1.90), and its
    turn 0.06 degrees (9.48). The largest are the elevator's ride down and the last portal.
    1 hard sync teleported instead of 6.
  - #922: the view stood still inside a turn 0 times (66 times, 1.09 s in all, with #921's view).
    The drawn view was 0.10 degrees from the run's on average and 1.3 at most.
- **Propulsion Flings** (`tests/game/test_drive_flings.cfg`, #919): FifthWit's board run (12.91,
  774 ticks) in challenge mode.
  - 775 ticks (774 before; repeated runs of one build differ by a tick). The same 12 portals.
  - Pulled back once instead of 16 times, and 6 hard syncs instead of 37.
  - Height against the run on the server: 0.24 units a tick, 3.3 at most (1.94 and 10.1
    before: the bob).
  - Drawn view: 0.67 degrees from the run's on average, 19 at most (3.0 and 69 before).
  - Every 1/60 s: 0.83 units off up and down (1.52), 2.59 across (7.30), turning 0.84 degrees
    (5.22); 32 steps more than 2 units off (125). What is left is the fling's start, where the
    client snaps the player through the portal.
  - #922: the view stood still inside a turn 0 times (118 times, 1.95 s in all, with #921's
    view); turning 0.59 degrees off every 1/60 s. In both of its runs the player left the
    ground for the last fling 8.3 units lower than the run for one tick, and the next shot's
    hard sync put it back, so the height changed 0.64 units a tick on the server, 8.3 at most.

## Limits

- **No real network.** Solo Co-op runs both robots as local split-screen players, so neither has
  a latency or the prediction a guest has. A real one would mean a second game copy over a
  loopback with a fake lag: a test setup, not something to ship.
- **The partner reacts only at links.** It replays a run: if the player does something
  else (another portal, standing where the run's robot didn't, a late button), the partner's
  inputs no longer fit. Placement keeps it on its path. It waits only at the run's links to the
  runner ("The partner's clock", below), and in Exact never. An unnamed cube the player
  moves isn't waited for.
- **Cubes and other props** the partner carries follow the inputs while in hand, and one left
  behind (by a teleport, or a pickup that didn't take) is put back in its hands (#1004); from
  the drop to their rest they are put on the run's path (#914). An object the run's partner never
  carried is never moved, nor one of ours more than 96 units from where the run's was (512 for
  ours in the run's own index, a dropper's cube that comes later, #1009).
- **Portals across a changed world:** placed on its run, it fires the recorded shot, but if the player's
  portals or a moving surface changed what it hits, it lands where it lands. A portal of the
  run's that doesn't land in our game is placed for it at the run's place (#1007, "The run's
  portals", below); it stays missed only when the partner has no portal of that pair to move.
- **A guest's recorded positions** come every 3 or 4 ticks; in between, the path is filled in.

## The partner's clock (#1425, #1497, #1498)

The partner plays its track on its recorded time and stops only where its **body** can't take the
next step ("The partner's body", below) and at a **link**: a moment where, in the run, one robot
used something the other one made ("Links", below). The plans are
[partner-body-plan.md](partner-body-plan.md) and
[recorded-partner-plan.md](recorded-partner-plan.md) ("The design: adaptive timing").

- **Partner timing** (Practice screen and Settings, `recorded_partner_timing`), two choices:
  - **Adaptive** (default, `adaptive`): at a link's block tick the partner looks at our
    game (is the runner's portal where it serves, is the door open, has the runner come through).
    If yes it plays on; if no it stops there and stands until it is. It never slows down before a
    link (#1536).
    A runner who plays the recording's half on time sees the recording's partner tick for tick.
    A late runner makes the partner late by exactly its wait, and it takes that back wherever
    its recording loitered for its old partner.
  - **Exact** (`strict`, the saved value): the partner plays its run on its own clock
    from the start and never looks at links, and has no body: it walks through shut doors, and
    is put beside a player in its way (`clear_of`). No wait pill, cue or Catch up shows. At the track's
    end it stands in the exit box.
  - Changing the row while the partner plays takes effect at the next level start. A saved
    `meetings` reads as Adaptive.
- **Feedback** (#1429, #1498): the **Recorded partner** HUD element (`hud/partner_sync_hud`,
  practice layout, top centre), rows that fade in and out:
  - after 10 s at a link, "Partner waiting" and what for: "for your portal", "for the door", "for
    the fizzler", "for your press", "for the cube", "for you" (a meeting point), "for you to get
    in place", "for you to pass", "for your bridge", "for your funnel", "for the gel";
  - while its body stands, why, as soon as it counts as a wait (0.10): "Partner waits for your
    portals", "You are in the partner's way", "Partner waits at a shut door", "A bridge is in the
    partner's way", "Partner has nothing to stand on", "Partner waits for the funnel"; while it
    stands at a tie (below): "Partner keeps this for you", "Partner waits for your jump", "Partner
    waits for you to be in place"; once it fell, what was missing: "Partner fell: no portals", "you
    were in its way", "the door was shut", "a bridge was in its way", "nothing to stand on" or "no
    funnel";
  - when the wait ends (0.10 or more), "Waited 0.40 for your portal";
  - once, for a committed link that wasn't there when the partner used it (a blind timed trick,
    so the partner can't wait), "Partner didn't wait for your portal";
  - "Partner caught up". The wait that ended, the missed notice and the catch up fade after 3 s.
    The status line says the same ("Partner waiting for your portal").

  The run-finished panel's Splits tab lists the partner's waits in order under the splits: what
  for (Portal, Door, Fizzler, Press, Object, Join, Position, Hold, Pass, Bridge, Funnel, Gel, In
  the way, Floor), our run's time when it was over, and how long it was.
- **Catch up:** with the runner in the next meeting point for 1 s while the partner stands at a
  link, the partner fades out (`EngineBridge::set_player_fade`), is put at its arrival there,
  fades in and waits for the meeting ("Partner caught up"). No effect at its feet. Without the
  fade there is no catch up, and never in Exact.
- **Savestates:** each slot keeps the clock, the link states and whether the partner was off its
  track, and puts them back on load.
- **No automatic savestates** (since 2026-12-21): Retry from meeting point and Loop between
  meeting points (RP8, #1428) are gone; meeting points take no savestate of their own.

## The partner's body (#1550, #1551, #1552)

Under Adaptive the partner takes a step only when our game lets a body take it. The rules, with
their reasons and hulls, are in [partner-body-plan.md](partner-body-plan.md) (Rules 1 to 4); the
code is `partner_body.{h,cpp}`: `build_body` reads what the path needs from the recording on the
loader thread, `next_step` is Rule 2's choice for one tick, over a `body_world_t` that
`Replay::body_world` fills from our game.

- **Before each step** `Replay::advance` asks `next_step`, after the links. It stands when the
  step goes through portals that aren't there, into the runner, a light bridge or a door or
  moving part it went past in the run, onto a bridge, lift or runner that isn't there, or needs a
  funnel our game hasn't; before a jump also when something it needs in the air is missing.
  It goes on the tick the way is free, and gets no commands for the ticks it stands.
- **Links it replaces:** Adaptive stands for no portal (both of a pair), carrier, door or mover wait
  link any more (`bodys`, `partner_clock.cpp`): the body asks for those itself. Exact and the test
  drive's trips keep the portal one.
- **Against the runner** it stops at their side and is pushed off the last units of its width
  (`beside`), so on the ground the two are never in each other.
- **Nothing kills it**, in Exact too: its `m_takedamage` is 0 (`EngineBridge::set_player_damage`, as the
  chapter runs' betsrighter), and as it was once the partner is off. A turret's spread is random. A recording whose partner dies itself is played like any other:
  ours is placed on through it and at the respawn.
- **In the air** it can't stand: when a step fails there it is **released** (`Replay::let_go`), as it is
  when what it stands on goes. The game moves it then, crouched and without its
  recording's commands, and its clock stands. Once its way is free again it takes the same jump up in
  the air, at the tick whose place is nearest to where the game carried it (`takes_up`): two robots
  that bump lose a few ticks. Otherwise it falls, comes to rest and stays there until the run starts
  over or a savestate is loaded.
- **Its reason** is in the HUD (above) and in `p2sr_status`: `partner body: on track`, `stands
  (<reason>)`, `released (<reason>)`, `exact`, or `none` without a partner in play. The log's detail
  lines name each stand: "its body stands at track tick 720 (server tick 1130): door", "its body goes
  on from track tick 720 after 85 ticks (door)", and each fall: "its body is released at track tick
  736 (server tick 1146): portals", "its body takes its jump up again at track tick 739 (server tick
  1149)".
- **Without the hull trace** (`EngineBridge::sweep`; its signature not found) the timing is
  Exact, and `p2sr_status` says so.
- **Game checks:** `tests/game/partner_off_recording.ps1` (a player away from the recording) and
  the Body and Fell columns of `tests/game/partner_full_runs.ps1` (no stand longer than 2 ticks and no
  fall on the record's pace).

## Links (#1496, AT2)

A link is a moment in the recording where one robot used something the other one made. The
links are read once per track, on the loader thread: `build_links` in `partner_links.{h,cpp}`,
called by `Replay::load` after `build_track`. They go into `replay_demo_t::m_links`, sorted by
block tick (committed links by their use). The partner's clock plays them (AT3). The rules are
in [recorded-partner-plan.md](recorded-partner-plan.md), "Links".

- **Each link** has `m_made` (`p`), `m_used` (`c`, or the runner's first use `k`), `m_block`
  (`b`, or -1 for a committed link), `m_loiter` and `m_lag`, plus what its live check needs: the
  portal pair or the gate, the join's index, what hears a press group's press, and a place
  with the recording's distance to it.
- **Block tick** (`block_tick`): the last grounded tick (`grounded`) of the partner before the
  limit, from one past its last outcome before that limit and never before the run's start.
- **What the runner uses of the partner's** isn't a link but a tie (next section).
- **Kinds:** 1, portals: a step faster than `fastest` between two portals of the runner's. 3, a
  gate the partner meets, or a fizzler it shoots a portal through, after it opened, unless a
  join's met input leads to it or the last activation of its buttons and triggers was the
  partner's (the runner's wins a tie within `outcome_late`). 5, a timed gate the partner opens.
  6, joins, standing in the box. 7, press groups from the map's outputs
  ([coop_presses.md](re/coop_presses.md)) and twin levers. 8, objects the runner brought. 9, contact, from `m_hGroundEntity`: the partner on the runner, and
  touches in the air. 10, a bridge or funnel out of the runner's portals. 11, gel.
- **Data added for them:** `demos::gate_t` keeps `m_entity` for every kind, plus the prop of
  its opening change and the values that prop had while the gate was open (`m_prop`,
  `m_values`, `m_value_count`). Projectors (`m_bEnabled`) and gel sprayers (`m_bActive`) are
  gates. `robot_track_t::m_grounds` holds what each robot stood on, and `continue_track` carries
  a runner's own demo on with what the partner's demo saw after the runner's demo ended.
- **Sources:** the runner's track comes from the runner's own demo when it belongs to the same
  run, else from the partner's demo, where it has gaps. The partner's ground comes from its own
  demo. Kinds 3 to 7 need the map's file, 6 its meetings file too.

Checked on the world record demos (`tests/test_partner_links.cpp`, with `P2SR_TEST_DEMOS` and
`P2SR_TEST_GAME`, 2026-12-20, Windows):

| Pair (partner, runner) | Links found |
|---|---|
| Laser Crusher (156179, 156180) | join `team_door`, `b` 944, inside the box after the shot at 876; no portal link |
| Flings (131850, 131849) | join `airlock_2`; portal wait blue 2 (893) to blue 1 (921), `p` 921, `c` 928 |
| Flings (131849, 131850) | portal wait `c` 618 |
| Bridge Testing (129453, 129454) | portal wait `p` 1703, `c` 1708 |
| Fling Crushers (124194, 124195) | portal wait `p` 941, `c` 958; join `team_door`; no gate link for either `transition_exit_doorway`. No press link: the runner never pressed `button_fling_2`, because orange's own presses of `button_fling_1` (682 and 688) opened the first door |
| Buttons (111780, 111781) | join `entry_airlock`. Press waits for blue's `race_buttons`: `p` 1023 `c` 1040, and `p` 1104 `c` 1118 with `b` 1069, in the air when blue pressed, so it waits for blue as near its button as at 1069 |
| Come Along (126673, no runner demo) | contact: orange on blue at 1244 |
| Laser + Funnel (187336, 187335) | blue on orange from 1121 (blue's own demo ends at 1110; the rest comes from orange's demo). A touch in the air at 1080 |
| Multifling (139388, 139389) | a touch in the air at 663; none at 956, where orange stands on a ledge |

## Ties (#1554, #1557, #1560)

A tie says where the partner may stand so that the player can still use what it made. The rules
are in [partner-body-plan.md](partner-body-plan.md), Rule 5; the code is
`partner_relations.{h,cpp}`. `build_relations` finds the player's touches of the partner's things
(portals, a bridge or funnel out of them, a gate, its body, an object) once per track, on the
loader thread, and gives each at most a keep, a sync and a ready (`replay_demo_t::m_ties`).

- **Played** by `Replay::watch_ties` (each server tick: does our player touch the thing now, and
  how far along the run's way are they) and `standing_tie` (may the partner leave this tick of its
  track). The tests' fake games use the same functions.
- **keep** ("Partner keeps this for you"): it stands on its last tick on the ground before it
  ends the thing, until the player's touch is over, or is as far along as the run's was there.
- **sync** ("Partner waits for your jump"): from the player's takeoff in the run to their touch it
  is never further than the player is along that flight. A hop before it that comes by there doesn't count.
- **ready** ("Partner waits for you to be in place"): it throws or jumps once the player is where
  the run's player was from then on, and no further behind than the thing lasts after the touch.
- **It ends too** when the player did without it: they stand where the run's player only came
  after the touch.
- **Read live:** `m_hGroundEntity` (a bridge, the partner), `m_PortalLocal.m_hTractorBeam` (a
  funnel), `m_hAttachedObject` (an object), and `EngineBridge::sweep` for a bridge the player hits
  in the air. In a game that doesn't tell one of these its keeps hold nothing, and the log says so.
- **Seen in** `p2sr_status`: `partner body: stands (keep: funnel)`, and in the log's detail lines
  "its body stands at track tick 780 (server tick 1190): keep" with the tie behind it.
- **One try:** what the partner has ended it doesn't put back.

On the world record pairs (`tests/test_partner_links.cpp`): Flings, orange keeps blue's pair
`k` 619, `b` 684, `e` 703, and blue orange's `k` 929, `b` 949, `e` 978; Vertical Flings, orange
goes with blue's flight from 726 and keeps at 780 and 863; Bridge Testing, orange keeps for two
trips (2235 and 2353), `b` 2429, `e` 2465; Buttons, orange `k` 755, `b` 922, `e` 948.

## Inputs in any case, both robots' halves, a ball taken in, and holds that give up (#1000)

Two holds the maintainer found waiting for good, a third found while checking the other maps,
and the safety net under every hold.

- **Wall Repulsion's first door** (`mp_coop_paint_walljumps`): the partner holds at run tick 865
  for airlock 1's second door, two `func_door`s (`airlock_1-door2-door_lower` and `_upper`), and
  at 1307 for the exit door. The airlock door opened in our game when both robots were inside,
  but its input arrived as `open`, not `Open`. The game keeps one spelling of each string in a
  pool that ignores case, the first one it saw. This map writes `open` in lower case first, as the
  exit door's `SetAnimation` parameter, so every `Open` arrives as `open`. `opens()` compared
  exactly, so the hold never opened. The exit door there is a `prop_dynamic` that opens with
  `SetAnimation open`, which `opens()` didn't take either. Now names, inputs and the parameter
  match in any case (`equal_without_case`, as the game's own input lookup does), and a door's entity
  opens with `SetAnimation open` too. Scanned for other spellings of the opening inputs (open,
  close, disable and the rest), 18 of the 55 coop maps' entities have one: all 8 of course 5,
  Gel Maze, Crazier Box, Triple Axis, Bridge Testing, Turret Walls, Turret Assassin, Funnel Maze
  and the hub maps. Seven of course 5 (all but Vault Entrance) open their exit door with
  `SetAnimation`.
- **Fling Crushers' first double button.** The start door opens when `counter_startdoor` reaches
  2: each press of the two wall buttons (`button_fling_1`, `button_fling_2`) adds 1 and takes it
  off again 2 s later, so two presses within 2 s open it, from either button. The WR's orange
  made both, on `button_fling_1`, 6 ticks apart (pressed at 681 and 687; the door opened at 687).
  A replay lands one of them (a guest's positions come every 3 or 4 ticks, and the slide down the
  wall doesn't repeat), so the counter stays at 1. The player's half, `button_fling_2`, only
  counts within 2 s of the partner's press, which comes at the run's moment with nothing waiting
  for it. The partner then waited at the door's hold (737) for good. #1000
  had the partner wait for the player's half through an input gate in the map's gate list; #1004
  removed it, as the partner's own double press now lands ("The run's outcomes", below), and the
  player presses nothing. No other coop map has this counter (a scan of the 55 coop
  maps' entities for buttons that take their press back after a delay). Four maps have buttons
  both robots must hold at once (a `logic_coop_manager`): Doors, Vertical Flings
  (`mp_coop_fling_1`), Flings (`mp_coop_fling_3`) and Infinifling. Their WR demos show no press of
  the named ones (`race_button_*`, `button_fling_wall_timer_*`), and only the exit door holds on
  Doors, whose pair are floor buttons that stay down while stood on.
- **Bridge Testing's first door** (`mp_coop_wall_5`, `camera_door_7`) opens when the laser's
  socket takes in the ball. The ball goes into a trigger by the socket, which puts a ball of its
  own in the laser's way, and the unpowered catcher opens the door. The WR's orange carries the
  ball through its own pair of portals, and the trigger takes it as it comes out: the ball's last
  packet in hand is 1528, it is gone at 1531, and the door opened at 1535. In our game the first
  portal of the pair (run tick 1341) can miss, because the conveyor's walls in the room move on
  their own clock, not the run's. The partner is then pulled back across the wall at 1530 (673
  units), still holding the ball. Our physics can't pull the ball through the wall, so it stayed
  behind and never reached the socket. The door never opened, and the partner waited at 1553 for
  good. #1000 had a pull-back take what the partner held along; since #1004 the held sync does it
  for any object the run holds, pull-back or not ("The run's outcomes", below).
- **The safety net** (gone since #1425: catch up at the next meeting point took its place). A
  hold whose gate hasn't opened in our game let go 3600 ticks past the run's own lead there. The log names it: "gives up waiting for
  door transition_exit_doorway_1 at run tick 737: it didn't open in 3640 ticks". The partner then
  goes on with its run; past a door still closed, the pull-back moves it through.
- **The other maps.** For the 10 coop maps with WR demos at hand (Doors, Buttons, Lasers, Laser
  Crusher, Flings, Infinifling, Vertical Flings, Fling Crushers, Bridge Testing, Wall Repulsion),
  every door, fizzler and mover hold's entity gets an input that `opens()` now takes from the
  map's own outputs. So the live opening arrives whenever the gate opens in our game. The only
  gate opened by something the partner carried and that vanished in its hands is Bridge Testing's
  ball.

Unit tests (`tests/test_partner_gates.cpp`): `test_hold_gives_up`, `opens()` in any case and
with `SetAnimation open` in `test_hold_tick`, and, from the WR demos (`P2SR_TEST_DEMOS`, skipped
without them), `test_wall_repulsion_doors` and `test_bridge_testing_ball` (since #1004 the held
sync's). The Fling Crushers checks are #1004's.

Hidden game runs (Windows, blue replaying the WR's host half):
- `tests/game/partner_wall_repulsion.cfg`: airlock 1's second door opened at server tick 666
  (`open`), and the exit door at 1110 (`SetAnimation open`). The partner waited 0 ticks at both
  and finished the run. Without the fix it stood in the airlock with the door open.
- `tests/game/partner_fling_crushers.cfg` and `partner_bridge_testing.cfg`: since #1004, below.

## The run's outcomes (#1004)

The partner replays its run's inputs and positions; on top of them it now replays what the run
did to the world. Its outcomes are every button it pressed (by touch or by use), every object it
picked up or dropped and every portal it placed. When our game doesn't get the same effect
within a few ticks of the run's moment, it is done for the partner on that entity directly, so
every map plays out as in the run without per-map fixes.

**Why Fling Crushers' second press missed, even with the hard sync.** `button_fling_1` is a
`prop_floor_button` on the wall: it goes down while something touches its trigger, not on use, so
the hard sync (newly pressed `+attack`, `+attack2` or `+use`) never puts the partner on its run
there. The WR's orange slides down the wall past it, moving left and right (A from 680, D from
683). Its demo shows the button down (sequence 3) at 682, up (1) at 685, down at 688 and up at
691, with `button_timer_1` pressed at 682 and again at 688. A guest's demo has the player's
position every 3 or 4 ticks; between them the replay draws a straight line, and steering spreads
each correction over 4 ticks. That smooths the in, out and in again into one touch: in our game
`button_fling_1` went down once (server tick 423) and up once (430), 7 ticks later, so
`counter_startdoor` got one Add and stayed at 1. The touch that left and came back 3 ticks apart
isn't in the inputs at all; it is in the positions the demo doesn't have.

### Reading them

- **Buttons** (`demos::read_presses`, `demo_presses.h`): each named `CPropFloorButton` (floor and
  wall buttons, pressed by touch) and each named `CBaseAnimating` or `CDynamicProp` (pedestal
  and wall buttons, pressed by use; doors excluded by name, `names_door`) whose `m_nSequence`
  leaves its first value (its rest) goes down, and comes up when it returns. A floor button tapped
  between two packets has the same `m_nSequence` after as before; its `m_nNewSequenceParity`, up by
  two, says it went down and up. The run's own
  entity walk is shared with the gate reader now (`walk_entity_packets` in `demo_entities.h`).
- **Whose press** (`outcomes_from`, `outcomes.cpp`): a floor button is the partner's when the
  middle of its robot was within 96 units of it (`touch_reach`) and nearer than the other robot,
  whose positions come from the other demo (`share_outcomes`); its release is an outcome once its
  press was. A use button is the partner's when it went down up to 12 ticks (`use_lead`) after the
  partner's newly pressed `+use`, within 192 units of its eye (`use_reach`), the nearest one for
  each use. Fling Crushers' orange: `button_fling_1` pressed at 682, let go at 685, pressed at
  688, let go at 691, and `button_timer` used at 968; none of blue's `button_fling_2`.
- **Pickups and drops**: the spans the run held something (`partner_held_t`, from
  `demos::read_carried`), the first packet in hand and the first out of it. An object made during
  the run (a dropper's cube) has no places in the demo: its class's baseline comes in a string
  table update the reader skips. It is taken to be held 64 units in front of the eye
  (`guess_held_path`); Buttons, Flings and Bridge Testing each have one such carry.
- **Portals**: the run's own portal gates, its owner's (`portal_owner`), with the place and the
  portal of the pair.

### Live

On the run's clock, like signals and drops, waiting with the holds (`Replay::outcomes`):

- **Listening.** `outcome_arm` (30) ticks before an outcome its entity is set up to say when it
  happens in our game, once a level. Through the console's `script` (a server command without
  cheats, as for pings), a VScript line makes an `info_target` named `p2sr_outcome` and adds
  outputs to our entity: a button's `OnPressed` and `OnUnPressed`, an object's `OnPhysGunPickup`
  and `OnPhysGunDrop`, each firing `FireUser4` on the relay with "p2sr <slot> <the run's entity>
  <1 or 0>" (`relay_command`). The `entity_input` event already carries every input
  (`AcceptInput`), so the relay's arrive with no new hook (`relay_heard`). Our button is the one
  named as in the run nearest its place (`FindByNameNearest`, 64 units); our object the one the
  drops and the held sync use (`match_entity`), found by class near where we see it.
- **Landing.** An outcome heard from `outcome_early` (6) ticks before the run's moment to
  `outcome_late` (6) after it happened on its own. A portal of the partner's that lands within
  `portal_reach` of the run's, the same one of the pair, is one too.
- **Its own uses.** The server uses what the command says its client found, and looks for itself
  only without one ([input_hud.md](re/input_hud.md)). A recorded command goes in with it, as our
  entity and our portal (`Replay::use_ours`). Without it the partner's `+use` often found
  nothing, and the button's door opened `outcome_late` late: Buttons' second door 6 ticks, and
  Catapult Catch's exit door 7, as the driven orange never had the cube in hand that presses its
  button.
- **A tap.** A floor button the run let go of and pressed again within `outcome_late` is let go of
  and pressed on the run's own ticks (`tapped`): between a guest's packets our path is smoothed
  and stays on the button, so waiting only opened Fling Crushers' start door 8 ticks late. Every
  other press waits: our own touch a tick after a `PressIn` presses the button once more (seen in
  Flings, `button_ball-button` at 1041 and 1042), and a counter would count both.
- **Doing it.** Otherwise, `outcome_late` after the run's moment, it is done on that entity with
  the partner as the activator (`deliver_command`, `EntFireByHandle`): `PressIn` for a floor
  button's press, `PressOut` for its release, `Use` for a use button and for a pickup, the
  partner's `ForceDropPhysObjects` for a drop. A pickup or drop already the case in our game (the
  object near its hands, or not) counts as landed. Its echo through the relay is swallowed. A
  portal is placed for it since #1007 ("The run's portals", below). One passed over by a skip or
  a savestate jump is missed; going back in time, the outcomes come again.
- **A shot or use the run's server had late.** A guest's command lag is one figure for the run, but in a
  lag spike its server ran a command later, with the player further on. A newly pressed shot or
  use waits until the player was where it was made (`demos::ran_tick`: as far between the two packets
  around it as the commands they acknowledge), then goes with its own view. Cooperative Bridges'
  orange (guest demo 158704) fired its portal 2 of 792 at tick_count 776, and the server had it by
  789; Bridge Fling's orange (84831) fired at 1009 from 15 units back and was refused, and lands
  at 1011. Separation's orange (144260) takes a falling cube; taken a tick early, it sits turned in
  its hands and misses the button it grazed in the run at 1764.
- **The held sync** replaces #1000's pull-back carry: while the run holds an object, the game's
  own hold carries ours, and it is put back where the run's was (`EngineBridge::move_entity`)
  when away more than 128 units (`held_reach`) for 4 ticks in a row (`held_grace`), at once right
  after a placement teleport, from the pickup's turn to the run's drop (4 ticks past it for a
  guessed path). Where the recording knows the object's place, that is where it goes back, with
  its angles and velocity. It isn't moved while the hold has it: #1523 moved it to the run's place
  every tick, and after each move the game's hold turned it with the player's view instead of as
  what it touched turned it. Catapult Catch's cube came 55 degrees off the run's in a tick, its
  bounds reached the fizzler 26 units beside it at the run's 608, and it was fizzled (moving only
  its position did the same). Left alone it stays within 9 units of the run's place, turned as the
  run's, and orange carries it past the fizzler's end as the record does (#1524). Where the
  recording can't say where it was, it is held as seen from the partner (`held_in_front`): across
  a teleport (the partner's or the object's step through a portal, and the placement before),
  past its last packet in hand, and for an object made during the run, whose path is a guess from
  the holder's view. "As seen from the partner" keeps only its distance from the eye, along the
  player's view, as the game holds it: a guest's moment can have its angles past a portal while
  its position isn't yet (Bridge Testing's orange at 1527), and turning the run's offset by those
  angles put the ball behind the wall. Bridge Testing's ball, left behind by the teleport through
  orange's pair at 1529, is put back at the socket on the next tick (#1515).
- **The log** names each one ("its press of button_fling_1 (run tick 682) happened in our game at
  run tick 684", "its press of button_fling_1 at run tick 688 didn't happen in our game by run
  tick 688, so it is done for it") and, at the run's end, "of its run's N outcomes, A happened in
  our game, D were done for it and M were missed". Test drives (`p2sr_test_drive`) sync their
  outcomes too.

It costs nothing when the partner is off: the `entity_input` listener returns at once, and the
frame does nothing more. Practice only, as the partner is.

The per-map `input` and `window` gates (#1000) and `mp_coop_fling_crushers.gates.json` are gone,
and with them the cue "Partner waiting for your button" and `Replay::carry`.

Unit tests (`tests/test_partner_gates.cpp`): `test_outcome_commands` (the console lines and the
relay's parameter); from the WR demos (`P2SR_TEST_DEMOS`, skipped without them)
`test_world_record_outcomes` (all ten maps' outcomes read and in order),
`test_fling_crushers_outcomes` (the list names both presses, 682 and 688, and their releases; a
replay hearing only the first does `PressOut` and `PressIn` for the rest) and
`test_bridge_testing_ball` (the held sync puts the ball back past the wall).

Hidden game runs (Windows, blue replaying the WR's host half, no cheats, the
player pressing nothing):
- `tests/game/partner_fling_crushers.cfg`: the relay heard the partner's own first press of
  `button_fling_1` (run tick 684, server 423: `button_timer_1` Press, `counter_startdoor` Add)
  and its release (691). The second press didn't come, and at 694 it was done for it
  (`PressIn`): `button_timer_1` Press, a second Add, and `transition_exit_doorway_1` opened at
  server tick 434, 11 ticks after the first. The partner went on through the door. Later the
  partner was pulled back 2456 units after a portal of its own went elsewhere, so its use of
  `button_timer` (968) didn't happen; at 974 it was done for it (`Use`), the crushers stopped and
  `transition_exit_doorway_2` opened.
- `tests/game/partner_bridge_testing.cfg`: the partner's first portal of the pair (1343) missed
  and was logged. Its pickup of the ball (1507) happened; pulled back across the wall at 1530,
  the ball stayed behind, and at 1535 the held sync put it back in its hands (595 units), on the
  socket's side. `camera_door_7` opened at server tick 1160, and the partner waited 114 ticks at
  1553 and went on. The ball's drop (1531) found no object near the run's last place in hand,
  behind the portal; a drop is now done without one (the held object is the one the held sync
  keeps, else whatever the partner holds).
- The ten maps in one game (a script since replaced by #1009's runner): Doors finished in 6.23 (the WR's
  time). Of its five portals three landed, one landed 51 units from the run's (beyond
  `portal_reach`, the same wall) and one (545) didn't come at all, after a put-on-run of 487
  units. The next map's load came in the same frame as the command, before the test's
  `map_loaded` wait was armed, so the run stopped there; the later maps now wait for
  `level_start` alone. That game then wouldn't close (a process left with one thread), and the
  test rig won't start a second game beside it, so the other eight maps weren't played. Their
  outcome lists are checked from the demos (`test_world_record_outcomes`): Buttons a use of
  `race_buttons`, a dropper cube's pickup and drop and 5 portals; Lasers two pickups and drops of
  the cube and 4 portals; Laser Crusher 2 portals; Flings a press of `button_ball-button`, a
  dropper cube's pickup and drop and 2 portals; Infinifling 3 portals; Vertical Flings 5 portals;
  Fling Crushers its 2 presses and releases, a use of `button_timer` and 3 portals; Bridge Testing
  two pickups and drops (the ball, then a dropper cube) and 8 portals; Wall Repulsion 2 portals.

## The run's portals (#1007)

Every portal of the partner's run lands where the run's did: its own shot when it lands within
`portal_reach` (48 units) of the run's, the same one of the pair, else the run's portal is
placed for it.

**Why shots missed, even with the hard sync.**
- **Doors, orange portal 1 at 545:** its `+attack` at 543 had the hard sync put the partner
  where its run was at 542. The run crossed the floor portal there (a step faster than a player
  moves), and the path at 542 is the near side, inside the floor portal (-9792.9 -981.0 -35.0).
  Our partner was already through, at the ceiling's exit 487 units away, so the sync put it back
  into the portal it had come out of, the shot hit nothing and the next frame pulled it back 474
  units. The 564 shot then landed 51 units off: orange's first portal wasn't where the run's
  was, so the second was fitted elsewhere on the same ceiling. A hard sync on a path that crosses
  a portal now leaves the partner where it is when it is nearer the far side (`sync_side`), and
  logs "through the portal its run crosses at run tick N already, so it is left there for the
  shot or use".
- **Vertical Flings, orange portal 2 at 751:** the hard sync at 748 put the partner 2.7 units
  from its run, with the run's own angles (the run's portal faces yaw 289.42, the command's
  -70.58), but the shot placed nothing. A trace along those angles from the partner's eye hits
  the plane x = 64 at (64 28.7 -25.7), short of the run's ceiling spot (160 -96 -2). Nothing
  but the unplaced portals is within 64 units of that point, and blue was 600 units away, so it
  is the world; VScript's `TraceLine` may stop at what a portal shot passes, so this doesn't
  show the shot stopped there. Unhindered, the line meets the ceiling about 49 units from the
  run's portal, which sits on the ceiling's `info_placement_helper` (160 -96 -3): the run's shot
  was drawn to the helper, ours placed nothing. Why isn't known; the placement below covers it.

**Placing it** (`Replay::place_portal`, `outcomes.cpp`). `outcome_late` (6) ticks after the
run's moment, a portal that didn't land is moved there through `prop_portal`'s `NewLocation`
input, with the run's origin and facing (`m_ptOrigin` and `m_qAbsAngle` from the demo's
entity updates, `demos::gate_t::m_angles`). That input is the last step of a shot's placement
without the shot: the portal opens and links to the other of its pair, but no `portal_placed`
event, placement count or map output comes (`docs/re/portal_placement.md`). The line runs through
the console's `script`, as the outcomes' other lines, with no hook (`place_portal_command`):
- the partner's own portal of that pair is the `prop_portal` of its portal gun's linkage group
  with that number (#1026, `linked_portal`): the player's active weapon, that
  `weapon_portalgun`'s `m_iPortalLinkageGroupID`, and the first `prop_portal` with that
  `m_iLinkageGroupID` and `m_bIsPortal2`, read through `EngineBridge::server_entity`
  (`docs/re/portal_placement.md`). It is found whether or not our game placed it yet, and also
  when it is one of the map's own (Bridge Testing's orange portal 1);
- where the game doesn't say, it is the `prop_portal` where our game last placed it (the
  `portal_placed` event's position, `Replay::portal`), found with `FindByClassnameNearest`
  within 8 units (`portal_find_reach`);
- with neither, it is missed and logged ("... didn't land in our game, and it has no portal of
  that pair in our game to place").

A placed portal counts as done for it in the outcome counts, and the log names it ("its orange
portal 2 at run tick 751 didn't land in our game by run tick 757, so it is placed for it at 160.0
-96.0 -2.0 (90.0 289.4 0.0), its prop_portal 947 (its portal gun's pair)"). Nothing runs when the partner
is off; practice only, as the partner is.

**A recorded death takes its portals down.** The game closes both portals of a robot that dies. A
recording that dies on purpose (Bridge Repulsion's blue at 681, Propulsion Crushers' blue at 973:
`demos::robot_track_t::m_deaths`, from `m_lifeState`) has them gone from then on, and the player's
next shot may go where one stood. So on that tick those of ours still up are closed through
`prop_portal`'s `Fizzle` input (`close_portal_command`), whether or not ours died.

Unit tests (`tests/test_partner_gates.cpp`): `test_portal_fallback`: the decision (landed, place,
unplaced, missed), the console lines, the sync's side at a portal crossing (Doors' 542), and
played replays: a portal landing 60 units off is moved, one never placed is found beside its
pair, and one with no portal of the pair is missed with nothing run.

Hidden game runs (Windows, blue replaying the WR's host half, no cheats), one
game per map. "Before" is the partner's portals whose own shot didn't land (each was missed
before #1007); "after" is what is still missed:

| Map | Partner portals reached | Own shot landed | Placed for it | Before | After |
|---|---|---|---|---|---|
| Doors | 5 | 4 (564 now lands, at 563) | 545, at 551 (687 units from where its shot went) | 2 (#1004: 545, and 564 51 units off) | 0 |
| Buttons | 5 | 4 | 986, at 992 (2201 units from ours) | 1 | 0 |
| Lasers | 4 | 4 | | 0 | 0 |
| Laser Crusher | 2 | 2 | | 0 | 0 |
| Flings | 2 | 1 | 545, its first portal 2 (unplaced, beside portal 1) | 1 | 0 |
| Infinifling | 3 | 3 | | 0 | 0 |
| Vertical Flings | 5 | 4 | 751, at 757, its first portal 2 (unplaced) | 1 | 0 |
| Fling Crushers | 3 | 3 | | 0 | 0 |
| Bridge Testing | 2 (to run tick 1606) | 1 | | 1 | 1: 1343, its first of the pair, the run's two not 3 apart |
| Wall Repulsion | 2 | 2 | | 0 | 0 |

- Vertical Flings (`tests/game/partner_vertical_flings.cfg`): `NewLocation` reached orange's
  `prop_portal` with the run's place and facing; blue, whose run flings through that portal,
  was pulled back twice instead of 15 times (482 units at 765 before), and both robots reached
  the exit door. Its prop_portals at the end: orange's 944 at (160 -96 -174) and 947 at
  (160 -96 -2), as the run's.
- Doors: the partner, through the floor portal already at 542, stayed there (the log's "through
  the portal its run crosses"), and the exit door opened for the run.
- The ten maps in one game didn't get past Doors (the next map's `level_start` didn't reach the
  test's wait, and ten maps don't fit the test mode's 300 seconds), so the runs above used one
  script per map; #1009's `tests/game/partner_full_runs.ps1` plays one game per map and side.

## Full runs on the ten maps (#1009)

Each of the ten maps of the world record coop runs, played whole in a hidden game twice: the
partner as orange (blue driven by the test drive from the host's demo) and the partner as blue
(orange driven from the guest's demo, the robots switched).
`tests/game/partner_full_runs.ps1` plays them, one game per map and side, and writes the table
below from each game's log (`-Maps` and `-Sides` pick rows; `-Debug` adds the map's events,
the portals and portal guns at the start and the end, the drive's log and a picture).
The runs play one server tick a frame, as fast as the computer draws (`game_test.ps1 -Fast`,
`host_framerate 0.01666667`), so a side takes about 10 seconds; `-RealTime` plays them at the
game's own speed. Six games run at once (`-Jobs`): twelve sides took 54 seconds instead of about
170. Windows may keep background programs on a processor's slow cores (power plan setting "hetero
containment"), where six at once are slower than one after another; start the script with its
`ProcessorAffinity` set to the fast ones then. The partner and the drive are placed once a frame, so more than one tick a frame
changes the results: `host_timescale 10` did, and so can a real time run while the computer is busy.

**Against other people's runs (#1565).** `-Player <board demo id>[,<id>]` or `-Player all` drives the
player with someone else's slower run of the chamber while the partner plays the record's. The script
names two a chamber and side, at about 1.2 and 1.5 times the record's time, not by its players and
with a recording that stops with the run; `-PlayerDemos` is the folder with their demos
(`board_<id>.dem`, from the board's `/api/v1/demos/<id>/file`; never committed). Only the record's
route has to work, and 80 of the 192 runs take another one: they are listed in the script
(`$otherRoute`), sorted by comparing the two runs' portals, bridges, funnels and presses. For 14
more (`$unsure`) that isn't settled, and three the driven player can't play: one of these that
doesn't finish ends as **look**. Every other game ends as **finished**, **split** (a run on another
route, and the partner stands for something it never gives; the table names it) or **FAIL** (the
record's route without a finish, no stand, or a game that ended early). A robot that falls stays
down until the player resets, so the first fall ends a run on any route: as **fell** for the
partner, as **test player: fell** for the driven player. Only FAIL and fell count against the
partner. The reason comes from the body's stand (#1551) and the partner's link in the log.

**The driven player has a body too (#1565).** With `-Drive body`, the default
(`p2sr_test_drive_adaptive 1`), it takes the next step of its run only where our game lets it, and
stands or falls otherwise, as the partner does. `-Drive exact` still places it on its run's clock,
through whatever is there. Unlike the partner it can die. A death its own recording has happens in our
game as well. What it can't do:
- It reads one demo, its own, so it knows of the other robot only what that demo saw.
- It plays its run and nothing else: it doesn't look for another way, try a missed jump differently
  or step aside for the partner.
- It walks through the partner where the two meet, as a person would walk round.
- It gets no cube or turret that isn't where its run found it (Bridge Testing's come on a belt
  whose cycle differs from run to run).

**What was wrong, and the fix for each:**
1. **A portal placed for the driven player didn't open the partner's hold for it.** A portal
   placed through `NewLocation` (#1007) raises no `portal_placed` event, so a hold for the other
   robot's portal stayed shut. A `prop_portal`'s `NewLocation` within `portal_reach` of a portal
   gate's place now opens it (`moved_to`).
2. **A tick or two behind the run out of a portal, the partner was pulled back across it**
   (Flings 931, Fling Crushers 960, Vertical Flings 765 and 836, Wall Repulsion 629, Bridge
   Testing 1455 and 1530). Within `crossing_late` (3) ticks of the run's crossing, while ours is
   still at the near side, there is no pull-back or steering: it goes through. The held sync's
   window grows by as much.
3. **No VScript line ran with the partner as blue.** With the controls on the second robot the
   console's lines are player 2's, and the server's `script` did nothing for them: no outcome
   relay, no fallback, no portal moved. Every line now runs as `cmd1 script`, player 1's,
   whichever robot is controlled (docs/re/coop.md).
4. **A portal its own shot put elsewhere was placed late.** Doors' orange shot at 542 from inside
   the floor portal landed 687 units off; placed 8 ticks late, blue came out of it after orange's
   next shot had moved the pair (a 620-unit pull-back at 567). A shot of its own that lands more
   than `portal_reach` from the run's place in the outcome's turn now has the portal placed on
   the run's tick (`partner_outcome_t::m_misplaced`).
5. **A use through a pair of portals wasn't an outcome.** Buttons' two lower `race_buttons` are
   used through the floor portals beside them, so neither robot's use of them was found and our
   half never pressed one: `timer_1` was never set and the dropper's cube never dropped. A use
   now reaches its target straight or through a pair of portals open then (`use_distance`).
6. **Objects made during the run had no places.** A class whose first entity comes during the
   run (a dropper's cube) gets its instance baseline in an `UpdateStringTable` message, which
   the demo readers skipped: Buttons', Flings' and Vertical Flings' cubes had no held or drop
   paths, their pickups were guessed and their drops weren't put on the run's path (Flings' cube
   fell off `button_ball-button`, the exit doors shut and the chamber never finished).
   `CreateStringTable` and `UpdateStringTable` are read now
   (`demos::DemoEntities::take_string_table`, docs/re/coop.md).
7. **A pickup of an object that comes later in our game.** Buttons' dropper cube drops some
   ticks later than in the run and was still 225 units above where the run took it, so its
   pickup missed and orange waited 54 ticks at the exit door. Our object in the run's own index
   is taken within `own_reach` (512 units), and one far from the run's pickup is put there before
   it is picked up for the partner.

**The twenty runs** after the fixes (Windows, hidden games, one per row, 2026-12-11). Ticks are
the run's; "driven" is the other robot, played by the test drive from its own demo. Waits are
server ticks the partner waited at holds for the driven player.

| Map | Partner | Finished | Time (WR) | Outcomes: landed / done for it / missed | Pull-backs (256+) | Hard syncs (256+) | Holds given up | Waited | Driven pull-backs (256+) | Clean? |
|---|---|---|---|---|---|---|---|---|---|---|
| Doors | orange | yes | 374 (374) | 4 / 1 / 0 | 4 | 2 | 0 | 0 | 2 (606@567) | no: 567, below |
| Doors | blue | yes | 375 (374) | none in its run | 3 (618@567) | 0 | 0 | 1 | 3 | no: 567, below |
| Buttons | orange | yes | 1054 (1054) | 7 / 2 / 0 | 3 | 10 | 0 | 2 | 0 | yes |
| Buttons | blue | yes | 1060 (1054) | 8 / 0 / 0 | 0 | 3 | 0 | 7 | 3 | yes |
| Lasers | orange | yes | 1096 (1097) | 6 / 2 / 0 | 3 | 6 | 0 | 0 | 4 | yes |
| Lasers | blue | yes | 1098 (1097) | 7 / 1 / 0 | 7 | 3 | 0 | 3 | 3 | yes |
| Laser Crusher | orange | yes | 564 (565) | 2 / 0 / 0 | 6 | 2 | 0 | 0 | 0 | yes |
| Laser Crusher | blue | yes | 564 (565) | none in its run | 0 | 0 | 0 | 0 | 6 | yes |
| Flings | orange | yes | 779 (779) | 4 / 1 / 0 | 8 | 6 | 0 | 0 | 0 | yes |
| Flings | blue | yes | 787 (779) | 4 / 0 / 0 | 0 | 0 | 0 | 9 | 8 | yes |
| Infinifling | orange | yes | 631 (631) | 3 / 0 / 0 | 9 | 4 | 0 | 0 | 3 (501@759) | no: 759, below |
| Infinifling | blue | yes | 631 (631) | 2 / 1 / 0 | 3 (501@759) | 0 | 0 | 0 | 7 | no: 759, below |
| Vertical Flings | orange | yes | 823 (823) | 4 / 1 / 0 | 0 | 2 | 0 | 0 | 1 | yes |
| Vertical Flings | blue | yes | 823 (823) | 2 / 2 / 1 (pickup 1103) | 0 | 2 | 0 | 12 | 0 | no: 1103, below |
| Fling Crushers | orange | yes | 826 (826) | 5 / 3 / 0 | 4 | 6 (2460@963) | 0 | 0 | 1 | no: 963, below |
| Fling Crushers | blue | yes | 832 (826) | 7 / 0 / 0 | 0 | 1 | 0 | 8 | 4 | yes |
| Bridge Testing | orange | no | (1988) | 3 / 0 / 1 (portal 1343), to 1553 | 65 (632@1459, 675@1534) | 2 | 0 | stuck at 1553 | 52 (6 of 256+) | no: 1343, below |
| Bridge Testing | blue | no | (1988) | 0 / 0 / 0, to 1537 | 0 | 1 | 0 | stuck at 1537 | 95 (6 of 256+) | no: 1343, below |
| Wall Repulsion | orange | yes | 1055 (1055) | 2 / 0 / 0 | 12 | 3 | 0 | 0 | 2 | yes |
| Wall Repulsion | blue | yes | 1058 (1055) | 4 / 0 / 0 | 2 | 1 | 0 | 3 | 12 | yes |

The waits of 1 to 12 ticks are the partner holding for a portal or press of the driven player
that came a few ticks later in our game than in the run; the run
times stay within 8 ticks of the WR. No hold gave up in any row.

**What isn't clean, and why** (not fixed in #1009; #1026 below takes each up):
- **Doors 567 and Infinifling 759: a one-tick race at a portal.** The other robot falls into a
  portal of the partner's pair (Doors: orange's floor portal 2 at 562 to 563; Infinifling:
  orange's floor portal 2 at 758 to 759), and the partner's next shot moves one end of that pair
  a tick or two later in the run (564, 761). In our game the shot lands one tick earlier (563,
  760), the pair is gone before the other robot goes through, and it is pulled back about 500 to
  600 units. A guest's demo gets the server's state every few ticks, so the run's tick for the
  portal can be up to two ticks late, and its commands' lag (3 ticks) is one figure for the whole
  run (a shot's own is taken from its packets, "The run's outcomes"). The same happens with either robot as the partner. A fix would hold the partner's shot
  while the other player is going into its pair.
- **Vertical Flings blue 1103: a skip outran a falling cube.** The driven orange stands at
  the exit door from about run tick 1008, as it did in the run, and a skip moved the partner from 1008 to 1072. Its second race button press at 957 made the
  dropper's cube; 64 ticks of the world's time were skipped, so at 1103 our cube was still
  788 units up in the dropper and the pickup missed. Its drop (1173) and the ball button's press
  (1175) were done for it, and the chamber finished on the WR's time.
- **Fling Crushers orange 963: a hard sync across a portal.** The run jumps into blue's wall
  portal between 958 and 960 while pressing use; our partner, hard synced to its run at 951, 954
  and 958 for those presses (each 1 to 2 units), stays at the near side, and the sync for the
  use at 963 puts it through: 2460 units. Its use of `button_timer` (968) was done for it, and
  the chamber finished on the WR's time.
- **Bridge Testing 1343: neither portal of orange's pair placed yet.** Orange's first shot
  (1343) places nothing in our game. Most likely the walls there, which move on the map's own
  clock (the conveyors' `func_tanktrain`s), aren't where they were in the run at that tick: our
  game's challenge mode timer stops after 22 ticks and starts again (`cm_timer_stop` with 22
  ticks), so the run's clock and the map's differ from the run's by some ticks; not confirmed.
  With no portal of the pair placed yet there is nothing to move: the gun's
  two `prop_portal`s are both at the origin, the run's two weren't 3 apart (124 and 1093), so
  which is portal 1 isn't known. Without it the ball (1507) can't reach its socket, `camera_door_7`
  never opens and the partner waits at 1553 (1537 as blue); its pull-backs at 1459 and 1534 are
  most likely the run's crossings of that missing portal. The driven robot's later portals and
  pickup then fail too, with pull-backs up to 10467 units. Placing the first portal of a pair
  would need each `prop_portal`'s pair and number, which VScript doesn't give; that is an engine
  getter (out of this issue's scope).

Unit tests (`tests/test_partner_gates.cpp`, `tests/test_demos.cpp`, `tests/test_practice.cpp`):
`test_portal_moved_opens` (1), the through-a-portal test's `just_crossed` and a player a tick
behind (2), the `cmd1 script` prefix in the portal and taunt line tests (3),
`test_portal_fallback`'s misplaced shot (4),
`test_use_through_portals` with Buttons' demos (5), `test_partner_carried`'s baseline sent in an
update (6), `test_pickup_comes_later` and `match_entity`'s own index farther away (7).

## The last five full runs (#1026)

The rows #1009 left unclean, taken up one by one; the runner and its table are #1009's.

**What was wrong, and the fix for each:**
1. **Vertical Flings blue 1103: a skip outran a falling cube.** A skip moves the partner's
   run ahead, but the world's clock doesn't skip: the dropper's cube the run picks up at 1103
   was still falling until 1102 (the run took it as it landed), so after a skip from 1008 our
   cube was still in the dropper. The demo now keeps, for each pickup, the last packet that moved
   the object before it (`demos::carried_t::m_moved`), and a skip gains no more than the object
   lay still before the run took it, less `skip_lead` (`skip_landing`): here none, so it
   doesn't skip.
2. **Bridge Testing 1343: no portal of orange's pair to place.** The portal is now found by its
   portal gun's linkage group (`linked_portal`, "The run's portals" above), read through a new
   engine getter: `EngineBridge::server_entity` gives a `prop_portal`'s `m_iLinkageGroupID`,
   `m_bIsPortal2` and `m_bActivated`, a `weapon_portalgun`'s `m_iPortalLinkageGroupID` and a
   player's active weapon, looked up by name in the classes' data maps on both OSes
   (`docs/re/portal_placement.md`). Orange portal 1 is placed for it at 1343 (our prop_portal
   1095), the ball reaches its socket and `camera_door_7` opens on the run's time.
3. **Doors 567 and Infinifling 759: the shot race.** The other robot goes into the partner's
   pair just as the partner's next shot moves one of its portals; ours came a tick or two off
   the run's order. A shot of the player's own now waits while the other player is going into the
   pair (`going_into`: their middle closing on a portal fast enough to be within half a portal's
   height of it in `shot_wait_most`, 4, ticks), then fires with the run's view
   (`Replay::wait_shot`, `shot_until`), still counted as the run's portal (within
   `outcome_late`). Going into the portal the shot moves (Doors' blue falling into orange's floor
   portal 2 at 562), it waits until they are through, 4 ticks at most. Going into the portal that
   stays, they come out of the new one: it waits only so as not to land before the run's portal
   (Infinifling's blue comes out of orange's new portal 1 at 761; landed at 760 it is a tick
   early, 501 units off). On Lasers at 776 blue's portal 2 lands at 777, the tick after, so
   nothing waits; waiting until orange was through there cost the Lasers orange row in a first
   pass. The test drive watches the other player for it too.
4. **Fling Crushers orange 963: a hard sync across a portal.** The run's packets have it come out
   of blue's wall portal at 960 (in at 958); ours, a few ticks behind, is still at the near side
   when its use at 963 syncs it to the far side. A sync whose run came out of a portal at most
   `crossing_late` ticks before, with the player still within `portal_slack` of where the run
   went in, now follows the path through the portal: the step is measured from where the run went
   in (`sync_through`), and the log says so.
5. **Bridge Testing 1724: a ball caught in flight on the world's clock (the timer theory).** With
   the portal placed, orange's next pickup missed: the run catches a `ball_fake` (1109) that the
   map flings across the room every 300 ticks (`ptemplate_ball_fake`), on the map's own clock.
   Our run starts at our challenge mode timer's start (which stops after 22 ticks and starts
   again), so the map's cycle and the run's clock are about 100 ticks out of step with the run's:
   ours passes the catch's place at our 1137 and 1437 (run ticks 1621 and 1921), the run's at
   1722. A demo now keeps an object's flight in the `catch_window` (90) ticks before a pickup
   (`demos::carried_t::m_coming`); a pickup whose object flew `catch_travel` (256) units or more,
   far from the player, is a catch, and the replay waits, standing, at the last moment on the ground
   between 90 and 30 ticks before it until one of our objects is within `catch_reach` (48) of
   where the run's was there (`catch_hold`, a hold of kind `catches` that no setting
   clears; it gives up after `catch_give_up`, 600, ticks). Orange waits 177 ticks there
   and catches the next ball. The first ball (`ball_training`, rolling off its conveyor at 1507)
   is a catch too and is in step with ours: its wait ends at once.

**The twenty runs** after the fixes (Windows, hidden games, one per row, 2026-12-11; the six
maps with a shot wait again after its last change). Ticks are the run's; "driven" is the other
robot, played by the test drive from its own demo. Waits are server ticks the partner waited.

| Map | Partner | Finished | Time (WR) | Outcomes: landed / done for it / missed | Pull-backs (256+) | Hard syncs | Holds given up | Waited | Driven | Clean? |
|---|---|---|---|---|---|---|---|---|---|---|
| Doors | orange | yes | 374 (374) | 4 / 1 / 0 | 4 | 2 | 0 | 0 | 0 pull-backs, 0 syncs | yes |
| Doors | blue | yes | 375 (374) | none in its run | 1 | 0 | 0 | 1 | 3 pull-backs, 2 syncs | yes |
| Buttons | orange | yes | 1054 (1054) | 7 / 2 / 0 | 3 | 10 | 0 | 2 | 0 pull-backs, 3 syncs | yes |
| Buttons | blue | yes | 1080 (1054) | 8 / 0 / 0 | 0 | 3 | 0 | 27 | 4 pull-backs, 9 syncs | yes |
| Flings | orange | yes | 779 (779) | 4 / 1 / 0 | 8 | 6 | 0 | 0 | 0 pull-backs, 0 syncs | yes |
| Flings | blue | yes | 787 (779) | 4 / 0 / 0 | 0 | 0 | 0 | 9 | 8 pull-backs, 6 syncs | yes |
| Infinifling | orange | yes | 631 (631) | 3 / 0 / 0 | 9 | 4 | 0 | 0 | 0 pull-backs, 0 syncs | yes |
| Infinifling | blue | yes | 631 (631) | 2 / 1 / 0 | 0 | 0 | 0 | 0 | 7 pull-backs, 4 syncs | yes |
| Lasers | orange | yes | 1097 (1097) | 6 / 2 / 0 | 3 | 6 | 0 | 0 | 4 pull-backs, 2 syncs | yes |
| Lasers | blue | yes | 1098 (1097) | 7 / 1 / 0 | 8 | 4 | 0 | 3 | 3 pull-backs, 6 syncs | yes |
| Laser Crusher | orange | yes | 564 (565) | 2 / 0 / 0 | 6 | 2 | 0 | 0 | 0 pull-backs, 0 syncs | yes |
| Laser Crusher | blue | yes | 564 (565) | none in its run | 0 | 0 | 0 | 0 | 6 pull-backs, 2 syncs | yes |
| Vertical Flings | orange | yes | 823 (823) | 4 / 1 / 0 | 0 | 2 | 0 | 0 | 1 pull-backs, 2 syncs | yes |
| Vertical Flings | blue | yes | 825 (823) | 4 / 1 / 0 | 0 | 2 | 0 | 5 | 0 pull-backs, 2 syncs | yes |
| Bridge Testing | orange | no | - (1988) | 5 / 3 / 0 | 65 | 8 | 0 | 181 | 23 pull-backs (256+: 2429@2173, 865@2239, 861@2357, 518@2583), 1 syncs | no |
| Bridge Testing | blue | yes | 2200 (1988) | 4 / 0 / 0 | 2 | 1 | 0 | 212 | 70 pull-backs, 13 syncs | yes |
| Fling Crushers | orange | yes | 826 (826) | 5 / 3 / 0 | 4 | 6 | 0 | 0 | 1 pull-backs, 2 syncs | yes |
| Fling Crushers | blue | yes | 832 (826) | 7 / 0 / 0 | 0 | 1 | 0 | 8 | 4 pull-backs, 5 syncs | yes |
| Wall Repulsion | orange | yes | 1055 (1055) | 2 / 0 / 0 | 12 | 3 | 0 | 0 | 2 pull-backs, 1 syncs | yes |
| Wall Repulsion | blue | yes | 1058 (1055) | 4 / 0 / 0 | 2 | 1 | 0 | 3 | 12 pull-backs, 3 syncs | yes |

**What isn't clean, and why:**
- **Bridge Testing orange: the two levers at the end.** Orange's catch wait (5) puts it about
  180 ticks behind its run, but the test drive plays blue on its run's clock alone, so blue gets to
  the end's two levers (`lever_2b` for blue, `lever_2a` for orange; in the run they moved 10 ticks
  apart, 1993 and 2003) and presses about 180 ticks before orange does. In our game `lever_2b`'s
  knob then moves (server tick 1723, after orange's press at about 1690), `lever_2a`'s never
  does, and orange waits at 2005 for it to the end of the row; blue goes on alone and is pulled
  back across the map. The levers want the two presses close together. That's the runner's
  stand-in, not the partner: a player waits for a partner who waits, and the blue row (the partner
  as blue, the driven orange waiting for its own catch) finishes clean. Having the driven robot wait
  at its run's holds too was tried and taken back: it lagged the partner by the difference of
  their waits (blue's 145 ticks against orange's 181) and both rows stopped at the levers. Left for
  later: a press the run made together with the other player's could wait for it, and press again
  if its gate doesn't move. Done in #1032, which also found that orange presses both levers.

Unit tests (`tests/test_partner_gates.cpp`, `tests/test_practice.cpp`): `test_skip_keeps_world_time`
with Vertical Flings' cube (1), `test_portal_fallback`'s linkage lookup and its line (2),
`test_shot_waits` with Doors' blue at 562 and a player going into the portal that stays (3),
`test_fling_crushers_outcomes`' `sync_through` at 963 (4), `test_catch_waits` with Bridge
Testing's ball at 1724 and `test_bridge_testing_ball`'s rolling ball (5). The engine getter (2)
is checked in the game only. Linux: the getter's fields are found by name, with no Linux offset
to add. `server.so` has the same fields, and Bridge Testing's orange portal 1 at 1343 was placed on
its linkage group's portal in the game on Linux too (#1029, docs/re/portal_placement.md).

## Bridge Testing's ball clock and end levers, Buttons blue (#1032)

**What was wrong, and the fix for each:**
1. **Bridge Testing's ball clock.** The `ball_fake` orange catches at 1724 comes on a cycle of the
   map's own: it is made (`ptemplate_ball_fake`), falls into the pit under the room, where a
   trigger kills it and makes the next one, about every 300 ticks, from the map's load. The
   demo never sees one made (the player first sees it in flight), so the cycle can't be lined up
   from the demo; the flight can. The demo now keeps the carried object's `m_iName`
   (`demos::carried_t::m_name`), and `EngineBridge::server_entity` gives an entity's name
   (`server_entity_t::m_name`, the field already noted as `entity_target_name`,
   `docs/re/engine_events.md`). On the tick the run's kept flight before a catch starts
   (`catch_window`), ours of the same name, the nearest, is put where the run's was with the run's
   speed over its first `flight_speed_ticks` (6) ticks (`flight_start`, `Replay::fly`); ours
   already within `catch_reach` is left alone, so a dropper's cube that falls in step isn't
   touched. The catch's wait (`catch_hold`, #1026) then ends at once: orange's wait there went
   from about 180 ticks to none in the twenty runs below.
2. **The end levers.** #1026 had them as one per robot. They aren't: in the WR orange presses
   both, standing between them with use spammed, `lever_2b` at 1992 and `lever_2a` at 2002; blue
   never presses use in the whole run. Each lever (`func_door_rotating`, opened by use) holds its
   state on `coopman_turret_door1` only while it swings, so the two must swing about as close
   together as in the run. In our game the second press usually doesn't move `lever_2a` (in four of
   this issue's five Bridge Testing runs with the partner as orange or the driven orange; why
   wasn't found). A use isn't an
   input, and a lever's first input (`Close`, from its `cancel_close` relay) comes only when it is
   fully open, about 30 ticks after the press, so the holds also saw the levers late. Now
   (`press_pairs`, `Replay::press_together`, `recorded_partner/presses.cpp`):
   - two movers of one make (*twins*: their moves as long, within `twin_slack`, 4, ticks) that
     opened within `pair_window` (30) ticks of each other, at least one by this player's use, are
     a pair. A use belongs to a mover when it came up to `use_lead` ticks before the mover opened,
     the eye within `use_reach`, and no other mover that started then is nearer the eye
     (`own_press`): orange's use at 1992 is within reach of both levers, and goes to `lever_2b`,
     the nearer;
   - from `pair_watch` (120) ticks before the press, both are watched in our game (found by
     name, then their place and angles each tick): one `moved_least` (1) unit or degree from where
     it was first seen has started moving, and the holds for it end from then (`gate_moved`);
   - its own mover that hasn't moved `press_late` (4) ticks after the run's did, counted on the
     server's clock (a hold for that mover stops the run's), or whose twin moved later than the
     run's lead and `pair_slack` (10) allow, is pressed again with `Open`
     (`cmd1 script {EntFire("<name>","Open","",0,null)}`), `press_most` (3) times at most,
     `press_gap` (10) ticks apart;
   - a press the run made after the other player's press of its twin waits for that one to move
     (a step hold before the press, `run_holds`);
   - every hold on a mover with a twin watches it the same way (`has_twin`,
     `Replay::watch_movers`), for the robot that presses nothing too: blue's hold at 2049 for
     `lever_2b` waited 15 ticks for its `Close`, and now none.
   Watching is limited to twins: a platform that moves by itself would end a hold at once.
3. **Buttons blue's 26 ticks.** Not the blue partner's own: it waits only for what the driven
   orange (the test drive, standing in for the player) does late, and that varies from run to
   run (1066 to 1082 in this issue's runs). In the debug run: orange portal 1 at 986 is a long
   shot through blue's portals that a few units of drift make miss, so it is placed for it at 992
   (`outcome_late`), and blue's shot at 1006, which waits as long after it as the run did, waits
   7 ticks; then the driven orange's catch of the dropper's cube comes 6 ticks late (its button
   presses came a few ticks late), and so does `@exit_door`, where blue waits 6 ticks more. With
   a player in orange's place these are the player's ticks, as with any partner. Left as is.

**The twenty runs** after the fixes (Windows, hidden games, one per row, 2026-12-11). Ticks are
the run's; "driven" is the other robot, played by the test drive from its own demo. Waits are
server ticks the partner waited.

| Map | Partner | Finished | Time (WR) | Outcomes: landed / done for it / missed | Pull-backs | Hard syncs | Holds given up | Waited | Driven | Clean? |
|---|---|---|---|---|---|---|---|---|---|---|
| Doors | orange | yes | 374 (374) | 4 / 1 / 0 | 4 | 2 | 0 | 0 | 0 pull-backs, 0 syncs | yes |
| Doors | blue | yes | 375 (374) | none in its run | 0 | 0 | 0 | 1 | 4 pull-backs, 3 syncs | yes |
| Buttons | orange | yes | 1079 (1054) | 6 / 3 / 0 | 2 | 10 | 0 | 31 | 1 pull-backs, 4 syncs | yes |
| Buttons | blue | yes | 1080 (1054) | 8 / 0 / 0 | 0 | 3 | 0 | 27 | 3 pull-backs, 9 syncs | yes |
| Lasers | orange | yes | 1097 (1097) | 6 / 2 / 0 | 3 | 6 | 0 | 0 | 2 pull-backs, 2 syncs | yes |
| Lasers | blue | yes | 1098 (1097) | 7 / 1 / 0 | 7 | 4 | 0 | 3 | 3 pull-backs, 6 syncs | yes |
| Laser Crusher | orange | yes | 564 (565) | 2 / 0 / 0 | 5 | 2 | 0 | 0 | 0 pull-backs, 0 syncs | yes |
| Laser Crusher | blue | yes | 564 (565) | none in its run | 0 | 0 | 0 | 0 | 5 pull-backs, 2 syncs | yes |
| Flings | orange | yes | 779 (779) | 4 / 1 / 0 | 8 | 6 | 0 | 0 | 0 pull-backs, 0 syncs | yes |
| Flings | blue | yes | 779 (779) | 4 / 0 / 0 | 0 | 2 | 0 | 1 | 8 pull-backs, 6 syncs | yes |
| Infinifling | orange | yes | 631 (631) | 3 / 0 / 0 | 9 | 4 | 0 | 0 | 0 pull-backs, 0 syncs | yes |
| Infinifling | blue | yes | 631 (631) | 2 / 1 / 0 | 0 | 0 | 0 | 0 | 9 pull-backs, 4 syncs | yes |
| Vertical Flings | orange | yes | 823 (823) | 4 / 1 / 0 | 0 | 2 | 0 | 0 | 1 pull-backs, 2 syncs | yes |
| Vertical Flings | blue | yes | 825 (823) | 4 / 1 / 0 | 0 | 2 | 0 | 5 | 0 pull-backs, 2 syncs | yes |
| Fling Crushers | orange | yes | 826 (826) | 5 / 3 / 0 | 4 | 6 | 0 | 0 | 1 pull-backs, 2 syncs | yes |
| Fling Crushers | blue | yes | 832 (826) | 7 / 0 / 0 | 0 | 1 | 0 | 8 | 5 pull-backs, 5 syncs | yes |
| Bridge Testing | orange | yes | 1991 (1988) | 9 / 3 / 0 | 67 | 14 | 0 | 7 | 0 pull-backs, 1 syncs | yes |
| Bridge Testing | blue | yes | 1992 (1988) | 4 / 0 / 0 | 0 | 1 | 0 | 4 | 66 pull-backs, 15 syncs | yes |
| Wall Repulsion | orange | yes | 1055 (1055) | 2 / 0 / 0 | 5 | 3 | 0 | 0 | 0 pull-backs, 1 syncs | yes |
| Wall Repulsion | blue | yes | 1058 (1055) | 4 / 0 / 0 | 2 | 1 | 0 | 3 | 6 pull-backs, 3 syncs | yes |

**What changed against #1026's table, and why:**
- **Bridge Testing:** orange finishes, at 1991; blue at 1992 (was 2200); both within 4 ticks of
  the WR.
- **Buttons orange: 1079 (1054 in #1026's table, 1053 in this issue's first run on `main`).** It
  waits 29 ticks for its catch of the dropper's cube at 1213: the cube drops late because the
  driven blue's button presses come late. Not this change: a build of `main` as it is gives the
  same (1077, 29 ticks), and so does this branch with the new per-tick code off (1075); none of
  it acts on Buttons (no flight, no pair, no twin). Like Buttons blue (3 above), the ticks are
  the driven robot's, with a player in its place the player's.
- **Flings blue:** 779 (787 in #1026), within the runs' usual spread.

Unit tests (`tests/test_partner_gates.cpp`): `test_ball_flight` (1: the flight's start and speed,
a played replay that puts ours on it once and leaves ours in step alone, and the WR's
`ball_fake` at 1724 from P2SR_TEST_DEMOS), `test_press_together` (2: the pair and its line, the
step hold, a played replay that presses again when its lever doesn't move, when the twin moves
late and while held for its own lever, a hold on a twin ended by watching with no press of its
own, and the WR demos: orange's two presses pair up, nothing else in the twenty does). The name
read (1) and the `Open` input (2) are checked in the game only. Linux: nothing OS-specific was
added; not run on Linux.

## Placed on its run every tick (#1108)

The default playback now works the way the p2-practice plugin plays a partner (the maintainer's
choice, docs/decisions.md). The engine pieces came through their own issues: a player's own
movement off and on (#1118) and a placement that keeps interpolation (#1120).

### p2-practice against ours, point by point

| What | p2-practice | Ours before #1108 | Ours now |
|---|---|---|---|
| Where the partner is | set every server tick to the run's position, angles and velocity (VScript `SetAbsOrigin`, `SetVelocity`) | its own movement ran the run's inputs; velocity steered back toward the run each tick, and a teleport past the pull-back distance (16 units) | set every server tick to where the run had it after its newest command (`place_player`: SetAbsOrigin, SetAbsVelocity) |
| The game's movement for it | off while placed (`m_flLaggedMovementValue` 0) | on | off while placed (`set_player_moves`), back on at the run's end and on release |
| Its inputs | none: no commands | the run's commands every tick | the run's commands every tick: with the movement scaled to 0 they still give its view, shots and uses (`CGameMovement::ProcessMovement` is the only reader of the value, and scales only the frame time) |
| A step over a portal | `SetOrigin` past 64 units | a pull-back, or left to cross on its own within the portal slack | a teleport when the step is longer than any run goes in a tick (`fastest`), counted and logged |
| Portals, pickups, buttons | placed or fired directly, 2 ticks early, retried | the run's outcomes (#1004, #1007): its own shots and uses, else done for it | unchanged |
| Our timer's start moving the run's start | n/a (it plays from its own clock) | only the start tick moved: the newest command's tick, the last sync and shot ticks, and the signal, drop and outcome cursors kept the old start's values | the timeline starts again from the timer's tick (`start`), every clock and cursor fresh |
| Near the finish | placed at the host's snapshot positions | its run | its run |

### Root causes of the old playback's drift and pull-backs

1. **Two movers.** The game moved the partner from its inputs and the replay steered its velocity
   toward the run on top. Any difference in the world (a slightly different start, a prop, the
   other player) made it drift until the 16-unit pull-back moved it back with a teleport. Each
   teleport stood it still on screen for about two ticks, which looked like rubber-banding.
   Placement has one mover, so there is nothing to drift.
2. **Stale clocks after our timer starts.** In coop our timer starts twice (when the level starts,
   then when both players are in, as the run's did). Each start moved the run's start tick, but
   the replay's other clocks still counted from the old one. Signals, drops and outcomes already
   passed weren't played again, and the last sync tick kept shots from syncing until the run
   caught up. `timer_started` now restarts the timeline.

The other suspects from the investigation didn't show in these runs. The guest's command lag and
the outcomes' schedule gave no misses, and no object was matched wrong.

### Before and after (2026-12-12)

Hidden game runs, partner orange, `partner_full_runs.ps1 -Seconds 120` on Windows. Each pair is
one coop run's two demos from the archive (Doors 261285/261284, Lasers 246163/246164,
Infinifling 341215/341216), the same for both builds. "Before" is `main` at #1120, "after" this
change.

| Chamber | Run's time | Finished before / after | Pull-backs before / after | Hard syncs before / after | Placement teleports after | Outcomes landed + done for it, both |
|---|---|---|---|---|---|---|
| Doors | 440 | 440 / 440 | 5 (17 to 87 units) / 0 | 3 / 2 | 2 (611, 368 units: portals) | 3 + 2 of 5 |
| Lasers | 1097 | 1098 / 1098 | 2 / 0 | 4 / 1 | 3 (584, 583, 734: portals) | 6 + 2 of 8 |
| Infinifling | 631 | 631 / 632 | 8 / 0 | 4 / 2 | 0 | 3 + 0 of 3 |

Both builds finish all three within a tick of the run. The difference is the corrections: the old
playback was moved back 15 times in three runs, the placed one never. At Lasers' 778 and 779 the
same portal step was teleported twice: the position the replay reads was a tick old after the
first one. It goes to the same place, so nothing shows.

**Limits.** Linux wasn't run in game.
The near-finish host snapshots p2-practice uses aren't copied; no run here needed them.

## 1:1 with p2-practice (#1129)

#1108 placed the partner every tick, but it still differed from p2-practice in how it fills in the
run between recorded positions, and it kept the old drive's steering, pull-backs, hard syncs and
settings around it. #1129 matches the placement to p2-practice (read as a reference only, none of
its code is used) and removes the rest. Without the engine's placement (#1118, #1120) the feature
stays off and `p2sr_status` says why; a placement the game refuses mid-run stops it with a notice.

### p2-practice against ours, point by point

| What | p2-practice | Ours after #1108 | Ours now |
|---|---|---|---|
| The run between a guest's positions (every 3 or 4 ticks) | a curve through the positions with each one's velocity; the velocity in between goes evenly from one to the next | a straight line, the packet's own velocity | the same curve (`path_at`, cubic Hermite, on each axis no further than either position, so one that stopped at a wall doesn't go into it: Gel Maze's orange at 1084 was 0.5 in the wall, held up the part it rides and was crushed); each position's velocity from its neighbours (`moment_velocity`: central difference, one-sided next to a portal or a gap) |
| A step through a portal | each side goes on with its own velocity, the near side to half the step, then the far side | stood at the near side until the far side's position | as p2-practice |
| Positions further apart than 30 ticks | not filled in | a straight line however long | held at the earlier one (`max_moment_gap`) |
| Leaving the ground | velocity's rise raised to the rise the run makes that tick (under 64 units a tick), as the game, finding it barely rising, puts it back on the floor | none: the game's ground check held it down for a tick or two | as p2-practice (`give_rise`) |
| The other player where its run is | put just out of them the shortest way (32 wide, 72 tall or 36 crouched, 0.05 apart), every tick | only while waiting: walked back along its run to a clear spot | as p2-practice, every tick, its own crouch from the run's packets (`clear_of`); the test drive, a person's stand-in, doesn't give way, as p2-practice's driven robots give way only to people |
| A long step | a teleport past 64 units | a teleport past the fastest step a run makes (about 100 units a tick) | a teleport past 64 units a tick (`jump_reach`) |
| Before a shot or use | nothing: it is on its run | put on its run first (a hard sync), even when a unit off | nothing: it is on its run |
| No placement in this game | n/a | steering and pull-backs, with two settings | off, the reason in `p2sr_status` |
| The test drive's player | n/a | steered (it got no placement) | placed as the partner is |

### What stays different

- **The game's movement and the crouch.** p2-practice turns the robot's movement off and sets its
  eye height to the run's crouch each tick. Ours keeps the game's movement on (#1139, below), and
  the game crouches it from the run's commands.
- **Inputs.** p2-practice gives the robot no commands and fires its uses and portals itself, two
  ticks early and retried. Ours runs the run's commands for the view, shots and uses, and the
  run's outcomes (#1004, #1007) do what didn't happen (why it stays that way: #1139, below).
- **Velocities.** p2-practice reads a guest's velocities from the demo's entity snapshots; the
  client reads positions from the packets only, so velocities are worked out from them.
- **Near the finish** p2-practice uses the host's view of the guest; not read here.
- **Objects:** p2-practice drops what the robot carries 4 ticks before a portal trip and moves
  every object along the run's path; ours carries and drops by the run's outcomes and moves only
  what the partner dropped (#914) and held (#1004).
- **God mode** for the robot isn't set.

### Removed

- Replay: `steer_velocity`, `steer_ticks`, `syncs`/`sync`, `sync_buttons`, `sync_reach`,
  `sync_side`, `sync_through`, `path_t::m_through`, `crossing_late`, `just_crossed`,
  `portal_slack`, `drifted`, `too_near`, `player_clearance`, `clear_back_reach`, `clear_speed`,
  `clear_spot` and the walk aside while waiting, `follow_t::pulled_back`, `placing`,
  `pull_backs`, `run_pull_backs`, `pulled_by`, `hard_syncs`, `follow`'s reach, and their state.
- Recorded partner: the **Recorded partner pull-back** row (`recorded_partner_reach`,
  `default_reach`), the **Show partner pull-backs** row (`recorded_partner_cue`, `cue_ticks`,
  `big_pull_back`) and its notice, the pull-back count in the end notice, the fallback without
  placement.
- Test drive: the frames file's `pulled` column.

### Before and after

Hidden game runs, partner orange, `partner_full_runs.ps1 -Seconds 120` on Windows, from the
world records' board demos (Doors 184545/184544, Lasers 67590/67591, Infinifling 160256/160257),
the same for both builds. "Before" is `main` at bc2a8d7c, "after" this change.

| Chamber | WR | Finished before / after | Placement teleports before / after | Hard syncs before / after | Pull-backs before / after (partner, driven player) | Outcomes landed + done for it, before / after | Off where placed a tick before, after |
|---|---|---|---|---|---|---|---|
| Doors | 374 | 374 / 374 | 3 / 2 | 0 / none | 0, 0 / none | 4 + 1 / 4 + 1 of 5 | 5.03 units average, 48.2 at most; 2 portal trips |
| Lasers | 1097 | not finished / 1097 | 1 / 1 | 3 / none | 0, 1 / none | 4 + 2 / 6 + 2 of 8 | 4.45 average, 27.6 at most; 1 portal trip |
| Infinifling | 631 | 632 / 631 | 2 / 0 | 0 / none | 0, 0 / none | 3 + 0 / 3 + 0 of 3 | 5.00 average, 20.0 at most; 2 portal trips |

All three now finish on the record's tick, Lasers too, which before stopped short of the finish
within the two minutes. The driven player, steered before, is placed now: its hard syncs (0, 4
and 2 before) are gone, and it was teleported once in all three runs. "Off" is how far the game
had the partner from its last placement a tick later; it grows with its speed (the largest at
flings), about one tick of its own velocity, and stays under 64 units, so it never teleports for
it. A portal it was placed into takes it through by itself (the portal trips). #1139 found where
that tick came from and replaced this measure (below).

## The game's movement stays on (#1139)

#1129 left two differences from p2-practice: the eye height while crouched, and about one tick of
the partner's own speed between where it was placed and where the game had it a tick later.
Both had one cause.

**What happened.** The partner turned its player's movement off once (`m_flLaggedMovementValue`
0, #1118) when it first placed it. A coop level's start spawns both players again, and the spawn
sets the value back to 1. So the movement was off only until then and on for the rest of every
run. Each tick the game ran the run's command from the placed state, which moved the partner one
tick of its speed: the "off" above. That step is the run's own, since the partner is placed for
the tick just run, before the next one runs. Measured in a hidden Doors run with a debug build,
both players read 1 from the spawn on, and the step matched the speed over a tick to about 0.1
units.

**Movement really off is worse.** With the value asked for every tick, as p2-practice does, the
same Doors run:

- ended each tick about one tick behind its run (the driven player 9.1 units off at run tick 604,
  against 0.1);
- crouched wrong: the game never finishes a crouch or stands up again with no frame time (128
  frames crouched, 112 of them where the run wasn't);
- didn't finish: the timer never stopped at the end.

Holding the eye height after each server tick put the eyes right, but not the rest.

**So the movement stays on, and nothing turns it off any more.** The run's command, run by the
game from where the partner is placed, gives its next step, its crouch (the eye height goes to 28
and back with the game's own easing), and the triggers it touches on the way, as the run's
player had them. The partner's commands are the run's own, so this follows the run. Gone:
`EngineBridge::set_player_moves`, `m_lagged_movement`, `write_float_field` and its test, the
replay's `m_set_moves` source and `give_moves_back`, and the RE note for the field.

The end line's measure is now how far each server tick left the partner from its run's place
for that tick ("off its run after each server tick"), counted only after a placement on its run's
place (not one beside the other player).

**Firing stays the run's commands plus the outcomes.** p2-practice fires portals and uses itself
because its robots get no commands. Ours run the run's shots and uses from the run's place on the
run's tick, so most land by themselves (Doors 4 of 5 in this change's run; Lasers 6 of 8 and Infinifling 3 of 3 in #1129's), and the
outcomes place or press only the rest, within 6 ticks. Firing directly instead would lose the
shot's animation, sound and the game's own portal rules. It would also need p2-practice's lead,
retries and checks for a person's portal in the way. Run legality is the same either way (the
partner is `practice_only`).

| Doors, partner orange (hidden, Windows) | Finished | Outcomes landed + done for it | Partner off its run (average, most) | Driven player off its run | Driven player's crouch frames wrong |
|---|---|---|---|---|---|
| main (movement on after the spawn) | 374 | 4 + 1 of 5 | n/a (old measure: 5.03 from the placement) | 0.1 at run tick 604 | 0 of 15 |
| movement off every tick (tried, not kept) | no | 2 + 3 | 0.35 from the placement (old measure) | 9.1 at run tick 604 | 112 of 128 |
| this change | 374 | 4 + 1 | 1.33 average, 57.9 at most (a teleport step at 438) | 0.16 average | 0 of 15 |

## Build-out steps

Each is an issue that links back to #848:

1. [#852](https://github.com/aIIison/client/issues/852) **The server's clock** for the
   partner's commands and positions.
2. [#853](https://github.com/aIIison/client/issues/853) **Steering and hard syncs** instead of
   jumps.
3. [#854](https://github.com/aIIison/client/issues/854) **Chamber changes:** the partner follows
   the session.
4. [#855](https://github.com/aIIison/client/issues/855) **Playing as orange:** You play, the HUD's
   comparison, and the scoreboard name (RE).
5. [#856](https://github.com/aIIison/client/issues/856) **Pings, countdowns and taunts** from the
   demo (RE first).
6. [#857](https://github.com/aIIison/client/issues/857) **Practice and Board UI** for the run, the
   robot and the demo's state.

They go in that order, one at a time: each touches `src/features/recorded_partner/`, and 2 uses
1's timeline.

# Recorded partner that adapts to the player's run

A plan (#955) for a recorded partner that plays along with the live player instead of on its run's
clock alone. Nothing here is built yet; the steps at the end are the proposed issues, in order.
How today's partner works is in [recorded_partner.md](recorded_partner.md).
Since #1108 and #1129 the partner is placed on its run every tick; the steering, pull-backs and
hard syncs this plan mentions are gone, and a held partner is placed at its hold point.

## The problem

Today the partner replays its run on one clock: our challenge mode timer's start is the run's
start (#916), and from there every server tick is the run's same tick. The world is the player's,
not the run's. When the player is slower than the run's other runner, the partner reaches a door,
airlock or fizzler that the player hasn't opened yet. Steering then fails, and the pull-back
(#853) teleports it to the run's path beyond the obstacle: it phases through. Or it walks on
without the player and finishes alone. A real partner would wait at the door, then go on from
there.

The aim: the partner waits where its run depended on something the player hasn't done yet, and
then continues its run, shifted later by the time it waited. It never leaves the run's path and
never goes through a closed obstacle.

## What the demos tell us (evidence)

Checked on the WR demos of Lasers (`mp_coop_laser_2`, board demos 67590 blue and 67591 orange)
and Laser Crusher (`mp_coop_laser_crusher`, 156180 blue and 156179 orange). Each demo's entity
updates were read with the client's own `demos::DemoEntities` (every entity followed, every
changed prop listed; throwaway analysis, not kept). The live side is from the `entity_input`
events of hidden game runs of `tests/game/test_drive_coop.cfg` and
`tests/game/test_drive_laser_crusher.cfg` (#954).

**In the demo**, beside the recording player's own inputs and positions:

| Signal | Where | Seen |
|---|---|---|
| Entity names | `m_iName` of every entity with a targetname | the map's I/O names: `airlock_1-door1-airlock_upper_panel_1`, `@exit_door`, `crusher_1_fizzler`, `button_arms-button`, `move_stairs1` |
| Doors and airlocks opening | an animated door's `m_nSequence` or `m_flPlaybackRate` | Lasers: airlock door 1 opens at server tick 696 (blue's demo) and 698 (orange's), closes at 913 and 914; door 2 opens at 961 and 962; the exit door at 1347 and 1349 |
| The exit door | `@exit_door` `m_flPlaybackRate` 0 to 1 | Laser Crusher: 885 in both demos, 501 ticks into the run (8.35 s, the board's "End Trigger Blue"); its two halves are two entities |
| Fizzlers | `CTriggerPortalCleanser` `m_bDisabled`, `m_bVisible` | no named fizzler changes in either run. Laser Crusher's fizzlers that enter view at 640 are unnamed; `crusher_1_fizzler` is only their class baseline's name (see the first limit below) |
| Portals | `CProp_Portal` `m_bActivated`, its position, `m_hFiredByPlayer` (whose) | Lasers' orange demo: blue places portals at 554 and 605, orange at 521 and 671; all four go at 1010 to 1028 (a fizzler) |
| Lasers | `CPortalLaser` `m_vEndPoint`, `m_bShouldSpark` | Lasers: the turret lasers' `m_bShouldSpark` changes at 638 and 1112 |
| Moving parts | `CFuncMoveLinear` `m_movementType`, `CBaseDoor` | Lasers' `move_stairs1` at 1292; Laser Crusher's `crasher1` and `crasher2` |
| Buttons | `CPropFloorButton` / the button model's `m_nSequence` | Lasers' `button_arms-button`, `button_1` at 920 |
| The other robot | its `CPortal_Player`: `m_vecOrigin`, eye angles, flags | in every demo: 294 to 1752 updates of each robot's position |
| Cubes | `CPropWeightedCube`, and who carried them (#914) | both maps |

Limits found:
- **Only what the recording player's client had.** An entity outside its view (its PVS) isn't
  updated. When it comes back into view, it is handed its class's baseline first, and those
  values are stale for an entity seen before: Lasers' exit door "toggles" at 710, 713 and 806
  only because of that. The gate reader (#962) passes them over, and a real change is a value
  that differs from the last one. Both demos then agree on every gate. The reference list is in
  [re/coop.md](re/coop.md) ("The gates in the world records").
- **The guest's demo has a packet every 3 or 4 ticks**, so its change ticks are 3 ticks coarse.
  Both halves agree within 1 to 2 ticks on every change above.
- **Logic entities aren't in the demo.** `logic_relay`, `trigger_once`, proxies and counters
  aren't networked. Only what they move is (a door's animation, a fizzler). Map I/O can't be read
  from a demo, and the map's own entity lump isn't read by the client.
- **The guest's demo can lack the run's timer** (#954). The run's clock comes from the host's
  demo then.

**Live**, in our game, the engine bridge already sends `entity_input` for every input an entity
receives on the server (`core/events.h`), with its targetname. Seen in the two runs:
`airlock_1-door1-airlock_player_block Disable` and `Enable`, `airlock_1-door1-proxy
OnProxyRelay1`, `lgrid_laser_counter Add` and `Subtract`, `@exit_door Open`,
`team_door-team_proxy OnProxyRelay1` to `4`, `team_door-exit_door-trigger_invisible_cleanser
Disable`, `wall_panel_extend_relay Trigger`. `portal_placed` gives the player's portals. The
names are the same as in the demo, so a door in the run and the same door in our game can be
matched by name.

## Design

### Gates

A **gate** is something in the run that the partner's run went through only once it was open:
- a door, airlock door or exit door: open;
- a fizzler or a laser field: off;
- the other robot's portal: placed near where the run's was (it is the partner's way through);
- a moving part (stairs, a platform, the crushers): moved.

Each gate has a name (the entity's targetname, or the other robot's portal colour), the run tick
it opened at (`open_tick`, from the demos), where it is (the entity's origin), and who opened it.
A gate the partner opened itself (its own portal, a button only it stood on) isn't a dependency:
it opens again when the partner replays the same inputs.

The gates come from both demos of the run when the partner's demo is read (on the loader thread,
never per frame). A change counts when the value differs from the last one for that entity. When
both demos have it, the earlier tick counts. A list of gates per map, kept with the trigger sets,
can add or correct what the demos don't show.

### When it waits

For each gate, the **hold tick** is the last run tick before the partner's recorded path first
comes within a gate's reach (`gate_reach`, 128 units from the gate's middle) after `open_tick`.
It is never earlier than 2 ticks after `open_tick` (`hold_after_open`). What the partner did up
to the opening may be what opened the gate (its own way up to the exit door): it does that
again, so the gate opens in our game too and it never waits for itself. The partner walks its
run up to there, as recorded, then waits if the gate isn't open in our game. If the run's
partner was far from the gate when it opened, it doesn't wait at all before getting there. A
gate whose place isn't known, or that the path never came near, gets no hold (as built in
#963).

Live, a gate is open when its entity received its opening input (`entity_input` by name: `Open`,
`Disable` for a player block or fizzler, the proxy relays, `SetAnimation open` for a prop exit
door; names and inputs in any case, #1000), or, for a portal, when the player placed one within
reach of the run's.

### How it waits

The partner's clock gets a **shift**: `run_tick = run_start + (server_tick - start_tick) - shift`.
While held, the run tick stays at the hold tick. The shift grows by one each server tick, and the
partner is given an idle command: no movement, its view at the run's view at the hold tick, with
a slow drift toward the player when they come near, so it doesn't stand frozen. When the gate
opens, the run goes on from the hold tick, and every later tick is shifted by the time waited.
That is one shift per segment between gates, not a new global clock.

While held:
- No pull-backs or hard syncs past the gate. Steering keeps it at the hold point.
- Its pings and taunts (#856) after the hold tick wait too.
- What it drops (#914) waits too: drops use the shifted run tick.

### The player faster than the run

The partner never runs faster than its run: the run is already the fastest the runner played it.
A player who gets to a gate before the partner waits there, as for a real partner. The partner's
run time is then the run's, plus what it waited. Optionally (built in #967): a setting "Skip ahead to
me". When the player waits at a gate the partner hasn't reached, the partner is moved to its hold
point there (along the run's path, never through a closed gate), with a notice. It is off by
default.

### Timing and Run mode

The challenge mode timer stays the game's: nothing here touches it. The recorded partner is
`practice_only` already. The shift only changes which of the run's ticks the partner plays, not
the run's time. The partner's line at the end reports the time waited, so a practice time is
read with it. The splits compare as today.

### Failure cases

| Case | What happens |
|---|---|
| A gate that never opens (the player took another route, or the map's state differs) | the partner waits. After 10 s a cue says what it waits for ("Waiting for airlock door 1"). After 60 s past the run's own wait there (`hold_give_up`, #1000) it gives up, says so in the log and goes on with its run |
| A gate seen in neither demo (a logic-only dependency) | no hold. Today's behaviour, pull-backs included. The per-map list can add it |
| A resend taken for a change | an open gate is checked against the live state too. A gate already open in our game doesn't hold |
| The partner off its path while held (pushed by the player or a cube) | steered back to the hold point within reach. Beyond it, moved back to the hold point, not past the gate |
| Physics diverging after a gate (a cube elsewhere) | as today: steering and pull-backs. The shift doesn't change that |
| The gate closes again (Lasers' airlock door 1 closes at 913) | only its first opening after the hold tick counts. A later closing is a separate gate when the run went through it again |
| A savestate or restart | the shift goes with the run's tick: a restart starts at zero; a savestate keeps the shift of its tick |
| Two gates at once | the partner waits for both: the hold tick is the earlier one, and it resumes when both are open |

## Steps

Each step is one issue, small, and testable on its own. The first one shows the waiting with one
gate that every coop map has.

1. **Gates from the demos (headless) (#962).** `demos/`: read the named entities' state changes from a
   coop demo (doors' sequence and playback rate, fizzlers, portals and who fired them, moving
   parts), drop resends, and merge both demos of a run into a list of gates with `open_tick` and
   position. A test-mode command prints a map's gates. Unit tests on small built demos. The
   Lasers and Laser Crusher gates go into the doc as the reference.
   Scope: `src/features/demos/`, `src/features/recorded_partner/` (reading only), `tests/`.
2. **Wait at the exit door (#963).** The partner holds at the exit door (`@exit_door`; live, its `Open`
   input) until it opens in our game, with the shift. As built, see
   [recorded_partner.md](recorded_partner.md#waiting-at-the-exit-door-963). Laser Crusher's partner
   then waits for a slow player instead of walking through the closed door at 8.35 s.
   Scope: `src/features/recorded_partner/`, `tests/`, `tests/game/`. Verification: a game test
   where the driven blue stops before its end trigger; the partner must wait at the door, then
   finish once blue is driven on.
3. **Doors, airlocks and fizzlers (#964).** Every door and fizzler gate, with the hold tick from the
   partner's path, and the idle look. Lasers' airlock (doors 1 and 2) is the test. As built, see
   [recorded_partner.md](recorded_partner.md#waiting-at-doors-airlocks-fizzlers-and-movers-964).
   It covers movers too. Each kind has its own opening inputs. The wait after an opening is capped
   at 40 ticks, and the hold moves to the last moment on the ground where the run was in the air.
   On Lasers with blue held 5 s, orange waits 231 ticks at door 1 and 25 at door 2 with no
   pull-back there.
4. **The other robot's portals (#965).** Gates for the player's portals the run used, matched by
   `portal_placed` within reach of the run's. In Lasers, blue placed portals at 554 and 605 that
   orange's run may depend on; the step checks which ones it went through. As built, see
   [recorded_partner.md](recorded_partner.md#waiting-for-the-players-portals-and-pickups-965). The
   partner waits before a portal crossing for both of the player's portals. Before its own portal
   shots it also waits for the player's portals and named pickups of the 90 ticks before. On Lasers
   that holds orange's stairs portal until blue has taken turret 2. Pull-back notices show only
   for a move of 256 units or more.
5. **Cues and settings (#966).** The waiting cue, the Practice screen's "Wait for me" row (on by
   default), the time waited in the partner's end line, and the per-map gate list for what the
   demos can't show. As built, see
   [recorded_partner.md](recorded_partner.md#what-the-player-sees-and-sets-966). The cue comes after
   10 s of one wait, once. The row is on the Practice screen and in Settings. The lists ship as
   `triggers/base/<map>.gates.json` with labels, skips and added gates. The run-finished panel
   shows the time waited (#974).
6. **Optional: skip ahead to me (#967).** Off by default. Done: see
   [recorded_partner.md](recorded_partner.md#skipping-ahead-to-the-player-967).

Steps 1 to 3 need no new engine hooks: `entity_input`, `portal_placed` and the replay's sources
cover them. Step 3 needed no getter for an entity's live state either. A gate's opening input is
kept from the level start on, so a door already open in our game when the partner gets there
doesn't hold it. A gate opened before the level start, or before the run started in the demo,
isn't waited for at all.

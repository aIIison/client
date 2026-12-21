# Coop meeting points

Where the game waits for both robots, read from each coop map's entity lump (#1417, RP1 of
[recorded-partner-plan.md](../recorded-partner-plan.md), "Meeting points"). Format:
[README](README.md). Nothing is hooked and no signature or offset is added: the client reads
the maps' BSP files the way #1146 does ([demo_entity_rules.md](demo_entity_rules.md), "The
map's entities"), and the game folder is only read. The output is
`src/features/meetings/base/<map>.meetings.json`, made by `scripts/meetings_base.ps1`
(`tools/meetings_import`); only those derived files are committed.

## The both-robots logic

**The class is `logic_coop_manager`, fed by `trigger_playerteam`.** This confirms the plan's
claim from memory with one correction: there is no single "both-teams trigger". A
`trigger_playerteam` (`target_team 0`) fires `OnStartTouchBluePlayer` and
`OnStartTouchOrangePlayer` (and the matching `OnEndTouch…`); through the instance's relays and
`func_instance_io_proxy` outputs these set the manager's two states
(`SetStateATrue` for P-body, orange; `SetStateBTrue` for ATLAS, blue, in every airlock instance),
and the manager fires `OnChangeToAllTrue` once both are true. The 54 coop maps have 261 such
managers. The ones that are meeting points:

| Logic (name ends with) | Fed by | Kind | Met input (example) |
|---|---|---|---|
| `coopman_airlock_success` (airlock instances `airlock_N-`, `entry_airlock-`) | one `trigger_team_airlock`, both robots | airlock | `airlock_1-airlock_barrier_2_kill_listeners Trigger` |
| `coopman_airlock_success` (team door instance `team_door-`) | one `team_trigger_door` through `team_door-team_proxy OnProxyRelay1`…`4` | airlock (team door) | `team_door-exit_door-proxy OnProxyRelay1` |
| `coopman_exit_level` | each robot's own lift: `orange-trigger_exit_lift` / `blue-trigger_exit_lift` set a per-lift `branch_door` manager (`OnChangeToAnyTrue`), whose relay sets the exit manager through the lift's proxy (`OnProxyRelay9`, `10`) | exit, one box per robot | `blue-proxy OnProxyRelay2` |
| `coop_man_start_transition` (course 5) | `blue_trigger_close` / `orange_trigger_close` | exit, one box per robot | `timer_try_exit Enable` |
| a manager fed by two levers, buttons or floor buttons | `func_door_rotating` (`OnOpen`/`OnClose`, or `OnFullyOpen`/`OnFullyClosed`), `prop_button` (`OnPressed`/`OnButtonReset`), `prop_floor_button` (`OnPressed`/`OnUnPressed`) | both-press | e.g. `disc_door-proxy OnProxyRelay2` |

One both-press isn't a manager: **Fling Crushers' first door** is a `math_counter`
(`counter_startdoor`, max 2). Each floor button sends `Add 1` at once and `Subtract 1` 2 s
later, so the counter reaches 2 (`OnHitMax`, `transition_exit_doorway_1 Open`) only when the
second press comes within **2 s** of the first. This confirms #1000's window.

**Both-press windows** are how long one half stays set, so the other must come within it:
- a lever: `distance / speed` (the swing open) plus `wait`, plus the release relay's own delay
  (Behind the Scenes: 161 / 300 + 0.25 + 0.1 = 0.89 s; Vault Entrance's slower levers 1.54 s);
- a timed button: its `Delay` (Vertical Flings' race buttons 4.5 s);
- a floor button released on `OnUnPressed`: held, written as window 0 (both stand on theirs at
  once: Flings' box dropper).

**The CM end is a meeting point the entity lump doesn't hold.** In challenge mode a run ends
when both robots have touched the flags (`challenge_mode_end_node`, which finishes only once
both teams are set; [coop.md](coop.md), "The coop CM flags"). The node isn't in the entity
lump, so the files don't list it; a CM track's last meeting is the CM end (`cm_flags`), and
RP5 places a track that ends there.

**Course ends are scripted.** Behind the Scenes, Industrial Fan, Bridge Testing, Turret
Warehouse and Crazier Box have no exit manager: in the full game their level ends with a GLaDOS
scene, whose scene table (`scripts/vscripts/choreo/glados_coop_scenetable_include.nut`, read
in the game folder) fires `@relay_explode_bots_transition`. Vault Entrance ends when both robots
taunt at the vault's camera (`vault-coopman_taunt`, fed by `npc_security_camera` `OnTaunted…`),
then `vault-movie_outro PlayMovieForAllPlayers` (the AMC end). Their CM runs end at the flags.

## How the reader works

`src/features/meetings/meetings_map.cpp`, on `demos::read_map_io`'s entities (now with every
other keyvalue in `m_values`, for a lever's `speed` or a button's `Delay`):

1. For each `logic_coop_manager` with an `OnChangeToAllTrue` output, the sources of
   `SetStateATrue` and `SetStateBTrue` are followed back through `logic_relay` (`Trigger` →
   `OnTrigger`), `func_instance_io_proxy` (`OnProxyRelayN` → `OnProxyRelayN`) and
   `logic_coop_manager` (`SetState…True` → `OnChangeToAnyTrue`), up to 8 steps, adding the
   outputs' delays.
2. Both halves from trigger boxes (each the trigger's model turned by its `angles`,
   [demo_entity_rules.md](demo_entity_rules.md#the-maps-entities-bsp)): a meeting at those boxes (one per robot when each robot has
   its own); its kind by the manager's name (above). Both halves from presses: a both-press
   with the presses' positions and the window. Anything else is **unclassified**.
3. A manager nothing in the map's outputs sets (the spawn room's return-to-hub board,
   `coopmanage_return_hub`, set by its panel) is listed as not a meeting.
4. A `math_counter` with max 2 or more that only presses `Add` to, each taking it back after a
   delay, is a both-press with that delay as window.
5. A `logic_branch_listener` with an `OnAllTrue` output whose every `logic_branch` (the `BranchNN` keys) a
   button sets to 1 (`SetValue`) is a both-press with every such button in `presses`; a nameless one
   is named by its first `OnAllTrue` target. A window is written only when the buttons are held
   (`OnUnPressed`, 0): buttons that reset themselves (`OnButtonReset`) leave it out, the map's own
   timers decide. Its met output prefers a relay or proxy target (Buttons: `cube_dropper-proxy`
   `OnProxyRelay1`). Any other listener (a dropper's, a laser's) isn't one.
6. **Met** is the logic's output that tells it fired: the earliest one to an entity the map has,
   other than the logic itself and preferably not a `Kill`. Live, the client hears it as the
   target's `entity_input` event (host or splitscreen only; a guest has no server events,
   [coop.md](coop.md)).
7. **The start** is the spawn room: the box of the trigger that sets
   `coop_man_spawn_area` (the board the robots land by), else a box around the enabled
   `info_coop_spawn` points (Behind the Scenes, Turret Warehouse).

**Hand entries** live in the same file with `"hand": true`. A hand meeting naming a logic takes
its box, presses, window and met input from the map and keeps its own name, kind and note; one
the map doesn't give stays as written; a hand verdict in `not_meetings` takes a logic out. The
script keeps them when it regenerates a file. A file with anything `unclassified` fails the
shipped-file test for the coop chambers.

## Every coop challenge mode chamber

From the shipped files. Meetings counts the start too. Airlocks are named by their instance
(`team_door` is the team door before the exit), in the map's order, not the route's.

| Course | Chamber | Meetings | Airlocks and team doors | Exit | Both-presses (window) | Hand |
|---|---|---|---|---|---|---|
| 1 | Doors (`mp_coop_doors`) | 3 | team_door | exit | - | 0 |
| 1 | Buttons (`mp_coop_race_2`) | 3 | entry_airlock | exit | - | 0 |
| 1 | Lasers (`mp_coop_laser_2`) | 4 | team_door, airlock_1 | exit | - | 0 |
| 1 | Rat Maze (`mp_coop_rat_maze`) | 2 | - | exit | - | 1 |
| 1 | Laser Crusher (`mp_coop_laser_crusher`) | 3 | team_door | exit | - | 0 |
| 1 | Behind the Scenes (`mp_coop_teambts`) | 2 | - | none | coopman_turret_door1 (0.89 s) | 0 |
| 2 | Flings (`mp_coop_fling_3`) | 4 | airlock_2 | exit | coop_man_buttons (held) | 0 |
| 2 | Infinifling (`mp_coop_infinifling_train`) | 3 | team_door | exit | - | 1 |
| 2 | Team Retrieval (`mp_coop_come_along`) | 2 | - | exit | - | 0 |
| 2 | Vertical Flings (`mp_coop_fling_1`) | 3 | - | exit | coopman_buttons_1 (4.5 s) | 0 |
| 2 | Catapults (`mp_coop_catapult_1`) | 5 | team_door, airlock_2, airlock_1 | exit | - | 0 |
| 2 | Multifling (`mp_coop_multifling_1`) | 3 | airlock_1 | exit | - | 0 |
| 2 | Fling Crushers (`mp_coop_fling_crushers`) | 4 | team_door | exit | counter_startdoor (2 s) | 0 |
| 2 | Industrial Fan (`mp_coop_fan`) | 2 | - | none | @door_manager (0.79 s) | 0 |
| 3 | Cooperative Bridges (`mp_coop_wall_intro`) | 3 | airlock_1 | exit | - | 0 |
| 3 | Bridge Swap (`mp_coop_wall_2`) | 3 | team_door | exit | - | 0 |
| 3 | Fling Block (`mp_coop_catapult_wall_intro`) | 4 | airlock_1, team_door | exit | - | 0 |
| 3 | Catapult Block (`mp_coop_wall_block`) | 4 | team_door, coopman_airlock_success | exit | - | 0 |
| 3 | Bridge Fling (`mp_coop_catapult_2`) | 4 | team_door, airlock_1 | exit | - | 0 |
| 3 | Turret Walls (`mp_coop_turret_walls`) | 3 | last_airlock | exit | - | 1 |
| 3 | Turret Assassin (`mp_coop_turret_ball`) | 4 | team_door, airlock | exit | - | 3 |
| 3 | Bridge Testing (`mp_coop_wall_5`) | 2 | - | none | coopman_turret_door1 (0.79 s) | 1 |
| 4 | Cooperative Funnels (`mp_coop_tbeam_redirect`) | 3 | team_door | exit | - | 0 |
| 4 | Funnel Drill (`mp_coop_tbeam_drill`) | 3 | team_door | exit | - | 0 |
| 4 | Funnel Catch (`mp_coop_tbeam_catch_grind_1`) | 3 | team_door | exit | - | 0 |
| 4 | Funnel Laser (`mp_coop_tbeam_laser_1`) | 3 | team_door | exit | - | 1 |
| 4 | Cooperative Polarity (`mp_coop_tbeam_polarity`) | 3 | team_door | exit | - | 0 |
| 4 | Funnel Hop (`mp_coop_tbeam_polarity2`) | 3 | team_door | exit | - | 0 |
| 4 | Advanced Polarity (`mp_coop_tbeam_polarity3`) | 3 | team_door | exit | - | 0 |
| 4 | Funnel Maze (`mp_coop_tbeam_maze`) | 3 | team_door | exit | - | 1 |
| 4 | Turret Warehouse (`mp_coop_tbeam_end`) | 3 | airlock_2, airlock_0 | none | - | 0 |
| 5 | Repulsion Jumps (`mp_coop_paint_come_along`) | 3 | team_door | exit | - | 0 |
| 5 | Double Bounce (`mp_coop_paint_redirect`) | 3 | team_door | exit | - | 0 |
| 5 | Bridge Repulsion (`mp_coop_paint_bridge`) | 4 | team_door, airlock_1 | exit | - | 0 |
| 5 | Wall Repulsion (`mp_coop_paint_walljumps`) | 4 | team_door, airlock_1 | exit | - | 0 |
| 5 | Propulsion Crushers (`mp_coop_paint_speed_fling`) | 3 | airlock1 | exit | - | 0 |
| 5 | Turret Ninja (`mp_coop_paint_red_racer`) | 3 | team_door | exit | - | 0 |
| 5 | Propulsion Retrieval (`mp_coop_paint_speed_catch`) | 2 | - | exit | - | 0 |
| 5 | Vault Entrance (`mp_coop_paint_longjump_intro`) | 5 | vault, airlock_1 | vault taunt | coopman_turret_door1 (1.54 s) | 1 |
| 6 | Separation (`mp_coop_separation_1`) | 4 | coopman_airlock_success, team_door | exit | - | 0 |
| 6 | Triple Axis (`mp_coop_tripleaxis`) | 3 | team_door | exit | - | 0 |
| 6 | Catapult Catch (`mp_coop_catapult_catch`) | 2 | - | exit | - | 0 |
| 6 | Bridge Gels (`mp_coop_2paints_1bridge`) | 4 | chamber_exit_door, entry_airlock | exit | - | 0 |
| 6 | Maintenance (`mp_coop_paint_conversion`) | 4 | portal_bts_team_door | exit | coopman_turret_door1 (0.79 s) | 0 |
| 6 | Bridge Catch (`mp_coop_bridge_catch`) | 3 | team_door | exit | - | 0 |
| 6 | Double Lift (`mp_coop_laser_tbeam`) | 3 | team_door | exit | - | 0 |
| 6 | Gel Maze (`mp_coop_paint_rat_maze`) | 2 | - | exit | - | 0 |
| 6 | Crazier Box (`mp_coop_paint_crazy_box`) | 3 | coopman_airlock_success, team_door | none | - | 0 |

**Totals (48 chambers):** 48 starts, 53 airlocks and team doors, 43 exits (35 lift exits, 7
course 5 exits, Vault Entrance's taunt), 8 both-presses. No chamber is left unclassified.

**Hand entries (8 chambers, none needed a box by hand):**
- Vault Entrance: `vault-coopman_taunt` is the exit (`vault taunt`): both robots taunt at the
  camera; no box, the camera sees them.
- Verdicts, not meetings (nothing waits for them): Rat Maze `coop_man_give_taunt` (grants a
  taunt), Funnel Laser `coopman_exit` (grants a taunt), Bridge Testing `coopman_HUG` (the hug
  taunt), Turret Walls `coop_man_disable_turrets` (removes turrets once both are in),
  Turret Assassin `coop_man_collision` (two managers, meant to let the robots pass through each
  other; the entity they turn off isn't in the map, so nothing changes, docs/re/traces.md) and
  `coop_man_collision_light`, Funnel Maze `man_kill_player_trigger_enable` (arms a kill
  trigger), Infinifling `manager_opendoor` (enables `trigger_pax_opendoor`, which the map
  doesn't have).

## How many chambers are tightly coupled

The plan's estimate from memory was "about half the maps have at least one tightly coupled
moment". The map logic **forces** coupling in **8 of 48** chambers, the both-presses above
(7 of the 39 AMC course levels: Behind the Scenes, Flings, Vertical Flings, Fling Crushers,
Industrial Fan, Bridge Testing, Vault Entrance; Maintenance is in Art Therapy). Every chamber
also has at least one meeting point (its start and its exit or CM flags). The rest of what
runners call coupled (portals placed for the other robot, a button held while the other goes
through, hand-offs, Faith Plate Abuse) is in the route, not the logic: the map lets one robot do
it either way. The plan's "about half" can't be confirmed from the maps; it is a property of the
recorded runs, which RP4 and RP5 read per track (the plan's D1, D2, D4).

## Full run (AMC) maps: what's left

`mp_coop_start` (Calibration) and `mp_coop_lobby_3` (the hub) aren't shipped yet. The reader
handles them without changes but leaves logic for hand entries:
- `mp_coop_start`: a team door and the exit are read; six managers (`coop_man_close_portal_door`,
  `coop_man_open_gun_door` fed by the portal guns' `OnPlayerPickup`, `coop_man_close_box_door`,
  `coop_man_close_box2_door`, `coop_man_close_button_door`, `coop_man_close_gun_door`) close the
  course's doors behind both robots and need a kind by hand.
- `mp_coop_lobby_3`: the course entrances are `trackN-coopman_exit_level` (read as exits; they
  are hub doors, `track5` is set by a script), and `coop_man_set_course`, `coop_man_enter_hub`,
  `coop_man_elevator_start`, `coop_man_quick_open`, `coopman_screen` and `track5-man_fall` need
  a kind by hand. Each hub visit is its own track (plan, "The hub"), so the hub's file is shared
  by the five visits.
- The 39 course levels' entries are the table above.

## Verification

- `tests/test_meetings.cpp`: an entity-lump fixture (airlock through relays and a proxy, a
  per-robot exit, a lever both-press, a counter both-press, unclassified and script-set logic,
  hand entries, the file round trip); every shipped file reads and every coop chamber has a
  start and nothing unclassified; with `P2SR_TEST_GAME` set to the game's folder, the installed
  maps are read at test time (never copied) and each shipped file must be exactly what the
  reader makes of its map, Lasers lists `airlock_1` and the exit, and Fling Crushers lists
  `counter_startdoor` as a both-press with a 2 s window. Run on Windows, 2026-12-19: 48 chambers
  read, all pass.
- A hidden game run (`scripts/game_test.ps1`, splitscreen coop on Lasers, Windows): with both
  robots put in airlock 1's box (`setpos`, `cmd2 setpos`), `airlock_1-coopman_airlock_success`
  got `SetStateBTrue` at tick 416 and `SetStateATrue` at 417, and the file's met input
  `airlock_1-airlock_barrier_2_kill_listeners Trigger` arrived at tick 417.

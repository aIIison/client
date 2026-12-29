# Coop presses that need every robot's

Buttons and levers whose logic goes on only once all of them are down, read from each coop map's
entity lump (#1417, #1553), and [button sticks](#button-sticks). Format: [README](README.md). Nothing is hooked and no
signature or offset is added: `demos::press_groups` (`src/features/demo_files/map_presses.cpp`) works on
`demos::read_map_io`'s entities ([demo_entity_rules.md](demo_entity_rules.md), "The map's
entities") when a recorded partner's track is loaded, and the game folder is only read.

## The logic

- **`logic_coop_manager`:** presses set both of its states (`SetStateATrue`, `SetStateBTrue`) and
  take them back (`SetStateAFalse`, `SetStateBFalse`); it fires `OnChangeToAllTrue`. A manager
  with a trigger behind a half isn't a press group (an airlock, an exit).
- **`logic_branch_listener`:** each of its `logic_branch`es (the `BranchNN` keys) is set to 1 and
  back to 0 (`SetValue`) by presses; it fires `OnAllTrue`. Buttons' is nameless. Any other
  listener (a dropper's, a laser's) has a branch no press sets.
- **`math_counter`** with `max` 2 or more: only presses `Add` to it, each taking it back with
  `Subtract`; it fires `OnHitMax`.

The sources of an input are followed back through `logic_relay` (`Trigger` → `OnTrigger`),
`func_instance_io_proxy` (`OnProxyRelayN` → `OnProxyRelayN`) and `logic_coop_manager`
(`SetState…True` → `OnChangeToAnyTrue`), up to 8 steps, adding the outputs' delays.

**How long a press counts** is the time the others have:
- a lever (`func_door_rotating`): `distance / speed` (the swing open) plus `wait`, plus the
  release's own delay (Behind the Scenes: 161 / 300 + 0.25 + 0.1 = 0.89 s);
- a timed button (`OnButtonReset`): its `Delay`;
- a floor button released on `OnUnPressed`: 0, as long as the robot stands on it;
- a press that takes itself back (`Subtract` in the same output): that output's delay. Fling
  Crushers' two buttons each send `Add 1` at once and `Subtract 1` 2 s later (#1000's window).

A press nothing takes back makes no group.

## Every group of the 48 challenge mode chambers

`tests/test_map_presses.cpp` checks this list against the installed maps (`P2SR_TEST_GAME`).

| Chamber | Logic | Presses | Each counts |
|---|---|---|---|
| Buttons (`mp_coop_race_2`) | a nameless listener | 4 buttons, all `race_buttons` | 8 s |
| Behind the Scenes (`mp_coop_teambts`) | `coopman_turret_door1` | 2 levers | 0.89 s |
| Flings (`mp_coop_fling_3`) | `coop_man_buttons` | 2 floor buttons | held |
| Vertical Flings (`mp_coop_fling_1`) | `coopman_buttons_1` | 2 buttons | 4.5 s |
| Fling Crushers (`mp_coop_fling_crushers`) | `counter_startdoor` | 2 floor buttons | 2 s |
| Industrial Fan (`mp_coop_fan`) | `@door_manager` | 2 levers | 0.79 s |
| Bridge Testing (`mp_coop_wall_5`) | `coopman_turret_door1` | 2 levers | 0.79 s |
| Propulsion Crushers (`mp_coop_paint_speed_fling`) | `box_dropper_counter` | 2 floor buttons | held |
| Vault Entrance (`mp_coop_paint_longjump_intro`) | `coopman_turret_door1` | 2 levers | 1.54 s |
| Separation (`mp_coop_separation_1`) | `split_counter` | 2 floor buttons | held |
| Maintenance (`mp_coop_paint_conversion`) | `coopman_turret_door1` | 2 levers | 0.79 s |

## What else waits for both robots

The maps' airlocks, team doors and exits run on the same logic, but nothing in the client reads
them: a shut door says it by itself.
- **There is no "both teams" trigger.** A `trigger_playerteam` (`target_team 0`) fires
  `OnStartTouchBluePlayer` and `OnStartTouchOrangePlayer`; through the instance's relays and
  `func_instance_io_proxy` outputs these set the two states of a `logic_coop_manager`
  (`SetStateATrue` for P-body, orange; `SetStateBTrue` for ATLAS, blue, in every airlock
  instance), and it fires `OnChangeToAllTrue` once both are true. The 54 coop maps have 261 such
  managers.
- **Exits:** each robot has a lift of its own whose trigger sets the exit's manager.
- **Course ends are scripted.** Behind the Scenes, Industrial Fan, Bridge Testing, Turret
  Warehouse and Crazier Box have no exit manager: in the full game their level ends with a GLaDOS
  scene, whose scene table (`scripts/vscripts/choreo/glados_coop_scenetable_include.nut`) fires
  `@relay_explode_bots_transition`. Vault Entrance ends when both robots taunt at the vault's
  camera (`vault-coopman_taunt`, fed by `npc_security_camera` `OnTaunted…`), then
  `vault-movie_outro PlayMovieForAllPlayers` (the AMC end).
- **A challenge mode run** ends at the flags, which aren't in the entity lump
  ([coop.md](coop.md), "The coop CM flags").

## Button sticks

A stick is a hop on a floor button so short that its press and its release reach the map in the same tick, and what the
release would undo stays done (#2167).

**In the map** (Team Retrieval, `mp_coop_come_along`): `button1-button` triggers `relay_bridge_floor_open` when it is
pressed and `relay_bridge_floor_close` when it is let go of. Each relay moves the bridge's pieces and sends the other one
`CancelPending`. The event queue works in the order things were put into it, so with both in one tick the opening relay's
`CancelPending` comes before anything the closing one asked for, takes all of that back, and the bridge stays open. A tick
apart, the closing relay has already closed the first pieces.

**Online and in split screen:** online, two of orange's commands can run in one server tick, one on the button and one off
it. In split screen each robot has one command a tick, so the shortest hop is a press in one tick and a release in the
next. `practice::ButtonStick` (`src/features/practice/button_stick.cpp`) sees such a hop after the release and sends the
button both again, in one tick.
- **Known limit:** the button's outputs run twice for one hop. A map that counts a button's presses would count two.

**The button** (`server.dll`, SHA-256 `012cfbc8…`; the client finds all of it by name, so no offset is written down):
- **`prop_floor_button`** and `prop_under_floor_button` take a robot; the ones for a cube or a ball don't.
- **Inputs** `PressIn` (`0x103de810`) and `PressOut` (`0x103de830`) call the button's own press (`0x103df480`) and release
  (`0x103df510`): the animation, the skin and `OnPressed` or `OnUnPressed`. Neither asks who is on it.
- **Who is on it:** `m_hButtonTrigger` is its `trigger_portal_button`, which presses the button when the first entity
  comes in and lets go of it when the last one leaves. `m_hTouchingEntities` of that trigger has the handle of each.
- **When:** `EngineBridge::on_game_frame` runs after a tick's moves and event queue, so what a stick sends waits for the
  next tick's queue, both halves in order.
- **How found:** the data map of `CPropFloorButton` (`0x103df860`) and the functions its inputs point to.
- **Linux:** the same names; seen on Windows only.
- **Confidence:** observed. **Status:** VERIFIED on Windows (`tests/game/button_stick.cfg`).

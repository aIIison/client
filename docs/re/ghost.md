# The ghost

How the ghost gets its player model (#665), and what coop demos say about a run (#664).

## The player model
The ghost is one of the game's **temporary models** (`ITempEnts`, `C_LocalTempEntity`): what the
client uses for shell casings and gibs. It exists only in the client's own list. It has no entity
index, is in no snapshot, and the server and a partner never hear of it. `src/engine/player_model.cpp`
makes one, then moves it every frame, so drawing it allocates nothing. The game draws it like any
other model: lit, behind walls, and see-through in the right order.

Found with IDA and REA in these binaries:

| OS | File | SHA-256 |
|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c3a12eeb9bfa6b6befe6340da20820287c9ac06189755515555fa8143` |

### `temp_models`, `temp_models_spawn_slot`
- **Function:** the client effect that throws a crossbow bolt. It names `models/crossbow_bolt.mdl`
  and spawns it through the global pointer to the temporary models. Windows `0x103f4f00`, Linux
  `0xa34ee0`. The signature ends at the load of that pointer: `mov ecx, [imm32]` on Windows
  (+6), `mov eax, [imm32]` on Linux (+9).
- **SpawnTempModel** `( model, origin, angles, velocity, life, flags )` returns the entity. It is
  slot 11 on Windows (`0x10404a80`) and slot 12 on Linux (`0xa52360`), where GCC's destructor pair
  adds one.
- **Flag `0x400000`** keeps the model until its time of death is 0: the model's "is active" test
  (Windows `0x103fe690`, slot 225) answers `die != 0` for it. The client sets 0 to take it away.
- **The list:** nodes at +52, the first index at +64 (u16, `0xffff` ends it), each node an entity
  pointer and two u16 links. Windows reads it in the update (`0x10402870`) and in the clear at a
  level change (`0x104021b0`), which deletes every entity. The client looks its own up there before
  touching it.

### `temp_model_die`
The time of death as a float: `0xdd0` on Windows, `0xdb8` on Linux. Both SpawnTempModel functions
write `curtime + life` there last.

### `client_unknown_alpha_property_slot`
`IClientUnknown::GetClientAlphaProperty`, as in the public Alien Swarm SDK: 9 on Windows
(`0x1006d420`, returns +0x48c), 10 on Linux (`0x993680`, returns +0x478). Those are the pointers that
SetRenderMode (Windows `0x100703b0`, Linux `0x99cf10`) calls. The normal render mode ignores alpha, so the model gets mode 2.

### `pose_entity`
- **Function:** the player's ragdoll copy: it takes the player's place and starts the animation
  `ragdoll`. Windows `0x102793c0`, Linux `0xba6a10`. Both are found through that string; on Linux
  it is the end of `prop_ragdoll`.
- Its direct calls, in order, as offsets into the signature:

| Call | Windows | Linux |
|---|---|---|
| SetAbsOrigin | +2, `0x10071ff0` | +4, `0x99a800` |
| SetAbsAngles | +19, `0x100720f0` | +66, `0x99b670` |
| LookupSequence( name ), -1 for none | +45, `0x1005e520` | +94, `0x9800a0` |
| SetSequence | +60, `0x10061530` | +114, `0x97ef10` |
| SetCycle | +76, `0x1005dde0` | +124, `0x97e230` |

SetSequence is sure on both: it prints `%s : %s : SetSequence`.

**Checked:** Windows in hidden game runs on 2026-12-03: Chell in single player (standing, running,
crouching, jumping), Atlas for blue and P-body for orange in splitscreen. Linux was read in the
binary only, not run.

### Models and animations
`GetModel` of `VModelInfoClient004` is the slot before `GetModelIndex` (docs/re/coop.md). The model is
the one the player in control has (`m_nModelIndex`), so a modded player keeps its look. Chell's,
Atlas' and P-body's models include animation models that share names (`portalgun_standing_idle`,
`portalgun_run`, `portalgun_crouch_idle`, `portalgun_crouchWalk`, `portalgun_jump_float`, for Atlas
`portalgun_jumpfloat`) and pose parameters in the same order (4 `move_y`, 5 `move_x`).

A board run's demo holds where the player was, not whether they crouched or jumped, so a ghost from
a demo stands and runs. A ghost of your own attempt has both.

## Coop demos
What a board run's demo says about a coop run, for the ghost of the robot you play (#664). Read
from eight demos of new-board coop runs (Doors, Buttons; both players of each run) on 2026-12-03.
No signatures: this is demo protocol 4, the same on both OSes.

### Whose demo it is
Each player records their own view. The second command info of a packet (for a second splitscreen
view) is all zeros in an online coop demo, so one demo never has the partner's path. The boards keep
both players' demos, and `p1_is_host` says who was Atlas; about half of the older runs leave it null.

The demo itself always says. Its first sign-on packet holds two network messages:

| Bits | What |
|---|---|
| 6, then text | `svc_Print` (16) and the server's text ("Portal 2 Coop, Map: ..."), zero-terminated |
| 6 | `svc_ServerInfo` (8) |
| 162 | protocol 16, server count 32, two flags, 32, 32, class count 16, 32 |
| 8 | the recording player's slot: 0 the host (Atlas, blue), 1 the guest (P-body, orange) |
| 8 | the most players: 2 in coop |
| 32 | the tick interval (1/60 as a float) |

The slot agreed with `p1_is_host` in every demo that had both. `demos::recorded_robot` reads it.

### Where the run starts
A single player demo ends with its run and usually starts with it, within 3 ticks. Some start late,
when the recording began some way into the elevator (#716): of 1137 random demos from the old board,
about 80 start 9 to 203 ticks late. Their first position is where other runs' elevators are that many
ticks in (Laser Catapult: 128 ticks late, height -186; other runs are at -185 and -175 by then). The
ghost waits there until the timer reaches it. Four more demos are over 1200 ticks short: not the
whole run, so they play from their start.

A coop demo starts when its player has loaded in, and
the timer starts later: the Doors WR (374 ticks) has a host demo of 626 ticks and a guest demo of 421.
Both end with the run, within 3 ticks by the server tick in their packets. So the run is the last
`final` ticks of either demo (`demos::keep_run`).

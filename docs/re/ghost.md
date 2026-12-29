# The ghost

How the ghost gets its player model (#665) and its untextured look (#806), and what coop demos say
about a run (#664).

## The player model
The ghost is one of the game's **temporary models** (`ITempEnts`, `C_LocalTempEntity`): what the
client uses for shell casings and gibs. It exists only in the client's own list. It has no entity
index, is in no snapshot, and the server and a partner never hear of it. `src/engine/world/player_model.cpp`
makes one, then moves it every frame, so drawing it allocates nothing. The game draws it like any
other model: lit, behind walls, and see-through in the right order.

Found with IDA and REA in these binaries:

| OS | File | SHA-256 |
|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c3a12eeb9bfa6b6befe6340da20820287c9ac06189755515555fa8143` |

### `tempents` and `CTempEnts::SpawnTempModel`
- **Declared in:** `src/source_sdk/client/temp_models.h`, like what follows.
- **Function:** the client effect that throws a crossbow bolt. It names `models/crossbow_bolt.mdl`
  and spawns it through the global pointer to the temporary models. Windows `0x103f4f00`, Linux
  `0xa34ee0`. The signature ends at the load of that pointer: `mov ecx, [imm32]` on Windows
  (+6), `mov eax, [imm32]` on Linux (+6).
- **SpawnTempModel** `( model, origin, angles, velocity, life, flags )` returns the entity. It is
  slot 11 on Windows (`0x10404a80`) and slot 12 on Linux (`0xa52360`), where GCC's destructor pair
  adds one.
- **Flag `0x400000`** keeps the model until its time of death is 0: the model's "is active" test
  (Windows `0x103fe690`, slot 225) answers `die != 0` for it. The client sets 0 to take it away.
- **The list:** nodes at +52, the first index at +64 (u16, `0xffff` ends it), each node an entity
  pointer and two u16 links. Windows reads it in the update (`0x10402870`) and in the clear at a
  level change (`0x104021b0`), which deletes every entity. The client looks its own up there before
  touching it.

### `C_LocalTempEntity::die`
The time of death as a float: `0xdd0` on Windows, `0xdb8` on Linux. Both SpawnTempModel functions
write `curtime + life` there last.

### `IClientUnknown::GetClientAlphaProperty`
As in the public Alien Swarm SDK: 9 on Windows
(`0x1006d420`, returns +0x48c), 10 on Linux (`0x993680`, returns +0x478). Those are the pointers that
SetRenderMode (Windows `0x100703b0`, Linux `0x99cf10`) calls. The normal render mode ignores alpha, so the model gets mode 2.

It is declared in `C_BaseEntity` (`src/source_sdk/client/entities.h`), as every client entity has it.
`IClientAlphaProperty` itself is in `src/source_sdk/client/alpha_property.h`; its two slots are in
[coop_campaign.md](coop_campaign.md).

### The functions that pose a model
- **Function:** the player's ragdoll copy: it takes the player's place and starts the animation
  `ragdoll`. Windows `0x102793c0`, Linux `0xba6a10`. Both are found through that string; on Linux
  it is the end of `prop_ragdoll`.
- Five of its direct calls, in order, as offsets into the signature. The functions are declared by them, in
  `src/source_sdk/client/entities.h`:

| Call | Windows | Linux |
|---|---|---|
| SetAbsOrigin | +0, `0x10071ff0` | +0, `0x99a800` |
| SetAbsAngles | +17, `0x100720f0` | +62, `0x99b670` |
| LookupSequence( name ), -1 for none | +43, `0x1005e520` | +90, `0x9800a0` |
| SetSequence | +58, `0x10061530` | +110, `0x97ef10` |
| SetCycle | +74, `0x1005dde0` | +120, `0x97e230` |

SetSequence is sure on both: it prints `%s : %s : SetSequence`.

**Checked:** Windows in hidden game runs on 2026-12-03: Chell in single player (standing, running,
crouching, jumping), Atlas for blue and P-body for orange in splitscreen. Linux was read in the
binary only, not run.

### The animations and pose parameters of any model (#2171)
A mod's player model has its own names for its animations, and its pose parameters in another order. What it shares
with Valve's is the **activity** of each animation, as the game picks a player's animations by it.

These addresses are from:

| OS | File | SHA-256 |
|---|---|---|
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` |
| Linux | `portal2/bin/linux32/client.so` | `4fac338d52f587c0582eae527e6f1ecb000dbed19d160e75209b60bf3e603d76` |

**LookupSequence takes an activity's name too.** (`C_BaseAnimating::LookupSequence`, the table above; Windows
`0x1005e360`, Linux `0x9800b0` in these files.) It hands the name to a function (Windows `0x1003fc70`, Linux
`0x77ef30`) that compares it with every animation's name. When none is the same, it looks for an animation whose
activity has that name (Windows `0x1003efd0`, Linux `0x77d6e0`), takes the activity's number from it and picks one of
the activity's animations. Upper and lower case are the same. -1 when there is neither, 0 in a model without animations.

**A model's activities have no numbers at first.** In a model's file each number is -1 (read from Valve's and
Keel's), and LookupSequence answers -1 for an activity while that is so. SelectWeightedSequence fills them in, from the
names, for the whole model. The client calls it once before it looks anything up.

#### `C_BaseAnimating::SelectWeightedSequence`
- **Declared in:** `src/source_sdk/client/entities.h`.
- **Module:** `client.dll` (Windows), `client.so` (Linux).
- **Function:** `( activity )` returns one of the activity's animations, at random by their weights, or -1. Windows
  `0x1005e2b0` (RVA `0x5e2b0`), Linux `0x97fe00`. Both get the entity's model and hand it on with -1 for the current
  animation (Windows `0x1003fb60`, Linux `0x77ecf0`). That one first numbers the model's activities when the model's
  version of them is older than the game's (Windows `0x1003f7e0`, Linux `0x77dda0`).
- **Used by:** `src/engine/world/player_model.cpp: find_sequences` (#2171), for the numbers alone.
- **Signature (Windows):** `[E8 ? ? ? ?] 83 F8 FF 0F 95`, at `0x103dd995`: a function that only answers whether the
  model has activity 0xd3.
- **Signature (Linux):** `[E8 ? ? ? ?] 5A 59 89 43 54 6A`, at `0x79dde8`: the animation state's look for activity 1.
- **What it leads to:** the call at +0 on both.
- **Matches:** one in each file, at every load address (`scripts/check_signatures.py`).
- **How found:** Windows: the text `Client SelectWeightedSequence` is in `0x1003fb60`, and `0x1005e2b0` is the caller
  that takes the model from the entity. Linux: the same text is in `0x77ecf0`, with the same caller.
- **Evidence:** Windows: REA `procedure_pseudo_code` and `batch_decompile` (`ev_5c8f4758e964`, `ev_0e4e1d6e4bf1`,
  `ev_eb978b3452bd`, `ev_70a75fb35954`), in `research/rea/ghost_animations_2171_windows.evidence.json`. Linux: a
  plain disassembly (capstone), not REA, whose Ghidra provider opens no ELF files on Windows.
- **Confidence:** observed on both.
- **Status:** Windows `verified in game` (2026-12-29, below). Linux: read without REA, `verified in game` the same day.
- **Risks:** a game update. Without it the ghost is the plain figure, and `p2sr_status` says why.

#### `C_BaseAnimating::ScriptSetPoseParameter`
- **Declared in:** `src/source_sdk/client/entities.h`.
- **Module:** `client.dll` (Windows), `client.so` (Linux).
- **Function:** `( name, value )`, which the game gives to its scripts as `SetPoseParameter`. It finds the parameter by
  its name, turns the value into 0 to 1 over the parameter's own range, cut off at both ends, and writes it to
  `m_flPoseParameter`. Nothing happens in a model without that name. Windows `0x1005ccc0` (RVA `0x5ccc0`), Linux
  `0x97abe0`.
- **Used by:** `src/engine/world/player_model.cpp: find_pose_parameter` (#2171).
- **Signature (Windows):** `B8 [? ? ? ?] 50 C1 E6 04 03`, at `0x100676dd`.
- **Signature (Linux):** `[? ? ? ?] C7 43 2C 01 00 00 00 FF`, at `0x984919`.
- **What it leads to:** the function's address, at +1 on Windows and +0 on Linux. Both are in the code that lists the
  entity's functions for the scripts.
- **Matches:** one in each file, at every load address (`scripts/check_signatures.py`).
- **How found:** the texts `ScriptSetPoseParameter` and `Set the specified pose parameter to the specified value` are
  written to the same entry of that list as the function's address.
- **Evidence:** Windows: REA `procedure_pseudo_code` (`ev_aa63ff2b581d`, and `ev_1c1e45cda8eb` for the range) and
  `procedure_assembly` (`ev_3152b10e7821`), in the same file as above. Linux: the plain disassembly.
- **Confidence:** observed on both.
- **Status:** Windows `verified in game` (2026-12-29, below). Linux: read without REA, `verified in game` the same day.
- **Risks:** as above.

The game's own way, LookupPoseParameter (Windows `0x1005c1d0`, Linux `0x97fef0`), wants the entity's `CStudioHdr`, and
on Linux no function gives that: GetModelPtr is inlined everywhere.

### Untextured: the ghost look (#806)
The model is drawn in the game's own `debug/debugtranslucentsinglecolor` material in place of its
own: UnlitGeneric, `$color "[ 1.00 1.00 1.00 ]"`, `$alpha 0.50`, no texture, in the base
`pak01_dir.vpk`. The model's colour (`m_clrRender`) and alpha modulation tint it, so it is one flat
see-through colour with no textures. On the way to the screen the game brightens that colour (about
1.5 times, measured from captures over dark walls on `sp_a2_ricochet`), so the accent's full blue
clips and the model turns cyan. The tint is the accent at about half its brightness, which comes out
as the trail's blue (checked in game). The material is half alpha itself, so the model's alpha is
doubled (and kept below 255, which keeps it in the see-through pass). It is found once with
`IMaterialSystem::FindMaterial` and held by a reference. UnlitGeneric's vertex shader picks
skinning by the bones bound when drawing, so the model animates without `$model 1` (checked in
game).

Our one model gets its **own copy of its `IClientRenderable` vtable**; every other temporary model
keeps the game's. Two slots change in the copy:

- **DrawModel** sets `IVModelRender::ForcedMaterialOverride( material, 0 )`, calls the game's own,
  then sets it back to null.
- **GetClientModelRenderable** answers null. When it answers an object, the game draws the model
  in a batch with others and never calls DrawModel (checked in game: DrawModel was not called once
  until this slot changed).

The copy keeps the type data in front of the vtable. The game's vtable is put back before the model
is let go, so the game never frees a model that points into the client.

| What | Windows `client.dll` | Linux `client.so` |
|---|---|---|
| the `IClientRenderable` part | +4: `??_7C_LocalTempEntity@@6B@` is at +0, its second vtable (`0x1083c1e4`) at +4 | +4: the second vtable of `_ZTV17C_LocalTempEntity` (`0x1250f84`) starts at `0x1251414`, after offset-to-top -4 and the type info |
| its slots | 45: up to the main vtable's locator at `0x1083c298` | 45: up to the next part's offset-to-top -8 |
| what is in front of its vtable | 1: the RTTI locator | 2: offset-to-top and type info |
| `DrawModel`'s slot | 9: `0x103fe4f0`, which works on `this - 4` | 9: thunk `0xa4c620` (`this - 4`) to `0xa4c320` |
| `GetClientModelRenderable`'s slot | 44: `0x1005b790`, returns `this + 12` or null | 44: thunk `0x97cd60` to `0x97ccd0`, returns `this + 16` or null |

- **DrawModel** on both OSes: gets the model, draws a sprite (model type 2) or a studio model
  (type 3) and nothing else; Linux fades a sprite by the view first. Slot 9 matches the public
  Alien Swarm SDK's `IClientRenderable` order.
- **GetClientModelRenderable** on both OSes: null unless three convars allow it and the entity
  draws normally, else the `IClientModelRenderable` part. It is the last of the 45 slots, as in the
  Alien Swarm SDK.
- No destructor slot: `IClientRenderable` has no virtual destructor, so the 45 slots are the same on
  both OSes.

**`IVModelRender::ForcedMaterialOverride`**, `VEngineModel016` slot 1 on both OSes (the public SDK
order; `ChangeInstance` 7 is in the same order). It hands both arguments to the studio
renderer:

| OS | File | Slot 1 |
|---|---|---|
| Windows | `bin/engine.dll` | `??_7CModelRender@@6B@` at `0x1036fb0c`; slot 1 `0x100ec660`: `mov ecx, g_pStudioRender` (`0x106d46c4`), `jmp [vtable+0x80]` |
| Linux | `bin/linux32/engine.so` | `_ZTV12CModelRender` at `0x7a2f90` (slots from `0x7a2f98`); slot 1 `0x4a66c0`: swaps `this` for `g_pStudioRender` (`0xc41cec`), `jmp [edx+0x80]` |

`[vtable+0x80]` is `IStudioRender` slot 32. In Windows `bin/studiorender.dll` it is `0x10050c30`
(`CStudioRenderContext` vtable `0x1006e354`): it stores the material at +0x250 and the type at
+0x254 and returns 8 bytes of arguments, so it is `ForcedMaterialOverride( material, type )`.

These addresses are from:

| OS | File | SHA-256 |
|---|---|---|
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` |
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` |
| Windows | `bin/studiorender.dll` | `62f9263920ff503cd21bdcda29f7f57f03d942bf4253e160f345825c89e05065` |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c3a12eeb9bfa6b6befe6340da20820287c9ac06189755515555fa8143` |
| Linux | `bin/linux32/engine.so` | `3bdd4bf75ed7e03e7795dc0ad12128ad7549852b5f15053e9d54a164df74a199` |

Found with IDA on copies of the binaries, matched across the OSes by behaviour.

**Checked:** Windows in a hidden game run on 2026-12-07 (`tests/game/ghost_floor.cfg`, WR ghost on
Ricochet): the ghost ran as Chell, animated, untextured and see-through in the accent, and
`p2sr_status` said "as the player model". On Linux, `tests/game/ghost_wr.cfg` on Ricochet
loaded 481 samples over 979 ticks from the record's demo. Before and after the restart,
`p2sr_status` reported the race in progress and the player model selected. The early
captures did not establish the model's appearance or animation (#2013).

**Any model (#2171)**, `tests/game/ghost_wr.cfg` on Windows, hidden, on 2026-12-29, with a camera beside the path: Chell
and the player of the Keel modpack both stand with the gun in the lift, and both hold one leg up in the air as the WR
jumps out and on. On Linux both stand with the gun in the lift of `sp_a3_jump_intro`; the way they look in
the air was not filmed there.

### Models and animations
`GetModel` of `VModelInfoClient004` is the slot before `GetModelIndex` (docs/re/coop.md). The model is
the one the player in control has (`m_nModelIndex`), so a modded player keeps its look.

**The animations** are looked up when the model is made, each in a list from the best to the nearest
(`animation_names`). The lists are of activities, as Chell's, Atlas' and P-body's models and Keel's have them:

| | Chell, Atlas, P-body | Keel (`male_anims.mdl`, the air from the model itself) |
|---|---|---|
| stand, `ACT_MP_STAND_PRIMARY` | `portalgun_standing_idle` | `Idle_PORTALGUN` |
| run, `ACT_MP_RUN_PRIMARY` | `portalgun_run` | `Run_PORTALGUN` |
| crouch, `ACT_MP_CROUCH_PRIMARY` | `portalgun_crouch_idle` | `IdleCROUCH_PORTALGUN` |
| crouch walk, `ACT_MP_CROUCHWALK_PRIMARY` | `portalgun_crouchWalk` | `Crouch_walk_PORTALGUN` |
| air, `ACT_MP_JUMP_FLOAT_PRIMARY` | `portalgun_jump_float`, for Atlas `portalgun_jumpfloat` | `p2_portalgun_float` |

- **Two are asked for by name first.** Chell has a second run (`portalgun_speedrun`) and the robots two more ways to
  stand under the same activity, and the game picks one at random. By name the ghost always has the same.
- **An animation that the model lacks** is its standing one, or the first of the five that it has. A model with none of
  them is not drawn: animation 0 is often `ragdoll`, a T-pose, so the ghost is the plain figure. `p2sr_status` says both.

**The pose parameters** `move_x` and `move_y` are 5 and 4 in Valve's models, 3 and 2 in Keel's. The game sets one by its
name but doesn't say which it is, so the client sets it to -1 and to 1 when the model is made: the one that differs is it.
What the game wrote for the two are the ends that a ghost's -1 to 1 lies between, whatever the model's own range is. (A
range narrower than that is stretched over all of it.) A model without the parameter is drawn without.

A board run's demo says in every packet whether the player crouched (`m_bDucked`, `m_fFlags`) and stood
on the ground (`FL_ONGROUND`), so a ghost from a demo crouches and jumps as one of your own attempt does
(`demos::take_stances`). In the air it always floats, crouched or not, as the game's own players do. A
change that lasts under a tenth of a second doesn't show (`ghost::in_air`).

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

Those few ticks matter (#928): the run's own challenge mode timer, which a single player demo's
packets carry, places the run to the tick (`demos::run_start_tick`, demo_playback.md "Where a
single player run sits in its demo"). Propulsion Intro's #1 run started 4 ticks before its demo's
first tick and finished 3 before its last, so placing it by the board's time put the ghost 3 ticks
behind the run. A single player ghost now starts where the timer did
(`demos::read_run_positions_file`, as the board run's splits); a demo without the timer is still
placed by the run's time, and a late one still waits at its first position.

A coop demo starts when its player has loaded in, and
the timer starts later: the Doors WR (374 ticks) has a host demo of 626 ticks and a guest demo of 421.
Both demos of a run end together, within 3 ticks by the server tick in their packets. The ghost
took the run as the last `final` ticks of the demo's own ticks (`demos::keep_run`), which put it
ahead of the run (#1132).

### Where a coop run sits in its demo (#1132)
No signatures: demo protocol 4, the same on both OSes. Read from both players' board demos of three
coop runs (Lasers WR 67590/67591, Buttons 111780/111781, Doors 184544/184545) on 2026-12-14, with a
scratch test that printed each demo's `NET_Tick`s against its own ticks, its timer
(`demos::timer_start_tick`) and where each placement put the ghost.

- **The demo's own ticks drift during the run.** The host's Lasers demo has `NET_Tick` = demo tick +
  122 up to its tick 261, then + 102 from 282: its ticks skip 20 where the game waited, 63 ticks
  after the timer started (server 321). A guest's demo drifts the same way (+356, then +336).
- **The demo ends after the finish.** Lasers is 1097 ticks from server 321, so it finishes on 1418;
  the host's demo's last packet is 1433 and the guest's 1439.
- **Both demos have the timer.** The host's has `fNumSecondsTaken` in every packet; a guest's in
  only one or two, which is enough: both demos of each run gave the same start (321, 294, 304).
- **So the old placement ran ahead.** Counting `final` back from the demo's last tick started the
  ghost 15 to 41 ticks late in the run, so it was ahead of the run all the way: 35 ticks on the
  Lasers host demo up to the skip and 15 after it. Measured against the position at the server
  tick, the old ghost was 50 to 200 units off two seconds in on all six demos.
- **The run's clock:** each packet's position is the state on the tick after the last command
  before it (`demo_moment_t::m_command_tick` + 1). On a host that is the packet's own `NET_Tick`
  (its commands carry the tick of the packet before, docs/re/coop.md); a guest's takes its packet's
  `NET_Tick` instead (next section). The run starts at the demo's timer start; without one, `final`
  ticks before the last packet's tick. On the three host demos this placement matches the position
  at each server tick exactly.
- **Used by:** `demos::coop_run_start` and `demos::coop_positions`, through
  `demos::read_run_positions`: the ghost (#1132) and a coop board run's splits from its demo
  (`boards::replay_demo`, #1141) share them.

### Orange's clock in its own demo (#2144)
No signatures. Read on 2026-12-28 from orange's cached board demos of 30 coop runs whose host's demo is
there too: the host's has orange's place on every server tick (`demos::read_robot_track`), which is what
orange's own is held against. "Ahead" is by how many ticks orange is 150 units down the start's tube
before blue, who gets there 113.4 ticks into every run.

| Run | Ghost, on its commands' ticks | Ghost, on its packets' ticks | Orange on the server |
|---|---|---|---|
| Rat Maze (`mp_coop_rat_maze`) | 10.7 ahead | 5.4 | 4.7 |
| Funnel Drill (`mp_coop_tbeam_drill`) | 11.0 ahead | 6.1 | 6.2 |
| Flings (`mp_coop_fling_3`) | 8.9 ahead | 5.7 | 5.2 |
| Doors (`mp_coop_doors`) | 1.4 ahead | 3.4 | 3.7 |
| Advanced Polarity (`mp_coop_tbeam_polarity3`) | 1.0 behind | 3.0 | 3.7 |

- **The client's clock isn't the server's.** It is a tick or none off for most of a run, but up to 7 off
  in the drop, either way: the full update of the demo's start holds the packets up just then. So a ghost
  on its commands' ticks was up to 6 ticks ahead of its run in the drop, or 5 behind.
- **The packets' ticks are right.** On them, orange's places are the host's to the unit, and the drop is
  within a tick in all 30 (`demos::take_server_ticks`). The recorded partner was on them already.
- **Packets without a `NET_Tick`** come while the client waits, up to 13 in a row: its clock goes on
  alone, past the server's next tick. Those places are left out.
- **What is left is the run's own.** Orange really dropped 1 to 7 ticks before blue in these runs: its
  respawn runs on its own clock ([coop_spawn.md](coop_spawn.md)). In Solo Co-op and with a recorded
  partner your orange is on the server's clock and drops with blue, so such a ghost still drops first.

# Traces, and whether the robots collide

What a box meets when it moves through the server's world, for the recorded partner's way
(#1548). Format: [README](README.md).

Nothing is hooked: `EngineBridge::sweep` asks the engine the question the player's movement asks
it, and `EngineBridge::players_collide` reads the one variable that lets the robots pass through
each other.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | image base `0x10000000` |
| Windows | `portal2/bin/server.dll` | `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` | image base `0x10000000`; the caller |
| Linux | `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` | #1549 |
| Linux | `portal2/bin/linux32/server.so` | `ff9c09b4a49bbd6f4070e1aad97874a84315049384274341cff08ec95baaa15f` | #1549; the caller |

Read as copies with REA (Ghidra provider); the game folder was only read. Evidence bundle:
`research/rea/traces-1548.evidence.json`. Vtables and the byte layouts were read off the files'
own bytes and instructions beside it.

### `IEngineTrace::TraceRay` (5)

- **Module:** `engine.dll`, interface `EngineTraceServer004`
- **Function:** `IEngineTrace::TraceRay( const Ray_t& ray, unsigned mask, ITraceFilter* filter,
  trace_t* trace )`, thiscall
- **Used by:** `EngineBridge::sweep` and `sweep_past`, through `sdk::IEngineTrace`
  (`src/source_sdk/engine/trace.h`).
- **Signature (Windows):** n/a, a vtable slot: 5 (`+0x14`), on the object `CreateInterface` returns.
- **Signature (Linux):** the same slot, 5 (#1549), read with IDA in both files:
  - `engine.so` registers `EngineTraceServer004` (`0x797a2b`) at `0x25af60`; the object is
    `0xaaff2c`, its vtable `0x797e94`. Slot 5 is `0x447eb0`, whose profile counter is named
    `TraceRay`. It treats the filter's types as Windows does.
  - `server.so` keeps the interface in `[0x1298208]` (filled in `0x8047e0`) and calls it at `+0x14`
    with the ray, the mask, the filter and the trace (`0x52b1a0`, a contact's paint lookup).
  - The layouts below hold there too: `0x447eb0` copies `0x50` bytes of ray and uses the trace's
    fraction, solid flags and fraction left solid at the same offsets.
- **How it was found:**
  - `server.dll` names `EngineTraceServer004` (`0x105ec408`, ev_6cf29204942c) in its start-up
    `0x10171790` and keeps the interface in `[0x107fa1dc]` (ev_1d92e0c08cae).
  - `engine.dll` registers the same name (`0x10383bac`) at `0x10335470` (ev_3548fc709342). The
    object's vtable is `CEngineTraceServer`'s, `0x10383acc`; slot 5 is `0x10186090`, whose
    profile counter is named `TraceRay` (ev_397219c57d28).
  - The player's movement traces its box with it: `server.dll` `0x10341f90` calls
    `[0x107fa1dc]` at `+0x14` with the ray, the mask, its filter and the trace
    (ev_2ab28885a2c2).
- **What it does with the filter:** it asks slot 1, the trace type, first. For type 2 (entities
  only) it skips the world and every static prop. For type 0 it traces the world first and
  returns at once when the box starts inside it; static props are then hit **without asking the
  filter**. Every other entity is offered to slot 0, `ShouldHitEntity( entity, mask )`.
- **What it hit:** `0x10183f70` (slot 29) fills the trace's entity only when something was hit;
  for a static prop it is the world's (ev_0dd31f4c27f2). So `m_entity` is 0 for the world and
  for static props, and -1 for nothing.

### `IHandleEntity::GetRefEHandle` (2)

- **Declared in:** `src/source_sdk/engine/trace.h`.
- **Module:** `server.dll`
- **Function:** `IHandleEntity::GetRefEHandle( )`, returns a reference to the entity's handle.
- **Used by:** the sweep's filter and the hit's index (the handle's low 16 bits).
- **Signature (Windows):** n/a, a vtable slot: after the destructor and `SetRefEHandle`. The
  player's is `0x1004ec60`, which returns `this + 0x2d4`.
- **Signature (Linux):** slot 3 (#1549), one later for GCC's destructor pair. In `CPortal_Player`'s
  vtable (`0xde3b10`) slots 0 and 1 are the destructors, slot 2 stores the handle and slot 3
  (`0x43c1b0`) returns `this + 0x2e8`.

### Layouts

`Ray_t`, 0x50 bytes, aligned to 16 (the engine copies `0x14` dwords). Its `Init` for a box is
`server.dll` `0x10039230`; `sweep_ray` (`src/engine/bridge/bridge_logic.cpp`) does the same sums.

| Offset | Field | Value |
|---|---|---|
| `0x00` | `m_Start` | from + (mins + maxs) / 2 |
| `0x10` | `m_Delta` | to - from |
| `0x20` | `m_StartOffset` | -(mins + maxs) / 2 |
| `0x30` | `m_Extents` | (maxs - mins) / 2 |
| `0x40` | `m_pWorldAxisTransform` | null |
| `0x44` | `m_IsRay` | the extents' squared length is under 1e-6 |
| `0x45` | `m_IsSwept` | the delta isn't zero |

`trace_t`, 0x54 bytes: start `0x00`, end `0x0c`, plane `0x18`, fraction `0x2c`, contents `0x30`,
displacement flags `0x34`, all solid `0x36`, start solid `0x37`, fraction left solid `0x38`,
surface `0x3c`, hit group `0x44`, physics bone `0x48`, world surface `0x4a`, entity `0x4c`, hitbox
`0x50`. Something was hit when the fraction is under 1, or either solid flag is set.

`ITraceFilter` has two virtual functions and no destructor (`CTraceFilterAgainstEntityList`'s
vtable at `0x1060ed68` has two entries), so our own class fits it on both compilers.

The mask is `MASK_PLAYERSOLID`, `0x0201400b`, what the movement's own `0x10172ed0` returns
(ev_f44d277f65e6).

### Whether the robots collide: `portal_use_player_avoidance`

By default they do: a robot that walks into the other is stopped by its box.

- **Module:** `server.dll`
- **Used by:** `EngineBridge::players_collide`
- **Signature:** n/a on both OSes, a ConVar found by name; when it isn't there the robots are
  taken to collide.
- **How it was found:**
  - The movement traces the player's box (`0x10342800`, ev_63d8a9ccc8b6) with collision group 8,
    player movement. Its filter, `0x102859b0`, leaves out the player itself, then asks the
    entity's `ShouldCollide` and the game rules' (ev_f44d277f65e6). It doesn't read the pairs that
    `logic_collision_pair` turns off: those are the physics engine's.
  - `CPortal_Player::ShouldCollide`, `0x1035bd10`, answers no for groups 5 (player) and 8 when
    `portal_use_player_avoidance` isn't 0, and what every entity answers otherwise
    (ev_c2978e2085c6). The game rules (`0x1034fe50`) refuse nothing between players.
  - The variable is registered at `0x105701e0` (ev_59b7d5056d0a) with the default 0 and only the
    replicated flag. No map, script or cfg of the game names it.
- **Not it:** `tbeam_prevent_players_from_colliding` only slows the player behind in a funnel
  (`0x103faca5`, ev_6068c04dc671).
- **Turret Assassin changes nothing.** Both `coop_man_collision` managers of
  `mp_coop_turret_ball` send `DisableCollisions` to `collision_pair_player`, but the map has no
  entity of that name. The robots still stop each other after both managers fired.

## Checked in game

Hidden run, Windows, December 2026 build, split screen, `tests/game/traces.cfg`:

| Where | What | Result |
|---|---|---|
| Doors | a box through blue, only blue | hits entity 1 at 0.340 |
| Doors | the same, an empty list | hits nothing |
| Doors | the same, everything but orange | hits entity 1 at 0.340 |
| Doors | down onto the floor, everything but orange | hits entity 0, the world |
| Doors | blue walks 60 ticks at orange 100 units away | stops 32 units short, as wide as a robot |
| Doors | orange walks at blue | stops 32 units short |
| Doors | blue, with `portal_use_player_avoidance 1` | `players_collide` false; walks 158 units, through orange |
| Turret Assassin | at the start, and after both states of `coop_man_collision` | `players_collide` true; blue still stops 32 units short |
| Wall Intro | a box down through the light bridge, only `projected_wall_entity` | hits it (entity 1086) at 0.500 |
| Wall Intro | the same, an empty list | hits nothing |

Linux (#1549): the same script in hidden runs of the December 2026 build gave the same result in
every row, and `m_PortalLocal.m_hTractorBeam` reads the funnel's entity in Funnel Redirect.

- **Confidence:** high on both (the binaries and the game agree).
- **Risks:** a filter can't leave out a static prop, so a sweep of everything can stop at one.
  A box that starts inside the world hits it and reports nothing else.
- **Check:** `p2sr_debug_sweep [<from> <to> [only <index, class or none> | skip <index>]]`.

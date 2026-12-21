# Paint

The gel on a surface, for the recorded partner's gel links (kind 11, #1503). Format:
[README](README.md).

A gel link waits until the gel the partner's recorded move needs (bounce or speed) is on
the floor where it made the move. Nothing is hooked: the engine bridge asks the engine the
same question the player's movement asks it (`src/engine/engine_bridge.cpp: paint_at`).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | image base `0x10000000` |
| Windows | `portal2/bin/server.dll` | `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` | image base `0x10000000`; the caller |
| Linux | `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` | #1518 |
| Linux | `portal2/bin/linux32/server.so` | `ff9c09b4a49bbd6f4070e1aad97874a84315049384274341cff08ec95baaa15f` | #1518; the caller |

Read in place with REA (Ghidra provider); the game folder was only read. Evidence bundle:
`research/rea/paint-1503.evidence.json`.

### `engine_server_sphere_trace_paint_surface_slot` (131)

- **Module:** `engine.dll`
- **Function:** `IVEngineServer::SphereTracePaintSurface( const model_t* model, const Vector&
  position, const Vector& normal, float radius, CUtlVector< unsigned char >& colors )`,
  thiscall on the `VEngineServer022` interface.
- **Used by:** `EngineBridge::paint_at`, through `sdk::IVEngineServer::SphereTracePaintSurface`.
- **Signature (Windows):** n/a, a vtable slot: 131 (`+0x20c`). IVEngineServer has no
  destructor, so the slot doesn't depend on the compiler.
- **Signature (Linux):** the same slot, 131 (#1518), read with IDA in both files:
  - `server.so`'s paint lookup, `0x52b1a0`, holds the warning (`0xd17d70`). For the world it calls
    `0x58ae10` with the entity, the contact point pushed 0.1 along the normal, and the normal.
  - `0x58ae10` returns 4 for anything but the world, else calls `[0x129822c]` at `+0x20c` with the
    model, the point, the normal, the radius and a `CUtlVector` on its stack. `0x8047e0` fills
    `[0x129822c]` from the name `VEngineServer022`.
  - `engine.so` registers that name at `0x2668a0`; its create function `0x5853b0` returns the
    object `0x9d49a8`, whose vtable is `0x7bcc5c`. Slot 131 is `0x586a60`, a jump to `0x287fc0`.
- **How it was found:**
  - `server.dll`'s paint lookup for a contact, `0x103a3720`, holds the warning string
    "Non-world, non-player entity" (`0x10679368`). For the world it calls `0x1037d2a0` with the
    entity, the contact point pushed 0.1 along the normal, and the normal (ev_4dc855ee…).
  - `0x1037d2a0` returns 4 (no paint) for anything but the world. For the world it moves the
    point into the entity's space, gets its model through the model info interface
    (`[0x107fa1d8]`, slot 1 `GetModel`, from the entity's `GetModelIndex`, ev_2978b847…) and
    calls the engine server interface (`[0x107fa1b8]`) at `+0x20c` with the model, the point,
    the normal, a radius (a ConVar at `[0x1084bb1c]`, likely `sv_paint_detection_sphere_radius`,
    ev_487868ce…) and a `CUtlVector<unsigned char>` on its stack (ev_53620e4b…, ev_31656799…).
  - `0x103a13f0` then counts the bytes 0 to 4 and takes the most frequent of 0 to 3, else 4
    (ev_a0bbe497…). `paint_at` does the same.
  - In `engine.dll` the string `"VEngineServer022"` (`0x1037a388`) is registered at
    `0x10334160`; its create function `0x1013f050` returns the object `0x10438174`, whose
    vtable is `0x10379814` (ev_03ecfe07…). Slot 131 is `0x1007b0c0`, a jump to `0x101db9f0`.
  - `0x101db9f0` does nothing unless paint is on (`0x10441de4`) and the map has paint maps
    (`0x10441ddc`); then it sets the vector's size (`+0xc`) to 0, collects the model's
    surfaces in the ball and calls `0x101dafa0` for each. That one keeps only paintable
    surfaces (flag `0x200000`) whose plane faces the normal (dot 0.9 or more) and meets the
    ball, and appends their texels' paint powers (ev_f6c0a120…, ev_ead2f617…, ev_bb95c75d…).
- **Our use:** the world model is precache index 1 (`IVModelInfoClient::GetModel( 1 )`). Balls
  of radius 24 at the place and 16, 32, 48 and 64 units below it, normal up; the first with
  any texels decides. The vector is the bridge's own and is kept: the engine grows it with
  its allocator, so a query allocates only when it meets more texels than ever before.
- **Paint powers:** 0 bounce, 1 reflect (stick), 2 speed, 3 portal, 4 none.
- **Check:** `p2sr_debug_paint [<x> <y> <z>]` prints the power under a place, or under each
  player.

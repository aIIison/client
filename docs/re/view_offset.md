# The player's view offset (#1405)

What `EngineBridge::player_view_offset` reads for the Position HUD element's eye: the player's
`m_vecViewOffset`, the eye less the origin (the public Source SDK's `CBaseEntity::EyePosition` is
`GetAbsOrigin( ) + m_vecViewOffset`). No signature, offset or vtable slot is added: both fields
are looked up by name at runtime, through tables the game itself carries, so the same code works
on both OSes and survives a layout change.

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/server.dll` | `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` | the build the game run used |
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` | the same build |
| Linux | `portal2/bin/linux32/server.so` | `ff9c09b4a49bbd6f…` | holds `m_vecViewOffset` and `m_vecViewOffset[0]` to `[2]`, once each |
| Linux | `portal2/bin/linux32/client.so` | `4fac338d52f587c0…` | the same names, once each |

### `m_vecViewOffset` (server)

- **Module:** `server.dll` (Windows), `server.so` (Linux).
- **Function:** n/a, a field. Found in the player's data description
  (`CBaseEntity::GetDataDescMap`, `base_entity_get_data_desc_map_slot`, docs/re/map_triggers.md)
  by `field_offset( map, "m_vecViewOffset", FIELD_VECTOR )` (`src/engine/world/map_entities.cpp`), which
  walks the base maps: the field is `CBaseEntity`'s (`DEFINE_FIELD( m_vecViewOffset,
  FIELD_VECTOR )` in the public SDK's data description).
- **Used by:** `src/engine/bridge/bridge_views.cpp` (`player_view_offset`, for a player the server in
  this process runs: single player, a coop host, split screen's player in control), #1405. Looked
  up once, with the first player asked about; not found, the HUD's eye shows an em dash and
  `p2sr_status` lists "the player's view offset field wasn't found".
- **Signature (Windows / Linux):** n/a, a lookup by name.
- **How found:** the name is the public SDK's; `strings` on the `server.dll` above holds
  `m_vecViewOffset` once (the data description's and the send table's name share it).
- **Evidence:** the game run below.

### `m_vecViewOffset[0]` (client)

- **Module:** `client.dll` (Windows), `client.so` (Linux).
- **Function:** n/a, a networked field. `recv_prop_offset( CPortal_Player's table,
  "m_vecViewOffset[0]" )` (`src/engine/bridge/coop_logic.cpp`) finds it in the local player's own data
  table, which the server sends only to that player's client; `[1]` and `[2]` follow it as one
  `Vector`.
- **Used by:** `src/engine/bridge/bridge_views.cpp` (`player_view_offset`, where the game state's player
  comes from the client's entity: a coop guest, `p2sr_debug_client_player`, and a demo's
  recording player while it plays), #1405. Not found, `p2sr_status` lists "the client's view
  offset field wasn't found".
- **Signature (Windows / Linux):** n/a, a lookup by name.
- **How found:** the public SDK's send table names a vector's elements `<name>[0]` to `[2]`;
  `strings` on the `client.dll` above holds `m_vecViewOffset[0]`.
- **Evidence:** the game run below.

### Behaviour in game (Windows)

`tests/game/position_eye.ps1` (`position_eye.cfg`) in `sp_a1_intro3`, the element pointed at the
eye, practice mode, the player standing on the floor at origin z 960.03:

- server path, standing: the HUD showed `-160.00 -512.00 1024.03`, the server's origin
  `-160.0 -512.0 960.0`: 64 units up, the standing view offset.
- server path, holding duck (ducked 1): `988.03`, 28 units up, the ducked view offset.
- client path (`p2sr_debug_client_player 0`, the coop guest's way), standing: `1024.03` again.
- `p2sr_status` listed no view offset problem: both fields were found.

- **Confidence:** observed. **Status:** Windows and Linux done: the same test passes on Linux.

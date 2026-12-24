# A server entity's fields by name

## The classes' fields (#1774)

`src/engine/interfaces/server.h` has the server's entity classes with an accessor for each field
the client uses. Each class looks all of its fields up once, by name and type, in the data map
of the first entity it meets (`find_fields`, `src/engine/interfaces/server.cpp`); an accessor
only adds the offset. The client has no offset of these written down, so an update that moves a
field changes nothing, and one that renames it turns off only what reads that field
(`EngineBridge::check_found_fields`, and a line in `p2sr_status`).

- **Used by:** `edict_entity` and `edict_player`, which every entity the client asks for by index
  comes from, and the hooks that get an entity from the game (`AcceptInput`, `PortalPlacement`,
  `send_heavy_entities`).
- **`CBaseEntity`'s** fields are read from the last map in the chain of base maps, its own, so a
  field of the same name in a class made from it is never taken for one of them.

The offsets, last seen in the December 2026 build. They are here to find a field in a
disassembly; nothing reads them.

| Class | Field | Type | Windows | Linux |
|---|---|---|---|---|
| `CBaseEntity` | `m_iClassname` | string (2) | `0x60` | `0x68` |
| `CBaseEntity` | `m_nNextThinkTick` | tick (17) | `0xa4` | `0xac` |
| `CBaseEntity` | `m_fFlags` (1 on ground, 2 ducking) | integer (5) | `0xcc` | `0xd4` |
| `CBaseEntity` | `m_iName` | string (2) | `0xd0` | `0xd8` |
| `CBaseEntity` | `m_Collision.m_vecMins` | vector (3) | `0xf0` | `0xf8` |
| `CBaseEntity` | `m_Collision.m_vecMaxs` | vector (3) | `0xfc` | `0x104` |
| `CBaseEntity` | `m_vecAbsVelocity` | vector (3) | `0x16c` | `0x174` |
| `CBaseEntity` | `m_vecAbsOrigin` | position (15) | `0x1cc` | `0x1d4` |
| `CBaseEntity` | `m_angAbsRotation` | vector (3) | `0x1d8` | `0x1e0` |
| `CBaseEntity` | `m_lifeState` | character (8) | `0x229` | `0x23d` |
| `CBaseEntity` | `m_takedamage` | character (8) | `0x22a` | `0x23e` |
| `CBaseEntity` | `m_vecViewOffset` | vector (3) | `0x2d8` | `0x2ec` |
| `CBaseEntity` | `m_flGravity` | float (1) | `0x304` | `0x318` |
| `CBasePlayer` | `m_hActiveWeapon` | handle (13) | `0x85c` | `0x874` |
| `CBasePlayer` | `m_hViewModel` (two) | handle (13) | `0xe04` | `0xe1c` |
| `CBasePlayer` | `m_PortalLocal.m_hTractorBeam` | handle (13) | `0x154c` | `0x1564` |
| `CBasePlayer` | `m_StatsThisLevel.iNumPortalsPlaced` | integer (5) | `0x1644` | `0x165c` |
| `CProp_Portal` | `m_bIsPortal2` | boolean (6) | `0x504` | `0x51c` |
| `CProp_Portal` | `m_vDelayedPosition` | vector (3) | `0x530` | `0x548` |
| `CProp_Portal` | `m_bActivated` | boolean (6) | `0x2b0c` | `0x2b24` |
| `CProp_Portal` | `m_iLinkageGroupID` | character (8) | `0x2b44` | `0x2b5c` |
| `CWeaponPortalgun` | `m_iPortalLinkageGroupID` | character (8) | `0x604` | `0x61c` |

**Not in the data map**, so their offsets stay in `engine_signatures_t`: `m_LastCmd`
([engine_events.md](engine_events.md#player-and-entity-offsets)), `m_nTickBase`, `m_bGamePaused`
and `m_CommandContext` ([coop_spawn.md](coop_spawn.md)). The names `m_nTickBase` and
`m_bGamePaused` are in the send tables only.

- **How found:** the data maps' entries in `server.so` (name, type and offset stand in the file)
  and, on both OSes, the lookup itself: every offset it gave in a map was compared with the one
  written down before, and all were the same.
- **Confidence:** observed. **Status:** VERIFIED.

## Any field by name (#1495)

The recorded partner (docs/recorded_partner.md, "Links") checks a gate by reading its own state, not by listening for input names.
`EngineBridge::server_entity_field( index, field, value )` reads one named field of a server
entity. It adds no hook and no signature. Like the portal fields (#1026, docs/re/portal_placement.md),
the field is found by name in the entity's data map, which the server keeps for saving.

### How it finds a field

- **Module:** `server.dll` (Windows), `server.so` (Linux). The code walks only the data maps,
  with no code address, so nothing here is OS-specific and there is no port issue.
- **Path:** `CBaseEntity::GetDataDescMap` (the vtable slot
  `base_entity_get_data_desc_map_slot`, docs/re/portal_placement.md) gives the entity's
  `datamap_t`. The `typedescription_t` array of that map and of each base map in turn is searched
  for the name (`field_offset`, `src/engine/interfaces/datamap.cpp`, #402). A dotted name goes
  through embedded structures (#1548): `m_PortalLocal.m_hTractorBeam` is the field
  `m_hTractorBeam` of the map the embedded field `m_PortalLocal` points to, at both offsets
  together.
- **Types read:** integer (5), boolean (6), short (7), character (8, unsigned), float (1,
  rounded with `llround`, as a demo gate's value), entity handle (13, #1499: the entity's
  index, its low 16 bits, or -1 for an empty handle, 0xffffffff) and tick (17, an int32 server
  tick; #1529, `m_nNextThinkTick`). Every other type is refused (vectors, strings, times), as is
  an unknown name.
- **Cost:** each (data map, name) pair is looked up once and kept in a fixed table of 64 entries
  (`entity_field_cache_t`, `src/engine/bridge/bridge_logic.cpp`), unknown names included. A later call is
  a short compare over that table and one read. No call allocates. Until something calls the
  getter, nothing runs: no listener and no status line.
- **Refused:** a coop guest (its server runs on the host), no server, an index with no entity, and
  hooks already removed.

### The fields used

The classes come from the public Source SDK 2013 data descriptions (`CBaseAnimating`,
`CBaseTrigger`). The game run below confirms that each name resolves through the base maps of the
Portal 2 entity it is read on, with a type the getter reads.

| Field | Declared in | Read on | What it shows |
|---|---|---|---|
| `m_nSequence` | `CBaseAnimating` | `prop_testchamber_door` | the animation sequence |
| `m_flPlaybackRate` | `CBaseAnimating` | `prop_testchamber_door` | 0 still, 1 forwards, -1 backwards |
| `m_bDisabled` | `CBaseTrigger` | `trigger_portal_cleanser` | 1 while the fizzler is off |
| `m_hGroundEntity` | `CBaseEntity` | `player` | what the player stands on: 0 the world, -1 in the air (#1499) |
| `m_hSourcePortal` | Portal 2's `CProjectedWallEntity` | `projected_wall_entity` | the portal a bridge stretch comes out of; -1 from the emitter (#1499, docs/re/demo_carriers.md) |
| `m_hSourcePortal`, `m_hTractorBeamTrigger` | Portal 2's `CProjectedTractorBeamEntity` | `projected_tractor_beam_entity` | the portal a funnel stretch comes out of, and its trigger, which a player's `m_PortalLocal.m_hTractorBeam` names (#1554) |
| `m_hAttachedObject` | Portal 2's `CPortal_Player` | `player` | the object in the player's hands; -1 for none (#1557) |
| `m_nNextThinkTick` | `CBaseEntity` | `env_portal_laser` | the server tick of the laser's next StrikeThink, 3 ticks apart (#1529, docs/re/lasers.md) |

**A test chamber door doesn't change sequence.** On `mp_coop_laser_crusher` both `@exit_door`
entities (indices 120 and 266, `prop_testchamber_door`) keep `m_nSequence = 1` shut, opening and
closing. The door plays that one sequence forwards to open and backwards to close: `m_flPlaybackRate`
reads 0 at rest, 1 after `ent_fire @exit_door open`, and -1 after `close`. A door gate reads
`m_flPlaybackRate` (or the cycle, which this getter rounds away), not `m_nSequence`.

**Fizzlers can start disabled.** On `mp_coop_fling_3` the map has five
`trigger_portal_cleanser`s: indices 101 and 131 read `m_bDisabled = 1` at the level start, and
140, 152 and 174 read 0.

**The funnel a player is in.** On `mp_coop_tbeam_redirect` `m_PortalLocal.m_hTractorBeam` of
player 1 read -1 on the ground and 1031 in the funnel, the index of its `trigger_tractorbeam`; the
player outside it read -1 (`tests/game/traces.cfg`).

### Evidence

- Unit test `embedded_field`: dotted names, one and two structures deep and from a base map, and
  the ones that must be refused.
- Unit test `entity_field` (`tests/test_engine.cpp`): a fake entity with a two-level data map
  returns an integer, a boolean (from the base map), a float rounded (2.6 to 3), a tick and two
  handles (0x0003012a to 298, 0xffffffff to -1). It returns
  false for an unknown name (twice, so the cached miss is checked too), for a vector field, for a
  null entity and for a null map or name.
- Hidden game run, Windows, December 2026 build (`tests/game/entity_field.cfg`, Solo Co-op
  through `ss_map`, practice mode, `sv_cheats 1`), read with
  `p2sr_debug_entity_field <index, name or class> <field>`, which prints every match. The
  values are the ones in the tables above. `m_p2sr_no_such_field` and `m_vecOrigin` printed
  `unreadable`, and the game kept running to `p2sr_pass`.

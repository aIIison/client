# A server entity's data map field by name (#1495)

The recorded partner's adaptive timing (docs/recorded-partner-plan.md, "Data, and where it
lives") checks a gate by reading its own state, not by listening for input names.
`EngineBridge::server_entity_field( index, field, value )` reads one named field of a server
entity. It adds no hook and no signature. Like the portal fields (#1026, docs/re/portal_placement.md),
the field is found by name in the entity's data map, which the server keeps for saving.

## How it finds a field

- **Module:** `server.dll` (Windows), `server.so` (Linux). The code walks only the data maps,
  with no code address, so nothing here is OS-specific and there is no port issue.
- **Path:** `CBaseEntity::GetDataDescMap` (the vtable slot
  `base_entity_get_data_desc_map_slot`, docs/re/portal_placement.md) gives the entity's
  `datamap_t`. The `typedescription_t` array of that map and of each base map in turn is searched
  for the name (`field_offset`, `src/engine/map_entities.cpp`, #402). A dotted name goes
  through embedded structures (#1548): `m_PortalLocal.m_hTractorBeam` is the field
  `m_hTractorBeam` of the map the embedded field `m_PortalLocal` points to, at both offsets
  together.
- **Types read:** integer (5), boolean (6), short (7), character (8, unsigned), float (1,
  rounded with `llround`, as a demo gate's value), entity handle (13, #1499: the entity's
  index, its low 16 bits, or -1 for an empty handle, 0xffffffff) and tick (17, an int32 server
  tick; #1529, `m_nNextThinkTick`). Every other type is refused (vectors, strings, times), as is
  an unknown name.
- **Cost:** each (data map, name) pair is looked up once and kept in a fixed table of 64 entries
  (`entity_field_cache_t`, `src/engine/bridge_logic.cpp`), unknown names included. A later call is
  a short compare over that table and one read. No call allocates. Until something calls the
  getter, nothing runs: no listener and no status line.
- **Refused:** a coop guest (its server runs on the host), no server, an index with no entity, and
  hooks already removed.

## The fields used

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

## Evidence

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

# A server entity's fields by name

## The classes' fields (#1774)

`src/source_sdk/server/entities.h` has the server's entity classes with an accessor for each field
the client uses. Each class looks all of its fields up once, by name and type, in the data map
of the first entity it meets (`find_fields`, `src/source_sdk/server/entities.cpp`); an accessor
only adds the offset. The client has no offset of these written down, so an update that moves a
field changes nothing, and one that renames it turns off only what reads that field
(`EngineBridge::check_found_fields`, and a line in `p2sr_status`).

- **Used by:** `edict_entity` and `edict_player`, which every entity the client asks for by index
  comes from, and the hooks that get an entity from the game (`AcceptInput`, `PlaceAfterShot`,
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
| `CBaseEntity` | `m_iHealth` ([coop.md](coop.md#the-death-of-a-robot-that-lives-on-2436)) | integer (5) | `0x210` | read by name |
| `CBaseEntity` | `m_lifeState` | character (8) | `0x229` | `0x23d` |
| `CBaseEntity` | `m_takedamage` | character (8) | `0x22a` | `0x23e` |
| `CBaseEntity` | `m_vecViewOffset` | vector (3) | `0x2d8` | `0x2ec` |
| `CBaseEntity` | `m_flGravity` | float (1) | `0x304` | `0x318` |
| `CBasePlayer` | `m_hActiveWeapon` | handle (13) | `0x85c` | `0x874` |
| `CBasePlayer` | `m_hViewModel` (two) | handle (13) | `0xe04` | `0xe1c` |
| `CBasePlayer` | `m_PortalLocal.m_InAirState` ([demo_playback.md](demo_playback.md#the-crouch-key-in-the-air-m_inairstate)) | integer (5) | `0x1540` | read by name |
| `CBasePlayer` | `m_Local.m_bDucking`, `m_Local.m_bDucked`, `m_Local.m_nDuckTimeMsecs` ([demo_playback.md](demo_playback.md#the-crouch-key-in-the-air-m_inairstate)) | boolean, boolean, integer | | read by name |
| `CBasePlayer` | `m_PortalLocal.m_hTractorBeam` | handle (13) | `0x154c` | `0x1564` |
| `CBasePlayer` | `m_StatsThisLevel.iNumPortalsPlaced` | integer (5) | `0x1644` | `0x165c` |
| `CProp_Portal` | `m_bIsPortal2` | boolean (6) | `0x504` | `0x51c` |
| `CProp_Portal` | `m_vDelayedPosition` | vector (3) | `0x530` | `0x548` |
| `CProp_Portal` | `m_bActivated` | boolean (6) | `0x2b0c` | `0x2b24` |
| `CProp_Portal` | `m_iLinkageGroupID` | character (8) | `0x2b44` | `0x2b5c` |
| `CProp_Portal` | `m_hFiredByPlayer` ([portal_placement.md](portal_placement.md)) | handle (13) | `0x2b4c` | read by name |
| `CWeaponPortalgun` | `m_iPortalLinkageGroupID` | character (8) | `0x604` | `0x61c` |
| `CPropFloorButton` | `m_hButtonTrigger` | handle (13) | `0x6dc` | not read yet |
| `CBaseTrigger` | `m_hTouchingEntities` (a `CUtlVector` of handles) | custom (11) | `0x470` | not read yet |

**Not in the data map**, so their offsets are written down in `src/source_sdk/server/entities.h`: `m_LastCmd`
([engine_events.md](engine_events.md#player-and-entity-offsets)), `m_nTickBase`, `m_bGamePaused`
and `m_CommandContext` ([coop_spawn.md](coop_spawn.md)). The names `m_nTickBase` and
`m_bGamePaused` are in the send tables only.

- **How found:** the data maps' entries in `server.so` (name, type and offset stand in the file)
  and, on both OSes, the lookup itself: every offset it gave in a map was compared with the one
  written down before, and all were the same.
- **Confidence:** observed. **Status:** VERIFIED.

## The client's classes

`src/source_sdk/client/entities.h` does the same for the client's entities, in the networked
variables the client receives them by (the `RecvTable`s, [coop.md](coop.md#the-clients-coop-code-103)).
`find_client_fields` looks every field up once, when the engine bridge is installed: the tables are
there without a map.

- **Used by:** a coop guest's own player, portals and end flags (`src/engine/bridge/coop_guest.cpp`),
  the custom quickhud's portal gun, the ghost's player model (`src/engine/world/player_model.cpp`), and
  the players' fade (`src/engine/bridge/player_fade.cpp`, [coop_campaign.md](coop_campaign.md)).
- **The type** is checked as on the server (`RecvProp::m_RecvType`). A flag, a handle and a colour
  are integers. A vector can be sent whole (2), as its first two numbers and the third (3), or as
  three floats named `[0]` to `[2]` (1); the field starts at the first part.
- **A player's origin is networked twice**, for its own client and for every other one, at the same
  offset. Each has its own accessor.

The offsets, last seen in the December 2026 build. Nothing reads them here either.

| Class | Field | Type | Windows | Linux |
|---|---|---|---|---|
| `C_BaseEntity` | `m_iTeamNum` | integer (0) | `0xec` | `0xd8` |
| `C_BaseEntity` | `m_clrRender` | integer (0) | `0x6c` | `0x58` |
| `C_BaseEntity` | `m_nRenderFX` | integer (0) | `0x352` | `0x33e` |
| `C_BaseEntity` | `m_nRenderMode` | integer (0) | `0x353` | `0x33f` |
| `C_BaseAnimating` | `m_nModelIndex` | integer (0) | `0x350` | `0x33c` |
| `C_BaseAnimating` | `m_nSkin` | integer (0) | `0xaac` | `0xa98` |
| `C_BaseAnimating` | `m_flPoseParameter` (24 floats) | table (6) | `0xbac` | `0xb98` |
| `C_Portal_Player` | `m_fFlags` | integer (0) | `0xf8` | `0xe4` |
| `C_Portal_Player` | `m_vecViewOffset[0]` | float (1) | `0xfc` | `0xe8` |
| `C_Portal_Player` | `m_vecVelocity[0]` | float (1) | `0x108` | `0xf4` |
| `C_Portal_Player` | `portallocaldata.m_vecOrigin`, `portalnonlocaldata.m_vecOrigin` | vector, two parts (3) | `0x12c` | `0x118` |
| `C_Portal_Player` | `m_hActiveWeapon` | integer (0) | `0x12e4` | `0x12c8` |
| `C_Portal_Player` | `m_angEyeAngles[0]`, `[1]` | float (1) | `0x1e34`, `0x1e38` | `0x1e18`, `0x1e1c` |
| `C_Portal_Player` | `m_StatsThisLevel.iNumPortalsPlaced` | integer (0) | `0x23cc` | `0x23b0` |
| `C_Portal_Player` | `m_StatsThisLevel.fNumSecondsTaken` | float (1) | `0x23d4` | `0x23b8` |
| `C_WeaponPortalgun` | `m_bCanFirePortal1`, `m_bCanFirePortal2` | integer (0) | `0xe98`, `0xe99` | `0xe78`, `0xe79` |
| `C_WeaponPortalgun` | `m_vecBluePortalPos`, `m_vecOrangePortalPos` | vector (2) | `0xeb8`, `0xec4` | `0xe98`, `0xea4` |
| `C_Prop_Portal` | `m_ptOrigin` | vector (2) | `0x1014` | `0xffc` |
| `C_Prop_Portal` | `m_bIsPortal2` | integer (0) | `0x1050` | `0x1038` |
| `C_Prop_Portal` | `m_bActivated` | integer (0) | `0x34f0` | `0x34d4` |
| `C_Prop_Portal` | `m_hFiredByPlayer` | integer (0) | `0x351c` | `0x34fc` |

- **How found:** the lookup itself, printed in the game on both OSes. On Windows the statistics,
  the portal's fields, the gun's two flags and the player's origin, velocity and flags are the
  ones found earlier in the disassembly ([coop.md](coop.md#the-clients-coop-code-103),
  [crosshair.md](crosshair.md)). The two render fields were read in the disassembly only
  ([coop_campaign.md](coop_campaign.md)).
- **Confidence:** observed. **Status:** VERIFIED.

## Any field by name (#1495)

The recorded partner (docs/recorded_partner.md, "Links") checks a gate by reading its own state, not by listening for input names.
`EngineBridge::server_entity_field( index, field, value )` reads one named field of a server
entity. It adds no hook and no signature. Like the portal fields (#1026, docs/re/portal_placement.md),
the field is found by name in the entity's data map, which the server keeps for saving.

### How it finds a field

- **Module:** `server.dll` (Windows), `server.so` (Linux). The code walks only the data maps,
  with no code address, so nothing here is OS-specific and there is no port issue.
- **Path:** `CBaseEntity::GetDataDescMap` ([map_triggers.md](map_triggers.md)) gives the entity's
  `datamap_t`. The `typedescription_t` array of that map and of each base map in turn is searched
  for the name (`field_offset`, `src/source_sdk/server/datamap.cpp`, #402). A dotted name goes
  through embedded structures (#1548): `m_PortalLocal.m_hTractorBeam` is the field
  `m_hTractorBeam` of the map the embedded field `m_PortalLocal` points to, at both offsets
  together.
- **Types read:** integer (5), boolean (6), short (7), character (8, unsigned), float (1,
  rounded with `llround`, as a demo gate's value), entity handle (13, #1499: the entity's
  index, its low 16 bits, or -1 for an empty handle, 0xffffffff) and tick (17, an int32 server
  tick; #1529, `m_nNextThinkTick`). Every other type is refused (vectors, strings, times), as is
  an unknown name.
- **Cost:** each (data map, name) pair is looked up once and kept in a fixed table of 64 entries
  (`EntityFieldCache`, `src/engine/bridge/bridge_logic.cpp`), unknown names included. A later call is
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
- Unit test `entity_field` (`tests/test_entity_fields.cpp`): a fake entity with a two-level data map
  returns an integer, a boolean (from the base map), a float rounded (2.6 to 3), a tick and two
  handles (0x0003012a to 298, 0xffffffff to -1). It returns
  false for an unknown name (twice, so the cached miss is checked too), for a vector field, for a
  null entity and for a null map or name.
- Hidden game run, Windows, December 2026 build (`tests/game/entity_field.cfg`, Solo Co-op
  through `ss_map`, practice mode, `sv_cheats 1`), read with
  `p2sr_debug_entity_field <index, name or class> <field>`, which prints every match. The
  values are the ones in the tables above. `m_p2sr_no_such_field` and `m_vecOrigin` printed
  `unreadable`, and the game kept running to `p2sr_pass`.

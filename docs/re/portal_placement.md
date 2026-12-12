# Placing a portal without a shot (#1007, #1026)

The recorded partner places a portal of its run's for itself when its own shot didn't land
within `portal_reach` of the run's (docs/recorded_partner.md, "The run's portals"). It does
that through the game's own entity input, from the console's `script`, with no hook and no
signature.

## `prop_portal`'s `NewLocation` input

- **Module:** `server.dll` (Windows), SHA-256
  `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad`, opened in REA (Ghidra
  12.1.2).
- **Datamap:** `CProp_Portal`'s, built at `0x10390d40` (the function that names
  `"CProp_Portal"` and returns `0x1078eb24`). Its inputs:

  | Input | Field type | Handler |
  |---|---|---|
  | `SetActivatedState` | 6 (bool) | `0x1038ff60` |
  | `Fizzle` | 0 (void) | `0x10390c40` |
  | `NewLocation` | 2 (string) | `0x1038eee0` |
  | `Resize` | 2 (string) | `0x1038efc0` |
  | `SetLinkageGroupId` | 5 (integer) | `0x10390c70` |

- **`InputNewLocation` (`0x1038eee0`):** copies the parameter (at most 260 characters), splits
  it on spaces with `strtok` and reads six numbers with `atof`: the origin `x y z`, then the
  angles `pitch yaw roll`. It calls the virtual at vtable `+0x3b4` with the two vectors.
- **The virtual at `+0x3b4`:** `CProp_Portal`'s vtable starts at `0x106760cc` (its
  `GetDataDescMap`, `0x1038eab0`, is at `0x106760f8`, after the RTTI locator at
  `0x106760c8`); `+0x3b4` is `0x10676480`, holding `0x1038f410`. That calls the base
  portal's step `0x10339aa0`, which sets the origin and angles, turns the portal on (vtable
  `+0x3ac` with 1), relinks the pair (`+0x3c0`), looks behind the new place for a surface to
  attach to (a trace 10 units back along the facing), and then plays
  `Portal.open_blue` or `Portal.open_red`. It checks no surface: the portal goes exactly where
  it is told.
- **The same step as a shot.** The shot's placement (docs/re/engine_events.md,
  `portal_placement`) calls the same virtual `+0x3b4` with its placed origin (`+0x530`)
  after `IncrementPortalsPlaced` and the `OnPrimaryPortalPlaced` or `OnSecondaryPortalPlaced`
  output. `NewLocation` is that last step alone: the portal opens and links as after a shot,
  but the owner's portals-placed statistic doesn't go up, its outputs don't fire, and the
  client's `portal_placed` event (which compares that statistic) doesn't come.

## How the partner uses it

- **Its own portal of the pair.** `NewLocation` goes to an existing `prop_portal`. The partner's
  portal of that pair is the one our game last placed for its player (the `portal_placed`
  event's position, the placement's origin), found with
  `Entities.FindByClassnameNearest("prop_portal", <there>, 8)` (`portal_find_reach`).
- **One never placed in our game yet (#1026).** Each player's portal gun has both portals of
  its pair as `prop_portal` entities from the level's start, at the world's origin and off
  until first placed (Vertical Flings in our game: 936 and 939 blue's, 944 and 947 orange's,
  listed by `tests/game/partner_vertical_flings.cfg`); a map may add its own `prop_portal`
  that stands for one of a player's pair (Bridge Testing's orange portal 1, 124 in the run and
  329 in our game). The game ties a portal to its pair by a linkage group, not by an owner
  (`GetOwner()` is null for every one of them), so the partner looks the portal up by its
  fields: the player's active weapon (`m_hActiveWeapon`), that `weapon_portalgun`'s
  `m_iPortalLinkageGroupID`, and the first `prop_portal` with that `m_iLinkageGroupID` and
  `m_bIsPortal2` for the portal's number (`linked_portal`, through
  `EngineBridge::server_entity`'s `server_entity_t::m_linkage`, `m_second`, `m_placed` and
  `m_weapon`). When it finds one, that portal is moved; else the one where our game last
  placed it; with neither it is missed. Portal 2's VScript has no `EntIndexToHScript`; the
  line walks the `prop_portal`s with `Entities.FindByClassname` for that index.
- **The run's place and facing** are its `prop_portal`'s `m_vecOrigin` and `m_angRotation`
  in the demo's entity updates when it was placed (`demos::gate_t::m_angles`).
- **The line** (`place_portal_command`):
  `cmd1 script {::p2sr_o<-Entities.FindByClassnameNearest("prop_portal",Vector(x,y,z),8)} {if(p2sr_o)EntFireByHandle(p2sr_o,"NewLocation","x y z pitch yaw roll",0,null,null)}`;
  for the one of the linkage group, a function that walks the `prop_portal`s to its index
  in place of the first block. `script` runs on the server
  without cheats, as the outcomes' other lines (#1004), as player 1 through `cmd1` (coop.md, #1009). The console splits a line at
  semicolons, so each statement is its own `{ }` block.

## The portal and portal gun fields (#1026)

Found in `server.dll` (Windows, SHA-256 `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad`)
with REA, from the classes' datamaps (each datamap's builder fills a `typedescription_t`
array: name, type, offset, key):

| Class | Field | Type | Windows offset | Linux offset | Key |
| --- | --- | --- | --- | --- | --- |
| `CProp_Portal` | `m_iLinkageGroupID` | `FIELD_CHARACTER` (8) | 0x2b44 | 0x2b5c | `LinkageGroupID` |
| `CProp_Portal` | `m_bIsPortal2` | `FIELD_BOOLEAN` | 0x504 | 0x51c | `PortalTwo` |
| `CProp_Portal` | `m_bActivated` | `FIELD_BOOLEAN` | 0x2b0c | 0x2b24 | `Activated` |
| `CWeaponPortalgun` | `m_iPortalLinkageGroupID` | `FIELD_CHARACTER` (8) | 0x604 | 0x61c | - |

The Linux offsets are for reference only; the client doesn't use them (see below).

`CProp_Portal`'s datamap (13 fields, builder 0x10390d40, fields at 0x1078ec1c) also has
`m_hFiredByPlayer` (an ehandle, 0x2b4c), and its inputs `SetActivatedState`, `Fizzle`,
`NewLocation`, `Resize` and `SetLinkageGroupId`. `CWeaponPortalgun`'s (24 fields, builder
0x103fe9c0, fields at 0x1079ea7c) has `m_bCanFirePortal1`/`2`, `m_iLastFiredPortal`,
`m_vecBluePortalPos`/`m_vecOrangePortalPos` and `m_nStartingTeamNum`, and no handle of its
portals: the linkage group is the only tie.

The client reads them by **name and type** from the entity's datamap at run time
(`field_offset`, as `m_takedamage` and `m_hTractorBeam`), once per class, on both OSes: no
signature or fixed offset. `GetDataDescMap`'s vtable slot is already known for both OSes
(`base_entity_get_data_desc_map_slot`). A field not found leaves `m_linkage` at -1, and the
partner falls back to where our game last placed the portal.

### On Linux (#1029)

Checked in `server.so` (Linux, SHA-256 `ff9c09b4a49bbd6f4070e1aad97874a84315049384274341cff08ec95baaa15f`,
the build installed on 2026-12-09; the older `cf5326a7…` in coop_spawn.md has the same
datamaps at the same addresses) with IDA 9 (idalib) on a copy. Image base 0, stripped.

- **`CProp_Portal`'s datamap:** builder at 0x9b6340 (the string `CProp_Portal`),
  13 fields at 0x11e6060, `datamap_t` at 0x11e63a0. Its base map is `CPortal_Base2D`'s,
  at 0x11e4380. Each `typedescription_t` is 0x40 bytes:
  - `fieldType` at +0, `fieldName` at +4, `fieldOffset` at +8;
  - `fieldSize` at +0xc (a short), `flags` at +0xe, `externalName` at +0x10.
- **`CWeaponPortalgun`'s datamap:** builder at 0x9c4fc0, 24 fields at 0x11e71e0,
  `datamap_t` at 0x11e77e0.
- **The four fields:** same names and types as on Windows. Each `CProp_Portal` field is
  0x18 bytes further in than on Windows, and so is the portal gun's.
- **`NewLocation`:** it is also in `CProp_Portal`'s datamap on Linux. It is a `FIELD_STRING`
  input (flags 8, internal name `InputNewLocation`) whose handler is at 0x9b42f0.

The client's lookup by name and type is unchanged.

**In the game on Linux** (2026-12-12): native Linux Portal 2 in WSL, hidden on Xvfb and muted,
with this branch's client. The run was `mp_coop_wall_5` with the partner as orange and the
WR's two board demos (the steps of `tests/game/partner_full_runs.ps1 -Maps mp_coop_wall_5
-Sides orange`). The run's orange portal 1 at run tick 1343 didn't land in our game, and the
partner placed it on the linkage group's portal:
`placed for it at -1904.0 -798.8 -66.6 (0.0 180.0 0.0), its prop_portal 1095 (its portal gun's pair)`.
The chamber finished in 33.18 (1991 ticks, the same as on Windows): 12 outcomes, 8 that happened
in our game, 4 done for it, none missed, and no hold gave up.

## Evidence

- Strings `NewLocation`, `InputNewLocation`: `ev_ee2c6dc733497e849426661e8fc7f5dff2ee88086821e687321d4d6416b8134e`.
- The datamap: `ev_4958de2c6e2a5cd76659ee0dfcf8a301a343be45c6b8488fdf2fcc830f5645be`
  (pseudocode), `ev_b26fe84e473df031b500fca8f15a9b2873dc83d56c5d8da2960bf98232a2b173` (assembly).
- The fields' names (#1026): `ev_3a78816379a86b71dba69fecb6917d48062376828d58d9d4934db47d1b89c653`;
  `CWeaponPortalgun`'s datamap: `ev_272a3274b6d4c3f3206ca8ac45cb69a7d814836f1e3c28d3e88c6dfa882e46d9`;
  `CProp_Portal`'s is the datamap above.
- `InputNewLocation`: `ev_8c35b38c9ca8acddfcfad5416557d54c8b556b6e05f638f76cb525d1531bc2fc`.
- The vtable: `ev_d7e4ae7d59bf776f5352729a616890b6cbd7e735726594898aa7278fdb1ef26a`,
  `ev_2578db7d60f4b1fa1c91565565652b5baf01d0b43534ef252e2d4c73b84e32ae`; the virtual
  `ev_bcdd2f36f012712af60a09268c4bd0200613942381ec4ece102546589832838c` and its base
  `ev_82169c5053db4f36e7b8ddfa4071031159ff34808c5b61bda60d04c98e747c3b`.

## Confidence and limits

- **Observed** (static): the input's name, its parameter's format and that it ends in the
  virtual the shot's placement calls last.
- **Observed in the game** (Windows): see docs/recorded_partner.md, "The run's portals".
- **Linux:** `server.so` has the same input and the same four linkage fields, with the same
  names and types. The partner placed a portal on its linkage group's `prop_portal` in the
  game on Linux (#1029, above).
- A portal of the run's on a moving surface has its origin and angles relative to that
  surface in the demo (`m_vecOrigin` is the local origin); placed with them it would land
  elsewhere. None of the ten WR maps' partner portals checked so far is on one.

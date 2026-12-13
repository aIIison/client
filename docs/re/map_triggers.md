# Map triggers

The trigger view's map triggers, #429. Format: [README](README.md).

The view draws the map entities an entity rule is tied to, from their collision boxes, and
follows the rule's input back through the entities' outputs. Nothing is hooked: the engine
bridge walks the server's edicts at level start ([engine_events.md](engine_events.md#edicts-and-getbaseentity-slot-5)
for the edicts and `GetBaseEntity`, and for `entity_class_name`, `entity_target_name` and
`entity_abs_origin`) and reads each entity through the fields below
(`src/engine/engine_bridge.cpp: map_entities`, `src/engine/map_entities.cpp`).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/server.dll` (portal2) | `deb9fc303fdf4b0b0edcf58c4e1b17fbf20276f047728180f7ba7c8bf510f6b6` | image base `0x10000000` |
| Linux | `bin/linux32/server.so` (portal2) | `cf5326a75931256500afc870af767c5a4bf2fc9e41ced337171e1e13cd96b6f0` | #442; keeps the vtable symbols (`_ZTV…`), no function names |

The copy in `research/rea/bin/triggers-429/` was read with REA (Ghidra provider). The game
folder was only read. Evidence bundle: `research/rea/triggers-429.evidence.json`. The Linux
`server.so` was copied out of a native Linux install under WSL and read with IDA (idalib), #442.
The data maps' static parts (each field's type, name, offset and embedded map) are in the
file; their field lists are filled in at load, so the entries were found through their name
strings.

### `base_entity_get_data_desc_map_slot` (11)

- **Module:** `server.dll` (Windows), `server.so` (Linux)
- **Function:** `CBaseEntity::GetDataDescMap`, the virtual that returns the entity class's
  data map (`datamap_t`). CBaseEntity's own is `0x100dcb60`: it is a single
  `mov eax, 0x10724780` then `ret`, the address of CBaseEntity's data map.
- **Used by:** `EngineBridge::map_entities` (`call_virtual` on each entity), #429.
- **Signature (Windows):** n/a, a vtable slot: 11 (`+0x2c`) of CBaseEntity's vftable at
  `0x105ba804`.
- **Signature (Linux):** slot 12 (#442).
  - `_ZTV11CBaseEntity` is at `0xd5ed5c`, with entries from `0xd5ed64`.
  - Slot 12 is `0x73d910`, `mov eax, 0x11a7c20; ret`.
  - `0x11a7c20` is CBaseEntity's data map: its `dataClassName` at `+8` points at
    `"CBaseEntity"` (`0xd5b5a3`).
  - Slots 0 and 1 are the two destructors.
- **Matches:** n/a (a slot).
- **How found:** the string `"CBaseEntity"` is the class name in the data map at `0x10724780`
  (`className` at `+8`); the only code that loads that address as a return value is
  `0x100dcb60`, which sits in slot 11 of CBaseEntity's vftable. Its neighbours are the other
  data-map virtuals (`GetPredDescMap` style one-instruction getters).
- **Evidence:** `ev_842f3ff77143` (the getter and its vftable slot), `ev_533139074a27` (the
  data map: `0x94` fields at `0x10724cc4`, base map null).
- **Confidence:** `observed`.
- **Status:** `verified in game` (Windows): the hidden run of `tests/game/map_triggers.cfg` on
  `sp_a1_intro3` read 238 entities, and the outputs led to the triggers of three of the set's
  entity rules. Linux (#442, 2026-12-01: a hidden copy under WSL, a virtual X display,
  `-ip 127.0.0.1`, `tests/game/map_triggers.cfg` with longer waits) read the same 238 entities
  and 167 outputs, and tied 3 triggers to rules (36 others with "every trigger" on); the
  overview capture shows them in blue with their rules' names. One earlier run on the same build
  printed `0 tied` from the same state command; it didn't repeat.
- **Risks:** a game update that adds a virtual before it. A wrong slot calls the wrong virtual;
  the walk only reads what comes back through checked counts (`0 < count < 4096`), but a call
  into the wrong function can't be made safe, so the slot is re-checked with every update.

### Data maps (`datamap_t`, `typedescription_t`)

- **Module:** `server.dll`
- **Function:** the save/restore tables: `datamap_t` is `dataDesc` `+0`, `dataNumFields` `+4`,
  `dataClassName` `+8`, `baseMap` `+0xc`; each `typedescription_t` is `0x3c` bytes:
  `fieldType` `+0`, `fieldName` `+4`, `fieldOffset` `+8`, `pSaveRestoreOps` `+0x14`, `td`
  (an embedded field's data map) `+0x1c`. The public Source SDK 2013 `datamap.h` has the same
  order; the sizes are this build's.
- **Used by:** `src/engine/map_entities.cpp`, through `engine/interfaces/datamap.h`, #429.
- **Signature (Windows):** n/a (struct layout).
- **Signature (Linux):** n/a: the compiler lays the struct out as the game's does (#442).
  The order is the same, but `inputfunc_t` (a member function pointer at `+0x18`) is 8 bytes
  on GCC, so `td` moves to `+0x20` and the entry grows to `0x40`. `fieldType`, `fieldName`,
  `fieldOffset` and `pSaveRestoreOps` stay at `+0`, `+4`, `+8` and `+0x14`, and `datamap_t` is
  unchanged (`dataClassName` at `+8`). Read in CBaseEntity's fields:
  - `m_Collision`'s entry `0x11a62e0` (name `0xd5b39f`) has type 10, offset `0xf0` and `td`
    `0x1188a00` at `+0x20`. That is `CCollisionProperty`'s map, named `"CCollisionProperty"` at
    `+8`. The next entry starts `0x40` later.
- **Matches:** n/a.
- **How found:** CBaseEntity's map at `0x10724780` points at its fields at `0x10724cc4`; the
  `m_Collision` entry at `0x107257c8` is `0x3c` bytes after its neighbour, has type 10
  (`FIELD_EMBEDDED`), offset `0xe8` and `td` `0x1072bf4c` at `+0x1c` (the
  `CCollisionProperty` map).
- **Evidence:** `ev_533139074a27`, `ev_f79844b161f4`.
- **Confidence:** `observed`.
- **Status:** `verified in game` (Windows), through the reads above.
- **Risks:** an update that changes the struct. The walk caps its depth (32) and each count.

### Outputs (`m_OnUser1`, `CBaseEntityOutput`, `CEventAction`)

- **Module:** `server.dll`
- **Function:** an output field is told apart by its save/restore ops: every output uses the
  same ops object, so the client takes it from CBaseEntity's `m_OnUser1` field (offset `0x230`,
  ops at `+0x14` of its entry) and then takes any field with that ops pointer as an output.
  `CBaseEntityOutput::FireOutput` (`0x10115b10`) walks the action list at `+0x14` of the output;
  each `CEventAction` has the target name (`string_t`, a `const char*` here) at `+0`, the input
  name at `+4` and the next action at `+0x18`.
- **Used by:** `output_operations` and `read_map_entity` in `src/engine/map_entities.cpp`.
- **Signature (Windows):** n/a (layout).
- **Signature (Linux):** the same layout (#442).
  - `m_OnUser1`'s entry `0x11a7820` (name `0xd5c7a7`, external name `OnUser1`) has offset
    `0x244`.
  - `FireOutput` is `0x77dd90`, the one user of the developer message. It walks the list from
    `[this+0x14]` and steps by `[action+0x18]`, and prints the action's target `[action+0]`
    and input `[action+4]`. It also reads the caller's class name at `+0x68` and its name at
    `+0xd8`, the Linux `entity_class_name` and `entity_target_name`.
- **Matches:** n/a.
- **How found:** the developer message `"(%0.2f) output: (%s,%s) -> (%s,%s,%.1f)(%s)\n"` is used
  only by `FireOutput`; its arguments are the action's target and input (`[action+0]`,
  `[action+4]`), and the loop steps by `[action+0x18]` from `[this+0x14]`. `m_OnUser1` was found
  by its name string in CBaseEntity's data map (`0x100f20c2` loads the entry).
- **Evidence:** `ev_f611c0a2b9be` (FireOutput), `ev_bbefc989ab58` (`m_OnUser1`).
- **Confidence:** `observed`.
- **Status:** `verified in game` (Windows): on `sp_a1_intro3` the outputs led from the rules'
  targets (`door_0-proxy`, `room_1_portal_deactivate_rl`, `door_3-proxy`) to the triggers that
  send them.
- **Risks:** a field that shares the ops but isn't an output (none in this build). Each list is
  capped at 64 actions.

### `entity_collision_mins` (`0xe8 + 0x8`), `entity_collision_maxs` (`0xe8 + 0x14`)

- **Module:** `server.dll`
- **Function:** `CBaseEntity::m_Collision` (`CCollisionProperty`, embedded at `0xe8`) and its
  `m_vecMins` / `m_vecMaxs`, the box in the entity's own axes.
- **Used by:** `read_map_entity`.
- **Signature (Windows):** n/a (offsets).
- **Signature (Linux):** `0xf0 + 0x8` and `0xf0 + 0x14` (#442). `m_Collision`'s entry gives
  `0xf0`. `CCollisionProperty`'s map (`0x1188a00`) has `m_vecMins` at `0x8` (entry `0x1188740`)
  and `m_vecMaxs` at `0x14` (entry `0x1188780`), each type 3 (`FIELD_VECTOR`).
- **Matches:** n/a.
- **How found:** the `m_Collision` data-map entry gives `0xe8`; the `CCollisionProperty` send
  table built at `0x1011a62e` registers `"m_vecMins"` at `0x8` and `"m_vecMaxs"` at `0x14`.
- **Evidence:** `ev_f79844b161f4`, `ev_acef0b8d5c89`.
- **Confidence:** `observed`.
- **Status:** `verified in game` (Windows): the boxes read on `sp_a1_intro3` have sensible sizes
  (a 450 x 18 x 322 door trigger) and sit at the doors and rooms they belong to in the capture.
- **Risks:** an update moving the property. A box flat on any axis or over 32768 units is
  dropped, so a wrong offset draws nothing rather than nonsense, in most cases.

### `entity_abs_angles` (`0x1d8`)

- **Module:** `server.dll`
- **Function:** `CBaseEntity::m_angAbsRotation`, right after `m_vecAbsOrigin` (`0x1cc`). Only
  the yaw (`+4`) is used: a trigger brush turned about the vertical axis.
- **Used by:** `read_map_entity` (the box's centre and yaw).
- **Signature (Windows):** n/a (offset).
- **Signature (Linux):** `0x1e0` (#442): `m_angAbsRotation`'s data-map entry `0x11a6c20`
  (name `0xd5c4b0`) has type 3 and offset `0x1e0`. That is `0xc` after the Linux
  `entity_abs_origin` (`0x1d4`), as on Windows.
- **Matches:** n/a.
- **How found:** `CBaseEntity::GetAbsAngles`' inlined uses read `this+0x1d8` after the same
  dirty-flag check as the origin's `0x1cc`; the code at `0x100f0d96` copies both.
- **Evidence:** `ev_cc19e99b4ae7`.
- **Confidence:** `observed`.
- **Status:** `verified` (Windows, static).
- **Risks:** pitch and roll are ignored; a tilted trigger is drawn upright.

## Chapter setups (#402)

A single player chapter run starts with srconfigs' setups (betsrighter for chapters 2 to 9, the
crouch fly for chapter 9; SAR's `sar_give_betsrighter` and `sar_give_fly` were read for what
they change, nothing copied). `EngineBridge::give_chapter_setup` writes them on the server's
local player (`player_entity( 0 )`), finding both fields by name in its data map
(`field_offset` in `src/engine/map_entities.cpp`, through `GetDataDescMap` and
`typedescription_t` above). No offset is compiled in, and a field of another type isn't
written.

### `m_takedamage` (`FIELD_CHARACTER`) and `m_flGravity` (`FIELD_FLOAT`)

- **Module:** `server.dll` (Windows), `server.so` (Linux), `CBaseEntity`'s own data map.
- **Function:**
  - `m_takedamage` is the entity's damage mode: 0 is `DAMAGE_NO` (the public SDK's
    `shareddefs.h`), so the player takes no damage. That is betsrighter.
  - `m_flGravity` scales the entity's gravity: the smallest normal float (`FLT_MIN`) is the
    crouch fly's state.
- **Used by:** `EngineBridge::give_chapter_setup` (#402), through the fullgame timer when the
  player spawns on the chapter's first map. That is a tick after the level starts: the spawn
  sets `m_takedamage` afresh, so a write at the level start is undone (seen in game).
- **Signature (Windows):** n/a (found by name).
  - `CBaseEntity`'s data map is built by code at load (`0x100ef130`).
  - `m_takedamage`'s entry is at `0x10725444`: name `0x105bb608`, offset `0x22a`, type from `ecx`.
  - `m_flGravity`'s entry is at `0x10725d68`: name `0x105bb398`, offset `0x304`, type from `ebx`.
  - The same function sets `ebx = 1` at its start (`0x100ef132`) and `ecx = 8` (`0x100ef490`).
- **Signature (Linux):** n/a (found by name).
  - `m_takedamage`'s entry is at `0x11a5f20`: type 8, name `0xd5c21d`, offset `0x23e`.
  - `m_flGravity`'s entry is at `0x11a68e0`: type 1, name `0xd5c415`, offset `0x318`.
  - Both are in `CBaseEntity`'s field array (`0x11a5720`, `0x40` bytes an entry).
- **How found:** each name string has one reference, its data-map entry; read with IDA (idalib)
  on the copies in the table above.
- **Confidence:** `observed`.
- **Status:** `verified in game` on Windows (`tests/game/chapter_betsrighter.ps1`): with
  betsrighter, a hit of 1000 leaves the player alive; without it, the same hit kills and the
  level reloads.
- **Risks:** an update that renames a field or changes its type: then nothing is written, and
  the console says the setups couldn't be given.

## A player's own movement (#1118)

`EngineBridge::set_player_moves` turns a player's own movement off (0) or back on (1), for the
recorded partner, which places its player on the run every tick (#1108) and must not be moved by
the game's movement between placements. It writes the player's `m_flLaggedMovementValue`, found
by name in its data map (`write_float_field` in `src/engine/map_entities.cpp`, kept once found).
No offset is compiled in.

### `m_flLaggedMovementValue` (`FIELD_FLOAT`)

- **Module:** `server.dll` (Windows), `server.so` (Linux), `CBasePlayer`'s data map.
- **Function:** the scale of the game's movement for the player each tick (the public SDK's
  `CBasePlayer` names it): 1 is normal, 0 moves the player not at all, while triggers still touch
  it where it is placed.
- **Used by:** `EngineBridge::set_player_moves` (#1118), for the recorded partner (#1108).
- **Signature (Windows):** n/a (found by name). The data-map entry's fields are set at
  `0x1075cffc` (type 1, `FIELD_FLOAT`), `0x1075d000` (the name) and `0x1075d004` (offset
  `0xf48`). The same name and offset are `DT_BasePlayer`'s send prop (`SendPropFloat`, `0x101e9ce2`).
- **Signature (Linux):** n/a (found by name). The entry is at `0x11dbee0`: type 1, name
  `0xdcebc8`, offset `0xf60`. The name's other reference (`0x93dfa4`) is the send prop's code.
- **How found:** the name string's references. Windows from the p2decompiled Ghidra output of the
  `server.dll` above; Linux by reading the data-map entry in the `server.so` above with a script
  (ELF program headers to map the name's address, then its pointers).
- **Confidence:** `observed` (static). In game: checked by #1108's partner runs.
- **Risks:** an update that renames the field or changes its type: then nothing is written and
  the partner keeps its own movement.

## Placing a player (#1120)

`EngineBridge::place_player` puts a player at a position with a velocity, for the recorded
partner's placement every tick (#1108). `CBaseEntity::Teleport` (`teleport`) also resets the
entity's interpolation, so the player stands still on screen for about two ticks after each one;
these two functions only set the fields, as VScript's `SetAbsOrigin` and `SetVelocity` do. Angles
still go through `teleport` with no position, which is what VScript's `SetAngles` does
(`ScriptSetAngles`: Teleport( null, &angles, null ), Windows `0x100dd680`).

### `CBaseEntity::SetAbsOrigin( const Vector& )` and `CBaseEntity::SetAbsVelocity( const Vector& )`

- **Module:** `server.dll` (Windows, sha256 `deb9fc30…`), `server.so` (Linux, sha256 `cf5326a7…`).
- **Function:** SetAbsOrigin compares, marks the transform dirty, stores the absolute origin,
  updates the coordinate frame and, relative to any parent, the networked local origin (with the
  network state changes), then the touch links. SetAbsVelocity stores the absolute velocity and,
  relative to any parent, the networked local velocity.
- **Used by:** `EngineBridge::place_player` (#1120).
- **Signature (Windows):** SetAbsOrigin `0x100ec610`:
  `55 8B EC 83 EC 3C 56 57 8B F1 E8 ? ? ? ? 8B 7D`; SetAbsVelocity `0x100e9ca0`:
  `55 8B EC 83 EC 18 56 57 8B 7D ? F3 0F 10 07`. Both `__thiscall`.
- **Signature (Linux):** SetAbsOrigin `0x74d530`:
  `55 57 56 53 83 EC 78 8B 9C 24 ? ? ? ? 8B B4 24 ? ? ? ? 53 E8 ? ? ? ? F3 0F 10 06`;
  SetAbsVelocity `0x74afb0`: `57 56 53 83 EC 30 8B 5C 24 ? 8B 74 24 ? F3 0F 10 06`. Both cdecl
  with `this` first.
- **How found:** `CBaseEntity`'s VScript description registers `SetAbsOrigin` (binding
  `SetAbsOrigin`) and `SetVelocity` (binding `SetAbsVelocity`) with their function pointers. On
  Windows they are named in the p2decompiled Ghidra output; on Linux the strings `SetAbsOrigin`
  (`0xd5bb29`) and `SetAbsVelocity` (`0xd5bbd9`) lead into the description's setup function
  (`0x752e30`), whose entries store the pointers above. Decompiled on both, the two have the same
  shape (fields `+0x1cc`/`+0x1d4` and `+0x16c`/`+0x174` on Windows, 8 bytes later on Linux). The
  signatures are unique (IDA's signature maker on each binary).
- **Confidence:** `observed` (static). In game: checked by #1108's partner runs.
- **Risks:** a build where either isn't found: `place_player` refuses, `p2sr_status` says so and
  the partner is placed by teleports.

## Crouch fly (#653)

`crouch_fly` fires when a player starts to crouch fly: the game counts them as in a funnel's beam,
but they hold no beam, so they float without being carried. `EngineBridge::sample_crouch_fly`
reads two fields of both server players once per server tick and reports the step into that state
(`CrouchFlyTracker`). Nothing is hooked or scanned.

### `m_PortalLocal.m_hTractorBeam` (`FIELD_EHANDLE`) and the count after it

- **Module:** `server.dll` (Windows), `server.so` (Linux), `CPortal_Player`'s data map.
- **Function:**
  - `m_hTractorBeam` is the beam that carries the player; `0xffffffff` for none.
  - The `int` right after it (`+4`) counts the beams the player touches. It has no data map entry.
  - Entering a beam sets the handle and adds one. Leaving the held beam clears the handle and takes
    one off; with a count left, the game looks for another beam the player is in and holds that.
  - So a crouch fly is a beam counted once too often: the player left every beam, but the count
    isn't 0, and their gravity stays off.
- **Used by:** `EngineBridge::sample_crouch_fly`. `m_PortalLocal` (`FIELD_EMBEDDED`, 10) and, in its
  own data map, `m_hTractorBeam` (13) are found by name (`embedded_field_offset`).
- **Signature (Windows):** n/a (found by name).
  - `m_PortalLocal` is at `0x13c4` (its entry is filled in at `0x10362a71`, its own map is
    `0x10796b1c`), the handle `0x188` into it: `0x154c`, and the count at `0x1550`.
  - Entering is `0x103709d0` (`inc` of the count at `0x10370afb`); leaving is `0x10370ba0` (the
    handle set to -1 at `0x10370c3e`, the count's `dec` at `0x10370c44`).
- **Signature (Linux):** n/a (found by name).
  - `m_PortalLocal` is at `0x13dc`; the handle is at `0x1564` and the count at `0x1568`.
  - The embedded map (`CPortalPlayerLocalData`) is `0x11ed2e0`, with the handle's entry at `0x11ed1e0`.
  - The count goes up at `0x57955e` and is set to 0 at `0x579980`; the handle is set to -1 at
    `0x57991d` and `0x579cba`.
- **How found:** the two name strings lead to the entries, the entries to the offsets, and the
  offsets to the functions above; disassembled from the copies in the table above.
- **Confidence:** `observed`.
- **Status:** `verified in game` on Windows (hidden run on `sp_a4_tb_intro`): the fields followed the
  player in and out of one and two funnels. The crouch fly itself couldn't be scripted, so a
  throwaway build counted one beam too many on entering; the game then cleared the handle on
  leaving, and the event fired once for each fly. Linux: read from the binary only.
- **Risks:** an update that puts another field after the handle: the count would be wrong. A renamed
  field turns the event off, and `p2sr_status` says so.

## Limits

- Only entities with an edict are seen. Server-only entities (`logic_relay`, `logic_auto`,
  most `logic_*`) have none, so a rule whose input comes through one of them shows only the
  entities on its side of the relay that have edicts.
- On `sp_a1_intro3` the "Drop Trigger" rule (`podium_collapse`, `EnableRefire`, an input of a
  `logic_relay`) shows nothing for this reason.
- The entities are read once per level, after the server's first frame (the level can start
  before it); a moving trigger is drawn where it started.
- A coop guest has no server and draws zones only.

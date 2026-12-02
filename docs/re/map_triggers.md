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
- **Used by:** `src/engine/map_entities.cpp` (`data_map` constants, `type_description_size`,
  `type_description_map`), #429.
- **Signature (Windows):** n/a (struct layout).
- **Signature (Linux):** `type_description_size = 0x40`, `type_description_map = 0x20` (#442).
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

## Limits

- Only entities with an edict are seen. Server-only entities (`logic_relay`, `logic_auto`,
  most `logic_*`) have none, so a rule whose input comes through one of them shows only the
  entities on its side of the relay that have edicts.
- On `sp_a1_intro3` the "Drop Trigger" rule (`podium_collapse`, `EnableRefire`, an input of a
  `logic_relay`) shows nothing for this reason.
- The entities are read once per level, after the server's first frame (the level can start
  before it); a moving trigger is drawn where it started.
- A coop guest has no server and draws zones only.

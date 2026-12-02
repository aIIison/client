# Server fixes: heavy entities, Steam logon, entity serials

Issue #547 ports three of SourceAutoRecord's server fixes: always sending heavy entities to a
coop partner, keeping a partner connected when Steam can't confirm their logon, and entity slot
serials kept off EHM or set on purpose (custom EHM). SAR was read as a reference only; the hooks
below were found in REA and the code is our own (`src/fixes/heavy_entities.cpp`,
`steam_logon.cpp`, `entity_serials.cpp`). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/server.dll` | `deb9fc303fdf4b0b0edcf58c4e1b17fbf20276f047728180f7ba7c8bf510f6b6` | build 23973718, image base `0x10000000`; a copy in `research/rea/bin/server-fixes-547/` opened in REA (Ghidra) |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | image base `0x10000000`; a copy in the same folder opened in REA (Ghidra) |

Linux: none yet. The port is #556; until then the four rows are unavailable on Linux and
`p2sr_status` says so.

REA evidence: `research/rea/server_fixes-547.json` (the engine session's records). The
server.dll Evidence IDs below come from the same investigation's earlier session and are cited
by prefix. Match counts come from a byte scan of the copied files, each hit then opened in REA
(README, "Byte scans").

---

## What each fix does

- **send_heavy_entities.** Each tick, the server asks every networked entity whether a client
  can see it (`CServerNetworkProperty::IsInPVS`) and only sends the ones that answer yes. A
  coop partner who turns around then receives every dynamic prop, its bone followers and the
  portal bumpers at once, and the game stalls. While this game hosts coop (its player is blue,
  Atlas), a fully networked entity of those three classes answers yes without the test, so it is
  always sent. Every other entity takes the game's test, and single player is left alone. The
  row is always on (allowed, no Settings row); the coop role comes from the frame's game state.
- **keep_steam_logon.** When Steam reports that it couldn't confirm a player's logon (not
  logged on, connection lost or failed) the host drops the player with "No Steam logon", and
  the guest's own game disconnects on the same reasons. With the row on, both answers are
  ignored for reasons 3, 11 and 12, and for 13 (Steam's answer timed out); every other deny
  (a ban, a VAC failure, a duplicate logon) still drops.
- **prevent_ehm / custom_ehm.** Every entity slot carries a 15-bit serial that goes up by one
  each time the slot's entity is removed. A handle with serial 16384 (bit 14) is misread by the
  game as a different kind of handle: entity handle misinterpretation, EHM. prevent_ehm stores
  16384 at the removal that would reach 16383 → 16384, so the slot skips it. custom_ehm, a
  practice tool, stores the requested serial less one, so the slot ends at exactly that serial
  after the game's own increment.

---

### network_property_in_pvs

- **Module:** `server.dll` (Windows), `server.so` (Linux)
- **Function:** `CServerNetworkProperty::IsInPVS(const CCheckTransmitInfo*)`, thiscall with one
  argument (`ret 4`), returns bool. `0x102453f0` (RVA `0x2453f0`).
- **Used by:** `src/fixes/heavy_entities.cpp` (detour), #547.
- **Signature (Windows):** `55 8B EC 51 53 8B 5D 08 56 57 33 FF 89 4D FC 66 39 79 1A 75 ? 3B BB 10 20 00 00 0F 8D`;
  the prologue `55 8B EC 51 53` is 5 bytes (`network_property_in_pvs_prologue = 5`), no relative
  instruction in it.
- **Signature (Linux):** none yet, port issue #556.
- **Matches:** 1 in the analysed server.dll.
- **How found:** the PVS test reads the property's `areanum2` (`+0x1a`) and compares the
  transmit info's networked area count (`+0x2010`), then walks `clustercount` (`+0x12`) and the
  clusters (`+0x14`), falling back to the headnode (`+0x10`). Its only caller is the server's
  transmit check (`0x101706e0`), which passes `edict + 8` (the networkable) in ECX after testing
  the edict's flags (FULL `0x4`, ALWAYS `0x8`, DONTSEND `0x10`, PVSCHECK `0x20`; edict stride 16).
- **Evidence:** analyze_function `ev_a2396f90a143`, the caller `ev_725fdf88…`, its assembly
  `ev_10e2a13d…`.
- **Confidence:** observed.
- **Status:** verified (static); the game test shows it taking effect (see below).
- **Risks:** a game update moves it: the row fails closed and heavy entities are sent as the
  game has it.

### network_property_edict

- **Module:** `server.dll`
- **Function:** the property's `CBaseEdict*` member, at `+0xc` (`network_property_edict = 0xc`).
- **Used by:** `heavy_entities.cpp`: reads the edict's flags (`FL_EDICT_FULL`) and its
  `m_pUnk` (`sdk::edict_unknown_offset`), then the base entity and class name through the
  engine's existing `server_unknown_get_base_entity_slot` and `entity_class_name`.
- **Signature:** n/a, an offset.
- **How found:** the transmit check sets ECX to the edict's networkable and IsInPVS's caller
  reads the edict back through `+0xc`; `NetworkParent` (`0x10245610`) reads the same layout.
- **Evidence:** `ev_725fdf88…`, `ev_10e2a13d…`.
- **Confidence:** observed.
- **Status:** verified (static).
- **Risks:** a layout change; the class name test then fails and nothing is skipped.

### entity_list_on_remove, entity_list_infos, entity_info_size, entity_info_serial

- **Module:** `server.dll`
- **Function:** `CGlobalEntityList::OnRemoveEntity(entity, handle)`, thiscall, `ret 8`,
  `0x1013c1b0` (RVA `0x13c1b0`). It is slot 1 of `CGlobalEntityList`'s vtable (`0x105d35ec`),
  and the address is stored only once, at `0x105d35f0`.
- **Used by:** `src/fixes/entity_serials.cpp` (vtable slot replaced through
  `Module::unique_slot`), #547.
- **Signature (Windows):** `55 8B EC 56 8B F1 8B 4D 08 8B 01 8B 50 14 FF D2 83 78 1C 00 74 ? 83 C8 FF 01 86 ? ? ? ? 01 86`.
  The entity info array starts at `list + 4` (`entity_list_infos`), each info is `0x18` bytes
  (`entity_info_size`) with the serial at `+4` (`entity_info_serial`).
- **Signature (Linux):** none yet, #556.
- **Matches:** 1.
- **How found:** RTTI: the type descriptor `.?AVCGlobalEntityList@@` (`0x10737b30`), its complete
  object locator (`0x106e2c60`) and the vtable after it; slot 0 is OnAddEntity (`0x1013c130`),
  slot 1 OnRemoveEntity. The base list's removal (`0x1013dac0`) takes the info at
  `this + 4 + slot * 24`, clears the entity's handle, calls OnRemoveEntity through `vtable + 4`
  with `(serial << 16) | slot`, and only then stores `(serial + 1) & 0x7fff`. So a serial
  written inside OnRemoveEntity is the one the game increments. The array spans `0x30000`
  bytes, 8192 slots; the handle's slot is its low 16 bits.
- **Evidence:** OnRemoveEntity `ev_c656183bbc24`, the removal's assembly `ev_c4f47634…`.
- **Confidence:** observed.
- **Status:** verified (static); the game test shows it taking effect.
- **Risks:** a game update: both rows fail closed and serials count as the game has them.

### steam_server_deny

- **Module:** `engine.dll`
- **Function:** the host's Steam deny helper on `CSteam3Server`, thiscall `(client, reason,
  text)`, `ret 0xc`, `0x1013c7e0` (RVA `0x13c7e0`). Reasons 3, 11 and 12 drop the client with
  "No Steam logon" (unless the server's `+0xac` is 1), 13 with "Client timed out"; 14 only
  prints a message.
- **Used by:** `src/fixes/steam_logon.cpp` (detour), #547.
- **Signature (Windows):** `55 8B EC 83 EC 08 53 56 57 8B F1 E8 ? ? ? ? 8B 7D 10 83 F8 02 0F 94 C3 84 DB 74 ? 57 68`;
  prologue 6 bytes (`steam_server_deny_prologue`), before the relative call.
- **Signature (Linux):** none yet, #556.
- **Matches:** 1.
- **How found:** the string `No Steam logon\n` (`0x103790c8`) has two uses. This helper is one;
  its callers are the GSClientKick (`0x1013d660`) and GSClientDeny (`0x1013d6a0`) callback
  handlers. The other use (`0x101e68c0`) only classifies a disconnect's text on the client and
  drops nothing. The engine's strings name only the GSClientApprove, GSClientDeny and
  GSClientKick callbacks, so there is no separate auth ticket answer to hook.
- **Evidence:** the string's xrefs `ev_490c217a…`, the helper `ev_63ea4c25…`, its callers
  `ev_e06caf53…`, `ev_0871dc75…`, `ev_e7178c15…`, the other use `ev_8eea0769…`.
- **Confidence:** observed.
- **Status:** verified (static); the hook installs in game. Not seen taking effect: that needs a
  second player and a real Steam failure.
- **Risks:** a game update: the row fails closed and a failed logon drops the player as before.

### steam_client_deny_callback, xref_steam_client_deny_vtable, steam_callback_run_slot

- **Module:** `engine.dll`
- **Function:** the guest's `CSteam3Client` handler for the server deny callback (`0x1009f790`);
  its reason is at `param + 0xc`, and 3, 11 and 12 disconnect the player's own game. Its prologue
  starts with a relative call, so it can't be detoured. Instead the hook replaces `Run(param)`
  (slot 1) of the callback object's vtable (`0x10363194`), which belongs to this one callback
  type.
- **Used by:** `steam_logon.cpp` (vtable slot), #547.
- **Signature (Windows):** `C7 00 ? ? ? ? 89 58 0C 89 58 10 3B F3 74 ? B9 ? ? ? ? 85 C9 74 ? 6A 71`
  at the constructor code that stores the vtable (`0x1009fc22`); the vtable address is at
  `+2` (`xref_steam_client_deny_vtable`). `6A 71` pushes the callback id 113. Slot 0 is the
  three-argument `Run`, slot 1 `Run(param)` (`steam_callback_run_slot = 1`), slot 2 the size
  `0x10`.
- **Signature (Linux):** none yet, #556.
- **Matches:** 1. The vtable address is stored once (`0x1009fc24`).
- **How found:** the handler's xrefs lead to its callback object's vtable and to the one
  constructor that stores it. The code checks that the vtable lies inside engine.dll before
  replacing the slot.
- **Evidence:** the handler `ev_36da5668…`, the vtable's xrefs `ev_c711b8fe…`.
- **Confidence:** observed; that `Run(param)` is the slot steam_api calls for a plain callback is
  inferred from the slot layout shared by every callback in the module (`0x1013d3a0`).
- **Status:** verified (static); the hook installs in game. Not seen taking effect (as above).
- **Risks:** a game update: the row fails closed.

### The game test

`tests/game/server_fixes.cfg` (one hidden run, Windows): `p2sr_status` lists none of the four
rows as unavailable; `sp_a1_intro3` (single player) sends no heavy entity without a PVS test; the Set slot serial action (slot 0, serial 16384) and `p2sr_slot_serial 1
16383` each log their custom serial at the restart's removal; then with `prevent_ehm` on, the
next restart logs slot 1 skipping 16384; then splitscreen coop on `mp_coop_doors` (this game
hosts, so blue is local) logs a heavy entity sent without a PVS test.

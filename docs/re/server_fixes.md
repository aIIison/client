# Server fixes: heavy entities, Steam logon, entity serials, funnel beams

Issue #547 ports three of SourceAutoRecord's server fixes: always sending heavy entities to a
coop partner, keeping a partner connected when Steam can't confirm their logon, and entity slot
serials kept off EHM or set on purpose (custom EHM). SAR was read as a reference only; the hooks
below were found in REA and the code is our own (`src/fixes/fps/heavy_entities.cpp`,
`steam_logon.cpp`, `entity_serials.cpp`; the first two's places in the game are declared in
`src/source_sdk/server/network_property.h` and `src/source_sdk/engine/steam3.h`). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/server.dll` | `deb9fc303fdf4b0b0edcf58c4e1b17fbf20276f047728180f7ba7c8bf510f6b6` | build 23973718, image base `0x10000000`; a copy in `research/rea/bin/server-fixes-547/` opened in REA (Ghidra) |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | image base `0x10000000`; a copy in the same folder opened in REA (Ghidra) |

| Linux | `portal2/bin/linux32/server.so` | `cf5326a75931256500afc870af767c5a4bf2fc9e41ced337171e1e13cd96b6f0` | #556 |
| Linux | `bin/linux32/engine.so` | `3bdd4bf75ed7e03e7795dc0ad12128ad7549852b5f15053e9d54a164df74a199` | #556 |

Linux (#556): found with IDA (idalib) on copies of the Linux binaries, as in
`docs/re/fixes.md` ("Linux"): the REA host here reads only PE files, so the Linux evidence is the
addresses and bytes below. Each Linux signature matches once in its module (IDA byte scan). Both
modules are GCC builds: member functions are cdecl with `this` first. That changes two things
beyond the bytes:
- `CBaseHandle` has a user-written copy constructor, so GCC (the Itanium C++ ABI) passes it to
  `OnRemoveEntity` as a hidden pointer to a copy the caller made, where MSVC passes the 32-bit
  value itself. The hook takes `CBaseHandle`, a class of the same shape, so each compiler
  passes it as the game's own build does (`src/fixes/stability/entity_serials.h`).
- GCC keeps overloaded virtuals in declaration order and MSVC reverses them, so a Steam
  callback's `Run( param )` is slot 0 on Linux and 1 on Windows, as in
  `src/source_sdk/steam/steam_api.h`.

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
  ignored for reasons 11 and 12 (the server's Steam connection lost or failed) and for 13
  (Steam's answer timed out); every other deny (not logged on, a ban, a VAC failure, a
  duplicate logon) still drops. Reason 3, not logged on, was kept until #1015: the speedrun
  moderators can't allow anything that could help a copy without a valid Steam logon.
- **prevent_ehm / custom_ehm.** Every entity slot carries a 15-bit serial that goes up by one
  each time the slot's entity is removed. A handle with serial 16384 (bit 14) is misread by the
  game as a different kind of handle: entity handle misinterpretation, EHM. prevent_ehm stores
  16384 at the removal that would reach 16383 → 16384, so the slot skips it. custom_ehm, a
  practice tool, stores the requested serial less one, so the slot ends at exactly that serial
  after the game's own increment.
- **keep_funnel_beams** (#2483). A funnel is two entities for the client: its beam
  (`CProjectedTractorBeamEntity`), a point at the emitter or portal, and its trigger
  (`CTrigger_TractorBeam`), a box as long as the funnel, owned by the beam. When the client gets
  the trigger it reads the beam's force and direction without testing the owner, so a trigger
  without its beam is an access violation. The beam marks itself as always sent when it is
  projected, but doesn't override `UpdateTransmitState`: a loaded save works that out again with
  the base entity's, and from then on the beam is sent only while its point is in view. The row
  makes the beam's own answer "always", as on a fresh map.

---

### CServerNetworkProperty::IsInPVS

- **Module:** `server.dll` (Windows), `server.so` (Linux)
- **Function:** `CServerNetworkProperty::IsInPVS(const CCheckTransmitInfo*)`, thiscall with one
  argument (`ret 4`), returns bool. `0x102453f0` (RVA `0x2453f0`).
- **Used by:** `src/fixes/fps/heavy_entities.cpp` (detour), #547.
- **Signature (Windows):** `55 8B EC 51 53 8B 5D 08 56 57 33 FF 89`;
  the prologue `55 8B EC 51 53` is 5 bytes, no relative
  instruction in it.
- **Signature (Linux):** `55 57 56 53 31 DB 83 EC 0C 8B 74 24 20 8B 7C 24 24 66`, `server.so`
  `0xa84690`, cdecl `( this, info )`. The same `+0x1a` test and `+0x2010` read come right after
  it. Prologue 6 bytes (`push ebp; push edi; push esi; push ebx; xor ebx, ebx`), no
  relative instruction.
- **Matches:** 1 in the analysed server.dll; 1 in `server.so`.
- **How found (Linux):** the `+0x2010` operand (`10 20 00 00`) in a function that also reads
  `+0x1a`. Its callers are both in the transmit check (`0x8043b0`): the entity itself and, in
  the parent walk, each parent.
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

### CServerNetworkProperty::m_pPev

- **Module:** `server.dll`, `server.so`
- **Function:** the property's `CBaseEdict*` member, at `+0xc` (`CServerNetworkProperty::m_pPev = 0xc`) on both.
- **Used by:** `heavy_entities.cpp`: reads the edict's flags (`FL_EDICT_FULL`) and its
  `m_pUnk` (`sdk::edict_t::m_pUnk`), then the base entity and class name through the
  `IServerUnknown::GetBaseEntity` and `m_iClassname`
  ([entity_fields.md](entity_fields.md)).
- **Signature:** n/a, an offset.
- **How found:** the transmit check sets ECX to the edict's networkable and IsInPVS's caller
  reads the edict back through `+0xc`; `NetworkParent` (`0x10245610`) reads the same layout.
  Linux: the transmit check's parent walk reads the parent property's edict at `+0xc` and turns
  it back into an edict index.
- **Evidence:** `ev_725fdf88…`, `ev_10e2a13d…`.
- **Confidence:** observed.
- **Status:** verified (static).
- **Risks:** a layout change; the class name test then fails and nothing is skipped.

### CGlobalEntityList::OnRemoveEntity, CBaseEntityList::m_EntPtrArray, sizeof( CEntInfo ), CEntInfo::m_SerialNumber

- **Declared in:** `src/source_sdk/server/entity_list.h`.
- **Module:** `server.dll`, `server.so` (Linux)
- **Function:** `CGlobalEntityList::OnRemoveEntity(entity, handle)`, thiscall, `ret 8`,
  `0x1013c1b0` (RVA `0x13c1b0`). It is slot 1 of `CGlobalEntityList`'s vtable (`0x105d35ec`),
  and the address is stored only once, at `0x105d35f0`.
- **Used by:** `src/fixes/stability/entity_serials.cpp` (vtable slot replaced through
  `Module::unique_slot`), #547.
- **Signature (Windows):** `55 8B EC 56 8B F1 8B 4D 08 8B 01 8B 50 14`.
  The entity info array starts at `list + 4` (`CBaseEntityList::m_EntPtrArray`), each info is `0x18` bytes
  (`sizeof( CEntInfo )`) with the serial at `+4` (`CEntInfo::m_SerialNumber`).
- **Signature (Linux):** `53 83 EC 08 8B 44 24 14 8B 5C 24 10 8B 10 8B 52 18`, `server.so`
  `0x7ac6f0`. It is slot 1 of `CGlobalEntityList`'s vtable (`0xd73efc`, typeinfo
  name `17CGlobalEntityList`; slot 0 is OnAddEntity `0x7ac650`), stored once (`0xd73f00`). The
  list's constructor (`0x4ca870`) lays out the same array: entries from `+4`, `0x18` bytes, the
  serial at `+4`, up to `+0x30004`. The removal (`0x4cab00`) builds `( serial << 16 ) | slot` in
  a stack slot, calls OnRemoveEntity through `vtable + 4` with that slot's address
  (`lea eax, [esp + ...]; push eax; push entity; push list`), and then stores
  `( serial + 1 ) & 0x7fff`.
- **Matches:** 1; 1 in `server.so`.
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

### CProjectedTractorBeamEntity's UpdateTransmitState, IServerUnknown::GetNetworkable

- **Declared in:** `src/source_sdk/server/projected_tractor_beam.h` (the class),
  `src/source_sdk/server/entities.h` (`CBaseEntity::UpdateTransmitState`, `GetNetworkable`).
- **Module:** `server.dll` (`012cfbc85e21...`, build 27196539); the crash is in `client.dll`.
- **Function:** slot 21 of the beam's vtable (`0x10698544`), which holds the base entity's
  `0x100e11c0`: it sets the edict to DONTSEND (`0x10`), ALWAYS (`0x8`) or PVSCHECK (`0x20`) through
  `0x100e1170` and returns the edict's flags. Slot 4 is `GetNetworkable`, the entity's
  `CServerNetworkProperty`.
- **Used by:** `src/fixes/stability/funnel_beams.cpp` (vtable slot replaced), #2483.
- **Signature:** none; the vtable is found by its class name (RTTI), and only the beam's own entry
  is replaced.
- **How found:** from two crash dumps of `sp_a4_finale3`, both at `client.dll` `+0x3af7ad`. That
  function (`+0x3af730`) is in the vtable whose data map names `CTrigger_TractorBeam`; it makes the
  trigger's motion controller and then calls the owner `+0x4c320` returns, which reads
  `m_hOwnerEntity` (`+0x140`) and is null. On the server, the beam's projection (`0x103f8ac0`)
  makes the trigger (`0x103f88f0`, `trigger_tractorbeam`) and ends with the edict set to ALWAYS
  (`0x8`). `ShouldTransmit` (slot 20, `0x100e12b0`) calls slot 21 when the state is stale.
- **Seen in game:** `cl_find_ent tractor` lists the beam everywhere on a fresh map, and after a
  loaded save only where it is in view. The map's visibility data gives the places that see the
  trigger but not the beam's point; those a player gets to are around the gel pipe
  (`-960 120 -192`). Going there after a load crashes the game, without the client's fixes
  (`-p2sr_safe`) too, and no longer with the row on.
- **Evidence:** the trigger's creation `ev_58e2d6214d66`, the projection `ev_6f5639404e7f`, the
  beam's and base `SetTransmit` `ev_26ddfd2e8967`, `ev_68e707104ba4`.
- **Confidence:** observed.
- **Status:** verified in game on Windows (`tests/game/funnel_beams.cfg`). Linux:
  `unverified: needs the Linux binaries`; the slots are one later there, as for the class's other
  functions, and the same test shows it.
- **Risks:** a game update that moves the slot. The row fails closed when the class isn't found.

### CSteam3Server::DropDenied

- **Module:** `engine.dll`, `engine.so` (Linux)
- **Function:** the host's Steam deny helper on `CSteam3Server`, thiscall `(client, reason,
  text)`, `ret 0xc`, `0x1013c7e0` (RVA `0x13c7e0`). Reasons 3, 11 and 12 drop the client with
  "No Steam logon" (unless the server's `+0xac` is 1), 13 with "Client timed out"; 14 only
  prints a message.
- **Used by:** `src/fixes/stability/steam_logon.cpp` (detour), #547.
- **Signature (Windows):** `55 8B EC 83 EC 08 53 56 57 8B F1 E8 ? ? ? ? 8B`;
  prologue 6 bytes, before the relative call. The name is ours.
- **Signature (Linux):** `55 57 56 53 83 EC 2C 8B 7C 24 40 8B 74 24 44 8B`, `engine.so`
  `0x56f5d0`, cdecl `( this, client, reason, text )`. Prologue 7 bytes (`push ebp; push
  edi; push esi; push ebx; sub esp, 0x2c`), before the relative call. The server's flag the
  "No Steam logon" cases test is at `+0xc8` here.
- **Matches:** 1; 1 in `engine.so`.
- **How found (Linux):** `No Steam logon
` (`0x7b04f1`) is used here and in `0x5242e0` (the
  client's disconnect text check); `Steam deny %s
` (`0x7b79c3`) only here. Its callers are
  `0x56f8f0` and `0x56f940`, the kick and deny handlers.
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

### CSteam3ClientDenyCallback: its table and Run

- **Module:** `engine.dll`, `engine.so` (Linux)
- **Function:** the guest's `CSteam3Client` handler for the server deny callback (`0x1009f790`);
  its reason is at `param + 0xc`, and 3, 11 and 12 disconnect the player's own game. Its prologue
  starts with a relative call, so it can't be detoured. Instead the hook replaces `Run(param)`
  (slot 1) of the callback object's vtable (`0x10363194`), which belongs to this one callback
  type.
- **Used by:** `steam_logon.cpp` (vtable slot), #547.
- **Signature (Windows):** `? ? ? ? 89 58 0C 89 58 10 3B F3 74 ? B9 ? ? ? ? 85 C9 74 ? 6A`
  at the constructor code that stores the vtable (`0x1009fc24`); the vtable address is at
  its start. Its last byte starts the push of the callback id 113. Slot 0 is the
  three-argument `Run`, slot 1 `Run(param)`, slot 2 the size
  `0x10`.
- **Signature (Linux):** `5C ? ? ? ? C7 43 68 00 00 00 00 C7 43`, `engine.so`
  `0x3c6044` in CSteam3Client's constructor (`0x3c6020`): it stores the callback's vtable
  (`0x777bc8`, operand at `+1`), the handler (`0x3c5b20`, at `+0x6c`) and registers callback
  113. Slot 0 (`0x3c6490`) calls the handler with the param,
  slot 1 (`0x3c6a70`) is the three-argument `Run`, which forwards to slot 0, and slot 2
  returns the size `0x10`. The handler reads the reason at `param + 0xc`, as on Windows.
- **Matches:** 1. The vtable address is stored once (`0x1009fc24`). Linux: 1; the vtable
  address is stored once (`0x3c6042`).
- **How found (Linux):** the vtable through its typeinfo name
  `9CCallbackI13CSteam3Client22ClientGameServerDeny_tLb0EE` (`0x777900`).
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

Linux (#556): the same script, one hidden run under Xvfb, passes with the same results: all four
rows install, slot 0 and slot 1 log their custom serials (16384 and 16383) at the restart's
removal, prevent_ehm logs slot 1 going to 16385, and the coop part logs a heavy entity sent
without a PVS test. That also shows the handle arrives right through GCC's hidden pointer: each
custom serial landed on the slot it was asked for. keep_steam_logon installs; as on Windows,
seeing it take effect needs a real Steam failure.

# The portal gun's view model (#546)

What `no_weapon_sway`, `no_viewmodel_shadow` and `fix_viewmodel` rely on. SourceAutoRecord has
options for all three; it was read for what they do, not for code. Everything below was found in
the shipped binaries.

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/client.dll` (`portal2/bin/client.dll`) | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | copy in `research/rea/bin/viewmodel-546/` |
| Windows | `portal2/bin/server.dll` | `deb9fc303fdf4b0b0edcf58c4e1b17fbf20276f047728180f7ba7c8bf510f6b6` | copy in `research/rea/bin/viewmodel-546/` |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | for the model info slot |
| Linux | `client.so`, `server.so` | n/a | not analysed; port issue #552 |

REA evidence is in `research/rea/viewmodel-546.evidence.json` (the bundle also holds other
agents' records from the shared REA server; the IDs below are this note's).

### `view_model_lag`, `view_model_lag_return` (`no_weapon_sway`)

- **Module:** `client.dll` (Windows), `client.so` (Linux).
- **Function:** the client view model's lag: each frame, the view model's position is pulled back
  along the direction the view last faced, so the gun trails the view as it turns. A `thiscall`
  with three pointer arguments (the position, the angles and the view's angles) that it changes in
  place and nothing else; it returns with `ret 0xc`. `0x100512d0` (RVA `0x512d0`).
- **Used by:** `src/fixes/viewmodel_sway.cpp` (`ViewmodelSway`), #546.
- **Signature (Windows):** `53 8B DC 83 EC 08 83 E4 F0 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC 83 EC
  1C 56 6A 00 6A 00 8D 45 F4 8B F1 8B 4B 0C 50 51 E8 ? ? ? ? 8B 15 ? ? ? ? F3 0F 10 42 10 83 C4 10
  0F 2E 05 ? ? ? ? 9F F6 C4 44 0F 8B ? ? ? ? F3 0F 10 6D F8 F3 0F 10 75 FC F3 0F 5C AE BC 0D 00 00`.
  `view_model_lag_return = C2 0C 00` is written over the first three bytes (`push ebx; mov ebx,
  esp`, two whole instructions at the entry, which nothing jumps into), so the function returns at
  once with its arguments as they came.
- **Signature (Linux):** none yet, port issue #552.
- **Matches:** 1 in the Windows copy (byte scan, the hit opened in REA).
- **How found:** the string search for `wpn_sway` finds the two client variables
  `cl_wpn_sway_interp` and `cl_wpn_sway_scale`; the function that reads both is the lag. Its two
  references are a vtable slot and a data table: it is only called virtually.
- **Evidence:** `6c711548a029` (search_strings), `1196d710f34c` (xrefs), `03fd131dc836`
  (procedure_assembly), `7053b70a5f4e` (read_bytes of the entry).
- **Confidence:** `observed` (the code and its `ret 0xc`), `inferred` that leaving the arguments as
  they came is the stock "no lag" result (the function only adds an offset to them).
- **Status:** `verified in game` (Windows): the hidden game test (`tests/game/viewmodel.cfg`)
  writes and removes the patch with the row (the client logs both), and the game runs on. The
  frames it captured don't show the gun (see the test file), so the look itself is not shown.
- **Risks:** a game update moves the function: the signature misses, the row stays unavailable
  and says why. The patch is a verified `BytePatch`: if other bytes are there, nothing is written.

### `shadow_add_to_receiver`, `shadow_add_to_receiver_prologue`, `renderable_get_model_slot` (`no_viewmodel_shadow`)

- **Module:** `client.dll` (Windows), `client.so` (Linux).
- **Function:** the client shadow manager's add-a-shadow-to-a-receiver: arguments the shadow's
  16-bit handle, the receiving renderable and its receiver type (2 is a studio model, as in the
  public SDK's `ShadowReceiver_t`). It finds the shadow's entry (`0x114` bytes each, the array at
  `this + 0x2c`) and hands the receiver to the shadow's projection. `0x100f1230` (RVA `0xf1230`).
- **Used by:** `src/fixes/viewmodel_shadow.cpp` (`ViewmodelShadow`), #546.
- **Signature (Windows):** `55 8B EC 51 53 56 57 0F B7 7D 08 69 FF 14 01 00 00 03 79 2C`.
  `shadow_add_to_receiver_prologue = 7` (`push ebp; mov ebp, esp; push ecx; push ebx; push esi;
  push edi`), the bytes the detour moves. `renderable_get_model_slot = 8`: the receiver's
  `GetModel` in its `IClientRenderable` vtable.
- **Signature (Linux):** none yet, port issue #552.
- **Matches:** 1 in the Windows copy (byte scan, the hit opened in REA).
- **How found:** from the shadow manager's receiver code: the function that indexes the shadow
  array by a 16-bit handle and passes a renderable and a type on; its pseudocode shows the
  `0x114` stride and the type argument.
- **Evidence:** `7094461fa9b3` (procedure_pseudo_code), `9587b075dc91` (procedure_assembly).
- **Confidence:** `observed` (layout, prologue), `inferred` (slot 8 from the receiver's vtable use).
- **Status:** `verified in game` (Windows): with the row on, the hidden game test logs a refused
  shadow, which the hook only does when the receiver's model name, read through slot 8 and the
  model info's `GetModelName`, is `models/weapons/v_portalgun.mdl`.
- **Risks:** as above; a detour is only installed while the row is on, and is taken out again
  when it goes off (a hook another tool put over it stays, and so does the trampoline).

### `model_info_get_model_name_slot` (`engine_signatures.h`)

- **Module:** `engine.dll` (Windows), `engine.so` (Linux).
- **Function:** `IVModelInfoClient::GetModelName( const model_t* )`, the slot after
  `GetModelIndex` in the client model info's vtable: 3 on Windows, 4 on Linux (the Linux vtable has
  one more slot before it, as for `model_info_get_model_index_slot`, 2 and 3).
- **Used by:** `src/fixes/viewmodel_shadow.cpp` (the receiver's model name), #546.
- **Signature:** n/a, a slot index.
- **How found:** the client model info's vtable (`0x10355530` on Windows) read slot by slot; the
  slot after `GetModelIndex` forwards to the model loader's name lookup.
- **Evidence:** `219135f7fdb4` (read_bytes of the vtable), `040e7b562b80` (the slot bodies),
  `9e6f8159863f` (xrefs).
- **Confidence:** `observed` on Windows; the Linux slot is `inferred` from the index slot's
  offset by one: `unverified: needs the Linux binaries` (#552 checks it with the rest).
- **Status:** `verified in game` (Windows), as for the shadow row above.
- **Risks:** a wrong slot returns another string or crashes; it only runs while the shadow row is
  on.

### `player_create_view_model`, `xref_player_view_models`, `xref_server_entity_list` (`fix_viewmodel`)

- **Module:** `server.dll` (Windows), `server.so` (Linux).
- **Function:** `CBasePlayer::CreateViewModel( index )`, a `thiscall` that ends `ret 4`: when the
  player's view model handle in that slot (`m_hViewModel`, at `this + 0xe04 + index * 4`) doesn't
  name a live entity, it creates a `viewmodel` entity, sets it up for the player and the index,
  spawns it and stores its handle in the slot. It sets no model. `0x101eae70` (RVA `0x1eae70`).
- **Used by:** `src/fixes/viewmodel_restore.cpp` (`ViewmodelRestore`), #546.
- **Signature (Windows):** `55 8B EC 53 8B 5D 08 57 8B F9 8B 84 9F ? ? ? ? 83 F8 FF 74 ? 8B 15 ? ? ? ?
  8B C8 81 E1 FF FF 00 00 8D 0C 49 8D 4C CA 04 C1 E8 10 39 41 04 75 ? 83 39 00 75 ? 56 6A 01 6A FF
  68` (up to the entity's class name). `xref_player_view_models = 13`: the `0xe04` displacement of
  `mov eax, [edi + ebx*4 + 0xe04]`. `xref_server_entity_list = 24`: the address in `mov edx,
  [0x107339f8]`, the server's entity list (`CBaseEntityList*`). The handle check after it shows the
  list's layout: a vtable, then 24-byte entries whose first field is the entity and whose second is
  its serial number; a handle is the index in its low 16 bits and the serial above.
- **Signature (Linux):** none yet, port issue #552.
- **Matches:** 1 in the Windows copy (byte scan, the hit opened in REA).
- **How found:** from the `viewmodel` class name it pushes and the player's view model handles at
  `0xe04` it reads and writes; its five references (`8fd21b0bb53d`) are one direct call
  (`0x1035cbbf`) and four data entries.
- **Evidence:** `8fd21b0bb53d` (xrefs), `b1f6b3abfa72` (procedure_assembly), `c454c11967c4`
  (procedure_pseudo_code), `a4bcb581be2b` (read_bytes at the caller).
- **Confidence:** `observed`.
- **Status:** `verified in game` (Windows): in the hidden game test, a save with the player's view
  model removed loads with the handle `0xffffffff`; with the fix on, the call gives it a new handle
  and the client logs it.
- **Risks:** a game update: the signature misses and the fix reports it in `p2sr_status`.

### `player_active_weapon`, `weapon_set_view_model_slot` (`fix_viewmodel`)

- **Module:** `server.dll` (Windows), `server.so` (Linux).
- **Facts:** `m_hActiveWeapon` is `0x85c` into the player: both places that name it (the string
  at `0x105b7bd8`, referenced at `0x100cec95`, a `push 0x85c` right before it, and `0x100d1907`,
  a table entry written with `0x85c` right after it) give that offset. `CBaseCombatWeapon::SetViewModel()` is `0x100d81d0`
  (RVA `0xd81d0`), slot 255 (`0x3fc`) of the weapons' vtables: in `CBaseCombatWeapon`'s
  (`0x105b8cb4`) and in `CWeaponPortalgun`'s (`0x1069c274`, found through its RTTI type
  descriptor `.?AVCWeaponPortalgun@@`), which doesn't override it. It finds the owner, takes the
  player's view model at the weapon's view model index and gives it the weapon's view model
  (a virtual of the weapon at `0x4f4`) through the view model's own virtual at `0x3a8`. Nothing
  calls it directly; 12 vtables hold it.
- **Why it is needed:** the first game test made a new view model with only `CreateViewModel`
  and crashed at the next weapon think: the held weapon's view-model animation code compares its
  own model with the view model's and reads through the view model's model pointer, which is null
  for a view model that has none (`server.dll + 0xd646b`, the minidump's faulting read of address
  0). The stock spawn never meets this, since a weapon's deploy calls `SetViewModel` before any
  animation. `fix_viewmodel` does the same right after `CreateViewModel` made a new one.
- **Signature (Windows):** n/a: an offset and a slot. The unit test checks the operand bytes they
  sit next to in the recorded `CreateViewModel`.
- **Signature (Linux):** none yet, port issue #552.
- **How found:** the crash: the faulting function's callers of the player's `GetViewModel( index
  )` (`0x101eae30`, the function before `CreateViewModel`) were listed; one of them does exactly
  owner, player, view model, weapon's view model name, set. Its slot comes from the vtables above.
- **Evidence:** not in REA. The shared REA server had another agent's binary open while this was
  found, so this was done on the copy with a byte scan for call targets, a disassembler on the
  bytes, the RTTI walk and the string references above. `unverified: REA confirmation of
  0x100d81d0, slot 255 and 0x85c` (one `procedure_assembly` of `0x100d81d0` and a `read_bytes`
  of `0x1069c274 + 0x3fc` would do it).
- **Confidence:** `observed` (the bytes), `inferred` (the names, from the public SDK's
  `CBaseCombatWeapon::SetViewModel`, which does the same steps).
- **Status:** `verified in game` (Windows): with both, the same load gets a new view model and
  the game runs on to the end of the test (it crashed without `SetViewModel`).
- **Risks:** a wrong slot calls another virtual of the weapon; a game update would also move the
  signature, which turns the fix off first. With no weapon held, nothing is called, as after a
  spawn.

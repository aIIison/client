# Field of view

Issue #210: why `cl_fov` goes back to 90 on every load, and the `hold_fov` fix. Format:
[README](README.md). All of it was read with REA (Ghidra provider) on copies of the shipped
binaries; the evidence bundle is `research/rea/fov-210.json` (45 records).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | build 23973718, image base `0x10000000` |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | read only to find who calls the client |
| Windows | `portal2/bin/server.dll` | `deb9fc303fdf4b0b0edcf58c4e1b17fbf20276f047728180f7ba7c8bf510f6b6` | read only to rule out a server-side reset |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c3a12eeb9` (first 16) | image base `0x0`; read with IDA 9 (idalib), #232: REA's Ghidra provider reads only PE files on this host |

---

### Root cause: the split-screen layout update writes `cl_fov`

- **Module:** `client.dll` (Windows).
- **Function:** the client's split-screen layout update (the code around the developer message
  `Setting cl_fov to %f` and its neighbours for `cl_viewmodelfov` and `fov_desired`). It is
  inlined into two functions:
  - `0x101cd330` (RVA `0x1cd330`), reached when a split-screen user is added: VGui startup,
    a screen size change, `OnSplitScreenStateChanged`, and the local player's creation
    (`0x1027b0a0` → `0x101cd970` → here);
  - `0x101cd9d0` (RVA `0x1cd9d0`), reached when one is removed: the local player's removal
    (`0x102806d0` → here).
  Each copy asks `0x101cc840` for the current split-screen config. Outside split screen that
  returns a fixed aspect of 1.333 (`0x3faaaaab`), an FOV of 90.0 (`0x42b40000`) and a viewmodel
  FOV of 50.0. The copy then calls, through lazily built `ConVarRef`s:
  - `cl_fov` (ref `0x109f5374`) `SetValue( float )` with the config's FOV,
  - `cl_viewmodelfov` (ref `0x109f536c`) with the viewmodel FOV,
  - `fov_desired` per split-screen slot (refs from `0x109f535c`, stride 8).
- **So:** every map load, elevator change, save load, restart and respawn creates or removes the
  local player entity, and each of those sets `cl_fov` back to 90. Nothing else writes it.
- **Engine side:** `engine.dll` calls the client's slot 70 (`g_ClientDLL` at `0x105001d8`,
  `+0x118`, the call at `0x1007b69c` in `0x1007b690`) only from AddSplitScreenUser and
  RemoveSplitScreenUser (`0x1009ebc0`, `0x1009ec90`). Slot 70 in the client (`0x100d3810`) leads
  to the same update. The engine has no other part in it.
- **Evidence:** strings `ev_fb1ea0950fa1`; xref of `Setting cl_fov to %f` `ev_ea1863a24fc5`;
  pseudocode of `0x101cd330` `ev_93037405446c`, of `0x101cc840` `ev_f16e3c9ecb33`, of
  `0x101cd9d0` `ev_70ea52564280`; callers of `0x101cd330` `ev_4299e237a004`, of the other
  entries `ev_ffbacc8ce720`; the player create and remove paths (`0x1027b0a0`, `0x102806d0`,
  `0x100d1bd0`) `ev_b1dc9313f1e2`; slot 70 in the client `ev_0c684fc4bcb1` and its vtable xref
  `ev_1b290c68cbe7`; the engine's slot-70 caller `ev_f613c092671e`, its callers
  `ev_8e9b399a0f1c` and their pseudocode `ev_646d4f4d8b82`.
- **Confidence:** `observed` for the writes and the call paths; `inferred` that each load kind
  creates or removes the local player (that is how the entity system brings the player back on
  every load; the in-game test below checks each kind).
- **Status:** `verified` on Windows; see `tests/game/fov.cfg` for the in-game check.

### What `cl_fov` and `fov_desired` are (gameplay)

- `cl_fov` (ConVar object `0x10a07bd8`, registration `ev_1106a0330c32`, default `"90"`
  `ev_80db71851368`): flags 0, so not archived, not userinfo, not replicated, no cheat flag, no
  bounds. Help text: client-side FOV control that is global for all split-screen players.
- Raw byte search for `cl_fov`: 2 hits in `client.dll` (its name and the developer message),
  none in `engine.dll` or `server.dll` (`ev_2fdaa5c9a7b8`). The server never sees it.
- `fov_desired` (`ev_258a69788bd2`, bounds `ev_bd42a8ce6517`, `ev_20d132443ae7`): flags `0x280`
  (archive, userinfo), default 75, clamped to 75..90. The server's ClientSettingsChanged
  (`server.dll`, `ev_68d174aaf411`) reads it from userinfo, clamps it to 1..90 and sets the
  player's default FOV. Its client uses: `ev_d4ed57f773c3`, `ev_c2675d85dad5`.
- **So:** skipping the `cl_fov` write changes only the client's own view. The server-side FOV
  (`fov_desired`, userinfo), `cl_viewmodelfov` and the split-screen panel layout are left
  exactly as the game sets them, and no timing changes. The end state is what a player gets by
  typing `cl_fov` again after a load, which is why the row is `allowed` in runs.

---

### `fov_layout_add`

- **Module:** `client.dll` (Windows).
- **Function:** the copy of the layout update for an added split-screen user, `0x101cd330`
  (RVA `0x1cd330`), from its first byte.
- **Used by:** `src/fixes/visuals/hold_fov.cpp: HoldFov::install` (#210).
- **Signature (Windows):** `55 8B EC 83 EC 2C 53 56 57 33 FF 8D 45 D4 50 89 7D D4 89 7D D8 89 7D DC 89 7D E0 89 7D E4 E8 ? ? ? ? 8B 0D ? ? ? ? 89 3D`.
  The wildcards are the call to `0x101cc840` and two global operands.
- **Signature (Linux):** `55 89 E5 57 56 8D 75 D4 53 83 EC 58 C7 45 D4 00 00 00 00 56 C7 45 D8 00 00 00 00 C7 45 DC 00 00 00 00 C7 45 E0 00 00 00 00 C7 45 E4 00 00 00 00 E8 ? ? ? ? A1`
  (#232), the function `0xd7f840` from its first byte; 1 match in `client.so`. GCC doesn't
  inline the update: the one string reference (`Setting cl_fov to %f and cl_viewmodelfov to
  %f\n`, `0x1426634`, used at `0xd7fa6e`) sits in this function, which has 9 callers (the add
  and remove paths among them). So Linux has one copy and `fov_layout_remove` is null there.
- **Matches:** 1 in `client.dll`.
- **How found:** xref of `Setting cl_fov to %f` → containing function `0x101cd330`; prologue
  bytes read at `0x101cd330`.
- **Evidence:** `ev_ea1863a24fc5`, `ev_93037405446c`, prologue bytes `ev_ab0ff966c3ad`.
- **Confidence:** `observed`.
- **Status:** `verified`.
- **Risks:** a client update that changes the prologue. `install` then fails, the row stays off
  and `p2sr_status` says why.

### `fov_layout_remove`

- **Module:** `client.dll` (Windows).
- **Function:** the copy for a removed split-screen user, `0x101cd9d0` (RVA `0x1cd9d0`), from its
  first byte. Its first loop looks the removed slot up among the two split-screen slots.
- **Used by:** `HoldFov::install` (#210).
- **Signature (Windows):** `55 8B EC 8B 4D 08 83 EC 2C 57 33 FF 33 C0 8B FF 39 0C 85 ? ? ? ? 74 0B 40 83 F8 02 75 F1`.
  The wildcard is the slot table's address.
- **Signature (Linux):** none: the update is one function there (`fov_layout_add` above).
- **Matches:** 1 in `client.dll`.
- **How found:** the second xref of the `cl_fov` ConVarRef (`0x109f5374`) → containing function
  `0x101cd9d0`; prologue bytes read there.
- **Evidence:** `ev_70ea52564280`, prologue bytes `ev_dd67068d74e3`.
- **Confidence:** `observed`.
- **Status:** `verified`.
- **Risks:** as `fov_layout_add`.

### `fov_search_length`, `fov_cvar_ref`, `xref_fov_cvar_name`, `xref_fov_cvar_ref`

- **Module:** `client.dll` (Windows).
- **Function:** inside each copy, the lazy construction of `ConVarRef( "cl_fov" )`: a test of
  its init guard bit, then `push "cl_fov"`, `mov ecx, <ref>`, `call ConVarRef::Init`.
  At `0x101cd51c` in the first copy and `0x101cdbd4` in the second.
- **Used by:** `cvar_write_call` in `src/fixes/visuals/hold_fov.cpp`. It reads the name pointer at
  `+17` and checks it points to `cl_fov\0` inside the module, and reads the ref at `+22` to
  check that the write below goes through the same ref.
- **Signature (Windows):** `F6 05 ? ? ? ? 01 75 16 83 0D ? ? ? ? 01 68 ? ? ? ? B9 ? ? ? ? E8`,
  `xref_fov_cvar_name = 17` (the `push` operand), `xref_fov_cvar_ref = 22` (the `mov ecx`
  operand). `fov_search_length = 0x400`: both sites lie within `0x400` bytes of their copy's
  start (`0x1ec` and `0x204` in).
- **Signature (Linux):** `83 EC 08 68 ? ? ? ? 68 ? ? ? ? E8`, `xref_fov_cvar_name = 4`,
  `xref_fov_cvar_ref = 9`: GCC moves each lazy construction out of line after the function's
  end, `push "<name>"`, `push <ref>`, `call ConVarRef::Init` (`0xdc36c0`). Within the first
  `0x500` bytes of `0xd7f840` (the Linux `fov_search_length` since #248) it matches three
  times: `fov_desired` (`0xd7fbf0`), `cl_fov` (`0xd7fc20`, ref `0x198fc20`) and
  `cl_viewmodelfov` (`0xd7fc50`, `0x410` in). `cvar_write_call` takes the
  one match whose name operand points to `cl_fov\0` and refuses none or more than one. The
  shape is generic: it matches more than 20 times across the module, so the range and the name are what pick it.
- **Matches:** the pattern is the generic lazy-ConVarRef shape: 22 in the module, exactly 1 in
  each copy's first `0x400` bytes, which is the only range it is searched in. The code takes the
  match only when it is the only one in the range.
- **How found:** bytes read before the SetValue call in each copy.
- **Evidence:** bytes at `0x101cd500` `ev_4da76ef7f904` and at `0x101cdba0` `ev_c8620e67afb6`.
- **Confidence:** `observed`.
- **Status:** `verified`.
- **Risks:** a second lazy ConVarRef moving into the first `0x400` bytes; the match is then not
  unique and the row stays off.

### `fov_write`, `xref_fov_write_ref`, `fov_write_call`

- **Module:** `client.dll` (Windows).
- **Function:** the `SetValue( float )` call through the `cl_fov` ref:
  `mov ecx, [ref]`, `mov edx, [ecx]`, `movss xmm0, [ebp-8]`, `mov eax, [edx+8]`,
  `add esp, 0x14` (the developer message's arguments), `movss [esp], xmm0`, `call eax`.
  MSVC orders the SetValue overloads in reverse, so `+8` is the float one. At `0x101cd583` and
  `0x101cdc3d`; the `call eax` at `0x101cd59b` and `0x101cdc55`.
- **Used by:** `HoldFov`. `xref_fov_write_ref = 2` is the ref it loads, which must equal the one
  `fov_cvar_ref` constructs; `fov_write_call = 24` is the `call eax` (`FF D0`), the last two bytes
  of the signature.
- **Signature (Windows):** `8B 0D ? ? ? ? 8B 11 F3 0F 10 45 F8 8B 42 08 83 C4 14 F3 0F 11 04 24 FF D0`.
- **Signature (Linux):** `A1 ? ? ? ? 83 C4 18 8B 10 FF 75 BC 50 FF 52 04`, at `0xd7fa7a`:
  `mov eax, [ref]` (`xref_fov_write_ref = 1`, the same `0x198fc20` the construction pushes),
  `add esp, 0x18` (the developer message's arguments), `mov edx, [eax]`, `push [ebp-0x44]` (the
  config's FOV), `push eax`, `call [edx+4]` (`fov_write_call = 14`, `FF 52 04`). GCC puts the
  `SetValue( float )` overload at `+4`. 1 match in `client.so`; the `cl_viewmodelfov` write
  after it differs (`pop ecx; pop ebx` before it, `[ebp-0x40]`).
- **Matches:** 2 in the module (the two copies are byte for byte the same here), exactly 1 in
  each copy's first `0x400` bytes.
- **The patch (Linux, `fov_write_skip = "90 90 90"`):** `FF 52 04` becomes three `nop`s. The
  callee is cdecl and the caller cleans up: right after the call it pops both arguments itself
  (`pop ecx; pop ebx` at `0xd7fa90`), and `eax`, `ecx`, `edx` and `ebx` are all loaded again
  before they are read. So skipping the call leaves the stack and every live register as the
  call would.
- **The patch (Windows, `fov_write_skip = "58 90"`):** `FF D0` (`call eax`) becomes `58 90` (`pop eax; nop`). The callee is a
  `thiscall` that pops its 4-byte float argument; the `movss [esp], xmm0` reuses the slot left
  by the `add esp, 0x14`, so `pop eax` leaves the stack as the call would. `eax`, `ecx` and
  `edx` are caller-saved and the next instructions load them again before use, so nothing reads
  what `pop eax` leaves there. The developer message still says `Setting cl_fov to 90`; only the
  write is skipped.
- **How found:** following the `cl_fov` ref's xrefs in each copy and reading the bytes there.
- **Evidence:** bytes at `0x101cd560` `ev_9672dca3b891`, at `0x101cdc00` `ev_d93ed1497340`;
  pseudocode `ev_93037405446c`, `ev_70ea52564280`.
- **Confidence:** `observed` for the bytes; `inferred` for the stack reasoning (from the
  instruction sequence and the thiscall convention).
- **Status:** `verified` statically; the in-game run is in the PR.
- **Risks:** a client update. Each check (prologue, unique match in range, name `cl_fov`, same
  ref, `FF D0` at the site) must hold for both copies, or nothing is patched, the row stays
  off and `p2sr_status` says why. Off, the original bytes are written back.

### `viewmodel_fov_cvar_ref`, `xref_viewmodel_fov_cvar_name`, `xref_viewmodel_fov_cvar_ref` (#248)

- **Module:** `client.dll` (Windows), `client.so` (Linux).
- **Function:** inside each copy of the layout update, the lazy construction of
  `ConVarRef( "cl_viewmodelfov" )` (ref `0x109f536c` on Windows, `0x198fc10` on Linux), right
  after the `cl_fov` one.
- **Used by:** `cvar_write_call` in `src/fixes/visuals/hold_fov.cpp` through
  `held_write( signatures, held_cvar_t::viewmodel_fov )`, for the `hold_viewmodel_fov` row.
- **Signature (Windows):** `68 ? ? ? ? B9 ? ? ? ? E8` (`push name; mov ecx, ref; call
  ConVarRef::Init`), `xref_viewmodel_fov_cvar_name = 1`, `xref_viewmodel_fov_cvar_ref = 6`.
  The two copies guard the construction differently. The first tests the guard bit in a
  register (`84 1D ...; 75 15; 09 1D ...` at `0x101cd53b`). The second tests an immediate bit 2
  (`F6 05 ... 02 75 16 ...` at `0x101cdbf3`). So only the shared tail is matched: at
  `0x101cd549` and `0x101cdc03`.
- **Signature (Linux):** the same as `fov_cvar_ref` (`83 EC 08 68 ? ? ? ? 68 ? ? ? ? E8`, name at
  `+4`, ref at `+9`). The construction is at `0xd7fc50`, `0x410` bytes after `fov_layout_add`
  (`0xd7f840`). That is past the `0x400` the `cl_fov` search used, so the Linux
  `fov_search_length` is now `0x500`.
- **Matches:** the tail is generic (thousands in the module). Each Windows copy's first `0x400`
  bytes hold three: `cl_fov`, `cl_viewmodelfov` and `fov_desired` (`0x101cd52c`, `0x101cd549`,
  `0x101cd5c5`; `0x101cdbe4`, `0x101cdc03`, `0x101cdc7f`). The Linux window
  `[0xd7f840, 0xd7fd40)` also holds three (`0xd7fbf0`, `0xd7fc20`, `0xd7fc50`). The code takes
  the one whose name operand points at `cl_viewmodelfov\0` in the module, and only when exactly
  one does. Widening the Linux window adds no second `cl_fov` construction and no second match
  of either write pattern (each write pattern has one match in the whole module).
- **The cvar:** registered at `0x106fe500` (Windows) as `cl_viewmodelfov`, default `"50"`, flags
  `2` (development only), no bounds. So the console can't set it in a retail game. The engine
  bridge removes that flag the way it already does for `sv_bonus_challenge` and
  `ui_lobby_noautostart`, so the Video page row can set it. It only changes how the view model
  (the portal gun) is drawn on this client; nothing is sent to the server.
- **How found:** the bytes after the `cl_fov` SetValue in each copy, the xrefs of the string
  `cl_viewmodelfov` (`0x1078c010` on Windows, `0x12ca962` on Linux), and byte searches for both
  shapes. Read with IDA (idalib) on the same binaries as above.
- **Confidence:** `observed`.
- **Status:** `verified` statically on both OSes, not yet in game.
- **Risks:** as `fov_cvar_ref`. A fourth construction named `cl_viewmodelfov` in range, or none,
  leaves the row off.

### `viewmodel_fov_write`, `xref_viewmodel_fov_write_ref`, `viewmodel_fov_write_call` (#248)

- **Function:** the `SetValue( float )` call through the `cl_viewmodelfov` ref, right after the
  `cl_fov` one.
- **Signature (Windows):** `8B 0D ? ? ? ? 8B 11 F3 0F 10 45 F4 8B 42 08 51 F3 0F 11 04 24 FF D0`
  (`mov ecx, [ref]; mov edx, [ecx]; movss xmm0, [ebp-0xc]; mov eax, [edx+8]; push ecx;
  movss [esp], xmm0; call eax`), `xref_viewmodel_fov_write_ref = 2`,
  `viewmodel_fov_write_call = 22`. At `0x101cd59d` and `0x101cdc57`. 3 matches in the module,
  1 in each copy's first `0x400` bytes.
- **Signature (Linux):** `A1 ? ? ? ? 59 5B 8B 10 FF 75 C0 50 FF 52 04`
  (`mov eax, [ref]; pop ecx; pop ebx; mov edx, [eax]; push [ebp-0x40]; push eax;
  call [edx+4]`), `xref_viewmodel_fov_write_ref = 1`, `viewmodel_fov_write_call = 13`. At
  `0xd7fa8b`, the only match in the module.
- **The patch (Windows, `"58 90"`):** as for `cl_fov`. The float goes into the slot the
  `push ecx` made, and the thiscall callee pops it; `pop eax` does the same.
- **The patch (Linux, `"90 90 90"`):** as for `cl_fov`. The callee is cdecl and the caller
  drops both arguments itself (the `add esp, 0x10` that follows).
- **Confidence:** `observed` for the bytes; `inferred` for the stack reasoning, as for `cl_fov`.
- **Status:** `verified` statically on both OSes; not run in game.

## Not covered

- **Viewmodel FOV:** covered since #248 (above): the `hold_viewmodel_fov` feature and the Video
  page's Portal gun field of view.
- **Across game restarts (#249):** neither `cl_fov` nor `cl_viewmodelfov` has the archive flag,
  so the game starts at 90 and 50 every launch, and the client never writes the game's
  `config.cfg`. While `hold_fov` (or `hold_viewmodel_fov`) is on, the client keeps the live value
  in its own config (`game_options.fov` and `game_options.viewmodel_fov`, settings the Settings
  screen doesn't list) at every level start and at shutdown, and sets it again on its first frame
  (`src/features/game_options/remembered_cvar.h`). No signature is involved.


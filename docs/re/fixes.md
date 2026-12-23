# Performance fixes: signatures, offsets and slots

Every value in `src/fixes/fixes_signatures.h` (task 2.7, #21). **They are
carried over from p2boost unchanged**: the strings and numbers are p2boost's
`src/engine/game_profile.h` fields on its `dev` branch, and the facts below
come from p2boost's own comments, `technical.md` (ported as `docs/performance.md`) and tests. p2boost
analysed the same binaries the client targets (client.dll and engine.dll
hashes below match its notes). **None of them has been re-verified with REA
in the client yet**: each note says so in its status, and the evidence field
names p2boost as the source instead of REA evidence IDs. Re-checking them in
REA (opening each match and counting it in the whole module) is the open
work before these leave `unverified`.

Every signature is used through `Module::find`, which requires exactly one
match in the module at runtime; a missing or ambiguous match leaves that fix
off and lists it under `p2sr_status` issues. Offsets read out of a signature
(`xref_*`) are only read after the signature matched, and slots are only
written after the slot is verified to point into the right module.

Linux: task 3.9 (#100). The values are in `src/fixes/signatures_linux.cpp`,
and the "Linux" section below says which rows run on Linux and why the rest
don't.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | build 23973718; the hash p2boost analysed |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | build 23973718; the hash p2boost analysed |
| Windows | `bin/inputsystem.dll` | `8ee9c170e64a240f020b44c00072de7879b18913bbaae259574c0b9d9a79d69b` | hashed from the local install; p2boost doesn't record it |
| Windows | `bin/materialsystem.dll` | `b8f69f58a3c9b2021343d9e961fbbbdccf571f2c7fd59301e58dbea90953c449` | hashed from the local install; p2boost doesn't record it |
| Windows | `bin/vguimatsurface.dll` | `74f8f5633094a01da9321de29f1b53286147cf1e9547fbd71c4556230045bab0` | hashed from the local install; p2boost doesn't record it |
| Linux | `bin/linux32/engine.so` | `3bdd4bf75ed7e03e7795dc0ad12128ad7549852b5f15053e9d54a164df74a199` | stripped; #100 |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c3a12eeb9bfa6b6befe6340da20820287c9ac06189755515555fa8143` | stripped (RTTI names kept); #100 |
| Windows | `bin/shaderapivk.dll` | `90dfb4c5427074aa1f3c4c097aa5711d65323c601c28ede9f4cb25bd4400b868` | the D3D9 device the partner view uses (docs/re/renderer.md) |

## Layouts and constants kept in code

These are compile-time and Windows-only; they are used only after the
signature they belong to matched, so a Linux build never reads them.

- `sizeof( ClientShadow_t )` (`0x114`, `engine/interfaces/shadow.h`): the
  ClientShadow_t stride, verified by the `69 FF 14 01 00 00` imul inside
  `active_shadow_manager`. Status: unverified in the client (p2boost).
- `game::view_shadow_depth_texture` (`7`): view_id_t VIEW_SHADOW_DEPTH_TEXTURE,
  set by CShadowDepthView::Draw. Public SDK value. Status: unverified in the
  client (p2boost).
- `engine/material_buckets.h`: CMaterialsBuckets and CUtlLinkedList node
  layouts, `static_assert`ed (`m_elements` at 0x30, `m_flush_count` at 0x4c).
  The flush algorithm over them is unit-tested against a transcription of the
  public tier1 list behavior (`tests/test_fixes.cpp`).
- `engine/interfaces/material_system.h`: CMaterialSystem fields around the queued-context
  ring, CJob and CMemoryStack layouts, internal vtable slots and the
  operand positions inside EndFrame. Each operand is checked against the
  opcode byte before it at install. Status: unverified in the client
  (p2boost).
- `xinput_device_not_connected` (`1167`, `fixes/fps/xinput_throttle.h`):
  ERROR_DEVICE_NOT_CONNECTED, a public Windows value.

## Linux

Each of the 13 performance rows on Linux (#100). The Linux binaries are stripped. Every Linux
value was found by matching the Windows function in IDA (idalib) on copies of the binaries
(hashes above) through strings, RTTI names, vtables and code shape. REA's Ghidra provider on
this host reads only PE files, and its IDA provider isn't set up here, so the Linux evidence is
IDA's (addresses below) rather than REA evidence IDs. Each Linux signature matches exactly once in
its module, and `tests/test_fixes.cpp` checks it against the recorded Linux bytes.

| Row | Linux | Why, or what |
|---|---|---|
| `multicore` | runs | only `mat_queue_mode` and the engine client; installs once any Linux signature exists |
| `occlusion_skip` | runs | `world_occluder_count`, `occluded_renderables_call`, `occluded_renderables` below |
| `vgui_shadow_skip` | runs | `vgui_screen_draw_model`, `current_view_id_store` below |
| `xinput_throttle` | doesn't apply | Linux has no XInput; `p2sr_status`: "not applicable here: this OS has no XInput" |
| `frame_limiter` | runs (#212, #594) | `frame_complete` and its fields below: the clear is 7 bytes and CEngine is in `ebx`; `frame_host_call` passes `[ebx+18h]` on the stack |
| `shadow_cache` | runs (#213) | the CClientShadowMgr values below; its vtable has GCC's destructor pair (slots 25 and 18), ClientShadow_t the Windows layout |
| `flashlight_flush` | runs (#214) | the clear is inlined into two CShadowMgr functions; both copies are rewritten (`flashlight_bucket_flush` below) |
| `shadow_depth_reuse`, `shadow_depth_fps` | installs (#215), with `shadow_cache` (#213); not yet seen rendering a depth map | CViewRender keeps its Windows slots 5, 6 and 29, CViewSetup its Windows offsets; reuse needs `shadow_cache`'s view listener, so it installs with the cache |
| `frame_queue_depth` | runs (#216) | GCC's layout (`gcc_layout`) and the ELF TLS slot; see "frame_queue_depth on Linux (#216)" |
| `partner_view_fps` | runs (#541) | `split_view_player`, its two operands and `CViewRender::m_UserView` / `sizeof( CViewSetup )` below; the display hooks it needs are handed over on every OS (#511) |
| `no_focus_sleep` (not a performance row, #563) | runs (#565) | `sleep_until_input_slot` below: slot 33, as on Windows |
| `no_small_angle_decay` (not a performance row, #1285) | runs (#1289) | [angle_decay.md](angle_decay.md), "Linux" |
| `no_minor_angle_decay` (not a performance row, #1285) | doesn't apply | the game calls `acosf` in float itself; `p2sr_status`: "not applicable here: this OS's game computes the pitch in float already" |

The rows not ported say so in `p2sr_status` with their issue: "not ported to this OS yet (#n)".

Checked in game on Linux (WSL, hidden Xvfb copy through `p2sr`, before game launches were
stopped on this machine): after `p2sr_performance 1` and `map sp_a1_intro3`, `multicore`,
`occlusion_skip` (416 passes skipped) and `vgui_shadow_skip` (0 draws skipped) are active, and the
other rows list the reasons above. A Windows run of the same map showed `occlusion_skip` skipping
and `vgui_shadow_skip` at 0 too: the map draws no in-world VGUI screen in a shadow depth view.

`partner_view_fps` (#541), one hidden WSL run in split-screen `mp_coop_doors`
(`ss_map`, `partner_view_fps 5`): the row is `active`, and its counters went from 1 rendered,
0 reused to 91 rendered, 112 reused, then 191 rendered, 214 reused: the partner's view is drawn
for fewer than half the frames, and the rest reuse the last drawn one.

`shadow_depth_reuse` and `shadow_depth_fps` (#215), one hidden WSL run of `sp_a1_wakeup` with
`shadow_cache`, both rows on and `r_flashlightdepthtexture 1` (set before and after the load,
with `sv_cheats 1`): all three rows are `active` and `shadow_cache` counted 562 hits in about
ten seconds, but both depth rows stayed at `0 rendered, 0 reused`. No depth map was drawn at
all, so the hooks' effect isn't shown: the one projected light the log names there
(`breaker_elevator_spotlight_2`) starts forced off, and the copy renders in software (Xvfb, no
GPU). What's left is a run on a Linux machine with a GPU, in a part of a map with a shadowed
projected light: `p2sr_status` should then show a non-zero `rendered` count for
`shadow_depth_reuse`, and `reused` going up in split-screen coop.

## Notes

### frame_complete

- **Module:** `bin/engine.dll`; Linux: `bin/linux32/engine.so` `0x5790eb`, in CEngine::Frame (`0x578eb0`, the function that enters the `CEngine::Frame` VProf scope): the clear `mov dword [ebx+18h], 0` at the end of its run branch, then its epilogue.
- **Function:** the tail of CEngine::Frame that zeroes the frame limiter's accumulated interval after a frame (`xorps xmm0, xmm0; movss [esi+18h], xmm0`); p2boost puts the reset at engine RVA `0x1fa043`.
- **Used by:** `src/fixes/latency/frame_limiter.cpp: FrameLimiter::install, FrameCompleteDispatch` (#21).
- **Signature (Windows):** `84 DB 5B 74 0C 8B 0D ? ? ? ? FF 15 ? ? ? ? 0F 57 C0 F3 0F 11 46 18 5E 8B E5 5D C3`
- **Signature (Linux):** `C7 43 18 00 00 00 00 8D 65 F4 5B 5E 5F 5D C3` (#212; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_frame_complete

- **Module:** `bin/engine.dll`; Linux: the clear is the start of the Linux signature.
- **Function:** offset of the 8-byte accumulator reset inside `frame_complete`; the call-site patch checks the bytes `0F 57 C0 F3 0F 11 46 18` before writing.
- **Used by:** `src/fixes/latency/frame_limiter.cpp: FrameLimiter::install, FrameCompleteDispatch` (#21).
- **Signature (Windows):** n/a, an offset into `frame_complete`: `xref_frame_complete` = 17.
- **Signature (Linux):** `xref_frame_complete` = 0, `frame_complete_length` = 7 (Windows: 8) (#212; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a (read only after `frame_complete` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CEngine::m_accumulated_time

- **Module:** `bin/engine.dll`; Linux: the same float at `+0x18`, here in `ebx` (`frame_host_register` = `registers_t::m_ebx`; Windows `m_esi`).
- **Function:** the accumulated-interval float in the host state, which is in esi at the patch (`movss [esi+18h]`).
- **Used by:** `src/fixes/latency/frame_limiter.cpp: FrameLimiter::install, FrameCompleteDispatch` (#21).
- **Signature (Windows):** n/a, a field offset: `CEngine::m_accumulated_time` = 0x18.
- **Signature (Linux):** `CEngine::m_accumulated_time` = 0x18 (#212; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### frame_target_local

- **Module:** `bin/engine.dll`; Linux: the out-parameter local `[ebp-1Ch]` that the limiter check (`0x578d80`, called with this, the accumulated interval and that address) fills.
- **Function:** the fps_max target interval, a local float at ebp-8 in CEngine::Frame.
- **Used by:** `src/fixes/latency/frame_limiter.cpp: FrameLimiter::install, FrameCompleteDispatch` (#21).
- **Signature (Windows):** n/a, a field offset: `frame_target_local` = 8.
- **Signature (Linux):** `frame_target_local` = 0x1c (#212; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### frame_host_call

Found in REA for #580, which also re-read the three values above on the hashed `engine.dll`:
`CEngine::Frame` is `0x101f9e30` (it enters the `CEngine::Frame` VProf scope). Each call adds the
real time since the previous call (`Plat_FloatTime` minus the double at `+0x20`) to the float at
`+0x18` (`CEngine::m_accumulated_time`), asks the fps_max check (`0x101f9d40`: `fps_max` clamped to 1000,
writes `1/fps_max` to the local at `ebp-8`, `frame_target_local`, and says "not yet" while the
accumulated time is below it), and on a frame passes that same float to the host frame, then
clears it at the tail (`frame_complete`, `0x101fa043`). The host frame (`0x101a7540`, a cdecl
`void (float)` that loads `ecx` with the host state `0x104407f8` itself) runs `0x101a73d0`, whose
running state calls `0x101a72f0`, then `0x101986f0`, which calls `0x10197a50`, the one caller of
`Host_AccumulateTime` (docs/re/frametime.md). So the accumulated float **is** the frame time the
game simulates: what the frame limiter leaves in it at the tail is simulated a second time on
the next frame.

- **Module:** `bin/engine.dll`; Linux: `bin/linux32/engine.so` (#594).
- **Function:** the `call 0x101a7540` at `0x101fa008` in `CEngine::Frame`, after `fld [esi+18h]; push ecx; fstp [esp]`.
- **Used by:** `src/fixes/latency/frame_limiter.cpp: FrameLimiter::install, HostFrame` (#580).
- **Signature (Windows):** `8B 46 08 48 83 F8 02 77 0F D9 46 18 51 D9 1C 24 E8 ? ? ? ? 83 C4 04 8B 46 0C 3B 46 08`; `xref_frame_host_call` = 16, the `E8` of the call. Install reads the call's target and checks it lies in `engine.dll`; the call-site patch checks the five call bytes before writing.
- **Signature (Linux):** `83 EC 0C FF 73 18 E8 ? ? ? ? 8B 53 08 83 C4 10 E9`; `xref_frame_host_call` = 6, the `E8` (#594).
  - In `CEngine::Frame` (`0x578eb0`, which enters the `CEngine::Frame` VProf scope), the state check `mov edx, [ebx+8]; lea eax, [edx-1]; cmp eax, 2; jbe` at `0x5790b8` jumps to `0x579210`: `sub esp, 0Ch; push dword [ebx+18h]; call 0x49b330`.
  - GCC pushes the accumulated float as one dword, so the host frame is a cdecl `void (float)` with its argument on the stack, as on Windows, and the same `HostFrame` replaces it.
  - `0x49b330` passes the host state `0xbb78c0` and the frame time to `0x49b110`, whose running state (4) calls `0x49adb0`. That calls `0x484420`, which calls `0x481b80`, the one caller of `Host_AccumulateTime` (`0x47efc0`, docs/re/frametime.md, "Linux").
  - The clear `frame_complete` matches follows at `0x5790eb`.
  - Matches once (IDA byte scan of the copy); so does the shorter `FF 73 18 E8 ? ? ? ? 8B 53 08`.
- **Matches:** 1 in the copied `engine.dll` (file offset `0x1f93f8`, `0x101f9ff8`), by a byte scan of the file (README, "Byte scans").
- **How found:** from `frame_complete` (`0x101fa043`) to its function `0x101f9e30` (`resolve_containing_procedure`), its pseudocode and assembly, then down the call to `0x101a7540`, `0x101a73d0` and `0x101a72f0`; `procedure_callers` of `0x10197a50` gives `0x101986f0`.
- **Evidence:** `resolve_containing_procedure` `ev_052587e90dac`, `procedure_pseudo_code` of `0x101f9e30` `ev_091005fa647a`, `procedure_assembly` `ev_b7abcdad2d55`, of `0x101a7540` `ev_ef5552ad5b05`, `procedure_pseudo_code` of `0x101f9d40` `ev_96d80c35be89`, of `0x101a73d0` `ev_722347e45f5b`, of `0x101a72f0` `ev_4d92be084ad3`, `procedure_callers` of `0x10197a50` `ev_b1d2fcfd47c7`, `read_bytes` of the site `ev_c004e81f456c`; bundle `research/rea/verification-580.evidence.json`.
- **Confidence:** `observed` for the instructions and the call chain; `inferred` for the names (`CEngine::Frame` from its VProf scope, the host frame from where it leads).
- **Status:** `verified in game` on Windows (#580): `tests/game/timescale.ps1`, see docs/verification.md. Linux (#594):
  `p2sr_status` lists `frame_limiter` as `active` when on. One hidden WSL run (Xvfb, 320x180, `-ip 127.0.0.1`, muted) of
  `tests/game/timescale.cfg` with 20 s stretches at `fps_max 10` (`sv_cheats 1`, for the test only: the software-rendered
  copy reaches about 17 fps, so `fps_max` had to sit below that for the limiter to hold frames). Every stretch, off, `frame_limiter`
  alone and every fix on, ran 203 frames and 1218 ticks (20.30 s) in 20.30 s of wall time, within 0.01%. An earlier
  run at `fps_max 30`, above what the copy reaches, showed the same, but there the limiter never held a frame.
- **Risks:** a game update moves it; the row then fails closed, and `frame_complete` is never patched without it, so a carry can't reach the frame time unchecked.

### shadow_manager

- **Module:** `portal2/bin/client.dll`; Linux: `portal2/bin/linux32/client.so` `0x95a96d`: a call that passes the CClientShadowMgr singleton `0x193b9c0` (the object the static initializer `0x6dbdf0` constructs with `0x967fb0`, whose vtable is `0x121b548`, typeinfo `16CClientShadowMgr`).
- **Function:** a call site that loads Portal 2's private CClientShadowMgr singleton into ecx (`mov ecx, imm32`).
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** `50 57 53 B9 ? ? ? ? E8 ? ? ? ? 5F 5B 5E 5D C3`
- **Signature (Linux):** `89 F8 0F B6 F8 89 F0 0F B6 F0 57 56 68 ? ? ? ? E8 ? ? ? ? 83 C4 10 5B 5E` (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_shadow_manager_object

- **Module:** `portal2/bin/client.dll`; Linux: the `push` operand.
- **Function:** the CClientShadowMgr address operand in `shadow_manager`.
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** n/a, an offset into `shadow_manager`: `xref_shadow_manager_object` = 4.
- **Signature (Linux):** `xref_shadow_manager_object` = 13 (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a (read only after `shadow_manager` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### vmt_update_projected

- **Module:** `portal2/bin/client.dll`; Linux: slot 25, `0x9698d0` (the `CClientShadowMgr::UpdateProjectedTexture` VProf scope): one later than Windows, GCC's destructor pair.
- **Function:** CClientShadowMgr vtable slot of UpdateProjectedTexture.
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** n/a, a vtable slot: `vmt_update_projected` = 24.
- **Signature (Linux):** `vmt_update_projected` = 25 (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### vmt_destroy_shadow

- **Module:** `portal2/bin/client.dll`; Linux: slot 18, `0x969bb0`: defers on the same flag (`+218`) or tail-calls the destroy at `0x969a90` (276-byte entries).
- **Function:** CClientShadowMgr vtable slot of DestroyShadow, the only path that frees a client shadow (the deferred destroy queue drains back through it).
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** n/a, a vtable slot: `vmt_destroy_shadow` = 17.
- **Signature (Linux):** `vmt_destroy_shadow` = 18 (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### shadow_remove_dirty_call

- **Module:** `portal2/bin/client.dll`; Linux: `0x96991e` in UpdateProjectedTexture, its second direct call (to `0x969760`, this and the handle).
- **Function:** offset inside UpdateProjectedTexture of its second direct call, which removes the handle from both dirty trees (client `0x100f5640`); a cache hit still makes it.
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** n/a, a field offset: `shadow_remove_dirty_call` = 0x75.
- **Signature (Linux):** `shadow_remove_dirty_call` = 0x4e (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### flashlight_models

- **Module:** `portal2/bin/client.dll`; Linux: `0x966da0`: `mov eax, [r_flashlightmodels.m_pParent]` (`0x193c05c`; the ConVar object `0x193c040` from the static initializer), then the value at `+0x30` and the target entity at `+0xa0`.
- **Function:** the code that reads the private `r_flashlightmodels` ConVar in UpdateProjectedTexture's path.
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** `6A 00 68 ? ? ? ? FF 15 ? ? ? ? 8B 0D ? ? ? ? 83 79 30 00 8D 86 A0 00 00 00`
- **Signature (Linux):** `A1 ? ? ? ? 8B 0D ? ? ? ? 8B 40 30 89 85 ? ? ? ? 8B 83 A0 00 00 00 83 F8 FF` (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_flashlight_models_global

- **Module:** `portal2/bin/client.dll`; Linux: the `A1` operand.
- **Function:** the operand in `flashlight_models` holding the address of the ConVar pointer.
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** n/a, an offset into `flashlight_models`: `xref_flashlight_models_global` = 15.
- **Signature (Linux):** `xref_flashlight_models_global` = 1 (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a (read only after `flashlight_models` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### ConVar::m_nValue

- **Module:** `portal2/bin/client.dll`; Linux: `+0x30`, as on Windows.
- **Function:** the integer value's offset inside that ConVar.
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** n/a, a field offset: `ConVar::m_nValue` = 0x30.
- **Signature (Linux):** `ConVar::m_nValue` = 0x30 (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### active_shadow_depth_call

- **Module:** `portal2/bin/client.dll`; Linux: `0x963f73` in ComputeShadowDepthTextures (`0x963f00`, its VProf scope): the call at `+14` to the builder with this, the view, `0x400`, the list and the high-priority count.
- **Function:** ComputeShadowDepthTextures' call to the active depth-list builder (the stock light selection).
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** `8D 4D EC 51 8D 95 88 F6 FF FF 52 68 00 04 00 00 50 8B CE C7 45 EC 00 00 00 00 E8 ? ? ? ? 8B 15`
- **Signature (Linux):** `8D 85 ? ? ? ? 50 68 00 04 00 00 57 53 E8 ? ? ? ? 8B 95 ? ? ? ? 83 C4 20` (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_active_shadow_depth_call

- **Module:** `portal2/bin/client.dll`; Linux: the call at `+14`.
- **Function:** offset of the E8 call inside `active_shadow_depth_call`; the call-site patch replaces those 5 bytes.
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** n/a, an offset into `active_shadow_depth_call`: `xref_active_shadow_depth_call` = 26.
- **Signature (Linux):** `xref_active_shadow_depth_call` = 14 (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a (read only after `active_shadow_depth_call` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### active_shadow_depth_list

- **Module:** `portal2/bin/client.dll`; Linux: the builder `0x9619d0` (cdecl, the same five arguments).
- **Function:** the depth-list builder itself (client `0x100f1650` per p2boost); install checks the call above targets exactly this function.
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** `53 8B DC 83 EC 08 83 E4 F0 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC B8 88 11 00 00`
- **Signature (Linux):** `55 57 56 53 81 EC 98 11 00 00 8B 84 24 BC 11 00 00 8B 9C 24 B8 11 00 00 C7 00 00 00 00 00` (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### active_shadow_manager

- **Module:** `portal2/bin/client.dll`; Linux: `0x964009`: `imul eax, 114h; add eax, [ebx+2Ch]`, then the load of the engine IShadowMgr global `0x1905c8c`.
- **Function:** code that loads the engine IShadowMgr global and indexes ClientShadow_t entries (`imul edi, edi, 114h`, which also verifies `sizeof( ClientShadow_t )`).
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** `0F B7 3A 8B 0D ? ? ? ? 69 FF 14 01 00 00 03 7E 2C`
- **Signature (Linux):** `69 C0 14 01 00 00 03 43 2C 89 C1 89 85 ? ? ? ? A1 ? ? ? ? 0F B7 49 04` (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_active_shadow_manager_global

- **Module:** `portal2/bin/client.dll`; Linux: the `A1` operand.
- **Function:** the IShadowMgr pointer's address operand in `active_shadow_manager`.
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** n/a, an offset into `active_shadow_manager`: `xref_active_shadow_manager_global` = 5.
- **Signature (Linux):** `xref_active_shadow_manager_global` = 18 (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a (read only after `active_shadow_manager` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### depth_slot_capacity

- **Module:** `portal2/bin/client.dll`; Linux: `0x964040`: the depth-slot count at `+0x16c` and the slot flags at `+0x174`, as on Windows.
- **Function:** ComputeShadowDepthTextures' slot search, a `cmp` against the depth-slot count.
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** `23 75 D8 8B 81 ? ? 00 00 3B F0 7D 21 8B 91 ? ? 00 00 80 3C 32 00 75 10 8B 91 ? ? 00 00`
- **Signature (Linux):** `8B 83 ? ? 00 00 83 C4 10 B9 00 00 00 00 80 BE 94 00 00 00 00 0F 44 8D ? ? ? ? 39 C1 7D ? 8B 93 ? ? 00 00` (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_depth_slot_capacity

- **Module:** `portal2/bin/client.dll`; Linux: the `8B 83` operand.
- **Function:** the operand holding the count's offset in the shadow manager; a value outside 1..0x1000 only turns the stable depth order off.
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** n/a, an offset into `depth_slot_capacity`: `xref_depth_slot_capacity` = 5.
- **Signature (Linux):** `xref_depth_slot_capacity` = 2 (#213; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a (read only after `depth_slot_capacity` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CClientShadowMgr::m_Shadows

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CClientShadowMgr's pointer to its ClientShadow_t array.
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** n/a, a field offset: `CClientShadowMgr::m_Shadows` = 0x2c.
- **Signature (Linux):** the same offset (#213): Linux ClientShadow_t entries are 276 bytes at `+0x2c`, with the target entity at `+0xa0` in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### ClientShadow_t::m_hTargetEntity

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** ClientShadow_t's target-entity EHANDLE; 0xffffffff means the light projects through the leaf system.
- **Used by:** `src/fixes/fps/projected_shadow_cache.cpp: ProjectedShadowCache` (#21).
- **Signature (Windows):** n/a, a field offset: `ClientShadow_t::m_hTargetEntity` = 0xa0.
- **Signature (Linux):** the same offset (#213): Linux ClientShadow_t entries are 276 bytes at `+0x2c`, with the target entity at `+0xa0` in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### flashlight_bucket_flush

- **Module:** `bin/engine.dll`; Linux: the clear has no callers as a function on Linux (a stray copy at `0x531740` is unreferenced); it is inlined at the end of two CShadowMgr functions, `0x5317c0` (a vtable entry, also called from `0x531860`) and `0x531660`. Both sites are rewritten to `push ebx; call ClearAll; add esp, 4; jmp <epilogue>`: the first at `0x5317fb` (after its function's own reset of `+0x1418c`), epilogue `0x5a` on, and `flashlight_bucket_flush_second` at `0x5316d7`, epilogue `0x5e` on (`flashlight_bucket_flush_push` = `0x53`, push ebx).
- **Function:** CShadowMgr::ClearAllFlashlightMaterialBuckets, matched in full (engine `0x101222c0`), so every offset it uses is pinned by its own bytes; the entry is replaced with a jump after checking `53 8B D9 80 BB`.
- **Used by:** `src/fixes/fps/flashlight_buckets.cpp: FlashlightBuckets` (#21).
- **Signature (Windows):** `53 8B D9 80 BB B8 41 01 00 00 75 59 0F B7 83 9C 41 01 00 B9 FF FF 00 00 66 3B C1 74 48 8B 8B 90 41 01 00 56 57 0F B7 C0 8D 34 40 C1 E6 08 FF 84 31 8C 02 00 00 8D BC 31 40 02 00 00 8D 4F 30 E8 ? ? ? ? 8B CF E8 ? ? ? ? 8B 8B 90 41 01 00 0F B7 84 31 F2 02 00 00 BA FF FF 00 00 66 3B C2 75 C2 5F 5E 5B C3`
- **Signature (Linux):** `75 58 0F B7 93 9C 41 01 00 66 83 FA FF 74 4B 8B 83 90 41 01 00 0F B7 D2 83 EC 0C 8D 34 52 C1 E6 08 01 F0 83 80 8C 02 00 00 01 8D B8 40 02 00 00 05 70 02 00 00 50 E8 ? ? ? ? 89 3C 24 E8 ? ? ? ?`; second site `80 BB B8 41 01 00 00 75 55 0F B7 93 9C 41 01 00 66 83 FA FF 74 48 8D 76 00 0F B7 D2 83 EC 0C 8D 34 52 C1 E6 08 01 F0 83 80 8C 02 00 00 01 8D B8 40 02 00 00 05 70 02 00 00 50 E8 ? ? ? ? 89 3C 24 E8 ? ? ? ?` (#214; found with IDA, see "Linux" above; each matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_flashlight_elements_remove_all

- **Module:** `bin/engine.dll`; Linux: the first call in the first site, to `0x538910` (its argument is the state + `0x270`, the elements list).
- **Function:** the rel32 of the m_Elements multilist RemoveAll call (to `0x10120bd0`).
- **Used by:** `src/fixes/fps/flashlight_buckets.cpp: FlashlightBuckets` (#21).
- **Signature (Windows):** n/a, an offset into `flashlight_bucket_flush`: `xref_flashlight_elements_remove_all` = 64.
- **Signature (Linux):** `xref_flashlight_elements_remove_all` = 55 (#214; found with IDA, see "Linux" above; each matches once).
- **Matches:** n/a (read only after `flashlight_bucket_flush` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_flashlight_sort_ids_remove_all

- **Module:** `bin/engine.dll`; Linux: the second call, to `0x5389a0` (the state + `0x240`, the used sort ids).
- **Function:** the rel32 of the m_UsedSortIDs RemoveAll call (to `0x10094e30`).
- **Used by:** `src/fixes/fps/flashlight_buckets.cpp: FlashlightBuckets` (#21).
- **Signature (Windows):** n/a, an offset into `flashlight_bucket_flush`: `xref_flashlight_sort_ids_remove_all` = 71.
- **Signature (Linux):** `xref_flashlight_sort_ids_remove_all` = 63 (#214; found with IDA, see "Linux" above; each matches once).
- **Matches:** n/a (read only after `flashlight_bucket_flush` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CShadowMgr::m_FlashlightStates

- **Module:** `bin/engine.dll`; Linux: the same offset (`mov eax, [ebx+14190h]`).
- **Function:** CShadowMgr::m_FlashlightStates, the FlashlightInfo_t node array (16-byte aligned); appears as `mov ecx, [ebx+14190h]` in the signature.
- **Used by:** `src/fixes/fps/flashlight_buckets.cpp: FlashlightBuckets` (#21).
- **Signature (Windows):** n/a, a field offset: `CShadowMgr::m_FlashlightStates` = 0x14190.
- **Signature (Linux):** `CShadowMgr::m_FlashlightStates` = 0x14190 (#214; found with IDA, see "Linux" above; each matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CShadowMgr::m_FlashlightStates.m_Head

- **Module:** `bin/engine.dll`; Linux: the same offset (`movzx edx, word [ebx+1419Ch]`).
- **Function:** the head index of that list (`movzx eax, word [ebx+1419Ch]`).
- **Used by:** `src/fixes/fps/flashlight_buckets.cpp: FlashlightBuckets` (#21).
- **Signature (Windows):** n/a, a field offset: `CShadowMgr::m_FlashlightStates.m_Head` = 0x1419c.
- **Signature (Linux):** `CShadowMgr::m_FlashlightStates.m_Head` = 0x1419c (#214; found with IDA, see "Linux" above; each matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CShadowMgr::m_bSinglePassFlashlight

- **Module:** `bin/engine.dll`; Linux: the same offset (`cmp byte [ebx+141B8h], 0`).
- **Function:** m_bSinglePassFlashlightStateEnabled (`cmp byte [ebx+141B8h], 0`).
- **Used by:** `src/fixes/fps/flashlight_buckets.cpp: FlashlightBuckets` (#21).
- **Signature (Windows):** n/a, a field offset: `CShadowMgr::m_bSinglePassFlashlight` = 0x141b8.
- **Signature (Linux):** `CShadowMgr::m_bSinglePassFlashlight` = 0x141b8 (#214; found with IDA, see "Linux" above; each matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### sizeof( flashlight_node_t )

- **Module:** `bin/engine.dll`; Linux: the same stride (`lea esi, [edx+edx*2]; shl esi, 8`: `0x300`).
- **Function:** the FlashlightInfo_t node stride (`lea esi, [eax*3]; shl esi, 8`).
- **Used by:** `src/fixes/fps/flashlight_buckets.cpp: FlashlightBuckets` (#21).
- **Signature (Windows):** n/a, a field offset: `sizeof( flashlight_node_t )` = 0x300.
- **Signature (Linux):** `sizeof( flashlight_node_t )` = 0x300 (#214; found with IDA, see "Linux" above; each matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### flashlight_node_t::m_next

- **Module:** `bin/engine.dll`; Linux: the same offset (`movzx edx, word [eax+esi+2F2h]`).
- **Function:** the node's next index (`movzx eax, word [ecx+esi+2F2h]`).
- **Used by:** `src/fixes/fps/flashlight_buckets.cpp: FlashlightBuckets` (#21).
- **Signature (Windows):** n/a, a field offset: `flashlight_node_t::m_next` = 0x2f2.
- **Signature (Linux):** `flashlight_node_t::m_next` = 0x2f2 (#214; found with IDA, see "Linux" above; each matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### FlashlightInfo_t::m_MaterialBuckets

- **Module:** `bin/engine.dll`; Linux: the same offset (`lea edi, [eax+240h]`; the flush count at `+0x28c`, the elements at `+0x270`, as on Windows).
- **Function:** the node's CMaterialsBuckets (`lea edi, [ecx+esi+240h]`); its layout is `engine/material_buckets.h`.
- **Used by:** `src/fixes/fps/flashlight_buckets.cpp: FlashlightBuckets` (#21).
- **Signature (Windows):** n/a, a field offset: `FlashlightInfo_t::m_MaterialBuckets` = 0x240.
- **Signature (Linux):** `FlashlightInfo_t::m_MaterialBuckets` = 0x240 (#214; found with IDA, see "Linux" above; each matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xinput_get_state_call

- **Module:** `bin/inputsystem.dll`; Linux: none yet.
- **Function:** PollXDevices' indirect `call [XInputGetState]` for each slot (inputsystem `0x10006eb4`).
- **Used by:** `src/fixes/fps/xinput_throttle.cpp: XInputThrottle::install` (#21).
- **Signature (Windows):** `8B 47 2C 03 C0 8D 4C C7 0C 51 53 FF 15 ? ? ? ? 85 C0 0F 84`
- **Signature (Linux):** none yet, task 3.9.
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_xinput_get_state_pointer

- **Module:** `bin/inputsystem.dll`; Linux: none yet.
- **Function:** the operand of that `FF 15` call: the stored XInputGetState pointer (`0x100275f8`), filled from XInput1_3.dll at startup.
- **Used by:** `src/fixes/fps/xinput_throttle.cpp: XInputThrottle::install` (#21).
- **Signature (Windows):** n/a, an offset into `xinput_get_state_call`: `xref_xinput_get_state_pointer` = 13.
- **Signature (Linux):** none yet, task 3.9.
- **Matches:** n/a (read only after `xinput_get_state_call` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### input_system_interface, sleep_until_input_slot

- **Module:** `bin/inputsystem.dll` (hash above); Linux: `bin/linux32/inputsystem.so` (SHA-256 `68637105028c5444…`), with `bin/linux32/launcher.so` for the wait it hands on.
- **Function:** `CInputSystem::SleepUntilInput( int max_sleep_ms )`, `0x10001310`: slot 33 of the input system's vtable `0x10018394`, the object `InputSystemVersion001` names.
- **Used by:** `src/fixes/latency/no_focus_sleep.cpp: NoFocusSleep::install` (#563), which replaces the slot and passes a wait of 0 while the row is on.
- **Signature (Windows):** no byte signature: the interface `InputSystemVersion001` through inputsystem's `CreateInterface`, then vtable slot `sleep_until_input_slot` = 33. Install checks that the slot and its target are inside inputsystem.dll.
- **Signature (Linux):** the same: `InputSystemVersion001`, slot 33 (#565). The vtable is `0x37638` (the constructor `0x11110` stores it first; the factory `0x104a0` is `mov eax, 0x517a0; ret`, the object `0xdae0` registers under `InputSystemVersion001`). Entry 33 is `0x104f0`: `mov eax, [esp+4]; mov eax, [eax+0x98c]; mov edx, [eax]; mov [esp+4], eax; jmp [edx+0x68]`, a tail call that swaps `this` for the launcher's SDL manager and leaves the wait where it is. `+0x98c` is set in slot 0 (`Connect`, `0x10b30`) from the factory's `SDLMgrInterface001`. In `launcher.so`, `CSDLMgr`'s vtable (`0x49a24`, after its typeinfo `0x49a10`, name `7CSDLMgr`) has `0x37180` at entry 26 (`0x49a8c`): `mov dword [esp+4], 0; jmp SDL_WaitEventTimeout`, so the wait is `SDL_WaitEventTimeout( nullptr, max_sleep_ms )`: still one int in milliseconds, cdecl with `this` first as every GCC member call. Entries 28 to 32 (`0x11ed0` clears the button state, `0x10970`/`0x10990` map codes to names, `0x109a0`/`0x109c0` names to codes) are ResetInputState through StringToAnalogCode, the order Windows has before slot 33.
- **Matches:** n/a (a slot, not a scan).
- **How found:** REA (Ghidra 12.1.2) on the hashed binary. The string `InputSystemVersion001` (`0x1001829c`) has one registration, `0x10016de0`: `push name; push 0x10001300; mov ecx, 0x1002557c; call` (the interface list). The factory `0x10001300` is `mov eax, 0x10021708; ret`, the global object. Its static initializer `0x10016dc0` calls the constructor `0x100036a0`, whose first store is the vtable: `mov dword [esi], 0x10018394`. Entry 33 (`0x10018418`) is `0x10001310`.
- **Evidence:** REA `ev_75b5bd8e…` (string), `ev_5089a1a2…` (its references), `ev_f2f674c8…` (registration bytes), `ev_06bea92b…` (factory bytes), `ev_668d54c0…` (constructor), `ev_8bab30ce…` (vtable entries 32 to 35), `ev_d75e3092…` (the function), `ev_fda82455…` (its import). The function clamps a negative wait to `INFINITE` and calls `MsgWaitForMultipleObjects( 1, this + 0x3dc8, FALSE, wait, QS_ALLINPUT (0x4bf) )`, then `ret 4`: a thiscall with one int, the wait in milliseconds. SourceAutoRecord's offset table also names slot 33 (read for reference only).
- **Confidence:** `observed` (static), and confirmed in game: `tests/game/no_focus_sleep.cfg` in a hidden, unfocused game on Windows went from 600 frames in 31.0 s (19 fps) with the row off to 600 frames in 2.0 s (299 fps, the frame cap) with it on.
- **Status:** `verified on Windows`; Linux: `observed` (static, IDA 9 on the install's binaries) and the hook confirmed in game. `CEngine::Frame` (`engine.so` `0x578eb0`, the one function with the VPROF name `CEngine::Frame`) starts with `if( !game->IsActiveApp( ) && ... ) g_pInputSystem->SleepUntilInput( 50 )`, through `[vtable + 0x84]` (slot 33). In a hidden Linux copy (WSL, Xvfb) whose X focus a helper kept on the root window, the hooked slot was called about 10,700 times in 34 s, each with a wait of 50, passed on while the row was off and 0 once it was on; the row lists `active`, not unavailable. The frame rate there didn't change (600 frames in 85.8 s off, 86.2 s on): `SDL_WaitEventTimeout` returned almost at once in that software-rendered copy, so it never slept long. A Linux machine with a GPU and a real window manager is still owed for the frame-rate half.
- **Risks:** a game update that reorders the input system's virtuals moves the slot; the range checks keep a slot outside inputsystem.dll from being replaced, but a different function inside it would be. A changed interface version fails closed and is listed in `p2sr_status`.

### world_occluder_count

- **Module:** `bin/engine.dll`; Linux: `bin/linux32/engine.so` `0x4fd9d8`, in the function that also references `-buildmodelforworld` and `-buildcubemaps` (`0x4fd990`); it loads `host_state.worldbrush` (`0xbb3e5c`) after eight member stores.
- **Function:** RecomputeOccluderEdgeList loading host_state.worldbrush and reading its numoccluders (engine `0x10105b2b`).
- **Used by:** `src/fixes/fps/occlusion_skip.cpp: OcclusionSkip` (#21).
- **Signature (Windows):** `A1 ? ? ? ? 8B 50 24 8B 58 2C 89 55 D8 8B 50 3C 8B 40 28 48`
- **Signature (Linux):** `A1 ? ? ? ? C7 87 CC 00 00 00 00 00 00 00 C7 87 FC 00 00 00 00 00 00 00 C7 87 E0 00 00 00 00 00 00 00 C7 87 70 01 00 00 00 00 00 00 C7 87 84 01 00 00 00 00 00 00 C7 87 84 02 00 00 00 00 00 00 C7 87 98 02 00 00 00 00 00 00 C7 87 AC 02 00 00 00 00 00 00 8B 58 24 8B 50 2C 89 5D ? 8B 58 3C 8B 40 28` (#100; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_world_brush_pointer

- **Module:** `bin/engine.dll`; Linux: the `A1` operand of `world_occluder_count`.
- **Function:** the worldbrush pointer's address operand (`A1 imm32`, `0x1043f02c`).
- **Used by:** `src/fixes/fps/occlusion_skip.cpp: OcclusionSkip` (#21).
- **Signature (Windows):** n/a, an offset into `world_occluder_count`: `xref_world_brush_pointer` = 1.
- **Signature (Linux):** `xref_world_brush_pointer` = 1 (#100; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a (read only after `world_occluder_count` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### worldbrushdata_t::numoccluders

- **Module:** `bin/engine.dll`; Linux: numoccluders, `mov eax, [eax+28h]` at engine.so `0x4fda39`: the same offset as on Windows.
- **Function:** numoccluders in the world brush (`mov eax, [eax+28h]`).
- **Used by:** `src/fixes/fps/occlusion_skip.cpp: OcclusionSkip` (#21).
- **Signature (Windows):** n/a, a field offset: `worldbrushdata_t::numoccluders` = 0x28.
- **Signature (Linux):** `worldbrushdata_t::numoccluders` = 0x28 (#100; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### occluded_renderables_call

- **Module:** `portal2/bin/client.dll`; Linux: `portal2/bin/linux32/client.so` `0x953a21`: the only caller of ExtractOccludedRenderables (cdecl, `this` pushed last).
- **Function:** the only call to ExtractOccludedRenderables, inside CClientLeafSystem::BuildRenderablesList (client `0x100e66ba`).
- **Used by:** `src/fixes/fps/occlusion_skip.cpp: OcclusionSkip` (#21).
- **Signature (Windows):** `8B 55 FC 52 56 50 8B CF E8 ? ? ? ? 8B 8D ? ? ? ? 8B 95`
- **Signature (Linux):** `8B BD ? ? ? ? 57 56 50 53 E8 ? ? ? ? 83 C4 0C FF B5 ? ? ? ? FF 75 ? 57 56 50` (#100; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_occluded_renderables_call

- **Module:** `portal2/bin/client.dll`; Linux: the `E8` call in `occluded_renderables_call`.
- **Function:** offset of the E8 call in `occluded_renderables_call`; the call-site patch replaces those 5 bytes.
- **Used by:** `src/fixes/fps/occlusion_skip.cpp: OcclusionSkip` (#21).
- **Signature (Windows):** n/a, an offset into `occluded_renderables_call`: `xref_occluded_renderables_call` = 8.
- **Signature (Linux):** `xref_occluded_renderables_call` = 10 (#100; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a (read only after `occluded_renderables_call` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### occluded_renderables

- **Module:** `portal2/bin/client.dll`; Linux: client.so `0x9516c0`, ExtractOccludedRenderables: the only function referencing `r_occlusion` (a static ConVarRef behind `__cxa_guard_acquire`); the same 28-byte record loop and flag byte at +27 as Windows.
- **Function:** ExtractOccludedRenderables itself (client `0x100e21c0`); install checks the call targets exactly this function.
- **Used by:** `src/fixes/fps/occlusion_skip.cpp: OcclusionSkip` (#21).
- **Signature (Windows):** `55 8B EC 83 EC 08 F6 05 ? ? ? ? 01 75 16 83 0D ? ? ? ? 01 68 ? ? ? ? B9 ? ? ? ? E8 ? ? ? ? 8B 0D ? ? ? ? 33 C0 39 41 30 75 09 8B 45 08 8B E5 5D C2 0C 00`
- **Signature (Linux):** `55 89 E5 57 56 53 83 EC 1C 0F B6 05 ? ? ? ? 84 C0 0F 84 ? ? ? ? A1 ? ? ? ? 8B 7D 0C 8B 40 30 85 C0 0F 84` (#100; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### vgui_screen_draw_model

- **Module:** `portal2/bin/client.dll`; Linux: client.so `0xa5cfe0`: the non-virtual thunk (`sub [esp+4], 4; jmp`) to C_VGuiScreen::DrawModel (`0xa5ce40`). It is slot 9 of C_VGuiScreen's IClientRenderable vtable (offset-to-top -4, at `0x1254f88`, found through the typeinfo for `12C_VGuiScreen`), the same slot as on Windows. The pattern runs into the next function to make it unique; the thunk is in that one slot only.
- **Function:** C_VGuiScreen::DrawModel, renderable vtable slot 9, found through its one vtable entry (`Module::unique_slot`).
- **Used by:** `src/fixes/fps/vgui_screen_shadow_skip.cpp: VguiScreenShadowSkip::install` (#21).
- **Signature (Windows):** `55 8B EC 51 53 56 8B F1 8D 8E ? ? 00 00 E8 ? ? ? ? 8B D8 85 DB 75 0A 5E 33 C0 5B 8B E5 5D C2 08 00 8A 8E ? ? 00 00 8B 03 8B 40 6C`
- **Signature (Linux):** `83 6C 24 04 04 E9 ? ? ? ? 8D B6 00 00 00 00 8B 44 24 04 8B 0D ? ? ? ? 8B 80 FC 0A 00 00` (#100; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### current_view_id_store

- **Module:** `portal2/bin/client.dll`; Linux: client.so `0xd9a450`: the byte getter before CurrentViewID( ), whose `mov eax, [g_CurrentViewID]` reads `0x018b5174`. The getters sit in the same order as on Windows (six vector getters, a byte setter, a byte getter, then CurrentViewID at client.dll `0x101e5620`, which reads `0x10937f40`, the address the Windows `current_view_id_store` writes).
- **Function:** SetupCurrentView storing its view id into g_CurrentViewID (`89 3D imm32`).
- **Used by:** `src/fixes/fps/vgui_screen_shadow_skip.cpp: VguiScreenShadowSkip::install` (#21).
- **Signature (Windows):** `8B 40 68 8D 55 0C 52 89 3D ? ? ? ? FF D0 8B 0D ? ? ? ?`
- **Signature (Linux):** `0F B6 05 ? ? ? ? C3 8D B4 26 00 00 00 00 90 A1 ? ? ? ? C3` (#100; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_current_view_id

- **Module:** `portal2/bin/client.dll`; Linux: the `A1` operand in `current_view_id_store`.
- **Function:** the g_CurrentViewID address operand; VIEW_SHADOW_DEPTH_TEXTURE is 7 (`game::view_shadow_depth_texture`).
- **Used by:** `src/fixes/fps/vgui_screen_shadow_skip.cpp: VguiScreenShadowSkip::install` (#21).
- **Signature (Windows):** n/a, an offset into `current_view_id_store`: `xref_current_view_id` = 9.
- **Signature (Linux):** `xref_current_view_id` = 17 (#100; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a (read only after `current_view_id_store` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### view_render

- **Module:** `portal2/bin/client.dll`; Linux: `portal2/bin/linux32/client.so` `0xd8c570`, CViewRender::Render (it enters the `CViewRender::Render` VProf scope), in slot 5 of the only vtable that refers to the typeinfo `11CViewRender` (`0x142c5a0`).
- **Function:** CViewRender::Render, whose address is the CViewRender vtable's slot 5 (found through `unique_slot`).
- **Used by:** `src/fixes/fps/view_render.h: view_render_slot` (#21).
- **Signature (Windows):** `55 8B EC 81 EC 70 01 00 00 53 56 57 8B F9 8B 0D ? ? ? ? 89 7D F4 FF 15 ? ? ? ? 33 F6 88 45 FB 84 C0 74 1A 8B 0D ? ? ? ? 6A 04 56 68 ? ? ? ? 56 68`
- **Signature (Linux):** `55 89 E5 57 56 53 81 EC 9C 01 00 00 A1 ? ? ? ? 89 85 5C FE FF FF 85 C0 0F 85 ? ? ? ? C7 85 9C FE FF FF 00 00 00 00 8B 45 08` (#215; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### vmt_view_render

- **Module:** `portal2/bin/client.dll`; Linux: slot 5 there too: the CViewRender vtable has no virtual destructor before it.
- **Function:** CViewRender::Render's vtable slot, the base the two slots below are relative to.
- **Used by:** `src/fixes/fps/view_render.h: view_render_slot` (#21).
- **Signature (Windows):** n/a, a vtable slot: `vmt_view_render` = 5.
- **Signature (Linux):** `vmt_view_render` = 5 (#215; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### vmt_render_view

- **Module:** `portal2/bin/client.dll`; Linux: slot 6, `0xda6230` (the `CViewRender::RenderView` VProf scope).
- **Function:** CViewRender::RenderView's vtable slot (partner view).
- **Used by:** `src/fixes/fps/partner_view.cpp: PartnerView` (#21).
- **Signature (Windows):** n/a, a vtable slot: `vmt_render_view` = 6.
- **Signature (Linux):** `vmt_render_view` = 6 (#215; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### vmt_update_shadow_depth

- **Module:** `portal2/bin/client.dll`; Linux: slot 29, `0xda2f90` (it counts "shadow depth textures rendered" and takes this, color, depth and the view).
- **Function:** CViewRender::UpdateShadowDepthTexture's vtable slot (depth reuse).
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a vtable slot: `vmt_update_shadow_depth` = 29.
- **Signature (Linux):** `vmt_update_shadow_depth` = 29 (#215; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### globals_frame

- **Module:** `portal2/bin/client.dll`; Linux: client.so `0xda39e1`, in the per-view function that calls SetupCurrentView (`0xd9def0`) with the view's origin (`+0x70`) and angles (`+0x7c`): it stores `gpGlobals->framecount - 1` (gpGlobals `0x18ab550`).
- **Function:** CViewRender's per-view prologue reading gpGlobals->framecount.
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** `55 8B EC 51 A1 ? ? ? ? 53 56 57 8B F9 8B 48 04 49 89 0D ? ? ? ? 8B 0D ? ? ? ? 8B 11`
- **Signature (Linux):** `A1 ? ? ? ? 83 EC 0C 8B 40 04 83 E8 01 A3 ? ? ? ? A1 ? ? ? ? 8B 10 50 FF 52 38` (#215; found with IDA, see "Linux" above; matches once).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_globals_pointer

- **Module:** `portal2/bin/client.dll`; Linux: the first `A1` operand.
- **Function:** the gpGlobals pointer's address operand (`A1 imm32`).
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, an offset into `globals_frame`: `xref_globals_pointer` = 5.
- **Signature (Linux):** `xref_globals_pointer` = 1 (#215; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a (read only after `globals_frame` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CGlobalVarsBase::framecount

- **Module:** `portal2/bin/client.dll`; Linux: `+4`, as on Windows.
- **Function:** framecount in CGlobalVarsBase (`mov ecx, [eax+4]`).
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CGlobalVarsBase::framecount` = 4.
- **Signature (Linux):** `CGlobalVarsBase::framecount` = 4 (#215; found with IDA, see "Linux" above; matches once).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::x

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup's x (an int; every field is followed by its m_nUnscaled twin).
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::x` = 0x00.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::y

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup's y (an int; every field is followed by its m_nUnscaled twin).
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::y` = 0x08.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::width

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup's width (an int; every field is followed by its m_nUnscaled twin).
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::width` = 0x10.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::height

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup's height (an int; every field is followed by its m_nUnscaled twin).
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::height` = 0x18.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::m_nUnscaledX

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup's unscaled x, the rect before mat_viewportscale, which the slot's finished picture covers.
- **Used by:** `src/fixes/fps/partner_view.cpp: PartnerView` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::m_nUnscaledX` = 0x04.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::m_nUnscaledY

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup's unscaled y, the rect before mat_viewportscale, which the slot's finished picture covers.
- **Used by:** `src/fixes/fps/partner_view.cpp: PartnerView` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::m_nUnscaledY` = 0x0c.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::m_nUnscaledWidth

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup's unscaled width, the rect before mat_viewportscale, which the slot's finished picture covers.
- **Used by:** `src/fixes/fps/partner_view.cpp: PartnerView` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::m_nUnscaledWidth` = 0x14.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::m_nUnscaledHeight

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup's unscaled height, the rect before mat_viewportscale, which the slot's finished picture covers.
- **Used by:** `src/fixes/fps/partner_view.cpp: PartnerView` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::m_nUnscaledHeight` = 0x1c.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::m_bOrtho

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup::m_bOrtho.
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::m_bOrtho` = 0x20.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::m_OrthoLeft

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** the start of CViewSetup's ortho rect (four floats).
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::m_OrthoLeft` = 0x24.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### the end of CViewSetup::m_OrthoBottom

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** the end of that rect.
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `the end of CViewSetup::m_OrthoBottom` = 0x34.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::m_bViewToProjectionOverride

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** m_bViewToProjectionOverride, a bool: only its first byte is written, the three after it are leftover stack (the cross-frame key bug p2boost fixed).
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::m_bViewToProjectionOverride` = 0x34.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::fov

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup::fov, the start of the projection block the depth key compares.
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::fov` = 0x68.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::origin

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup::origin (Vector).
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::origin` = 0x70.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::angles

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup::angles (QAngle).
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::angles` = 0x7c.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::zNear

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup::zNear.
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::zNear` = 0x88.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::zFar

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup::zFar.
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::zFar` = 0x8c.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::m_flAspectRatio

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** CViewSetup::m_flAspectRatio.
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::m_flAspectRatio` = 0x98.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::m_unknown_bc

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** the end of the projection block (fov through the far planes).
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::m_unknown_bc` = 0xbc.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewSetup::m_draw_flags

- **Module:** `portal2/bin/client.dll`; Linux: none yet.
- **Function:** the draw-flags byte ComputeShadowDepthTextures writes for a light.
- **Used by:** `src/fixes/fps/shadow_depth_reuse.cpp: ShadowDepthReuse` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewSetup::m_draw_flags` = 0x100.
- **Signature (Linux):** the same offset (#215): CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does; the origin (`+0x70`), angles (`+0x7c`) and draw flags (`+0x100`) were checked in client.so's code.
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### CViewRender::m_UserView

- **Module:** `portal2/bin/client.dll`; Linux: client.so, CViewRender (vtable `0x142c5a0`, #541).
- **Function:** CViewRender's first CViewSetup, one per split-screen slot.
- **Used by:** `src/fixes/fps/partner_view.cpp: PartnerView` (#21).
- **Signature (Windows):** n/a, a field offset: `CViewRender::m_UserView` = 4.
- **Signature (Linux):** the same offset, `CViewRender::m_UserView` = 4 (#541): GetViewSetup( slot ), slot 12 of CViewRender's vtable (`0x142c5d0` holds `0xd8a5d0`), returns `this + 4 + slot * 0x104` (`imul eax, 0x104; lea eax, [ecx+eax+4]`), the slot coming from `IVEngineClient::GetActiveSplitScreenPlayerSlot` (`+0x1fc`) when it is -1. Slot 5 of the same vtable is `view_render` (`0xd8c570`).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### sizeof( CViewSetup )

- **Module:** `portal2/bin/client.dll`; Linux: client.so, CViewRender (#541).
- **Function:** the stride between those CViewSetups.
- **Used by:** `src/fixes/fps/partner_view.cpp: PartnerView` (#21).
- **Signature (Windows):** n/a, a field offset: `sizeof( CViewSetup )` = 0x104.
- **Signature (Linux):** the same stride, `sizeof( CViewSetup )` = 0x104 (#541): the `imul` in GetViewSetup above, and some 30 other `imul reg, 0x104` in CViewRender's functions (`0xd8a5e0` to `0xd8cc21`). CViewSetup holds only ints, floats and bools, so GCC lays it out as MSVC does (#215).
- **Matches:** n/a.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### split_view_player

- **Module:** `portal2/bin/client.dll`; Linux: client.so `0xd7ea70` (#541).
- **Function:** GetSplitScreenViewPlayer( slot ): the local-slot bitmask test, else the remote (+remote_view) player assigned to the slot.
- **Used by:** `src/fixes/fps/partner_view.cpp: PartnerView` (#21).
- **Signature (Windows):** `55 8B EC 8B 45 08 8B C8 83 E1 1F BA 01 00 00 00 D3 E2 8B C8 C1 F9 05 85 14 8D ? ? ? ? 74 0B 50 E8 ? ? ? ? 83 C4 04 5D C3 8B 04 85 ? ? ? ? 5D C3`
- **Signature (Linux):** `8B 4C 24 04 B8 01 00 00 00 89 CA D3 E0 C1 FA 05 23 04 95 ? ? ? ? 75 0F 8B 04 8D ? ? ? ? C3` (#541), the whole function at `0xd7ea70`: `mov ecx, [esp+4]` (the slot), `1 << cl` tested against `mask[slot >> 5]` (`and eax, [edx*4+0x198fbe4]`); set, it tail-jumps to the local player getter `0x9c4190`, otherwise it returns `remote[slot]` (`mov eax, [ecx*4+0x198fbd8]`). Found from `C_PortalGhostRenderable::GetToolRecordingState` (the VProf string at `0x12d0420`, function `0xb9d8d0`), which calls it with `GetActiveSplitScreenPlayerSlot( )` as the Windows copy (`0x10281d60`) calls `0x101cc8e0`; 16 calls in all. One match in IDA's search and in a byte scan of the whole file.
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_split_view_local_mask

- **Module:** `portal2/bin/client.dll`; Linux: client.so (#541).
- **Function:** the local-slot bitmask's address operand.
- **Used by:** `src/fixes/fps/partner_view.cpp: PartnerView` (#21).
- **Signature (Windows):** n/a, an offset into `split_view_player`: `xref_split_view_local_mask` = 26.
- **Signature (Linux):** `xref_split_view_local_mask` = 19 (#541): the `and eax, [edx*4+disp32]` operand, `0x198fbe4` in the analysed file.
- **Matches:** n/a (read only after `split_view_player` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### xref_split_view_remote_players

- **Module:** `portal2/bin/client.dll`; Linux: client.so (#541).
- **Function:** the remote-player table's address operand.
- **Used by:** `src/fixes/fps/partner_view.cpp: PartnerView` (#21).
- **Signature (Windows):** n/a, an offset into `split_view_player`: `xref_split_view_remote_players` = 46.
- **Signature (Linux):** `xref_split_view_remote_players` = 28 (#541): the `mov eax, [ecx*4+disp32]` operand, `0x198fbd8` in the analysed file, 12 bytes before the mask.
- **Matches:** n/a (read only after `split_view_player` matched once).
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### materials_end_frame

- **Module:** `bin/materialsystem.dll`; Linux: `bin/linux32/materialsystem.so` `0x4bba0`.
- **Function:** CMaterialSystem::EndFrame; the ring reads every operand it needs from the body (`engine/interfaces/material_system.h` op_*, each checked against its opcode byte) and hooks the live vtable entry that holds this address.
- **Used by:** `src/fixes/fps/queued_frames_install.cpp: QueuedFrames::install` (#21).
- **Signature (Windows):** `55 8B EC 83 EC 0C 56 8B F1 FF 15 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 06 8B 90 00 02 00 00 8B CE FF D2 84 C0 0F 84`
- **Signature (Linux):** `55 89 E5 57 56 53 83 EC 2C 8B 75 08 E8 ? ? ? ? 84 C0 74 1E 8B 06 8B 80 00 02 00 00 3D ? ? ? ? 0F 85 ? ? ? ? 0F B6 86 7F 2B 00 00 84 C0` (#216; one match in IDA's byte search; the call and the `cmp eax, imm` are relocated, so wildcards).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### materials_begin_frame

- **Module:** `bin/materialsystem.dll`; Linux: `bin/linux32/materialsystem.so` `0x45b10`.
- **Function:** CMaterialSystem::BeginFrame, which flips the render-data stacks (`1 - index`); hooked the same way.
- **Used by:** `src/fixes/fps/queued_frames_install.cpp: QueuedFrames::install` (#21).
- **Signature (Windows):** `55 8B EC 83 EC 0C 57 8B F9 FF 15 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 07 8B 90 00 02 00 00 8B CF FF D2 84 C0 0F 85`
- **Signature (Linux):** `55 89 E5 57 56 53 83 EC 1C 8B 75 08 E8 ? ? ? ? 84 C0 74 1E 8B 06 8B 80 00 02 00 00 3D ? ? ? ? 0F 85 ? ? ? ? 0F B6 86 7F 2B 00 00 84 C0` (#216; one match; it differs from EndFrame's in its frame size).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### materials_queued_context_ctor

- **Module:** `bin/materialsystem.dll`; Linux: none: GCC inlines the constructor (into the `CMaterialSystem` constructor `0x490f0` and `CreateRenderContext` `0x47070`).
- **Function:** CMatQueuedRenderContext's constructor, run on the ring's private third context.
- **Used by:** `src/fixes/fps/queued_frames_install.cpp: QueuedFrames::install` (#21).
- **Signature (Windows):** `56 57 8B F1 E8 ? ? ? ? 8D 8E F0 01 00 00 C7 06 ? ? ? ? C7 46 04 ? ? ? ? E8 ? ? ? ? 0F 57 C0 33 FF F3 0F 11 86 50 02 00 00`
- **Signature (Linux):** null (#216): the GCC layout names `IMaterialSystem::CreateRenderContext`'s slot, 118 (`0x1199e0` in the vtable at `0x119808`), which builds, initialises and begins a queued context with the engine's allocator.
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### `queued_context_call_stack` (layout field, #801)

- **Module:** `bin/materialsystem.dll` (`b8f69f58…`): `0x1f8`; Linux: `bin/linux32/materialsystem.so`: `0x1f8` too (#811), see below.
- **Function:** the third context's release. The constructor (`materials_queued_context_ctor`, `0x100131c0`) builds a `CMatCallQueue` at `+0x1f0` (`0x1000efb0`), whose `CMemoryStack` at `+8` it initialises as "CMatCallQueue.m_Allocator[%d]": 8 MB reserved, 256 KB committed. The context's Shutdown (`0x100235f0`, EndFrame `+0x536`) terms only `m_Vertices` and `m_Indices` (`+0x264`, `+0x28c`), which Init (`0x10024a90`, EndFrame `+0x476`) reserves again; nothing but a destructor terms the call queue's stack, and the client never runs one. So the ring terms `+0x1f8` with `materials_memory_stack_term` (`0x10076e60`, the same `CMemoryStack::Term` Shutdown calls) before freeing the context.
- **Why it matters:** a savestate releases the context and the next queued frame makes a new one. Before this, each pair of save and load leaked about 8 MB of address space. A 50-round loop on sp_a1_intro3 hit materialsystem's "OUT OF MEMORY" assert after 36 saves (tier0 wrote a minidump, `QueuedFrames::ensure_private_context` on the stack), and each savestate grew by 1 MB.
- **Linux (#811):** `CreateRenderContext` (`IMaterialSystem` slot 118, `0x47070`) allocates the queued context (type 1, 0x2a0 bytes), and builds its `CMatCallQueue` at `+496` (`0x1f0`) with `0x4e770`. That constructor initialises the `CMemoryStack` at `+8` as "CMatCallQueue.m_Allocator[%d]" through `materials_memory_stack_init` (`0xb52c0`): 8 MB reserved, 64 KB committed at a time, 256 KB initial. The stack is at `+0x1f8`, as on Windows. The context's Shutdown (`0x6f460`) terms only the stacks at `+604` and `+636` (`m_Vertices`, `m_Indices`) with `materials_memory_stack_term` (`0xb5180`), never `+0x1f8`. So the GCC layout sets `queued_context_call_stack = 0x1f8`, and `QueuedFrames::release_context` terms it on both paths before the context is freed (`g_pMemAlloc->Free` on Linux).
- **Linux evidence:** IDA (idalib) on `H:\Claude\p2-linux-re\materialsystem.so` (copied out of the WSL Linux install): the string "CMatCallQueue.m_Allocator[%d]" (`0x1190e3`), with three xrefs (`0x499c0` and `0x4c9b0`, two other functions that build a call queue inline, not on this path, and `0x4e770`, the call queue constructor that `0x47070` calls); the pseudocode of `0x47070`, `0x4e770` and `0x6f460`; and the seven xrefs to `0xb5180`, none of them with `+0x1f8`.
- **Evidence:** IDA (idalib) on a copy of the binary: the constructor, Init and Shutdown above, and `find_bytes` for the stack-term signature (one match, `0x10076e60`).
- **Status:** verified in game on Windows: `tests/game/savestate_loop.ps1` passes 150 saves and loads on 3 maps, with the savestate's size flat per map.
- **Status (Linux, #811):** verified in game on Linux (native Linux Portal 2 under WSL, hidden on a virtual display, muted, `-ip 127.0.0.1`, 2026-12-07) with the same scenario, run one map per test because the slower copy doesn't fit three maps in the test mode's 300 s limit. All three maps passed with no crash:
  - sp_a1_intro3: 60 saves and 60 loads, every savestate 538 MB.
  - sp_a2_laser_intro: 50 and 50; the size settled once, from 528 to 545 MB after nine saves, then stayed at 545 MB.
  - sp_a3_jump_intro: 50 and 50, 518 MB.
  - The game's address space (`VmSize`, sampled every 5 s) stayed flat within each run, at about 3.5 to 3.65 GB, instead of growing 8 MB per round.

### materials_lock_render_data

- **Module:** `bin/materialsystem.dll`; Linux: `bin/linux32/materialsystem.so` `0x7c7c0`, the render-data allocator (the function that warns "MaterialSystem: Out of memory in render data!").
- **Function:** CMatRenderContextBase::LockRenderData, which names the render-data stack index and the two static CMemoryStacks.
- **Used by:** `src/fixes/fps/queued_frames_install.cpp: QueuedFrames::install` (#21).
- **Signature (Windows):** `55 8B EC 51 A1 ? ? ? ? 53 56 8D 34 80 8B 04 F5 ? ? ? ? 89 4D FC 8B 4D 08 8D 34 F5 ? ? ? ? 3B C8 0F 46 C8`
- **Signature (Linux):** `55 57 56 53 83 EC 0C 8B 35 ? ? ? ? 8B 54 24 24 8B 6C 24 20 89 F0 C1 E0 05 8D 88 ? ? ? ? 8B B8 ? ? ? ? 8B 59 1C` (#216; one match): the stack index is the operand at +9 (`mov esi, [0x188ec4]`), the stacks the one at +0x1c (`lea ecx, [eax + 0x188ee0]`), each stack 0x20 bytes.
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### materials_memory_stack_init

- **Module:** `bin/materialsystem.dll` (tier0's CMemoryStack, linked statically); Linux: `bin/linux32/materialsystem.so` `0xb52c0`.
- **Function:** CMemoryStack::Init, for the ring's third stack.
- **Used by:** `src/fixes/fps/queued_frames_install.cpp: QueuedFrames::install` (#21).
- **Signature (Windows):** `55 8B EC 8B 45 0C 83 EC 24 53 56 8B F1 8B 4D 18 83 C1 03 57 8B 7D 08 83 E1 FC C6 46 11 00 89 46 18 89 4E 1C`
- **Signature (Linux):** `55 57 56 53 83 EC 14 8B 74 24 28 8B 5C 24 3C 8B 44 24 30 C6 46 11 00 89 46 18 8D 43 03 83 E0 FC 89 46 1C` (#216; one match; called with the names "CMatRenderContextBase::sm_RenderData[0]" and "[1]" at `0x7d60e` / `0x7d62a`).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### materials_memory_stack_term

- **Module:** `bin/materialsystem.dll` (tier0's CMemoryStack, linked statically); Linux: `bin/linux32/materialsystem.so` `0xb5180`.
- **Function:** CMemoryStack::Term, to release it.
- **Used by:** `src/fixes/fps/queued_frames_install.cpp: QueuedFrames::install` (#21).
- **Signature (Windows):** `53 56 8B F1 8B 4E 0C 33 DB 3B CB 74 ? 3B 4E 04 73 ? 8B 56 1C 4A 8B C2 F7 D0 23 C2 03 C1 3B C1 72 ? 3B 06 77 ? 89 06 38 5E 11`
- **Signature (Linux):** `53 83 EC 08 8B 5C 24 10 8B 43 0C 85 C0 74 ? 3B 43 04 72 ? 8B 15 ? ? ? ? 83 EC 08 83 E0 FC 8B 0A FF 70 FC 52 FF 51 08 C7 43 0C 00 00 00 00` (#216; one match; the context shutdown `0x6f460` calls it on both render-data stacks once the last context goes).
- **Matches:** exactly one per p2boost; enforced at runtime by `Module::find` (a second match fails closed). Not re-counted in the client.
- **How found:** carried over from p2boost (`game_profile.h` and the comments above each use); p2boost found it with Ghidra on the hashed binaries above (its `research/` notes).
- **Evidence:** p2boost's `technical.md` (ported as `docs/performance.md`) and code comments; no REA evidence in the client yet.
- **Confidence:** `inferred` (p2boost verified it on the same binaries; not checked here).
- **Status:** `unverified: carried over from p2boost, not re-checked with REA in the client`.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### materials_force_single_threaded

- **Module:** `bin/materialsystem.dll` (SHA-256 above); Linux: `bin/linux32/materialsystem.so` `0x49e40`.
- **Function:** CMaterialSystem::ForceSingleThreaded (RVA `0xd360`, not a vtable entry), named by its
  `Error( "Can't force single thread from within thread!\n" )` and `Warning( "Forcing queued mode off!\n" )`
  strings. It waits for `m_pActiveAsyncJob` (+0x2bbc) only while the job's status (+0xc) is 1, 2 or 4,
  sets the TLS render context to the hardware context (+0x22f4), runs `EndQueue( true )` and then
  `Shutdown` on the two embedded queued contexts (+0x2534, stride 0x2b8) only, and sets the thread mode
  (+0x2aa8) to 0 and `m_bForceSingleThreaded` (+0x2bb4). The frame-queue ring detours it to drain first
  (#201).
- **Used by:** `src/fixes/fps/queued_frames_install.cpp: QueuedFrames::install` / `QueuedFrames::ForceSingleThreaded` (#201).
- **Signature (Windows):** `57 8B F9 FF 15 ? ? ? ? 84 C0 75 0E 68 ? ? ? ? FF 15 ? ? ? ? 83 C4 04 8B 07 8B 50 38 8B CF FF D2 85 C0 0F 84 ? ? ? ? 8B 8F BC 2B 00 00`;
  `materials_force_single_threaded_prologue` = 9: `push edi; mov edi, ecx; call [ThreadInMainThread]`,
  three whole instructions with no relative operand, so the detour can move them.
- **Signature (Linux):** `57 56 53 83 EC 10 8B 74 24 20 E8 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 06 8B 40 38 3D ? ? ? ? 0F 85 ? ? ? ? 8B 86 74 2A 00 00` (#216; one match); the prologue moved is `push edi; push esi; push ebx; sub esp, 10h`, 6 bytes, none relative.
- **Matches:** exactly one in the module (counted over the whole mapped image of the hash above; the
  prefix without the `8B 8F BC 2B 00 00` tail is unique too). `Module::find` enforces it at runtime.
- **Callers:** direct calls only, from CMaterialSystem vtable slots 19 (the per-frame config update
  EndFrame calls, through slot 20's config override when a change needs it), 20, 30, 79, 80 and 135
  (the function with the "Allow Threading" / "Disallow Threading" strings). A test build that printed
  the return address showed `save` and `load` reaching it from slot 135, between frames, with the ring
  active; after a load the config update (slot 19) reached it with the ring active too.
- **How found:** crash dumps of #201 (worker thread, `CallQueued` loop at RVA `0x23ee0` calling
  CMemberFunctor0's run at `0x13e90`, which jumps through the vcall thunk at `0xcfc0` on an object with a
  null or garbage vtable) all replayed the ring's private (heap) context. The member pointer `0xcfc0` is
  queued only by `CCallQueueExternal` (vtable `0x1009ac5c`, the context's `GetCallQueue` queue) and by a
  call on the hardware context. Following who replays or shuts down the engine's queued contexts outside
  EndFrame (callers of EndQueue `0x25080` and Shutdown `0x235f0`) led here.
- **Evidence:** REA (Ghidra 12.1.2) on the hash above: pseudocode of `0x1000d360`
  `ev_2152b8c576bc44ac3c1d48af0e35a85dc3486ddcf083ce2d027967a41ed239b0`, of EndFrame `0x10012a70`
  `ev_4954f070ccc648a745b6829aab98033ad67dd0175e9a59437f9e59cd6512c077` (it reads the thread mode only
  after the slot-19 hook, so a mode switch there skips the flip), of the config override `0x100113a0`
  `ev_7453f6d7d02f2378a21c43d395ad25a7fc9b364fe2e42be98fae5738c3344c07`, of BeginQueue `0x100236a0`
  `ev_8f65d72f873ee19331e4d313d84fec184614732078d4bd5f11a9cd06ecb6a725` (it copies state and never clears
  the call queue); xrefs to the thunk `0x1000cfc0` `ev_064b8df68c8e20cf32afce00aeb739077f1a056eb09618390bebaf14e22f7f27`.
  Runtime: an instrumented build logged every drain the force caused (16 in 4 runs of the #201 repro): the
  one run that crashed was the only one where the private context was recording when it ran.
- **Confidence:** `observed` (static analysis of the shipped binary, and the in-game runs above).
- **Status:** `verified` in the client (REA and the #201 game runs).
- **Risks:** a game update moves it; the ring then fails closed (it doesn't install without the detour)
  and is listed in `p2sr_status`.

### materials_cache_used_slot (#1462)

- **Module:** `bin/materialsystem.dll` (SHA-256 `80f5257f…5624`); the caller in `portal2/bin/client.dll`
  (`64350581…8a8f`).
- **Function:** IMaterialSystem::CacheUsedMaterials, vtable slot 78 (`0x10010320`, the entry before
  `ReloadTextures`, slot 79, `0x1000d920`). It calls the current render context's slot 226 (`+0x388`),
  precaches every material with a reference count above 0, and when `mat_forcemanagedtextureintohardware`
  (ConVar at `0x1010b820`, default 1) is set, tail-calls the texture manager's slot 27 (`0x10044fa0`).
  That binds every texture the manager lists to the `engine/preloadtexture` material's `$basetexture`
  (`0x1003f120`) and draws a quad with it; with `mat_queue_mode 2` each bind is a queued
  `CMaterialVar::SetTextureValue` (`CMaterialVar` slot 15, `0x1001b2a0`), which takes a reference on the
  texture (`CTexture` slot 10) when the render thread runs it.
- **The crash (#1462):** client.dll's `FrameStageNotify` (call at `0x100d6aa6`) calls `0x100d0cf0`, which
  calls slot 78 whenever its flag `0x109a922a` is set; three string-table change callbacks set it
  (`0x100d1553`, `0x100d1576`, `0x100d84c1`). A demo started inside a level asks the server for a full
  update. On Bridge Testing in split screen that update deletes a vgui screen's panel, which closes its
  Bink video (`media/insert_disk`) on the main thread: the video material's release is queued. In the same
  frame the string tables change and CacheUsedMaterials queues a bind of every listed texture, the video's
  three planes included. The render thread then runs the release, which frees the planes (`CTexture`
  destructor `0x10033c80`), and next the bind of a freed plane, which calls through what the freed memory
  now holds (`eip 0x01400001`). The engine's own `ReloadMaterials( nullptr )` (slot 80) calls
  `ForceSingleThreaded` before its CacheUsedMaterials, so its pass never races the queue; the client's
  call doesn't.
- **Used by:** `src/fixes/fps/material_cache_flush.cpp`: the slot is replaced; on the main thread the hook calls
  `ForceSingleThreaded` (the `materials_force_single_threaded` signature above, found before the
  frame-queue ring detours it) and then the original. ForceSingleThreaded returns at once when the mode is
  already single-threaded, so loads and `ReloadMaterials` pay nothing; queued mode resumes from the next
  EndFrame, as after a save.
- **Signature (Windows):** n/a, interface slot `materials_cache_used_slot = 78`.
- **Signature (Linux):** the same slot, 78 (#1466). IDA on `materialsystem.so` (`b3926e46…`) and
  `client.so` (`4fac338d…`):
  - `CMaterialSystem`'s vtable (`0x119800`, slot 0 at `0x119808`) holds `0x48110` in slot 78. It
    calls the render context at `+0x388` (slot 226), precaches every material with a reference
    count above 0, and under a ConVar (`[0x185f9c]`) tail-calls the texture manager's slot 27.
  - The preload, `0x9a610`, takes the `engine/preloadtexture` material's `$basetexture` and binds
    every listed texture to it, as on Windows.
  - `ReloadMaterials` (`0x4bb20`) calls `ForceSingleThreaded` (`0x49e40`) before `0x48110`.
  - `CHLClient::FrameStageNotify` (`0x93c4e0`) calls the slot (`+0x138`, `0x93c537`) with nothing
    before it, when the flag `0x190861c` is set; three callbacks set it (`0x937720`, `0x937870`,
    `0x93d540`).
- **How found:** the crash dumps (render-thread pool worker, `materialsystem+0x1b32b` in slot 15 from the
  queue thunk `+0x24d8e`), then Frida on the hidden game: the Bink open and close stacks, the client's
  CacheUsedMaterials call 11 ms after the close in the same frame, the queued destructor of the three
  planes, then the bind of the freed one. A run with the fix installed logged the client's call with mode 2
  and no crash in two recorded split-screen starts of the map.
- **Evidence:** REA (Ghidra 12.2): CacheUsedMaterials' pseudocode
  `ev_76bca4d112029b9ce22002f160eeead3838f51ba310aac3bca09b1d415c40af0`, the texture manager's preload
  `ev_1e566312df052a00ef0b6245a79ed7b86c4daf48b58bdfe6087a91760fbd5595`, client.dll's caller `0x100d0cf0`
  `ev_a8c1ed78da928e686ffdd977728b7b2f1a679b93b2de7e8bf83c00ed97c6ada6`; the Frida sessions are in
  `research/rea/material-cache-flush-1462.evidence.json` (gitignored).
- **Confidence:** `observed`. **Status:** `verified` on Windows (`tests/game/load_delay.cfg`).
- **Risks:** a game update moves the slot; the install checks the entry lies in materialsystem and fails
  closed otherwise, listed in `p2sr_status`.

### thread_module

- **Module:** `kernel32.dll` (Windows); Linux: `ld-linux.so.2` (the dynamic linker, the game's `PT_INTERP`).
- **Function:** the OS module whose exports the engine uses for its render-context TLS slot and job events; looked up with `os::find_module` (never loaded by the client).
- **Used by:** `src/fixes/fps/queued_frames_install.cpp: QueuedFrames::install` (#21).
- **Signature (Windows):** n/a, an export name: `kernel32.dll`.
- **Signature (Linux):** `ld-linux.so.2` (#216).
- **Matches:** n/a (`GetProcAddress` through `os::module_export`).
- **How found:** p2boost calls these Win32 functions directly; the ring needs the same functions the engine uses for its TLS index and job events, so the client resolves them by name instead of including `<Windows.h>` in fixes/.
- **Evidence:** public Win32 API; no REA needed.
- **Confidence:** `observed` (documented OS API).
- **Status:** `verified` as API names; the use is unverified in game.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### tls_get_value_export

- **Module:** `kernel32.dll` (Windows); Linux: null, see `tls_address_export`.
- **Function:** TlsGetValue: reads the TLS slot whose index EndFrame's body holds (op_tls).
- **Used by:** `src/fixes/fps/queued_frames_install.cpp: QueuedFrames::install` (#21).
- **Signature (Windows):** n/a, an export name: `TlsGetValue`.
- **Signature (Linux):** null (#216): GCC's build uses `tls_address_export`, `__tls_get_addr`.
- **Matches:** n/a (`GetProcAddress` through `os::module_export`).
- **How found:** p2boost calls these Win32 functions directly; the ring needs the same functions the engine uses for its TLS index and job events, so the client resolves them by name instead of including `<Windows.h>` in fixes/.
- **Evidence:** public Win32 API; no REA needed.
- **Confidence:** `observed` (documented OS API).
- **Status:** `verified` as API names; the use is unverified in game.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### tls_set_value_export

- **Module:** `kernel32.dll` (Windows); Linux: null, see `tls_address_export`.
- **Function:** TlsSetValue: switches the recording context as EndFrame does.
- **Used by:** `src/fixes/fps/queued_frames_install.cpp: QueuedFrames::install` (#21).
- **Signature (Windows):** n/a, an export name: `TlsSetValue`.
- **Signature (Linux):** null (#216): the slot is written through the address `__tls_get_addr` returns.
- **Matches:** n/a (`GetProcAddress` through `os::module_export`).
- **How found:** p2boost calls these Win32 functions directly; the ring needs the same functions the engine uses for its TLS index and job events, so the client resolves them by name instead of including `<Windows.h>` in fixes/.
- **Evidence:** public Win32 API; no REA needed.
- **Confidence:** `observed` (documented OS API).
- **Status:** `verified` as API names; the use is unverified in game.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### wait_for_object_export

- **Module:** `kernel32.dll` (Windows); Linux: null, see `event_wait_export`.
- **Function:** WaitForSingleObject: a frame job waits on the previous job's completion event (CJob +0x28).
- **Used by:** `src/fixes/fps/queued_frames_install.cpp: QueuedFrames::install` (#21).
- **Signature (Windows):** n/a, an export name: `WaitForSingleObject`.
- **Signature (Linux):** null (#216): `event_wait_export`, tier0's `_ZN17CThreadSyncObject4WaitEj`.
- **Matches:** n/a (`GetProcAddress` through `os::module_export`).
- **How found:** p2boost calls these Win32 functions directly; the ring needs the same functions the engine uses for its TLS index and job events, so the client resolves them by name instead of including `<Windows.h>` in fixes/.
- **Evidence:** public Win32 API; no REA needed.
- **Confidence:** `observed` (documented OS API).
- **Status:** `verified` as API names; the use is unverified in game.
- **Risks:** a game update moves it; the fix that needs it then fails closed and is listed in `p2sr_status`.

### tls_address_export, event_wait_export, mem_alloc_export (Linux)

- **Module:** `ld-linux.so.2` (`__tls_get_addr`); `bin/linux32/libtier0.so` (`_ZN17CThreadSyncObject4WaitEj`, `g_pMemAlloc`). Windows: null.
- **Function:** `__tls_get_addr( tls_index* )` returns the address of the render-context slot on the calling thread, which the ring reads and writes as `EndFrame` does through `___tls_get_addr`; `CThreadSyncObject::Wait( timeout )` waits on a job's `CThreadEvent` (job `+0x28`); `g_pMemAlloc` frees the private context `CreateRenderContext` allocated (`IMemAlloc::Free`, slot 2, as `0x31700` calls it).
- **Used by:** `src/fixes/fps/queued_frames_install.cpp: QueuedFrames::install`, and `queued_frames.cpp`: `tls_context`, `set_recording_context`, `wait_job_event`, `release_context` (#216).
- **Signature (Windows):** null; Windows uses `tls_get_value_export`, `tls_set_value_export` and `wait_for_object_export`.
- **Signature (Linux):** export names `__tls_get_addr`, `_ZN17CThreadSyncObject4WaitEj`, `g_pMemAlloc`.
- **Matches:** n/a (`dlsym` through `os::module_export`, which also checks the symbol lies in the named module).
- **How found:** `readelf --dyn-syms` on the install's `libtier0.so` lists all three tier0 symbols (`0x16f70`, `0x550bc`); `portal2_linux`'s `PT_INTERP` is `/lib/ld-linux.so.2`, whose cdecl `__tls_get_addr` takes the same `tls_index` as the `eax`-argument `___tls_get_addr` that `EndFrame` calls.
- **Evidence:** the readelf output above; IDA on `materialsystem.so` (`0x4bc02`, `0x6f460`, `0x31700`).
- **Confidence:** `observed`.
- **Status:** `verified` as symbols; the use is checked in the hidden Linux run (#216 PR).
- **Risks:** a runtime whose dynamic linker isn't named `ld-linux.so.2` leaves the row off, with the reason in `p2sr_status`. glibc's `dlsym` on the dynamic linker's own handle finds nothing, so `os::module_export` falls back to the global scope and keeps the symbol only when it lies in the named module.

### materials_layout

- **Module:** n/a; `src/engine/interfaces/material_system.h` holds `msvc_layout` (Windows, p2boost's values) and `gcc_layout` (Linux, #216).
- **Function:** every per-build value the ring uses: `CMaterialSystem` offsets, the job, the render-data stacks, the `EndFrame` operands, and `CreateRenderContext`'s slot where the build inlines the queued context's constructor.
- **Used by:** `src/fixes/fps/queued_frames_install.cpp`, `queued_frames.cpp`.
- **Signature (Windows / Linux):** a pointer to the build's layout, set in `signatures_windows.cpp` / `signatures_linux.cpp`.
- **How found:** Windows: p2boost, unchanged; Linux: "frame_queue_depth on Linux (#216)" below.
- **Status:** `material_system::complete` checks both layouts at compile time; `tests/test_fixes.cpp` checks the running OS's table carries a complete layout and its OS functions.

### frame_queue_depth on Linux (#216)

The ring runs on Linux through a second layout, `material_system::gcc_layout`, next to the
Windows `msvc_layout` (both in `src/engine/interfaces/material_system.h`; each OS's signature file points
`materials_layout` at its own). Every Linux value was read in IDA 9 (idalib) on
`materialsystem.so` (`b3926e4624570bac`, first 16) and `libtier0.so` from the Linux install.
REA's Ghidra provider reads only PE files on this host, so the evidence is IDA's, by address.

#### The layout

`CMaterialSystem::EndFrame` (`0x4bba0`, the one function with the VPROF name
`CMaterialSystem::EndFrame`, `0x117971`) was read end to end. Each value is observed there,
unless a row names another function.

| Value | Linux | Windows |
|---|---|---|
| hardware context | `0x22f0` | `0x22f4` |
| queued contexts, size | `0x2530`, `0x2a0` (also the constructor `0x490f0`'s loop over two) | `0x2534`, `0x2b8` |
| current context index, thread mode, default mode | `0x2a70`, `0x2a74`, `0x2a78` | `0x2aa4`, `0x2aa8`, `0x2aac` |
| in end frame, force single threaded, threading allowed | `0x2b7f`, `0x2b80`, `0x2b81` | `0x2bb3`, `0x2bb4`, `0x2bb5` |
| active job, pending deletions | `0x2b8c`, `0x2b9c` | `0x2bbc`, `0x2bcc` |
| vtable slots (frame gate 128, frame hook 19, context end-frame hook 221, call queue 225, shader threading 143, AddJob 14, AddRef 0, Release 1) | the same | the same |
| job | `0x90` bytes, built in place; status at `+0x0c`, waited on while 1, 2 or 4; event `+0x28`; functor `+0x7c` | `0x44` bytes, `CFunctorJob`'s constructor; flags `+0x1c`; event `+0x28` |
| render-data stacks | `0x20` bytes each at `0x188ee0`, index `0x188ec4`; the third right after them (`+0x40`, `0x188f20`) | `0x28` bytes each, the third right after them (`+0x50`) |
| `CMemoryStack` | max size `+0x18`, alignment `+0x1c`; no commit size (Init ignores it) | `+0x18`, `+0x1c`, commit `+0x20` |

The third stack has to lie right after the engine's two: while the ring records into it, the
engine's index is 2, and `LockRenderData` (`0x7c7c0`) finds the stack at `0x188ee0 + index * 0x20`.
On Windows those bytes are the game-folder buffer; on Linux they are `0x188f20`, the out-of-memory
warning count (the stack's next pointer), and `0x188f24`-`0x188f3f`, which nothing references. The
count only changes when an allocation has already failed, which the caller doesn't survive either
way. A first try at the game-folder buffer (`0x188f40`, `+0x60`) crashed the hidden run in brush
rendering (`client.so` `0xb65d30`) on the null allocation from stack 2's real slot.

#### How GCC's EndFrame differs, and what the ring does instead

| Windows calls | GCC's EndFrame | The ring on Linux |
|---|---|---|
| `CJob::IsFinished` (`op_job_finished`) | reads the status at `+0x0c` (`0x4bcdc`) | the same read (`layout.job_status`, `job_waiting`) |
| `CJob::WaitForFinish` (`op_job_wait`) | `g_pThreadPool->YieldWait( &job, 1, true, -1 )`, slot 12 (`0x4c6af`) | the same call; `op_thread_pool` is that `mov eax, [g_pThreadPool]` |
| `CFunctorJob`'s constructor (`op_job_construct`) | `0x316c0( 0x90 )` (`g_pMemAlloc->Alloc`), then the fields, `CThreadEvent::CThreadEvent( job + 0x28, true )` (`0x4c1d2`), vtables `0x11974c` / `0x119774` (`0x4c1da`, `0x4c1e0`), functor at `+0x7c`, `+0x80` = 0 | the same steps: `op_allocate`, `job_fields`, `op_event_construct`, `op_job_vtable(_secondary)` |
| AddJob on `g_pThreadPool` | AddJob (slot 14) on the material system's own one-thread "MatQueue" pool, which `0x46d00( this )` creates on first use (`0x4c1fa`) | `op_job_pool`, then slot 14 |
| end and begin marker functors, priority cvar | none | skipped |
| kernel32 TLS slot | `___tls_get_addr` on the TLS index at GOT `- 0x30`; the GOT is `mov ebx, 0x4bbf5` (relocated) `+ 0x13440b` (`0x4bbf0`) | the dynamic linker's cdecl `__tls_get_addr` on the same index (`op_tls`, `op_tls_got`, `op_tls_index`); install checks the relocated address is the next instruction's |
| `WaitForSingleObject` on the event's handle | (the worker's wait is the ring's own) | tier0's `CThreadSyncObject::Wait( job + 0x28, -1 )` |
| the queued context's constructor and Init | inlined | `CreateRenderContext( MATERIAL_QUEUED_CONTEXT )`, slot 118 (`0x47070`): allocates, builds, Inits and begins the queue from the hardware context; the ring begins it again from the recording context before using it. On remove, the context's Shutdown, then `g_pMemAlloc->Free` (slot 2) |

`materialsystem.so` has text relocations (`DT_TEXTREL`), so each operand read at run time is
the resolved address, as on Windows: `call ThreadInMainThread` (`0x4bbac`) reaches tier0 directly,
and `mov eax, [g_VProfCurrentProfile + 0x100c]` (`0x4bbe0`) is the profiler's enabled flag
itself. Each operand's opcode byte is checked at install, every code target must lie in
`materialsystem.so` (the event constructor and `ThreadInMainThread` in `libtier0.so`), and
`material_system::complete` checks at compile time that each layout has every operand its build
reads. The tier0 exports are `ThreadInMainThread`, `_ZN17CThreadSyncObject4WaitEj`,
`_ZN12CThreadEventC1Eb` and `g_pMemAlloc` (`readelf --dyn-syms` on `libtier0.so`).

Linux `EndFrame` operand offsets (opcode byte before each): `ThreadInMainThread` `+0x0d` (`e8`),
VProf `+0x41` (`a1`), TLS `+0x51` (`bb`), `+0x57` (`c3`), `+0x5e` (`1d`), mat_queue_mode `+0x8b`
(`a1`), shader API `+0x9e` (`a1`), EndQueue `+0x1d0` (`e8`), BeginQueue `+0x56b` (`e8`), the
replay `0x42380` `+0x5c2` (`10`, the functor's `mov [eax+10h], imm`), allocator `+0x5db` (`e8`),
event constructor `+0x633` (`e8`), job vtables `+0x63c` (`00`) and `+0x643` (`04`), job pool
`+0x65b` (`e8`), Shutdown `+0x83a` (`e8`), `g_pThreadPool` `+0xb10` (`a1`).

**Risks:** the job is built field by field as this build's `EndFrame` does. A game update that
moves `EndFrame`'s code fails the signature or an operand check and leaves the row off, but a
`CJob` whose fields change while that code keeps its shape would not be caught. A Linux check with a GPU
is still owed: the hidden WSL copy renders in software at a few frames a second. There, in queued
mode on `sp_a1_intro3`, the ring ran 331 frames, a save drained it, depth 1 and back to 2 worked
and the level unloaded without a crash.

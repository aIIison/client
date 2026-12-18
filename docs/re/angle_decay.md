# Angle decay (#1285)

What `no_minor_angle_decay` and `no_small_angle_decay` rely on. SourceAutoRecord's
`sar_patch_minor_angle_decay` and `sar_patch_small_angle_decay` were read for what they change,
not for code; everything below was found in the shipped binary. SAR's third patch,
`sar_patch_major_angle_decay` (it fixes up the rotation matrix ApplyMouse builds, with cheats on),
is banned for runs and is not built.

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` | copy in `research/rea/bin/angle-decay-1285/` |

REA evidence is in `research/rea/angle-decay-1285.evidence.json` (Ghidra 12.2 through REA 7.1).
Linux is #1289.

## Why the view drifts

`C_Paint_Input::ApplyMouse( slot, QAngle& viewangles, CUserCmd*, mouse_x, mouse_y )`
(`0x10389100`, `thiscall`, `ret 0x14`; C_Paint_Input's vtable `0x107b5bd4` slot 56, the
only reference, `0x107b5cb4`) doesn't add the mouse to the angles. Each call, whether or not the
mouse moved, it (pseudocode ev_a55f2e9b, assembly ev_820554cb):

1. reads the player's up vector: `GetLocalPlayer( -1 )` (`0x1008dd00`, cdecl), then the player's
   portal-local data (`0x102a8470`, `thiscall` on the player) and the vector at `+0xc4`;
2. turns the view's forward, right and up vectors (AngleVectors, `0x10585d50`);
3. yaw: rotates forward about up by `-m_yaw * mouse_x` (`0x1058dfd0`, the rotation matrix about
   an axis), even when `mouse_x` is 0;
4. pitch: `dot( forward, up )` clamped to [-1, 1], then `90 - acos( dot ) * 57.29578`, minus
   `m_pitch * mouse_y`, clamped to the pitch limits, and forward rebuilt from that pitch about
   the right vector;
5. turns forward and up back into angles (`0x10586010`) and adds their difference to
   `viewangles`.

So a view held still is rebuilt from floats every frame and moves by a rounding error each time;
near the pitch clamp the arc cosine's slope is steep and the error is largest.

## `apply_mouse_acos`, `xref_apply_mouse_acos` (`no_minor_angle_decay`)

- **Module:** `client.dll`.
- **Site:** `0x103894de`: `fld dword [ebp+0xc]` (the clamped dot), `call 0x106b6680`, `fmul
  dword [57.29578]`. `0x106b6680` is MSVC's `_CIacos` intrinsic: argument and result in `st0`; it
  picks the SSE2 or x87 library path from `__use_sse2_mathfcns`, MXCSR and the x87 control word
  (assembly ev_00891b96). The call is the one pass the pitch takes through an arc cosine.
- **Signature:** `F3 0F 11 45 0C D9 45 0C E8 ? ? ? ? D8 0D ? ? ? ? 8B 0D ? ? ? ? 8B 11 D8 2D ? ? ?
  ? 8B 42 4C D9 5D 0C FF D0 D8 4D 18` at `0x103894d9`, once in the module (search ev_5213bc0d); the
  call is 8 bytes in.
- **Patch:** the call goes to a thunk the client writes in its own page: `sub esp, 4; fstp dword
  [esp]; call precise_acos; add esp, 4; ret`. `precise_acos` is a cdecl `float( float )` that
  returns `std::acos` in float, in `st0` as x86 returns floats. As SAR's patch, the argument is
  rounded to float and the result is the C library's `acosf`. After the call ApplyMouse reloads
  `ecx`, `edx` and `eax` before use (`mov ecx, [0x1092e824]`), so the thunk's caller-saved
  registers are free; `ebx` (the angles) and `esi` (the player) are callee-saved.
- **Off:** the call's five original bytes are written back.

## `apply_mouse` and its offsets (`no_small_angle_decay`)

- **Module:** `client.dll`.
- **Function:** ApplyMouse, above. Detoured at its entry while the row is on; off, the bytes are
  back and nothing runs.
- **Signature:** `55 8B EC 81 EC 98 00 00 00 56 6A FF 89 4D FC E8 ? ? ? ? 8B F0 83 C4 04 85 F6 0F
  84 ? ? ? ? 53 8B CE E8 ? ? ? ? F3 0F 7E 80 C4 00 00 00 66 0F D6 45 E4`, once in the module
  (search ev_5498da2b). `apply_mouse_prologue = 9`: `push ebp; mov ebp, esp; sub esp, 0x98`.
  `apply_mouse_local_player_call = 0xf` (`call GetLocalPlayer`, after `push -1`),
  `apply_mouse_portal_local_call = 0x24` (`mov ecx, esi; call`), `portal_local_up = 0xc4` (the
  `movq xmm0, [eax+0xc4]` the signature holds).
- **Behaviour:** the detour saves the angles, calls the game's ApplyMouse, then
  (`hold_unmoved_angles`): with `mouse_x` 0 a changed yaw goes back; with `mouse_y` 0 a changed
  pitch goes back while the player is upright (their up's z is exactly 1) or the pitch is under 45
  degrees either way, and only past `small_angle_decay_min_pitch` (15 on Windows, as SAR does
  there). Roll is never touched. The player is entity `slot + 1` from the client's entity list
  (`IClientEntityList::GetClientEntity`), ApplyMouse's split-screen slot, as SAR's small patch
  takes it (#1396); with none, it counts as not upright. ApplyMouse itself turns about the
  active player's up (`GetLocalPlayer( -1 )`), which differs only in split screen.

## `client_input`, `xref_client_input`, `apply_mouse_slot` (`p2sr_angle_decay_test` only)

- **Module:** `client.dll`.
- **What:** the client's `IInput*` global (`0x1093e7ec`), which points at the static
  C_Paint_Input object (`0x10a03e68`; its static initializer at `0x106fcb10` writes vtable
  `0x107b5bd4`). CHLClient forwards three calls to it back to back at `0x100d12f0`: `mov ecx,
  [input]; mov eax, [ecx]; mov edx, [eax + 0x68 / 0x6c / 0x70]; jmp edx` (IInput slots 26 to 28;
  the last is the one `client_clear_input_slot`, CHLClient slot 18, reaches).
- **Signature:** `8B 0D ? ? ? ? 8B 01 8B 50 68 FF E2 CC CC CC 8B 0D ? ? ? ? 8B 01 8B 50 6C FF E2
  CC CC CC 8B 0D ? ? ? ? 8B 01 8B 50 70 FF E2`, once in the module (search ev_38002a50); the
  global's address is 2 bytes in. `apply_mouse_slot = 56`: the object's vtable entry the test checks
  is ApplyMouse before it calls it (xrefs ev_a716d008: the vtable's only reference to ApplyMouse).
- **Why:** a hidden test game's mouse is inactive (no focus), so the game never calls ApplyMouse;
  the development command `p2sr_angle_decay_test <passes> [pitch] [mouse y]` (Practice only) runs
  it on a view of its own, as on a view held for that many frames. It changes no game state.

## In game (Windows, hidden, `tests/game/angle_decay.cfg`)

18000 passes each (60 s at 300 fps), the mouse still unless noted:

| View | Off | Minor row | Small row |
|---|---|---|---|
| pitch 89, yaw 30 (still, or pushing into the clamp) | pitch 89, yaw +0.000084 | same as off | no change |
| pitch 60 | pitch +0.000206 | pitch +0.000008 | no change |
| pitch 10 | pitch +0.000007 | pitch +0.000003 | pitch +0.000007 (under 15) |

At the clamp itself the clamp holds the pitch in every case; what drifts there is the yaw.

## Risks

A game update that moves ApplyMouse or the arc cosine call fails the signatures; both rows then
list as unavailable in `p2sr_status` and the view drifts as the game has it.

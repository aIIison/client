# Angle decay (#1285)

What `no_minor_angle_decay` and `no_small_angle_decay` rely on. SourceAutoRecord's
`sar_patch_minor_angle_decay` and `sar_patch_small_angle_decay` were read for what they change,
not for code; everything below was found in the shipped binary. SAR's third patch,
`sar_patch_major_angle_decay` (it fixes up the rotation matrix ApplyMouse builds, with cheats on),
is banned for runs and is not built.

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` | copy in `research/rea/bin/angle-decay-1285/` |
| Linux | `portal2/bin/linux32/client.so` | `4fac338d52f587c0582eae527e6f1ecb000dbed19d160e75209b60bf3e603d76` | #1289, see [Linux](#linux) |

REA evidence is in `research/rea/angle-decay-1285.evidence.json` (Ghidra 12.2 through REA 7.1).
The sections up to the first in-game table are Windows; the Linux half was read in IDA 9 (idalib).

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

## The arc cosine in ApplyMouse: `apply_mouse_acos` (`no_minor_angle_decay`)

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

## `C_Paint_Input::ApplyMouse` (`no_small_angle_decay`)

- **Declared in:** `src/source_sdk/client/input.h`, with the two functions it calls in
  `src/engine/interfaces/client_entities.h`.
- **Module:** `client.dll`.
- **Function:** ApplyMouse, above. Detoured at its entry while the row is on; off, the bytes are
  back and nothing runs.
- **Signature:** `55 8B EC 81 EC 98 00 00 00 56 6A FF 89 4D FC E8 ? ? ? ? 8B F0 83 C4 04 85 F6 0F
  84 ? ? ? ? 53 8B CE E8 ? ? ? ? F3 0F 7E 80 C4 00 00 00 66 0F D6 45 E4`, once in the module
  (search ev_5498da2b). The detour moves 9 bytes: `push ebp; mov ebp, esp; sub esp, 0x98`.
  At `0xf` is the call of `C_BasePlayer::GetLocalPlayer` (after `push -1`), at `0x24` the one of
  `C_Portal_Player::GetPortalPlayerLocalData` (`mov ecx, esi; call`). The up vector is at `+0xc4` of
  what that returns (the `movq xmm0, [eax+0xc4]` the signature holds).
- **Behaviour:** the detour saves the angles, calls the game's ApplyMouse, then
  (`hold_unmoved_angles`): with `mouse_x` 0 a changed yaw goes back; with `mouse_y` 0 a changed
  pitch goes back while the player is upright (their up's z is exactly 1) or the pitch is under 45
  degrees either way, and only past `small_angle_decay_min_pitch` (15 on Windows, as SAR does
  there). Roll is never touched. The player is entity `slot + 1` from the client's entity list
  (`IClientEntityList::GetClientEntity`), ApplyMouse's split-screen slot, as SAR's small patch
  takes it (#1396); with none, it counts as not upright. ApplyMouse itself turns about the
  active player's up (`GetLocalPlayer( -1 )`), which differs only in split screen.

## The client's input object: `sdk::input`, `CInput::ApplyMouse` (`p2sr_angle_decay_test` only)

- **Declared in:** `src/source_sdk/client/input.h`.
- **Module:** `client.dll`.
- **What:** the client's `IInput*` global (`0x1093e7ec`), which points at the static
  C_Paint_Input object (`0x10a03e68`; its static initializer at `0x106fcb10` writes vtable
  `0x107b5bd4`). CHLClient forwards three calls to it back to back at `0x100d12f0`: `mov ecx,
  [input]; mov eax, [ecx]; mov edx, [eax + 0x68 / 0x6c / 0x70]; jmp edx` (IInput slots 26 to 28;
  the last is the one `client_clear_input_slot`, CHLClient slot 18, reaches).
- **Signature:** `8B 0D ? ? ? ? 8B 01 8B 50 68 FF E2 CC CC CC 8B 0D ? ? ? ? 8B 01 8B 50 6C FF E2
  CC CC CC 8B 0D ? ? ? ? 8B 01 8B 50 70 FF E2`, once in the module (search ev_38002a50); the
  global's address is 2 bytes in. ApplyMouse is slot 56: the object's vtable entry the test checks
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

## Linux

`client.so` is stripped; C_Paint_Input's vtable (`0x12f0498`) was found from its RTTI name
(`13C_Paint_Input`, `0x12f0474`). Its slot 56 is ApplyMouse, `0xbe6740`, as on Windows, and that
entry (`0x12f0578`) is the function's only reference. The steps are Windows' with one difference.

**The arc cosine is in float already, so `no_minor_angle_decay` has nothing to fix.** At `0xbe68b1`
the game calls the C library's `acosf` on the dot product (its dynamic import, the only arc cosine
`client.so` imports), as a float on the stack: just what the minor fix puts in place of `_CIacos`
on Windows. SAR has its minor patch on Windows only, "present on Windows version of the game". So
there is no `apply_mouse_acos` on Linux, the row is unavailable there and `p2sr_status` says
"not applicable here: this OS's game computes the pitch in float already".

### `C_Paint_Input::ApplyMouse` (`no_small_angle_decay`)

- **Signature:** `55 57 56 53 81 EC B8 00 00 00 8B B4 24 D4 00 00 00 8B AC 24 D8 00 00 00 6A FF E8
  ? ? ? ? 83 C4 10 85 C0 0F 84 ? ? ? ? 83 EC 0C 89 C3 50 E8 ? ? ? ? 8B 90 C4 00 00 00` at
  `0xbe6740`, once in the module (IDA `find_bytes`). The detour moves 10 bytes: `push ebp; push
  edi; push esi; push ebx; sub esp, 0xb8`.
- The call of `GetLocalPlayer` (`0x9c41a0`, after `push -1`) is at `0x1a`, the one of
  `GetPortalPlayerLocalData` (`0x883700`, the player pushed) at `0x30`, and the up vector at `+0xc4`
  (`mov edx, [eax+0xc4]`, which the signature holds). All cdecl, `this` first.
- **Behaviour:** the same detour. `small_angle_decay_min_pitch` is 0, as SAR has no 15 degree
  floor on Linux.

### `sdk::input`, `CInput::ApplyMouse`

- The `IInput*` global is `0x18af028`; its initial value is the static C_Paint_Input object
  (`0x1968960`, vtable written by its initializer at `0x6e9150`).
- **Signature:** `A1 ? ? ? ? 8B 10 89 44 24 04 FF 62 68 66 90 A1 ? ? ? ? 8B 10 89 44 24 04 FF 62 6C
  66 90 A1 ? ? ? ? 8B 10 89 44 24 04 FF 62 70` at `0x9372a0` (CHLClient's forwarders to IInput slots
  26 to 28), once in the file; the global's address is 1 byte in. ApplyMouse is slot 56 here too.

### In game (Linux under WSL, hidden, `tests/game/angle_decay.cfg`)

18000 passes each, the mouse still unless noted:

| View | Off | Small row |
|---|---|---|
| pitch 89, yaw 30 (still, or pushing into the clamp) | pitch 89, yaw +0.000082 | no change |
| pitch 89 to -89, or back (mouse y moving) | the other clamp, yaw -0.009058 | the other clamp, yaw no change |
| pitch 60, pitch 30 | no change | no change |
| pitch 10 | pitch -0.000016 | no change |

Pitch 60 doesn't drift with the row off: on Windows it did, by 0.000206, through `_CIacos`.

## Risks

A game update that moves ApplyMouse or the arc cosine call fails the signatures; both rows then
list as unavailable in `p2sr_status` and the view drifts as the game has it.

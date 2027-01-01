# Display adjustments: monitor gamma, viewport scale, p2sr_intensity

Task #497, p2boost's DisplayAdjustments ported to `src/platform/display_adjustments.*`. Format:
[README](README.md). The D3D9 device, its Present and Reset, their slots and the calling
convention on both OSes are in [renderer.md](renderer.md); this note adds what the display
adjustments need on top.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/shaderapivk.dll` | `90dfb4c5427074aa1f3c4c097aa5711d65323c601c28ede9f4cb25bd4400b868` | the copy in [renderer.md](renderer.md); image base `0x10000000` |
| Windows | `portal2/bin/client.dll` | not hashed for this note | only `mat_viewportscale`'s registration, see below |
| Linux | `bin/linux32/shaderapivk.so` | n/a | not on this host for #497: no Linux install (WSL has none now); port issue #510 |

Copies analysed outside the game folder. REA (Ghidra 12.1.2 provider) on the Windows copy.
Evidence bundle: `research/rea/display_adjustments-497.evidence.json`.

---

### `viewport_commit_skip`

- **Declared in:** `src/source_sdk/shaderapi/shader_device.h`.
- **Module:** `shaderapivk.dll` (Windows), `shaderapivk.so` (Linux).
- **Function:** the shader API's viewport commit (`FUN_10012780`, `0x10012780`, RVA `0x12780`):
  when the new viewport differs from the current one it checks the width (`[esi+8]`) and the
  height (`[esi+0xc]`) and skips the device call when either is 0; otherwise it calls the
  device's SetViewport through its vtable at `+0xbc` (slot 47) and stores the viewport. The
  signature starts at the width test, `0x100127b7`.
- **Used by:** `DisplayAdjustments::find_viewport_commit`
  (`src/platform/display_adjustments.cpp`), which finds it when the display adjustments attach;
  `sync_viewport_commit`, at every Present on the render thread, NOPs both `je` (bytes 4-5 and
  10-11, `74 33` and `74 2D`) only while `mat_viewportscale` is below 1 and puts them back when it
  returns to 1, so a zero-size viewport reaches the device, where the SetViewport hook clamps it
  to one pixel, only at a scale below 1 (#1014). At 1 the code is the game's own. #497.
- **Signature (Windows):** `83 7E 08 00 74 ? 83 7E 0C 00 74 ?`
  (the start of p2boost's), no offset. At `0x100127b7`:
  ```
  83 7E 08 00        cmp  dword [esi+8], 0     ; width
  74 33              je   0x100127f0           ; skip the device call
  83 7E 0C 00        cmp  dword [esi+0xc], 0   ; height
  74 2D              je   0x100127f0
  A1 D8 A5 0D 10     mov  eax, [0x100da5d8]    ; the device global (renderer.md)
  8B 08              mov  ecx, [eax]
  8B 91 BC 00 00 00  mov  edx, [ecx+0xbc]      ; IDirect3DDevice9::SetViewport, slot 47
  ```
- **Signature (Linux):** `shaderapivk.so` (`3c498c16a452e834`, first 16; #510)
  `8B 53 08 85 D2 74 ? 8B 43 0C 85 C0 74 ?`,
  no offset. GCC tests the two sizes with `test` instead of `cmp`, so the branches sit at bytes
  5-6 and 12-13 (`74 3E` and `74 37`) and the patch differs from Windows'. At `0x37ba7`, in the
  function `0x37b80`:
  ```
  8B 53 08           mov  edx, [ebx+8]         ; width
  85 D2              test edx, edx
  74 3E              je   0x37bec              ; skip the device call
  8B 43 0C           mov  eax, [ebx+0xc]       ; height
  85 C0              test eax, eax
  74 37              je   0x37bec
  A1 F8 AF 11 00     mov  eax, [0x11aff8]      ; the device global
  83 EC 08           sub  esp, 8
  8B 10              mov  edx, [eax]
  53 50              push ebx; push eax
  FF 92 BC 00 00 00  call [edx+0xbc]           ; IDirect3DDevice9::SetViewport, slot 47
  ```
  The function is the same commit: cdecl ( state, new viewport `ebx`, current viewport `esi`,
  force ); unless forced it `memcmp`s the two 0x18-byte viewports and returns when they are
  equal, then the tests above, then the call and the copy of the new viewport over the current
  one. It is passed by address (two references, `0x4b5d8` and `0x4db75`) as on Windows.
  `IDirect3DDevice9` has no virtual destructor, so SetViewport stays slot 47 (`+0xbc`).
- **What it leads to:** the two branches, at 4 and 10 on Windows and at 5 and 12 on Linux.
- **The patch, both OSes.** `viewport_commit_patch` takes the branches from the signature's
  marks. It rewrites the bytes from the match to the end of the
  second branch, as the running code has them, with both branches NOP'd.
- **Matches:** exactly 1 in the analysed `shaderapivk.dll` (byte scan of the copy, then the hit
  opened in REA; the same count as renderer.md's scan). Linux: exactly 1 in `shaderapivk.so`
  (IDA 9's search and a byte scan of the whole file).
- **How found:** carried over from p2boost (`game_profile.h`, `viewport_commit_skip`); the hit
  was opened in REA, its containing function resolved and its assembly read.
- **Evidence:** `resolve_containing_procedure` `ev_77effeca0b62`, `procedure_assembly`
  `ev_bb52269d7cfb` and `ev_e498a5bdf649`.
- **Confidence:** observed. **Status:** verified (static, Windows); in the game the patch
  installs (see "Seen in the game" below). Linux (#510): verified static, and installs in the game:
  a hidden Linux copy under WSL (virtual X display, `-ip 127.0.0.1`, no sound, 2026-12-02) in
  split-screen `mp_coop_doors` at Render scale 50% counted 234 viewport passes, and `p2sr_status`
  listed no viewport skip line, which it does when the patch isn't installed.
- **Risks:** a shaderapivk update reshapes the branches; then the signature doesn't match, the
  patch stays out, and `p2sr_status` lists it. Only a hidden split-screen slot at Render scale
  below 100% is affected.

### IDirect3DDevice9::SetViewport (slot 47)

- **Module:** DXVK's D3D9 device (`dxvk_d3d9.dll`, `libdxvk_d3d9.so`), through the device's
  vtable.
- **Function:** `IDirect3DDevice9::SetViewport`, the 48th method in `d3d9.h`'s order
  (`IUnknown`'s 3, then the device's), slot 47.
- **Used by:** `DisplayAdjustments::attach` (`sdk::d3d9::SetViewport`) hooks it with a `VmtHook`,
  as p2boost does. #497.
- **Signature:** n/a, a vtable slot of a public interface. Windows: the game's own commit
  above calls it through `+0xbc` = 47 × 4. Linux: the slot order is the same as Present (17)
  and Reset (16), which [renderer.md](renderer.md) checked against DXVK-native's
  `D3D9DeviceEx` vtable: at `0x34c1ec` + `0xbc` of `libdxvk_d3d9.so` it holds `0x469d0`, which
  compares its six-value argument with the viewport the device keeps and stores it when it
  differs, or hands it to a state block that records (read in IDA). The calling convention is
  cdecl with `this` first, as for every D3D9 method there. `__stdcall` is nothing in the Linux
  build, so one declaration fits both systems.
- **Matches:** n/a.
- **How found:** the commit function above.
- **Evidence:** `procedure_assembly` `ev_bb52269d7cfb`.
- **Confidence:** observed. **Status:** verified (static, Windows and Linux).
- **Risks:** none from a game update; a second hook on the slot is chained ("a later owner
  wins"), and the original is kept past `remove( )` like the render hook's.

### Windowed or fullscreen: who applies `mat_monitorgamma`

- **Module:** `shaderapivk.dll` (Windows); DXVK.
- **Function:** the shader API's hardware gamma ramp (`FUN_10024a60`, `0x10024a60`, RVA
  `0x24a60`, the one that logs `SetHardwareGammaRamp( %f )`). It builds a 256-entry ramp from
  the gamma it is given (the curve's exponent is the gamma over 2.2, the same ratio p2boost's
  `monitor_gamma_curve` uses) and, unless `-nogammaramp` is on the command line, hands it to
  the device's SetGammaRamp (slot 21, `+0x54`) **in every display mode**: the function has no
  windowed test. A byte scan for a device call through `+0x54` after a load of the device
  global finds only this one call (`0x10024c2e`).
- **DXVK's side** (public DXVK source, zlib-licensed, read for v2.0, the Linux game's build per
  renderer.md, and for the current master): the swap chain's SetGammaRamp keeps the ramp but
  gives it to its blitter only when it isn't the identity **and** `Windowed` is FALSE in the
  present parameters; a windowed swap chain clears it. Reset applies the kept ramp again under
  the new parameters. So the game's Brightness reaches the screen in exclusive fullscreen and
  nowhere else, which is what the maintainer saw (decisions log, 2026-12-02).
- **Used by:** `DisplayAdjustments` reads `D3DPRESENT_PARAMETERS::Windowed` from the swap
  chain when it attaches (`GetSwapChain( 0 )->GetPresentParameters`) and after each successful Reset.
  A failed Reset leaves the last accepted mode in effect (#2081). `draw_final_pass( )` applies
  the curve only when windowed (borderless windowed is a windowed swap chain too); in exclusive
  fullscreen only `p2sr_intensity`, which nothing else applies, can still run the pass, on a
  neutral curve. #497.
- **Signature:** n/a, public D3D9 state.
- **Matches:** n/a.
- **How found:** the device global's readers, filtered by a byte scan for the slot 21 call;
  the hit opened in REA. DXVK's behaviour from its source, not its binaries: the Windows
  builds the game may use (the stock one and 3.0.2, hashes in renderer.md) were not opened.
- **Evidence:** `resolve_containing_procedure` `ev_69874a879538`, `procedure_pseudo_code`
  `ev_c38da88b8ae2`.
- **Confidence:** observed (shaderapivk, Windows), inferred (DXVK binaries from DXVK's
  source of the same versions; the game runs below confirm the mode the client reads).
  **Status:** verified (static, Windows and Linux). In `shaderapivk.so` (`3c498c16…`) it is
  `0x52960`: the same ramp with the same exponent, the same `-nogammaramp` check, the same call
  through `+0x54` (`0x52bb0`), and no windowed test (read in IDA).
- **Risks:** a DXVK that applied the ramp in a window too would get Brightness twice in a
  window; one that dropped it in fullscreen would lose it there. `-nogammaramp` turns the
  game's own ramp off, and then exclusive fullscreen has no Brightness at all (as stock).

### `mat_viewportscale` is a cheat

- **Module:** `portal2/bin/client.dll` (Windows).
- **Function:** the ConVar's registration pushes the flags `0x4000` (`FCVAR_CHEAT`, the
  public SDK's value) with the name `mat_viewportscale`; `mat_viewportupscale` likewise.
  Neither has `FCVAR_ARCHIVE`, so the game doesn't keep them across restarts.
- **Used by:** `DisplayAdjustments::install` removes `FCVAR_CHEAT` from
  `mat_viewportscale` (restored on remove), so the Video page's Render scale sets it without
  `sv_cheats`; `game_options::remembered_render_scale` keeps it across restarts. The client
  always expands a scaled view, so it never reads `mat_viewportupscale`. #497.
- **Signature:** n/a, a cvar found by name.
- **Matches:** one registration each.
- **How found:** a byte scan of `client.dll` for a `push` of each name's address, reading the
  pushes before it. **Not opened in REA** (client.dll's analysis wasn't run for this note);
  the game run below shows the effect: the row set it to 0.5 without `sv_cheats`, and the
  value's help line no longer lists `cheat`.
- **Evidence:** the game run below.
- **Confidence:** observed (byte scan, game run). **Status:** verified in game (Windows).
- **Risks:** none for a game update beyond the name; if the cvar is missing the display
  adjustments don't install and `p2sr_status` says why.

---

## Seen in the game

Windows, the hidden test copy (`scripts/game_test.ps1`), 2026-12-02, one run per mode. Counts
are the `display:` line of `p2sr_status`:

| Script | Mode read | Neutral (60 frames apart) | Brightness 1.8 | Other |
|---|---|---|---|---|
| `tests/game/display_windowed.cfg` | windowed | 0, 0 gamma passes | 61 | Render scale 50 % in `sp_a1_intro4`: `mat_viewportscale` 0.5 without `sv_cheats`, 47 viewport passes |
| `tests/game/display_borderless.cfg` | windowed | 0, 0 | 61 | |
| `tests/game/display_fullscreen.cfg` | exclusive fullscreen | 0, 0 | 0 | Intensity 1.5: 62 gamma passes |

The commit patch installed in every run (no `p2sr_status` issue for it). The test copy can't
change the screen's mode, but `mat_setvideomode ... 0 0` still resets the device to a fullscreen
swap chain, and the client read it from that Reset.

### A refused fullscreen switch under headless Gamescope (#2128)

On Linux with Gamescope 3.16.20 at 640×360, the game's DXVK 2.0 refused
`mat_setvideomode 640 360 0 0` in `sp_a1_intro3` on a Radeon RX 7600. DXVK requested
640×480 and logged `Failed to change display mode`. The client stayed windowed and kept
applying brightness. After `changelevel sp_a1_intro4`, the server started the new map
but the client saw no `map_loaded` within 60 seconds.

The same stall occurred in stock Portal 2 with `-vulkan` and no client loaded.
The server's `status` already showed an active player on the new map after 7.6 seconds.
At 61 seconds `cl_showents` still listed no entities, down from 115 before the switch,
and `getpos` still gave the position from the first map. Server status alone cannot
confirm that the player has entered the level. This check covers a rejected switch
under a headless compositor. It says nothing about successful fullscreen switches.

## Motion blur goes back with every level, and coop has none (#2473)

Read on Windows from the code around the variable's name, and seen in the game. No signature.

- `mat_motion_blur_enabled` is registered twice, in `materialsystem.dll` (`0x10097680`) and `client.dll` (`0x106f87a0`),
  both times with flags 0 and the default 1. So it is in no config file, and `video.txt` has no entry for it either.
- `client.dll` reads it on every frame: before its blur pass (`0x101e7ba7`) and again in it (`0x101e31c0`). A change shows
  at once.
- The blur pass returns at its start when `gpGlobals->maxClients` (`0x1092937c`, `+0x14`) is 2. So the game draws no motion
  blur in coop, whatever the variable says.
- **Shader detail sets it.** A few ticks after every level start, and when `gpu_level` changes, `client.dll` applies the
  detail levels again (`0x106b0170`, called from `0x100d3bc0`): it reads `cfg/gpu_level_<n>_pc.ekv` and the files of the
  other levels and sets each variable they name. Seen in the game, without the client's fixes too: low and medium turn
  motion blur off, high and very high turn it on, whatever it was.
- **It leaves some variables alone:** one that the command line sets, and one with a flag of `0x1004080`:
  `FCVAR_ARCHIVE`, `FCVAR_CHEAT` or `1 << 24`, the public SDK's `FCVAR_ARCHIVE_GAMECONSOLE`, which has no other use on a PC.
  For each it prints one warning, `UpdateSystemLevel: ConVar ... must not be marked as FCVAR_ARCHIVE or FCVAR_CHEAT!`.
  The console's own filter hides it for motion blur.
- **So** `EngineBridge::keep_from_detail_levels` gives that flag to a variable whose value the client owns. Motion blur is
  one of these once the player used its row; before that it is the game's.
- **Linux:** `unverified: needs the Linux binaries`. Without the skip the value would go back a few ticks after each level
  start, as before.

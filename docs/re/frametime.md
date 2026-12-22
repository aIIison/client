# Frame time: the 1 ms floor

Issue #579 removes the floor the engine puts under each frame's time, so game time follows real
time above 1000 fps. SourceAutoRecord's `sar_frametime_uncap` was read as a reference only: it
hooks the same engine function and overwrites the clamped frame time afterwards. The client
instead skips the floor inside the function with a two-byte patch (`src/fixes/fps/frametime_uncap.cpp`),
found and checked in REA. Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | build 23973718, image base `0x10000000`; a copy in `research/rea/bin/frametime-579/` opened in REA (Ghidra) |
| Linux | `bin/linux32/engine.so` | `3bdd4bf75ed7e03e7795dc0ad12128ad7549852b5f15053e9d54a164df74a199` | stripped, image base `0`; a copy opened in IDA (idalib), as for the other Linux engine signatures (#581) |

The Linux port is #581 ("Linux" below).

REA evidence: `research/rea/frametime-579.evidence.json`. The match count comes from a byte scan
of the copied file, and the hit was then opened in REA (README, "Byte scans").

---

## What the engine does

Each engine frame, `Host_AccumulateTime( dt )` turns the real time since the last frame into the
frame time the game simulates (`host_frametime`). With `host_framerate` 0 and `host_timescale` 1,
it first stores that time unclamped (`host_frametime_unbounded`), then takes the smaller of it and
0.1 s (2.0 s with `-tools`), then the larger of that and 0.001 s, and stores the result as the
frame time and its unscaled copy. A clock drift correction is added to all three afterwards.

Above 1000 fps a frame really takes less than 1 ms, but the floor counts it as 1 ms: at 2000 fps
the game simulates twice the time that passes, so ticks, physics and the in-game clock run
ahead of real time. Below 1000 fps the floor never applies.

The scaled path (`host_timescale` other than 1, a cheat) has its own clamp and doesn't put the
floor under `host_frametime`; the fix leaves it alone.

### frametime_floor

- **Module:** `bin/engine.dll` (Windows); `bin/linux32/engine.so` (Linux, #581).
- **Function:** `Host_AccumulateTime( float dt )`, `0x101957f0` (RVA `0x1957f0`). The match is the
  1x timescale clamp at `0x10195ad1`: the store of the unclamped frame time (`movss [0x1068b59c],
  xmm0`), the ceiling (`fld qword [0x10348888]` = 0.1; `fcomi`; keep the smaller), the floor at
  `0x10195ae3` (`fld qword [0x1034a8e0]` = 0.001; `fxch`; `fcomi`; keep the larger), then
  `fst [0x1068b598]` (the frame time) at `0x10195af5` and `fstp [0x1068b5a4]` (its unscaled copy).
  The `-tools` branch (ceiling 2.0) jumps straight to the floor at `0x10195ae3`, so both ceilings
  go through it.
- **Used by:** `src/fixes/fps/frametime_uncap.cpp: FrametimeUncap::install` and `frame`, #579.
- **Signature (Windows):** `F3 0F 11 05 ? ? ? ? DB F1 76 04 DD D8 EB 02 DD D9 DD 05 ? ? ? ? D9 C9
  DB F1 76 04 DD D9 EB 02 DD D8 D9 15 ? ? ? ? D9 1D ? ? ? ? E8`.
  `frametime_floor_load = 18`: the floor's `fld` (`DD 05`); `xref_frametime_floor = 20`: its
  operand, the address of the double 0.001, which install reads and checks is exactly 0.001.
  `frametime_floor_skip = "EB 10"`: `jmp short` from offset 20 to offset 36, the `fst` of the
  frame time. The x87 stack then holds the value the ceiling left, as the floor would have left
  it whenever it was 1 ms or more. Only the two fixed bytes `DD 05` are written; the operand
  after them is never reached.
- **Signature (Linux):** see "Linux" below (#581).
- **Matches:** 1 in the copied `engine.dll` (file offset `0x194ed1`, `0x10195ad1`). The shorter
  floor-only run `DD 05 ? ? ? ? D9 C9 DB F1 76 04 DD D9 EB 02 DD D8 D9 15` also matches once; the
  scaled path's floor (`0x10195a47`) differs after the `fcomi` (`76 0D`).
- **How found:** the string `host_framerate` (`0x10388398`) to its ConVar's constructor
  (`0x10335f5c`, the ConVar at `0x1068be08`), the reads of its parent pointer (`0x1068be24`) to
  `0x101957f0`, which reads `host_framerate`, `host_timescale` (`0x1068c44c`) and the `-tools`
  parameter (`0x1034e270`) and has one caller (`0x10197a50`). The constants were read in REA: 0.1
  (`9a9999999999b93f`), 0.001 (`fca9f1d24d62503f`), 2.0 (double and float). The callee after the
  clamp (`0x101582c0`) returns the frame time plus a drift correction and has no clamp of its
  own. 0.001 at `0x1034a8e0` is shared by 25 sites, so the constant itself is never patched.
- **Evidence:** `search_strings` `ev_dce6615ecccf`, `xrefs` `ev_6dbea0d377ce` `ev_0c6097ea74c4`,
  `procedure_assembly` of `0x101957f0` `ev_02e4e92b42a6`, `read_bytes` of the constants
  `ev_e1a9dbc035e9` (0.1) `ev_0764693e610d` (0.001) `ev_bb612230976c` (2.0) `ev_6fcaf166a296`
  (`-tools`), of the clamp `ev_f0d7a8e043c1`, `procedure_callers` `ev_43b75c60aade`,
  `procedure_pseudo_code` of `0x101582c0` `ev_b4f2cda5bdf1`, `xrefs` of 0.001 `ev_19cb44195743`;
  bundle `research/rea/frametime-579.evidence.json`.
- **Confidence:** `observed` for the instructions, constants and match; `inferred` for the
  names `host_frametime` (`0x1068b598`) and `host_frametime_unbounded` (`0x1068b59c`), from how
  the function uses them.
- **Status:** `verified in game` on Windows (#579, hidden runs of `tests/game/frametime_uncap.cfg`
  in `sp_a1_intro3`, about 1700 to 1900 fps at `fps_max 0`). Off: 20003 frames took 10.71 s of
  wall time and 1208 ticks (20.13 s) of game time, 1.88 times real time. On: 20003 frames took
  10.97 s and 658 to 660 ticks (10.97 to 11.00 s), with `cl_clock_correction` 0 and 1. At
  `fps_max 300` off and on both match wall time (602 and 604 ticks in 10.04 and 10.06 s). An on
  stretch measured right after the off stretch ran about 6% slow at first (674 ticks in 11.91 s),
  most likely the client's clock correction taking back the time the floor had run ahead.
- **Risks:** a game update that moves or rewrites the clamp fails the scan or the 0.001 check;
  the row then stays unavailable and `p2sr_status` says why. The patch goes in and out only
  between engine frames, from the frame event on the game thread that runs
  `Host_AccumulateTime`. It stays out while a load runs, so a load's uncapped frames
  (`load_uncap`) still count a full millisecond each, as before. If something else rewrote the
  two bytes, the patch refuses (`BytePatch` compares first) and the fix gives up for the session.

## Linux

#581. `engine.so` is stripped, so `Host_AccumulateTime` was found from its constants and
strings, then checked against the Windows function's shape.

- **Function:** `0x47efc0`, cdecl `( float dt )`, one caller (`0x481c4e`). It is the only
  function that reads the doubles 0.1 (`0x733e88`) and 0.001 (`0x733e80`) together with the
  `-tools` parameter (`0x742bef`) and adds `dt` to the accumulated time first. The one other
  candidate with all three (`0x55cbf0`) is `SV_InitGameDLL`'s tick interval check.
- **What GCC made of the 1x clamp:** SSE, not x87, with one branch per ceiling.
  - Both branches store the unclamped frame time (`movss [0xbb3c10], xmm0`) and compare it with
    their ceiling (0.1 as a double, or 2.0 as a float at `0x73ff48` with `-tools`).
  - Each then compares it as a double with 0.001 (`comisd xmm1, [0x733e80]`). Below that,
    both jump to the one floor load at `0x47f11c` (`movss xmm0, [0x733ec8]`, the float 0.001):
    the normal branch with `jbe` at `0x47f29a`, the `-tools` branch by falling through its
    `ja` at `0x47f11a`.
  - `0x47f124` stores `xmm0` as the frame time (`movss [0xbb3c14], xmm0`).
  - The scaled path (`host_timescale` other than 1) has its own floor (`0x47f360`), left alone
    as on Windows.
- **Signature (Linux):** `F3 0F 10 0D ? ? ? ? F3 0F 11 05 ? ? ? ? 0F 2F C8 0F 86 ? ? ? ? 66
  0F EF C9 F3 0F 5A C8 66 0F 2F 0D ? ? ? ? 77 08 F3 0F 10 05 ? ? ? ? F3 0F 11 05 ? ? ? ? E9`,
  at `0x47f0f1`: the `-tools` branch from its ceiling's load to the jump after the store.
  - `frametime_floor_load = 43`: the floor's `movss` at `0x47f11c`.
  - `xref_frametime_floor = 37`: the comparison's operand, `0x733e80`, the double 0.001 that
    install checks. On Windows it is the load's own operand. Here the load reads a float, so the
    comparison's double is the one checked; it sits 6 bytes before the load in the same match.
  - `frametime_floor_skip = "EB 06"`: `jmp short` from 45 to 51, the frame time's store. Only
    the patched instruction's first two bytes (`F3 0F`) are written. Both jumps to the floor
    land on its first byte (IDA lists only `0x47f11a` and `0x47f29a`), nothing jumps into the
    six bytes after it, and `xmm0` still holds the unclamped frame time on both paths, below the
    ceiling, so the store keeps what the floor would have kept from 1 ms up.
- **Matches:** 1 (IDA byte scan of the copy). The shorter run from the `comisd` to the store
  (`66 0F 2F 0D ? ? ? ? 77 08 F3 0F 10 05 ? ? ? ? F3 0F 11 05`) also matches once.
- **Confidence:** `observed` for the instructions, constants, jumps and match; `inferred` for
  the function's name and for `host_frametime` (`0xbb3c14`) and `host_frametime_unbounded`
  (`0xbb3c10`), from how the function uses them.
- **Status:** installs on Linux and keeps the ceiling; the effect above 1000 fps isn't shown.
  One hidden WSL run of `tests/game/frametime_uncap.cfg` with 600 frames per half (Xvfb, software
  rendering, `-ip 127.0.0.1`, muted) passed: `p2sr_status` lists `frametime_uncap` as `active`,
  and the patch went in and out with no "changed by something else". The copy ran at about
  7 fps, so most frames hit the 0.1 s ceiling: on, 603 frames took 84.9 s of wall time and
  3610 ticks (60.2 s); off, 603 frames took 84.7 s and 3618 ticks (60.3 s). Both are about
  603 x 0.1 s, so the ceiling still holds with the floor skipped. Still owed: a run above
  1000 fps on a Linux machine with a GPU, where game time should follow wall time with the fix
  on and run ahead of it with the fix off.

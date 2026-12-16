# Instant savestates

Task #619, opt-in since #1019. Format: [README](README.md).

## Only in a game started with them (#1019)

They replace tier0's allocator and hook ntdll and several modules from the game's first
allocation, so a session with them is never legal. They are no setting (#1218): Practice mode's
Restart with instant savestates (`src/core/client_restart.cpp`) starts one game with them through
the resume file, and that game leaves `instant_savestates_ran` in the user data folder, so the next
start through the boot step asks first (`src/features/game_restart/instant_launch.h`). A start without them installs none of their
hooks and leaves tier0's allocator table as tier0 made it; `p2sr_status` reads the table and
says so ("instant savestates: off this start ... N of N slots are tier0's own"). They are the
only savestates: without them the savestate row and keys say what they need and offer the
restart. A start with them adds the run mode reason `instant_savestates`: the badge says
"Run · not legal" and the pre-run check offers Restart for runs.

## Binaries

| OS | File | SHA-256 (first 16) | Notes |
|---|---|---|---|
| Windows | `bin/tier0.dll` | `f25b597e21b99a42` | |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8` | |
| Windows | `bin/vstdlib.dll` | `4558d3644633d896` | |
| Windows | `bin/vaudio_miles.dll` | `23a152f482c82feb` | |
| Windows | `bin/binkw32.dll` | `d88739e35a08210a` | exports only |
| Windows | `bin/filesystem_stdio.dll` | `96150e5d9e605a65` | |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c912` | |
| Linux | `bin/linux32/libtier0.so` | `071273d86d2e4c82` | |
| Linux | `bin/linux32/engine.so` | `3bdd4bf75ed7e03e` | |
| Linux | `bin/linux32/libvstdlib.so` | `e75a31ddabdd225d` | |
| Linux | `bin/linux32/vaudio_miles.so` | `0d3a96c0f9c0e5ed` | |
| Linux | `bin/linux32/valve_avi.so` | `097fd16ed9726368` | |
| Linux | `bin/linux32/filesystem_stdio.so` | `44a6ccc76805199c` | |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c3a12eeb9` | |

## Why not the game's own save

- **Refused in challenge mode.** `CSaveRestore::SaveGameSlot` (engine.dll `0x101a37d0`) rejects
  every save that isn't `quick`, `autosave` or `autosavedangerous` while `map_wants_save_disable`
  isn't 0, and challenge mode sets it.
- **Slow.** Loading one takes 0.6 to 1.5 s in sp_a1_intro3 and shows the loading screen; almost all
  of it is the level load.

## How it works

The design is ChocolateLoading's (MIT, see THIRD_PARTY_NOTICES.md). A savestate is a copy of the
game's memory, taken and put back between two frames while every other thread is stopped:

1. **From the start** (`src/engine/savestates/early.cpp`): as tier0 is mapped, before it runs, its
   allocator's slots go to an arena (1 GB of address space, write-watched). ntdll's reservations
   and file calls are followed, and the guards hook the modules they need as those load.
2. **Save** (`snapshots.cpp`): the arena, the writable sections of the game's modules and the
   memory the engine reserved itself go to page-file backed stores.
3. **Load:** only the pages written since the save are copied back. Going back to another
   savestate copies all of it.
4. **Guards** (`guard_*.cpp`): what the game refers to outside that memory (Direct3D objects,
   open files, Steam callbacks, MP3 decoders, Bink videos) stays alive while a savestate needs it.

**What the client keeps itself.** Its own memory isn't part of a savestate. So a load also puts
back the bridge's level and timer tracking, the timer's attempt and the split triggers, reads the
players again (else a zone they stood in fires again), drops the render caches and makes the
ghost's model anew.

**Keys after a load (#801).** The input system's and the client's button state are game memory,
so a load brought back the keys as they were at the save. The input system takes a press only for
a button whose bit is clear, so the key that saved (still down then) swallowed its next press, and
a button held then stayed held. After a load the input system lets go of every button
(`IInputSystem` slot 28, which posts a release event for each, so the engine's binds run their
`-` side), and the bridge runs `-name` for each of the player's key buttons (`held_buttons.h`),
as after a demo. The client's `IN_ClearStates` (`client_clear_input_slot`) still runs; it only
resets the mouse. **Evidence:** IDA (idalib) on copies of `bin/inputsystem.dll` (`8ee9c170…`),
`bin/linux32/inputsystem.so` and `portal2/bin/client.dll` (`1b22a500…`): the press handler
`0x10002100` posts only when the bit is clear, the release `0x100021b0` only when it is set.

**Frame pointers (Windows, #1202).** Whether the engine reserved a block itself (`address_space`)
and whether the shader API made a Direct3D object (`guard_d3d.cpp`) is told from the caller's stack,
through `RtlCaptureStackBackTrace`. On x86 that follows the EBP chain, so every frame of ours above
the game's must keep EBP. The client is built with `/Oy-` for that. When the Windows build moved to
Ninja (#1157), `/O2` alone left EBP free: from our hooks the walk stopped early, the engine's own
blocks and the shader API's objects went untracked, and the first load put back a heap whose
neighbours weren't restored. The game then failed an access in `CShadowMgr`'s flashlight lists
(engine.dll `0x10121a40`, under `CShadowMgr::ProjectFlashlight` `0x10126310`) and the engine ended
with exit code 100; on a desktop of its own it spun instead. The Visual Studio generator had added
`/Oy-` itself. **Evidence:** the same source built with each generator: the Visual Studio one
passes a save and load about one second after `level_start`, while the Ninja one without `/Oy-`
fails each time. A git bisect over 216 commits from #812 named #1157. The fault's address came from
a debugger attached to a hidden test game.

**Multicore rendering.** The engine's threads must be idle: the service switches `mat_queue_mode`,
`host_thread_mode`, `snd_mix_async` and `net_queued_packet_thread` off for four frames by value.
The multicore fix holds still meanwhile, and the queued frames fix frees its third render context,
which lives outside the copied memory (a load crashed on it in `materialsystem.dll`). It is made again after each savestate, so its release also lets go of the call queue's 8 MB reservation, which only a destructor would (#801, `docs/re/fixes.md`, `queued_context_call_stack`).

**At exit** every savestate is dropped at client shutdown: the Direct3D objects they hold kept
DXVK's threads running after its module was gone.

**The CRTs' per-thread data (Windows, #845).** Each game module's static CRT allocates a thread's
`_tiddata` (0x214 bytes) through tier0 with `push 214h; push 1; call _calloc_crt`. That block must
stay on tier0's heap, so `allocator_hook_windows.cpp` looks for the call's return address on the
stack of every 0x214-byte allocation. It used to ask the OS (`VirtualQuery`) about each of 64 stack
values until one was module code. `VirtualQuery` measures the whole run of pages around an address,
and the stack holds arena pointers (a run of hundreds of MB) and return addresses into modules'
code (4 to 5 MB runs). The game's own 0x214-byte blocks were scanned to the end each time:
placing a portal on sp_a1_intro6's moving wall panel (`panel_top_tiles`, a `func_brush` parented
to the robot arms) makes 15 of them, and their scans made that frame take 30 to 55 ms instead of 16.7. Now a value is
checked only when the two stack slots above it hold the call's arguments, 1 and 0x214
(`_calloc_crt` is `__cdecl` and doesn't overwrite them), so the OS is asked only about the real
call site. **Evidence:** a hidden run that computed both checks for every 0x214-byte allocation from
start-up to the map: 1498 CRT blocks, each found by both, every one with 1 and 0x214 above the
return address; the panel's 15 blocks found by neither. Linux has no such scan (one shared C
library). `tests/game/portal_panel.ps1` checks the panel's frames.

## Numbers

Hidden runs of `tests/game/cm_savestates.ps1`, Release build, sp_a1_intro3 in challenge mode:

| | Game's own save | Instant |
|---|---|---|
| Load of the last savestate | 603 ms (1511 ms the first time) | 10 to 24 ms |
| Load of another savestate, or after a restart | same | 29 to 46 ms |
| Loading screen | shown | none |
| Memory for each savestate | a file | 325 to 375 MB |

---

### Slots and types

- **Used by:** `src/engine/savestates/` (#619).
- **Found by:** each class's MSVC RTTI name leads to its vtable; every slot below was disassembled
  in the binaries listed above. The allocator's slots are also checked at runtime by the bytes of
  arguments each function pops, before anything is patched.

| Field | Where | What is there |
|---|---|---|
| `mem_alloc_type` | tier0, `CStdMemAlloc` vtable `0x10030324` | `IMemAlloc`, which every module allocates through |
| `mem_alloc_*_slot` | slots 0 to 8 | alloc, realloc, free and expand, each with a debug form, then get size: `0x1000a5a0`, `0x1000a270`, `0x1000a710`, `0x1000a3e0`, `0x1000a800`, `0x1000a4d0`, `0x10008280`, `0x100082b0`, `0x100096c0`. They pop 12, 4, 16, 8, 12, 4, 16, 8 and 4 bytes |
| `mem_alloc_region_*_slot` | slots 37 and 38 | region alloc: `0x1000aa40` (pops 16) and `0x1000a8d0` (pops 8) |
| `key_values_*_slot` | vstdlib, `KeyValuesSystem` export, vtable `0x100240d4` | slots 1 and 2 forward to `IMemAlloc` alloc and free |
| `thread_pool_*_slot` | vstdlib, `g_pThreadPool` export, `CThreadPool` vtable `0x10023c14` | slots 7 and 8 read the thread and idle counts, 9 and 10 suspend and resume |
| `file_system_async_*_slot` | filesystem_stdio, vtable `0x10047424` | slots 47 and 48 suspend and resume the async reads' pool |
| `client_clear_input_slot` | client, `CHLClient` vtable `0x10768d74` | slot 18 (`0x100d17d0`) tail-calls the input object's slot 28 (`CInput` vtable `0x10779e2c`, `0x1015a470`), which only resets the mouse's accumulated movement while the mouse is active; it lets go of no button |
| `IInputSystem::reset_input_state_slot` | inputsystem, `CInputSystem` vtable `0x10018394` | slot 28 (`0x10003420`) calls `0x100022f0( 0, 673 )`, which clears each held button's bit and posts its release event, then zeroes the analog state |
| `engine_sound_stop_all_slot` | engine, `CEngineSoundClient` vtable `0x1034611c` | slot 9 passes its bool to `0x10017880`, which stops every sound |
| `engine_frame_timing` | engine, `CEngine` vtable `0x10394d54` | the frame clock at `+0x10`: slot 7 returns the double there, slot 6 the frame time at `+0x18` |
| `audio_*_slot` | vaudio_miles, `CVAudio` vtable `0x1000c374` | slot 1 makes a 64 byte MP3 decoder, slot 2 deletes one |
| `bink_*_export` | binkw32 | `_BinkOpen@8`, `_BinkClose@4` |

- **Status:** verified in game on Windows (`tests/game/cm_savestates.ps1`).
- **Risks:** a game update that changes `IMemAlloc` leaves the feature off: the check of the popped
  bytes fails before anything is patched, and `p2sr_status` says why.

## Linux

Task #706. The design is the same; what it hooks and how differs (the `*_linux.cpp` files of
`src/engine/savestates/` and `src/os/`):

- **Hooks are imports.** The game's modules import `malloc`, `free`, `fopen`, `sem_init` and the like
  from the C library. As the dynamic loader maps one of them (its debugger hook, `_r_debug.r_brk`,
  says so), those imports are pointed at ours; no other module is affected.
- **The heap.** tier0's `CStdMemAlloc` takes its memory from `malloc`, and modules also call that
  directly, so the arena stands in for the C library's allocator. No module reserves memory itself.
- **Threads** are stopped with a spare real-time signal. Those that block every signal (the graphics
  driver's) go on; they don't touch the game's memory.
- **Waits.** A condition variable or semaphore keeps its current state across a load (`waits.h`): a
  restored one would disagree with the thread that waits on it. Windows keeps these in the kernel.
- **No write watch:** every load copies the whole arena back.
- **Module data** starts with pages the loader made read-only after relocating them (RELRO). They
  can't change, so they aren't copied.

Found with the class names GCC keeps: the name, the type_info that points at it and the vtable
after that. Slots were matched to the Windows ones above by their bodies.

| Field | Where | What is there |
|---|---|---|
| `thread_pool_*_slot` | libvstdlib, `g_pThreadPool` | slots 7 to 10, as on Windows |
| `file_system_async_*_slot` | filesystem_stdio | slots 47 and 48 |
| `client_clear_input_slot` | client | slot 18 |
| `IInputSystem::reset_input_state_slot` | inputsystem, `12CInputSystem` vtable `0x37630` | slot 28 (`0x11ed0`), the same release loop over 674 buttons as on Windows |
| `engine_sound_stop_all_slot` | engine | slot 9 |
| `engine_frame_timing` | engine, `7CEngine` vtable `0x7b9e84` | the frame clock at `+0x10` |
| `audio_*_slot` | vaudio_miles, `7CVAudio` vtable `0x2533c` | slots 2 and 3, after GCC's two destructors: `0x89a0` makes a 64 byte MP3 decoder, `0x8940` deletes one |
| `bink_*_export` | valve_avi, which has Bink built in | `BinkOpen` `0x442b0`, `BinkClose` `0x44bc0`. `engine.so` has a copy too, which plays no video in a level |

- **Status:** verified in game (`tests/game/cm_savestates.cfg`, with and without sound, and in
  sp_a2_laser_intro with its elevator video playing). Loads take 0.24 to 0.4 s under WSL's software
  renderer, and a savestate about 490 to 630 MB.

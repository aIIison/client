# Instant savestates

Task #619. Format: [README](README.md). How the game's own savestates are kept in the user's folder:
[practice.md](practice.md).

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

**Multicore rendering.** The engine's threads must be idle: the service switches `mat_queue_mode`,
`host_thread_mode`, `snd_mix_async` and `net_queued_packet_thread` off for four frames by value.
The multicore fix holds still meanwhile, and the queued frames fix frees its third render context,
which lives outside the copied memory (a load crashed on it in `materialsystem.dll`).

**At exit** every savestate is dropped at client shutdown: the Direct3D objects they hold kept
DXVK's threads running after its module was gone.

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
| `client_clear_input_slot` | client, `CHLClient` vtable `0x10768d74` | slot 18 tail-calls the input object's slot 28: held buttons are let go |
| `engine_sound_stop_all_slot` | engine, `CEngineSoundClient` vtable `0x1034611c` | slot 9 passes its bool to `0x10017880`, which stops every sound |
| `engine_frame_timing` | engine, `CEngine` vtable `0x10394d54` | the frame clock at `+0x10`: slot 7 returns the double there, slot 6 the frame time at `+0x18` |
| `audio_*_slot` | vaudio_miles, `CVAudio` vtable `0x1000c374` | slot 1 makes a 64 byte MP3 decoder, slot 2 deletes one |
| `bink_*_export` | binkw32 | `_BinkOpen@8`, `_BinkClose@4` |

- **Status:** verified in game on Windows (`tests/game/cm_savestates.ps1`).
- **Risks:** a game update that changes `IMemAlloc` leaves the feature off: the check of the popped
  bytes fails before anything is patched, and `p2sr_status` says why.

## Linux

Not ported (#706). `src/os/snapshot_memory_linux.cpp` fails closed, no slot is known, and the
`instant_savestates` row is unavailable.

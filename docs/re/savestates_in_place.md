# Instant savestates without replacing the allocator

Research spike #1194: could instant savestates copy the game's memory in place, wherever the
stock allocator put it, only once the player uses them in Practice, so that nothing is
installed at launch (#1019)? Static analysis only; no game was run. The current design is in
[savestates.md](savestates.md).

## Verdict

- **Linux: doesn't work.** tier0's allocator takes its memory from the C library's `malloc`
  (savestates.md, "Linux"), and so does every other library in the process: DXVK, the
  Vulkan driver, SDL, Steam and the client. Their blocks sit in the same arenas, under the same
  free lists in the C library's own data. A heap can't be put back in part, and putting all of
  it back rewinds the driver and everything else. Without the import hooks, there's no game
  heap to copy.
- **Windows: works with limits, on paper.** tier0 has its own allocator (a small-block heap and
  two dlmalloc spaces, all on `VirtualAlloc`). No foreign module uses it, and every region it
  owns can be found from tier0's own data without a hook. So the game heap can be copied and
  put back in place. The limits:
  - with no write watch, every restore copies the whole heap;
  - a restore is refused when an address the game freed since the save is now used by
    something else, or when a game thread started since the save;
  - the guards (Direct3D, files, Steam, Bink, MP3) are still hooks. They can be installed at the
    first save instead of at launch, but they are still installed.
- **Compared with the file fallback:** on Windows it would still be about 12 to 50 times faster than
  the game's save files (estimate below). But it's a large rewrite, two of its costs are still
  unknown, and Linux gets nothing. It doesn't replace #1019; at most it adds a Windows path
  next to it.

## Binaries

| OS | File | SHA-256 (first 16) | Notes |
|---|---|---|---|
| Windows | `bin/tier0.dll` | `51cae0fcafb86b4a` | The slot addresses match savestates.md, whose table lists `f25b597e21b99a42` for this file. Recheck that table |
| Windows | `bin/dxvk_d3d9.dll` | `44a2e74969412871` | imports only |
| Windows | `bin/steam_api.dll` | `25a1975363e587f7` | imports only |
| Windows | `bin/shaderapivk.dll` | `652fddc3aef50ce5` | imports only |
| Windows | `bin/mss32.dll` | `3c4cd1fbea9190fc` | imports only |
| Linux | `bin/linux32/libtier0.so` | `071273d86d2e4c82` | read in IDA |

REA (Ghidra 12.2) opened each file read only, through its own snapshot copy. Evidence bundle:
`research/rea/1194-savestates-in-place.json` (gitignored). Evidence IDs below are the first 12
hex digits.

## 1. Where the game's state lives under the stock allocator

### Windows: tier0's `CStdMemAlloc`

- **Module:** `tier0.dll`.
- **Function:** `CStdMemAlloc::Alloc`, vtable slot 0 (`0x1000a5a0`), sends a request by size:
  - **Up to 0x800 bytes: the small-block heap.** It tries the primary pools (`this+8`), then the
    secondary ones (`this+0xd50`). When both are full it compacts and tries again; only after
    that does it fall through ("DRASTIC MEMORY OVERFLOW: Fell out of small block heap!") to
    dlmalloc.
    - Primary (`0x10008560`): 16 KB pages carved from one 48 MB region. The region is made at
      init (`0x1000ad50`) with `VirtualAlloc( 0, 0x3000000, MEM_COMMIT, RW )`, so it's all
      committed. Its bounds are tier0 globals: start `0x1005b6bc`, next page `0x1005b6b8` and
      end `0x1005b6c0`. Each page's descriptor (0x18 bytes) is in tier0's data at `0x100496b8`.
      The page free list is at `0x100496a8`, and the pools' spin lock is at `0x100496b0`.
    - Secondary (`0x10008aa0`): 64 KB pages in a reserved region whose bounds are at
      `0x10049694` and `0x10049698`, with the next page at `0x10049690`. A page is committed when
      it's first used (`VirtualAlloc( page, 0x10000, MEM_COMMIT )`), and compaction can decommit
      it again (`VirtualFree` is called from `0x10009f10`). Descriptors are at `0x10046690`, and
      the lock is at `0x10046688`.
  - **Larger blocks: two dlmalloc spaces.** `mspace_malloc` (`0x1001a020`) runs on the space
    `0x10046650[ size < 0x40000 ]`. tier0's static initialiser makes both with
    `create_mspace( capacity, locked = 1 )` (`0x10019f80`): `0x10046650` for 256 KB and up, and
    `0x10046654` with 45 MB for the rest.
    - A space's state (`malloc_state`) sits at the start of its first `VirtualAlloc` region. Its
      segment list starts at `+0x1c4`, its lock is at `+0x1bc` and its flags are at `+0x1b8`.
    - Every chunk footer holds `mparams.magic` (`0x1005d3a8`) XOR the space's pointer.
    - The space grows with new `VirtualAlloc` segments (`sys_alloc`, `0x10018710`).
    - With its mmap flag set, a request at or above the threshold (`0x1005d3b4`) gets a region
      of its own (`0x10017f50`, `MEM_COMMIT | MEM_RESERVE | MEM_TOP_DOWN`). No list holds such a
      region, but its last words are the footer above (magic XOR space), then `7`, then `0`.
    - Freeing such a region, or a segment the space no longer needs, releases it through
      `VirtualFree` (`0x10017c40`).
- **So the whole game heap is:** tier0's writable data, the small-block regions, each space's
  segments and its own large-block regions. Every one of them can be found from tier0's globals.
  The large-block regions are the only ones that need a search: one pass over the address space
  with `VirtualQuery` (32 bit, a few thousand regions), keeping each private region whose last
  words match the footer of one of the two spaces. Reading needs no hook.
- **Also game state, as today:** the writable sections of the game's modules, and the memory
  the engine reserves itself (the hunk and the material system's `CMemoryStack`s; see question
  3).
- **Evidence:** `ev_b2f4f2af8ace` (Alloc), `ev_c1663fcc18f6` and `ev_0017deaeeb51` (the two
  small-block pools), `ev_680558f7ac32` (small-block init), `ev_27ab315b8b64`
  (`mspace_malloc`), `ev_336cb131d918` (`create_mspace`), `ev_ecaabe344030` (the static
  initialiser), `ev_e69b4b829289` (`sys_alloc`), `ev_97b0be4958b5` (large-block regions),
  `ev_7c4e76b64c4f` and `ev_f3956acfcff8` (every `VirtualAlloc` and `VirtualFree` caller),
  `ev_dfb0896dd791` (imports).
- **Confidence:** `observed` for the code paths. That the mmap flag is set is `inferred`
  (dlmalloc's default flags; the space init `0x10019e90` wasn't read).
- **Status:** `verified` (static, Windows).

### Linux

Per savestates.md (#706, `allocator_hook_linux.cpp`), tier0's `CStdMemAlloc` on Linux takes its
memory from the C library's `malloc`, and the game's modules call `malloc` themselves too. The
C library's arenas and their free lists (in the C library's own data) are shared with every
other library in the process. No range, tag or module boundary sets the game's blocks apart.
**Status:** verified (static): `CStdMemAlloc`'s first slot in `libtier0.so` (`0x157a0`, vtable
`0x396c4`) hands the size to the `malloc` import and, when that fails, calls the failure handler
and tries once more. Its other three allocating slots do the same.

## 2. What else shares that memory

| Who | Windows | Must it be rewound? |
|---|---|---|
| Valve's modules (engine, client, server, materialsystem, shaderapivk, vgui2, inputsystem, vaudio_miles, …) | tier0's heap: each module's CRT goes through tier0's allocator (`shaderapivk` imports tier0, `ev_9fbec0781a96`) | Yes. This is the game state, the same set the arena holds today |
| Their CRTs' per-thread blocks (`_tiddata`, 0x214 bytes) | tier0's small-block heap | No. Today the hook keeps them out of the arena. In place, they go back with the heap (see question 4) |
| DXVK (`dxvk_d3d9.dll`) and the Vulkan driver | the UCRT's process heap; DXVK doesn't import tier0 (`ev_2912d5bdba71`) | No, and it isn't touched |
| Steam (`steam_api.dll`) | its own CRT; no tier0 import (`ev_f4eeaffd5128`) | No |
| Miles (`mss32.dll`) | its own heap; no tier0 import (`ev_afadde19d13d`) | No |
| Bink | its own (savestates.md) | No |
| The client and RmlUi | the client's CRT. The exception is the queued-frames fix's render context, which it allocates through tier0 and already frees around a savestate | No |
| Thread stacks | the OS | No (not copied today either) |

So on Windows the shared-heap question has a clean answer: what tier0 owns is the game. On Linux
it has none.

## 3. What the current hooks are for, and what replaces each one

| Hook today (installed at launch, `early.cpp`) | Why | Without a launch-time install |
|---|---|---|
| tier0's allocator slots, and KeyValues' | puts every game block in one write-watched arena | **Dropped.** The heap is copied where it is (question 1). The cost is the write watch: `MEM_WRITE_WATCH` can only be asked for when a region is made, and only tier0 makes them. So every restore copies everything |
| CRT `_tiddata` call-site check | keeps per-thread blocks out of the arena | **Gone.** A restore is refused when a thread that runs game code started since the save (question 4) |
| `NtAllocateVirtualMemory` / `NtFreeVirtualMemory` (`address_space`) | finds the engine's own reservations (the hunk, `CMemoryStack`s) | Each one is found from the global that owns it: the hunk in engine.dll, and the material system's render-data stacks and call queue (fixes.md). **Unknown:** whether these are all of them. The current build's `address_space` records every one; listing them on a typical map answers it |
| `NtCreateFile` / `NtOpenFile` / `NtCreateEvent` / `NtCreateSemaphore` / `NtCreateMutant` / `NtClose` (file guard) | a handle the game closes after a save can't be reused under the savestate | **At the first save.** The guard only needs closes and opens that happen after the save. A close by a game caller of a handle that was open at the save is deferred, as today. That set of handles is read at the save (the process's handle list, read only) |
| Direct3D guard (`Direct3DCreate9`, `CreateDevice`, `Create*`, each class's `Release`) | every Direct3D object a savestate refers to stays alive | **At the first save.** The device and the object classes already exist then, so their vtables can be patched. A final `Release` while a savestate exists is deferred, and objects made after the save are tracked. What is lost is the count of objects alive at the save. Holding only the objects released since the save is enough within one map. For a savestate that outlives a reload of its map, it isn't proven |
| Steam (`SteamAPI_Register*` / `Unregister*`) | withdraw registrations the restored game doesn't know; re-register the ones it does | **At the first save.** Only changes after the save matter |
| Bink (`BinkOpen` / `BinkClose`), MP3 decoders (`CVAudio` slots 1 and 2) | closes and destroys after the save wait | **At the first save**, the same way |
| Module-load watch | hooks each guard's module before it makes anything | **Not needed**, since the guards above are installed on modules that are already loaded |
| Linux waits (`pthread_cond_*`, `sem_*`) | a restored wait object would strand its sleeper | Moot: Linux fails on the heap |
| Thread pool / async reads / `mat_queue_mode` and the rest | idle the engine's threads | Unchanged: interface calls and ConVars, no hooks |

So "nothing installed until first use" holds for the allocator and the address-space hooks.
The guards are still hooks, installed at the first save in Practice. They can come out again
when the savestates are dropped.

## 4. Restore correctness

The pause stays where it is today: the start of a frame on the game thread, with the job pool
and async reads suspended, the engine's threading forced off, and every other thread suspended.
Then:

1. **Check, before writing anything** (else refuse, with memory untouched; it fails closed):
   - The small-block locks (`0x100496b0`, `0x10046688`, each pool's owner word) and both
     spaces' locks are free. A held lock means a suspended thread is inside the allocator, so
     resume and try again on the next frame. The same check is needed at the save, or a held
     lock goes into the savestate.
   - Every region in the savestate is still there with the same allocation base, or is free and
     can be reserved again at that address. A large block or segment freed since the save is
     released (`VirtualFree`). If DXVK, the driver or Steam took the address since, the restore
     can't happen. **This is the main new way to fail**, and how often it happens is unknown.
   - No thread that runs game code has started since the save. Its CRT block would be one the
     restored heap thinks is free, and the heap hands it out again. Compare the thread ids at
     the save, and judge new threads by their start address (`NtQueryInformationThread`,
     read only).
2. **Copy back:** commit pages decommitted since the save, then copy tier0's data, the
   modules' writable sections, the small-block regions, the spaces' segments and large blocks,
   and the engine's reservations.
3. **Release what the restored heap doesn't know:** segments made since the save that aren't on
   the restored segment lists, and large-block regions with a valid footer that the savestate
   doesn't have. Only rewound memory and the guarded objects point into them.

The heap's bookkeeping lives in the copied memory: tier0's data holds the small-block
descriptors and free lists, each space's state sits in its own first segment, and chunk headers
sit next to their chunks. So the bookkeeping comes back consistent, as long as every region is
copied. That is why the check in step 1 must be complete. Blocks freed since the save come back
alive, which is correct, since everything that refers to them comes back too. Blocks made since
the save come back free, which is correct except for the thread case above. Handles and other OS
objects are the guards' job, as today. Threads other than the game thread are idle or don't
touch tier0's heap (DXVK, the driver and Steam use their own).

## 5. Cost

These are estimates; nothing was run.

| | Today (arena) | In place (Windows) | Game's save files |
|---|---|---|---|
| Bytes for each savestate | 325 to 375 MB | about the same. The 48 MB primary small-block region is fully committed, and dlmalloc packs less tightly than the arena's TLSF | a file |
| Save | one full copy | one full copy, plus the address-space pass (about 1 to 2 ms) | — |
| Load | 10 to 24 ms (only written pages); 29 to 46 ms for another savestate | **30 to 50 ms every time** (a full copy, as for "another savestate" today), plus the checks | 0.6 to 1.5 s, with the loading screen |
| Per frame | nothing | nothing (no write watch, no fault handler) | nothing |

Tracking written pages by page protection and a fault handler instead was considered and
rejected. The game writes tens of thousands of heap pages between two loads, and each first
write would fault, which means hitches during play.

## Legality

- **Nothing at launch, and the allocator is never touched.** A session that never saves an
  instant savestate is stock.
- **First instant save, in Practice only:** the guards' hooks go in, and the save copies memory.
- **Run mode.** Two options, and the moderators have to choose:
  - **A (recommended, simple):** the first instant save marks the session "not legal" for
    runs, with its own badge reason, until a restart. Nobody who doesn't use them has to
    restart, and there's no launch setting to find. #1019's per-launch choice becomes an
    on-use mark, and the verifiers get no new argument to check.
  - **B:** leaving Practice drops every savestate and removes every hook (original bytes put
    back and checked, shown in `p2sr_status`), and Run mode's level reload starts clean. This
    avoids the restart, but the moderators have to accept that a session whose memory was
    rewound and then unhooked is clean.

## Recommendation

1. **Keep #1019 as written.** It's needed for Linux in any case, and it's the safe baseline:
   instant savestates are a per-launch choice, off by default, and file savestates are used
   otherwise.
2. **Don't build the in-place path yet.** It's a large rewrite (finding the regions, installing
   the guards late, the refusal paths), and two things decide whether it's worth it. A throwaway
   Windows prototype, not merged, would measure both on a few maps:
   - **how often a restore would be refused:** an address freed since the save taken by
     another module, or a game thread started since the save;
   - **the full list of the engine's own reservations:** what the current build's
     `address_space` records, to confirm each one can be found from a global.
3. **If refusals are rare,** build the in-place path for Windows, using option A, which needs
   nothing from the moderators beyond what #1019 already gives. Linux keeps file savestates.
   If refusals are common, stay with #1019 and speed up the file path instead.

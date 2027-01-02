# Instant savestates

Task #619, opt-in since #1019. Format: [README](README.md).

## Only in a game started with them (#1019)

They replace tier0's allocator and hook ntdll and several modules from the game's first
allocation, so a session with them is never legal. They are no setting (#1218): Practice mode's
Restart with instant savestates (`src/features/loading/game_restart.cpp`) starts one game with them through
the resume file, and that game leaves `instant_savestates_ran` in the user data folder, so the next
start through the boot step asks first (`src/features/loading/instant_launch.h`). A start without them installs none of their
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
- **It loses challenge mode's count.** With two values written around the save and after the load, one hidden run on
  Windows saved and loaded in challenge mode with the player alive (#1196), but the game set its own seconds, portals
  and steps back to 0. A coop game can't be saved at all.

**Copying the heap in place,** without replacing the allocator at the start (#1194), was only studied. On Linux it can't
work: the game shares the C library's heap with the driver, Steam and the client. On Windows it would copy the whole heap
at each load and still need the hooks that guard Direct3D, files and Steam.

Both studies were deleted; their last version is in commit adc212864 (`docs/re/savestates_engine_saves.md` and
`docs/re/savestates_in_place.md`).

## How it works

The design is ChocolateLoading's (MIT, see THIRD_PARTY_NOTICES.md). A savestate is a copy of the
game's memory, taken and put back between two frames while every other thread is stopped:

1. **From the start** (`src/engine/savestates/early.cpp`): as tier0 is mapped, before it runs, its
   allocator's slots go to an arena (1 GB of address space, write-watched). ntdll's reservations
   and file calls are followed, and the guards hook the modules they need as those load.
2. **Save** (`snapshots.cpp`): the arena, the writable sections of the game's modules and the
   memory the engine reserved itself (`segments.cpp`) go to page-file backed stores
   (`store_copy.cpp`).
3. **Load:** only the pages written since the save are copied back. Going back to another
   savestate copies all of it.
4. **Guards** (`guard_*.cpp`): what the game refers to outside that memory (Direct3D objects,
   open files, Steam callbacks, MP3 decoders, Bink videos) stays alive while a savestate needs it.

**The arena** (`arena.h`) holds its own bookkeeping, so copying it captures the whole heap. One savestate is
the current one: every block allocated then is frozen. A frozen block is never reused or grown in place (freeing it
waits), so new blocks only take space that was free at the save. A load frees every block made since, copies the
rest back and rebuilds the free lists.

**The engine's own reservations** (`address_space.h`). The hunk is a `CMemoryStack` in engine.dll that reserves its
range once and commits pages as it grows. It holds the map's data, such as each surface's first shadow decal, whose
list is in the arena: left out of a savestate, the two don't match after a load and the engine spins for ever.

**Whose call it is** (`call_site.h`). The hooks on ntdll and Steam see every call of the process: the graphics
driver, the overlay, the client. Walking the stack out of the hook, our frames and the thin API layers (kernelbase,
kernel32, the compatibility shims) are skipped, and the first other frame must be in a game module. The Steam
overlay's detours are skipped too, but only one that called the API layer itself, which forwards the game's call.
tier0 counts as the game for wait objects only. The modules that stay loaded are found by their address range: asking
the OS (`VirtualQuery`) walks a module's pages, and one check took 137 us that way against 8 us.

**Guards.** They also let a savestate outlive a reload of its map (a death or a restart in challenge mode); another
map drops them.
- *Files:* a level change closes the old map's BSP and opens the new one, which usually gets the same handle value,
  so the old pack file would read the new map after a load. A close of a handle that a savestate needs is put off:
  the game sees it succeed. A load puts back each file's pointer, and the size of one being written (a demo).
- *Demos:* that size would cut a demo that was finished since the save, so one of the client's own demos that the
  engine closes while a savestate needs its file gets a copy at its path (`os::copy_file_to`), and the kept handle goes
  on without a name. The player's own demos are in the game's folder, where nothing is put: there the savestates that
  need the file are dropped. A load also brings back a recording that was stopped since ("The demo recorder over a
  load" below).
- *Wait objects (Windows):* an event, semaphore or mutex is a handle too, kept the same way ("Wait objects" below).
  Which handles are open is noted and put back together with the memory, while the other threads are stopped: one that
  ran on first could open or close a handle in between.
- *Direct3D:* after a level change the engine has released most objects, and the restored pointers would dangle. A
  savestate notes the engine's own reference count of each object, and a load sets it back, plus one for each
  savestate that holds it. A device reset needs every default-pool resource released: the references go, and those
  savestates can't be loaded any more.
- *The device's state (#2139):* the shader API notes in the arena what it last set on the device (textures, sampler
  states, shader constants) and doesn't send it again. A load puts the notes back but not the device, so each savestate
  has a state block of everything, and a load applies it. Before, a takeover's lead-in in sp_a2_catapult_intro loaded with
  flat yellow walls until the level changed its projected light. **How found:** the device's state read at the save and after
  the load differed in 26 sampler states, 7 textures and over 70 shader constants, and `r_flashlightdepthtexture 0`,
  which sets the projected light up anew, ended the yellow.
- *Steam:* without the guard, a notification would call into an object that the load freed or reverted.
- *MP3 decoders:* a destroyed one frees its stream, and a restored channel would point at it (a crash in
  mssmp3.asi).
- *Bink videos:* one open at the save and closed later would come back closed, and one opened since would stay open
  in Bink while the load frees it.
- *Decoders and videos of a savestate that isn't there any more:* both have a part in the arena. After a load of a
  savestate from before one opened, other things are in that part, so dropping the later savestate can't close it: it
  crashed the game in `binkw32.dll` or `vaudio_miles.dll`. It is forgotten instead, and what it has outside the arena stays
  open until the game ends (`pin_set.h`).

**The demo recorder over a load.** `CDemoRecorder` is in the arena, so a load puts it back to the recording of the save,
running and with its file open; the client's own trackers (`DemoRecorderData`, `Demos`, the stamps) follow it.

- *A recording begun since* never happened: its file has no end and is deleted.
- *An attempt's recording stopped since* goes on. When it stops again, its demo holds everything from its start over
  the savestate to the new end, as a demo of its own; the stamps write their record into it anew.
- *The player's own `record`:* stopping it drops the savestates saved while it ran, with a line in the console. One
  from before it stays, and a load of it leaves the demo as it is.
- *An attempt's recording that isn't to go on* (auto demos are off since) stays stopped: the engine's `StopRecording`
  is called past our hook, and what it writes goes into the file without a name.
- **Before:** the finished demo was cut to its size at the save, the engine kept recording into
  `demos/recording`, nothing after it was filed, and `record` said a recording was running already.
- **Checked:** `tests/game/savestate_demos.ps1`: loads after a finish, a restart and a death, and around the player's
  own recording. Every demo is whole and signed, and the player's folder has no other new file.

**Wait objects.** Each async file job holds an event, which its destructor closes. The sound cache keeps such jobs and
drops them later. When that happened between a save and its load, the load brought the job back with a handle closed
long ago, and the cache then closed that number once more. By then it could be anybody's: a file, a thread, an object
of the graphics driver.

- **Where:** `CThreadSyncObject`'s destructor (`tier0.dll` `51cae0fc…`, export `0xfba0`, `CloseHandle` at `0xfbad`),
  called by the job's destructor (`filesystem_stdio.dll` `78d4c805…`, `0x13fa0`, the event at `+0x28`) when the last
  reference goes (`0x11250`), called by `CAsyncWaveData::BlockingCopyData` (`engine.dll` `a9c3aa41…`, `0x37df0`).
- **How found:** under a debugger Windows reports the close of an invalid handle (`0xc0000008`); its stack names these.
  There was one in a run of the loop, and none in three runs with the guard.
  A test build that made events of its own after every load lost one or two of them this way in 7 of 10 runs of
  `tests/game/savestate_loop.ps1`, and none in 6 runs with the guard.
- **Not proven:** that this is what ended the loop now and then with the game's own error exit (code 100, no message).
  It fits: rare, late in a run, and in no fixed place.
- **Hooks:** ntdll's `NtCreateEvent`, `NtCreateSemaphore` and `NtCreateMutant`, for calls from tier0 or a game module.
  About 900 such objects are live on a map, and one run of the loop makes about 41,000.
- **How many are kept:** a savestate keeps nearly every one that a level restart closed after it, about 750. Nine
  slots, each saved after another `restart_level` on `sp_a3_jump_intro`, and the instant restart's own left 7,700
  handles in the table, which takes 32,768. A full table would refuse every savestate until the game is closed.
- **Made since the save:** left open by a load, as before, since a thread it left running may still wait on one.
- **Linux:** nothing to do. These objects are in the game's memory there ("Waits" under Linux).
- **Not covered:** thread handles. A thread that ends after a save would leave one behind the same way; none was seen.

**What the client keeps itself.** Its own memory isn't part of a savestate. So a load also puts
back the bridge's level and timer tracking, the timer's attempt and the split triggers, reads the
players again (else a zone they stood in fires again), drops the render caches and makes the
ghost's model anew.

**Options and binds after a load.** The game's cvars and the key binds are game memory too, so a plain load put
back every option and key changed since the save, and the config written at the quit then kept the old ones.
`GameConfig` (`src/engine/bridge/game_config.h`) reads the archived cvars, the ones the client keeps or sets
itself and every bind just before the load, and sets what differs right after it (`ExecuteClientCmd`, at once).
A key's name for `bind` comes from the input system: `IInputSystem` slots 29 (`ButtonCodeToString`, `0x100013e0`) and
31 (`StringToButtonCode`, `0x10001420`) in `inputsystem.dll` `1f7315aa…`, vtable `0x10018394`; Linux has the same slots
(vtable `0x37638`, read statically, not run). The second controller's keys (codes 146 on) are named as the first one's,
so the console can't set them: a name counts only when slot 31 gives the same code back, and those binds stay the
savestate's. In the game: `tests/game/config_saving.ps1` (a keyboard key; no controller was tried).

**Keys after a load (#801, #1402).** The input system's, the engine's and the client's button
state are game memory, so a plain load brings back the keys as they were at the save. The input
system takes a press only for a button whose bit is clear, so the key that saved (still down then)
swallowed its next press, and a button held then stayed held; a key held through the load was let
go of. Now a load leaves the player's held input exactly as it was before it ("Held keys" below):
the restore copies those bytes out first and back over the restored memory after
(`kept_memory.h`, with the engine's frame clock). A key held through the load stays held, one held
only at the save stays up, and each later release ends what its press started. Where that state
isn't found, a load does what #801 did: the input system lets go of every
button (`IInputSystem` slot 28, which posts a release event for each, so the engine's binds run
their `-` side) and the bridge runs `-name` for each of the player's key buttons
(`held_buttons.h`), as after a demo. A button whose kbutton_t wasn't found is let go of that way
too. The client's `IN_ClearStates` (slot 18) runs either way; it only resets the
mouse. **Evidence (#801):** IDA (idalib) on copies of `bin/inputsystem.dll` (`8ee9c170…`),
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

**Multicore rendering.** The engine's threads must be idle: `EngineThreads` switches `mat_queue_mode`,
`host_thread_mode`, `snd_mix_async` and `net_queued_packet_thread` off for four frames by value.
A savestate that waits for a level to come in (the instant restart's) leaves them on until it is in. When the player
has fully connected, the engine reads `mat_queue_mode` once (`CL_FullyConnected`, engine.dll `0x10095f00`) and calls
`IMaterialSystem::AllowThreading( true )` (`0x101954e0`; slot 135, materialsystem.dll `0x1000f030`) only if it isn't 0.
Nothing asks again before the next level, so the variable at 0 there meant one thread for the whole level (#2326).
**Evidence:** REA (Ghidra 12.2), `ev_e730b8f8aeff1cee95bab99a44044d6d56474ed588f00e1ba3ccc0d07159d316` and
`ev_be28a0886e00713236d90f6bb902c723b0271a6e7ecb94ef6b03690bfc240f77`; in game, "Queued Material System: ENABLED!" never came.
The multicore fix holds still meanwhile, and the queued frames fix frees its third render context,
which lives outside the copied memory (a load crashed on it in `materialsystem.dll`). It is made again after each savestate, so its release also lets go of the call queue's 8 MB reservation, which only a destructor would (#801, `docs/re/fixes.md`, `queued_context_call_stack`).

**At exit** every savestate is dropped at client shutdown: the Direct3D objects they hold kept
DXVK's threads running after its module was gone.
The copy threads (`copy_pool.cpp`) sleep until the process ends, so what they sleep on is never
destroyed: glibc's `pthread_cond_destroy` waits for every waiter, and with it the game stayed up
for ever after `quit` on Linux once a savestate had started them (#1452).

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

**Thread-local pointers (Windows, #1638; Linux: #1646, below).** A thread's own slots (`TlsAlloc`) aren't game memory, but some
point into it. The engine keeps each thread's active split screen player in a 4-byte block that the thread
allocates the first time it asks (`engine.dll` `0x1009ec00`, the slot's index at `0x1050f844`). A pool worker that
first asked after the save kept its pointer over the load, to memory that is free again in the restored heap.
Once something else took it, the worker read a wrong player number, and `client.dll` used what stood past its
table of local players: a particle query (`0x1017e050`) crashed on the call at `+0x17e0c5` or `+0x17e0c9`. So a save
notes the thread-local pointers into the arena, and a load puts them back; one that wasn't there at the save
becomes null, and its thread makes a new block. A thread's stack isn't touched.
**Evidence:** a debugger caught the crash in a worker of vstdlib's thread pool, with the main thread waiting in the
same parallel particle step, not in a load. A build that logged the slots over 441 loads found about 26 of these
pointers and only 4 that changed, each a worker's, in the engine's slot, null at the save. With the
fix off, the one of those that wasn't put back was in the one run of five that crashed.

## Numbers

Hidden runs of `tests/game/cm_savestates.ps1`, Release build, sp_a1_intro3 in challenge mode:

| | Game's own save | Instant |
|---|---|---|
| Load of the last savestate | 603 ms (1511 ms the first time) | 10 to 24 ms |
| Load of another savestate, or after a restart | same | 29 to 46 ms |
| Loading screen | shown | none |
| Memory for each savestate | a file | 325 to 375 MB |

**Made at the level's start** (`tests/game/savestate_loop.ps1 -LevelStart`, Windows, build 27196539): in challenge
mode, saved on the first frames after `level_start` and loaded 50 times in a row. That is 3 s before the elevator's door
on the first two maps and 6.6 s before the lift's on the third. No load failed and nothing crashed.

| Map | Save | Size | First load | Later loads (median, longest) |
|---|---|---|---|---|
| sp_a1_intro3 | 61 ms | 351 MB | 21 ms | 17 ms, 18 ms |
| sp_a2_laser_intro | 62 ms | 375 MB | 22 ms | 18 ms, 20 ms |
| sp_a3_jump_intro | 62 ms | 375 MB | 21 ms | 17 ms, 21 ms |

These are the operation's own time (`savestate_done_t::m_ms`). The four frames the engine's threads take to go idle
before it (`drain_frames`) come on top. A build that also printed the save's time gave the save column.

---

### When the player can go

A restart that skips the wait has to know the moment the player can go. The entities say it. No table
of maps, new signature or hook is needed: the events in `src/core/events.h` have it.

The moment is the **spawn** (`player_spawn_event_t`), unless something holds the spawned player. Then it is the first
of these inputs (`entity_input_event_t`) before the player is 48 units from the spawn. No elevator allows as much:
the arrival elevator lets the player walk 20 units, the old one 38.

| What holds the player | Input that ends it | Chambers | Ticks into the timer |
|---|---|---|---|
| Arrival elevator | `Trigger` on `*arrival_elevator-open` (`logic_relay`) | 37 | 186, in chapter 8 and sp_a4_finale1 172 (once 174) |
| Old Aperture's lift | `Open`, on some maps `open`, on `*entrance_lift_door*_movelinear` | 7 | 252; 216 in sp_a3_portal_intro, 402 in sp_a3_jump_intro |
| A view that freezes the player | `Disable` on a `point_viewcontrol` | sp_a3_01 | 772 |
| Nothing, single player | the spawn | 15 | 3 |
| Nothing, coop | the spawn: both robots drop | 48 | 72, after the run's start |

- **Arrival elevator:** `arrival_elevator-elevator_1` (`func_tracktrain`) triggers the relay 0.5 s after it arrives, and the
  relay opens the door. The player gets out 20 ticks later.
- **Coop:** `player_spawn` comes 72 ticks after the rules start the run (`StartRun`, [coop.md](coop.md)). The droppers'
  `relay_tube_open` isn't the moment: a robot waiting in its tube already triggers it before `level_start`.
- **Not every map lets the player far at once:** sp_a1_wakeup and sp_a2_laser_relays have a closed door a few steps ahead,
  and in sp_a1_intro1 and sp_a2_intro a view plays while the player already moves. They count from the spawn.
- **The same after each restart,** to the tick: in single player the timer starts at server tick 66 and the door opens
  at 252. After a map load the timer started up to 8 ticks later, and on some starts the door up to 6 more. The
  moment is known only once it comes, so a map's first start has to tell it to the restarts after it.
- **What it means for a lead-in:** an elevator's door opens 3.1 s after the timer starts, in chapter 8 2.9 s, and
  `level_start` comes 2 ticks after the timer. A lead-in of 3 s is therefore nearly the whole start there. In coop
  the kept start is the drop itself, whatever the lead-in: 1.2 s after the timer starts for the second time.
- **How found:** the entity lumps of all 108 maps read from the `.bsp` files, then hidden runs over every one with
  `+forward` held (`tests/game/level_starts.ps1`): on no map did a held player get away before the input in the table.
- **Confidence:** observed on Windows. The maps are the same on Linux.

### The paint blobs' threads

A savestate loaded after its level had ended (`restart_level`, or left and started again) hung the game on a map with
paint, sp_a3_crazy_box for one. The client draws paint blobs with a job pool of its own, "BlobulatorJobs" (three
threads), which ends with the level: the load brought the pool back without its threads, and the main thread waited
for its jobs forever.

- **The pool:** the first `CSectionBlobRenderer` makes it with vstdlib's `CreateNewThreadPool` and starts it, the last
  one stops and destroys it. Two globals keep it and the number of renderers. The renderers go when the material system
  lets go of its render targets, at every level's end.
- **The wait:** `CSectionBlobRenderer::EndTile` (Windows `0x10422dd0`) waits in `0x10420ab0` until each job's done flag
  is set, and calls `0x1041fd80` ("Recycling fragments to draw to prevent deadlock") over and over.
- **What we do** (`paint_pool.cpp`): before the first savestate the pool is made as the game makes it, unless it is
  there, and counted as used by one more. So the game never destroys it, its threads live as long as the savestates can,
  and they are stopped around a save and a load like `g_pThreadPool`'s. When the client goes, it takes its use back.

| What | Windows, client.dll | Linux, client.so |
|---|---|---|
| the pool, the number of renderers | `0x10a2eac0`, `0x10a2eac4` | `0x1a0f064`, `0x1a0f060` |
| the renderer's constructor, where it makes the pool (`blob_pool_made`, `src/source_sdk/client/blobulator.h`) | `0x10422a50`, `0x10422c40` | `0x1043d60`, `0x1044081` |
| its destructor | `0x104240e0` | `0x1043690` |
| `IThreadPool` slots: start with a name, stop | 3, 5 | 23, 5 |

- **Binaries:** client.dll `643505815f0d6da5…` and client.so of the December 2026 build. `blob_pool_made` matches
  once in each.
- **How found:** the hung thread's stack read twice in hidden runs, REA on `client.dll` (`ev_82a958f27719`,
  `ev_4794eb6dcc02`), then the "BlobulatorJobs" string's one use and the xrefs of both globals (IDA, both binaries).
- **Other pools:** `client.so` has two more renderer classes with pools of their own (constructors `0x104a690` and
  `0x104fc60`), which nothing makes. The particle manager's pool lives until the client goes.
- **Status:** verified in game on Windows (`tests/game/savestate_loop.ps1 -LevelBetween`): before, the first load hung
  in every run; now the player and the level are back after `restart_level` and after leaving to the menu.
- **Risks:** a client without the match has no instant savestates, and `p2sr_status` says why.

### The wait at ten times the speed

Does a start that ran at ten times the speed (`Rush`) end like one at normal speed? Yes, as far as two normal starts agree
with each other. Checked at `host_timescale` 10 and 60 frames a second, so with the 10 ticks a frame that `Rush` runs
since #1992, whatever the frame rate.

- **Checked:** 34 single player chambers, each restarted at both speeds without input, and the 8 coop chambers whose
  start waits for something the recorded partner's run needs, held until the run's tick (`RunStartHold`). Compared:
  every entity input with its tick, the place and angles of every solid or moving entity 200, 240 and (on all but 3) 480 ticks
  after the load, and in single player the sounds playing.
- **The same:** the timer's start, the door's tick, panels, moving platforms, turrets and the droppers.
- **Not the same,** as two starts at one speed also differ:
  - unnamed loose `prop_physics` (debris) on 6 of the 34, up to 5 units off;
  - random timers (sp_a2_intro's portal gun, ambient sounds) and the script polling in sp_a1_wakeup;
  - in coop, a dropper's cube may fall a tick earlier or later (3 of the 8, also between two hurried starts), so it lies
    elsewhere afterwards.
- **Dialogue** plays the same lines at either speed, up to about 1.5 s further or less far.
- **How far a frame goes:** 10 ticks, however long it takes (`host_framerate`). At `host_timescale` 10 it was ten times
  the frame's own length, 40 ticks and more at 14 frames a second (WSL's software renderer), so a frame could run past
  the wanted tick.
- **How long it takes:** as long as the computer needs, as the frame cap is lifted (`load_uncap`). The way to
  sp_a2_laser_chaining's fifth point, 811 ticks into the run, took 0.26 s, and 0.95 s at `host_timescale` 10. Both end on
  the same tick and place.
- **`sv_cheats` has to be on.** The engine heeds `host_framerate` only then. A map started for challenge mode begins
  without it, so `Rush` sets the variable's value alone as well, which nobody is told, and puts it back with the speed.
- **How found:** hidden runs with a script that printed the entities (`script_execute`) and `snd_dumpclientsounds`, with the
  inputs from `p2sr_debug_events 1`.
- **Confidence:** observed on Windows.

---

### Slots and types

- **Used by:** `src/engine/savestates/` (#619).
- **Found by:** each class's MSVC RTTI name leads to its vtable; every slot below was disassembled
  in the binaries listed above. The allocator's slots are also checked at runtime by the bytes of
  arguments each function pops, before anything is patched.

Declared in `src/source_sdk/` (`tier0/memory.h`, `vstdlib/`, `engine/sound.h`, `vaudio/vaudio.h`, `engine/engine_client.h`);
Bink's exports are in `guard_media.cpp`.

| What | Where | What is there |
|---|---|---|
| `IMemAlloc` | tier0, `CStdMemAlloc` vtable `0x10030324` | what every module allocates through |
| its functions | slots 0 to 8 | alloc, realloc, free and expand, each with a debug form, then get size: `0x1000a5a0`, `0x1000a270`, `0x1000a710`, `0x1000a3e0`, `0x1000a800`, `0x1000a4d0`, `0x10008280`, `0x100082b0`, `0x100096c0`. They pop 12, 4, 16, 8, 12, 4, 16, 8 and 4 bytes |
| `RegionAlloc` | slots 37 and 38 | region alloc: `0x1000aa40` (pops 16) and `0x1000a8d0` (pops 8) |
| `AllocKeyValuesMemory`, `FreeKeyValuesMemory` | vstdlib, `KeyValuesSystem` export, vtable `0x100240d4` | slots 1 and 2 forward to `IMemAlloc` alloc and free |
| `IThreadPool` | vstdlib, `g_pThreadPool` export, `CThreadPool` vtable `0x10023c14` | slot 3 starts it with a name, slot 5 stops it, slots 7 and 8 read the thread and idle counts, 9 and 10 suspend and resume |
| `IFileSystem::AsyncSuspend`, `AsyncResume` | filesystem_stdio, vtable `0x10047424` | slots 47 and 48 suspend and resume the async reads' pool |
| `IBaseClientDLL::IN_ClearStates` | client, `CHLClient` vtable `0x10768d74` | slot 18 (`0x100d17d0`) tail-calls the input object's slot 28 (`CInput` vtable `0x10779e2c`, `0x1015a470`), which only resets the mouse's accumulated movement while the mouse is active; it lets go of no button |
| `IInputSystem::ResetInputState` | inputsystem, `CInputSystem` vtable `0x10018394` | slot 28 (`0x10003420`) calls `0x100022f0( 0, 673 )`, which clears each held button's bit and posts its release event, then zeroes the analog state |
| `IEngineSound::StopAllSounds` | engine, `CEngineSoundClient` vtable `0x1034611c` | slot 9 passes its bool to `0x10017880`, which stops every sound |
| the frame clock | engine, `CEngine` vtable `0x10394d54` | the frame clock at `+0x10`: slot 7 returns the double there, slot 6 the frame time at `+0x18` |
| `IVAudio`'s decoders | vaudio_miles, `CVAudio` vtable `0x1000c374` | slot 1 makes a 64 byte MP3 decoder, slot 2 deletes one |
| Bink | binkw32 | `_BinkOpen@8`, `_BinkClose@4` |

- **Status:** verified in game on Windows (`tests/game/cm_savestates.ps1`).
- **Risks:** a game update that changes `IMemAlloc` leaves the feature off: the check of the popped
  bytes fails before anything is patched, and `p2sr_status` says why.

### Held keys

Issue #1402: a load keeps the keys held at that moment. Three layers hold a key, and a load keeps
all three as they are (`engine/bridge/held_input.cpp`), or none of them:

| Declaration (`src/source_sdk/`) | Module | What is there |
|---|---|---|
| `held_button_bits_t` (`inputsystem/input_system.h`) | inputsystem | `CInputSystem` has two input states, `0x1660` apart from `+0x99c`; the byte at `+0x99a` picks the one events go to (1 while slot 12, `PollInputState` `0x10003540`, pumps messages, then 0). Each starts with `0x58` bytes of held-button bits (674 buttons), then the press and release ticks, the analog values and the event list (a heap vector, so not kept). Only the bits are kept |
| `first_key_flags`, `KeyInfo_t` (`engine/keys.h`) | engine | the key table at `0x1068ece8`: 674 entries of 8 bytes, the bind string and then the flags byte (`0x1068ecec + key * 8`) whose bit 3 says the key is down and low three bits name the handler that took its press (docs/re/console.md, "Key releases"). Only the flags bytes are kept; the binds come back with the savestate and are set again after it ("Options and binds after a load") |
| `kbutton_t` (`client/input.h`) | client | each `+name` / `-name` command's callback pushes its `kbutton_t` and calls `KeyDown` (`0x10155710`) or `KeyUp` (`0x101557a0`). `KeyDown` indexes the button by the active split screen slot times 12 (`down[ 2 ]`, `state`), so a `kbutton_t` is 24 bytes; the buttons sit 24 bytes apart (`in_forward` `0x109e6ba8`) |

- **Signature (Windows):** `held_button_bits_t::code` =
  `0F B6 93 9A 09 00 00 8B 8B 64 36 00 00 69 D2 60 16 00 00 8D 84 1A 9C 09 00 00`, in the release
  loop `0x100022f0` that `ResetInputState` calls (1 match in inputsystem.dll). It reads the
  input state index (`+0x99a`), the poll tick (`+0x3664`), the state size (`0x1660`) and the bits
  (`+0x99c`) at exactly the offsets kept, so a build that moves them doesn't match. `first_key_flags` =
  `04 F5 ? ? ? ? 8A D0 C0 EA` in `Key_Event` (`0x101a8530`, at `0x101a85cd`,
  1 match in engine.dll); the flags byte of key 0 is the operand at +2. The table has 674 entries:
  `0x101a7dc0` counts the bound keys from `0x1068ece8` to `0x10690200`. The kbutton_t needs no
  signature: `find_button_call` reads the first `push imm32` followed by a `call` in each
  command's callback (the command found through `ICvar`); `+forward` and `-forward` give `KeyDown`
  and `KeyUp`, and a button is kept only when its `+` and `-` callbacks push the same address,
  call those two and the address is in client.dll's writable data. All 31 of `held_buttons.h`
  match (`+grenade1` and `+zoom_in` share one button). The bridge reads them before it wraps the
  client's button commands for coop (#428).
- **Signature (Linux, #1408):** the same three layers, found with IDA 9 (idalib) in the December
  2026 build (inputsystem.so `68637105028c5444`, engine.so `1825b391ab3ac1c9`, client.so
  `4fac338d52f587c0`, first 16 of the SHA-256). All three modules are stripped, and engine.so and
  client.so are built without PIC (absolute addresses, fixed by text relocations at load).
  - `held_button_bits_t::code` = `0F B6 BE 9E 09 00 00 89 7C 24 0C EB ? 8D B6 00 00 00 00 83 C3 01 81 FB A2
    02 00 00 74 ? 69 54 24 0C 60 16 00 00 89 D8 89 D9 C1 F8 05 BF 01 00 00 00 D3 E7 8D 84 82 A0 09 00
    00`, the start of `ResetInputState` (slot 28, `0x11ed0`; 1 match). It reads the state index at
    `+0x99e`, counts 674 buttons (`0x2a2`), steps `0x1660` per state and reads the bits at `+0x9a0`:
    two bytes later than on Windows, the same stride, size and count. The poll tick is at `+0x3668`.
  - `first_key_flags` = `? ? ? ? 0F 94 C2 89 C1 C0` in `Key_Event`
    (`0x49cd90`, at `0x49ce4b`; 1 match), the flags byte of key 0 as the operand at +0 (`0xbb7f04`).
    The table is at `0xbb7f00`, found through `bind` (`0x49c520`, the `"\"%s\" is not bound"`
    string), which reads the bind string at `0xbb7f00 + key * 8` and takes keys `0x72` to `0x2a1` as
    joystick keys, as on Windows. It has 674 entries: the next variable starts at `0xbb9410` =
    `0xbb7f00 + 674 * 8`.
  - `kbutton_t` is 24 bytes. `KeyDown` (`0xb54e60`, the `"Three keys down"` message) indexes by the split
    screen slot times 12. The `+forward` callback (`0xb55080`, from its `ConCommand` constructor
    call at `0x6ebef9`) is `push in_forward (0x196d950); call KeyDown`, and `-forward` (`0xb55900`)
    the same with `KeyUp` (`0xb556d0`). That is the shape `find_button_call` already reads, so
    Linux needs no decode of its own (no GOT access: the module isn't PIC). The only immediate
    before the `push` is `mov eax, ""`'s, whose next bytes aren't a call, so the scan can't
    stop early. The buttons next to it (`0x196d938`, `0x196d968`) are pushed by callbacks of their
    own, 24 bytes apart.
- **How found:** `ResetInputState` (slot 28) → `0x100022f0` and the press handler `0x10002100`;
  `Key_Event` from docs/re/console.md; the `"+forward"` string in client.dll → its `ConCommand`
  constructor call (`0x106f22b1`: callback `0x101568f0`) → `KeyDown`, and xrefs of `KeyDown` and
  `KeyUp` for the other buttons.
- **Binaries:** inputsystem.dll `1f7315aa…`, engine.dll `a9c3aa41…`, client.dll `643505815f0d6da5…`
  (Ghidra 12.2 through REA). Evidence bundles: `research/rea/held-keys-1402-inputsystem.evidence.json`
  (`ev_96793883…` `0x100022f0`, `ev_6ddeffe1…` `0x10002100`, `ev_d01e3181…` `0x10003540`,
  `ev_f474c055…` the check's one match), `research/rea/held-keys-1402-engine.evidence.json`
  (`ev_7d8b0283…` `Key_Event`, `ev_24fa3f93…` `0x101a8490`, `ev_1548cf54…` the one match,
  `ev_69b5cd00…` `0x101a7dc0`) and `research/rea/held-keys-1402-client.evidence.json`
  (`ev_ed9e09ec…` `+forward`, `ev_77368ce4…` `-forward`, `ev_a0174e34…` `KeyDown`).
- **Status:** verified in game on Windows with console commands (`tests/game/savestate_held_keys.ps1`):
  `+forward` held through a load walks on with `buttons=0x8`, `+duck` held only at the save is up,
  `+forward` held only at the save leaves the player standing. A real key held through a load (the
  input system and key table layers) needs a person: the test runner can't press keys.
- **Risks:** a build that moves any of it fails the checks and a load lets go of every key, as
  `p2sr_status` says. Kept bytes are plain flags and integers, no pointers.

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
- **No write watch:** every load copies the whole arena back. From 6.7 on the kernel can list the written pages
  (`userfaultfd` and `PAGEMAP_SCAN`). That would save about 20 to 40 ms of a load of the last savestate and nothing of
  another one's, too little for a second way to copy. What would change this: a measured load of an instant savestate
  on a real graphics card takes more than 100 ms, and more than half of that is copying.
- **Module data** starts with pages the loader made read-only after relocating them (RELRO). They
  can't change, so they aren't copied.
- **The memory map** (`/proc/self/maps`) says whether a module's data can be written back. It can be long: WSL's
  software renderer maps every texture by itself, 18,000 lines after a few map loads, with the game's modules near the
  end. A load that can't write all of it back changes nothing (#1723).
- **Thread-local pointers** are compiler thread-locals (`__thread`), not `pthread_setspecific` keys. Each module
  with such variables has a block per thread, outside the arena. `engine.so` keeps the active split screen
  player as on Windows: `CSplitScreen` (vtable `0x777538`, slot 5, `0x3c54f0`) reads a pointer from its block and
  allocates 4 bytes the first time a thread asks. `libtier0.so` keeps the thread's `CThread` in the second word of
  its block (`CThread::GetCurrentCThread`, `0x18490`). A stopped thread notes its control block (`%gs:0`) in the
  signal's handler, and the main thread finds the blocks through glibc's table there (the second word, 8 bytes
  for each module), so nothing asks the loader while a stopped thread may hold its lock.
- **The render queue's worker.** `materialsystem.so` has a job pool of its own ("MatQueue", one thread; Windows
  uses the engine's), made by its getter (`0x46d00`, the pool at `+0x2ba4`) on the first frame drawn through the
  queue. A savestate taken before that, about 0.1 s into the session's first level, didn't have it. A load then
  took the sleeping worker's object, mutex and condition variable away, and glibc ended the game
  (`pthread_mutex_lock.c`, `mutex->__data.__owner == 0`). So a save has the pool made first
  (`QueuedFrames::prepare_savestate`).
- **The loaded map's memory** is one 48 MB block (50331667 bytes) that `engine.so` takes from `libtier0.so`'s
  allocator, so it has to be in the arena; on Windows the engine reserves it itself. Until #1646 the arena refused a
  block of that size, because it grew by less than its own search asks for, and the block came from the C library
  instead. No savestate had it. The map's surfaces in it hold the first shadow on each surface (`+0xe`), and the
  lists those start are in the arena, so after a load the two didn't match: the game crashed (`0x53176b`, called from
  `0x532f30`) or ran in circles in `0x536f20`, sooner or later depending on the projected light in view.

**Where a load's time goes.** One hidden game in sp_a1_intro3 under WSL's software renderer, medians in ms, with
`wake_workers` ([loads.md](loads.md), "The threads that sleep through a pause") off and on:

| Load of | `wake_workers` | Whole | Waiting for the threads | Copying the arena | The rest |
|---|---|---|---|---|---|
| the last savestate, 322 MB of arena | off | 346 | 314 | 22 | 10 |
| the last savestate | on | 89 | 7 | 31 | 49 |
| another savestate, 322 and 394 MB in turns | off | 336 | 289 | 24 | 12 |
| another savestate | on | 91 | 7 | 32 | 50 |

With the row on, the copying and the rest take longer: the software renderer still keeps every core busy then.

Found with the class names GCC keeps: the name, the type_info that points at it and the vtable
after that. Slots were matched to the Windows ones above by their bodies.

| What | Where | What is there |
|---|---|---|
| `IThreadPool` | libvstdlib, `g_pThreadPool` | slots 7 to 10 and 5, as on Windows; the start with a name is slot 23 |
| `IFileSystem::AsyncSuspend`, `AsyncResume` | filesystem_stdio | slots 47 and 48 |
| `IBaseClientDLL::IN_ClearStates` | client | slot 18 |
| `IInputSystem::ResetInputState` | inputsystem, `12CInputSystem` vtable `0x37630` | slot 28 (`0x11ed0`), the same release loop over 674 buttons as on Windows |
| `IEngineSound::StopAllSounds` | engine | slot 9 |
| the frame clock | engine, `7CEngine` vtable `0x7b9e84` | the frame clock at `+0x10` |
| `IVAudio`'s decoders | vaudio_miles, `7CVAudio` vtable `0x2533c` | slots 2 and 3, after GCC's two destructors: `0x89a0` makes a 64 byte MP3 decoder, `0x8940` deletes one |
| the check of the popped bytes | none | Windows only: it checks that both slots pop their own arguments, as MSVC's member functions do. In GCC's convention the caller pops them, so there is nothing to compare |
| Bink | valve_avi, which has Bink built in | `BinkOpen` `0x442b0`, `BinkClose` `0x44bc0`. `engine.so` has a copy too, which plays no video in a level |

- **Status:** verified in game (`tests/game/cm_savestates.cfg`, with and without sound, and in
  sp_a2_laser_intro with its elevator video playing). Loads take 0.1 to 0.4 s under WSL's software
  renderer, and a savestate about 400 to 630 MB.

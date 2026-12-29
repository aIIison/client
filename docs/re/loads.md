# Loads: where the time goes, and what the load rows change

Task #146. Format: [README](README.md). The fixes and their numbers are in
[performance.md](../performance.md#loads).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | build 23973718; opened in REA (Ghidra 12.1.2) |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | strings only: REA's Ghidra analysis of this module didn't finish within the tool's time limit (two tries) |

Copies in `research/rea/bin/` were opened; the game folder was only read. Evidence bundle:
`research/rea/loads-engine-windows.json` (gitignored).

Linux: read later in IDA, in `bin/linux32/engine.so` (`1825b391ab3ac1c9…`) and
`portal2/bin/linux32/client.so` (`4fac338d52f587c0…`); each note says what was read there.

For the game's worker threads (#1859), of build 27196539:

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Linux | `bin/linux32/libvstdlib.so` | `e75a31ddabdd225d21ef2f69ad1a79ac7bf470263a85c5162162462e1a247ccb` | IDA (idalib) |
| Linux | `bin/linux32/libtier0.so` | `071273d86d2e4c82efb25a3aff20f6cfd84022ee2b58c8ee82b75adb343205c3` | IDA (idalib) |
| Linux | `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` | read in an older build (`3bdd4bf7…`), the same places found by their bytes |
| Windows | `bin/vstdlib.dll` | `3cc4e4e376c1fc6bf490225aac20abbf3d63cee64d35bb1946e67191d9c12eef` | the same code as build 23973718's |

---

## Where a load's time goes

Measured with `p2sr_loads` (`src/fixes/loading/load_trace.*`) through `scripts/bench.ps1 -Preset loads`,
Windows, the client with every performance row off (`p2sr_performance 0`), `fps_max 0`. A load
is timed from its command (`p2sr_loads mark; <command>` in one console line) to the first frame
the player controls (the bridge's `level_start`). Three rounds, warm (each map loaded once
before):

| Load | Total | command to level shutdown | shutdown to map_loaded | map_loaded to level_start |
|---|---:|---:|---:|---:|
| CM `restart_level` | ~5.77 s | ~1.02 s | ~4.74 s | ~13 ms |
| `changelevel` (elevator) | ~5.99 s | ~1.02 s | ~4.95 s | ~15 ms |
| `load` of a save | ~1.09 s | ~40 ms | ~1.04 s | ~12 ms |

What the numbers and the binary say:

- **The second before the level shuts down is the loading screen fading in.** The old level is
  paused meanwhile: no frame and no server tick runs between the load's start and the
  shutdown. So the fade costs time but no game ticks.
- **The old level runs on for the frame the command lands in** (#207). The console runs the
  command before that frame's server ticks, and the engine runs all of them before the load
  starts: as many as the frame's time holds. A trace in the hidden test copy (a log line per
  server tick, per frame with its loading state, and at the shutdown) showed a changelevel's
  old level 0, 2 or 4 ticks on, with the load rows off as well, at frames of 10 to 50 ms, and
  none of it after the load began; a CM restart's 2 ticks landed in the frame after the mark
  in one load and in the mark's own in the next. The stock game does the same, and the
  fullgame timer counts those ticks like any other tick of the level; the load rows can't
  change them, since nothing of the load has run yet. `p2sr_loads` prints the old level's
  tick as the load began (`load began at`: its first loading frame, or the shutdown when no
  frame loaded first), and `tests/game/fast_loads.ps1` compares the ticks from there to the
  shutdown exactly.
- **Most of the 4.7 s "load" is the loading screen waiting, not loading.** A save load of the
  same map takes about 1 s. The engine's progress repaint (`update_progress_bar`, below) asks
  the GameUI loading dialog whether it is still transitioning and, while it is, repaints in a
  loop. With the screen's transition and minimum times at 0 the same restart takes about
  0.6 s (`load_screen_delays`, below).
- **The new level starts at the same tick every time:** tick 98 after a CM restart, 94 after the
  changelevel to `sp_a1_intro4`, with the CM timer starting at tick 96. A save load's tick
  depends on the save (100 to 122 here).

---

### `ui_loadingscreen_fadein_time`, `ui_loadingscreen_transition_time`, `ui_loadingscreen_mintransition_time`

- **Module:** `portal2/bin/client.dll` (Windows), the GameUI loading screen (BaseModUI's
  `LoadingProgress`). Linux: `client.so` registers the same three (`0x6f5180`, IDA), with the
  same flag (development only) and the defaults 1.0, 1.0 and 0.5.
- **Function:** three client cvars the loading screen reads: how long it fades in from the
  last game frame, how long its transition runs, and the shortest time it stays up. The game
  marks them development-only (`help ui_loadingscreen_fadein_time` answers `"1.0" client`, but
  `cvarlist` doesn't list them and the console can't set them).
- **Used by:** `src/fixes/loading/load_screen_delays.cpp: LoadScreenDelays` (#146), found by name through
  `ICvar::FindCommandBase`. The row takes the development-only and hidden flags off (restored when
  the fixes' console registry disconnects) and sets the three to 0 through the engine's client
  command path; off puts back the values read at install.
- **Signature (Windows):** n/a, found by name. The names are in `client.dll` once each
  (`0x7efc44`, `0x7efc20`, `0x7efc64`, file offsets, by a byte scan of the hashed copy).
- **Signature (Linux):** n/a, found by name (registered at `0x6f5180`).
- **Matches:** n/a.
- **How found:** SourceAutoRecord's fast-load preset sets the same three (reference only, no code
  taken). Confirmed in the game: `help` shows them as client cvars, and the timings above change
  when they are 0.
- **Evidence:** runtime only (the bench runs in `artifacts/bench/`). REA couldn't finish
  analysing `client.dll`, so the code that reads them isn't described from the binary.
- **Confidence:** `observed` (runtime) for what they change; `inferred` for which wait each one
  controls (from the names).
- **Status:** `verified in game` on Windows (the bench). On Linux all three read 0 at the main menu
  with the row on.
- **Risks:** a renamed or removed cvar leaves the row unavailable with a `p2sr_status` issue. If
  the game ever archives them, the zero would be saved to the profile's config; the row puts
  the originals back when it is switched off and when the client shuts down.

### `CEngineVGui::UpdateProgressBar` (the progress repaint)

- **Module:** `bin/engine.dll` (Windows); Linux: `engine.so`, `0x58bac0`.
- **Function:** `CEngineVGui::UpdateProgressBar( progress )` at `0x10217960` (RVA `0x217960`),
  the only entry at slot 26 of CEngineVGui's vtable (`0x1039d454`, the vtable the constructor at
  `0x10342b35` stores into the `VEngineVGui001` object at `0x10443ea8`). It returns at once
  unless it is on the main thread, the GameUI is up and the new progress isn't lower than the
  last (`+0x9c`). It then repaints only when the progress stage changed or 50 ms passed since
  the last repaint (`0x106b89ec`, a `Plat_FloatTime` stamp), and the repaint (`0x10216f10`)
  hands the progress to the GameUI loading dialog and redraws the screen (`0x10127ae0`), in a
  loop for as long as the dialog reports it is still transitioning.
- **Used by:** the client's load hooks (`src/frontend/load_hooks.cpp`, #172), which swap the
  method's slot (`IEngineVGui::UpdateProgressBar` in `docs/re/frontend.md`) and hand each
  call to the loading screen, which moves its bar and presents from it (#312, #1240). #146
  first found the method by the scan below for a row that capped these repaints
  (`load_progress_fps`, removed in #1240: it made no measurable difference).
- **Signature (Windows):** none now; the slot is 26 (`docs/re/frontend.md`). The scan #146
  used, kept for reference: `55 8B EC 51 83 3D ? ? ? ? 00 56 8B F1 0F 84 ? ? ? ? FF 15 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 0D ? ? ? ? 8B 01 8B 90 A4 00 00 00 FF D2 84 C0 0F 85 ? ? ? ? 83 3D ? ? ? ? 00 0F 84 ? ? ? ? 8B 86 9C 00 00 00`
  (the prologue through the read of the last progress at `+0x9c`).
- **Signature (Linux):** slot 27, read in the binary (`docs/re/frontend.md`).
- **Matches:** 1 in the hashed `engine.dll` (byte scan of the file); the function's address
  appears once in the module (`0x1039d4bc`, slot 26).
- **How found:** `VEngineVGui001` (`0x1039e074`) is referenced once, by the interface
  registration at `0x1033a570`, whose factory `0x10216880` returns `0x10443ea8`. The constructor
  stores vtable `0x1039d454` there. SAR hooks `UpdateProgressBar` at `Paint + 12` (`Paint` is slot
  14 here), so slot 26; its body (above) matches what a
  progress update does.
- **Evidence:** REA `search_strings` `ev_6161fc1743e6`, `xrefs` `ev_d7e1b989691e`,
  `procedure_assembly` of the factory `ev_3f4c155bffb2`, vtable bytes `ev_ff16c8f73e43`,
  `procedure_pseudo_code` `ev_0a39f3c8d0fc` and `procedure_assembly` `ev_6b585ba96c25` of the
  method, the repaint `ev_aa897a91cb92`. Bundle `research/rea/loads-engine-windows.json`.
- **Confidence:** `observed` (static) for the body and the slot; `inferred` that `0x10127ae0`
  draws and presents a frame (it is what the repaint loop calls; not decompiled further).
- **Status:** `verified` on Windows (static), and in the game through `tests/game/fast_loads.ps1`
  (the hook installs, loads finish and count the same ticks; one changelevel with the row on
  let 8 repaints through and skipped about 14,000 calls).
  Linux: static, and hooked in the game (`p2sr_status` shows `load hooks: hooked`).
- **Risks:** a game update that reorders `IEngineVGui`: the load hooks then stay off and so
  does this row, with a `p2sr_status` line.

### `fps_max` during a load (`load_uncap`)

- **Module:** `bin/engine.dll` (Windows, `49ac3268…`): the cvar and the config writer. Linux:
  the same cvar in `engine.so`, registered with no flags at `0x266130`; the cap (`0x579230`, IDA)
  keeps the same lower bound of 30 with `sv_cheats 0`, and lets 0 through.
- **Function:** `fps_max` is the engine's frame cap. With `sv_cheats 0` the engine keeps it at
  30 or above, or 0 (the string at `0x10394d80` says so), so 0 is the uncapped value a player
  may set. The load call itself runs without frames (frontend.md, "The load hooks"); the frames
  around it, before the old level shuts down and until the client is in the new level, wait for
  the cap like any other frame.
- **Not archived:** `help fps_max` lists no flags (`help sensitivity`, for comparison, ends in
  `client archive`), and a `host_writeconfig` file written while the row had it at 0 holds no
  `fps_max` line: running it afterwards left the value as it was (`tests/game/load_uncap.cfg`,
  the writeconfig case). The game's config writer (`0x101973d0`, it prints
  `Host_WriteConfiguration: Wrote %s`) is what both `host_writeconfig` and `Host_Shutdown`
  (`0x101990a0`, which calls it with `config.cfg` before `ClientDLL_Shutdown`, so before the
  client's `client_shutdown` event) use, and `Host_ReadConfiguration` (`0x101976d0`) when no
  config exists yet. So no config the game writes holds `fps_max`, the uncapped 0 included,
  whether the game quits in the middle of a load or not (more in "The config writer"
  below). `scripts/bench.ps1` relies on the
  same ("fps_max isn't saved to the game's config").
- **Used by:** `src/fixes/loading/load_uncap.cpp: LoadUncap` (#355), found by name through
  `ICvar::FindCommandBase`. On a frame where a load runs (the bridge's `loading`: the loading plaque
  is up, or the client is connected but not in the level, or the load hooks are between the
  plaque going up and down) it keeps the player's value as text and runs `fps_max 0` through the
  engine's client command path; on the first frame where none runs it runs `fps_max <value>`,
  unless something set fps_max since. Both happen in the frame event, never inside the load call.
  Off, `p2sr_performance 0` and the client's shutdown put the value back at once. The frame event comes to Run mode
  first, so a level's first frame still has the 0; `RunMode::set_load_uncap_source` keeps it from marking the run.
- **Signature (Windows):** n/a, found by name.
- **Signature (Linux):** n/a, found by name.
- **Matches:** n/a.
- **How found:** SourceAutoRecord's `sar_loads_uncap` sets `fps_max 0` when its session ends
  and puts the old value back at the next sign-on (reference only, no code taken). REA on the
  engine for the cap's lower bound and for where the config is written.
- **Evidence:** REA `search_strings` `ev_6d7dd28d12e4` (`fps_max` and its bound) and
  `ev_1d82eca3a7e7` (the writer's strings), `xrefs` `ev_9feefcd75fb3`, `procedure_pseudo_code` of
  `Host_Shutdown` `ev_822fe3f0a203`, of the writer `ev_6a3e344183e8` and of
  `Host_ReadConfiguration` `ev_353456ee5112`. In the game: `tests/game/load_uncap.ps1`.
- **Confidence:** `observed` (runtime) for the flags and for the value during and after loads;
  `observed` (static) for the shutdown order.
- **Status:** `verified in game` on Windows and Linux (`tests/game/load_uncap.ps1`).
- **Risks:** a game update that archives fps_max: the row puts the value back on the first
  frame after a load and at shutdown, but a quit inside the load's own frames would then save
  the 0.

### The config writer (`Host_WriteConfiguration`)

- **Module:** `bin/engine.dll` (Windows, `a9c3aa41…`; the same bytes in `49ac3268…`); `bin/linux32/engine.so`
  (`1825b391…`), at `0x47e780`.
- **Function:** `0x101976d0`, `void ( int player, const char* file )`, cdecl: writes `cfg/<file>` (null:
  `config.cfg`) with `unbindall`, every bind and, for each cvar with `FCVAR_ARCHIVE`, its name and its parent's
  `m_pszString`. Player -1 writes the whole game's. It does nothing while the byte `0x1068b585` (the host is
  initialised) is 0, when no key is bound, or for a read-only file. The text goes to the file system's
  asynchronous write, so a call costs no disk wait.
- **Callers:** `host_writeconfig` (`0x10197b80`: with no argument `config.cfg`) and `Host_Shutdown` (`0x101993c0`).
  `Host_Shutdown` calls it, clears `0x1068b585` at `0x10199470` and only then runs `ClientDLL_Shutdown`. So as the
  client's `client_shutdown` event comes, the config has been written, with whatever the cvars held, and
  `host_writeconfig` writes nothing any more; commands queued there never run either. Seen in the game: a snap armed
  at the quit left its `sensitivity` and `m_yaw` in `config.cfg`.
- **Used by:** `src/engine/bridge/game_config.cpp: GameConfig`. It is detoured, so a held cvar's text is the player's
  while the writer runs (`name2`, which the client takes out of the config, is archived again for that long; a cvar the
  game doesn't archive never gets a line); and `host_writeconfig`'s callback is called when a setting changed, at moments outside play
  (`SettingsPart::write_game_config`). The callback is called directly, so a demo that records gets no command.
- **When the game runs it:** before the client's first frame, and again a little after it, once Steam's stats arrived
  (`Execing config: config.cfg`; docs/re/cloud_config.md). Seen in the game: a `sensitivity` of the file is there at
  the first frame.
- **Archived, of what the client holds for a while:** `sensitivity`, `m_yaw`, `m_customaccel`, `m_rawinput` (viewsnaps),
  the options a custom action holds, and `name2`. Not archived (`cvarlist`): `cl_forwardspeed`, `cl_backspeed`,
  `cl_sidespeed`, `mat_ambient_light_*`, `sv_player_funnel_into_portals`, `mat_queue_mode`, `ss_pipsplit`, `fps_max`,
  `cl_fov`, `cl_viewmodelfov`.
- **Signature (Windows):** `55 8B EC 81 EC 4C 01 00 00 56 8B 75`; the prologue moved is its first
  9 bytes (`push ebp; mov ebp, esp; sub esp, 14Ch`).
- **Signature (Linux):** `55 BA ? ? ? ? 89 E5 57 56 53 81 EC 6C`; the
  open bytes are the address of `config.cfg`. The prologue moved is its first 8 bytes (`push ebp; mov edx, imm32;
  mov ebp, esp`), none of them relative to where they stand.
- **On Linux:** the same function: cdecl, the same two arguments, null for `config.cfg`, and nothing while the byte
  `0xbb3cb8` is 0. `Host_Shutdown` (`0x484200`) calls it with -1 at `0x4842d5`, clears that byte at `0x4842fa` and
  runs `ClientDLL_Shutdown` (`0x38cb60`) after that, the order Windows has. `host_writeconfig` is at `0x47ec60`, its
  splitscreen twin at `0x47eb90`.
- **Matches:** 1 in each Windows build, 1 on Linux.
- **How found:** from the string `Host_WriteConfiguration: Wrote %s` (docs/re/cloud_config.md), then its callers;
  read with a disassembler (Capstone) on a copy of the file.
- **Evidence:** the writer's and `Host_Shutdown`'s REA pseudocode cited above (`ev_6a3e344183e8`, `ev_822fe3f0a203`).
  Linux: IDA's pseudocode of `0x47e780`, `0x484200` and `0x47ec60`. In the game: `tests/game/config_saving.ps1`.
- **Confidence:** `observed` (static and runtime).
- **Status:** `verified in game` on Windows and Linux.
- **Risks:** a crash between a change made during play (a console `bind`) and the next pause or level end still
  loses it.

### The threads that sleep through a pause (`CThreadPool::SuspendExecution`)

- **Declared in:** `src/source_sdk/vstdlib/job_thread.h` (the pool, its queue and the three signatures) and
  `src/source_sdk/tier0/threads.h` (`CThreadEvent`).
- **Module:** `libvstdlib.so` (Linux). `vstdlib.dll` has no such wait.
- **Function:** the game's thread pools run its jobs: reading files, sounds, particles. A load pauses a pool so that no
  job uses what the load takes away, and on Linux most of that is waiting for threads that sleep:
  - A thread without a job sleeps on its pool's queue for **100 ms at a time** (`CThreadSyncObject::Wait( event, 100 )`,
    in the loop at `0x21d10`). Only in between does it look at its own queue and at its call handle, without waiting.
    A pause comes through the call handle.
  - `CThreadPool::SuspendExecution` (`0x1d730`, slot 9) calls each thread (`CWorkerThread::CallWorker( 1 )`), then waits
    for each one's answer without a limit, then until each stands still. So it takes as long as the last thread goes on
    sleeping, up to 100 ms. A pool that is paused already only counts one more (`+0x14c`).
  - Windows' threads wait for all three at once and without a limit (`CThreadEvent::WaitForMultiple( 3, …, 0xffffffff )`,
    `CJobThread::Run`, `0x1000ab10`), so they answer at once.
- **The queue:** it counts its jobs at `+0x80`, and has a lock at `+0x88` and the event at `+0xac`. The push (`0x21a20`)
  sets the event as the count becomes 1, the pop (`0x217d0`) resets it as the count becomes 0, both under the lock. The
  event stays set until it is reset, but one `Set` (`libtier0.so`, `0x17550`) wakes one thread only: it is a
  `pthread_cond_signal`.
- **Used by:** `src/fixes/loading/wake_workers.cpp: WakeWorkers` (#1859). Around the game's own `SuspendExecution` it
  sets the event once for each thread, so all of them wake and find the call, and afterwards resets it under the queue's
  lock, unless there is a job by then. A job that comes meanwhile sets the event itself, so it runs as soon as the pool
  goes on.
- **When the game pauses a pool:** in each load 7 or 8 times. The engine waits for the file system's jobs
  (`IFileSystem::AsyncFinishAll`) as a load starts (`0x470a00`) and in `Host_Changelevel` (`0x4854a0`), and it pauses all
  pools while it tidies its memory (`0x55ca10`, called by `SV_SpawnServer`, `0x55f600`, and as the server's info arrives,
  `0x3606a0`). While a level is played it does so in one case: when it writes a save, it waits for the file system's jobs
  twice (`0x491f57`, `0x523987`, `0x52420f`). `async_serialize`, a cvar for profiling that is off, would do it on every
  frame (`0x579360`). An instant savestate pauses three pools, the file system's twice (`quiesce` in
  `src/engine/savestates/snapshots.cpp`).
- **Not covered:** a job for one certain thread waits in that thread's own queue, so it can wait up to 100 ms too. No
  load was seen to wait for one.
- **Signature (Windows):** none, it isn't needed there.
- **Signature (Linux):** the three in `job_thread.h`: `SuspendExecution` (`0x1d730`; the prologue moved is its first 6
  bytes), the sleep (`0x21d48`) and the start of the pop (`0x217d0`). The last two aren't called: they show that the
  threads and the queue look the way the fix knows them. All three have the offsets above in their bytes. `Set` and
  `Reset` are exports of `libtier0.so`.
- **Matches:** 1 each in `libvstdlib.so`.
- **How found:** from the table of `CThreadPool` (`0x462ac`), found by its class name, slot 9
  ([savestates.md](savestates.md) has the slots), then the thread's loop through `CJobThread`'s table.
  `CGlobalThreadPool` (`0x46200`), the class of `g_pThreadPool`, has the same function in that slot, so one detour covers
  both.
- **Evidence:** IDA's pseudocode and a disassembly of the functions named here; no REA evidence IDs, its Ghidra provider
  reads only PE files on this host. Windows: p2decompiled's `CJobThread_Run` and a disassembly of `0x1000ab10`.
- **Confidence:** `observed` (static, and the waits in the game). That no other place of the game pauses a pool while a
  level is played is `inferred` from the engine's code; the client's and the server's weren't searched to the end. A
  hidden game agrees: 7 pauses for each of two level loads, 2 for each of three saves, and none in 20 s of a quiet level,
  while walking and shooting portals, recording a demo, switching `mat_queue_mode` or opening the pause menu.
- **Status:** `verified in game` on Linux (hidden, WSL): each pause takes 2 to 4 ms, instead of 35 to 103 ms, and a load
  is 0.5 to 0.7 s shorter ([performance.md](../performance.md#loads)). It isn't needed on Windows.
- **Risks:** a game update that changes the pools: then a signature is gone, the fix stays off and `p2sr_status` says
  so, and loads wait as before.

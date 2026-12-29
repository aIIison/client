# Engine bridge: game events and the state snapshot

Task 1.3 (#8). Feeds every feature that listens to `core/events.h` or reads
`engine/game_state.h`. Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | image base `0x10000000` |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | image base `0x10000000` |
| Windows | `portal2/bin/server.dll` | `deb9fc303fdf4b0b0edcf58c4e1b17fbf20276f047728180f7ba7c8bf510f6b6` | image base `0x10000000`; the game reports "Portal 2 build 23973718" |
| Windows | `portal2/bin/matchmaking.dll` | `3173517b0fe3055b44ba5d1ca4ecd69ebec1f073bf918d3c615bac625c7a280e` | image base `0x10000000`; added for #85 |
| Windows | `bin/materialsystem.dll` | `b8f69f58a3c9b2021343d9e961fbbbdccf571f2c7fd59301e58dbea90953c449` | image base `0x10000000`; added for #154 |

All of them were copied to `research/rea/bin/` and only the copies were opened.

Evidence bundle: `research/rea/engine_events_server_dll.evidence.json`. It holds the
`server.dll` records and the `engine.dll` records (interface string and its registration).
REA couldn't open the `client.dll` copy: Ghidra's auto-analysis timed out three times
(330 s each). The client facts below were checked by disassembling the copied file with a
script and then seen working in the game. Their status says so.

Linux: every value below has a Linux counterpart, found in #61 and listed in [Linux](#linux)
at the end, with the three places where Linux needs different code.

### How it was checked in the game

The game was started through `p2sr.exe` from the build folder, on a separate Windows desktop
that is never shown, under a small debugger that only collects debug output and crashes.
Every console line the core prints is mirrored there. The user's foreground window never
changed in any run. Commands were given on the command line, for example
`+p2sr_debug_events 1 +map sp_a1_intro1 "+wait 400 restart_level"`. Six runs, about one
minute each. "Verified in game" below means the run printed the event or state described.

---

## Windows: start-up and the client

### `IBaseClientDLL::FrameStageNotify` (slot 35)

- **Declared in:** `src/source_sdk/client/client_dll.h`.
- **Module:** `client.dll`.
- **Function:** `IBaseClientDLL::FrameStageNotify`, slot 35 of `VClient016`. The bridge
  uses it for its first hook.
- **Used by:** `src/engine/bridge/engine_bridge.cpp: EngineBridge::watch`, #8. The first call
  installs everything else on the game thread. Stage 0 (`FRAME_START`) runs the per-frame work.
- **Signature (Windows):** n/a, a vtable slot.
- **Signature (Linux):** see [Linux](#linux) (#61).
- **Matches:** n/a.
- **How found:** each call fires once per frame per stage.
- **Evidence:** in the game: `frame` events came at frame rate with a rising frame count.
- **Confidence:** observed. **Status:** verified in game.
- **Risks:** another tool replacing the same slot. Our hook keeps calling the original it read.

### `IBaseClientDLL` slots 4, 6, 7 (Shutdown, LevelInitPostEntity, LevelShutdown)

- **Declared in:** `src/source_sdk/client/client_dll.h`.
- **Module:** `client.dll`, `VClient016`.
- **Function:** `Shutdown` (4), `LevelInitPostEntity` (6), `LevelShutdown` (7). The order
  follows the public Alien Swarm SDK `cdll_int.h`, with one extra slot after `Connect` in
  Portal 2.
- **Used by:** `EngineBridge::install_client`. `Shutdown` removes every hook while the
  modules are still loaded. `LevelInitPostEntity` fires `map_loaded` and drives `level_start`
  and `restart`. `LevelShutdown` fires `level_end`.
- **Signature (Windows):** n/a, vtable slots.
- **Signature (Linux):** see [Linux](#linux) (#61).
- **Matches:** n/a.
- **How found:** the vtable read through the interface pointer from the copied file. The
  disassembly of each slot was compared with what the SDK says it does: slot 4 tears down,
  slot 6 runs the post-entity level work, slot 7 runs the level shutdown work. Done by script
  on the copied file; REA timed out on `client.dll`.
- **Evidence:** script disassembly only (no REA record). In the game: `map_loaded` after each
  load, `level_end` before each reload, and a clean unhook at quit (no crash in our code).
- **Confidence:** observed (in the game). **Status:** verified in game; REA check pending
  (`client.dll` analysis timed out).
- **Risks:** a game update shifting the vtable. Then `map_loaded` or `level_end` would go
  missing, which shows up straight away with `p2sr_debug_events 1`.

## Windows: the engine

### `IVEngineClient` slots (`VEngineClient015`)

- **Declared in:** `src/source_sdk/engine/engine_client.h`.
- **Module:** `engine.dll`. The interface is registered at `0x1032df60`
  (`push "VEngineClient015"`).
- **Function and slots:**

  | Slot | Function | How it's used | Status |
  |---|---|---|---|
  | 5 | `GetScreenSize` | the split screen views' size, and the crosshair's scale | the public SDK's order; the address wasn't read |
  | 12 | `GetLocalPlayer` | the coop guest's own player entity (#103) | verified (script) |
  | 18 | `GetViewAngles( QAngle& )` | a coop guest's own view angles (#428); the test drive's view check (#916) | verified (script): `0x10079ea0` reads the active slot's state (`push -1; call 0x1009eac0`) and copies three floats from `+0x4a60` into the argument, `ret 4` |
  | 19 | `SetViewAngles( QAngle& )` | a driven player's view in test mode (#916) | verified (REA, see below) |
  | 20 | `GetMaxClients` (already in main) | coop role | verified in game (role `none` in single-player) |
  | 25 | `IsInGame` | `level_start` gate | verified in game |
  | 26 | `IsConnected` | menu and restart detection | verified in game |
  | 27 | `IsDrawingLoadingImage` | `level_start` waits for the loading screen to go | verified in game |
  | 53 | `GetLevelNameShort` (client state `+0xf0`) | map names | verified in game |
  | 78 | `IsPlayingDemo` | `game_state_t::m_demo_playback` | verified (script) |
  | 79 | `IsRecordingDemo` (already in main) | `game_state_t::m_demo_recording` | verified (script) |
  | 86 | `IsPaused` | `game_state_t::m_paused` | verified (script) |
  | 127 | `GetActiveSplitScreenPlayerSlot` (already in main) | which player is local in splitscreen | verified (script) |
  | 128 | `SetActiveSplitScreenPlayerSlot( int )` | the recorded partner's view on the client (#931) | verified (REA, see below) |
  | 132 | `IsSplitScreenActive` | `game_state_t::m_splitscreen` | inferred (see below) |

  The order follows the public Alien Swarm SDK `cdll_int.h` with two Portal 2 differences:
  one extra slot between 27 and 51, and one fewer between 86 and 104.
- **Used by:** `EngineBridge::on_frame`, `refresh_state`, `LevelInitPostEntity`.
- **Signature (Windows):** n/a, vtable slots.
- **Signature (Linux):** see [Linux](#linux) (#61).
- **Matches:** n/a.
- **How found:** REA string search for `VEngineClient015` (`ev_0271747fae0a`), its one xref
  at `0x1032df60` (`ev_7363cfbcd20c`), and the registration bytes (`ev_09049a39081a`) gave the
  interface object and its vtable. Each slot's body was then disassembled by script.
  - Slots 18 and 19 again in the current `engine.dll` (sha256 `a9c3aa41…d713f`, #916), whose
    addresses differ from the ones above. The registration is at `0x1032e55c`
    (`push 0x10355ea8` "VEngineClient015"; `push 0x100797a0`). The create function returns
    `0x10432c1c`, whose first dword is the vtable `0x10355474` (`ev_6a6a1076caea`,
    `ev_8bb051e2a181`). Entries `+0x48` and `+0x4c` are `0x10079d30` and `0x10079d60`
    (`ev_efca5b237b1f`).
  - Slot 18, `0x10079d30`: `push -1; call 0x1009e980` (the active split-screen slot's state),
    then it copies `+0x4a60`, `+0x4a64` and `+0x4a68` into the argument; `ret 4`
    (`ev_80f09307bc5a`).
  - Slot 19, `0x10079d60`: if any of the argument's three floats is NaN or infinite (exponent
    `0x7f800000`), it prints a warning and keeps the old angles. Otherwise each float goes through
    `0x1026f7d0` (normalised to -180..180) and is stored at the same `+0x4a60..68` of the active
    split-screen slot's state; `ret 4` (`ev_ddc0b3623924`). So it sets the view of the split-screen
    player the engine is acting for now. `EngineBridge::set_view_angles` calls it only when
    `GetActiveSplitScreenPlayerSlot` (127) is the driven player.
  - Slots 127 and 128 (#931, same `engine.dll` `a9c3aa41…d713f`): vtable `0x10355474` entries
    127 and 128 are `0x10158360` and `0x1007ab90`. Both load the split-screen object from
    `[0x10433fc4]` (`0x10433fc8`, vtable `0x10362d6c`) and jump to its slot 5 (`+0x14`,
    `0x1009ec00`) and slot 6 (`+0x18`, `0x1009ec50`). Slot 5 returns the short in a
    thread-local block (`call [0x10344690]` on `0x1050f844`, made on first use): the active
    slot. Slot 6 clamps its argument to 0 .. count - 1 (`[0x1043f038]` - 1), stores it in the
    same thread-local short and returns the slot before; when it changed and a flag is set, it
    tells the client (`call [edx + 0x11c]`). So 128 is `SetActiveSplitScreenPlayerSlot`, and it
    acts for the calling thread only (`ev_5795872c0619`, `ev_fec57bfee5f9`, `ev_9f26d3c0c01c`,
    `ev_871a614f7b1e`, `ev_0dfe86b3fb9e`, `ev_5d706430625e`). `EngineBridge::act_for` sets it,
    calls 18 or 19 (or reads the player's entity through 12) and sets the slot before back.
  - 53 returns client state `+0xf0` (the short name); 52 returns `+0xe0` (the `maps/...bsp`
    path).
  - 86 reads the paused flag.
  - 132 sits next to the splitscreen slot getters and is inferred from the SDK order after the
    two known shifts.
- **Evidence:** `ev_0271747fae0a`, `ev_7363cfbcd20c`, `ev_09049a39081a`. In the game:
  `map_loaded map=sp_a1_intro1` (53), and `level_start` exactly once per load and once after
  `restart_level` (25, 26, 27).
- **Confidence:** observed for 25, 26, 27, 53; observed (script) for 12, 78, 86; inferred
  for 132. **Status:** as in the table.
- **Risks:** 132 being wrong would make `m_splitscreen` wrong, and with it which of the two
  server players is reported as the local one. In single-player both players are the same
  player 0, so only splitscreen coop is affected. Check: start splitscreen coop and look at
  `game_state_t::m_splitscreen`.

### The demo recorder, `demorecorder`, and its slots

- **Declared in:** `src/source_sdk/engine/demo.h`.
- **Module:** `engine.dll`.
- **Function:** `CClientState::Disconnect`, `0x101e6a80`, RVA `0x1e6a80`. Near its start it
  loads the global demo recorder (`mov ecx, [recorder]`) and calls its `StopRecording`.
- **Used by:** `EngineBridge::install_demo_recorder`. The bridge hooks the recorder's
  vtable to fire `demo_start` and `demo_stop`. It catches every recording that goes through
  the engine's recorder, whoever started it (`record`, the game's own auto-record, SAR).
- **Signature (Windows):** `? ? ? ? 8B 01 8B 50 40 FF D2 8B 0D ? ? ? ?`, a part of p2boost's signature
  of that function (`stop_demos`). It starts with the demo player pointer's address. Bytes 11-12 are
  `8B 0D` (`mov ecx, [imm32]`), and 13 is the recorder pointer's address, where it ends. The code after
  it, `8B 01 8B 50 1C FF D2`, calls slot 7 (`0x1c / 4`).
- **Recorder slots:** 0 `GetDemoFile`, 1 `GetRecordingTick`, 2 `StartRecording`, 4 `IsRecording`,
  7 `StopRecording`, 8 `RecordCommand` ([its caller](console.md#running-a-command-2203)). The order follows the public SDK `IDemoRecorder`. 7 is confirmed by the call
  above, 0 by its code
  ([below](#a-demo-file-that-cant-be-opened-cdemofileisopen-and-recorder-slot-0-1903)).
- **Signature (Linux):** see [Linux](#linux) (#61).
- **Matches:** 1 in `engine.dll` (byte scan of the copy).
- **How found:** reused from p2boost (copying it is allowed by AGENTS.md). Before use, the
  bridge checks that the recorder's vtable `methods[-1]` (its RTTI locator) is inside
  `engine.dll`.
- **Evidence:** script disassembly of the hit; REA's `engine.dll` session was used only for
  the interface facts above. In the game: `demo_start name=chamber tick=100` and
  `demo_stop name=chamber ticks=398` for the game's own `chamber` recording, once each per
  load. The tick count matched the time between the two events.
- **Confidence:** observed. **Status:** verified in game (start, stop, recording tick);
  `IsRecording` was seen indirectly, because `demo_start` checks it before firing.
- **Risks:** a miss disables `demo_start` and `demo_stop` and shows in `p2sr_status`. The demo player
  ([demo_playback.md](demo_playback.md)) comes from the same signature, so it isn't found either.

### Recorder slot 3 `SetSignonState` and a recording's first tick (#412)

- **Module:** `engine.dll`.
- **Function:** the recorder's `SetSignonState( int state )`, slot 3 of the same vtable,
  between `StartRecording` (2) and `IsRecording` (4) in the public SDK's `IDemoRecorder`
  order.
- **Used by:** `EngineBridge::SetSignonState`. A
  recording started in a level records nothing at first: it asks the server for a full update
  and starts counting when that arrives. `demo_start` fires then, on state 6
  (`SIGNONSTATE_FULL`), with the tick the demo counts from (`recording_first_tick`). The
  fullgame timer counts a level from that tick, so a run's time is its demos' time.
- **The first tick:** `GetRecordingTick` (1) is the client's tick (client `gpGlobals->tickcount`)
  less the tick the recording started counting from, which is the tick of the full update, a
  few ticks after the request (the server answers on its next update). So that tick is the
  client's tick less `GetRecordingTick`, at any time after the state change.
- **Signature (Windows):** n/a, a vtable slot.
- **Signature (Linux):** the same slot by the same interface order; `DemoRecord` uses slots 2
  and 4 there like on Windows (see [Linux](#linux)). In the game the `demo_start` line comes right
  after the engine's `Recording to` line, not at the `record`.
- **Matches:** n/a.
- **How found:** the slot order of the public SDK's `IDemoRecorder` (slots 1, 2, 4 and 7 are
  already confirmed above). The rest was seen in the game, no REA session needed: a hidden
  run of `tests/game/fullgame_demos.cfg` logged the server tick, the client tick and
  `GetRecordingTick` at every server frame. After `StartRecording` at the level start (tick
  98), `GetRecordingTick` kept counting from the last recording's start until the engine
  printed `Recording to ...` and `Receiving uncompressed update from server` at server tick
  121; there it read 0 with the client tick at 102, and from then on it was always the client
  tick less 102. The second map: requested at 94, counting from 104. At the level's end the
  client tick equals the server tick, so a demo holds exactly the ticks from that first tick
  to `level_end`'s tick: 466 and 380 ticks, ending at 568 and 484.
- **Evidence:** in the game (Windows): with the hook in, `demo_start ... tick=102` comes right
  after the engine's `Recording to` line and before `Receiving uncompressed update`, so slot 3
  is called with state 6 at that moment. Demo headers 466 and 380 ticks; `102 + 466 = 568` and
  `104 + 380 = 484` are the `level_end` ticks.
- **Confidence:** observed (in the game). **Status:** verified in game (Windows).
- **Risks:** if slot 3 weren't `SetSignonState`, `demo_start` would fire only when the recording
  stops (the bridge fires a start it never saw there), and the timer would count each level
  from its start again, a few ticks longer than its demo. A failed hook disables `demo_start`
  and `demo_stop` together, as before.

### The end of a load: `CClientState::SetSignonState` state 6 and `map_loaded` (#1460)

- **Module:** `engine.dll` (SHA-256 `a9c3aa41…d713f`, the build of 2026-12-19).
- **Function:** `CClientState::SetSignonState` (`0x100adf90`), found from its own log string
  `CClientState::SetSignonState: start %i` (one xref, `0x100adfcb`). After the base check
  (`0x10068c20`, which stores the new state at `+0x68`) it switches on the state. State 6
  (`SIGNONSTATE_FULL`) calls `CL_FullyConnected` (`0x10095f00`, named by its `ETWBegin` string),
  sets the net channel's rate and timeout, then calls `CHostState::OnClientConnected`
  (`0x101a7480` → `0x101a7220`, named by its VProf string), then marks the split-screen
  players' states 6.
- **`CL_FullyConnected`:** calls slot 6 of the client DLL global (`*DAT_105001d8 + 0x18`; state 5
  calls its slot 5, `LevelInitPreEntity`, through the same global): `LevelInitPostEntity`, where
  the bridge fires `map_loaded`. The rest is progress-bar and memory-stat work, the
  `*** Map Load Complete` log, and one tick count (`0.25 s / interval` past the current tick, a
  tick value, not a clock). `CHostState::OnClientConnected` only handles a pending
  `mat_reloadallmaterials`, the `-vidmemstats` dump and a deferred call; none of it reads or
  resets a wall clock or the host's frame time.
- **Used by:** `load_delay` (#1460). SourceAutoRecord's `sar_load_delay` sleeps on the game
  thread right after `CClientState::SetSignonState` returns for state 6 (its `Session::Changed`,
  read as reference only). The client sleeps in its `map_loaded` listener instead, inside
  `CL_FullyConnected`. Since nothing between the two points looks at real time, the next host
  frame takes the same extra real time in either case. No new hook or signature.
- **Signature (Windows / Linux):** n/a: the existing `LevelInitPostEntity` slot (above, and
  [Linux](#linux)).
- **How found:** REA (Ghidra) on the copied `engine.dll`: `search_strings` for `SignonState`,
  `xrefs`, `procedure_pseudo_code` of the four functions above. Evidence:
  `research/rea/load-delay-1460.evidence.json`.
- **In the game (Windows, split screen, `tests/game/load_delay.cfg`):** at 0, Bridge Testing's
  `ptemplate_ball_fake` got `ForceSpawn` at ticks 72, 376 and 676 and `level_start` came at tick
  109. With 2000 ms, after `restart_level`: the client's frame log shows one gap of 2050 ms at the
  end of the load (frame 669 at +763.6 ms, frame 670 at +2813.1 ms), then `ForceSpawn` at 72, 373
  and 673 and `level_start` at 105. So the wait happens, and on one machine the whole game,
  server included, waits with it: no ticks are made up afterwards and the ball's cycle stays at
  the same place relative to the start (267 and 268 ticks).
- **Linux split screen (#2071).** On Bridge Testing the host role briefly went away during
  `restart_level` while split screen stayed active. Clearing the session then lost the delay.
  With the session kept, the same test showed a 2063.8 ms gap at the end of the second load
  with 2000 ms selected. The first ball after `level_start` spawned 269 ticks later without
  the delay and 267 ticks later with it. The delay stayed at 2000 until disconnect, then read 0.
- **Confidence:** observed (statically for the order, in the game for the wait).
  **Status:** verified in split screen on Windows and Linux. In online coop a waiting guest's
  game should stop while the host's server runs on. That effect on the cycle is unmeasured.
- **Risks:** a game update that moved `LevelInitPostEntity` out of state 6's handling would
  change only when the wait happens, not whether: `map_loaded` still fires at each load.

### Recording a demo to a path: `IBaseClientDLL` slots 50 and 51, recorder slot 2

- **Module:** `engine.dll` (the `record` command), `client.dll` (the two client slots).
- **Function:** the engine's `DemoRecord`, `0x1007cf20` (RVA `0x7cf20`), behind `record` and
  `_record`. In order it checks a client is present, the recorder isn't recording (recorder
  slot 4), and no demo plays. It then runs the path check `0x10167770`, which refuses an empty
  name and any name containing `\\` (two backslashes), `:` or `..` (strings at `0x10378284`, `0x10374d78` and
  `0x10380534`). Next it calls the client DLL's slot 50 (`+0xc8`), `CanRecordDemo( char*
  error, int size )`, and prints the error when that returns false. It cuts the extension off
  the name (`0x1027b0c0`, which copies up to the last `.` after any `\` or `/`), and calls the
  client DLL's slot 51 (`+0xcc`), `OnDemoRecordStart( const char* name )`. Last comes the
  recorder's slot 2, `StartRecording( name, incremental )`.
  The object behind slots 50 and 51 is the global at `0x105001d8`. `0x1007b410` stores it there
  from `client.dll`'s `CreateInterface( "VClient016" )`, the same interface the bridge already
  holds (`IBaseClientDLL`).
- **Used by:** `EngineBridge::start_recording` and `stop_recording`, for the automatic demos
  (#13). `record` can only write inside the game folder because of the path check. The client
  keeps its files in the user data folder, so the bridge makes the same calls itself, in the
  same order, with an absolute path. The start goes through the hooked slot, so `demo_start`
  and `demo_stop` fire as for any recording.
- **Signature (Windows):** n/a, vtable slots: `IBaseClientDLL` 50 and 51 (`src/source_sdk/client/client_dll.h`),
  and the recorder slots above.
- **Signature (Linux):** the recorder slots: none yet, #61. The file system part is in place
  since #414: `filesystem_stdio.so` exports the same `VFileSystem017`, and its slot 10
  (`0x3f790`) is `AddSearchPath` and slot 11 (`0x387f0`) `RemoveSearchPath` with the same
  matching (docs/re/modpacks.md). On Linux it doesn't lowercase.
- **Matches:** n/a.
- **How found:** IDA (idalib) on a copy of `engine.dll`: the disassembly of `DemoRecord`, the
  decompiled path check and extension helper, the bytes of the three refused strings, and the
  one xref of `"VClient016"`.
- **The file system only writes under a search path.** `filesystem_stdio.dll`
  (SHA-256 `96150e5d9e605a651a0e1ebc0068fb5f8bb761d6fbe74d57a989ae849621ef5e`) opens a file for writing in `0x10009d80`. After fixing the slashes it
  calls `0x10003950`, which returns true only when the path starts with one of the search
  paths' roots; otherwise the open fails ("CDemoFile::Open: couldn't open file ... for writing").
  So the bridge adds the recording folder as a search path first: `VFileSystem017` (registered
  at `0x100437f0`, object `0x10052e48`, vtable `0x10047424`) slot 10 `AddSearchPath( path,
  path_id, add_type )`, with add type 1 (at the tail) and the id `P2SR_DEMOS`. The engine calls
  the same slot as `AddSearchPath( dir, "LOGDIR", 1 )` at `0x10167b60`. Slot 11
  `RemoveSearchPath( path, path_id )` (`0x10009610`, removes the entry whose path and id both
  match) takes it out again when the hooks come out. At the tail, every game folder is searched
  first, so the folder can't shadow a game file.
- **Evidence:** in the game (hidden test copy, `-p2sr_test`, Windows): `map sp_a1_intro3`, a
  `restart_level` and a `disconnect` gave "Recording to <user data>/demos/recording/p2sr_sp_a1_intro3.dem..."
  and "Completed demo" twice, and two files in `<user data>/demos`, named
  `sp_a1_intro3_<date>_reset.dem`, with valid headers (`HL2DEMO`, map `sp_a1_intro3`, 906 and
  608 ticks), both in the store's demo index. No demo or other client file appeared in the
  game folder (only `steam_appid.txt` and DXVK's `portal2_d3d9.log`, which the game and DXVK
  rewrite at every start). Without
  the search path the same start failed with the open error above.
- **Confidence:** observed. **Status:** verified in game (Windows).

### The recorder's files and the game directory (#1018)

- **Module:** `engine.dll` (SHA-256 `a9c3aa41...d713f`).
- **Function:** `CDemoRecorder` (vtable `0x10356124`). Slot 2 `StartRecording` (`0x1007da20`)
  copies the name as given (a `MAX_PATH` buffer at `+0x540`, extension already cut by
  `DemoRecord`), sets recording (`+0x646`) and the file number (`+0x648`) to 1, and opens
  nothing. Slot 3 `SetSignonState` (`0x1007f950`): at state 3 (`SIGNONSTATE_NEW`), if a file is
  open it closes it (`0x1007d800`) and adds 1 to the number; at state 6 (`SIGNONSTATE_FULL`)
  while recording it calls `0x1007f530`, which opens `"%s.dem"` for number 1 and `"%s_%i.dem"`
  after, relative to the game directory. So one recording that goes through level changes is
  one file per level, closed at the next level's sign-on, not at `StopRecording`.
  `IVEngineClient` (`VEngineClient015`, vtable `0x10355474`) slot 35 is `GetGameDirectory`
  (`0x10002640`: `mov eax, 0x1067e098; ret`), the buffer `0x1007f530` copies (`0x104` bytes)
  in front of a relative name. Slot 34 is `Sound_ExtraUpdate`, as in the public SDK order.
- **Used by:** `DemoRecorderData` (`engine/demo_recorder_data.*`) follows the files from the
  hooked slots 2, 3 and 7 and tells `DemoStamps` when a file is ready and when it closed, with its
  path (game directory + name for a relative one), so each file gets its own record and its own
  signature. Slot 7 also runs when no file is open, before the first `SIGNONSTATE_FULL` or between
  two levels (a disconnect in the load): `Demos` hears that the recording is over all the same.
  `EngineBridge::Shutdown` stops a recording before the game quits, so the last file closes while
  the client is still there to sign it.
- **Signature (Windows):** n/a, vtable slots: `IVEngineClient` 35 (`src/source_sdk/engine/engine_client.h`) and the
  recorder slots above.
- **Signature (Linux):** the same slots by the public SDK order. The recorder slots (1, 2, 3, 4, 7)
  were already known; #1393 checked them in the game (below), not in the
  binary.
- **How found:** REA (Ghidra) on `engine.dll`: the decompiled slots 2 and 3 and `0x1007f530`
  with its format strings, the vtable slot 35 bytes and the global's xrefs. Evidence bundles
  `research/rea/demo_recorder_segments.json` and `game_directory_slot.json` (not committed).
- **Evidence:** in the game (hidden test, Windows, `tests/game/plugin_demo_data.ps1`):
  `record pdd_level` in a level, then `changelevel`, gave `pdd_level.dem` and
  `pdd_level_2.dem` in the test profile's game folder, each signed when it closed; `stop` and a
  `quit` while recording each gave one signed file.
- **A run through its loads (#1380):** the automatic demos lean on this for fullgame and chapter
  runs. A hidden run of `tests/game/fullgame_demos.cfg` (Windows) with the client's recording
  left running through `changelevel sp_a1_intro2`: the engine printed `Completed demo` for the
  first file and `Recording to ..._2.dem` for the next one before `map_loaded` of the second map,
  with no record request. The first file's packets ran from its first tick (74) to the first
  map's `level_end` (226); the second file's last packet tick (122) is the second map's
  `level_end` (190) less its level start (68), so it records from the level start on, where a
  recording asked for after the load began 4 ticks late (72). The header of the file the level
  change closed says -74 ticks (`recording time -1.2`): the engine writes `GetRecordingTick` at
  the close, after the client's tick went back to the new level's. Its packets are whole, so a
  file's ticks are its last packet's tick, not the header's. Both files signed and passed
  `demo_validator`.
- **The same on Linux (#1393):** a hidden run of the same cfg on native Linux Portal 2 (WSL, the
  December 2026 build, client built from `main`). The engine printed `Completed demo, recording
  time -1.2` for the first file and `Recording to .../p2sr_sp_a1_intro1_1_2.dem` before
  `map_loaded` of sp_a1_intro2, with one `demo_start` for the run (tick 74; the second is the
  reset's). The first file's last packet tick is 492 and the start rule fired at 162, so the run
  holds 404 ticks of it: the Container Ride split (404). The second file's last packet tick
  (498) is the second map's `level_end` (566) less its level start (68): gap 0. The timer (902
  ticks) is 404 + 498. The client filed both as `01_sp_a1_intro1.dem` and
  `02_sp_a1_intro2.dem` in the run's folder, and the Linux `demo_validator --allow-development`
  passed both. The `.ps1` reads Windows paths, so its checks were applied to the kept logs and
  demos by hand.
- **Confidence:** observed. **Status:** verified in game (Windows and Linux).

### A demo file that can't be opened: `CDemoFile::IsOpen` and recorder slot 0 (#1903)

- **Declared in:** `src/source_sdk/engine/demo.h`.
- **Module:** `engine.dll` (SHA-256 `a9c3aa41...d713f`), `engine.so` (SHA-256 `1825b391...f79f8`).
- **Function:** `CDemoFile::IsOpen`, `0x100ca3a0` on Windows and `0x417bb0` on Linux. It reads the
  file object at `+0x534` of the `CDemoFile`: false when there is none, else what that object says
  of itself (its slot 3 on Windows, 4 on Linux). The recorder's slot 0, `GetDemoFile`, gives its
  `CDemoFile`, which lies in it at `+4` (`0x1018ed20`: `lea eax, [ecx+4]; ret`; Linux `0x395aa0`).
- **What the recorder does when its file can't be opened:** nothing that the client could see. At
  state 6 the function that opens the file (`0x1007f530`, Linux `0x3987d0`) first asks `IsOpen`,
  then calls `CDemoFile::Open` (`0x100ca7f0`, Linux `0x417a30`). When that fails, `Open` prints
  `CDemoFile::Open: couldn't open file %s for %s.`, sets `+0x534` to null and returns false, and
  the caller returns. The recording flag (`+0x646`) stays set, so `IsRecording`, `IsRecordingDemo`
  and `record` all say that a demo records, while nothing is written. The next full update tries
  again. `StartRecording` can't fail on the file, as it opens none (above). With
  `demo_enabledemos 0` `SetSignonState` does nothing, and there is never a file. So a recording
  without an open file right after state 6 is one that couldn't open it.
- **Used by:** `EngineBridge::recording_without_file` (`src/engine/bridge/bridge_demos.cpp`), asked
  after the recorder's own `SetSignonState` for state 6. Such a recording is stopped, and whoever
  started it is told (`DemoRecorderData::failed`). `StopRecording` (`0x1007d930`, Linux `0x398180`)
  only clears the flag then: what closes the file (`0x1007d800`, Linux `0x397e20`) asks `IsOpen`
  first.
- **Signature (Windows):** `83 B9 34 05 00`, the `cmp dword ptr [ecx+0x534], 0` it starts with.
- **Signature (Linux):** `8B 44 24 04 8B 80 34 05 00 00 85 C0 74 12 8B 10 89 44 24 04 FF 62 10`. All
  of it is needed: `0x417c50` is the same up to the last byte, the slot it jumps to.
- **What it leads to:** n/a, both start at the function.
- **Matches:** 1 in `engine.dll`, 1 in `engine.so` (byte scan of the copies, each hit read as code).
- **How found:** from the string of the message to `CDemoFile::Open`, from there to its caller and
  to slot 3 of the recorder's vtable, which calls it: both ask the same small function first. IDA
  (idalib) on the copy of `engine.so`, a script (capstone) on the copy of `engine.dll`.
- **Evidence:** the disassembly of the functions above, on both systems. The message itself was seen
  in the game: a workshop map's demo was to go into a folder that isn't there.
- **Confidence:** observed (static). **Status:** verified on both; not yet seen in the game that the
  client stops such a recording. `tests/game/workshop_demos.ps1` makes one file fail and checks it.
- **Risks:** a miss is named in `p2sr_status`. A recording without a file then shows as one, as it
  did before, and nothing else changes.

### Recorder slot 14 `RecordCustomData` (#583)

- **Module:** `engine.dll`.
- **Function:** `IEngineClient::RecordDemoCustomData`, `0x1007c080` (RVA `0x7c080`), the one
  user of the message `"IEngineClient::RecordDemoCustomData(): Not recording a demo.
"`
  (`0x10355d50`). It loads the recorder from the global `0x1050031c`, calls its slot 4
  (`[vt+0x10]`, `IsRecording`) and prints the message when that is false. It then binary-searches
  the registered callback table (`0x10500cc4`, count at `0x10500cd0`) for the callback's name and
  calls the recorder's slot 14 (`[vt+0x38]`) as `RecordCustomData( int index, const void* data,
  int size )`, a `thiscall` with three arguments.
- **Used by:** `DemoRecorderData` (`engine/demo_recorder_data.*`), the demo verification
  stamps (#583). The client calls the slot itself with index 0, the callback every Portal 2
  build registers first (the radial menu's mouse callback), so a stock game reads past it like
  any other custom data entry. It hooks the slot too, to keep the last 8-byte cursor the game
  itself recorded: each stamp starts with that cursor, so stock playback of a stamp only
  repeats the last cursor. The stamps are written only between the full update (sign-on state
  6, slot 3 above) and `StopRecording`.
- **Signature (Windows):** n/a, vtable slot 14 (`CDemoRecorder::RecordCustomData`).
- **Signature (Linux):** slot 14 as well (#587). In the
  stripped `engine.so` the one user of the same message is `0x38aec0`, cdecl `( this, name,
  data, size )`. It loads the recorder from `0xa8b5ec` (the pointer `stop_demos`'
  operand at 14 reads too), calls its `[vt+0x10]` (slot 4, `IsRecording`), binary-searches the
  callback table (`0xa8b5d4`, count at `0xa8b5e0`) and tail-jumps to the recorder's `[vt+0x38]`
  with `( recorder, index, data, size )`: slot 14, cdecl with `this` first. Found and read in
  IDA (idalib) on the copy of `engine.so` (SHA-256 `3bdd4bf7...a199`, as above).
- **Matches:** n/a.
- **How found:** REA on the copy of `engine.dll`: the string search for "RecordDemoCustomData",
  its one xref, the containing procedure and its assembly (the `IsRecording` call, the table
  search and the `call [edx+0x38]` with three pushes).
- **Evidence:** in the game (hidden run of `tests/game/demo_stamps.ps1`, Windows): a CM attempt
  on `sp_a1_intro3` recorded the start stamps, two `cl_showpos` changes at ticks 18 and 24 and
  the finish at tick 31, all read back by `p2sr_demo_verify` with a matching checksum. The game's
  own player then played the demo to its end.
- **Evidence (Linux, #587):** one hidden WSL run (Xvfb, `-ip 127.0.0.1`, muted) of
  `tests/game/demo_stamps.cfg`, with the checks of `demo_stamps.ps1` applied to its
  `console.log`: `p2sr_demo_verify` read the attempt's demo with a matching checksum, the client,
  mode, run status and 56 feature stamps, both `cl_showpos` changes, the timer's finish and the
  game file sums (`portal2/pak01_dir.vpk` among them); the frames read to the end and the game's
  own player played the demo to its end. That run also showed the game folder for the file sums
  was found two folders above the engine module, `<game>/bin` on Linux
  (`bin/linux32/engine.so`); it is now the folder holding `bin` (`core/client.cpp`).
- **Confidence:** observed (static and in the game). **Status:** verified in game (Windows,
  Linux).

## Windows: the server

### `ServerGameDLL005` slot 4, `PlayerInfoManager002` slot 1

- **Module:** `server.dll`.
- **Function:** `IServerGameDLL::GameFrame( bool simulating )`, slot 4, `0x1016f820`, RVA
  `0x16f820`; `IPlayerInfoManager::GetGlobalVars`, slot 1.
- **Used by:** `EngineBridge::install_server`. `GameFrame` runs the per-tick work: player
  samples, `player_spawn`, the CM timer. `GetGlobalVars` gives the server's `CGlobalVars`.
- **Signature (Windows):** n/a, interface slots.
- **Signature (Linux):** see [Linux](#linux) (#61).
- **Matches:** n/a.
- **How found:** public SDK `eiface.h` order. In REA the slot-4 body scales
  `gpGlobals->frametime` (`+0x10`), runs the entity think loop and ends with `ret 4` (one
  `bool`).
- **Evidence:** `procedure_assembly` `ev_16e90b213dad`. In the game: `player_spawn` and the
  `frame` state's tick rising 60 times a second.
- **Confidence:** observed. **Status:** verified in game.
- **Risks:** an update reordering `IServerGameDLL`. A failed hook turns off the server-only
  events and lists them.

### `CGlobalVars` layout

- **Module:** `server.dll` (and `client.dll` for the base part).
- **Function:** Portal 2's `CGlobalVarsBase`: `realtime` 0, `framecount` 4,
  `absoluteframetime` 8, `curtime` 0x0c, `frametime` 0x10, `maxClients` 0x14, `tickcount`
  0x18, `interval_per_tick` 0x1c. Then `CGlobalVars`: `mapname` 0x3c, `pEdicts` 0x58. This
  is the public Alien Swarm SDK layout without CS:GO's later additions.
  `src/source_sdk/server/global_vars.h` has `static_assert`s on the offsets.
- **Used by:** `refresh_state`, `on_game_frame`, `player_entity`.
- **Signature (Windows):** n/a, a structure.
- **Signature (Linux):** see [Linux](#linux) (#61).
- **Matches:** n/a.
- **How found:**
  - GameFrame scales `+0x10` (frametime) and tests `+0x18` (tickcount) (`ev_16e90b213dad`).
  - AcceptInput's debug message prints `+0x0c` as the time (`ev_963c3dc4ad7b`).
  - The CM level-end code loops players `1..[+0x14]` (`ev_49e17300c9b7`, `ev_477716b813d3`).
- **Evidence:** as above. In the game: tick 98 at `level_start`, and the tick interval gave
  60 ticks a second.
- **Confidence:** observed. **Status:** verified in game.
- **Risks:** none known for this build. A layout change would show as nonsense ticks.

### Edicts and `GetBaseEntity` (slot 5)

- **Module:** `server.dll`.
- **Function:** an `edict_t` is 16 bytes (`m_fStateFlags`, `m_NetworkSerialNumber`,
  `m_pNetworkable`, `m_pUnk`). Flag `2` (`FL_EDICT_FREE`) marks a free slot.
  `IServerUnknown::GetBaseEntity` is slot 5 (`IHandleEntity`'s 3 slots, then
  `GetCollideable`, `GetNetworkable`, `GetBaseEntity`).
- **Used by:** `EngineBridge::player_entity`. Player `n` is edict `n + 1`.
- **Signature (Windows):** n/a.
- **Signature (Linux):** see [Linux](#linux) (#61).
- **Matches:** n/a.
- **How found:** public SDK `edict.h` and `iserverunknown.h`.
- **Evidence:** in the game: the player's position and ground flag in `frame` events matched
  the spawn point of `sp_a1_intro1` (`-8674 1773 28`, on the ground).
- **Confidence:** observed (in the game). **Status:** verified in game.
- **Risks:** none known.

### `CBaseEntity::AcceptInput`

- **Declared in:** `src/source_sdk/server/entities.h`.
- **Module:** `server.dll`.
- **Function:** `CBaseEntity::AcceptInput( input, activator, caller, variant_t value,
  outputID )`, `0x100e82d0`, RVA `0xe82d0`. It is thiscall with `ret 0x24`: 4 + 4 + 4 + 20
  (`variant_t`) + 4 bytes. The function is shared by every entity class, so it's detoured
  rather than hooked per vtable.
- **Used by:** `EngineBridge::AcceptInput` fires `entity_input` before the original runs, and
  only when the event has listeners.
- **Signature (Windows):** `55 8B EC A1 ? ? ? ? 81 EC 44`.
  The hook moves 8 bytes: `push ebp / mov ebp, esp / mov eax, [imm32]`. That's three whole
  instructions; the absolute operand stays valid when moved to the trampoline.
- **Signature (Linux):** see [Linux](#linux) (#61).
- **Matches:** 1 in `server.dll` (byte scan of the copy, then opened in REA).
- **How found:**
  - The function compares each data-map input's name with the input string.
  - Its developer message prints the target name (`this+0xd0`), the class name (`this+0x60`),
    the input and the time.
  - The value is read through `variant_t`, with its field type at `+0x10`; a type of `2`
    (`FIELD_STRING`) is used as a string.
- **Evidence:** `procedure_assembly` `ev_963c3dc4ad7b` (whole function, `ret 0x24`),
  `ev_25e250420d4a` (the input-name loop). In the game, among others:
  `entity_input target=@transition_script class=logic_script input=CallScriptFunction parameter=DispatchOnPostSpawn`,
  `target=@chapter_title_text class=game_text input=SetText parameter=#portal2_Chapter2_Title`,
  and `class=portal_stats_controller input=OnLevelStart parameter=5`. Each appeared once per
  real input.
- **Confidence:** observed. **Status:** verified in game.
- **Risks:**
  - another tool inline-patching the same prologue: our expected bytes then no longer match,
    so the detour isn't installed and `entity_input` is listed as off;
  - removing while another tool has patched on top: the patch stays and the trampoline is
    kept, never freed under a caller.

### `CProp_Portal::PlaceAfterShot`

- **Declared in:** `src/source_sdk/server/entities.h`.
- **Module:** `server.dll`.
- **Function:** the portal's placement step, `0x10390ea0`, RVA `0x390ea0`. The name is ours: the class's data map,
  set up at `0x10390b80`, lists it as `DelayedPlacementThink`. It isn't virtual and has one direct call, at
  `0x10401d66`. `this` = the portal (`CPortal_Base2D`, by its `TestRestingSurface` think name). Only when the
  placement succeeds does it call the owner's
  `IncrementPortalsPlaced( isSecondary )` (`0x10360490`) and then fire
  `OnPrimaryPortalPlaced` or `OnSecondaryPortalPlaced`.
- **Used by:** `EngineBridge::PlaceAfterShot` compares every player's portals-placed count
  before and after the original. When one went up, it fires
  `portal_placed( player, portal, position )`.
- **Signature (Windows):** `55 8B EC 83 EC 0C 53 56 57 8B F1 8D 45 F4`.
  The hook moves 7 bytes: `push ebp / mov ebp, esp / sub esp, 0xc / push ebx`.
- **Fields:** found by name ([entity_fields.md](entity_fields.md)):
  - `m_bIsPortal2` (`0x504`): the byte the function pushes as `IncrementPortalsPlaced`'s
    argument (`movzx ecx, byte [esi+0x504]`).
  - `m_vDelayedPosition` (`0x530`): the vector it passes to the virtual at vtable `+0x3b4`
    straight after a successful placement.
- **Signature (Linux):** see [Linux](#linux) (#61).
- **Matches:** 1 in `server.dll` (byte scan, then opened in REA).
- **How found:**
  - `IncrementPortalsPlaced` was found from the stats HUD format string
    `Portals Placed: %d...`, which reads `player+0x1644` (`ev_a3f164f8a54c`).
  - It has one caller, inside `0x10390ea0`.
  - It picks the output name from its argument (`ev_ead4ce5cfe94`), which ties the `0x504`
    byte to the secondary portal.
- **Evidence:** `procedure_pseudo_code` `ev_e58ff20eddeb`, `procedure_assembly`
  `ev_ead4ce5cfe94`, `ev_a3f164f8a54c`.
- **Confidence:** observed for the function, `0x504` and `0x1644`. Inferred for `0x530`:
  it is the placement origin handed on after success, but its value was never compared with
  a real portal.
- **Status:** static facts verified. The hook installed in the game, with no problem listed,
  but `portal_placed` itself was never seen: the test runs couldn't aim and fire without
  input injection. Check by hand: `p2sr_debug_events 1`, place portals in any chamber, and
  compare `pos=` with `getpos` aimed at the wall.
- **Risks:** as for `AcceptInput`.

### `CBasePlayer::UpdateSecondsTaken` (0x164c)

- **Declared in:** `src/source_sdk/server/entities.h`.
- **Module:** `server.dll`.
- **Function:** the player's statistics, `m_StatsThisLevel`. `0x1644` is the portals-placed count
  (`iNumPortalsPlaced`, found by name: [entity_fields.md](entity_fields.md)). `0x164c` is the seconds taken, a float. The statistics update at `0x1035e570`, RVA `0x35e570`, adds
  `curtime - last` to the float on every player think and never freezes it.
- **Used by:** `PlaceAfterShot` (count) and the CM timer (`seconds_taken`,
  `CmTimerTracker`).
- **Signature (Windows):** `0C 56 8B F1 F3 0F 10 8E ? ? ? ? F3`.
  The marked bytes, at 8, are the `movss xmm1, [esi+disp32]` displacement, `0x164c`.
- **Signature (Linux):** see [Linux](#linux) (#61).
- **Matches:** 1 in `server.dll` (byte scan, then opened in REA).
- **How found:** the stats HUD string `Portals Placed: %d\nSteps Taken: %d\nTime: %d:%d`
  formats `+0x1644`, `+0x1648` and `+0x164c` (as minutes and seconds) (`ev_a3f164f8a54c`).
  The only writer of `+0x164c` that adds frame time is `0x1035e570` (`ev_733dd6096e52`).
- **Evidence:** `ev_a3f164f8a54c`, `ev_733dd6096e52`, `ev_ead4ce5cfe94`.
- **Confidence:** observed.
- **Status:** verified in game for the timer start. With `sv_bonus_challenge 1` set during
  the level, `cm_timer_start` fired with the tick the count began (`tick=97`). After
  `restart_level`, `cm_timer_stop ... finished=0` fired.
- **Note on ticks:** the game's own count is this float, so `m_ticks` reports
  `lround( seconds / interval )`. Summing a float frame by frame drifts: about 6 ticks short
  over 10 minutes. The value matches what the game itself records, not an exact tick count.
  `tests/test_bridge.cpp` documents this.
- **Risks:** a miss disables only `cm_timer_start` and `cm_timer_stop` and is listed.
- **`sv_bonus_challenge` is settable (#80):** the cvar carries `FCVAR_DEVELOPMENTONLY` (1 << 1)
  and `FCVAR_HIDDEN` (1 << 4), the public SDK's values, so the console answered "Unknown
  command". The bridge clears both through `ConsoleCommandRegistry::remove_flags` and puts
  them back on remove. Seen in game (`tests/game/cm_timer.cfg`): `sv_bonus_challenge 1` then
  reads back 1; after `map` or `restart_level` it reads 0 again. The level load resets it, so the
  client sets it once the level started. The stock menu instead starts the chamber through a
  match session that keeps it on; see [Starting a challenge mode run](#starting-a-challenge-mode-run-85).
- **Solo Co-op and practice (#833):** a map started with `ss_map` (Solo Co-op), `changelevel` or
  `map` has no challenge mode session, so the client sets the cvar again at every start of that
  level, a restart too, until another map starts. Seen in game (`tests/game/practice_challenge_mode.cfg`):
  on `mp_coop_doors` in Solo Co-op the challenge mode timer ran, and after `mp_restart_level` it ran
  again from zero. The client's console prints `Unknown command: mp_restart_level` before the
  server runs it, as with `restart_level` (docs/re/restart.md).
- **The count goes back to zero once per load in Solo Co-op (#1384):** seen in game
  (`tests/game/coop_reset_count.cfg`, `p2sr_debug_events 1`): on `mp_coop_doors` the statistic
  starts counting, then about 14 ticks later, at the server's forced full update to the client
  (the console prints `player_connect_full` and `Sending full update`), it drops to zero and
  counts again. It happens on the first load and after `mp_restart_level`. A player's death in
  coop (`kill`, `cmd2 kill`) doesn't touch it. A player's own reset always reloads the level,
  so `CmTimerTracker` reports the count starting over within a level as the same attempt
  (`cm_timer_start` without a stop). It recognises a drop to zero or the first tick. A guest
  can miss those samples, so a drop of more than one tick also counts as a reset.
- **The end flags need it before the level spawns (#841):** see
  [The challenge mode end flags' spawner](#the-challenge-mode-end-flags-spawner-841). Setting the cvar
  at level start gives a coop map started that way a CM timer but no flags.
- **Console commands from the client:** `EngineBridge::run_command` queues a line through
  `IVEngineClient::ClientCmd_Unrestricted`, slot 108 (docs/re/test_mode.md).

### `CChallengeModeEndNode::Touch`

- **Declared in:** `src/source_sdk/server/challenge_mode.h`.
- **Module:** `server.dll`.
- **Function:** the challenge mode end node's touch handler, `0x103b0470`, RVA `0x3b0470`.
  It's thiscall with one argument, `other`.
  - It ignores non-players (`other->IsPlayer()`, vtable `+0x154`).
  - The byte at `this+0x4b2` selects the joke ending (it plays `ScriptedSequence.SadHorn`
    and completes nothing).
  - In coop it waits for both team flags (`+0x4b0` / `+0x4b1`).
  - Otherwise it calls the level-end routine `0x103d69c0( 5.0f )`, which writes the CM time.
- **Used by:** `EngineBridge::Touch` fires `cm_flags` on each player's first touch per
  level. After the original, when it isn't the sad horn, is single-player and is in challenge
  mode, it calls `CmTimerTracker::finish`, which fires `cm_timer_stop finished=1` at that
  tick. In coop the finish comes from `ScoreboardTempUpdate` instead (coop.md, #103). The hook goes through the handler's one vtable slot (`Module::unique_slot`).
- **Signature (Windows):** `55 8B EC 83 EC 0C 56 57 8B 7D 08 8B 07 8B 90 54 01 00 00 8B F1 8B CF FF D2 84 C0 0F 84 ? ? ?
  ? 80 BE ? ? ? ?`.
  The marked bytes, at 35, are the `cmp byte [esi+disp32], 0` displacement, `0x4b2`.
- **Signature (Linux):** see [Linux](#linux) (#61).
- **Matches:** 1 in `server.dll` (byte scan, then opened in REA). The vtable slot was found
  exactly once at run time (the bridge reported no problem).
- **How found:** from the CM level-end routines (`ev_477716b813d3`, `ev_915b8f0d29fd`,
  `ev_8169aafeabdf`, `ev_dc9c042dcfb6`, `ev_ff16bfb6fe3a`) back to their caller in the touch
  handler (`ev_45486bcf8582`).
- **Evidence:** `ev_45486bcf8582` and the level-end records above.
- **Confidence:** observed (static).
- **Status:** static facts verified. The hook installed in the game, but `cm_flags` and
  `cm_timer_stop finished=1` were never seen: reaching the flags needs a played run. Check by
  hand: start a map from the Challenge Mode menu with `p2sr_debug_events 1`, finish it, and
  compare `cm_timer_stop ticks=` with the time the game shows: `ticks * 1/60` s, to the tick.
- **Risks:** the bridge finishes the timer here only in single player; coop (host,
  splitscreen and guest) finishes from the official result, `ScoreboardTempUpdate`
  ([coop.md](coop.md#the-finish-time-scoreboardtempupdate-to-ticks)).

### Player and entity offsets

The fields the data map has are found by name ([entity_fields.md](entity_fields.md)). `m_LastCmd` isn't in it:
it is at `0xe0c` in the player (`src/source_sdk/server/entities.h`), which
`CPlayerInfo::GetLastUserCommand` copies from (`ev_cb9647e2728b`). In the game it gave
`buttons=0x0` at rest.

`CUserCmd` inside `m_LastCmd`: `viewangles` 0x0c, `forwardmove` 0x18, `sidemove` 0x1c,
`buttons` 0x24, the public SDK layout. `GetLastUserCommand` copies exactly these fields
(`ev_cb9647e2728b`). Forward and side move are divided by `cl_forwardspeed` and
`cl_sidespeed` to fill the `-1..1` fields of `player_state_t`.

- **Used by:** `EngineBridge::sample_players`, `AcceptInput`.
- **Signature (Linux):** see [Linux](#linux) (#61).
- **Confidence:** observed. **Risks:** a game update moving fields. The Linux values ([Linux](#linux)) came from
  the same data-map walk, which is the check to repeat after an update.

## A run's two ends (#1713)

A single player challenge mode run ends at the end flags or at the level's exit, whichever comes first.

- **Chambers without flags:** the spawner's table (next section) has 51 of the board's 60 single player chambers. The
  nine others never have a flag, so every run there, a player's too, ends at the exit: sp_a1_intro1, sp_a1_intro2,
  sp_a1_intro7, sp_a1_wakeup, sp_a2_laser_intro, sp_a2_catapult_intro, sp_a2_core, sp_a4_intro and sp_a4_finale1.
- **The exit:** a `trigger_once` the player touches (`transition_trigger` in the elevator chambers) runs
  `TransitionFromMap()` in the shipped `sp_transition_list.nut`, and that fires `OnLevelEnd` at the
  `portal_stats_controller`. Nothing else in the single player scripts fires it: a restart, a map command or the
  menu leaves the level without it.
- **What the game does** (`server.dll`): the input's handler `0x103d7060` calls the level-end routine `0x103d6e90`, in
  challenge mode the writer `0x103d6bc0` (`write_leaderboard`, `challenge_besttime_%s`, `ScoreboardTempUpdate`) with
  the player's seconds taken at that moment. The flags' touch handler (`0x103b0b80` in this build) reaches the same
  routine through `0x103d70e0`. So both ends read the statistic the client's timer reads.
- **What the client does:** `EngineBridge::finish_at_exit` finishes a running timer on that input, before the game
  handles it. Where the flags came first the timer no longer runs, so nothing stops twice. After the exit even a
  reset waits for the next level.
- **A smaller count after the finish on Linux (#1729, #2132):** the count can slip back by a tick at the exit
  (sp_a2_catapult_intro) or at the flags (Buttons). On Buttons the recorded partner heard a second start at
  tick 114 instead of 113 immediately after the finish at 31.70, and the timer lost its splits. The tracker
  ignores a drop of one tick or less while the count is past its first tick.
- **Signature:** none new. The input comes through the `AcceptInput` hook, the statistic from `UpdateSecondsTaken`.
- **How found:** the table read from the shipped `server.dll`, the triggers from the nine maps' entity lists, the
  routines decompiled in REA.
- **Evidence:** `ev_f97a56e9ef3f` (the input's handler), `ev_b5ba3c089380` (the routine and the writer),
  `ev_cab8e019e5ee`, `ev_3933a0574e8a` and `ev_992567c3c106` (the flags reach the same routine).
- **Confidence:** observed. **Status:** verified in game on Windows (`tests/game/cm_exit.cfg`, the player put on
  the exit's trigger): on sp_a1_intro2, sp_a1_intro7, sp_a2_catapult_intro and sp_a4_intro the timer stopped once,
  finished, on `OnLevelEnd`'s tick; a restart and a way out to the menu stopped it unfinished; the flags of
  sp_a1_intro3 finished it as before. The same script passes on Linux.

## The challenge mode end flags' spawner (#841)

- **Module:** `server.dll` / `server.so`.
- **Spawner:** a game system's level init (`0x103b01d0`, a slot of `CChallengeModeEndNodeKeys`'s
  vtable) creates `challenge_mode_end_node` (`CreateEntityByName`, then its origin and angles,
  then `DispatchSpawn`). It does so only if `sv_bonus_challenge`'s integer field (`[cvar + 0x30]`,
  read straight from the variable, not through a getter) is non-zero at that moment, and only for
  a map in a built-in table at `0x10791ae0`. That table has 99 entries of 28 bytes: the map name
  pointer, then the origin and angles as six floats. It holds 51 single-player maps and the 48
  coop challenge mode maps (`mp_coop_doors` at `-10440 -960 64`). `sp_a2_bts1` gets a second
  node.
- **When the cvar is set:** a match session's `ApplyGameSettings` sets it from `game/mode`
  (`coop_challenge` for coop) or `options/play challenge` (single player), before the map
  loads. `ss_map` from the menu comes out with it at 0. A load from inside a level
  (`mp_restart_level`, `ss_map` after `disconnect`) keeps the last value.
- **Seen in game** (probes on `mp_coop_doors`; `ent_dump` needs `sv_cheats 1` in multiplayer):
  - with `sv_bonus_challenge 1; ss_map mp_coop_doors` from the menu, the cvar read 0 at level
    start and `ent_dump challenge_mode_end_node` said `no such entity`;
  - with `sv_bonus_challenge 1; mp_restart_level`, the node was there (skin 3, no flag touched);
  - a Solo Co-op start without challenge mode right after one with it still had the node.
- **`IServerGameDLL::LevelInit`, ServerGameDLL005 slot 2:** `0x101722e0` on Windows; `0x807cd0` on
  Linux (`_ZTV14CServerGameDLL` + 8, slot 2). It parses the map's entities (`CMapLoadEntityFilter`
  on Windows, the `logic_autosave` Save/Kill pair when loading a save on both) and runs the game
  systems' level init. On both, slot 4 of the same table is `GameFrame` (Windows `0x1016fa50`,
  Linux `0x8050f0`), the slot the client already hooks. The function takes
  `( map, entities, old level, landmark, load game, background )`.
- **What the client does:** for a coop map it starts itself (`ss_map` for Solo Co-op,
  `changelevel` with a partner), `EngineBridge::LevelInit` sets the cvar's integer and float to
  the start's challenge mode choice before calling the original, on every level init of that map,
  until another map starts. It leaves the text, so the console set at level start
  (`RunPart::level_started`) still sees a change, puts the text in step and replicates it.
  `tests/game/coop_cm_flags.cfg` checks it on `mp_coop_doors`:
  - on the first load the node is there, and moving the player onto it fires `cm_flags`;
  - the same after a restart;
  - with challenge mode off, there is no node.
- **Evidence:** IDA on the installed `server.dll` (decompiled `0x101722e0`, `0x1016fa50`) and on
  `server.so` (disassembled `0x807cd0`, vtable read at `0xd8c868`); the spawner and the table from
  the p2decompiled server output (`CChallengeModeEndNodeKeys_vfunc_5`), with the table read from
  the shipped `server.dll`.
- **Confidence:** observed. **Status:** verified in game on Windows; the Linux slot is static
  only.

## Starting a challenge mode run (#85)

`sv_bonus_challenge` doesn't survive a level load: the server recomputes it from the **match
session's settings** whenever game settings are applied. A plain `map` has no session saying
challenge mode, so the cvar comes out 0 (seen in #80: set to 1, then `map`, reads 0). The
stock Challenge Mode dialog never touches the cvar. It creates an offline match session whose
settings say `options/play challenge`, and the session starts the map. The whole chain:

1. `CChallengeModeDialog` (`client.dll`, `0x103174e0`) opens the `FadeOutStartGame` screen
   with `map <chamber>` and `reason challenge`.
2. After the fade, that screen (`0x10322d80`) calls
   `CUIGameData::Get( )->InitiateSinglePlayerPlay( map, save, "challenge" )`.
3. `InitiateSinglePlayerPlay` (`0x103098f0`) builds the settings
   `system { network offline access public } game { mode sp map <chamber> } options { play challenge }`
   and calls `g_pMatchFramework->CreateSession( settings )`, then
   `GetMatchSession( )->Command( KeyValues( "Start" ) )`.
4. `matchmaking.dll`: the offline session's `Start` calls the title's `StartServerMap`, which
   sets `map/mapcommand map` and calls the server's `ApplyGameSettings`.
5. `server.dll`: `ApplyGameSettings` sets `sv_bonus_challenge 1` (sp + challenge) and runs
   `map <chamber> reserved`. Later loads of the level (a restart too) keep challenge mode on
   while the session lives (seen in the game; how the engine re-applies it wasn't traced).

The client calls step 2's function itself (`EngineBridge::start_challenge_mode`), so steps 3
to 5 run exactly as they do from the menu. It skips the dialog's fade-out screen and, inside
that screen, a check through an interface the screen holds (`[0x10e5c588]`, slots `0xd4` and
`0xe8`, whose argument only depends on the puzzle maker preview play types) that wasn't
identified. Neither touches the session or the server. While a map runs, the client leaves it
first and calls the function at the menu, since leaving a map ends the session
(docs/re/frontend.md, "Starting a chamber from inside one", #343).

### `CUIGameData::Get`, `CUIGameData::InitiateSinglePlayerPlay`

- **Declared in:** `src/source_sdk/client/ui_game_data.h`.
- **Module:** `client.dll` (BaseModUI is built into it).
- **Function:** the call site in `FadeOutStartGame`'s start handler (`0x10322d80`, RVA
  `0x322d80`) at `0x10322fd8`:
  `push edi; push eax; lea ecx, [esi+0x834]; call <string getter>; push eax;
  call CUIGameData::Get; mov ecx, eax; call CUIGameData::InitiateSinglePlayerPlay`.
  - `CUIGameData::Get` (`0x1030df30`): returns the static singleton at `[0x10a172b0]`,
    creating it (0x150 bytes) on first use. 176 direct callers.
  - `CUIGameData::InitiateSinglePlayerPlay` (`0x103098f0`, thiscall, `ret 0xc`): arguments
    map, save (may be null) and play type. Play type `commentary` or `challenge` is copied to
    `options/play`; `game/mode` is set to `sp`, `game/map` to the map and, when given,
    `game/save` to the save. It reports a `gamestat_action`, then calls the match framework at
    `[0x10e5c5c0]`: slot 15 (`+0x3c`, `CreateSession`), slot 12 (`+0x30`, `GetMatchSession`)
    and the session's slot 3 (`+0xc`, `Command`) with a new `KeyValues( "Start" )`, and
    deletes both KeyValues. Its only direct caller is the fade-out screen above.
- **Used by:** `src/engine/bridge/engine_bridge.cpp: EngineBridge::start_challenge_mode` (#85;
  found by `find_single_player_start`, `bridge_install.cpp`), which calls
  `InitiateSinglePlayerPlay( map, nullptr, "challenge" )` on the singleton. The main menu's Continue (`Client`) and `p2sr_challenge_mode <map>` use it.
- **Signature (Windows):** `E8 ? ? ? ? 50 E8 ? ? ? ? 8B C8 E8 ? ? ? ? 5B 5F 5E`.
  The two marked `E8` calls, at 6 and 13, lead to them. The bridge requires both targets inside
  `client.dll`.
- **Signature (Linux):** `E8 ? ? ? ? 83 EC 0C 31 FF 89 44 24 18 55 E8 ? ? ? ? 83 C4 10 85 C0 75 ? 83 EC 0C 53 E8 ? ? ? ? 83 C4 10 56 57 50 FF 74 24 18 E8 ? ? ? ?`,
  with the calls at 0 and 46 (#107); see [Linux](#linux).
- **Matches:** 1 in `client.dll` (byte scan of the copy). The tail from the `push eax` on
  matches twice, so the call before it is needed.
- **How found:** the string `challenge` (`0x107ba4e8`) has five code references; the one in
  `0x103098f0` sits next to `options/play`, `game/mode`, `sp`, `game/map`, `Start` and the
  offline session template. Its only caller is `0x10322d80`, whose screen reads `map`,
  `loadfilename` and `reason` from its `FadeOutStartGame` KeyValues (`0x10322c50`). Another
  `challenge` reference, `0x103175d5`, builds `FadeOutStartGame { map, reason challenge }` in
  a function among the `CChallengeModeDialog` string's users (`0x10317350`, `0x103187b0`);
  when a level is already loaded it runs `open_challenge_leaderboard 0 <map>` instead.
- **Evidence:** REA timed out on `client.dll` again (`search_strings`, 330 s), so these facts
  come from a capstone disassembly of the copy:
  `research/rea/cm_start_client_dll_script.txt` (made by `research/rea/cm_start_xref.py`).
  The match framework slots it calls are REA-backed in `matchmaking.dll` (below).
- **Confidence:** observed (script disassembly, then the run in the game). That `0x103174e0`
  belongs to `CChallengeModeDialog` is inferred from where it sits.
- **Status:** verified in game. `tests/game/cm_timer.cfg` started `sp_a1_intro3` through it:
  `challenge_mode 1` right after `level_start`, `cm_timer_start tick=96` (level start at 98;
  the tick the game's own count began), and the game's challenge mode cheat guard answered
  ("Can't use cheat cvar r_flashlightbrightness in challenge mode"). After `restart_level`,
  `challenge_mode 1` held again and `cm_timer_start tick=96` fired again. No problem listed.
- **Risks:** a client update moving the call site: the start is listed as unavailable and
  Continue falls back. Starting while a level runs replaces the session; the stock dialog
  only does this from the menu, and so does Continue.

### `IServerGameDLL::ApplyGameSettings` (`ServerGameDLL005` slot 38)

- **Module:** `server.dll`.
- **Function:** `0x10170170`, RVA `0x170170`, `ret 4`, one argument: the settings
  `KeyValues*`. Entry `0x105eba9c` of the vtable that starts at `0x105eba04` (RTTI locator
  pointer at `0x105eba00`), so slot 38. It:
  - for settings named `::ExecGameTypeCfg` (an engine call), adjusts `members/numSlots` and
    does not start a map;
  - always recomputes `sv_bonus_challenge`: when `game/mode` (or a fallback cvar when it is
    empty) is `sp`, it is 1 exactly when `options/play` is `challenge`; otherwise it is 1
    exactly when `game/mode` is `coop_challenge`;
  - then, when `game/map` is set and it isn't that engine call, runs
    `<map/mapcommand> <game/map> reserved` through `IVEngineServer::ServerCommand` (`+0x94`),
    or `load <game/save>` when a save is given.
- **Used by:** nothing directly; the client reaches it through the session.
- **Signature (Windows / Linux):** n/a, the client doesn't call it.
- **How found:** the string `sv_bonus_challenge` (`0x105ebdb4`) has two references; one is in
  this function next to `options/play` and `challenge`.
- **Evidence:** `ev_a8f25232e7a8d35596c482951064dccb8a425e839a884447e6f7eed73c6e92c1` (strings),
  `ev_a2047b8d295478581994ae1b3faf9dd355df82ceda394cf4757c6f697c7fb899` (xrefs),
  `ev_888a1198eab374db584069a5c861a76e6df0e7e0e41c02f153be5f4c3058411e` (pseudocode),
  `ev_f0856438418677689b4a345ae285ce28c2d862566c7b1383207a48352db3a5d4` (assembly),
  `ev_cad8d112efe46e15b3b3985d78d0abead76b2b3650c0b8c08b25a9b2e1d5dcbb` and
  `ev_b18f7eca497b7e1b41c39d3f9273d96c53f82842a34e6f2931e180ae72f97c52` (vtable),
  `ev_1ca6af7cb6ec9fbb34ce4fcf7516708b5fc165aa92d027cbec39d06797c9b25d` (the key strings).
- **Confidence:** observed.

### `IMatchFramework` (`MATCHFRAMEWORK_001`) and the offline session

- **Module:** `matchmaking.dll`, interface string `MATCHFRAMEWORK_001` (`0x10041760`).
- **Vtable:** `0x10043ac4` (RTTI locator pointer at `0x10043ac0`). `IAppSystem` takes slots
  0 to 7 (`QueryInterface`, slot 2, is `0x10007bd0` and compares the name with
  `MATCHFRAMEWORK_001`). Then 8 `RunFrame` (`0x10010a70`), 11 `GetMatchTitle`,
  12 `GetMatchSession` (`0x10019430`, returns `this+8`), 15 `CreateSession` (`0x100106e0`),
  16 `MatchSession` (`0x10010770`). These are the slots `InitiateSinglePlayerPlay` calls (15, 12).
- **`CreateSession`** reads `system/network`; for `offline` it builds a
  `CMatchSessionOfflineCustom` (`0x10016530`), otherwise an online session, closes the old
  session and stores the new one at `this+8`.
- **`CMatchSessionOfflineCustom`** (vtable `0x100457c8`): the constructor copies the settings
  and fills `system { network offline access public }`, `options { server listen }` and the
  local player under `members`; it doesn't start a map. `Command` is slot 3 (`0x10016760`):
  on `Start` it sets state 2, updates the settings, broadcasts `OnProfilesWriteOpportunity`
  and calls `GetMatchTitle( )->StartServerMap( settings )` (title slot 11). On failure it
  prints "Failed to start server map!" and broadcasts `OnMatchSessionUpdate state error nomap`.
- **`StartServerMap`** (`0x100012d0`, reached only through the title's vtable): needs
  `game/map` to name a valid map, copies the settings, sets `map/mapcommand map`
  (`map_commentary` for `options/play commentary`), keeps `options/play challenge` and calls
  the extensions' `IServerGameDLL::ApplyGameSettings` (`+0x98`, slot 38).
- **Used by:** nothing directly (`InitiateSinglePlayerPlay` calls these).
- **Evidence:** `ev_b6d23c5dff631764442c0be6d37f8165059fbdec2c028af90878ef006d846f7e` (strings),
  `ev_a644be42cd14055f6c0d3a40ddbd43305a5a747b7e9e5e0ca85abb07eaa0014d` (`StartServerMap`,
  the challenge check, the offline settings),
  `ev_3061b6a0c1a4fae5de878503504bf552c7f222a817e140bcb2372bfcfb753832` (both `Command` handlers),
  `ev_00025822313cc3e41b5b8a747d2122097d7aed34da98f7a371bbc0778505d40e`,
  `ev_b25a865f4c50b675b5c69203376ed80aef1e2a38b0f56fd8638347ff441f1492` and
  `ev_81e86b74afbbfd18ca3ce38187d19bb4ebf463ea6576a43a80e940db3acbb54d` (framework vtable),
  `ev_9e513bed58d89f22a338c70bb692efe381671a9c74a82b329b8030ce558a187c` (framework slots),
  `ev_5031716c2589aa084f4eafce38870e52137d10abd607b82cbd4f37f6957e1352` (session constructor),
  `ev_81c8b73ab2285d65bc3f741f49c0a74d283c7c4acb511a865868e1025ba98a15` (session vtable).
  Bundle: `research/rea/cm_start.evidence.json`.
- **Confidence:** observed.

## What the client sees as a coop guest (#27, #103)

On a guest the local server doesn't run, so:

- `cm_timer_start`, `cm_timer_stop`, `portal_placed` (the local player's) and `cm_flags` come
  from the client's own entities and the `ScoreboardTempUpdate` message instead
  (`src/engine/bridge/coop_guest.cpp`; every fact in [coop.md](coop.md#the-clients-coop-code-103));
  each is unavailable when its source wasn't found, with the reason in `p2sr_status`;
- `player_spawn` and `entity_input` are reported unavailable (`Events::available`), and
  `p2sr_status` says so;
- `game_state_t` players are marked unknown;
- tick and interval come from the client's globals (`gpGlobals`, [fixes.md](fixes.md)).

The role is `host` once the local server ran a frame since the client connected, so a host
stays the host through a level change while its server is between levels.

## Linux

Task #61. Binaries from a native Linux Steam install of Portal 2 (inside WSL), copied out and
opened with IDA (idalib). REA on this Windows host can't open 32-bit ELF files (see
[loader.md](loader.md)).

| File | SHA-256 |
|---|---|
| `bin/linux32/engine.so` | `3bdd4bf75ed7e03e7795dc0ad12128ad7549852b5f15053e9d54a164df74a199` |
| `portal2/bin/linux32/client.so` | `9dd3792c3a12eeb9bfa6b6befe6340da20820287c9ac06189755515555fa8143` |
| `portal2/bin/linux32/server.so` | `cf5326a75931256500afc870af767c5a4bf2fc9e41ced337171e1e13cd96b6f0` |

The modules are mostly stripped (a few hundred dynamic symbols, none for these functions),
so everything was found the way the Windows notes describe: from strings, interface
registrations and data maps. Three things differ from Windows and change code, not only
values:

- **Calling convention.** A `thiscall` method is cdecl with `this` as the first stack
  argument (GCC), which a `Hook` takes care of.
- **`AcceptInput`'s `variant_t` comes by hidden pointer.** The game's `variant_t` isn't
  trivially copyable, so GCC passes its address: the function reads `[arg_10]`, `[arg_10+4]` …
  `[arg_10+0x10]` field by field. `sdk::variant_t` has a copy constructor of its own for that
  reason: the compiler then passes it as the game's does, and one hook fits both systems.
- **Entity virtual slots shift by one.** GCC puts a complete-object and a deleting destructor
  where MSVC has one. So `IServerUnknown::GetBaseEntity` is slot 6 (`+0x18`, Windows 5), and
  entity methods such as `IsPlayer` sit 4 bytes later (`+0x158` against `+0x154`). The
  interfaces without a virtual destructor keep the Windows slots (all checked below).

### Module names, `ConColorMsg`, the client's path and the device

- **Declared in:** `src/source_sdk/game_modules.h` (the names) and `src/source_sdk/tier0/dbg.h`.
- `engine.so`, `inputsystem.so`, `materialsystem.so`, `vguimatsurface.so`, `vgui2.so`,
  `shaderapivk.so`, `libdxvk_d3d9.so`, `libvstdlib.so`, `libtier0.so` in `bin/linux32/`;
  `client.so` and `server.so` in `portal2/bin/linux32/`. The Vulkan loader is the system's
  `libvulkan.so.1`.
- `ConColorMsg`: `libtier0.so` exports `_Z11ConColorMsgRK5ColorPKcz` (`nm -D`).
- The client's path (`src/engine/game_profile.cpp`): `portal2/bin/linux32/client.so`. The game loads it as
  `.../portal2/bin//linux32/client.so` (seen in the game through the module list), so
  `game::detect` makes every run of `/` one before it compares the end of the path.
- The device: [renderer.md](renderer.md), "`d3d_device` on Linux" (#46).
- **Status:** module names and the export checked against the install (`ls`, `nm -D`).

### `VClient016` slots (`client.so`)

- Registered at `0x6db841` (factory `0x937240` returns the object `0x1905b20`). Its
  constructor `0x93b8f0` stores the vtable `0x1219830`.
- Slot 35 (`0x93c4d0`) switches on the frame stage, 0 to 6: `FrameStageNotify`. Slot 50
  (`0x938050`) forwards to another object's `+0x94` or returns 1: `CanRecordDemo`. Slot 51 is
  an empty `ret` (`OnDemoRecordStart`, empty in this build). 4, 6 and 7 are at the same indices;
  no destructor shift, as on Windows.
- **Status:** static.

### `VEngineClient015` slots (`engine.so`)

- Registered at `0x2577d4`; the vtable is `0x74e464`.
- `ClientCmd_Unrestricted` is slot 108 here too. `client.so`'s `0xb50560` sends
  `"joyadvancedupdate silent\n"` through `jmp [edx+0x1b0]`, as `client.dll` does.
  `IsRecordingDemo` (slot 79, `0x38a4b0`) reads the demo recorder global, `IsPlayingDemo`
  (78) is the slot before it, and `ClientCmd` (7) appends the command and a newline to the
  command buffer. The order of the other slots the bridge calls is the same as Windows (no
  virtual destructor in this interface).
- **Status:** static for 7, 78, 79 and 108; the rest by order.

### The demo recorder and its slots (Linux)

- `DemoRecord`, `0x397520` (by "Already recording."), shows the slots: `IsRecording`
  `[vt+0x10]` (4), `StartRecording` `[vt+0x8]` (2), and the client's `CanRecordDemo` and
  `OnDemoRecordStart` at `+0xc8` / `+0xcc`, all as on Windows. The recorder global is
  `0xa8b5ec`.
- `CClientState::Disconnect`, `0x528800`: the base `Disconnect`, the `[this+0x14]` test, the
  static guard, then the demo player, then the recorder's `StopRecording` (`[vt+0x1c]`, 7),
  the same structure as the Windows function.
- **Signature (Linux):** `A1 ? ? ? ? 8B 10 89 04 24 FF 52 44 A1 ? ? ? ?`.
  1 match, at the demo player's load (`0x52884f`); the recorder pointer's address is at 14.
- **The load is `mov eax, [imm32]` (`A1`), not `mov ecx, [imm32]`.** No `8B 0D` load of
  the recorder exists anywhere in `engine.so` (byte search). `GetRecordingTick` (1) is inferred from the same order.

### `ServerGameDLL005` slot 4, `PlayerInfoManager002` slot 1, `GetBaseEntity` (`server.so`)

- `ServerGameDLL005`: object `0x1297f98`, vtable `0xd8c868`. Slot 4 (`0x8050f0`) is the only
  user of the `"CServerGameDLL::GameFrame"` profiling scope string: `GameFrame`.
- `PlayerInfoManager002`: object `0x11dc4b8`, vtable `0xdd1900`. Slot 1 (`0x941280`) returns
  the server's `gpGlobals`. Slot 0 (`GetPlayerInfo`, `0x941380`) reads the edict's
  `IServerUnknown` at `+0xc` (the edict layout the bridge uses) and calls its `[vt+0x18]`, slot
  6, to get the entity.

### `CBaseEntity::AcceptInput` (Linux)

- `CBaseEntity::AcceptInput`, `0x7512a0`, the only user of both `"(%0.2f) input %s:
  %s.%s(%s)\n"` and `"unhandled input: (%s) -> (%s,%s)\n"`.
- **Signature (Linux):** `55 57 56 53 81 EC 4C 01 00 00 A1 ? ? ? ? 8B BC`.
  The hook moves 10 bytes: four pushes and `sub esp, 0x14c`, whole instructions with no
  relative operands. 1 match.
- Arguments: `this`, input, activator, caller, `variant_t*`, output ID (see above).

### `CProp_Portal::PlaceAfterShot` (Linux)

- `IncrementPortalsPlaced` is `0x99f810`, the one function that writes `player+0x165c`. Its
  only caller is `0x590880`, the placement step, which re-arms the
  `"CPortal_Base2D::TestRestingSurfaceThink"` think.
- **Signature (Linux):** `55 57 56 53 83 EC 34 8B 5C 24 48 8D 6C`.
  The hook moves 7 bytes. 1 match.
- `m_bIsPortal2` (`0x51c`) is the byte pushed to `IncrementPortalsPlaced`, and
  `m_vDelayedPosition` (`0x548`) the vector passed to the virtual at `+0x3b8` right after
  (Windows `+0x3b4`, the destructor shift).

### `CChallengeModeEndNode::Touch` (Linux)

- `0x9c8070`, which plays `"ScriptedSequence.SadHorn"` three times. It calls the other
  entity's `[vt+0x158]` (`IsPlayer`, Windows `+0x154`) and then tests the byte
  `[this+0x4ca]`.
- **Signature (Linux):** `56 53 83 EC 50 8B 74 24 60 8B 5C 24 5C 8B 06 56 FF 90 58 01 00 00 83 C4 10 84 C0 0F 84 ? ? ? ? 80 BB ? ? ? ?`.
  Marked at 35. 1 match.

### `CBasePlayer::UpdateSecondsTaken` (Linux)

- The stats HUD string `"Portals Placed: %d\nSteps Taken: %d\nTime: %d:%d"` (`0x9a7550`)
  reads `player+0x165c`, `+0x1660` and `+0x1664`: portals, steps, seconds.
- `UpdateSecondsTaken`, `0x99fe10`, is the one function that stores `+0x1664`.
- **Signature (Linux):** `0F 10 50 0C F3 0F 10 8B ? ? ? ?`.
  Marked at 8. 1 match.

### Entity and player offsets (Linux)

The fields in `server.so`'s data maps are in [entity_fields.md](entity_fields.md).

`m_LastCmd`: `CPlayerInfo` (vtable `0xdd1708`, stored at `player+0x1008`) answers
`GetLastUserCommand` in `0x921660` (reached through the thunk `0x921790`). It copies
`command_number` from `+0xe28`, `viewangles` from `+0xe30`, `forwardmove` from `+0xe3c` and
`buttons` from `+0xe48`, so `m_LastCmd` starts at `0xe24`. The `CUserCmd` layout is the same.

- **Confidence:** observed (static). **Status:** in the game, see the PR.

### `CUIGameData` on Linux (#107)

- **Module:** `client.so` (`portal2/bin/linux32`), opened with IDA (idalib).
- **How found:**
  - `options/play` has five references. One is `sub_C4DBA0`, which builds the offline session
    settings from the ` system {  network offline  access public  } ...` template. It sets
    `options/play` to `challenge` or `commentary`, `game/mode` to `sp`, `game/map`, and
    `game/save` when given, then calls the match framework's `CreateSession` and sends `Start`
    to the session. That is `CUIGameData::InitiateSinglePlayerPlay( this, map, save, play )`,
    the same body as on Windows.
  - Its only caller is `sub_C88E80`, `CFadeOutStartGame`'s start handler (the class's RTTI
    name is `N9BaseModUI17CFadeOutStartGameE`). The call site is at `0xc89120`.
- **The call site:**
  - `call sub_C4E9F0` is `CUIGameData::Get`: the static singleton at `0x1986438`, created
    (356 bytes) on first use. `RestartLevelOkCallback` (docs/re/restart.md) uses it too.
  - The result goes on the stack, two calls build the map and save strings, and
    `call sub_C4DBA0` follows at `+0x2e` (46).
- **Signature (Linux):** as above. Both marks are `E8` calls; both targets are inside `client.so`.
- **Matches:** 1 in `client.so` (IDA byte search).
- **Status:** in the game on Linux, see #107's PR.

### `IVEngineClient::GetPlayerInfo` (8) and `player_info_t` (#91)

- **Module:** `engine.dll`, `CEngineClient` (vtable `0x103553f4`).
- **Function:** slot 8 (`0x1007bfc0`) is `GetPlayerInfo( player, info )`.
  - It turns the player number into an index and checks it against the client's player
    count (`+0x110`).
  - It copies the user info string table's entry for that player into `info`: `0x90` bytes,
    `memcpy` from the table's slot `+0x2c`. Out of range it clears `0x90` bytes and returns 0.
  - Slot 9, `GetPlayerForUserID`, compares the int at `+0x28` of the same entry, so `userID`
    sits at 40.
- **Layout:** `0x90` bytes with `userID` at 40 fits `xuid` (8 bytes), `name[32]`, `userID`,
  `guid[33]`, then `friendsID` at 80 (after padding to 4), `friendsName[32]`, two bools,
  `customFiles[4]` and `filesDownloaded`, padded to 8. The client reads only `friendsID` at
  80, the Steam account id. The Steam ID is
  `76561197960265728 + friendsID` (an individual account in the public universe).
- **Signature (Windows / Linux):** n/a, slot 8 of `VEngineClient015`, the same on both OSes
  (`IVEngineClient` has no virtual destructor). The field offsets are all 4-aligned, so GCC's
  4-byte alignment of 64-bit fields doesn't move them.
- **Used by:** `EngineBridge::local_steam_id( )` and the `steam id` line of `p2sr_status`.
- **Evidence:** the p2decompiled records of slots 8 and 9 (`CEngineClient_vfunc_8` and `_9`,
  "unique direct vtable slot").
- **Status:** verified in the game on Windows (`tests/game/steam_id.cfg`) and on Linux (native
  Portal 2 in WSL, the same commands over `-netconport`). Both times the client's ID and the
  account in the engine's `status` matched.

### `playdemo` with a path outside the game folder (#91)

- **Module:** `engine.dll`, `CL_PlayDemo_f` (`0x1007e310`, public `cl_demo.cpp` layout).
- **What it does:** with exactly one argument it copies the name, adds `.dem` when the name
  has no extension, and calls the demo player's `StartPlayback( name, false )` (vtable
  `+0x14`). Unlike `record`, it has no `:` or `..` check, so an absolute path plays from
  anywhere. "No extension" means no `.` in the file name: `..._2.83` counts as having the
  extension `.83`, gets no `.dem`, and `CDemoFile::Open` fails (#282).
- **Used by:** `EngineBridge::play_demo( path )`. It checks the path (`.dem`, no quote,
  semicolon or line break that would end or split the console line), refuses while a demo
  records outside of a map (#2148: from a map, the wrapped `playdemo` leaves it first, which ends
  the recording), and queues `playdemo "<path>"` with the `.dem` kept, so a name with another dot
  plays too. New demo names have no other dot (`demos::file_name`).
- **Status:** verified in the game on Windows: a hidden test copy ran
  `playdemo "<absolute path outside the game folder>"`, which printed
  `Playing demo from <that path>.dem` and loaded the demo's map. With the `.dem` kept
  (#282), `tests/game/demo_menu.cfg` played a demo named `..._7.86.dem` from the Demos screen
  on Windows (`Playing demo from ..._7.86.dem.`, and `IsPlayingDemo` true after it).

### `CBaseEntity::Teleport` (#91)

- **Declared in:** `src/source_sdk/server/entities.h`.
- **Module:** `server.dll` / `server.so`, `CBaseEntity::Teleport( origin, angles, velocity,
  slow_high_accuracy )`.
- **How found:** from the server's `ent_teleport` handler, found by its usage string
  `Format: ent_teleport <entity name>`.
  - Windows `CC_Ent_Teleport` (`0x100df780`, public `baseentity.cpp` layout) calls the
    entity's `+0x1c4`, slot 113, with `( origin, nullptr, nullptr, 1 )`.
  - Linux `sub_752240` calls `+456`, slot 114, with the same arguments; `this` is on the stack.
    It is one later for GCC's destructor pair, as `IServerUnknown::GetBaseEntity` is.
- **Signature (Windows / Linux):** n/a, vtable slots 113 / 114 of the entity
  `player_entity( )` returns.
- **Used by:** `EngineBridge::teleport( player, position, angles, velocity )`. It runs only
  while the server is in this process and not on a coop guest, and passes `true` like
  `ent_teleport`. The debug command `p2sr_debug_teleport <x> <y> <z>` needs `sv_cheats 1`, as
  `setpos` does. `EngineBridge::move_entity( index, ... )` (#914) calls the same slot on any
  server entity, by its edict, with `server_entity( index, ... )` reading its class name, origin,
  angles, velocity and target name from its fields ([entity_fields.md](entity_fields.md), #1032:
  the partner finds Bridge Testing's `ball_fake` by name to put it on the run's flight): the
  recorded partner moves what it drops. No new signature or offset. The slot
  is `CBaseEntity`'s, so a physics prop (`prop_weighted_cube`) answers through it too, as
  `ent_teleport` on a cube does.
- **Status:** verified in the game on Windows (`tests/game/teleport.cfg`):
  - without `sv_cheats` the command refused;
  - with it, the player moved, and `getpos` printed `setpos 100 200 ...` (z is the eye height
    after a few frames of falling).
  - on a physics prop (#914, `tests/game/recorded_partner_drops.cfg`): the partner's dropped
    cube on Lasers followed the run's recorded path each tick and came to rest where the run's
    did, within 0.1 units.
- **Linux (#2013):** `tests/game/teleport.ps1` turned cheats off after entering Practice, which
  enables them. The first move was refused. With cheats on, the server reported a move to
  100 200 300 and `getpos` confirmed x and y within 0.01 units.
  In `tests/game/recorded_partner_drops.cfg` the first cube on Lasers followed the recorded
  path from tick 639 to 686 and rested within 0.1 units at tick 705. The partner then waited
  for the other player's portals, so this run checked only the first drop.

### `IVEngineClient::WorldToScreenMatrix` (37) (#91)

- **Module:** `engine.dll`, `CEngineClient` (vtable `0x103553f4`).
- **Function:** slot 37 (`0x1007a3f0`) tail-calls the renderer's `+0x34`; slot 38 calls its
  `+0x30`. In the Alien Swarm SDK order, with Portal 2's extra slot after
  `IsDrawingLoadingImage` (27), that makes:
  - 36 `GetGameDirectory`, the function with path buffers;
  - 37 `WorldToScreenMatrix`;
  - 38 `WorldToViewMatrix`.
  It returns the main view's VMatrix: 16 floats in rows, applied to `(x, y, z, 1)`.
- **Signature (Windows / Linux):** n/a, slot 37 of `VEngineClient015` on both
  OSes (`IVEngineClient` has no virtual destructor).
- **Used by:** `EngineBridge::view( )`, with `world_to_screen` / `screen_ray` in
  `engine/world/world_view.h`, and the debug command `p2sr_debug_project`.
- **Evidence:** the p2decompiled records of slots 36 to 38. In the game
  (`tests/game/world_view.cfg`, Windows, hidden copy at 1280x720), a point 200 units along the
  player's view projected to exactly `640 360`, and the centre's ray started 7 units ahead of the
  eye (the near plane) and pointed along the view.
- **Linux (#2013).** In a hidden 640×360 game, the same point projected to `320 180`.
  The centre ray started at `-160 -505 1024`, seven units from the eye at `-160 -512 1024`,
  and pointed along +Y.
- **Status:** verified in game on Windows and Linux.

## Key bindings and the video mode (#154)

The game options pages (`features/game_options/`, #142) read the binds and the display mode
when a page opens: `EngineBridge::key_binding( code )` and `EngineBridge::video_mode( width,
height, windowed, borderless )`. Both are public interfaces, no signature. Evidence bundle:
`research/rea/engine_options.evidence.json` (REA, Ghidra 12.1.2, on the `engine.dll` and
`materialsystem.dll` copies listed above).

### `IVEngineClient::Key_BindingForKey` (22) and `button_code_count` (`VEngineClient015`)

- **Module:** `engine.dll`, `CEngineClient` (vtable `0x103553f4`).
- **Function:** slot 22 (`0x1007a070`) passes its one argument to `0x101a7d30` and returns
  what that returns. `0x101a7d30` is the whole key binding lookup: a code below `0x2a3` (675,
  the engine's `ButtonCode_t` count) returns the binding pointer of the `{ binding, flags }`
  pair at `0x1068ecf8 + code * 8`, anything else null. That is `Key_BindingForKey(
  ButtonCode_t )` of the public SDK's `cdll_int.h`, at the same index as in the Source SDK 2013
  order (20 `GetMaxClients`, 21 `Key_LookupBinding`, 22 `Key_BindingForKey`, then the key trap
  pair before 25 `IsInGame`). Slot 21 (`0x1007a050`) is its counterpart: it calls
  `0x101a89a0( binding, -1, 0, -1 )`, which finds the key bound to a command and returns its
  name through the input system, so 21 is `Key_LookupBinding( const char* )`.
- **Used by:** `EngineBridge::key_binding( )` (null for a negative code or one at or past
  `button_code_count`, and before the engine is there) and the debug command
  `p2sr_debug_binds`.
- **Signature (Windows / Linux):** n/a, slot 22 of `VEngineClient015`. `IVEngineClient` has no
  virtual destructor, so Linux keeps the Windows index (see [Linux](#vengineclient015-slots-engineso)).
- **How found:** the vtable from the `VEngineClient015` note above, read with `read_bytes`;
  slots 21 and 22 disassembled, then their callees decompiled.
- **Evidence:** `ev_a2bd325f7eae` (vtable), `ev_6a0b9c80bf73` (slot 21), `ev_b62153e958a1`
  (slot 22), `ev_8b0a5872d644` (the lookup with its bound), `ev_37767622e828` (slot 21's
  callee).
- **Linux (#163):** confirmed in `engine.so` (`3bdd4bf75ed7e03e`, first 16; IDA 9, idalib). The
  `VEngineClient015` registration (`0x2577b0`) stores the vtable `0x74e464`; slot 22
  (`0x38afe0`) passes its argument to `0x49c990`, which returns the pointer of the 8-byte pair
  at `0xbb7e60 + code * 8` for a code up to `0x2a2` and null above: the same lookup, bound and
  table stride as on Windows.
- **Confidence:** observed (Windows and Linux). **Status:** verified on Windows and on Linux,
  statically and in the game (below).
- **Risks:** an engine update that inserts a slot before 22 would make the getter call
  another method. It takes one int and the neighbours (21, 23, 24) take a string or nothing,
  so the in-game check (a bind made in the console shows at once) catches it.

### `IMaterialSystem::GetCurrentConfigForVideoCard` (21, `VMaterialSystem080`) and the config layout

- **Module:** `materialsystem.dll`, `CMaterialSystem`; its constructor `0x10018310` stores the
  primary vtable `0x1009c804` (`c7 06 04 c8 09 10`).
- **Function:** slot 21 (`0x1000bb10`) is `mov eax, 0x10101780; ret`: it returns the material
  system's one `MaterialSystem_Config_t`, which makes it `GetCurrentConfigForVideoCard( )`.
  Two other slots write that same object:
  - slot 20 (`0x100113a0`, `OverrideConfig`) copies a whole config into it (`mov ecx, 0x19;
    mov edi, 0x10101780; rep movsd`: 100 bytes);
  - slot 30 (`0x1000f160`, `SetMode( window, config )`) copies the size and the format and
    refresh rate (`+0x0` to `+0xf`) and sets the windowed bit from the config's flags.
- **The layout read:** width `+0x0` and height `+0x4` (the `MaterialVideoMode_t` at the
  start), flags `+0x34`. The flag bits come from the engine: `mat_setvideomode`'s handler
  (`0x100f6a50`, registered at `0x1033142e`) parses `<width> <height> <windowed> [noborder]`
  (the fourth defaults to the current window's own no-border state, `CVideoMode` slot 17,
  `mov al, [ecx+0x2035]`) and calls `CVideoMode` slot 6 (`0x101faac0`, vtable `0x1039524c`,
  found from the `.?AVCVideoMode_MaterialSystem@@` RTTI). Slot 6 copies the engine's config
  pointer (`0x10616ee4`, 0x19 dwords), stores width and height at `+0x0` and `+0x4`, and in
  the flags at `+0x34` sets or clears **bit 0** for windowed and **bit 17** (`0x20000`) for no
  border, then hands the config to the material system. `sdk::MaterialSystem_Config_t`
  (`source_sdk/materialsystem/material_system.h`) holds these offsets and bits; `video_mode_from_config( )`
  (`bridge_logic.h`) reads them, and borderless counts only while windowed.
- **Used by:** `EngineBridge::video_mode( )` and the debug command `p2sr_debug_video_mode`. The
  bridge looks for the config once at install; without the material system interface or its
  config the getter returns false and `p2sr_status` lists "the material system's video config
  wasn't found; the display mode stays unknown".
- **Signature (Windows / Linux):** n/a, slot 21 of `VMaterialSystem080`, and the offsets: the
  same on both OSes (#163).
- **Linux (#163):** `materialsystem.so` (`b3926e4624570bac`, first 16; IDA 9, idalib).
  `CMaterialSystem`'s primary vtable is `0x119808` (its typeinfo, from the type name
  `15CMaterialSystem`, sits at `0x119804` with offset 0 before it). Slot 21 (`0x41bd0`) is
  `mov eax, 0x181f40; ret`, the one config. Slot 20 (`0x4a410`) compares and copies 100 bytes
  into it (`memcmp( new, 0x181f40, 0x64 )`) and checks bit 0 and bit 17 (`0x20000`) of the
  flags at `0x181f74`, which is `+0x34`. Slot 30 (`0x4a210`, `SetMode`) copies `+0x0` to
  `+0xf` and sets or clears bit 0 of `+0x34` from the new config's flags. So the slots, the
  size (`+0x0`, `+0x4`), the flags offset and both bits are the same as on Windows: no GCC
  destructor pair shifts `IMaterialSystem`'s slots.
- **How found:** `search_strings` `mat_setvideomode` in `engine.dll`, its one xref, the
  `ConCommand` registration bytes (`push` of the handler), the handler decompiled; the
  `CVideoMode_MaterialSystem` RTTI type descriptor, its object locator and the vtable after
  it; slots 6 and 17 decompiled. In `materialsystem.dll`: the constructor named in
  [loader.md](loader.md), its vtable store, the vtable read, slots 20, 21 and 30.
- **Evidence:** `engine.dll`: `ev_7006bd1af9f7` (string), `ev_60321d1f6957` (xref),
  `ev_7565f15cbc7e` (registration), `ev_63d933ce603a` (handler), `ev_3bca7a4af2a9` (RTTI
  strings), `ev_4b7bd5c1e9f6` and `ev_44a648496f56` (descriptor and locator xrefs),
  `ev_b360184d06f4` (`CVideoMode` vtable), `ev_714712f4af7d` (slot 6), `ev_ce76e1674b1a`
  (slot 17). `materialsystem.dll`: `ev_3f71a453269a` (constructor), `ev_fdb76098f419`
  (vtable), `ev_485103542755` (slot 21), `ev_c749e78471ce` (slot 20), `ev_33193f4b8ec6`
  (slot 30).
- **Confidence:** observed (Windows and Linux). **Status:** verified on Windows and on Linux,
  statically and in the game (below).
- **Risks:** a different config layout (an update, or Linux) would give a wrong size or mode;
  the size is checked against what the game was started with in the game run, and a size of 0
  makes the getter return false.

### In the game

`tests/game/engine_options.cfg` prints the engine's own `key_listboundkeys` next to
`p2sr_debug_binds`, binds `KP_5` (code 42) in the console, reads it back, unbinds it, and
prints the video mode.

On Linux (#163: native Portal 2 in WSL under Xvfb, `-vulkan`, a 1280 x 720 window, through
`p2sr`) the test passes. `p2sr_debug_video_mode` prints `1280 x 720, windowed`. The first
`p2sr_debug_binds` lists the same 86 commands in the same order as `key_listboundkeys` (the
engine prefixes joystick binds with their code, `[114:0]"JOY1"`). `bind 42 "+jump"` shows after
`bind KP_5 "+jump"` and is gone after `unbind KP_5`.


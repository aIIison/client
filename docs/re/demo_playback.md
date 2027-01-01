# Demo playback

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | |
| Linux | `bin/linux32/engine.so` | `1825b391ab3ac1c9…` | IDA; each note says what was read |
| Linux | `portal2/bin/linux32/client.so` | `4fac338d52f587c0…` | IDA; the button commands |

### Held buttons after a demo

Issue #334: after watching a demo and leaving it, the player sometimes kept strafing
(`+moveleft` stayed on) in the menu map or the next map.

- **Module:** `engine.dll` (demo recorder and player), `client.dll` (the `+`/`-` button
  commands); `engine.so`, `client.so` on Linux.
- **Function:** a demo keeps the console commands its recording ran as `dem_consolecmd`
  messages (the recorder's message names are listed together in its header debug print at
  `0x100c98b0`), key binds' `+moveleft` / `-moveleft` among them, and plays them again as it
  plays back. A demo left between a `+` and its `-` (Stop, Esc, the playback controls,
  `stopdemo`, `disconnect`), or one whose recording ended with the key still held, leaves the
  button down. The `-moveleft` command (`client.dll`, registered at `0x106f2a10`, callback
  `0x10156ef0`) hands its argument to the button release routine `0x10155b60`: with a key
  number it lets go of that key's hold only; with no argument it clears both held keys and
  marks the button released. So `-name` with no argument lets go of a button whatever holds it.
- **Used by:** `src/engine/bridge/engine_bridge.cpp: EngineBridge::release_held_buttons`, with the
  list in `src/engine/bridge/held_buttons.h`. When `IsPlayingDemo` turns false, the bridge runs
  `-name` for each of the player's key buttons (below, "Only key buttons"). That covers every
  way a demo stops, the client's controls and the game's own commands alike.
- **Signature (Windows):** none.
- **Signature (Linux):** none.
- **Matches:** n/a, nothing scanned.
- **How found:** reproduced first: a challenge mode attempt recorded with `+moveleft` run by
  the test, played back and stopped mid-way; the next map's user commands carried
  `buttons=0x200` (`IN_MOVELEFT`). The demo file holds `+moveleft` and `-moveleft` as plain
  text at the ticks they ran. Then the string `-moveleft` in `client.dll` (`0x1077a3c8`) → its
  one reference, the static `ConCommand` registration at `0x106f2a21` → the callback pushed
  there → the release routine it calls. The demo command names: the string `dem_consolecmd`
  in `engine.dll` (`0x1036d67c`) → its one reference in `0x100c98b0`.
- **Evidence:** `search_strings` ev_31ed209535555 (engine), ev_196ed13174c1 (client); `xrefs`
  ev_e5432ec0fd0f, ev_fd958ce271c0; `procedure_pseudo_code` ev_ef8903d35905 (`0x100c98b0`),
  ev_4d8aa93b64af (`0x10156ef0`), ev_6c11b1d78505 (`0x10155b60`); `read_bytes`
  ev_1d6e8cbae191 (the registration).
- **Confidence:** observed (Windows: the release routine statically, the replayed commands
  and the fix in game). That the player runs `dem_consolecmd` through the command buffer is
  inferred from the game test (the button is down after the demo, and not before it), not
  traced statically.
- **Status:** verified in game on Windows (`tests/game/demo_held_keys.cfg`: before the fix
  `buttons=0x200` in the next map, after it `buttons=0x0` for every way out). Linux: the same test
  passes with `buttons=0x0` for every way out; `engine.so` lists the message names at `0x416c60`, and
  `client.so` registers `-moveleft` at `0x6eb700`.
- **Risks:** a physically held key is let go too when a demo stops; pressing it again works.
  The release runs only for the active split-screen slot, as any `-` typed at the console does.
  A button bound in a demo that isn't on the list stays held; the list holds every key button
  the client module has.

### Only key buttons

Issue #529: the game crashed right after a challenge mode demo finished playing in the Demos
screen.

- **Module:** `client.dll` (the `-` commands); `engine.dll` (the engine's own `-` commands).
- **Function:** until #529 the release ran `-name` for all 56 `+`/`-` pairs the game registers.
  Most `-` callbacks in `client.dll` only hand their argument to the key release routine
  `0x10155b60` (above). Some act on the UI instead: `-leaderboard` (callback `0x103b37f0`,
  registered at `0x107048a1`) runs `gameui_allowescape` and `gameui_hide` and then closes all of
  the GameUI's windows (`CBaseModPanel::CloseAllWindows(0)`, `0x102fa910`: everything but
  message boxes and the loading panel); `-score` / `-showscores` (`0x10157b70`) release their key
  and then hide the `scores` panel; `-mouse_menu`, `-mouse_menu_playtest`, `-mouse_menu_taunt`
  (`0x103c4dc0`, `0x103c4de0`, `0x103c4dd0`), `-quick_ping` (`0x10006ca0`), `-showportals`
  (`0x10155c70`), `-posedebug` (`0x10193220`), `-camdistance` and `-cammousemove` don't call the
  release routine at all, and `-demoui2`, `-showbudget*`, `-showvprof`, `-vgui_drawtree`,
  `-mat_texture_list` and `-voicerecord` aren't in `client.dll` (engine and tool panels). So every
  demo's end hid the GameUI and closed its windows, through the command buffer, while the game
  was going back to its menu.
- **Used by:** `src/engine/bridge/held_buttons.h: held_buttons`, the 31 names whose `-` callback is a
  key release: `alt1 alt2 attack attack2 back break coop_ping duck forward grenade1 grenade2
  jlook jump klook left lookdown lookup movedown moveleft moveright moveup reload remote_view
  right speed strafe use walk zoom zoom_in zoom_out`. `-attack`, `-duck` and `-remote_view`
  also reset input state of their own (the attack's per-slot value, the duck toggle, the remote
  view's flag) and nothing else. The camera ones (`camin`, `camout`, `campitch*`, `camyaw*`),
  `graph`, `lookspin`, `resetcamera` and `commandermousemove` are key releases too but no
  player binds them for a run, so they stay off the list. Solo Co-op's Switch robot key (#401)
  uses the same release.
- **Signature (Windows / Linux):** none; names only, run as console commands.
- **How found:** `cvarlist -` and `cvarlist +` in a hidden run list the 56 pairs. Each `-name`
  string in `client.dll` → its static `ConCommand` registration (`push callback; push name`) →
  the callback, checked for a call to `0x10155b60` within it (scanning the file's registrations
  against REA's xrefs to `0x10155b60`), then the ones with more in them decompiled.
- **Evidence:** `search_strings` ev_748fb8b87d69 (`-leaderboard` and others); `xrefs`
  ev_6574685dc0ae (its registration), ev_ab0d48b4069c (the release routine's 79 callers);
  `read_bytes` ev_9d1f7ce216bb (the registration's pushes); `procedure_pseudo_code`
  ev_0a6f92107d6a (`0x103b37f0`), ev_ef92a4adede1 (`0x102fa910`), ev_0a271627d2ee
  (`0x102df5b0`), ev_d75db7969de8 (`0x10157b70`), ev_6997c1474dbb (`0x10157a90`),
  ev_c87fee6260dc (`0x10157330`), ev_8784e66e79e2 (`0x10157730`), ev_614e090b634d
  (`0x10157820`).
- **Confidence:** observed statically (Windows `client.dll`). That `-leaderboard` closing the
  GameUI's windows at a demo's end is what crashed the maintainer's game is inferred: hidden runs
  at about 19 fps played challenge mode demos to their end (Demos screen, Watch demo, 2x, after a
  rewind, the stock popup on) without a crash before the fix, and no crash dump from the
  maintainer's game shows a demo ending.
- **Status:** Windows: `tests/game/demo_end.cfg` (to the end, stopped early, to the end at 2x)
  passes with `let go of 31 buttons`; `tests/game/demo_held_keys.cfg` still covers #334. Linux: both
  tests pass, with the same 31 buttons.
- **Risks:** none known beyond the list above.

### Seeking back

Issue #426: after a rewind in the demo viewer the seek bar went away and the position started
from 0.

- **Module:** `engine.dll` / `engine.so` (the demo player); no function located.
- **Behaviour:** `demo_gototick` to an earlier tick (relative or absolute, `demo_gototick 0`
  included) makes the game stop the demo (`Demo playback finished`), play the same file again
  (`Playing demo from ...`), load its map, and skip to the tick. While it loads,
  `IsPlayingDemo` turns false and the client's loading state is on; then playback resumes. The
  client globals' `tick_count` during playback is the demo's own tick: it reads 959 at a
  position of 862, then 684 right after a 300-tick seek back (about 25 ticks played in
  between), and 101 after a seek to the start.
- **Used by:** `src/features/boards/playback.cpp`: for `seek_reload_frames` frames after a seek
  (loading frames not counted), playback stopping and the map loading keep the controls up with
  the same demo, its length and the base tick; the position comes from the tick as before.
- **Signature (Windows / Linux):** none; nothing scanned.
- **How found:** hidden game runs (`tests/game/cm_finish_watch.cfg`) printing
  `p2sr_playback state` (shown, position, length, game tick, playback and loading) around
  `p2sr_playback seek -300` and `p2sr_playback restart`, read from the run's `console.log`.
- **Confidence:** observed in game on Windows and Linux. Not traced statically.
- **Status:** `tests/game/cm_finish.ps1` checks it, and passes on both.
- **Risks:** a demo that really ends within the window after a seek (a seek past its end) keeps
  the controls up for at most `seek_reload_frames` more frames.

### Switching sides

Issue #667: a coop run's other demo plays on from the same moment.

- **Evidence (files):** every packet starts with the server's tick (message type 4, 6 bits, then 32
  bits). Both players' demos of a run hold the same ones. A demo's own ticks don't map to them one
  to one: in a demo of the Doors WR the difference is 109 up to its tick 237 and 68 from 300 on, as
  the game waited for the start. A guest's demo holds about every third tick.
- **Evidence (game, Windows, hidden run):** paused at game tick 399 on the blue side, the orange one
  went on at 398, its nearest packet, and the timer from 1.31 to 1.30. A `demo_gototick` on the
  demo's first playing frame landed 3 to 6 ticks off, and one issued with `playdemo` was lost, so
  the seek waits for `switch_settle_ticks`.
- **Used by:** `demos::demo_tick_at`, `PlaybackControls::play_other_side`, `PlaybackControls::switch_demo`; the
  timer counts a coop board run from the server's tick it started at (`watched_run.cpp`).

### Playing a demo while a map runs

Issues #426 (Watch demo on the run-finished panel played nothing) and #1798 (`playdemo` typed on a map ended the
game).

- **Module:** `engine.dll`, build 10255. Addresses are at the image base `0x10000000`.
- **What the game does:** all of this is one frame, in this order.
  1. `CL_PlayDemo_f` (`0x1007e120`) calls `CDemoPlayer::StartPlayback` (`0x1007db80`), which calls
     `Host_Disconnect( false )` (`0x1019a700`). The client disconnects and forgets what it knows of the map, but the
     server only gets a new host state (`HostState_GameShutdown`, `0x101a6cf0`). `Playing demo from ...` is printed.
  2. In a match session, such as a challenge mode chamber, that disconnect also ends the session, which queues a
     `disconnect`. It runs right after `playdemo` and stops the demo (`CDemoPlayer::StopPlayback`, `0x100804a0`):
     `Demo playback finished`.
  3. The rest of the frame still runs the server. With a server tick in it, `SV_SendClientMessages` (`0x101358d0`)
     sends the local client a snapshot. `WriteDeltaEntities` (`0x1012b7c0`) takes the entities as they were from the
     frame snapshots, gets null, and reads it (`0x101d39e0`). The engine ends with exit code 100.
  4. Without a server tick in that frame, the next one shuts the server down (`Host_ShutdownServer`, `0x101959a0`),
     and the game goes on.
- **Which frame it is:** single-player runs two ticks every other frame (`sv_alternateticks`), so one frame decides.
  The same script with one more frame of waiting before `playdemo` ended the game each time or never. A normal map
  does the same, and instant savestates only shift the frame. A `disconnect` in the same frame before it isn't enough on
  a normal map; two frames later it is.
- **What the client does:** a `playdemo` typed or scripted while a map runs leaves the map first, and the demo plays a
  frame after the game is at its menu (`src/frontend/demo_from_map.cpp`; [frontend.md](frontend.md), "A `playdemo` from
  a map"). That ends a recording, so `EngineBridge::play_demo` plays from a map while one runs, as the board in the
  pause menu's Select chamber needs (#2148; read in the code, not run in the game). The finish panel's Watch buttons
  leave the map themselves (`src/features/challenge_mode/cm_finish_screen.cpp`), and
  `src/features/demos/demos.cpp` keeps the finished demo through the level's end for them.
- **Signature (Windows / Linux):** none; nothing scanned.
- **How found:** a debugger (cdb) on hidden game runs, with breakpoints on the functions above and the fault's stack,
  read next to IDA's pseudocode of the same `engine.dll`.
- **Confidence:** the order and the fault were seen in the game on Windows. The Linux engine wasn't traced.
- **Status:** `tests/game/demo_from_map.cfg` checks it, and `tests/game/cm_finish.ps1` the Watch buttons.
- **Risks:** none known; leaving the map is the stock buttons' own way out of a chamber.

### Starting a demo aligned

Issue #545: single-player demos played back laggy. Single-player Portal 2 runs `sv_alternateticks`:
two ticks per rendered frame. A demo that starts playing on the other tick of a pair than its
recording did shows each frame between two recorded ones, so the motion alternates short and
long steps. The fix works like SourceAutoRecord's `sar_demo_remove_broken` (studied, not copied):
a couple of ticks in, the demo goes back to tick 1; once that skip is done and the playback tick
has the parity of the demo's first packet tick, `sv_alternateticks` is 0 for one tick and then
goes back to its earlier value. The demo's own console commands are held while this runs.

- **Declared in:** `src/source_sdk/engine/demo.h`.
- **Module:** `engine.dll` (SHA-256 `49ac3268…f6df`); `engine.so` (SHA-256 `3bdd4bf7…a199`, #553).
- **Functions:**
  - the `demoplayer` pointer global (`0x10500cc0`, which points at the static CDemoPlayer
    `0x10500530`, vtable `0x10356c4c`). It is read inside `CClientState::Disconnect`
    (`0x101e6a80`): `8B 0D <demoplayer>` at +72, followed by `call [eax+0x40]` (StopPlayback,
    slot 16). `stop_demos` starts at the pointer's address in that `mov` (`0x101e6aca`).
  - `CDemoPlayer::IsSkipping`, slot 9 (`0x1007cbe0`): `cmp byte [ecx+0x598], 0` (skip active),
    then `cmp [ecx+0x5a4], -1` (skip-to tick). Slot 3 (`0x1007cdb0`) is the playback tick,
    `host_tickcount - [ecx+0x53c]`; slot 2 returns the start tick `[ecx+0x53c]`.
  - `CDemoPlayer::SkipToTick( int tick, bool relative, bool pause )`, slot 14 (`0x1007ca20` in the
    build with SHA-256 `a9c3aa41…713f`, #1782): every `demo_gototick` ends in it. Going back, it
    loads the demo again; then it stores the skip-to tick. A skip ahead is over within one frame, so
    IsSkipping read once a frame never sees it. The skip ends when that tick is reached, or with the
    demo.
  - `IVEngineClient::GetDemoPlaybackTick`, slot 82 (`0x1007aac0`, entry `0x10355540`), a thunk
    to player slot 3. Its neighbours: slot 81 GetDemoRecordingTick, 83
    GetDemoPlaybackStartTick, 84 GetDemoPlaybackTimeScale, 85 GetDemoPlaybackTotalTicks, 86
    IsPaused.
  - the `dem_consolecmd` case of `CDemoPlayer::ReadPacket` (`0x10080def`–`0x10080e0d`): it
    pushes `0x4fe` and `"cl_demo.cpp"` (`0x10356078`), then `lea ecx, [edi+4]` and calls
    `CDemoFile::ReadConsoleCommand` (`0x100ca050`) at `0x10080e08`. That function reads the
    command into a static 1 KiB buffer (`0x10511c38`) and returns it. The case then prints
    `"%d dem_consolecmd [%s]\n"` under demo_debug and passes the text to `Cbuf_AddText`.
- **Used by:**
  - `src/engine/demo_player.cpp`: the player pointer, IsSkipping, the playback tick, and a
    call-site patch on that call. It returns an empty command while the fix holds the demo's
    commands. The entry of SkipToTick is hooked, to mute the game while it skips.
  - `src/features/demos/demo_start.cpp` (the fix's steps) and `engine_demo_player.cpp` (its
    engine side).
- **Signature (Windows):**
  - the player's pointer at 0 in `stop_demos`; what it points at must have type data of the engine's.
  - slots 9 (`IsSkipping`) and 14 (`SkipToTick`).
  - `CDemoPlayer::read_console_command_call` = `90 E8 ? ? ? ? 8D 4F 04 E8 ? ? ? ?`,
    which matches once (`0x10080dff`); the call is the E8 at 9.
- **Signature (Linux, #553):** read in `engine.so` with IDA 9 (headless), each pattern also
  counted with a byte scan of the whole file.
  - the player's pointer at 1 in `stop_demos`: the Linux one
    (one match, `0x52884f`) is `A1 <0xa8b5e8>`, then `mov edx, [eax]; mov [esp], eax;
    call [edx+0x44]` (StopPlayback, slot 17: Windows' 16 plus GCC's destructor pair). The
    global `0xa8b5e8` is the `demoplayer` pointer: the `CEngineClient` thunks `0x38a4a0` to
    `0x38a550` load it and jump through the player's vtable.
  - `IsSkipping` in slot 10: `CDemoPlayer`'s vtable (typeinfo name `11CDemoPlayer`,
    `0x751244`; offset to top 0, entries from `0x7512cc`) holds two destructors at 0 and 1, so
    every Windows slot is one later. Slot 10 (`0x395950`) is IsSkipping: `movzx eax, byte
    [edx+0x594]` (skip active), then `cmp dword [edx+0x5a0], -1` (skip-to tick), cdecl with
    `this` on the stack. Slot 3 (`0x3959d0`) returns the start tick `[eax+0x53c]` and slot 4
    (`0x3959e0`) the playback tick, `host_tickcount - [edx+0x53c]`.
  - `SkipToTick` in slot 15 (`0x3969d0`, vtable entries from `0x7513a4` in the build
    with SHA-256 `1825b391…79f8`, #1782).
  - `IVEngineClient::GetDemoPlaybackTick` stays slot 82: `CEngineClient`'s vtable
    (`13CEngineClient`, entries from `0x74e464`) holds the thunk `0x38a520` (`jmp [edx+0x10]`,
    player slot 4) at `0x74e5ac`, slot 82, and the start tick's thunk `0x38a530` (slot 3) at
    slot 83. IVEngineClient has no virtual destructor, so the slots match Windows'.
  - `CDemoPlayer::read_console_command_call` = `56 E8 ? ? ? ? 58 FF B5 ? ? ? ? E8 ? ? ? ? 89 C7`,
    the call at 13: one match, `0x39c196`, in `CDemoPlayer::ReadPacket`
    (`0x39bdf0`, the only function that references `"%d dem_consolecmd [%s]\n"`, `0x750471`).
    The match comes after the pushes of `0x4fe` and the path `/data/src/engine/./cl_demo.cpp`
    (`0x750a00`). It pushes the CDemoFile (`[ebp-0x16c]`) and calls
    `CDemoFile::ReadConsoleCommand` (`0x416ea0`)
    at `0x39c1a3`; that reads the command into a static 1 KiB buffer (`0xaad840`) and returns
    it. `mov edi, eax` keeps it, and the code after the match loads demo_debug, whose value sends it
    out to the print (`0x39c4d0`).
- **How found:** REA on the Windows `engine.dll`:
  - xrefs of the `demoplayer` global from `CClientState::Disconnect` and its initializer;
  - the constructor and the vtable, read slot by slot;
  - the CEngineClient thunks for slots 78–86;
  - the `"cl_demo.cpp"` and `dem_consolecmd` strings, which lead to the case's bytes;
  - `ReadConsoleCommand`'s pseudocode.

  Evidence IDs: `ev_155143d570e6` (Disconnect bytes), `ev_5538bd2651de` (xrefs of the global),
  `ev_87d79e8b2969`, `ev_f693cb59d480`, `ev_010a84be788a`, `ev_6b363b36ba1e` (initializer,
  object, constructor, vtable), `ev_dfe68fcd262f` (the player's vtable), `ev_90266de63e2b`
  (IsSkipping), `ev_09ef0697b25f` (slots 2 and 3), `ev_040e7b562b80`, `ev_9e6f8159863f`,
  `ev_219135f7fdb4` (IVEngineClient slots), `ev_a110d51e582d`, `ev_239fc4da43ff`,
  `ev_73bbbdca6844`, `ev_335c51140aeb` (the console command case), and `ev_51f194cfe256` (another
  read in `ReadPacket`, at `0x1008119a`). The shared REA server's session was reset before its
  bundle could be exported, so the IDs are recorded here only.
- **Behaviour in game (Windows):** see the hidden run of the Bridge Intro WR board demo under
  `host_framerate 0.01666667` with `p2sr_test_capture`, 300 frames each way.
  - First with the stock `playdemo`: the change between frames alternates (17, 28, 17, 28, …),
    with 120 short and 123 long frames out of 300.
  - Then through the Demos screen: `aligning the start of sp_a2_bridge_intro (first packet tick
    24)`, then `started aligned at tick 25`, and the frames are even, with 11 short and 6 long
    frames (the demo's own scene changes).
  - Exact repeats (YDIF < 0.05): 0 before and 4 after. The 4 fall on a still moment of the demo
    that measured 0.1 before.
  - `sv_alternateticks` reads 1 before and after.
  - The skip back shows as a second `Playing demo from …` (a reload, as in "Seeking back").
- **Confidence:** static (REA) for the functions, observed in game for the effect.
- **Behaviour in game (Linux, #553):** hidden runs under WSL (virtual X display,
  `-ip 127.0.0.1`, no sound) of a challenge mode attempt of `sp_a1_intro3` recorded in the same
  run, then played through the Demos screen.
  - Every run logged `aligning the start of sp_a1_intro3 (first packet tick 14)` and skipped back
    at tick 17 to 22. The skip back shows as a second `Playing demo from …`, as on Windows.
  - Four of six runs logged `started aligned at tick N` (19, 19, 39, 75): two on the other parity
    at once, one after one held frame (20, then 39).
  - Two stopped before the start was aligned, the same way: held at tick 20 with
    `sv_alternateticks 0`, then the tick stayed even on every frame until the demo ended. The copy
    played back at about 7 fps there (about 7 ticks a frame); why the hold didn't shift the pairs
    in those runs is not known.
  - `sv_alternateticks` read 1 before and after in every run, and `p2sr_status` had no
    `demo start:` line.
- **After a seek (#646):** `demo_gototick` can land on the other tick of a pair. Read in game
  (Windows, hidden run of a Bridge Intro board demo, `host_framerate 0.01666667`):
  - a seek ahead is over within one frame, so `IsSkipping` is never seen: the tick just jumps. A
    seek back loads the demo again;
  - playback that runs on in pairs keeps its parity, so a pair that ends on the first packet's
    parity is the sign of a seek that landed wrong. Frame steps and a paused demo show none;
  - `sv_alternateticks` takes effect about two frames after its command. At exactly 60 frames a
    second the hold then lasted two ticks (924, 925, 926, 928, …) and changed nothing. The next
    try lets go after two frames instead, which shifted the pairs every time (898, 900, 901, 903,
    …). Above 60 frames a second the first try does.
- **Status:** Windows done; Linux: signatures read and the aligned start seen in game (#553); the
  held case above is open.
- **Risks:**
  - A demo paused (`demo_pause`) before its third tick is skipped back after `start_still_frames`
    frames by `demo_resume; demo_gototick 1`, so it plays on from tick 1.
  - A paused demo left on the first packet's parity counts as started (`sv_alternateticks` goes
    back at once) and is aligned once it runs on.
  - A seek during the fix releases `sv_alternateticks` and checks the parity again once playback
    is back.
  - At a few frames a second the held tick may never show (#568), and the demo then starts
    unaligned after `start_hold_frames` (30) held frames. Seen in a hidden Linux copy that played
    back at about 7 fps. With plain `playdemo` and no fix running, the playback tick moved by an
    even number every frame (mostly 12, sometimes 4, 6 or 18), before and after `sv_alternateticks 0`
    was set by hand. Before #568 the fix held the cvar until the demo ended and logged `stopped
    before its start was aligned`; now it puts `sv_alternateticks` back, logs `started unaligned at
    tick N: the held tick didn't show in 30 frames`, and the demo counts as started (timer, HUD,
    controls). In 3 Linux runs with #553's values: two `started aligned at tick 19`, one `started
    unaligned at tick 188`, all with `sv_alternateticks` back at 1. At a normal frame rate the
    parity flips on the frame after the hold, as the Windows run above shows.

### Jumps that land aligned

Issue #1130: a seek in a single-player demo could land on the other tick of a pair, so the demo
played choppy until the start fix (#646) held a tick again, and the shown position was off by one.
Where a jump lands turned out not to follow from its target alone (below), so every jump of the
playback controls (the seek bar, -5 s / +5 s, Start, a seek to a tick and the frame step) now holds
`sv_alternateticks 0` from the moment it is asked for (`DemoStart::jump`): the demo plays one tick a
frame from the tick it lands on. `ClientCmd_Unrestricted` acts a frame late, so the frame after the
release still plays one held tick (seen in game: let go on aligned tick 305, the next frames showed
306, 308, …). The hold therefore lets go on a held tick onto the wrong parity, and that last held
tick steps onto an aligned one. The jump itself is an absolute `demo_gototick` to a tick of the first
packet tick's parity, rounded in the jump's direction and kept inside the demo
(`demos::aligned_tick`), so a paused jump shows the tick the demo plays on from. No new signature.

- **Module:** `engine.dll` (SHA-256 `a9c3aa41…d713f`, the build installed at the time of #1130).
- **Functions (REA, Ghidra 12.1):**
  - the `demo_gototick` command (`0x1007e500`): parses tick, relative and pause and calls the
    player's vtable slot 14 (`[vtable+0x38]`) on the `demoplayer` global (`0x10500cc0`).
  - `CDemoPlayer::SkipToTick`, slot 14 (`0x1007ca20`, ETW mark `"DemoPlayer: SkipToTick"`): a
    relative tick is added to the playback tick (slot 3); a tick before the playback tick plays the
    file again (slot 5) and marks the target with `0x88000000`; the target goes to `[this+0x5a4]`
    (the skip-to tick IsSkipping reads); `pause` pauses (slot 13 with -1.0).
  - the playback-paused check (`0x1007dd80`, ETW mark `"DemoPlayer: SkipToTick done"`): while
    skipping, playback runs on until the playback tick reaches the target, then clears
    `[this+0x5a4]` to -1. So the skip stops on the target tick itself; the rest of the frame then
    plays on.
  - Evidence IDs: `ev_627897b4…` (demo_gototick), `ev_c353c1d0…` (SkipToTick), `ev_76cce22b…`
    (the paused check), exported to `research/rea/1130-demo-skip.json`.
- **Behaviour in game (Windows, hidden runs of a Portal Gun CM demo, first packet tick 2, aligned
  frames on odd ticks):** after an unpaused `demo_gototick T 0 0` the frames show `T+1, T+3, …`:
  forward to 120, 360, 480 and 600 played on odd ticks; forward to 181, 301, 421, 541 and 661 played
  on even ones and the fix held a tick again; back (a reload) to 200 played odd, to 151 and 503
  even. A later run with every target on the first packet tick's parity still landed out of step
  on 4 of 8 jumps (forward to 400, back to 150, 200 and 320), so the landing depends on how the
  engine's frames fall around the skip too. Paused seeks showed the target or the tick after it.
  Hence the hold above; the start fix (#646) still watches every seek after it lets go.
- **Used by:** `src/features/demos/demo_start.*` (`aligned_parity`, `aligned_tick`, `begin_jump`,
  the `jumping` phase, `DemoStart::seek_parity`, which is -1 when the demo doesn't play in pairs, and
  `DemoStart::jump`) and `src/features/boards/playback.cpp` (`PlaybackControls::jump`). Coop demos and a game with
  `sv_alternateticks 0` keep the relative skips and the one-tick frame step.
- **Confidence:** static (REA) for the skip's stop; observed in game for the parity.
- **Status:** `tests/game/demo_seek_parity.ps1` checks it: on Windows and Linux its eight seeks and the frame step
  right after a pause land aligned. The Linux runs had `host_framerate 60`, as software rendering is too slow for two
  ticks a frame; in one of two the step showed the pair after its target, aligned too.
- **Risks:** a jump that never reaches its target lets the hold go after `start_hold_frames`
  frames; a paused jump stays held (one tick a frame) until the demo runs on.

### Coop demos play evenly

Issue #715: coop demos still looked laggy. Tick pairs aren't the cause: logged on every frame of a
hidden run (`host_framerate 0.01666667`), three coop demos moved exactly one tick a frame from start
to end, and stayed on the recorded ticks. What is uneven is in the recordings. The playback moves the
camera from one packet's view position to the next over the ticks between them, so it shows every
unevenness of those.

- **Packets in clumps.** A demo keeps each packet at the recording client's tick, and over a network
  they arrive two on one tick and none on the next. Of 150 random coop demos from the boards, 94 had
  more than 5% of their packets off their usual spacing. The server's tick that each packet starts
  with (`NET_Tick`) goes up evenly.
- **The joining player's view steps.** Their recordings have a packet about every three ticks (91 of
  200 demos), and the view position in them moves in steps of its own, so a steady walk reads 8.4, 17.2,
  21.5, 10.3, 10.0, 19.0 units a packet. The view's angles don't have it: they fit the recorded ticks.

`src/features/demos/demo_timing.cpp` evens both out in a copy the game plays (`cache/demos/playing_1.dem`
and `playing_2.dem` by turns). The frames of a demo with a packet a tick get ticks that follow the
server's. For the others it works out the ticks at which the view position was really taken (of all ways
to shift each by up to two ticks, the one with the smallest changes of velocity), and writes the position
the view had at each packet's own tick; the packets keep their ticks. A step too large to be movement
(a portal, a drop) stays as recorded.

Unevenness is the sum of the changes of the camera's velocity over the sum of its speed:

| | recorded | evened out |
|---|---|---|
| 108 random demos with a packet a tick, from the files | 0.138 | 0.063 |
| 25 random demos with fewer packets, from the files | 0.654 | 0.205 |
| in game, even recording (Catapult Wall, 1131 ticks) | 0.077 | 0.082 |
| in game, clumped packets (Funnel Catch, its first 400 ticks; the rest has screen shake) | 0.474 | 0.097 |
| in game, the joining player's (Cooperative Funnels, 2500 ticks) | 0.255 | 0.114 |

The picture's change from frame to frame, over 120 captured frames of the second demo, went from 0.389
to 0.328 on the same scale; the view turning is most of what is left.

- **Used by:** `PlaybackControls::play` and `PlaybackControls::play_other_side`. `playdemo` typed in the console plays
  the file as it is.
- **Confidence:** observed in game for the effect. Why the joining player's view moves in steps isn't
  traced in the binaries.
- **Status:** Windows measured. Linux plays through the same code (the demo format is the same); not
  measured there.

### A demo's user commands

Issue #717: while a demo plays the game has no player to read (in coop, one with the viewer's own
buttons), so the HUD's values come from the demo file.

- **Format:** a `dem_usercmd` frame (command 5) holds the command's number and a length-prefixed
  body, read bit by bit, lowest first. Every field follows a bit that says whether it is there:
  number 32, tick 32, the three view angles and the forward, side and up moves (32-bit floats),
  buttons 32, impulse 8, weapon 11 (its subtype 6 has its own bit, written only after a weapon),
  mouse x and y 16 each (signed). Then come Portal 2's own fields, not in the public SDK: the
  `CUserCmd` fields at `+0x3e` and `+0x40` (signed 16), `+0x42` (16) and `+0x44` (8). The first
  two are the entity the command uses and the portal it uses it through
  ([input_hud.md](input_hud.md)). What the others hold isn't traced; in a coop board demo `+0x42`
  was 1 in every command.
  The body is padded to whole bytes. The buttons are the game state's `button_*` bits.
- **Against an empty command (#795):** a field that isn't there is 0, not the previous command's.
  - **Module:** `client.dll` (SHA-256 `1b22a500…f536f66d`), read in the Ghidra output of the
    p2decompiled project.
  - **Writer:** `WriteUsercmd( buffer, to, from )` at `0x101c26e0` (its `WriteUsercmd: from=%d
    to=%d` debug string) writes each field only when it differs from `from`. It writes the fields
    above in that order. Head-tracking fields (two 16-bit and one 8-bit angle, `headoffset`) follow
    only when a virtual call returns true; in the shipped client that call is `0x103c0060`, which
    returns 0, so they are never written.
  - **Demo path:** `0x10158e90` (`CInput::EncodeUserCmdToBuffer` in the public SDK) builds a zeroed
    `CUserCmd` on the stack (its vtable, every field 0) and passes it as `from`. The network path,
    `0x10159020`, passes the previous command instead; a demo never uses that.
  - **Decoder:** `demos::decode_usercmd` (`src/features/demo_files/demo_usercmds.cpp`) reads every
    field; `demos::read_usercmds` lists a demo's commands with their demo tick and slot.
  - **Checked on real demos:** 41 board demos spread from the oldest to the newest run ids (copied
    out of the board archive): every command decodes with under 8 bits left, the byte padding. In a
    coop demo, each command's view angles equal the next packet's command info angles (median
    difference 0).
  - **Linux:** the demo format is the same on both OSes, so the decoder is shared; `client.so`'s
    writer isn't read.
- **Position and angles:** the first command info of each packet (`dem_packet`): the view origin at
  +4, which is the player's origin, and the view angles at +16, the same as the user command's. The
  velocity is the positions' difference; across a portal the one before it stays.
- **Not in a demo:** whether the player stood on the ground.
- **Ticks:** the demo's own (`GetDemoPlaybackTick`). A single-player demo's packets don't start with
  the server's tick, so that can't be used as in "Switching sides".
- **Used by:** `src/features/demo_files/demo_usercmds.cpp`, which `demo_values.cpp` reads the buttons through.
- **How found:** decoding user commands of single-player board demos and comparing them with the
  packets around them: the angles match and walking gives 175 u/s. Portal 2's extra fields and the
  padding after them were found later (#795, above).
- **Behaviour in game (Windows):** `tests/game/demo_ui.cfg`: the live run walked back at 185 to
  225 u/s with the back key held; its demo shows 179 u/s and the back key at that moment.
- **Linux (#2013).** The fixed waits in `tests/game/demo_ui.cfg` put the live walk later than
  the default playback sample. Seeking the same demo to 5.30 and 5.70 s showed Back and 175 u/s,
  as in the live samples at 5.33 and 5.60 s. At 6.76 s it showed Forward and 175 u/s, as at
  6.66 s live. Hiding just the bar lowered the HUD lift from 1 to 0 and showing it restored 1.
- **Confidence:** observed in game on Windows and Linux.

### The crouch key in the air (`m_InAirState`)

The recorded partner crouched in jumps its run stood up in, and its shots left from the lower eye.

- **`m_PortalLocal.m_InAirState`** (`0x17c` into it) is 0 on the ground, 1 off it after a jump, 3 off it
  without one. A player's own demo has it.
- **The rule:** in state 1 the server takes the crouch key out of each command before the movement runs
  (`0x1036d680`, which also sets `m_bPreventedCrouchJumpThisFrame`, `0x198`). A crouch begun on the
  ground then ends in the air. In state 3 the key stays, and a begun crouch finishes after 0.4 s
  (`CPortalGameMovement`'s duck, `0x103484b0`).
- **So a jump has to count.** It does only when the key goes down while the player has a ground entity,
  and only until the player lands. Placed within 2 units of the floor on the tick of the press, ours went
  1, 0, 3 (Laser Crusher's orange at 817, board demo 156179; Multifling's at 1145, 139388).
  Vertical Flings' orange (board demo 95164) presses at 632 with its feet 0.5 units over the floor and is
  off the ground at 635 in the host's demo (95163). Played at 632, ours went from 0 to 3 at 636 and was
  crouched from 661 to 763; pressed at 634 it goes to 1.
- **So ours is told (#2432).** On every tick the run was in the air from a jump, `Replay::place` sets the
  state to 1 (`EngineBridge::set_player_jumped`), before the tick's command runs. Runners often hold the crouch key
  in a jump (18 of 36 in three coop board demos), so one that didn't count crouched ours for all of it.
  The key stays in the command: the game has to see it to hold back a bounce on gel
  (`m_bPreventedCrouchJumpThisFrame`, read at `0x1036f47d`).
- **A crouch begun before the jump can outlast it (#2488).** The game ends one in the air only with room below for the
  legs (36 units), and turns one on the way up into a whole one on any tick without room to stand. Ours then stayed
  crouched for 14 to 52 ticks in which its run stood, in three ways, seen per tick in our game and in the demos:
  - its jump came a tick before it counted, so the crouch was finished at once (Turret Assassin's orange at 815);
  - an exit door that opens about 2 ticks later than the run's was in its head (Doors' orange at 809, Buttons' at 1500);
  - the run lagged: its packets are 15 ticks apart there, and its server took the crouch key 16 ticks after the press
    (Lasers' orange, pressed at 732, crouching from 749; Funnel Laser's at 983 and 998).

  So in the air where the run stood, `end_player_crouch` ends ours (`m_Local.m_bDucked`, `m_bDucking` and
  `m_nDuckTimeMsecs` 0, `FL_DUCKING` off; the game puts the eye back up in the same tick), and out of a jump the key
  counts only from a packet before the run's crouch (`Replay::crouch_counts`).
- **The way into a crouch takes 25 ticks**, also in the air (Funnel Redirect's blue, begun in a funnel at 910).
  `m_nDuckTimeMsecs` starts at 1000 and loses 16 a tick while `m_bDucking` is set; at 600 the crouch is whole. Let go
  and pressed again in the air on that way, the key makes it whole at once (Wall Intro's blue at 1242, orange at 845).
  So for a partner that waits the key stays held, and the time stays as it was (`set_player_crouch_time`).
- **The state's own steps** (`0x1036e6d0`, each tick): 1 once the player jumped, 2 once gel threw them, 0 on the
  ground, and 3 when they leave it with neither. A state of 1 that we set is 0 again at the landing.
- **Used by:** `demos::read_runner` (`runner_state_t::m_jumped`, `m_ducking`), `recorded_partner::time_presses` and
  `EngineBridge::set_player_jumped`, `end_player_crouch` and `set_player_crouch_time`. The fields are found by name, in
  the demo's send tables and in the server's data map ([entity_fields.md](entity_fields.md)), so there is no signature
  on either OS.
- **How found:** the state, `m_bDucking` and `m_nDuckTimeMsecs` per packet in the record's demos and in one
  of our game, then REA (Ghidra) on Windows' `server.dll`: the string `m_bDuckedInAir` to its offset, the
  field's writers to the duck, and the only code that clears the key in a command. The Linux binary wasn't
  read; its demos have the same fields.
- **Confidence:** observed. In state 1 the key's removal hangs on a console variable whose name wasn't
  looked up.

### The run's own timer and crouch in a demo

Issue #916: a driven run must start where the run's challenge mode timer started, and its crouch
must be checked against the runner's.

- **Format:** the entity packets of a demo (`svc_PacketEntities`, read with `DemoEntities` over
  the demo's send tables, as in "Coop demos play evenly"). `CPortal_Player`'s
  `m_StatsThisLevel.fNumSecondsTaken` is the game's own CM timer, the value the scoreboard result
  is made from ([coop.md](coop.md#the-finish-time-scoreboardtempupdate-to-ticks)). The board's
  time is the first player's, entity 1. The recording player's `m_fFlags` (bit 0 on the ground,
  bit 1 ducking) and `m_Local.m_bDucked` give its crouch. That is entity 1 outside a two-player
  game, else the demo's own player slot plus one, from `svc_ServerInfo`.
- **Timer start:** `tick - round( seconds / interval )`, taken again wherever the value drops,
  since the game resets it. The run's timer is the last start.
  - **Single player** (board demo 151817, Triple Laser, board 9.51): the timer is in every
    packet from tick 100, at 0.0667 s, so it started at 96. It reads 9.50 at 666 and 9.5333 at
    668.
  - **Coop** (board demos 67590 and 67591, Lasers, board 18.28): the host's demo has the timer
    every tick. It first counts from 97 and restarts at 321, when the guest is in. It runs on
    past the flags: 18.53 at 1433.
  - **The guest's demo** gets entity 1's value only now and then (at 361 and 364). Its own
    entity 2 restarts at 319 or 320. Both demos give 321 from entity 1.
  - **Before:** the run's start was its last packet less its board time, 21 ticks late on
    Lasers (342). In single player it was the first packet with a tick. Those packets start at
    150, because a single-player demo's early packets open with `svc_Sounds`, not `NET_Tick`. So
    the run started at 250, below the arrival elevator.
- **Crouch:** in the Triple Laser demo `m_bDucked` is 1 only at 602 to 606 and 658 to 660, the
  game's forced crouch through the two floor portals. The ducking flag is never set there. A
  jump while ducking un-ducks in the air: the view offset goes back to 64 and `m_bDucked` never
  becomes 1.
- **Used by:** `demos::read_runner`, `demos::timer_start_tick` and `demos::runner_at`
  (`src/features/demo_files/demo_runner.cpp`). `recorded_partner::read_replay` takes the run's start
  from them. `TestDrive` compares crouches with them.
- **How found:** reading the three board demos with `read_runner` and printing the timer and the
  crouch per packet; the starts agree with the board times.
- **In game (Windows):** `tests/game/test_drive_sp.cfg` finished at 570 ticks (board 571), and
  `tests/game/test_drive_coop.cfg` at the game's own 1096 (board 1097). Both were driven with the
  run's clock on ours, both timers counting together.
- **Not found:** why both are one tick short.
  - Moving the demo's timer start a tick earlier moved our flags a tick later on our server's
    clock, but the game's result stayed 1096.
  - Our timer's start event and its count each tick never disagreed in the runs.
  - Left open in #916's PR.
- **Confidence:** observed. **Status:** Windows done; the demo format is the same on Linux.

### Where a single player run sits in its demo

Issue #923: a board run used as the PB got its own-zone splits from its demo a tick or more off
the run, and a watched demo another way. No new signature: the demo's own timer
(`demos::read_runner`, above) says where the run is.

- **Format:** a packet's view origin (`demos::read_positions`, at the frame's demo tick) is the
  player's origin on the server tick its `NET_Tick` holds, in a single player demo the demo's
  tick plus a constant. The run's time on a server tick is that tick less `timer_start_tick`.
- **Propulsion Intro #1** (AngerySnek, board demo 74592, board 11.21 = 673 ticks; header 672
  ticks): packets carry `NET_Tick` from demo tick 194 (server 294), so the server's tick is the
  demo's plus 100. The timer reads 0.0667 s at server 100: it started at 96, the demo's tick -4.
  `m_fFlags` gets on-ground at server 530 and 590, the packets where the origin bottoms out
  (demo 430 at height 65.9, 490 at 0.0), so a demo tick's origin is the server tick's state. The
  timer reads 11.2 at server 768 (demo 668) and stops at 673 ticks on 769 (demo 669); the demo
  ends 3 ticks later, at 672. The origin is first in the Ramp zone at demo 434 and in Drop at
  496: the run's 438 and 500 ticks, 7.30 and 8.33.
- **Before:** the board path placed the run by the board's time (673 ticks back from the last
  packet: demo tick -1, so 7.25 and 8.28). The watched path placed it by the time it was given
  less the header's ticks (672 from the showcase's index: 7.23 and 8.26; 673 from the board:
  7.25 and 8.28). A demo ends a few ticks after the finish and starts a few after the timer, so
  neither places the run to the tick.
- **Now:** `demos::run_start_tick` moves the timer's start to the demo's ticks by the first packet
  with a server tick from then on, and `demos::read_run_positions_file` places a single player
  run there (`keep_run_from`). `boards::replay_demo` and `WatchedRun` both use it, and the
  watched time takes its offset from the same start. A demo without the timer, and a coop demo
  (whose timer is the host's and whose ticks skip), is still placed by the run's time.
- **Used by:** `boards::replay_demo` (board runs and the watched demo's splits), `WatchedRun`.
- **How found:** reading the board demo with `read_runner`, `read_server_ticks` and
  `read_positions` and printing the timer, the ground flag and the origin per packet.
- **Confidence:** observed. **Status:** Windows done; the demo format is the same on Linux.

### Single player runs played again

Do a board run's inputs, driven through our game (`p2sr_test_drive`), give the run again, also at ten times the speed? Yes.
`tests/game/single_player_replays.ps1` plays each demo at both speeds.

- **Runs:** 21 single player board demos of 11 to 86 seconds on 20 chambers; in 15 the player carries something (13 times
  a cube). Every play reached its finish.
- **Ticks off at the finish:** 0 against the board's time, at both speeds. The one exception is sp_a1_intro7, 2 ticks late
  on 1 of 3 plays at each speed; the server runs 2 ticks a frame.
- **On the way** (compared every 5 s) the player is at most 1.7 units from the run on 16 demos and 2.6 to 10 on 5. In a
  few plays it was put back onto the run, up to 4 times.
- **Two ends of a run:** most touch the challenge mode flags, and `cm_timer_stop` comes with `finished=1`. The demos of
  sp_a1_intro2, sp_a1_intro7, sp_a2_catapult_intro and sp_a4_intro pass no flags, as these chambers have none: their
  board time ends at the level's exit, and so does the client's timer (engine_events.md, "A run's two ends").
- **What the player holds** is in a single player demo as in a coop one: `CPortal_Player`'s `m_hAttachedObject`, with the
  objects' places beside it ([coop.md](coop.md), "What a coop player carries, in its demo"). `demos::read_carried`
  gives the pickups, drops and paths of both, and the drive places the dropped cubes. The `CPhysicsProp` (the monster
  boxes, radios) and `CNPC_PersonalityCore` a player can hold come out too.
- **Limit:** the player is held on the run's places, so its finish says little about its cubes.
- **How found:** hidden runs on Windows (build 27196539); the last timer values and the carried objects with a scratch
  reader over the client's own demo code. The ticks above are from before the carried objects were read.
- **Confidence:** observed on Windows. The demo format is the same on Linux.

### Handing a single player run to the player

Is the player who takes over from a run where the run was, looking and moving as it did? Yes, with the velocity of the
demo itself.

- **The velocity:** the packet that gives the player's place on a server tick has their `m_vecVelocity` beside it
  (`demos::read_runner`). Placed there with that velocity and given the run's commands, our game is 0.0 units off the run
  10 ticks later (median and 90th percentile). With the velocity taken from the path it is 0.8 (median) and 2.9 off, and
  with what our game had by itself 1.0 and 2.1.
- **On the way:** with that velocity set on each tick, four runs (sp_a2_laser_chaining, sp_a2_sphere_peek,
  sp_a2_trust_fling, sp_a2_bridge_intro) finished 3, 0, 0 and 1 ticks after the demo, at normal speed and ten times it.
  Our game was 0.0 units off a tick on nearly every tick, and 5.9 once.
- **At the handover** on eight chambers (those, sp_a4_tb_intro, sp_a1_intro5, sp_a1_intro6 and sp_a2_dual_lasers) the
  view was 0.000 degrees off and the portals 0.00 units, 2.43 once.
- **In the client** (`tests/game/takeover.ps1`, the WRs of six of those chambers): every handover came on the picked tick,
  0.00 units off, with the aim within 0.1 degrees of the runner's own mouse. The splits up to there were 0.00 off, one
  0.03 (the server runs 2 ticks a frame). A key held through the handover counts at once.
  On Linux (WSL, 2026-12-23) the handovers of sp_a1_intro5 and sp_a2_trust_fling were 0.00 to 0.14 units off. With
  about four ticks a frame there, one came a frame later the second time.
- **Used by:** `recorded_partner::Replay` (`own_velocity`) in single player, for `takeover::Takeover`.
- **How found:** hidden runs on Windows, logging place, view, velocity and portals beside the demo's on each tick.
- **Confidence:** observed on Windows, the handovers on Linux too.

### A driven player on the screen

Issue #919: in the showcase, a player driven with `p2sr_test_drive` bobbed up and down and
turned in steps, and its fling in Propulsion Flings stuttered. No new signature: the frames
were read with `EngineBridge::drawn_view`, which takes the eye and the view out of
`IVEngineClient::WorldToScreenMatrix` (`view_from_matrix`, `src/engine/world/world_view.cpp`), and
compared with the server's player and the demo in `logs/test_drive_<n>.csv`.

- **The server runs two ticks a frame in single player:** the server tick goes up by 2 at
  once, every 1/30 s, so the client gets a position every two ticks. It draws its player
  between the last two, one step (two ticks) behind the newest, moving smoothly every frame.
  - The view was set only on frames where the tick moved, for the tick after, so it turned in
    30 Hz steps (the alternate frames of a 60 fps capture didn't move) and led the drawn eye by
    about four ticks.
- **The server can run one fewer command than ticks:** the player's newest command was the run's
  tick one less than the server's, for whole stretches. At a fling's 1700 u/s that one tick is
  28 units, beyond the 16-unit pull-back distance, so the player was pulled back every ten
  ticks or so.
- **A teleport isn't drawn in between:** after a pull-back or a hard sync (both teleport the
  player), the client shows the new position at once and holds it until the next one comes, so
  the drawn eye stood still for two ticks. A run that fires every few ticks (the fling) synced
  every two to four ticks, each within a unit of where the player already was.
- **The view the client draws is the one set:** apart from the game's own view punches (a portal
  shot kicks the view up about a degree and it springs back over 20 ticks) and the arrival
  elevator's sway, the drawn view matched the view set within a hundredth of a degree.
- **Used by:** `recorded_partner::Replay` (`follow`, `view`) and `TestDrive`.
- **How found:** hidden runs of the three test drives, uncapped, each frame logged; the clips
  `ghost_drive.mp4` and `partner_coop.mp4` read frame to frame (whole-picture shifts).
- **Confidence:** observed. **Status:** Windows; the frame log works the same on Linux.

### Blocking a demo's commands

Issue #548: a demo runs the console commands its recording ran (`dem_consolecmd`, see "Held
buttons after a demo"), so a demo can exec a config, rebind keys or change settings as it plays.
The client blocks them the way SourceAutoRecord's `sar_demo_blacklist` does (studied, not copied).

- **Module:** `engine.dll` (SHA-256 `49ac3268…f6df`); `engine.so` with #553.
- **Function:** the same call as "Starting a demo aligned": `CDemoFile::ReadConsoleCommand`
  (`0x100ca050`) called from the `dem_consolecmd` case of `CDemoPlayer::ReadPacket` at `0x10080e08`.
  The case hands the returned text to `Cbuf_AddText`, so the text the patched call returns is what
  runs. A line can hold several statements separated by `;`; the console splits them later, so the
  filter splits them the same way (a `;` inside quotes doesn't split) and drops the blocked ones.
- **Used by:** `src/engine/demo_player.cpp: DemoPlayer::ReadConsoleCommand` returns `""` while the
  start fix holds the commands, and otherwise passes the text through the filter set with
  `DemoPlayer::set_command_filter`; `src/features/demos/demo_commands.cpp: CommandBlock::filter`
  is that filter. No second patch: one call site, one filter.
- **Signature (Windows / Linux):** none new; it rides on `read_console_command_call`.
- **How found:** no new analysis; the case's pseudocode from "Starting a demo aligned" (evidence
  `ev_a110d51e582d`, `ev_239fc4da43ff`, `ev_73bbbdca6844`, `ev_335c51140aeb`).
- **Behaviour in game:** `tests/game/demo_commands.cfg` records a challenge mode attempt that runs
  `echo p2sr_demo_marker` and `sensitivity 7.25`, sets `sensitivity 3` and plays the demo with the
  default setting, which blocks every command. After `Playing demo from …` the log shows
  `[p2sr] demo: blocked its command` once for each of the two, and `"sensitivity" = "3"`. Run on
  Linux (#2088); the Windows run is from when the default blocked only the list.
- **Confidence:** static for the call, observed in game for the block.
- **Status:** done on Windows and Linux.
- **Risks:** a line longer than the client's 1 KiB buffer with a blocked statement in it is
  dropped whole rather than run in part; the engine's own buffer is 1 KiB, so this can't happen.

### Both robots from one demo

Issue #1418: a coop demo's track of either robot,
for the recorded partner and a speedrun.com run's demos.

- **Solo Co-op (split-screen):** both players play on one game, so the host's demo has both
  slots. Each `dem_usercmd` frame's slot byte says whose command it is (0 blue, 1 orange), and
  each packet's second command info (76 bytes after the first) holds the second player's view
  origin at +4 and angles at +16, as the first holds the first player's. The server info's slot
  is 0 of 2.
  - **Checked in game (Windows):** a hidden `ss_map mp_coop_doors` run in Practice moved both
    robots with `setpos` and `cmd2 setpos` and logged `getpos_exact` for both (scratch script,
    not committed). The attempt's demo (484 commands in each slot, 477 packets) ended with blue at
    (-9800, -1000, 416.031) and orange at (-9650, -1300, 433.000), the same as `getpos_exact`
    (orange's z 432.99997). The view origin is the feet: `getpos`, the eye, is 64 higher.
- **Online, the other robot:** the server sends each player's entity to the other with
  `portalnonlocaldata.m_vecOrigin` as an xy vector and `m_vecOrigin[2]` apart, `m_angEyeAngles[0]`
  and `[1]` (coop.md, "The player data table") and `m_fFlags`. Its moments are on each packet's
  server tick. When the entity leaves the recording player's view (a packet entities leave without
  delete), the track has a gap until it comes back; the baseline handed to a returning entity is
  passed over once its origin is known, as for the gates.
  - **Checked on board demos:** four world-record-class coop runs with both players' demos
    (Doors, Buttons, Lasers, Flings; copied out of the board archive, not committed). Orange's
    path from the host's demo against orange's own demo on the same ticks: 139 to 350 ticks each,
    the rest equal to the unit; 2, 5, 4 and 15 ticks over 16 units, all in a few ticks after a
    fast move (up to 30 units) or a portal crossing (one tick, 583 units on Lasers). A guest's own
    demo records its client's predicted view, which the server corrects a few ticks later. Moving
    the guest's ticks by one either way gives more misses, not fewer. None of these runs had a gap.
- **Ticks:** a view's moment is on the tick after its player's last command before the packet
  (`demo_moment_t::m_command_tick`, coop.md #852), an entity's on the packet's `NET_Tick`. Both
  are the server's.
- **Portals and buttons:** the robot's portals are the demo's portal changes (`demo_gates.h`) that
  it fired (`m_hFiredByPlayer`, 1 blue, 2 orange). Buttons don't say who pressed them, so each one
  going down counts for the robot nearer to it on that tick, and its coming up for the same robot.
  A cube on a floor button counts for the nearer robot too; `recorded_partner` (`outcomes_from`)
  judges those.
- **Which robot recorded:** `recording_robot` reads the server info's slot from any sign-on
  frame, and the split-screen flag from a slot-1 command. `recorded_robot` (`demo_positions.h`),
  which stops at the first sign-on frame, said none for the Solo Co-op demo above; why wasn't
  looked into (its callers read online board demos).
- **Used by:** `src/features/demo_files/demo_robot_track.cpp`; `DemoEntities::on_leave`
  (`demo_entities.h`) tells it an entity left the view.
- **Linux (#2013).** With the eight board demos in `test_demo_robot_track.cpp`, the four
  comparisons covered 139, 344, 350 and 248 ticks. They had the same counts over 16 units
  as above and no gaps. The Bridge Repulsion demo marked Blue's death at tick 681 and none
  for Orange. A Solo Co-op Buttons demo recorded on Linux gave 1,025 moments and 1,047
  commands for each robot, both ending on tick 1167.
- **Confidence:** observed on Windows and Linux with game and board demos.

### A demo's own end

Issue #1480: a run's demo list must go on only when a demo played to its end, and end on any
other stop (stopdemo, the pause menu's exit or the console's `disconnect`, a map, quit). Both
ends print `Demo playback finished` and both go through `CClientState::Disconnect`, so neither
the game state nor the demo's own tick tells them apart (a coop level's demo ends paused, its
tick short of its length). The one place only the demo's own end reaches is the `dem_stop` case
of `CDemoPlayer::ReadPacket`.

- **Module:** `engine.dll` (SHA-256 `a9c3aa41…d713f`).
- **Functions:**
  - `CDemoPlayer::ReadPacket`'s command switch: `movzx eax, cmd; add eax, -3; cmp eax, 6;
    jmp [eax*4 + 0x100811bc]`. Entry 4 (`dem_stop`, 7) is `0x1008113e`.
  - the `dem_stop` case: under `demo_debug` it prints `"%d dem_stop\n"` (`0x10356b08`), then
    loops over the split-screen slots (`[0x10433fc4]` slots `0x20` / `0x24`, first and next): a
    slot guard (`0x100689c0`, `cl_demo.cpp` line `0x4f6`), the slot's client state
    (`0x1009e9b0`: `mov eax, [0x10433fcc]; add eax, 8; ret`, no arguments) and
    `call [edx+0x40]` with `push 1`: `CClientState::Disconnect( true )`, which stops the player.
  - `CDemoPlayer::StopPlayback` (`0x100804a0`, vtable slot 16): prints `Demo playback
    finished`, closes the file and runs `quit` under `demo_quitafterplayback`; reached from
    every stop, so it can't tell them apart.
- **Signature (Windows):** `CDemoPlayer::end_call` = `00 68 ? ? ? ? 8D 4D A0 E8 ? ? ? ? E8 ? ? ? ?`,
  one match (`0x10081175`); at 14 is the `E8` of the client-state getter
  (`0x10081183`). The patched call counts the end and calls the getter.
- **Signature (Linux):** `CDemoPlayer::end_call` = `00 00 68 ? ? ? ? 56 E8 ? ? ? ? 83 C4 10 E8 ? ? ? ?`,
  one match (`0x39c074`) in `engine.so` (SHA-256 `1825b391…`); at 16 is the
  `E8` of the client-state getter (`0x39c084`, to `0x3c5960`, no arguments). Found with IDA
  (#1483): the string `"%d dem_stop\n"` (`0x75053c`) has one xref, in `CDemoPlayer::ReadPacket`
  (`0x39bf70`). Its case 7 loops over the split-screen slots as on Windows: the slot guard
  (`0x363cf0`, line `0x4f6`), the getter, then `call [edx+0x94]` with 1, `Disconnect( true )`.
- **Without a signature** the count stays 0, so a run's list stops after its first demo (fails
  closed).
- **Used by:** `src/engine/demo_player.cpp: DemoPlayer::GetBaseLocalClient` / `ends`,
  `EngineBridge::demo_ends`; `boards::DemoWatch` (a list goes on only when the count moved while
  its demo played) and `boards::PlaybackControls` (a demo that reached its end fills the bar).
- **How found:** REA (Ghidra) on `engine.dll`: the `Demo playback finished` string led to
  StopPlayback (`ev_7cffabeb5274`); its xrefs (`ev_a27fe1bfbafb`) are the vtable and the
  destructor only, so ReadPacket calls it through Disconnect. The existing
  `read_console_command_call` pattern (`ev_5d975dd7d2dd`) found ReadPacket's switch; the jump table
  read gives the `dem_stop` case; the pattern's uniqueness is `ev_7a556f0e60d9`.
- **Paused end (observed, #1480):** a coop level's demo runs `setpause nomsg` at its transition
  (AMC WR run's first demo: 5024, stop frame 5211; packets after it carry no `net_Tick`). In
  hidden runs the demo's tick stopped at the pause and the stop followed at once, so the demo
  plays to its pause: `demos::playback_ticks` takes a `setpause` with no `unpause` after it as
  the end.
- **Confidence:** static for the case and call; observed in game for the count (Windows).

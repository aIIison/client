# Front-end trims, the menu cursor and the pause menu

Task 2.6 (#16) and the menu cursor (#177). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | |
| Windows | `bin/vgui2.dll` | `912b34cc0ef0e2258cd048ca4e7701b22eef30c675dd6d7d3979ae470eeea3c7` | |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | strings; the pause menu's detour |
| Windows | `bin/vguimatsurface.dll` | `74f8f5633094a01da9321de29f1b53286147cf1e9547fbd71c4556230045bab0` | menu cursor (#177) |
| Windows | `bin/inputsystem.dll` | `8ee9c170e64a240f020b44c00072de7879b18913bbaae259574c0b9d9a79d69b` | menu cursor (#177) |
| Linux | `bin/linux32/engine.so` | `3bdd4bf75ed7e03e` (first 16) | |
| Linux | `bin/linux32/vgui2.so` | `24eeefe0a1c954d2` (first 16) | stripped |
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | build 27196539; a workshop map's end (#1904), Windows' loading cursor (#2337) |
| Windows | `bin/inputsystem.dll` | `1f7315aadc1d198ca5b5d8d142aaa130cbda6ba0d7c55a4557bc7a264e18f77c` | build 27196539; Windows' loading cursor (#2337) |
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` | the same |
| Windows | `portal2/bin/server.dll` | `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` | the same |
| Linux | `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` | the same |
| Linux | `portal2/bin/linux32/client.so` | `4fac338d52f587c0582eae527e6f1ecb000dbed19d160e75209b60bf3e603d76` | the same |
| Linux | `portal2/bin/linux32/server.so` | `ff9c09b4a49bbd6f4070e1aad97874a84315049384274341cff08ec95baaa15f` | the same |

Copies were opened with IDA (idalib); the game folder was only read. The menu cursor's
facts (#177) were read with REA (Ghidra provider) from copies in `research/rea/bin/`; where
Ghidra had no function at a vtable target, the bytes REA returned (`read_bytes`) were decoded
with Capstone. The Linux binaries weren't on the machine for #177; its Linux values are
inferred and say so below.

---

### The stock front end (`hide_stock_menu`)

- **Where it lives:** vgui's tree, read from the root (`GetPanel( 0 )`, below) in a visible run
  of the client on 2026-11-28. The top levels are `staticPanel` → `GameUI Background Panel`,
  `GameUI Panel` (→ `BugUIPanel`, `CBaseModPanel`, `GameConsole`), `staticClientDLLPanel`,
  `Engine Tools`, and others. `CBaseModPanel` is the parent of every stock front-end window:
  the start screen, the main menu with its workshop and puzzle-maker buttons, the footer
  (`FooterPanel`) and the start-up `LoadingProgress`. `GameUI Background Panel` sits next to
  `GameUI Panel` and is visible at the menu.
- **How it is hidden:** `HideStockMenu` finds both panels by name in the top two levels (once,
  retried about once a second until both exist), then hides them with
  `IPanel::SetVisible( false )` while no map is loaded or loading. It checks `IsVisible` every
  frame and hides them again if the stock code shows them. When a map runs it shows them
  again, so the stock pause menu works. With the game's UI up and no window open they still draw
  the game's logo (seen in a hidden run on 2026-12-28), so they are hidden behind the client's
  pause menu and the screens opened from it too: `PauseTakeover` says when the UI came up without
  the stock menu. A load is decided when it starts, through the load hooks
  (below). When the client's loading screen covers the load the panels are left as they are
  until it closes: it draws over everything, and hiding them at the start of a load in a map
  stalled the game in that load's first repaint, with DXVK waiting on the GPU (seen in three
  runs; never with them left shown). Otherwise they are shown at once, so the stock loading
  screen draws. Frames stop while the engine loads, so waiting for a frame to show them left
  the last menu frame on screen for the whole load (#172). Hiding the parent covers
  every stock front-end window, including the workshop buttons #71 hid one by one, so that
  trim is gone (`docs/decisions.md`, "Replace the stock front end"), and so is its
  `hide_workshop` feature row (#234).
- **Status:** verified in the game on Windows and Linux. On Linux (native Portal 2 in WSL,
  hidden on Xvfb) the trim logged `found the stock front end` and the game kept running. On
  Windows the trim found both panels 8 s after launch,
  and `SetVisible( false )` ran once per panel, after which `IsVisible` read 0 for the rest of
  the run. The client's own menu drew as before. After a map ends they are hidden again at the
  menu (see "Start-up to menu and returning to it" below).

### The menu's background movie (`-nomenuvid`)

- **What it is:** Portal 2's menu background is a Bink movie, not a map:
  `portal2/media/menu_act01.bik` to `menu_act05.bik`.
- **Module:** `client.dll` (`1b22a500…`), the background movie's start at `0x102fbbb0` (our
  name `InitBackgroundMovie`, from what it does; it is the only reference to the string
  `-nomenuvid`, `0x107d8eac`, at `0x102fbbdb`). It returns at once when the movie already
  failed (`+0x318`) or `+0x4a8` is set. Otherwise, unless the command line has `-nomenuvid`,
  it frees the old movie, gets the new one's name (`0x102fb3b0`), logs
  `Load Background Movie - %s` and opens it as `VideoBIKMaterial_Background`, looped unless
  it is `menu_act05`. With `-nomenuvid` it sets the failed flag `+0x318` and returns, so every
  later call returns at its first check. Its three callers are `0x102fd0d0`, `0x102fddc0` and
  `OpenWindow` (`0x102fefa0`), so the menu windows opened on returning from a map go through
  the same check: the movie doesn't start then either.
- **Evidence (REA, Ghidra 12.1.2):** `search_strings` `nomenuvid` (`ev_b77a61c4633e`),
  `xrefs` of the string (`ev_08678f5cd1c8`), `procedure_pseudo_code` of `0x102fbbb0`
  (`ev_1bab1b76ce61`), `procedure_callers` (`ev_e70dbcdcaa66`).
- **How it is skipped:** the boot step adds `-nomenuvid` to the game's command line with
  `-novid` and `-vulkan` (`boot::default_switches`), unless the player already set it. It is
  the game's own switch; nothing is patched.
- **Signature:** none; a launch switch. The strings `-nomenuvid`, `Load Background Movie - %s`,
  `VideoBIKMaterial_Background` and `menu_act05` are each in the shipped `client.dll` once.
- **Evidence:** a visible vanilla run under a breakpoint tracer (2026-11-28): with the menu up
  for 90 s, neither the engine's `map_background` handler (`0x1019c570`) nor
  `GetMainMenuBackgroundName` (`0x1007a710`) ran, so no background map is loaded.
- **Start-up time:** three visible vanilla runs each, alternating, to the end of the client
  DLL's start-up (`C_GameInstructor::ReadSaveData` in the console, 1 s resolution): without
  `-nomenuvid` 7.4, 7.7 and 7.2 s; with it 8.1, 7.4 and 7.9 s. No measurable start-up
  difference. What it saves is the movie's decoding behind the client's menu while the menu
  is up.

### Start-up to menu and returning to it (#16)

- **The check:** `tests/game/frontend_trims.cfg`, a hidden test game (`scripts/game_test.ps1`,
  Windows, 2026-12-01). It waits at the menu, loads `sp_a1_intro3`, disconnects back to the
  menu and waits there again, with `p2sr_status` and a captured frame at each menu.
- **No background, either time:** the console shows one map load in the whole run
  (`Host_NewGame on map sp_a1_intro3`), no `map_background`, no `Load Background Movie` and no
  `menu_act` movie. `p2sr_status` shows `hide_stock_menu 1 active` at both menus, and both
  captured frames show the client's main menu with no stock window. The stock front end was
  found 8 s after launch and stayed hidden after the map ended.
- **Start-up time:** from the boot step's first log line (`p2sr.exe … starting`) to the
  script's first step, which runs at the first frame with the client's menu up (both in
  `logs/p2sr.log`). One run each, the trims off first, then on:
  - off (a local build without `-nomenuvid`, and `hide_stock_menu` turned off): 13.9 s;
  - on (as shipped): 8.0 s.

  The whole difference lies between `server.dll` loading and the first frame (12.9 s against
  6.8 s), where the stock front end opens its first windows. A hidden game never shows the
  stock main menu, and one run each can't tell the movie's share from noise; the three visible
  vanilla runs each above found no start-up difference from `-nomenuvid`. `hide_stock_menu`
  only hides panels once they exist, so it doesn't change the start-up time.
- **Linux (#379):** the same test, a hidden Linux game (native Portal 2 under WSL, a virtual X
  display, `-ip 127.0.0.1`, 2026-12-01; the `.cfg` run directly, since that machine has no
  `pwsh`).
  - It passed with one map load in the whole run (`Host_NewGame on map sp_a1_intro3`), no
    `map_background`, `background0`, `Load Background Movie` or `menu_act` line, and
    `hide_stock_menu 1 active` at both menus. Both captured frames show the client's main
    menu with no stock window. The stock front end was found as on Windows.
  - The boot step passes `-nomenuvid -vulkan` in front of the game's own arguments (its
    `starting:` line in `logs/p2sr.log`).
  - **Start-up time**, the same span as on Windows (the boot step's first line to the first
    step after the first frame), one run each:
    - off (a local build without `-nomenuvid`, `p2sr_feature hide_stock_menu 0` first): 5.7 s
      (`19:18:58.912` to `19:19:04.655`);
    - on (as shipped): 5.7 s (`19:15:52.414` to `19:15:58.105`).

    No difference. A hidden Linux game doesn't open the stock front end's first windows the
    way the Windows one did between `server.dll` and the first frame, so there is nothing for
    the trims to save there; the movie isn't decoded behind the client's menu either way.

### `IEngineVGui::GetPanel`

- **Declared in:** `src/source_sdk/engine/engine_vgui.h`.
- **Module:** `engine.dll`, `VEngineVGui001`: registered at `0x1033a570`, object
  `0x10443ea8`, vtable `0x1039d454`.
- **Function:** slot 1 (`0x10216b20`) is `GetPanel( type )`. It calls `0x10216a80`, a switch
  over the panel type that returns one of the engine's panels, then returns that panel's
  `VPANEL` handle. Type 0 is the default case, the root panel.
- **Signature (Windows):** n/a, vtable slot 1, panel type 0.
- **Signature (Linux):** slot 2, panel type 0. `engine.so` registers `VEngineVGui001` in
  `sub_266A50` with the object at `0xC3A780`, whose constructor `sub_58B400` stores the vtable
  `0x7C1938`. Entries 0 and 1 are the destructor pair GCC emits, and entry 2 (`sub_58A920`) is
  the same switch over the panel type, with the root as the default case.
- **Evidence:** IDA disassembly and decompilation of the registration, the vtable and both
  functions. In the game: `GetPanel( 0 )` returned the root, and a walk from it reached
  1376 panels, among them `staticPanel`, `GameUI Panel`, `GameConsole` and
  `CBaseModPanel`.
- **Status:** verified in the game.

### The load hooks: `IEngineVGui::OnLevelLoadingStarted`, `OnLevelLoadingFinished` and `UpdateProgressBar`

- **Declared in:** `src/source_sdk/engine/engine_vgui.h`.
- **Module:** `engine.dll` (`49ac3268…`), the same `VEngineVGui001` object and vtable
  (`0x1039d454`) as `GetPanel` above.
- **Function:**
  - 21 (`0x10218600`) is `OnLevelLoadingStarted( const char* level, bool local_server )`.
    `SCR_BeginLoadingPlaque` (`0x100eacd0`) calls it, on the main thread, before the load
    runs. It hands the level and whether the server is in this process to GameUI and starts
    the progress at stage 0.
  - 22 (`0x10216db0`) is `OnLevelLoadingFinished( )`. `SCR_EndLoadingPlaque` (`0x100ea760`)
    reaches it once the load is done, through slot 31, whose wrapper calls 22.
  - 26 (`0x10217960`) is `UpdateProgressBar( stage )`. The stage is an engine enum, 0 to 26.
    It looks the stage up in one of two tables of `{ stage, percent }` pairs:
    `0x10443c30` for a local server and `0x10443d90` for a client joining another one,
    where connecting (stage 3) comes after stages 12 to 17. It passes the fraction to GameUI,
    and when GameUI says the bar moved it repaints through `0x10216f10`, which calls the
    screen update `0x10127ae0` and presents. `loading::stage_percent` uses the same two
    tables.
- **Why these and not frames:** while the plaque is up, `SCR_UpdateScreen` (`0x100ea960`)
  takes its loading branch, and the load itself is one call on the main thread, so the
  client's `FrameStageNotify` frames don't run between the start and the finish. Slot 26 is
  the only engine call the load makes regularly, and each of its repaints presents, so the
  client's UI is drawn at the same moments the stock loading screen is.
- **Signature (Windows):** n/a, vtable slots 21, 22 and 26.
- **Signature (Linux):** 22, 23 and 27, one later for GCC's destructor pair, as `GetPanel`
  is. **Read from `engine.so`** (`3bdd4bf7…`, #187): `sub_58B400` stores the vtable
  `0x7c1938`, and its entries are:
  - 22 (`0x58af30`): the start. It takes the level and a flag, hands the level to GameUI
    (its slot 10, `+40`), starts the plaque time, and picks one of two progress tables by
    the flag (`0x9d49c0`, or `0x9d4ae0` with it set), the same two tables as on Windows.
  - 23 (`0x58a590`): the finish. It tells GameUI the load finished (its slot 11, `+44`) and
    clears the stage at `+164`.
  - 27 (`0x58bac0`): the progress update. It takes one integer, runs on the main thread
    only, repaints when the stage changed or 50 ms passed since the last one, looks the
    stage up in the chosen table (end marker 26), and stores it at `+164`.

  Both functions read `fs_report_sync_opens` around the load, as the Windows ones do. The
  entries were read and decompiled in IDA (idalib) on a copy: REA's Ghidra provider on this
  host reads only PE files. In the game (WSL, 2026-12-23) `tests/game/loading.cfg` passes:
  no frame of its five loads with it was shown uncovered, and `sp_a1_intro3` started
  on tick 68 and its timer on tick 66 with the screen on and off.
- **How found:** the vtable read from the object above; its entries decompiled in a batch;
  the plaque functions found from the `SCR_BeginLoadingPlaque` and end-plaque strings and
  their references; the stage tables read as bytes and matched to slot 26's lookups.
- **Evidence:** `ev_73a446009c92` and `ev_ad61fdab958c` (vtable), `ev_10b24edb415b` (the
  entries decompiled), `ev_f3031ab77c77` (slot 21), `ev_a166698f07ad` (slot 22),
  `ev_0a39f3c8d0fc` (slot 26), `ev_aa897a91cb92` and `ev_5313e2f0b973` (the repaint),
  `ev_62a155a9bc3b`, `ev_4c8f4265708f`, `ev_6910f5b5fed5` (plaque strings and references),
  `ev_475682b19bbc` (begin plaque), `ev_8fddb0e78b34` (end plaque), `ev_bfbe720d2344`
  (`SCR_UpdateScreen`), `ev_485e88413c61` (the stage tables). REA (Ghidra provider); bundle
  `research/rea/load-hooks-engine-windows.json`.
- **Used by:** `src/frontend/load_hooks.cpp`, which swaps the three slots at the first frame
  and hands each call to listeners: the client's loading screen and `hide_stock_menu`, then
  to the engine, so each slot is swapped once. The loading screen also presents
  itself from the progress calls, on the game thread where the engine's repaint presents
  ([loading_thread.md](loading_thread.md), #312). `p2sr_status` shows
  `load hooks: hooked`, `waiting for the engine` or why they are unavailable.
- **Status:** Windows verified in the game: a map from the menu logged `the stock front end
  was hidden` at its start (the cause of #172) and presented 16 times during a 4 s load.
  Linux: the slots read in `engine.so` (above), and `p2sr_status` shows `load hooks: hooked` in the game.
- **Risks:** a game update that reorders `IEngineVGui`. If the interface or a slot is missing,
  nothing is swapped, the loading screen stays off and `hide_stock_menu` falls back to frames.

### `IPanel` (`VGUI_Panel009`): `SetVisible`, `IsVisible`, `GetChildCount`, `GetChild` and `GetName`

- **Declared in:** `src/source_sdk/vgui/panel.h`.
- **Module:** `vgui2.dll`, `VGUI_Panel009`: registered at `0x1003b7c0`, object
  `0x1004e438`, vtable `0x1004104c`.
- **Function:** each `IPanel` slot is a wrapper taking `( VPANEL panel, ... )` that calls the
  panel's own `VPanel` method. `VPanel`'s vtable is `0x10040f7c`, found through its RTTI
  (`.?AVVPanel@vgui@@`).
  - 14 → `VPanel +92`: `SetVisible( bool )` flips bit 0 of `+74` and notifies vgui.
  - 15 → `+100`: `IsVisible`, returns bit 0 of `+74`.
  - 16 → `+108`: `SetParent`, which stores the parent at `+24` and adds the child. It is
    not used, but it fixes the order.
  - 17 → `+112`: `GetChildCount`, returns the child vector's count.
  - 18 → `+116`: `GetChild( index )`, indexes the child vector.
  - 36 and 37 → `+140` and `+144`: the client panel's `GetName` and `GetClassName`.

  This is two slots later than the Source SDK 2013 order: Portal 2's `IPanel` has extra
  methods early on (slot 13 takes four values, as `SetInset` does).
- **Signature (Windows):** n/a, vtable slots.
- **Signature (Linux):** 15, 16, 18, 19 and 37: one later than on Windows. `vgui2.so`
  registers `VGUI_Panel009` in `sub_10750` with the object at `0x7E9B8` and its vtable at
  `0x5AE8C`. Entries 0 and 1 are the destructor pair, so the wrappers follow one slot later:
  - 15 (`sub_2AFA0`) calls the `VPanel`'s `+96` with the bool;
  - 16 (`sub_2AFE0`) `+104`;
  - 18 (`sub_2B050`) `+116`;
  - 19 (`sub_2B060`) `+120` with the index;
  - 37 (`sub_2B140`) `+144`.

  Those are Windows' `VPanel` offsets plus 4: `VPanel` has the destructor pair too.
- **Evidence:** IDA decompilation of the wrappers and the `VPanel` methods. In the game: the
  walk read names, visibility and child counts that match the game's panels, for example
  `GameUI Panel vis=1 kids=3`, `GameConsole vis=0 kids=15` and `ConsoleEntry vis=1 kids=0`.
- **Status:** verified in the game, `SetVisible` included (`hide_stock_menu` above).

### The start screen

A hidden test copy stays on the start screen (`BaseModUI::CAttractScreen`, the picture with
loading dots): even after `gameui_activate`, `CBaseModPanel` has no main menu window. The
attract screen holds a callback for Steam's `UserStatsReceived_t` (by its RTTI name), so it
probably waits for the player's stats before it moves on. That is an inference, not traced
code.
A visible copy started without being activated (the only way an agent may start one) gets no
further than `CBaseModPanel`'s start-up `LoadingProgress` either: in 60 s it never opened the
start screen or the main menu window. So the stock main menu itself was never on screen in a
test run; hiding its parent covers it whenever it opens.

---

### The menu cursor (`menu_cursor`, #177)

- **Problem:** the OS cursor didn't show in the client's menus, on either OS.
- **How Portal 2 decides the cursor:** through the input system's **input context stack**,
  `IInputStackSystem` (`InputStackSystemVersion001`, `inputsystem.dll`). Each context holds a
  cursor icon, whether the cursor is visible, whether the mouse is captured, and whether the
  context is enabled. After every change the stack walks from the top down to the first
  enabled context and applies its cursor icon (none when hidden) and its mouse capture
  (`inputsystem.dll` `0x100010b0`).
  - `engine.dll` pushes the game window's context while it starts, with the mouse captured
    and the cursor hidden (`0x101fd063`: push, `SetMouseCapture( ctx, true )`,
    `SetCursorVisible( ctx, false )`), and pushes two vgui contexts in its vgui start-up
    (`0x10219b79`), the first disabled. Its vgui shutdown pops two (`0x10217885`), and the
    window's teardown pops one (`0x101fd0a9`). No other push or pop goes through the
    interface's global (`0x106d4624`, 11 references, all read).
  - The mat surface gets its context from the engine (`ISurface` slot 170, `0x100044f0`,
    stores it at `+0x2b8`). `CMatSystemSurface::CalculateMouseVisible` (slot 95,
    `0x10006660`) walks the vgui popups; when a visible one takes mouse input it enables the
    surface's context, unlocks the vgui cursor and shows the arrow, otherwise it disables the
    context, sets the vgui cursor to none (slot 55) and locks it (slot 65).
- **Cause:** `hide_stock_menu` hides `CBaseModPanel` and the `GameUI Background Panel` at the
  menu, so no vgui popup wants the mouse, the surface's context is disabled, and the topmost
  enabled context is the game window's: cursor hidden, mouse captured. The client's RmlUi
  screens get mouse input through `os/window_*`, but nothing asked the game for a cursor.
- **Why not `ISurface::SetCursorAlwaysVisible`:** Portal 2's surface has no such switch. Its
  cursor select (`0x10003850`, called by `SetCursor`) returns at once while the vgui cursor is
  locked and only knows cursors 0 to 15 (a jump table; 16 and up are looked up as custom
  cursors), so the SDK 2013 `dc_alwaysvisible_push` route doesn't exist. Calling the surface's
  `UnlockCursor` / `SetCursor` ourselves would be undone by `CalculateMouseVisible` on the next
  frame.
- **Fix:** `MenuCursor` pushes one context of its own the first time a client screen opens.
  The game pushed all of its own while starting, before any client screen, so ours is the
  topmost. A new context starts enabled with the arrow cursor (standard cursor 1, the same
  handle vgui uses for its arrow) and no capture; `MenuCursor` sets it visible, not capturing
  and disabled at once. While `UiBackend::wants_input( )` (any screen open) it is enabled and
  wins, so the cursor shows and the mouse is free; when the last screen closes it is disabled
  and the stack falls back to the game's contexts exactly as before, so mouse look in a level
  is untouched. Per frame it only compares two bools; the input system is called on a change.
  It is never popped: `PopInputContext` takes no handle and pops the top, which may not be
  ours, and at shutdown the input system may already be gone.
- **Used by:** `src/frontend/menu_cursor.cpp` (#177), installed by `Client`. `p2sr_status`
  shows `menu cursor: shown for a client screen`, `the game's`, or `unavailable, <why>`, and
  each change logs `[p2sr] menu cursor: shown` or `[p2sr] menu cursor: back to the game`.
- **Handing the mouse back (#1080):** the game's mouse look doesn't know the cursor was free: it
  counted the cursor's distance from the window's centre as turning and applied it once the
  mouse came back, so the view snapped on close. `MenuCursor` now runs the client's
  `IN_ClearStates` (slot 18, which resets the accumulated mouse movement and
  recentres the cursor while the mouse is active, `docs/re/savestates.md`) every time it enables
  or disables its context, so every screen that takes the cursor gets it. A hidden run
  (`tests/game/menu_cursor_view.cfg`) logs equal angles around the trigger editor; its test
  mode sets `cl_mouseenable 0`, so the snap itself needs a hand test.

#### Windows' own loading cursor (#2337)

- **Problem:** the cursor could show over the startup film, and in the menu it could stay the loading cursor for good.
- **The film shares the game's cursor.** Its window belongs to the game's, and Windows joins the input of a window and its
  owner, also across processes: they have one cursor and one `ShowCursor` count. The game sets its arrow while it starts, so
  a film without a cursor of its own had the game's. `ShowCursor( FALSE )` in the film hides it whatever is set. The count
  is back at 0 for the game when they part. The engine's own `ShowCursor` calls (`engine.dll` `0x101fe420`, the start-up
  videos) are a 0 and a 1, so they don't undo it.
- **When two inputs part, Windows gives each the loading cursor.** That happens when the film ends, and whenever another
  program (an overlay, a launcher) attached to the game's input for a moment (`AttachThreadInput`). Tried with two small
  programs, without the game.
- **Why it stayed:** Windows asks a window for its cursor whenever the mouse moves over it (`WM_SETCURSOR`), and takes the
  window class's when the window doesn't answer. The game's class (`Valve001`, registered in `engine.dll` `0x101fe0b0`) has
  none. The input system calls `SetCursor` in one place (`inputsystem.dll` `0x100019f0`, the vtable entry at `0x10018444`),
  which stores the cursor in `m_hCursor` (`+0x3e60`) and runs only when the input context stack changes.
- **Fix:** the game's window answers `WM_SETCURSOR` over its client area with the input system's `m_hCursor`
  (`os::keep_window_cursor`, from the first client screen on), so the game's own cursor is back with the next move of the
  mouse, and null still hides it in a level. When the film ends, it sends the game's window that message itself.
- **Check:** `tests/game/startup_cursor.ps1`. `p2sr_status` says which cursor Windows has for the game ("Windows: arrow"). It
  can't be read from outside: a program that attaches to the window to look takes the cursor away by that.

#### The menu cursor on Linux (#2010)

Read in `inputsystem.so` (`68637105…`), `launcher.so` (`279807f4…`) and `vguimatsurface.so` (`b1eee93d…`), and
logged in the running game.

- **The stack reaches nothing there.** Its recompute (`inputsystem.so` `0xffe0`) calls the input system's slots 44
  (the icon), 46 (capture) and 47 (let go), and all three are empty functions (`0x10710`, `0x10710`, `0x10760`).
  So the context of `MenuCursor` was on top, and SDL never heard of it.
- **What decides instead:** the launcher's SDL manager (`CSDLMgr`, vtable `0x49a24`) keeps whether the cursor is
  visible (`+0x14`). Slot 33 (`0x367f0`) only stores it. After every frame it draws, the engine calls slot 36
  (`0x36b70`), which gives SDL the state each time: visible is no window grab, relative mode off and
  `SDL_ShowCursor( 1 )`; hidden is the grab, relative mode with `m_rawinput` 1, and `SDL_ShowCursor( 0 )`. An SDL call of
  ours would last one frame.
- **Why it was missing:** only the surface calls slot 33 (`vguimatsurface.so` `0x69c90`), and only when its own cursor
  changes. With the stock main menu hidden no vgui popup wants the mouse, so the state stayed at hidden. In a level's
  pause menu the stock one is open under ours, and the cursor showed.
- **Fix:** when a client screen opens, and in each frame while one is open, `MenuCursor` calls the input system's
  slot 50 (`0x104d0`), which calls slot 33 with 1. That stores two bytes. The repeat is for a stock menu that closes
  under a client screen. When the last client screen closes, it asks the surface's slot 56 (`0x6a760`, whether its
  cursor isn't "none") and calls slot 49 (`0x104b0`, slot 33 with 0) unless a stock menu wants the cursor: the
  surface wouldn't say it again.
- **Never pass the stack's icon on:** the input system's table of standard cursors is empty on Linux, and the
  launcher's slot 34 takes a null cursor as "hide".
- **Why no test saw it:** hidden runs start the game with `-nomousegrab`, and slot 36 then returns before its SDL calls.
  `game_test.ps1 -HoldMouse` leaves it out.
- **Check:** `tests/game/menu_cursor.ps1` reads what SDL says from `p2sr_status` ("SDL: visible, mouse free"). In the same
  run the X server's own cursor (`XFixesGetCursorImage`) was the 24x24 `left_ptr` in each menu and empty in the level.

##### `ISurface::IsCursorVisible` (slot 56), `IInputSystem::HideCursor` (49) and `ShowCursor` (50)

- **Declared in:** `src/source_sdk/vgui/surface.h` and `src/source_sdk/inputsystem/input_system.h`.
- **Module:** `vguimatsurface.so` (`VGUI_Surface031`) and `inputsystem.so` (`InputSystemVersion001`), Linux only. The
  names of 49 and 50 are ours.
- **Used by:** `src/frontend/menu_cursor.cpp`.
- **Signature:** n/a, vtable slots.
- **Risks:** an update that moves the slots. Without one of the two interfaces the menu cursor is unavailable, and
  `p2sr_status` says why.

#### `IInputStackSystem`: `PushInputContext`, `EnableInputContext`, `SetCursorVisible` and `SetMouseCapture`

- **Declared in:** `src/source_sdk/inputsystem/input_stack.h`.
- **Module:** `inputsystem.dll`; Linux `inputsystem.so`.
- **Function:** `CInputStackSystem`, registered as `InputStackSystemVersion001` (string
  `0x1001830c`, registration `0x10016d40` with the factory `0x10001000`, which returns the
  object `0x1001e01c`; its vtable `0x100182cc` has 16 entries). Slots 0 to 7 are `IAppSystem`.
  - 8 `PushInputContext( )` (`0x10001230`): allocates an 8-byte context, sets its icon to the
    input system's standard cursor 1, enabled and visible to 1 (`mov word [edi+4], 0x101`) and
    capture to 0, appends it to the stack and updates the cursor; returns the context.
  - 9 `PopInputContext( )` (`0x10001160`): frees the **top** context; no argument.
  - 10 `EnableInputContext( ctx, bool )` (`0x10001190`): when disabling, clears its capture
    first (slot 13); stores `+4` and updates.
  - 11 `SetCursorVisible( ctx, bool )` (`0x100011d0`): `+5`, then updates.
  - 12 `SetCursorIcon( ctx, cursor )` (`0x100011f0`): `+0`, then updates.
  - 13 `SetMouseCapture( ctx, bool )` (`0x10001210`): `+6`, then updates.
  - 14 `SetCursorPosition( ctx, x, y )` (`0x10001020`), only when the context is the topmost
    enabled one (slot 15, `0x10001070`).

  The names are ours, from what each one does. The order matches the callers:
  `vguimatsurface.dll` calls slot 10 with its context and whether it needs the mouse, 12 with
  a cursor handle, 13 from `EnableMouseCapture` (slot 91), 14 with a position; `engine.dll`
  calls 8, 9, 10, 11 and 13 as above.
- **Signature (Windows):** n/a, the interface string and vtable slots.
- **Signature (Linux):** the same slots: `IAppSystem` has no virtual destructor, so GCC adds
  no destructor pair (as for `VMaterialSystem080`, whose Windows slots the bridge uses on
  Linux). **Read from `bin/linux32/inputsystem.so`** (`68637105…`, #179): the
  initializer `0xda70` registers `InputStackSystemVersion001` with its factory `0xfea0`, for
  the global object `0x514a4`, whose vtable is `0x37358` (16 entries). Its entries are:
  - 8 (`0x101f0`): push. It allocates an 8-byte context with enabled and cursor visible on
    (`+4`, `+5`) and capture off (`+6`), puts it on top of the stack and recomputes.
  - 10 (`0x10160`): enable (`+4`). Turning a context off also turns its capture off, through
    slot 13 (`+52` in the vtable).
  - 11 (`0x10080`): cursor visible (`+5`).
  - 13 (`0x100e0`): mouse capture (`+6`).

  All four end in the same recompute (`0xffe0`), as on Windows. Read and decompiled in IDA
  (idalib) on a copy: REA's Ghidra provider on this host reads only PE files. What the
  recompute calls does nothing on Linux (above).
- **How found:** in `vguimatsurface.dll`, `VGUI_Surface031`'s factory gives the surface
  object and its constructor the vtable (`0x100c4ed4`); `CalculateMouseVisible` was matched by
  its popup walk and its calls to slots 55, 64 and 65; its end calls slot 10 of the global
  `0x10157484` with the surface's context, and the surface's interface table pairs that global
  with `InputStackSystemVersion001` (`0x10137538`). In `inputsystem.dll`: that string's
  registration, factory, object and vtable, then each entry decoded. In `engine.dll`: the
  string's interface-table entry gives the global `0x106d4624`, and all its references were
  read.
- **Evidence:** `vguimatsurface.dll`: `ev_149598c798c0` (string), `ev_fa938a3dac35` (xrefs),
  `ev_518ab1275b72` (registration), `ev_5e3e790f26fa` (factory), `ev_aafe948eabb3`
  (constructor), `ev_597584c65c5f` (vtable), `ev_dd2dc8f052ed` (slots 56, 64, 65),
  `ev_a2dfe81022f6` (`CalculateMouseVisible`), `ev_0913cf051831` (cursor helpers),
  `ev_befc55637aaf` (cursor select), `ev_b7d1144d9f3f` and `ev_f0dec6f5fe06` (interface table),
  `ev_a3ea63e7d4fa` (slot 170), `ev_0d4c770bfd2a` (slot 91). `inputsystem.dll`:
  `ev_1db428d03e6a` (strings), `ev_ece39b1fe0a2` (xrefs), `ev_1abe8cf24e71` (registration),
  `ev_6cd300b589eb` (factory), `ev_ff59b5fd78dd` (object), `ev_dd14172ac928` (vtable),
  `ev_825488e04dd3` (slots 8 to 15). `engine.dll`: `ev_90064bfac2e3` (string),
  `ev_b4aaf4ff8357` and `ev_7be4e970b91b` (interface table), `ev_203d951a9516` (references),
  `ev_264c57c71225`, `ev_25a43d75a3bc`, `ev_94c03fe7425a`, `ev_adff3093dcaf` (the pushes and
  pops).
- **Confidence:** observed on Windows and on Linux (statically).
- **Status:** Windows verified statically; not yet seen in the game (the maintainer checks by
  hand, #177). Linux's stack slots were verified statically (#179). In the Linux game,
  `tests/game/menu_cursor.ps1` confirmed that SDL showed the cursor and released the mouse in
  the main menu, pause menu and trigger editor, then hid it and held the mouse in the level
  (#2010, #2013). The stack alone cannot change SDL's cursor, as described above.
- **Risks:** a game update that reorders `IInputStackSystem`, or a context the game pushes
  after start-up (it would sit above ours and win while enabled). Without the interface the
  cursor stays the game's and `p2sr_status` says why; it never crashes the game.

#### Keys let go: `IInputSystem` in `src/source_sdk/inputsystem/input_system.h`, `PollInputState` (12), `GetEventCount` (19), `GetEventData` (20)

- **Module:** `inputsystem.dll`; Linux `inputsystem.so` (hashes in [fixes.md](fixes.md)).
- **Function:** `InputSystemVersion001`'s object, vtable `0x10018394` (its constructor and factory
  are in fixes.md, "no_focus_sleep"). Slots 19 (`0x10001c20`) and 20 (`0x10001c70`) return `+0x3650`
  and `+0x3644`: the count and data of the events the last `PollInputState` (slot 12, `0x10003540`)
  moved into the current state (`+0x1ffc`). The function that adds an event (`0x10002050`) writes
  five ints: type, tick and three of data. A key's release (`0x100021b0`) passes its type first and
  its engine code third. The slot order and type 1 for a release are the public Source SDK's
  (`iinputsystem.h`, `InputEnums.h`).
- **Not used:** slots 14 to 16 (key down, pressed and released tick). A tap between two reads, or a
  wheel notch, never shows as down, and the read copies only the first key's ticks: a game run saw
  K's released tick stay 0.
- **Used by:** `src/engine/bridge/key_releases.cpp` (`KeyReleases`), which replaces slot 12 and reads the events
  after each call, for `game_options::release_key` (#710) and, presses (types 0 and 2) too, for the
  Run mode demo's record of which key ran which Action commands (#1342). Reading them once a frame isn't enough: the
  game polls more often than it draws, and a game run missed every other tap.
- **Why:** `engine.so` `0x49ba80` runs a key's bind (its release format `-%s %i\n` is `0x7a12b0`,
  one reference; `engine.dll` has the same two formats side by side). A bind that starts with `+`
  is sent with the key's code after it, and again with `-` for its first character when the key
  goes up. Any other bind does nothing on a release. So `+jump; +use` sends `-jump; +use 65`, and
  the use stays held.
- **Signature (Windows):** n/a, the interface string and a vtable slot.
- **Signature (Linux):** the same slots. The vtable is `0x37638`; entries 19 (`0x10690`) and
  20 (`0x106a0`) return `+0x3654` and `+0x3648`.
- **Matches:** n/a (a slot, not a scan).
- **How found:** the vtables' entries read and decoded from the shipped files; IDA (idalib) for the
  engine's function.
- **Evidence:** the bytes above, from the hashed binaries.
- **Confidence:** observed, and confirmed in the game on Windows (`tests/game/key_combo.cfg`).
- **Status:** Windows verified in the game; Linux `observed` (static).
- **Risks:** a game update that reorders `IInputSystem`. Install checks that slot 12 and
  its target are inside the module; it can't tell the order is the same.

### The pause menu (task 3.14, #139)

Binaries as in the table above (`engine.dll` `49ac3268…`, `client.dll` `1b22a500…`), copies in
`research/rea/bin/`. Linux (#160): `bin/linux32/client.so` (`9dd3792c3a12eeb9`, first 16) and
`engine.so` as in the table above, opened in IDA 9 (idalib); REA's Ghidra provider reads only PE
files on this host.

#### How Esc pauses the game (the stock path the takeover keeps)

- **Module:** `engine.dll`, `VEngineVGui001` (`CEngineVGui`, object `0x10443ea8`, vtable
  `0x1039d454`). Slots read from the vtable: 0 destructor `0x10218860`, 1 `GetPanel`
  `0x10216b20`, 2 `IsGameUIVisible` `0x10216d50`, 3 `ActivateGameUI` `0x102178d0`, 10 the
  key filter `0x10217fd0`, 15 `HideGameUI` `0x10216b70`.
- **The key filter (slot 10):** for a key press of `0x46` (Esc) or `0x14d` (the controller's
  start button), when the GameUI isn't visible it queues the console command
  `gameui_activate`; when it is visible and a level is loaded (`IVEngineClient` `+0xd0`, the
  level name, isn't empty) it queues `gameui_hide`. So Esc and start are exactly those two
  commands, and a test script can run them.
- **`gameui_activate` and `gameui_hide`:** registered as ConCommands at `0x1033a340` and
  `0x1033a310`; their callbacks `0x102173c0` and `0x102173b0` are three instructions each that
  jump through the `VEngineVGui001` vtable at `+0x0c` (`ActivateGameUI`) and `+0x3c`
  (`HideGameUI`).
- **`ActivateGameUI`:** shows the GameUI panels (`+0x68`, `+0x6c`), hides the client's panel
  (`+0x60`), releases the mouse to vgui, and tail-jumps to `IGameUI` slot 6 (`+0x18`), the
  GameUI's `OnGameUIActivated` in `client.dll`. The engine doesn't pause here.
- **`HideGameUI`:** returns at once, hiding nothing, while bit `0x4` of `+0xc4` is set.
  Otherwise, if the game is paused and a level runs, it queues `unpause`; then, unless
  `IVEngineClient` `+0x168` says otherwise, it hides the GameUI panels again, shows the client's
  panel and calls `IGameUI` slot 7 (`+0x1c`), `OnGameUIHidden`. Its last step can queue
  `setpause nomsg` again when an object at `+0x88` asks for it.
- **Other `gameui_activate` sources:** the string has two more references besides the key
  filter and the registration. `0x101fc920` handles the input system's events and queues
  `gameui_activate` for event `0xd5` with value 1; `0x1009f8e0` queues it when a flag it stores
  at `+0xd6` turns on. Both only do so while the GameUI is hidden (slot 2 returns false) and a
  level is signed on. So the engine itself can bring the GameUI, and the pause, back right after
  a hide; the hidden, unfocused game of a test run does (see the status below).
- **`CGameUI::OnGameUIActivated`** (`client.dll` `0x102dfd10`, named by its VPROF string
  `CGameUI::OnGameUIActivated`): sets its activated flag, locks the UI to the active
  split-screen slot when it wasn't active, sends `setpause nomsg` through
  `IVEngineClient::ClientCmd_Unrestricted` (`+0x1b0`), and, unless the level state checks that
  follow return first (`+0xd0`, the level name, and `+0x168`), ends with a tail jump to
  `CBaseModPanel::OnGameUIActivated` at `0x102dfe0f`. This is the pause the stock menu gets, in
  challenge mode too; the takeover leaves it untouched.
- **Evidence:** REA (Ghidra) on `engine.dll`: `search_strings` `gameui_`
  (`ev_a91e4867133d`) and `setpause` (`ev_6309f5972341`), `xrefs` of `gameui_activate`
  (`ev_9fd2c62785c4`) and `gameui_hide` (`ev_90765778545e`), `procedure_pseudo_code` of the key
  filter (`ev_62d7c485ab26`), `ActivateGameUI` (`ev_73d275fa3881`) and `HideGameUI`
  (`ev_ea44aa2b1f41`), `read_bytes` of the registrations (`ev_5134050e4a8c`), the callbacks
  (`ev_864c1a4b348a`) and the vtable (`ev_c23fc14416ba`); the other `gameui_activate` sources:
  `resolve_containing_procedure` (`ev_17de3536ceeb`, `ev_8981154a95b5`) and
  `procedure_pseudo_code` (`ev_35423a09dbc6`, `ev_7a5004d73b78`). On `client.dll`:
  `search_strings` `setpause nomsg` (`ev_2720afde96ff`), its `xrefs` (`ev_51d5ebd1191b`: four,
  `0x102dfd5e` among them) and `procedure_pseudo_code` of `CGameUI::OnGameUIActivated`
  (`ev_a6e8b2da5b60`), whose limitations record the terminal call at `0x102dfe0f`.
- **Confidence:** observed (static), and in the game. **Status:** verified on Windows, in REA
  and in the game (below).

#### `CBaseModPanel::OnGameUIActivated`

- **Declared in:** `src/source_sdk/client/base_mod_panel.h`.
- **Module:** `client.dll` (Windows); `client.so` (Linux, #160).
- **Function:** `CBaseModPanel::OnGameUIActivated` at `0x10302300` (RVA `0x302300`). It logs
  `[GAMEUI] CBaseModPanel::OnGameUIActivated( delay = %d )` and VPROFs
  `CBaseModPanel::OnGameUIActivated()`. Unless an activation is delayed (`+0x4a4`) it shows
  `CBaseModPanel`, returns for two window types (9 and 19), and otherwise opens the front screen
  at the menu or, in a level, window type 14 through `OpenWindow` (`0x102fefa0`): the in-game
  menu. Its two callers are the tail jump in `CGameUI::OnGameUIActivated` above and
  `CBaseModPanel::RunFrame` (`0x10302420`), which counts `+0x4a4` down and, at zero, logs
  `[GAMEUI] Executing delayed UI activation` and calls it. A detour on the function covers both.
- **Used by:** `src/frontend/pause_takeover.cpp` (`PauseTakeover`), #139.
- **Signature (Windows):** `55 8B EC 51 83 3D ? ? ? ? 00 56 8B F1 74`, at the function's first byte. Prologue 11: `push ebp`,
  `mov ebp, esp`, `push ecx`, `cmp dword ptr [abs32], 0`; whole instructions with no relative
  operand, so they run unchanged in the trampoline.
- **Signature (Linux):** `83 EC 1C 8B 15 ? ? ? ? 8B 44 24 20 85`, at
  `0xc42290` in `client.so`, 1 match (an IDA byte search). Prologue 9: `sub esp, 0x1c`, `mov edx, [abs32]`; whole instructions, the
  second with an absolute (relocated) address, not a relative one, so both run unchanged in the
  trampoline. GCC cdecl with `this` as the first stack argument. The
  absolute address is a wildcard.
- **How found (Linux):** the VPROF name `CGameUI::OnGameUIActivated` (`0x130cf9a`) is used once,
  in `0xc141c0`, which sends `setpause nomsg` and ends with a call to `0xc42290`. `0xc42290` is
  the only caller of the `[GAMEUI] CBaseModPanel::OnGameUIActivated( delay = %d )` print outside
  `RunFrame`, returns while the delay (`+0x45c`; Windows `+0x4a4`) is set, and otherwise jumps to
  `0xc42190`, the body that carries the VPROF name `CBaseModPanel::OnGameUIActivated()`. GCC
  compiled that body as a local function taking `this` in `eax`.
- **The delayed activation on Linux:** `CBaseModPanel::RunFrame` (`0xc422f0`) has the public
  function's delay check inlined. When the delay reaches 0 it logs `[GAMEUI] Executing delayed
  UI activation` and calls the body `0xc42190` directly (`0xc426f8`, `mov eax, ebx` then the
  call), not `0xc42290`. The delay is set to 1 or 3 frames in a few places (e.g. `0xc42bd0`,
  `0xc445e7`).
- **The delayed call (Linux, #273):** `CBaseModPanel::delayed_activation` =
  `85 F6 75 1A 89 D8 E8 ? ? ? ?` at `0xc426f2` (1 match), the call at 6.
  It goes to the body the detoured function jumps to. The takeover replaces the call with a register thunk (`__register_thunk`, `CallSitePatch`) that
  takes the panel from `eax` and runs the same decision as the detour: the client's menu, or
  the original function, which with the delay at 0 jumps straight to the body. If the site isn't
  found, the detour comes out again and `pause_menu` is unavailable with
  the reason, rather than covering only one path. Null on Windows, where `RunFrame` calls the
  detoured function.
- **Matches:** 1: the takeover looks it up with `Module::find`, which takes a unique match only,
  and it hooked in the game (`takeover hooked`).
- **How found:** the string `setpause nomsg` is referenced in four places; the one at
  `0x102dfd5e` sits in the function whose VPROF name is `CGameUI::OnGameUIActivated`, which
  tail-jumps to `0x10302300`. That function's own debug strings name it.
- **What the hook does:** when the client's pause menu opens (the row is on, a map runs and
  isn't loading, the UI shows the screen), it returns without calling the original, so no
  stock window opens and `CBaseModPanel` stays as it was. Otherwise it calls the original
  through the trampoline. The pause from `CGameUI::OnGameUIActivated` has already happened
  either way. Resume runs `gameui_hide`, the same command as a second Esc.
- **Evidence:** REA (Ghidra, with its startup deadline raised to 30 minutes for the 11 MB
  `client.dll`, #185): `search_strings` `OnGameUIActivated` (`ev_90bf64c8d3aa`: the VPROF name
  and both debug strings), `procedure_pseudo_code` of the function (`ev_456b3c04829c`),
  `procedure_callers` (`ev_ded83af4d6df`: `0x102dfd10` and `0x10302420`),
  `procedure_pseudo_code` of `RunFrame` (`ev_260d86aa17f6`), `read_bytes` of the first 32 bytes
  (`ev_3efaf9180576`: they match the signature; the wildcards cover the absolute address).
- **Confidence:** observed (static), and in the game.
- **Status:** verified on Windows, in REA and in the game: `tests/game/pause.cfg` passes
  (2026-11-30). Esc (`gameui_activate`) opens the client's menu with the game paused
  (`pause menu: open, game paused, game ui up, takeover hooked`); Resume closes it and the game
  unpauses the stock way (`silvia unpaused the game`, then `closed, game running, game ui
  down`); with the row off the stock menu opens instead (`closed, game paused, game ui up`);
  Restart ends the attempt as a reset and the next one starts; Exit to menu ends the map. In
  that hidden, unfocused test game the engine re-activates the GameUI by itself soon after a
  `gameui_hide` from the console (the other sources above). A control run with the row off
  shows the same with the stock menu, so it is the game's behaviour, not the takeover's.
- **Risks:** a game update that changes the function's first bytes: no match, the detour
  isn't installed, `p2sr_status` lists `pause_menu unavailable: …` and the stock pause menu
  stays. Another tool that detours the same bytes first: the bytes differ, the install fails
  the same way. Any other path to the stock in-game menu goes through windows only that
  menu opens.

#### `IEngineVGui::IsGameUIVisible`

- **Declared in:** `src/source_sdk/engine/engine_vgui.h`.
- **Module:** `engine.dll`, `VEngineVGui001`.
- **Function:** slot 2 (`0x10216d50`): returns whether the GameUI's root panel (`+0x68`, the
  panel `ActivateGameUI` shows and `HideGameUI` hides) is visible, through the panel's
  `+0x18`. The pause menu watches it while open, so a second start press or a `gameui_hide` the
  engine ran closes the client's menu too.
- **Signature (Windows):** n/a, vtable slot 2.
- **Signature (Linux):** slot 3, confirmed in `engine.so` (#160): the `VEngineVGui001` vtable at
  `0x7c1938` holds the destructor pair (`0x58aca0`, `0x58ad10`), `GetPanel` (`0x58a920`, which
  returns `+0x70` for the GameUI panel type 1) and slot 3 `0x58a1c0`, which returns false without
  the panel at `+0x70` and otherwise asks that panel whether it is visible (its vtable `+0x8c`).
- **Evidence:** the vtable read above (`ev_c23fc14416ba`); REA `procedure_pseudo_code` of the
  function (`ev_c1c16f3482a3`).
- **Confidence:** observed on Windows and on Linux.
- **Status:** verified on Windows, in REA and in the game (the test's `p2sr_pause` lines show
  `game ui up` and `down` following the GameUI); on Linux in IDA and in the game (#160).

---

### Challenge mode popups (`hide_cm_popup`, #167)

The game's own challenge mode stats popups are opened by two console commands of the client
module, which the server sends. `hide_cm_popup` wraps both commands' callbacks through
`VEngineCvar007` (`FindCommandBase`, then swapping `ConCommand::m_fnCommandCallback`; layout in
`source_sdk/tier1/convar.h`). There's no byte signature and no hook in code, and nothing
OS-specific: the same names exist on both OSes.

Binaries: Windows `portal2/bin/client.dll` `1b22a500…` (as in the table above), and Windows
`portal2/bin/server.dll` `deb9fc303fdf4b0b0edcf58c4e1b17fbf20276f047728180f7ba7c8bf510f6b6`.
For Linux, `portal2/bin/linux32/client.so` (`9dd3792c3a12eeb9`, first 16) and `server.so`
(`cf5326a759312565`) were checked by their strings only.
The copies were read with REA (Ghidra provider) and cross-checked in IDA (idalib).

- **Who opens them (server).** `server.dll` `0x103d6060`, the challenge mode stats controller's
  Think, sends the client command `+leaderboard 4` (string `0x1068bf90`, referenced at
  `0x103d6212`) once the level-start delay runs out, about 3.5 s into a chamber. This is the
  popup at the start of a run. `0x103d62b0`, the controller's open-leaderboard helper called
  from its level-end input, sends `leaderboard_open %i` (string `0x1068bfa0`, referenced at
  `0x103d62fc`) to every fully connected player. With `1`, this is the popup when a chamber is
  finished.
- **The score isn't part of it.** At level end the server writes the result with its own
  `write_leaderboard` KeyValues (string `0x1068c004`) before it sends
  `leaderboard_open`. Dropping the open command leaves the score submission as it is; the
  leaderboard guard below is what keeps an illegal finish off the boards.
- **`leaderboard_open` (client).** Registered at `0x10701ab0` with the help text
  "Activate main leaderboard" and flags `0x40000000`. The callback is `0x103531e0`:
  - with fewer than two arguments it does nothing;
  - with a nonzero first argument it opens the in-game UI and the leaderboard window
    (window types `0xe`, then `0x3b`/`0x3c`), with keys `state` 2 and `cheated` taken from the
    second argument;
  - with a zero first argument it closes the window (`0x10352250`).

  The wrapper drops the call only when the first argument is nonzero, so a close still goes
  through.
- **`+leaderboard` (client).** Registered at `0x10704860` with the help text
  "Display in game leaderboard" and flags `0x10000000` (the server may run it). The callback
  is `0x103b1d80`: it reads a state (0 to 4, default 3) and a flag, closes an open board
  unless the state is 2, and marks the `ChallengeStats` HUD element (`CHUDChallengeStats`)
  to open the board on its next tick. The wrapper drops it whatever its arguments;
  `-leaderboard` goes through. `client.so` also contains the line `+leaderboard 2 1`, which
  the client sends itself (the cheated-session board, judging by its arguments), so that one
  doesn't show either.
- **Fail closed.** `CommandWrap::install` takes a command only when its callback flags say it
  takes a `CCommand` with no callback interface, and its callback address is in executable
  memory. A ConVar's VMT sits at that offset, in read-only data. When either command is
  missing or fails these checks, neither is wrapped, the row goes unavailable, and
  `p2sr_status` says why. Removing the row's hook restores the original callbacks while ours
  are still in place.
- **Evidence (REA, Ghidra 12.1.2):**
  - server strings `ev_447e68c31e1f`;
  - references to `+leaderboard 4` `ev_d388ba42798e` and to `leaderboard_open %i`
    `ev_2c2eb3d870f6`;
  - client references to `leaderboard_open` `ev_6ef085c5e5ba` and to `+leaderboard`
    `ev_d0abbac85723`;
  - the `leaderboard_open` callback's pseudocode `ev_b7e1e3e98180`.

  `CHUDChallengeStats` and its tick are named in the p2decompiled project's notes.
- **Confidence:** observed on Windows. On Linux, inferred from the same command strings in
  `client.so` and `server.so`.
- **Status:** verified on Windows in REA and in unit tests. In game: see the PR.

### The cheated-run popup (`MsgFunc_ChallengeModeCheatSession`, #489)

A chamber finished in a challenge mode session that had cheats on (`sv_cheats 1` at any point)
opens neither popup above. The server sends a user message instead, and the client's handler
for it opens the stock "cheated run" dialog over the in-game UI, with one OK button.
`hide_cm_popup` detours that handler and returns at once while the row is on.

Binaries: Windows `portal2/bin/client.dll` `1b22a500…` and `portal2/bin/server.dll`
`deb9fc30…` (as in "Challenge mode popups" above), copies read with REA (Ghidra 12.1.2).
Linux (#508): `bin/linux32/client.so` `9dd3792c…`, a copy read with IDA 9 (see Linux below).

- **Who sends it (server).** The stats controller's level-end helper `0x103d6770` (see "The
  challenge mode leaderboard upload" below) checks the match session's `game/sv_cheats`. When
  it's set, it sends the user message `ChallengeModeCheatSession` (string `0x106730a0`,
  referenced at `0x103d683f`) and returns: no `write_leaderboard`, no `leaderboard_open`. The
  server registers the message in `RegisterUserMessages` (`0x10375550`; the name's other
  reference is `0x103759a2`) right after `ScoreboardTempUpdate`, with a variable size.
- **The handler (client).** The client registers the same 63 messages in the same order
  (`0x102b4dc0`; `ChallengeModeCheatSession` is the 62nd, `push -1; push 0x107c6a50` at
  `0x102b5210`, after `ScoreboardTempUpdate` and before `ChallengeModeCloseAllUI`). Its handler
  is bound by a static initializer at `0x10701a70`: `push 0x103524f0; push 0x107c6a50` ("the
  name"), `mov ecx, 0x10a19e0c` (the registration object), `call` the registration
  constructor. The handler `0x103524f0` is a cdecl `void( bf_read& )` that never reads the
  message. It:
  1. gets the UI singleton (`0x102df440`) and readies the in-game UI (`0x102df590`);
  2. opens window type `0x3b` (the leaderboard; `0x102f91f0`, `0x102fa690`) and then type
     `0xc` through `OpenWindow` (`0x102fefa0`);
  3. fills a confirmation with header `#PORTAL2_ChallengeMode_Cheat_Header`
     (`0x107f5cec`), text `#PORTAL2_ChallengeMode_Cheat_Explanation` (`0x107f5cc0`), one
     button `#L4D360UI_Ok` (`0x107ec6bc`) and its callback `0x103524c0`, and shows it
     (`0x103371f0`);
  4. runs `0x102df540`, which sends `gameui_activate` (see "How the stock scoreboard pauses
     the game" below), so the game pauses behind the dialog.

  `ChallengeModeCloseAllUI` (handler `0x10352580`, registered next at `0x10701a90`) closes a
  confirmation whose header is that cheat header; the detour leaves it alone.
- **Declared in:** `src/source_sdk/client/user_messages.h`.
- **Signature (Windows).**
  `55 8B EC 83 EC 38 56 E8 ? ? ? ? 8B C8`:
  the prologue and the first call of step 1 (wildcarded). One
  match in the file (offset `0x3518f0`, address `0x103524f0`), checked with a byte scan of the
  copy. Prologue 6: `push ebp; mov ebp, esp; sub esp, 0x38`,
  whole instructions that don't depend on where they run.
- **What the detour does.** While the row is on it prints
  `hide_cm_popup: kept the stock popup closed (ChallengeModeCheatSession)` and returns, so
  nothing opens and the game doesn't pause for it; the run-finished panel opens as for any
  finish and says the run had cheats on. With the row off it calls the trampoline with the
  same argument.
- **Fail closed.** The handler is looked for once, when the client module loads. When the
  signature is null or doesn't match, or the bytes can't be patched, the commands above are
  still wrapped, the row stays on for them, and `p2sr_status` lists `hide_cm_popup: the
  client's ChallengeModeCheatSession handler wasn't found; the stock cheated-run popup stays`.
- **Linux (#508).** The same handler, found the same way.
  - `ChallengeModeCheatSession` (`0x1205231`) has two references: the user message
    registration list (`0x891f36`, in `0x891a30`) and the static initializer `0x6f5680`, which
    at `0x6f5724` pushes the handler `0xcdf7f0`, the name and the registration object
    `0x198a350` and calls the registration constructor `0xa59a90`. The neighbours match
    Windows: `ScoreboardTempUpdate` (`0xcdf140`) is registered before it and
    `ChallengeModeCloseAllUI` (`0xcdf720`) after.
  - The handler `0xcdf7f0` is cdecl and never reads its argument. It calls the UI singleton
    (`0xc13c80`) and readies the in-game UI (`0xc14010`), opens window types `0x3b`
    (`0xc391c0`) and `0xc` (`0xc40450`), fills the confirmation with
    `#PORTAL2_ChallengeMode_Cheat_Header`, `#PORTAL2_ChallengeMode_Cheat_Explanation`, one
    `#L4D360UI_Ok` button and its callback `0xcdfb40`, shows it (`0xca65a0`) and runs the
    `gameui_activate` helper (`0xc13fb0`). Those two strings have no other reference besides
    `ChallengeModeCloseAllUI` and one other screen's use of the header (`0xd25d70`).
  - **Signature.**
    `56 53 83 EC 44 E8 ? ? ? ? 83 EC 0C 50 E8 ? ? ? ? 83 C4 10 E8`:
    the prologue and the first calls (wildcarded). One match in
    IDA's search and one in a byte scan of the whole file (offset `0xcdf7f0`).
    Prologue 5: `push esi; push ebx; sub esp, 0x44`, whole
    instructions that don't depend on where they run; the next one is a `call rel32`.
- **Evidence (REA, Ghidra 12.1.2):**
  - client strings `ev_14b32875faa9`; references to `ChallengeModeCheatSession`
    `ev_be3bbfa8f03b`, to the cheat explanation `ev_1dc12b31827a` and to the handler
    `ev_ee1c1aa28561`; the containing functions `ev_5fb92e3f774d`, `ev_de33c35edaee`;
  - the handler's pseudocode `ev_dd979ab540c5` and assembly `ev_852461292730`; the static
    initializer's bytes `ev_268ae61a91bb`; the registration list's tail `ev_d37387f2754c` and
    the next message's name `ev_b4ec62a9bc23`; `ChallengeModeCloseAllUI`'s handler
    `ev_d07a44988d7f`;
  - server: references to `ChallengeModeCheatSession` `ev_6359ac8d4e90` and their function
    `ev_4755483169d3`.
- **Confidence:** observed (static) on both OSes.
- **Status:** verified in game on Linux (#508, 2026-12-02): a hidden Linux copy under WSL
  (virtual X display, `-ip 127.0.0.1`, no sound) ran `tests/game/cm_cheated_popup.cfg` to
  `PASS`. Its console shows `hide_cm_popup: kept the stock popup closed
  (ChallengeModeCheatSession)` after the cheated finish, the run-finished panel (`run finished:
  ... Not saved · cheats were on`), the game paused behind it (`game paused, game ui up`), and
  Restart starting a new attempt (`cm_timer_start`). `p2sr_status` lists `hide_cm_popup 1
  active` with no problem line.

### How the stock scoreboard pauses the game (#350)

The run-finished panel takes the stock scoreboard's place, so it pauses the game the same way.
No signature and no new hook: only console commands and the pause takeover's existing detour.

- **Module:** `client.dll` (Windows, `1b22a500…`).
- **The path.** The `leaderboard_open` callback (`0x103531e0`, above), given a nonzero first
  argument, calls `0x102df440` (it only returns the address of a static object) and then
  `0x102df540`. That helper
  runs `gameui_activate` through `IVEngineClient` `+0x1a0` (slot 104, `ExecuteClientCmd`), then
  locks the UI to the active split-screen slot (`+0x1fc`, then `0x102e0640`). Only after that
  does the callback open its windows: type `0xe` (the in-game menu) and then the leaderboard
  (`0x3b`, or `0x3c` when a global object's `+0x84` method says so), through `OpenWindow`
  (`0x102fefa0`).
- **So the pause is the GameUI's.** `gameui_activate` is the same command Esc queues (see "How
  Esc pauses the game" above): the engine shows the GameUI and calls
  `CGameUI::OnGameUIActivated`, which sends `setpause nomsg` and then reaches
  `CBaseModPanel::OnGameUIActivated`. The scoreboard adds nothing of its own to the pause, and
  the callback has no coop branch before it (the server sends `leaderboard_open 1` to every player);
  whether `setpause` holds there is the engine's own rule, as for Esc.
- **What the client does.** When the panel opens it runs `gameui_activate`, so the game pauses
  exactly as behind the stock scoreboard. The pause takeover's detour on
  `CBaseModPanel::OnGameUIActivated` returns without opening anything while the panel holds the
  pause (`PauseTakeover::sources_t::m_keep_closed`), whatever the `pause_menu` row says, so
  neither the client's pause menu nor the stock in-game menu opens over it. Restart, Watch
  demo and Esc end the pause with `gameui_hide`, the stock Resume. Next chamber and Back leave
  the map without it, as the stock scoreboard's buttons do: the map's end ends the pause, and
  a `gameui_hide` right before the disconnect cost the hidden test game about 300 MB. Without the takeover's hook the
  stock menu would open over the panel, so the panel doesn't pause then.
- **Evidence (REA, Ghidra 12.1.2):** `procedure_pseudo_code` of the `leaderboard_open` callback
  (`ev_b7e1e3e98180`), of `0x102df440` (`ev_6d1da54a5a46`) and of `0x102df540`
  (`ev_be1a41413146`: the `gameui_activate` string passed to `+0x1a0`). The slot is
  `sdk::IVEngineClient::ExecuteClientCmd`.
- **Linux:** not opened; no Linux binaries on the host. Nothing here is OS-specific: the commands
  are the same on both OSes, and the takeover's detour exists for Linux (#160, #273).
- **Confidence:** observed (static) on Windows; in the game, see `tests/game/cm_finish.ps1`
  (`pause menu: closed, game paused, game ui up` behind the panel).

### The challenge mode leaderboard upload (`PlayerLocal::UpdateLeaderboardData`, #326)

An illegal finish must never reach the boards, and test runs never submit. The upload isn't
part of the stock end-of-run board (above): the server sends the result, and the client's
matchmaking module writes it to Steam's leaderboards. The leaderboard guard
(`frontend/leaderboard_guard`) hooks the one call where that write starts.

Binaries: Windows `portal2/bin/matchmaking.dll`
`3173517b0fe3055b44ba5d1ca4ecd69ebec1f073bf918d3c615bac625c7a280e` and `portal2/bin/server.dll`
`deb9fc30…` (as above). A copy was read with REA (Ghidra provider); the game folder was only
read. No Linux build of the game on this machine has a `matchmaking.so` in
`portal2/bin/linux32` that could be read, so the Linux value is null (port issue linked in
the PR).

- **The server's end of a chamber.** `server.dll` `0x103d69c0`, the stats controller's
  level-end input, calls `0x103d6770`. When the match session's `game/sv_cheats` is set
  (the session saw cheats at some point), it sends the user message
  `ChallengeModeCheatSession` and nothing else: no `write_leaderboard`, no
  `leaderboard_open`. Otherwise `0x103d64a0` builds the KeyValues `write_leaderboard` (the
  time and the portal count) for every player and sends it, with `ScoreboardTempUpdate`;
  then `0x103d62b0( 1 )` sends `leaderboard_open 1`.
- **The client's end.** The engine hands the KeyValues to the match framework as a
  `Client::CmdKeyValues` event. matchmaking's player manager (`0x10007120`, its event
  handler) finds the local player for `write_leaderboard` and calls its vtable slot 8
  (`+0x20`): `PlayerLocal::UpdateLeaderboardData( KeyValues* )` at `0x1000cdb0`. That
  function logs `PlayerLocal::UpdateLeaderboardData for %s ...` (string `0x10042f88`, a
  developer message) and starts the Steam leaderboard writes. Nothing else calls it.
- **Declared in:** `src/source_sdk/matchmaking/player_local.h`.
- **Signature (Windows).**
  `55 8B EC 83 EC 08 53 8B D9`:
  the prologue and the load of `this`. It was found at run
  time (`p2sr_status`: `leaderboard guard: hooked`). The function's address is stored once
  in the module, in
  `PlayerLocal`'s vtable, where the hook goes. It either returns without calling the original
  or calls it unchanged.
- **Signature (Linux, #342).** `matchmaking.so`
  (`portal2/bin/linux32/matchmaking.so`, SHA-256
  `7d3ada29db7fc7e4493d42fae7281ba94ca3a7c27b4378fd06ce329a19b0b3a9`, read with IDA): the log line's one reference is in `0x49500`. Like the Windows function, it names the
  player through its vtable `+8` (slot 2, `0x4cf20`, devirtualized when it is that one), logs the
  line, walks the leaderboard keys and logs "... finished". Signature
  `55 89 E5 57 56 53 83 EC 1C 8B 4D 08`
  (one match): the prologue and the load of `this`. The
  function's address is stored once, at `0x895c0`: slot 8 of the vtable whose typeinfo is
  `0x89420` (entries from `0x895a0`), the same slot as on Windows.
- **Fail closed.** The guard waits for `matchmaking.dll` on frames, then hooks once. When
  the signature or the slot isn't found, the client lists it in `p2sr_status` and the panel
  says so; nothing else changes. When the hook runs and nobody answers whether the finish
  counts (no attempt timed, run mode not installed), the upload is kept back.
- **Evidence (REA, Ghidra 12.1.2):**
  - matchmaking strings `ev_bf827475a6f6`; references to `write_leaderboard`
    `ev_eddc6d1baf50` and their function `ev_a57b47bf339f`; the event handler's pseudocode
    `ev_5b9efae6fbfd`;
  - references to the log line `ev_4aa3f4b50319`, its function `ev_551fcecca3eb`, the
    function's assembly `ev_775a5615114b` and its bytes `ev_d00dd2bd2c60`;
  - references to the function (the vtable only) `ev_dd005191bbe5` and the vtable's bytes
    `ev_a696d40d3b0f`;
  - server: the level-end input `ev_bd41d528a690`, the cheat branch and the write
    `ev_915b8f0d29fd`, the open helper `ev_296da2dbfc2b`, `ev_f92b92752d94`; the
    `sv_cheats` session key's strings `ev_f949b057179a`.
- **Confidence:** observed on Windows (static), and in game: with the guard in place, a
  finish reached without `sv_cheats` (test mode) logged
  `leaderboard guard: kept the finish from the boards (test runs never go to the boards)`
  right before `hide_cm_popup: kept the stock popup closed (leaderboard_open 1)`, with no
  `PlayerLocal::UpdateLeaderboardData for` line under `developer 1`. Both messages arrive in
  the frame of the finish. The pass-through (a legal finish outside test mode) wasn't run
  in game, as it would submit a real score. `tests/game/cm_finish.cfg` checks this for
  three finishes. The third was slower than the second and still asked for the upload:
  the game asks at every finish of a chamber started with its challenge mode session.
- **Needs the game's session:** a match session ends whenever the client leaves a map, so a
  chamber's session has to be made at the menu. `EngineBridge::start_challenge_mode` leaves a
  running map first and starts the chamber there (#343; see "Starting a chamber from inside
  one" below). Before that, a chamber started inside another loaded with `NO GAME SESSION`
  and its finish asked for no upload at all.
- **Status:** Windows verified; Linux verified in game (#342, see the PR).

### Starting a chamber from inside one (#343)

No signature or slot: the bridge's own `start_challenge_mode` (docs/re/engine_events.md,
"Starting a challenge mode run") decides when to call `InitiateSinglePlayerPlay`.

- **What went wrong** (Windows, `p2sr_challenge_mode sp_a1_intro4` inside `sp_a1_intro3` in
  challenge mode): `InitiateSinglePlayerPlay` destroys the old offline session and creates the
  new one, whose server side (`server.dll` `0x10170170`, the game settings handler) queues
  `map sp_a1_intro4 reserved` through the engine's `ServerCommand` (string `%s %s reserved\n`
  at `0x105ebcb4`: strings `ev_8beeb888f2ce`, its one reference `ev_e830104ceb21`, the
  handler's pseudocode `ev_888a1198eab3`). Run while the old map plays, that `map` goes
  through the `map_from_challenge` wrapper below, whose `disconnect` ends the new session: the
  chamber loads in challenge mode with `NO GAME SESSION`, and its finish asks for no upload.
- **Letting the session's `map` through doesn't help** (tried in game, Windows): the server
  shuts down for it, the client disconnects, and the console shows the new session destroyed
  (`Destroying CMatchSessionOfflineCustom` with `map sp_a1_intro4`, `state lobby`) and the
  game back at its menu; the chamber never loads. Leaving a map ends the session whatever
  leaves it.
- **What the bridge does:** while the engine is connected (a map runs or loads, or a demo
  plays), `start_challenge_mode` runs `disconnect` and keeps the chamber
  (`MenuStart`, `engine/menu_start.h`); on the second frame in a row with the engine
  neither connected nor drawing a loading screen it calls `InitiateSinglePlayerPlay` as from
  the menu, as the run-finished panel's Next chamber does. If the menu doesn't come within
  600 frames the start is dropped and the console says so. At the menu it starts at once,
  as before.
- **Status:** unit tested (`menu_start`), and verified in the game on Windows
  (`tests/game/cm_session_in_map.cfg`): `sp_a1_intro4` started inside `sp_a1_intro3` loaded
  in challenge mode with one session created after the old one was destroyed, no
  `NO GAME SESSION`, and its finish logged
  `leaderboard guard: kept the finish from the boards (test runs never go to the boards)`.
  Nothing here is OS-specific; Linux runs the same code but wasn't run.

### The game's noclip in Run mode (`noclip_guard`, #1771)

No signature or slot. The game's own `noclip` is wrapped through `VEngineCvar007` (`CommandWrap`). The engine refuses
the command itself while `sv_cheats` is 0. A Solo Co-op run has them on for the robot switch, so there the wrapper
refuses it: in Run mode only `noclip 0` goes through, which is how leaving Practice lands the player.

### A `map` from challenge mode (`map_from_challenge`, #158)

No signature or slot. The engine's own `map` command is wrapped through `VEngineCvar007`
(`CommandWrap`, as for the challenge mode popups above).

- **What happens without it** (#158, Windows): `map <name>` run while a challenge mode chamber
  plays logs `level_end`, the server shutting down and a UGC download error, and then nothing:
  the map never loads, and once the game hung. A `disconnect`, then `map`, loads it. The
  client's own map starts already ran `disconnect; map` for the same reason (#140).
- **What the wrapper does:** while the client's snapshot says challenge mode is on (a map
  loaded, not loading), a `map` with arguments is run again as `disconnect; map <same
  arguments>`. The `map` that this forwards goes through on a flag, because the snapshot may
  still say challenge mode in that frame. Every other `map` runs unchanged. An argument with a
  `;`, a quote or a line break is never forwarded. The client's own `disconnect; map` gets
  one extra `disconnect` at the menu, which does nothing.
- **Status:** unit tested, and verified in the game on Windows (`tests/game/map_from_challenge.cfg`):
  with the client before this change, `map sp_a1_intro4` after a challenge mode restart never
  reached `level_start` (180 s); with it, the wrapper left the chamber and the map loaded out of
  challenge mode.

### A `playdemo` from a map (`demo_from_map`, #1798)

No signature or slot. The engine's own `playdemo` command is wrapped through `VEngineCvar007` (`CommandWrap`), as `map`
is above.

- **What happens without it:** on any map the demo stops at once, or the game ends with exit code 100
  ([demo_playback.md](demo_playback.md), "Playing a demo while a map runs").
- **What the wrapper does:** a `playdemo` with one name, while there is a map and no demo plays, runs `disconnect`
  instead. The demo plays on the second frame in a row at the menu (`MenuStart`, as for a chamber asked for in a
  session above). Every other call goes through unchanged: from the menu, over another demo, without a name.
- **Status:** unit tested (`demo from map`). `tests/game/demo_from_map.cfg` plays a demo from a normal map and from a
  challenge mode chamber. Without the wrapper the game ended or the demo stopped (Windows); with it both play, on
  Windows with instant savestates too, and on Linux.

### The end of a workshop map (#1904)

No signature and no new hook. A workshop map tells that it is over by the inputs its entities get, which the bridge
already sends as `entity_input` ([engine_events.md](engine_events.md)), and the client pauses the game there, before the
picture goes black.

- **Declared in:** `src/features/workshop/workshop_end.cpp` (the inputs), `src/source_sdk/server/global_vars.h`
  (`eLoadType`).
- **Module:** `server`, `client` and `engine` of build 27196539, both OSes (the table above).
- **What the stock game does:** the relay `@relay_pti_level_end` at the exit sends `RunScriptCode callvote()` to `@vote`,
  whose script calls `RequestMapRating( )` (`server.dll` `0x102940c0`, `server.so` `0xb03230`). That raises the event
  `OnRequestMapRating`. `CUIGameData::OnEvent` (`client.dll` `0x1030da70`, its branch at `0x1030ea70`; `client.so`
  `0xc4ec40`, `0xc4fc73`) drops it while `cm_current_community_map` is 0. Otherwise `RunFrame` (`client.dll` `0x10309180`,
  then `0x103414e0`; `client.so` `0xc4e0f0`) opens the rating dialog, which has Next puzzle but no restart. Only the
  game's own workshop screens set the variable (`client.dll` `0x102fc260`, 9 callers), so a map started with `map` shows
  nothing at its end, with or without the client. `hide_stock_menu` works outside of maps only, and `NO GAME SESSION`
  (`engine.dll` `0x10095f00`) is printed once a level is connected without a match session: neither has a part in it.
- **Why the picture stays black:** the exit elevator, in 85 of the 168 maps below, sends `Fade` to an `env_fade` with
  spawnflag 8, "stay out" (`server.so` `0x7b6e50`), 1.7 s after the relay. The client keeps such a fade alive every
  frame (`client.dll` `0x101dc6a0`, `client.so` `0xdb79a0`) and clears fades only when a level starts (`0x101dc900`,
  `0xdb69e0`). The game's own `portal_stats_controller` (made by `server.so` `0xa07b00`) gets `OnLevelEnd` 2 s after the
  relay and looks for a next map, which no workshop map has.
- **What the client takes as the end,** once per attempt: `RunScriptCode` with `callvote` or `RequestMapRating`, `Display`
  on `@preview_complete_message` or `@end_of_playtest_text` (also without the `@`), and `ChangeLevel` on `@changelevel`.
  The case differs: the game's scripts send `display` and `Changelevel`. The relay's own `Trigger` isn't one, as it also
  comes to a disabled relay (`CLogicRelay`, `server.so` `0x8893f0`; `entity_input` is sent before the entity looks at
  it). All 172 relays call `callvote()` in the tick they fire. `@preview_restart_trigger` needs no rule: only the puzzle
  maker's preview enables it, and its text comes 2 s before its restart. `OnLevelEnd` and the texts are the way out:
  after them there is nothing left to see. A `ChangeLevel` shows no panel, as the level goes at once. When the level still
  runs a second later, its map isn't there, and the panel opens.
- **The maps:** the entities of 231 workshop maps, 168 of them for single player, were read by a script. Eight have a vote
  button or trigger 48 to 182 units from the start; the nearest real end is 294 units from it, so an end counts only once
  the player has been more than 256 units away. Two maps never fire their relay and have no end at all.
- **How a level began:** `eLoadType`, `gpGlobals` `+0x48`, which `LevelInit` sets (`server.dll` `0x101722e0`): 0 for `map`,
  `restart_level` and `changelevel` (`engine.dll` `0x101a6ed2`, `0x101a7020`), 1 for a save (`0x101a5c4d`), 2 for a level
  change with a landmark (`0x101a70d0`), 3 for a background map. A death sends `reload` (`server.dll` `0x101ed710`,
  `server.so` `0x922bc0`), which loads the map's last save, or starts the map again without one (`engine.dll`
  `0x1019b4b0`).
- **Coop maps** have an `info_coop_spawn` (`CInfo_Coop_Spawn`, a networked entity: `server.so` `0x9d8450`, `0x9d8250`), so
  a look through the server's edicts finds it, also when somebody plays the map alone. Both this and `eLoadType` can be
  read at `level_start`, which comes before the server's first simulated tick.
- **Used by:** `workshop::read_sign`, `WorkshopRun`, `EngineBridge::level_from_save`, `EngineBridge::server_has`.
- **Signature (Windows), Signature (Linux), Matches:** n/a, nothing is scanned for.
- **How found:** the strings `OnRequestMapRating`, `cm_current_community_map` and `reload`, their references and the
  functions around them, and the event queue's calls of `AcceptInput` (slot 41, which none of the 618 entity classes of
  `server.so` overrides), in IDA 9 (headless idalib) on copies of the files.
- **Evidence:** hidden runs on Windows in a puzzle maker map: `level_start` 70, the relay 594, `Fade` on `…-exit_fade`
  696, `OnLevelEnd` 716, and a black picture with the HUD on it until the map was left. `gameui_activate`, run in the
  frame after the relay, stopped the level 0 to 2 ticks after it; a map that sends `disconnect` 0.1 s after its relay
  stayed until the game went on.
- **Confidence:** observed (static, and in the runs above) on Windows; observed (static) on Linux for the addresses given
  for it.
- **Status:** verified in game on Windows (`tests/game/workshop_finish.cfg`): the inputs, the times, the pause, the panel,
  an attempt from a save, and a coop map that is started alone. For two players: [coop.md](coop.md), "The end of a
  coop workshop map". unverified: Linux in game.
- **Risks:** a map that ends in a way of its own shows no panel, as before. Without the `AcceptInput` hook there is no
  `entity_input`, so no map ends for the client either. When the server's globals can't be read, a level counts as one from
  a save, and its time isn't kept.

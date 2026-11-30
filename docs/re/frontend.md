# Front-end trims and the menu cursor

Task 2.6 (#16) and the menu cursor (#177). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | |
| Windows | `bin/vgui2.dll` | `912b34cc0ef0e2258cd048ca4e7701b22eef30c675dd6d7d3979ae470eeea3c7` | |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | strings only |
| Windows | `bin/vguimatsurface.dll` | `74f8f5633094a01da9321de29f1b53286147cf1e9547fbd71c4556230045bab0` | menu cursor (#177) |
| Windows | `bin/inputsystem.dll` | `8ee9c170e64a240f020b44c00072de7879b18913bbaae259574c0b9d9a79d69b` | menu cursor (#177) |
| Linux | `bin/linux32/engine.so` | `3bdd4bf75ed7e03e` (first 16) | |
| Linux | `bin/linux32/vgui2.so` | `24eeefe0a1c954d2` (first 16) | stripped |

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
  frame and hides them again if the stock code shows them. When a map loads or runs it shows
  them again, so the stock loading screen and the pause menu work. Hiding the parent covers
  every stock front-end window, including the workshop buttons #71 hid one by one, so that
  trim is gone (`docs/decisions.md`, "Replace the stock front end"). The `hide_workshop`
  feature row stays in the frozen `feature_table.h` and is never installed.
- **Status:** verified in the game on Windows and Linux. On Linux (native Portal 2 in WSL,
  hidden on Xvfb) the trim logged `found the stock front end` and the game kept running. On
  Windows the trim found both panels 8 s after launch,
  and `SetVisible( false )` ran once per panel, after which `IsVisible` read 0 for the rest of
  the run. The client's own menu drew as before.

### The menu's background movie (`-nomenuvid`)

- **What it is:** Portal 2's menu background is a Bink movie, not a map:
  `portal2/media/menu_act01.bik` to `menu_act05.bik`.
- **Module:** `client.dll` (`1b22a500…`), `CBaseModPanel::InitBackgroundMovie` at
  `0x102fbbb0` (named in the p2decompiled Ghidra project, matched to the public
  `basemodpanel.cpp` layout by its strings). Unless the command line has `-nomenuvid`, it gets
  the movie's name (`GetBackgroundMovieName`, `0x102fb3b0`), logs
  `Load Background Movie - %s` and opens it as `VideoBIKMaterial_Background`, looped unless
  it is `menu_act05`. With `-nomenuvid` it marks the movie as failed and returns.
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

### `engine_vgui_get_panel_slot`, `gameui_panel_type`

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

### `VGUI_Panel009` slots: `panel_set_visible_slot` (14), `panel_is_visible_slot` (15), `panel_get_child_count_slot` (17), `panel_get_child_slot` (18), `panel_get_name_slot` (36)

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

#### `input_stack_interface`, `input_stack_push_slot` (8), `input_stack_enable_slot` (10), `input_stack_set_cursor_visible_slot` (11), `input_stack_set_mouse_capture_slot` (13)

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
  Linux). **Unverified: needs `bin/linux32/inputsystem.so`** (#179): find
  `InputStackSystemVersion001`, its factory and vtable, and check that entries 8, 10, 11 and
  13 push, enable, set visibility and set capture as above.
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
- **Confidence:** observed on Windows; the Linux slots are inferred.
- **Status:** Windows verified statically; not yet seen in the game (the maintainer checks by
  hand, #177). Linux unverified (#179).
- **Risks:** a game update that reorders `IInputStackSystem`, or a context the game pushes
  after start-up (it would sit above ours and win while enabled). Without the interface the
  cursor stays the game's and `p2sr_status` says why; it never crashes the game.

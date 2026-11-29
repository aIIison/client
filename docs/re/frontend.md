# Front-end trims

Task 2.6 (#16). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | |
| Windows | `bin/vgui2.dll` | `912b34cc0ef0e2258cd048ca4e7701b22eef30c675dd6d7d3979ae470eeea3c7` | |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | strings only |
| Linux | `bin/linux32/engine.so` | `3bdd4bf75ed7e03e` (first 16) | |
| Linux | `bin/linux32/vgui2.so` | `24eeefe0a1c954d2` (first 16) | stripped |

Copies were opened with IDA (idalib); the game folder was only read.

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

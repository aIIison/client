# Front-end trims

Task 2.6 (#16). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | |
| Windows | `bin/vgui2.dll` | `912b34cc0ef0e2258cd048ca4e7701b22eef30c675dd6d7d3979ae470eeea3c7` | |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | strings only |

Copies were opened with IDA (idalib); the game folder was only read.

---

### The main menu's workshop entry points (`hide_workshop`)

- **What they are:** `portal2_dlc2` overrides the base game's menu layout
  (`resource/ui/basemodui/mainmenu.res` and `mainmenu_new.res` in its `pak01_dir.vpk`, read
  with a VPK directory reader). Its buttons and commands:
  - `BtnCommunity` (`#PORTAL2_MainMenu_Community`, command `CreateChambers`);
  - `BtnPlayCommunityMaps` (`#PORTAL2_MainMenu_PlayCommunityPuzzles`, `CommunityPlay`);
  - `BtnPlaytestDemos` (`#PORTAL2_CommunityPuzzle_WatchPlaytests`, `PlaytestDemos`);
  - and the ordinary `BtnPlaySolo`, `BtnCoOp`, `BtnOptions`, `BtnExtras`, `BtnQuit` and
    `BtnEconUI`.

  The base game's `mainmenu.res` has none of the three. `HideWorkshop::panel_names` lists
  them.
- **How it is hidden:** at runtime, with vgui's own `IPanel::SetVisible( false )` on the
  panels with those names. The game's files aren't touched. The menu rebuilds its window
  when it reopens, so the tree is checked again about once a second, and only while no map
  is loaded.
- **Status:** the panel calls below are verified in the game. Hiding the three buttons
  themselves is **not** verified: a hidden test copy never reaches the main menu (see
  "The start screen" below).

### `engine_vgui_get_panel_slot`, `gameui_panel_type`

- **Module:** `engine.dll`, `VEngineVGui001`: registered at `0x1033a570`, object
  `0x10443ea8`, vtable `0x1039d454`.
- **Function:** slot 1 (`0x10216b20`) is `GetPanel( type )`. It calls `0x10216a80`, a switch
  over the panel type that returns one of the engine's panels, then returns that panel's
  `VPANEL` handle. Type 0 is the default case, the root panel.
- **Signature (Windows):** n/a, vtable slot 1, panel type 0.
- **Signature (Linux):** none yet. `IEngineVGui` has a virtual destructor in the SDK, and
  GCC adds a second destructor slot, so the slot may differ.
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
- **Signature (Linux):** none yet (`IPanel` derives from `IBaseInterface`, whose virtual
  destructor GCC turns into two slots).
- **Evidence:** IDA decompilation of the wrappers and the `VPanel` methods. In the game: the
  walk read names, visibility and child counts that match the game's panels, for example
  `GameUI Panel vis=1 kids=3`, `GameConsole vis=0 kids=15` and `ConsoleEntry vis=1 kids=0`.
- **Status:** verified in the game for reading. `SetVisible` was never called, because the
  menu buttons never existed in the test copy.

### The start screen

A hidden test copy stays on the start screen (`BaseModUI::CAttractScreen`, the picture with
loading dots): even after `gameui_activate`, `CBaseModPanel` has no main menu window. The
attract screen holds a callback for Steam's `UserStatsReceived_t` (by its RTTI name), so it
probably waits for the player's stats before it moves on. That is an inference, not traced
code.
The same copy never loads a menu background map either (#16 comments). So checking
`hide_workshop` and timing startup to the menu need a normal start.

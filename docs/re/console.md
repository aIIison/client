# Console

Issue #276: the client's own console. It needs three things from the game: every line printed to
the console (the output capture), the list of console commands and variables (completion), and
a way to keep the game's console panel from showing (the takeover). Format: [README](README.md).
All of it was read with REA (Ghidra 12.1.2 provider) on copies of the shipped binaries; the
sessions were closed before an export, so the Evidence IDs below are the record (first 12 hex
digits).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/vstdlib.dll` | `4558d3644633d896b9cf31127bf6f3a5d66e985fdc90b966e86c24d89c2bad94` | image base `0x10000000` |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | image base `0x10000000` |
| Linux | `bin/linux32/libvstdlib.so` | `e75a31ddabdd225d` (first 16) | #287, IDA 9 (idalib): REA's Ghidra provider reads only PE files on this host |
| Linux | `bin/linux32/engine.so` | `3bdd4bf75ed7e03e` (first 16) | #287 |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c3a12eeb9` (first 16) | #287: `GameConsole004` and `CreateInterface` checked |

The design choice: the output capture uses a public interface, like a tier0 logging listener
would, but one that receives exactly what the console panel receives (the same text, the same
colours and the same developer split), so nothing is hooked for it. Only the takeover hooks,
and it hooks two VMT slots.

---

### ICvar display functions (the output capture)

- **Module:** `vstdlib.dll` (Windows); `libvstdlib.so` (Linux).
- **Function:** `CCvar`, the object behind `VEngineCvar007`. Its `InstallConsoleDisplayFunc`
  appends an `IConsoleDisplayFunc*` to a `CUtlVector` at `this+0x18` (`0x10005e10`), and
  `RemoveConsoleDisplayFunc` removes it from the same vector (`0x100058b0`). The colour print
  (`0x100058d0`) and the plain print (`0x10003870`) format the text once into a 8 KB buffer and
  call every display function in that vector (count at `this+0x24`). Prints made off the main
  thread are queued and replayed later through the same three print slots (`0x10005780`: kinds
  0, 1 and 2 call `vtable+0x60`, `+0x64` and `+0x68`), so every line reaches the display
  functions in order.
- **Used by:** `src/source_sdk/vstdlib/cvar.h` (`InstallConsoleDisplayFunc` 22,
  `RemoveConsoleDisplayFunc` 23), `src/engine/console_capture.cpp: ConsoleCapture`.
- **Signature (Windows):** none; VMT slots 22 and 23 of `VEngineCvar007`. The display function
  is called through slots 0 `ColorPrint( const Color&, const char* )`, 1 `Print`, 2 `DPrint`
  and 3 `GetConsoleText( char*, size_t )`, the public SDK's `IConsoleDisplayFunc` order, which
  the print loop above matches (slot 0 for the colour print, slot 1 for the plain one).
- **Signature (Linux):** the same slots (#287). `CCvar`'s vtable in `libvstdlib.so` starts at
  `0x45770`: slot 22 (`0x127a0`) appends the display function to the list at `+0x18`, slot 23
  (`0x11b70`) removes it. No destructor before them.
- **Matches:** n/a (interface slots).
- **How found:** string `VEngineCvar007` (`0x100233b8`) → its one code reference in the
  interface's factory check (`0x10001d40`) → the `CCvar` vtable that check sits in (read at
  `0x1002378c`) → slots 22 and 23 → their bodies, then the print functions that walk the same
  vector.
- **Evidence:** `search_strings` ev_eb65eb10e714, `xrefs` ev_944ea371b99d and ev_33f4bcaf04e4,
  `procedure_pseudo_code` ev_0550ff986158 (`0x10001d40`), `read_bytes` ev_bf93a75ddfff (the
  vtable), ev_cc36b62ac45f (`0x10005e10`), ev_d08079a2e99b (`0x100058b0`), ev_33c1388dbb8e
  (`0x100058d0`), ev_102d5f538cb9 (`0x10003870`), ev_c07ead3456ea (`0x10005780`).
- **Confidence:** observed (Windows).
- **Status:** verified (Windows, static).
- **Risks:** a vstdlib update that reorders `ICvar`. The calls go through the interface the
  bridge already uses for commands; if it is missing the capture doesn't install, p2sr_status
  lists `engine bridge: the console's output can't be captured`, and the game's own console
  stays as it was.

### ICvar::FindVar

- **Module:** `vstdlib.dll`.
- **Function:** `FindVar` (`0x10001da0`): finds the command base by name through slot 13
  (`FindCommandBase`, `vtable+0x34`) and answers null when the base's `IsCommand` (its slot 1)
  is true, so it never hands back a command as a variable.
- **Used by:** `src/source_sdk/vstdlib/cvar.h` (`FindVar` 15),
  `EngineBridge::console_variable` (the value a completion shows).
- **Signature (Windows):** VMT slot 15.
- **Signature (Linux):** slot 15 (`0x11860`, #287): `FindCommandBase` through `vtable+0x34`
  (slot 13) and null when the base's `IsCommand` (`+8` there: `ConCommandBase` has GCC's
  destructor pair) says true. The client calls only `FindVar`, at the same slot.
- **How found:** the `CCvar` vtable above, slot 15.
- **Evidence:** `procedure_pseudo_code` ev_1bb258c283c0.
- **Confidence:** observed (Windows).
- **Status:** verified (Windows, static).
- **Risks:** as above; null makes a suggestion show no value.

### `ICvar::m_pConCommandList`

- **Declared in:** `src/source_sdk/vstdlib/cvar.h`.
- **Module:** `vstdlib.dll`.
- **Function:** `RegisterConCommand` (`0x10006480`): a new command base's `m_pNext` (`+4`)
  takes the old head at `this+0x30`, and the base becomes the head. So `CCvar+0x30` is the head
  of a singly linked list of every registered command and variable, linked through `+4`, the
  `ConCommandBase` layout `src/source_sdk/tier1/convar.h` declares.
- **Used by:** `src/engine/console_capture.cpp: visit_console_commands`, which walks it (at most 32768
  entries) when the console opens, for completion.
- **Signature (Windows):** offset `0x30`.
- **Signature (Linux):** offset `0x30` (#287). `libvstdlib.so`'s slot 9 (`0x136b0`) hands a
  new base to `0x133c0`, which stores the old head at `CCvar+0x30` (`a1[12]`) in the base's
  `+4` and makes the base the head. The base's `+8` (registered), `+0x10` (help) and `+0x14`
  (flags) match `ConCommandBase`, so the walk reads the same fields.
- **How found:** slot 9 (`RegisterConCommand`) of the `CCvar` vtable. Slot 10 behind it, `UnregisterConCommand`, is
  declared in `src/source_sdk/vstdlib/cvar.h` in the public SDK's order; its address wasn't read.
  `src/engine/console_commands.cpp` takes the client's own commands out through it.
- **Evidence:** `procedure_pseudo_code` ev_c3996d7994de.
- **Confidence:** observed (Windows).
- **Status:** verified (Windows, static).
- **Risks:** a different `CCvar` layout would make the walk read the wrong field; the walk stops
  at a null `m_pNext` or the entry cap, and only names with text are listed.

### ConCommand's completion function (#847)

- **Module:** `engine.dll` (installed build); the same `ConCommand` code is linked into every
  module that registers commands.
- **Function:** the `ConCommand` constructor `0x10278690` (a `thiscall`: name, command
  function, help, flags, completion function). It stores the completion function at `+0x1c`
  (`m_fnCompletionCallback`) and sets the flags byte at `+0x20` (`m_callback_flags`) to
  `old & 0xFA | 2 | (completion != 0)`: bit `0x01` is "has a completion function", bit `0x02`
  "the command function takes a `CCommand`", and this constructor clears bit `0x04`, which
  marks the callbacks as interfaces instead of functions.
- **Seen:** `changelevel` (`0x103370f0`, completion `0x1019e4b0`) and `playdemo`
  (`0x1032e930`, completion `0x1007cf00`) register through it. `playdemo`'s completion is
  `int __cdecl( const char* partial, char ( * )[ 64 ] )`, as `ConCommand` declares it: it
  gets the whole typed line and writes whole suggested lines.
- **Used by:** `src/engine/console_capture.cpp: visit_command_arguments`, for the console's
  argument completion. It finds the first word with `FindVar` (null: not a variable) and
  `FindCommandBase` (slot 13), and calls the completion function only when bit `0x01` is set,
  bit `0x04` is clear and the pointer isn't null. At most `completion_max_items` (64) lines of
  64 bytes; each is cut at its last byte.
- **Signature (Windows):** the `ConCommand` layout (`static_assert` size 36) and
  `callback_interface` (`0x04`); no new address.
- **Signature (Linux):** the same `ConCommand` layout, which the client already uses to
  register its own commands on Linux. No Linux-only value is added.
- **How found:** IDA on a copy of the installed `engine.dll`: xrefs to the `changelevel` and
  `playdemo` strings lead to their registrations, which call the constructor.
- **Seen in game:** `tests/game/console_completion.cfg` (Windows): `map sp_a1_intro` listed 7
  lines starting at `map sp_a1_intro1`, and Tab put `map sp_a1_intro1`, then
  `map sp_a1_intro2`, in the line.
- **Confidence:** observed. **Status:** verified (Windows, static and in game). Linux: unit
  tests only.
- **Risks:** a command whose completion is an interface is skipped (no list, as before).

### Commands of the game without a list of their own (#1777)

- **Module:** `engine.dll`.
- **Function:** what four commands take, from the usage each prints: `toggle <cvarname> [value1]...`,
  `incrementvar varName minValue maxValue delta`, `multvar varName minValue maxValue factor` and
  `BindToggle <key> <cvar>`.
- **Used by:** `src/features/console/console_completion.cpp: list_arguments`, which lists the
  variables for them. After a variable's own name it lists the value and the default, the
  `m_pszDefaultValue` of its parent (`ConVar::GetDefault`).
- **Signature:** none; the commands are known by name.
- **How found:** the usage strings in the decompiled `engine.dll`.
- **Seen in game:** `tests/game/console_lists.cfg` (Windows and Linux). None of the four has a completion
  function, so the client's list shows. `exec` has one: `exec a` lists `exec autoexec`, so the
  client adds none for it.
- **Confidence:** observed (the lists on both, the usage strings on Windows).

### IEngineVGui::ShowConsole and the console commands

- **Declared in:** `src/source_sdk/engine/engine_vgui.h`.
- **Module:** `engine.dll` (Windows); `engine.so` (Linux).
- **Function:** the `toggleconsole` command (callback `0x100bf8a0`, registered with the name at
  `0x1036cf74` by the static initialiser at `0x1032f6c0`) asks `IEngineVGui::IsConsoleVisible`
  (slot 18); visible, it calls `HideConsole` (slot 17) and `HideGameUI` (slot 15); otherwise it
  goes on to `showconsole`'s path, which ends in `ShowConsole` (slot 16). `CEngineVGui::ShowConsole`
  (`0x10216ce0`) calls its own slot 3 (`ActivateGameUI`, which pauses a level) and then the
  game console's `Activate` (`g_pGameConsole` at `0x106b89e4`, its `vtable+4`). `HideConsole`
  (`0x10216cc0`) calls the game console's `vtable+0xc`; `IsConsoleVisible` (`0x10216d00`)
  answers `IsGameUIVisible` (slot 2) and the game console's `vtable+0x14`. The vtable slice
  read at `0x1039d490` lists slots 15 to 20: `0x10216b70`, `0x10216ce0`, `0x10216cc0`,
  `0x10216d00`, `0x10216d30`, `0x10216fe0`.
- **Used by:** `src/frontend/console_takeover.cpp: ConsoleTakeover::ShowConsole`, which hands the request
  to the client's console instead of the panel; the console then pauses a level through the
  same `ActivateGameUI` (#1016, "Pausing like the stock console" below).
- **Signature (Windows):** VMT slot 16 of `VEngineVGui001`.
- **Signature (Linux):** slot 17 (#287), one later than Windows after GCC's destructor pair.
  `VEngineVGui001`'s vtable is `0x7c1938`: slot 17 (`0x58aed0`) runs its own `+0x10`
  (`ActivateGameUI`, slot 4) and then the game console's `vtable+8`; 18 (`0x58a180`,
  `HideConsole`) calls the console's `vtable+0x10`; 19 (`0x58ad30`, `IsConsoleVisible`)
  checks `IsGameUIVisible` (its `+0xc`, slot 3) and the console's `vtable+0x18`. The console
  pointer is `0xc3a678`.
- **How found:** the strings `toggleconsole`, `showconsole`, `hideconsole` → the command
  registration → the callbacks' calls through the engine VGui interface (read as bytes; Ghidra
  had no function at `0x100bf8a0`) → the vtable slots → their bodies.
- **Evidence:** `search_strings` ev_3d4d92b59946, `xrefs` ev_4ba2a844bef3, `read_bytes`
  ev_4164ef19df14 (registration), ev_2716bc1872a1 and ev_8a9dcbb6e2ed (the callbacks),
  ev_6474690478b6 (vtable slice), `procedure_pseudo_code` ev_212a3b6fc900 (`0x10216ce0`),
  ev_f03b8bdc3272 (`0x10216cc0`), ev_1c0a5b9337a3 (`0x10216d00`).
- **Confidence:** observed (Windows).
- **Status:** verified (Windows, static); in game through `tests/game/console.cfg`.
- **Risks:** an engine update moving the slot. The hook is a VMT swap of one slot; when the
  interface isn't found the takeover reports it in p2sr_status and the stock path stays.

### Pausing like the stock console (`IEngineVGui::ActivateGameUI`, #1016)

The client's console pauses a level exactly as the stock console does. Read with REA (Ghidra
12.1.2) on a copy of the installed `engine.dll` (SHA-256 `a9c3aa414a063df5…`, a later build
than the one above: the same functions at other addresses). Evidence bundle:
`research/rea/console_pause-1016.evidence.json`.

- **The stock path, end to end (Windows).** The console key's press reaches `Key_Event`'s bind
  handler (`0x101a8310`): for a bind of `toggleconsole` it returns without running it while one
  of six key states (`0x1068ef64` … `0x1068ef8c`, bit 3) is set, and otherwise adds the bind's
  text to the command buffer (`0x10158980`), as for any bind. `toggleconsole` (`0x100bfdf0`,
  registered at `0x1032fcd0`) asks `IsConsoleVisible` (slot 18); hidden, it jumps into
  `showconsole`'s body (`0x100bfd50`), which returns under `-noconsole` and otherwise needs
  any of: an engine check through `0x105001d8` `+0x154`, `con_enable` (its ConVar
  `0x105108e8`, value through the parent at `+0x1c`, `+0x30`), `developer` (ConVar
  `0x1068b938`, registered at `0x10336490`), `-console` or `-rpt`. The client keeps
  `developer 1` (#897), so `showconsole` always goes on to `ShowConsole` (slot 16, here
  `0x10217100`): `this->ActivateGameUI( )` through `+0xc` (slot 3, `0x10217cc0`), then the
  panel's `Activate` through `g_pGameConsole` (`0x106b8a3c`) `+4`. `ActivateGameUI` returns at
  once while bit 3 of `+0xc4` is set; otherwise it shows the GameUI panels, hides the client's
  panel and tail-calls `IGameUI` `+0x18`, `CGameUI::OnGameUIActivated` in the client, which
  sends `setpause nomsg` and then has `CBaseModPanel` open its menu
  ([frontend.md](frontend.md), "How Esc pauses the game"). So the stock console's pause is that
  activation, run inside the `toggleconsole` command the key's bind queued.
- **What the client does.** `ConsoleTakeover::pause_game` calls the same `ActivateGameUI`
  through `IEngineVGui::ActivateGameUI` (slot 3; 4 on Linux) when the client's console opens in
  a running level whose GameUI is down. While it runs, and while the console that paused stays
  open, the pause takeover's `m_keep_closed` keeps every menu closed, so only the pause
  remains, as behind the stock panel. In a running level with no client screen up, the console
  key's press is not taken at the window: it reaches `Key_Event`, its bind queues
  `toggleconsole`, and the hooked `ShowConsole` opens the client's console and pauses from inside
  that command, at the stock console's moment, behind the same key-state check. Elsewhere (a
  client screen up, the GameUI already up, the menu) the shortcut opens the console at the
  client's next frame as before; it pauses only in a running level with the GameUI down. Closing
  a console that paused calls `HideGameUI` (slot 15), as the stock `toggleconsole` does when it
  closes the panel (#1062, below); a console opened over the pause menu leaves the pause menu
  and its pause alone when it closes.
- **Signature (Windows):** VMT slot 3 of `VEngineVGui001`, the slot `ShowConsole`,
  `gameui_activate`'s callback and the key filter call.
- **Signature (Linux):** slot 4 (#287): `ShowConsole` (slot 17, `0x58aed0` in `engine.so`)
  calls its own `+0x10` before the panel's `vtable+8`, as recorded in "IEngineVGui::ShowConsole"
  above (IDA 9). No Linux binary was on this host for #1016, so it wasn't opened again.
- **How found:** `toggleconsole`'s string (`0x1036d064`) → its four references (the default
  binds in `0x101979d0`, the bind handler `0x101a8310`, the registration `0x1032fcd0`) → the
  callback's bytes → `showconsole`'s body → `ShowConsole` and `ActivateGameUI`; `con_enable`
  and `developer` from their registrations.
- **Evidence:** `search_strings` `ev_a8f28a0d3553` (`toggleconsole`), `ev_cad125c5f6cf`
  (`con_enable`); `xrefs` `ev_2cdc61d647c4`, `ev_fe9a35206372`, `ev_6f52e6c9fa83`;
  `procedure_pseudo_code` `ev_75b81fc3278a` (bind handler), `ev_120ca75219bf` (default binds),
  `ev_f907d456b242` (`ActivateGameUI`); `read_bytes` `ev_5cdcdd8451a6` (registration),
  `ev_f3b07b55a573` (`toggleconsole`), `ev_3f6eb3240668` (`showconsole`), `ev_79b6d0e57146`
  (`-noconsole`, `-console`, `-rpt`), `ev_c4f8d56a271c` (`ShowConsole`), `ev_5472002b3f28`,
  `ev_421aa679864a`, `ev_6c9ad99857d8` (the cvars); `procedure_assembly` `ev_3d6c393a6f29`
  (`EngineVGui( )` returns `0x10443ea8`).
- **Seen in the game:** `tests/game/console_pause.cfg` (Windows, hidden, 2026-12-11) in
  `sp_a1_intro3`: before, "game running, game ui down"; after `toggleconsole` the client's
  console open and "pause menu: closed, game paused, game ui up"; after its close "game
  running, game ui down"; the same for `p2sr_console open`; opened and closed over the pause
  menu, "open, game paused" stays.
- **Confidence:** observed (Windows, static and in the game); Linux slot observed in #287
  (static), not run.
- **Status:** verified (Windows).
- **Risks:** an engine update moving the slot: `pause_game` then calls the wrong method. The
  slot sits between `IsGameUIVisible` (2) and the key filter (10), both in use and checked in
  the game, so a reordering shows there first. Without the takeover's hooks (`p2sr_status` says why)
  the client's console opens without pausing.

### Closing like the stock console (`HideGameUI`, `HideConsole` and `IsConsoleVisible` of `IEngineVGui`, #1062)

#1016 paused like the stock console but the maintainer saw it still differ. #1062 compared
the two tick for tick and found and fixed the differences below. Same `engine.dll` as #1016
(SHA-256 `a9c3aa414a063df5…`), plus `client.dll` from the same install, read with REA
(Ghidra 12.1.2). Evidence bundle: `research/rea/console_pause-1062.evidence.json`.

- **Key path (Windows).** `Key_Event` (`0x101a8530`) offers a press to five handlers in order:
  `0x101a8200`, the key filter through `0x101a8260` (`IEngineVGui` slot 10, `0x102183c0`),
  `0x101a82e0` (the client, `+0x13c`), `0x101a8280`, and last the binds (`0x101a8310`). The
  key filter turns Esc into `gameui_activate` (GameUI down) or `gameui_hide` (GameUI up in a
  level), queued with `Cbuf_AddText` (`0x10158980`); every other key goes to vgui. Repeats of a
  held key don't reach the binds, so holding the console key opens or closes once, with both
  consoles (the client's shortcut ignores repeats too, `Console::on_shortcut`).
- **How the stock console closes.** Through its bind: `toggleconsole` (`0x100bfdf0`) asks
  `IsConsoleVisible` (slot 18, `0x10217120`: GameUI visible and the console panel's `+0x14`),
  then calls `HideConsole` (slot 17, `0x102170e0`: the panel's `vtable+0xc`) and tail-jumps to
  `HideGameUI` (slot 15, `0x10216f90`). Through its text entry: the console panel's entry
  (`client.dll` `0x106a2bc0`, its text-changed handler) drops a typed `` ` `` or `~` without
  Shift or Ctrl, closes the panel and posts `ClosedByHittingTilde`; the dialog's handler
  (message map at `0x102de970`) runs `gameui_hide` at once through `IVEngineClient` `+0x1a0`
  (`0x102dee00`). Esc goes through the key filter's `gameui_hide`. `HideGameUI` returns while
  bit 2 of `+0xc4` is set; in a paused level it queues `unpause`, then hides the GameUI panels.
- **Difference 1: `toggleconsole` didn't close the client's console.** It asked
  `IsConsoleVisible`, which is false while the stock panel is hidden, so it opened again
  instead of closing and unpausing. Fixed: `ConsoleTakeover` hooks `IsConsoleVisible` (true
  while the client's console holds a pause it made) and `HideConsole` (closes the client's
  console instead of the stock panel, `Console::close_for_game`), so `toggleconsole` runs its
  stock close: `HideConsole`, then `HideGameUI`, which unpauses. The key and the bind take the
  stock path end to end.
- **Difference 2: the client's own close queued `gameui_hide`.** That ran one command-buffer
  pass after the close. Fixed: the console's resume calls `HideGameUI` (slot 15) at once, as
  the stock entry's tilde close runs `gameui_hide` at once; the queued command stays only as
  the fallback without the slot.
- **Measured (Windows, hidden, 2026-12-12).** `p2sr_debug_pause_trace` prints the pause, the
  server and client ticks and times every frame; `tests/game/console_pause_parity.ps1` runs
  `console_pause_parity.cfg` (stock console with `p2sr_feature console 0`, then the client's)
  and compares: the open in both tick phases, the close, a quick open and close every frame,
  and Esc. All match. After a close, the `unpause` `HideGameUI` queues runs one or two frames
  after the command; that varies between game sessions with the stock console as with the
  client's (the same engine call queues it), so the script compares from the last paused frame
  and prints the wait. `console_pause_wakeup.cfg` pauses on the fall into `sp_a1_wakeup`'s
  chamber and then deals a killing hit: the trace and the outcome were the same with both
  consoles.
- **Signatures (Windows):** VMT slots of `VEngineVGui001` (vtable `0x1039d86c` in this build):
  15 `HideGameUI`, 17 `HideConsole`, 18 `IsConsoleVisible`, beside 16 `ShowConsole` (#287).
- **Signatures (Linux):** each one later (GCC's destructor pair): 17 `ShowConsole`, 18
  `HideConsole`, 19 `IsConsoleVisible`, all three seen in #287's notes above (IDA 9); 16
  `HideGameUI`, by the same order (inferred: no Linux binary on this host for #1062). Missing
  slots leave `toggleconsole` unable to close the client's console (`p2sr_status` says so)
  and the close falls back to `gameui_hide`.
- **How found:** `toggleconsole`'s callback (above) → its three calls through the
  `IEngineVGui` vtable; `Key_Event` from the key filter's caller; `ClosedByHittingTilde`'s
  string in `client.dll` → the message map → `0x102dee00`.
- **Evidence:** `procedure_pseudo_code` `ev_7c2781b0823c` (`Key_Event`), `ev_75b81fc3278a`
  (bind handler), `ev_8435738378…` (key filter), `ev_332a3a6e8b50` (`HideGameUI`),
  `ev_ad32997705a5` (slots 17 and 18), `ev_e229f840fa36` (`toggleconsole`), `ev_c2547681a874`
  (`Cbuf_AddText`); `read_bytes` `ev_f670714d98cd` (vtable); `client.dll`: `ev_050230b2dd38`
  (the entry's text change), `ev_43d91a2be75d` (message map), `ev_b44a10a54595`
  (`gameui_hide` run at once).
- **Confidence:** observed (Windows, static and in the game); Linux 17 to 19 observed in #287,
  16 inferred.
- **Status:** verified (Windows).
- **Risks:** a moved slot: the hooks then wrap the wrong methods. All four sit between slots
  already checked in the game (2, 3 and 10), and the parity script shows a regression.

### IGameConsole (GameConsole004)

- **Module:** the game console panel, behind the interface `GameConsole004`, which the engine
  gets from the GameUI factory in `CEngineVGui` start-up (`0x10219aa0`; the string at
  `0x1039de9c`); in Portal 2 GameUI is part of `client.dll`.
- **Function:** slot 1 `Activate` shows the panel, slot 3 `Hide` hides it, slot 5
  `IsConsoleVisible`, as the engine calls them (`vtable+4`, `+0xc`, `+0x14` above). Start-up
  (`0x10219aa0`) also calls the panel directly, without `ShowConsole`, which is where
  `-console` shows it; the engine drops the pointer at shutdown (`0x10217730`).
- **Declared in:** `src/source_sdk/client/game_console.h`.
- **Used by:** `ConsoleTakeover` hooks `Activate` as
  the backstop for the start-up path and, when the hooks go in, hides a panel that is already
  up and opens the client's console instead.
- **Signature (Windows):** `"GameConsole004"` from `client.dll`'s `CreateInterface`; slots 1,
  3 and 5.
- **Signature (Linux):** `"GameConsole004"` from `client.so` (the name is there, and the module
  exports `CreateInterface`); slots 2, 4 and 6 (#287), one later than on Windows: the engine's
  `ShowConsole`, `HideConsole` and `IsConsoleVisible` call the console at `vtable+8`, `+0x10`
  and `+0x18`.
- **How found:** the engine's uses of `g_pGameConsole` (xrefs of `0x106b89e4`) in the
  functions above; the panel's own module wasn't opened.
- **Evidence:** `xrefs` ev_0a2355f2d74d, `search_strings` ev_cbf56dd0c4aa,
  `procedure_pseudo_code` ev_d0b61aea624a (`0x10217730`), `resolve_containing_procedure`
  ev_2720cdace250 (`0x10219aa0`).
- **Confidence:** observed for the slots (from the engine's calls); inferred for the module:
  that `client.dll` exports `GameConsole004` follows from GameUI living in the client, and
  `ConsoleTakeover` checks it at runtime (it reports and stays off when the interface isn't
  there).
- **Status:** verified (Windows, static), in game through `tests/game/console.cfg`.
- **Risks:** as for `ShowConsole`.

### Key releases (`Key_Event`)

Issue #288: a movement key held while the client's console opened in a map kept the player
moving.

- **Module:** `engine.dll` (Windows); `engine.so` (Linux).
- **Function:** `Key_Event` (`0x101a82e0`, `keys.cpp` by its own allocation tag), which
  every input event goes through. Each key code has an 8-byte entry at `0x1068ecf8`: the bind
  string, then a flags byte whose bit 3 says the key is down and whose low three bits name the
  handler that took its press. An event that doesn't change bit 3 is dropped. A press is
  offered to the handlers in turn through `0x101a8240`, which records the one that took it;
  a release (event type 1) goes only to that recorded handler and then clears it, or nowhere
  when none took the press. Handler 1 is the game's binds (`0x101a80c0`): a press of a `+`
  bind runs `"%s %i\n"` (`+forward 87`), its release `"-%s %i\n"` (`-forward 87`).
  So while the game's console (or any VGUI panel) has the keys, a key held from before still
  ends its `+` command when it is let go.
- **What the client does:** a screen of the client's consumes presses at the window, so the
  engine never records them; their releases are ignored there. The window layer used to
  consume the releases too, so a key pressed in the game and let go over the client's console
  never reached `Key_Event`: `+forward` stayed on, and the next press was dropped as "no
  change". `os::always_reaches_game` (`os/window.h`) now hands every key release to the
  game, as it did focus changes, so the engine ends what it started, exactly as with its own
  console. Nothing is hooked.
- `CEngineVGui::ActivateGameUI` (`0x102178d0`, which `ShowConsole` calls first) also calls
  `IBaseClientDLL` slot 18 (`IN_ClearStates`) through the client pointer at `0x105001d8`,
  but that doesn't let go of `+` buttons: calling it when the client's console opened left a
  `+forward` on (`tests/game/console.cfg`, frame lines `buttons=0x8` after the open), so
  the client doesn't call it.
- **Signature (Windows / Linux):** none needed.
- **How found:** the string `-%s %i\n` (`0x1038b1a8`) → its one reference in the bind
  handler `0x101a80c0` → its one caller `Key_Event` → the handler dispatch `0x101a8240`.
- **Evidence:** `search_strings` ev_a0efd649de95, `xrefs` ev_17c1719a204a and
  ev_e03893f2aaf8, `procedure_pseudo_code` ev_01b0f6d2142f (`0x101a80c0`), ev_611fb4d30639
  (`0x101a82e0`), ev_e41337191775 (`0x101a8240`), ev_73d275fa3881 (`0x102178d0`),
  ev_c057ee5fc033 (`0x101f6d90`), ev_ac2044bc389a (`0x1007b410`, the client pointer).
- **Confidence:** observed (Windows, static). Linux: same engine source; the key release path
  itself wasn't traced in `engine.so` (#287 covered the takeover and the command list).
- **Status:** verified (Windows, static). A real key held over the console needs a person to
  try; the test runner can't press keys.
- **Risks:** none from the engine: a release for a key it never saw pressed is dropped by the
  bit-3 check. Windows' own `WM_KEYUP` / `WM_SYSKEYUP` handling sees releases it may not
  have seen pressed, which it ignores.

### Aliases (#1360)

- **Module:** `engine.dll` (Windows), installed build SHA-256 `a9c3aa414a063df5…` (the same
  file as #1016's notes); `engine.so` (Linux, #1365) SHA-256 `1825b391ab3ac1c9…` (December 2026 build).
- **Function:** the `alias` command's callback (`Cmd_Alias_f`, `0x101585f0`, cdecl, takes the
  `CCommand`). With no argument it prints "Current alias commands:" (`0x1037eab0`, its only
  xref), then walks the list from the global at `0x10674524`, printing each entry's name
  (`+0x4`) and value (`+0x24`) and following `+0x0`. Defining an alias walks the same list to
  replace a value of the same name, else allocates `0x28` bytes, links the entry in at the head,
  copies at most 32 bytes of name and stores a copy of the value, which ends in a newline.
  So `cmdalias_t` is `{ next; char name[32]; char* value; }` and the list is newest first.
- **Used by:** `src/engine/aliases.cpp`: `Aliases::value` walks the list for a name (ignoring
  case); `expand_aliases` splits a value at `;` and newlines outside quotes, at most
  `max_alias_depth` (8) aliases deep. `SettingsPart::stamp_key` counts a bind's commands through it.
- **Declared in:** `src/source_sdk/engine/cmd.h` (`cmd_alias`).
- **Signature (Windows):**
  `75 ? 8B 3D ? ? ? ? 68 ? ? ? ? FF D7 8B 35 ? ? ? ?`,
  one match (`0x10158604`); the list's address is at 17, the operand of `mov esi, [0x10674524]`.
- **Signature (Linux, #1365):**
  `? ? ? ? 83 C4 10 85 DB 74 ? 8D B6 00 00 00 00 8D 43 04 83 EC 04 FF 73 24`,
  one match (`0x3da02f`), in the listing branch of the callback (`0x3d9eb0`): `push "Current alias
  commands:\n"; call ConMsg; mov ebx, [0xaa389c]`, then each entry's name (`lea eax, [ebx+4]`)
  and value (`push [ebx+24h]`). The list's address is at 0, the operand of that `mov ebx`. The function's
  start (`push ebp; push edi; push esi; push ebx; sub esp, 41Ch`) is too common to sign, so the
  signature starts where it reads the list. Defining an alias does what it does on Windows:
  `strcmp` over the names from the head, else 40 bytes (`0x28`) linked in at the head, the name
  copied with a 32-byte limit (names of 32 bytes or more are refused: "Alias name is too long"),
  the value a copy ending in a newline at `+0x24`. Same layout. engine.so is stripped and built
  without PIC, so the head is an absolute address in the code.
- **How found:** REA (Ghidra 12.2): `search_strings` for "Current alias commands", `xrefs`,
  `procedure_assembly` of the function, `search_bytes` for the signature (unique). Evidence:
  `research/rea/alias-1360.evidence.json`.
- **Seen in game:** `tests/game/aliases.cfg` (Windows): `p2sr_debug_alias +p2sr_test_both`
  printed the value the script defined, `"+jump; +use"` with its newline; an unknown name
  printed none. On Linux (#1365, a hidden copy in WSL) it printed `"+jump; +use \n"`: the Linux
  game puts a space after each argument, the last one too, before the newline. The space goes when
  a value is split into commands (`trimmed`). An unknown name printed none, and `p2sr_status` had
  no "aliases:" line.
- **Confidence:** observed. **Status:** verified (Windows, static and in game; Linux, static and in game).
- **Risks:** the walk reads only the head global and each entry's three fields; a name of 32
  bytes or more is never matched, as the game cuts names there.

### Help text in full (`help_formats`, `help_format_full`, #1630)

- **Module:** `engine.dll` and `vstdlib.dll` (Windows); `engine.so` and `libvstdlib.so` (Linux). These
  copies, in `research/rea/bin/help-text/`: `engine.dll`
  `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f`, `vstdlib.dll`
  `3cc4e4e376c1fc6bf490225aac20abbf3d63cee64d35bb1946e67191d9c12eef`.
- **Function:** the format `"%-80s - %.80s\n"`, at `0x103ea4e0` in the engine and `0x100249d8` in
  vstdlib. In each module one function uses it (`0x10278e10`, `0x10010f80`): it prints a variable's name,
  value, default and limits, or a command's name, then the description if there is one. `%.80s` is what
  cuts the description; the function hands `ConMsg` the whole text.
- **Who prints with it:** in the engine `help` (`0x10168810`), a variable typed without a value
  (`0x10168a60`), `toggle` (`0x10168f70`), `findflags` (`0x101686a0`) and the list of variables that differ
  from their default (`0x101684f0`); in vstdlib `find` (`0x100068d0`), its one caller. Both copies are
  needed.
- **Used by:** `src/fixes/visuals/help_text.cpp` (`HelpText`), always on.
- **Declared in:** `src/source_sdk/tier1/convar.h`, once for each of the two modules.
- **Signature (Windows):** `25 2D 38 30 73 20 2D 20 [1: 25 2E 38 30 73 0A 00]`, the whole text with its end.
  From mark 1 on, `help_format_full` (`"%s\n"` and its end) replaces
  `%.80`. The new text is shorter, so it stays within the old one.
- **Signature (Linux):** the same text, once each in `engine.so` (`1825b391…`, `0x7d7b8c`) and `libvstdlib.so`
  (`e75a31dd…`, `0x46955`). One function in each uses it: `0x5b6320`, called by `help` (`0x4060a0`), the list of
  changed variables (`0x406d30`) and four more, and `0x29ec0`, called by `find` (`0x138b0`) alone (read in IDA).
- **Matches:** 1 in each Windows module, 1 in each Linux one.
- **How found:** a search for `%.80s` in the install's DLLs, then the references to the text and the
  callers of the two functions.
- **Evidence:** vstdlib: `27779f06a656` (search_bytes), `821b96324e6b` (xrefs), `b3f8a3c0fa7b`
  (pseudocode), `bdd3207c2e11` (callers), `80969067ca00` (`find`). Engine: `83a618545271` (search_bytes),
  `21a26cf2bcd5` (xrefs), `dcf48f6f6985` (the function), `51786023fbb0` (callers), `6d7ade176836` (their
  pseudocode). Bundle: `research/rea/help-text-1630.evidence.json`.
- **Confidence:** `observed`.
- **Status:** `verified in game` (Windows): `tests/game/help_text.cfg` prints the 363 characters of
  `m_customaccel`'s description whole from `help`, from the name alone and from `find`, where a build without
  the fix stops after 80, and `sv_cheats`' short line is the same in both. The same on Linux (WSL, 2026-12-23).
- **Not covered:** `cvarlist` has a format of its own and copies each description into a 128 byte buffer
  first (`0x10168080` for variables, `0x10168240` for commands, the copy in `0x10167fa0`; `4905ec6a15fa`,
  `b08eb5d7ad3e`), so its lines, and the file `cvarlist log` writes, still stop after 127 characters.
- **Risks:** a game update that changes the text: the signature misses, that module keeps the stock
  format, and `p2sr_status` says so.

## A hidden command still runs

The old names of renamed commands are registered with `FCVAR_HIDDEN`: completion leaves them out,
and binds and scripts that name them keep working (#1771).

- **Dispatcher (Windows):** `engine.dll` (`a9c3aa41…`), `0x10158f70`, found by the references (`0x101592aa`,
  `0x1015931c`) to its text `Unknown command "%s"\n` (`0x1037ec84`). It refuses a command it found as unknown only
  for flag 2 (`FCVAR_DEVELOPMENTONLY`) and never tests `0x10` (`FCVAR_HIDDEN`).
- **Signature:** none, only a flag of our own commands.
- **Evidence:** `ev_058d29580d52` (pseudocode).
- **Confidence:** `observed`; not read on Linux.

## Running a command (#2203)

Demos say which commands ran and which the game refused, so the client listens where the console is done with one.

- **Modules:** `engine.dll` (Windows), `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f`; `engine.so` (Linux),
  `1825b391ab3ac1c9…` (first 16). The addresses are Windows' unless they say otherwise.
- **`Cmd_ExecuteCommand`** (`0x10158f70`, cdecl: the split-screen slot, the `CCommand`, the source, the client's slot) runs
  one command. The source is 0 for a connected client's string command and 1 for the console's own. It returns the
  command that ran, or the variable it handled, also when the variable kept its value. Null: an empty command, an alias (it
  queues what that stands for), an unknown name, `FCVAR_DEVELOPMENTONLY`, a server's command without
  `FCVAR_SERVER_CAN_EXECUTE`, a cheat command with `sv_cheats` 0 in multiplayer or challenge mode, a single-player command in
  multiplayer, and a coop guest's `FCVAR_GAMEDLL` command, which goes to the host.
- **Its callers:** `Cbuf_Execute` (`0x1015936c`) and `exec` (`0x10159530`) give a command that ran to the demo recorder's
  slot 8, `RecordCommand( const char* )`, unless it is `FCVAR_DONTRECORD`. They do so whether or not a demo records:
  the recorder's function (`0x1007d7b0`) looks at `IsRecording` itself and then writes a `dem_consolecmd`. The third caller
  (`0x101298f0`) runs a client's string command, with source 0.
- **Used by:** `src/engine/bridge/command_watch.cpp` (`CommandWatch`): the recorder's slot 8 for what ran, the function itself for
  what was refused.
- **Declared in:** `src/source_sdk/engine/cmd.h` (`Cmd_ExecuteCommand`), `src/source_sdk/engine/demo.h` (`RecordCommand`).
- **Signature (Windows):** `55 8B EC 57 8B 7D 0C 8B 07 85 C0 74 48 B8`, one match. Slot 8 needs none.
- **Signature (Linux):** `55 89 E5 57 56 53 83 EC 2C 8B 75 0C 8B 3E`, one match, `0x3dab10`. It has the same four arguments, all
  on the stack. Slot 8 is the same there: `0x3db160`, which `Cbuf_Execute` and `exec` share, runs a command with source 1,
  asks for `FCVAR_DONTRECORD` and calls the recorder at `+0x20` with the text at `+8` of the `CCommand`.
- **How found:** REA (Ghidra) from the text `Unknown command "%s"\n` (above), then its callers. Linux: the one function that uses the
  same text and its two callers, read with capstone, since REA on Windows doesn't open ELF files.
- **Evidence:** `ev_a761c4910761` (pseudocode), `ev_afecd95f98b8` (assembly), `ev_a7e13d4612ca` (bytes), `ev_9bf170091c0c` and
  `ev_e9a3c18839f4` (callers), `ev_538ffbcfcb19` (`Cbuf_Execute`), `ev_cf89601725b7` (`exec`), `ev_376da6c9b57f` (`RecordCommand`),
  `ev_036eed46ee3f` (the recorder's table).
- **Confidence:** `observed`.
- **Risks:** without slot 8 a demo says `commands: not seen` and why.

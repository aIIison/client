# Raw mouse: the game's mouse path (#1162, Linux #1165)

The raw mouse thread (`raw_mouse_thread`, `src/platform/raw_mouse.{h,cpp}` and
`src/os/raw_input*.{h,cpp}`) takes the mouse's raw input away from the game's window and hands the
deltas back where the game reads them: through the input system's own getter on Windows, in the
launcher's own sums on Linux ("Linux: the thread" below). This note has every slot and offset it
depends on. The client doesn't check the code that shows an offset, so after a game update compare it
with the one given here. Format: [README](README.md). The research it builds on is #1158, sections 2
and 4, and [latency.md](latency.md).

## Binaries

Build 27196539 (see [latency.md](latency.md), "The build check").

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/inputsystem.dll` | `1f7315aadc1d198ca5b5d8d142aaa130cbda6ba0d7c55a4557bc7a264e18f77c` | every fact below |
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` | the getter's caller |
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | the window class |

All analysis with REA 7.1 (Ghidra 12.2) on copies in `research/rea/bin/raw-input-1162/`. The
searches below were rerun for this note and exported to
`research/rea/raw_mouse_1162.json`.

## The stock path, in short

- `CInputSystem::AttachToWindow` (`0x10003390`) subclasses the game's window (the old window
  procedure at `+0x98c`, the window at `+0x990`) and, when raw input is supported (`+0x3db8`),
  registers the mouse: `{ usUsagePage 1, usUsage 2, dwFlags RIDEV_INPUTSINK (0x100), hwndTarget
  DAT_10022098 }`. That global has one read and no write, and its bytes are 0, so `hwndTarget` is
  null. Windows accepts it: in a hidden game run (`tests/game/raw_mouse.cfg`, 2026-12-14) the
  thread read the game's registration with `GetRegisteredRawInputDevices` before taking the mouse
  and `p2sr_feature raw_mouse_thread` printed "game had 0x100" (`RIDEV_INPUTSINK`), so the
  registration exists and stop puts it back as it was.
- The subclassed window procedure (`0x10002640`) handles `WM_INPUT` with `GetRawInputData(lParam,
  RID_INPUT, buffer, 0x28, 0x10)` and, for a mouse record, adds `lLastX` to `+0x3dbc` and `lLastY`
  to `+0x3dc0`. It doesn't look at `usFlags`. Buttons and the wheel come from the legacy messages
  (`WM_LBUTTONDOWN` … `WM_XBUTTONDBLCLK`, `WM_MOUSEWHEEL`), which it turns into button events by
  the `MK_` mask in `wParam` (state based: a button not in the mask is released, one in the mask is
  pressed if it wasn't down; a `*DBLCLK` posts a double-click event). `MK_SHIFT` and `MK_CONTROL`
  are ignored.
- `PollInputState` (slot 12, `0x10003540`) pumps the thread's messages with `PeekMessageA` and
  `DispatchMessageA` (`0x10002210`), so every report waiting is summed there, once per read.
- The client reads the sums once per mouse sample (`client.dll 0x1015a220`, the
  accumulated-deltas read): with `m_rawinput` set it calls slot 50; otherwise it uses its own
  cursor sums.
- `engine.dll` registers the game window's class "Valve001" (`0x101fe0b0`) with style 0x28,
  `CS_DBLCLKS | CS_OWNDC`, so the window gets double clicks; the thread's posted messages follow
  Windows' double-click rule (`LegacyMouse`).

## Vtable slots

`CInputSystem`'s vtable is at `0x10018394`. The slot pointers 36 to 50 (`0x10018424`, 60 bytes,
REA `read_bytes`, evidence `ev_0a96df759129`) are `0x100014d0 0x10001520 0x10002440 0x10001340
0x10001350 0x10001360 0x100019d0 0x100038c0 0x100019f0 0x10001870 0x10001a30 0x10001ab0
0x100018d0 0x10001a10 0x10001a80`.

### IInputSystem::PollInputState (slot 12)

- **Module:** `inputsystem.dll` (Windows), `inputsystem.so` (Linux).
- **Function:** `PollInputState`, `0x10003540` (RVA `0x3540`), on Linux `0x11d80`. Already in
  [latency.md](latency.md) and hooked by `KeyReleases`.
- **Used by:** `RawMouse::PollInputState` (`src/platform/raw_mouse.cpp`): after the original, it
  latches the thread's sums (the same read the pump would have summed their `WM_INPUT` in) and
  checks whether the game holds the mouse. The hook chains with `KeyReleases`'s (`VmtHook`).
- **Signature (Windows):** n/a, a vtable slot; `install` checks that the slot lies in the module. What it
  holds by then is usually the hook of `KeyReleases`.
- **Signature (Linux):** n/a, the same slot and the same check.
- **Matches:** n/a.
- **How found:** [latency.md](latency.md).
- **Evidence:** [latency.md](latency.md).
- **Confidence:** observed.
- **Status:** verified.
- **Risks:** none new.

### IInputSystem::GetAttachedWindow (slot 41)

- **Declared in:** `src/source_sdk/inputsystem/input_system.h` has the field,
  `CInputSystem::m_hAttachedWnd` (`+0x990`). The function isn't declared: nothing calls it.
- **Module:** `inputsystem.dll` (Windows).
- **Function:** `GetAttachedWindow`, `0x10001360` (RVA `0x1360`): `mov eax, [ecx+0x990] ; ret`.
- **Used by:** `RawMouse::game_window` reads the field; the thread posts the legacy messages
  to that window and checks it for the foreground.
- **Signature (Windows):** n/a, a vtable slot. Its whole code: `8B 81 90 09 00 00 C3`.
- **Signature (Linux):** none, not needed: SDL says whether the game holds the mouse.
- **Matches:** 1 in the whole image (`0x10001360`, `search_bytes`, `ev_0c3a044ce792`).
- **How found:** `AttachToWindow` (`0x10003390`, found from its `SetWindowLongW` and
  `RegisterRawInputDevices` imports) stores the window at `+0x990`; slot 41's two instructions
  return it.
- **Evidence:** `ev_0a96df759129` (the slot), `ev_0c3a044ce792` (the match).
- **Confidence:** observed.
- **Status:** verified.
- **Risks:** a game update that moves the field: the client would read something else there. It
  shows in this code.

### IInputSystem::SetCursorIcon (slot 44)

- **Declared in:** `src/source_sdk/inputsystem/input_system.h` has the field,
  `CInputSystem::m_hCursor` (`+0x3e60`), and not the function.
- **Module:** `inputsystem.dll` (Windows).
- **Function:** `SetCursorIcon(HCURSOR)`, `0x100019f0` (RVA `0x19f0`): stores the cursor at
  `+0x3e60` and calls `SetCursor`. The input stack (`0x100010b0`) calls it with 0 when the cursor
  is hidden.
- **Used by:** `RawMouse::game_window` reads `m_hCursor`: null means no cursor,
  so no menu, console or client screen that shows one.
- **Signature (Windows):** n/a, a vtable slot. It starts with
  `55 8B EC 8B 45 08 50 89 81 60 3E 00 00 FF 15`.
- **Signature (Linux):** none, not needed: SDL says whether the game holds the mouse.
- **Matches:** 1 (`0x100019f0`, `ev_0a9f8efd8b75`).
- **How found:** the input stack's recompute (`0x100010b0`, see [frontend.md](frontend.md)) calls
  slot 44 with the cursor or 0, then 46 or 47; slot 44's body.
- **Evidence:** `ev_0a96df759129`, `ev_0a9f8efd8b75`.
- **Confidence:** observed.
- **Status:** verified.
- **Risks:** as above.

### IInputSystem::SetMouseCapture (slot 46)

- **Declared in:** `src/source_sdk/inputsystem/input_system.h` has the field,
  `CInputSystem::m_hCaptureWnd` (`+0x3dc4`), and not the function.
- **Module:** `inputsystem.dll` (Windows).
- **Function:** `SetMouseCapture(HWND)`, `0x10001a30` (RVA `0x1a30`): compares and stores the
  window at `+0x3dc4`; `SetCapture` only when the game's window is in the foreground,
  `ReleaseCapture` otherwise. Slot 47 (`0x10001ab0`) calls it with 0.
- **Used by:** `RawMouse::game_window` reads `m_hCaptureWnd`: non-null while the
  game holds the mouse.
- **Signature (Windows):** n/a, a vtable slot. It starts with
  `55 8B EC 56 8B 75 08 57 8B F9 39 B7 C4 3D 00 00`.
- **Signature (Linux):** none, not needed: SDL says whether the game holds the mouse.
- **Matches:** 1 (`0x10001a30`, `ev_9a8011de8de3`).
- **How found:** the input stack's recompute calls slot 46 with `GetAttachedWindow` when the
  mouse is captured and slot 47 when it isn't.
- **Evidence:** `ev_0a96df759129`, `ev_9a8011de8de3`.
- **Confidence:** observed.
- **Status:** verified.
- **Risks:** as above.

### IInputSystem::GetRawMouseAccumulators (slot 50)

- **Declared in:** `src/source_sdk/inputsystem/input_system.h`.
- **Module:** `inputsystem.dll` (Windows).
- **Function:** `GetRawMouseAccumulators(int& x, int& y)`, `0x10001a80` (RVA `0x1a80`): copies
  `+0x3dbc` and `+0x3dc0` out, zeroes them, `ret 8`.
- **Used by:** `RawMouse::GetRawMouseAccumulators` hooks the slot: the original (the game's own
  sums, non-zero only for reports its window got before the thread took the mouse or after the
  game registered it again), plus the latched thread sums. A non-zero original while the thread
  runs asks it to take the registration back (at most once every 100 reads).
- **Signature (Windows):** n/a, a vtable slot; `install` checks the slot and its target lie in
  the module. It starts with `55 8B EC 8B 81 BC 3D 00 00 8B 55 08 89 02 8B 81 C0 3D 00 00`.
- **Signature (Linux):** none, not needed: SDL says whether the game holds the mouse.
- **Matches:** 1 (`0x10001a80`, `ev_94ce2b574006`).
- **How found:** the `WM_INPUT` branch of the window procedure (`0x10002640`) adds to
  `+0x3dbc`/`+0x3dc0`; slot 50 is the one reader. `client.dll 0x1015a220` calls it at vtable
  offset 200 through the input system pointer `DAT_109a9284` when `m_rawinput` (`0x109e8040`) is
  set. (#1158 named `0x1015a610` as the caller; in this build that is the `m_rawinput 0` cursor
  path.) Two more callers read it only to zero the sums, and drop what they got (#1640):
  `0x10159a70`, which takes the mouse (sets the active flag, `+6`), and `0x1015a080`
  (`in_mouse.cpp`), which clears both players' sums while it is active. `ev_c8bcbd353b4d`.
- **Reads around a map load (#1640), from a log of every read with its call stack:** the menu's
  mouse taken (`0x10159a70`); the menu's level shutdown and, in the same frame, one clear
  (`0x1015a080`); about 3 s without a read; `LevelInitPostEntity`, where a challenge mode snap sets the
  divider; the map's mouse taken (`0x10159a70`); then the reads that turn the view
  (`0x1015a220`). So the map's first read comes after the divider. A hidden game with no focus never
  takes the mouse and reads nothing; one on a desktop of its own does (#1391).
- **Evidence:** `ev_0a96df759129`, `ev_94ce2b574006`.
- **Confidence:** observed.
- **Status:** verified; seen in game only as far as `p2sr_status` shows the row installed and the
  thread running (a hidden run has no mouse).
- **Risks:** an update that moves the slot. A second caller of slot 50 would also get the thread's
  sums, as it would get the stock ones.

### mouse_taken, mouse_cleared

- **Module:** `client.dll` (Windows).
- **Function:** the two calls of slot 50 whose result is dropped: at `0x10159af1` in `0x10159a70`,
  which takes the mouse (after a map load, and after a menu), and at `0x1015a0fd` in `0x1015a080`,
  which clears both players' sums while a level is left. Each function returns right after its call.
- **Used by:** `RawMouse::GetRawMouseAccumulators` compares its return address with the end of each
  call (4 bytes in). Such a read empties the sums as before, but isn't counted and doesn't go through
  the count divider (#1645): what the hand did during a load would otherwise stay in the divider's
  carry and shift the map's first snap. Any other caller is divided. It is `ignore_next` on Linux, below.
- **Signature (Windows):** `F8 50 FF D2 5E 5F 8B E5 5D C3`
  and `F8 52 FF D0 5E 5F 8B E5 5D C3`.
- **Signature (Linux):** none, not needed.
- **Matches:** 1 each.
- **How found:** the callers of slot 50 (`+0xc8`) through the input system pointer. The third one,
  `0x1015a220`, turns the view: it converts what it read to floats.
- **Status:** verified in game: `viewsnaps_first_input.ps1` shows the read count without them.
- **Risks:** when one isn't found, `viewsnaps` is unavailable with its reason in `p2sr_status`; the
  raw mouse thread isn't affected. Another plugin that hooks slot 50 above the client hides the caller:
  then every read is divided, as before #1645.

## m_rawinput

`RawMouse::install` finds the client's `m_rawinput` ConVar by name (`ICvar::FindVar`). With it at
0 the client never calls slot 50; the thread keeps summing (as the stock window procedure keeps
summing `+0x3dbc`), so a switch to 1 gets the same first read either way, and legacy messages stay
on.

## The mouse settings

How far the view turns for a count, read in `client.dll` for the viewsnaps (#1396,
[viewsnaps.md](../viewsnaps.md)).

| cvar | Registration in `client.dll` (static initializer near `0x106f2f00`) | Effect |
|---|---|---|
| `sensitivity` | `ConVar("sensitivity", "3", 0x80, …, bMin=1, fMin=0.0001 (0x38d1b717 at 0x10741d44), bMax=1, fMax=1e7 (0x4b189680 at 0x107797f0))` | Stock minimum is **0.0001**. srconfigs' `+customsens 0` clamps to 0.0001. That is where srconfigs' "held" sensitivity comes from. |
| `m_yaw` | `ConVar("m_yaw", "0.022", 0x80, "Mouse yaw factor.")`: the 4-argument constructor, with no bounds and no vtable override | `m_yaw 0` is a real, exact stock **yaw lock**. |
| `m_pitch` | `ConVar("m_pitch", "0.022", 0x8080 /*ARCHIVE \| SS*/, "Mouse pitch factor.")`, then its vtable is replaced (`mov [0x109e8250], 0x1077960c`). Slot 19 (`0x1015a110`) is a `GetFloat` override. | Without `sv_cheats`, the override returns **+0.022 if the base value is > 0, otherwise −0.022** (floats at `0x1077972c` and `0x10779728`). It finds `sv_cheats` by name (`0x10742cf4`). |
| ApplyMouse's pitch factor | Our own `apply_mouse_acos` signature contains `mov eax, [edx+0x4c]; call eax; fmul [ebp+0x18]`. `0x4c / 4` is slot 19, the override above, multiplied by `mouse_y`. | The game always turns pitch by **±0.022 × sensitivity** per count. **`m_pitch 0` does not lock pitch; it inverts it.** A tiny `m_pitch` gives +0.022. Stock has **no exact pitch lock** without cheats. |

- **Stock pitch locks.** The best stock "pitch lock" is the one srconfigs uses: sensitivity
  0.0001, the minimum, with `m_yaw` carrying the turn. Pitch still moves 0.0001 × 0.022 =
  2.2e-6° per game count. srconfigs reduces that to 4.4e-9° per raw count, because
  `sar_dpi_scale` divides **both** axes. For a `sens_horiz_only_snap` turn the scale is about 45,
  which gives 4.9e-8° per raw count.
- **Stock yaw locks.** The exact stock "yaw lock" is `m_yaw 0`. srconfigs' `sens_vert_only` uses
  it, and so does any snap whose yaw change is 0.

## What the thread does with the mouse

- It registers `{ 1, 2, RIDEV_INPUTSINK, its own message-only window }`, so Windows sends every
  mouse report to it. `RIDEV_NOLEGACY` is added only while the game holds the mouse (captured, no
  cursor, `m_rawinput` 1) and its window is in the foreground (`SetWinEventHook`,
  `EVENT_SYSTEM_FOREGROUND`). Then Windows makes no `WM_MOUSEMOVE` or button messages and the
  thread posts `WM_*BUTTON*`, `WM_XBUTTON*`, `WM_MOUSEWHEEL` and `WM_MOUSEHWHEEL` to the game's
  window as Windows would (the `MK_` mask, double clicks, swapped buttons, the wheel's screen
  coordinates). Before switching, it reads every report waiting under the old registration.
- It adds a batch's deltas only while the game's window is Windows' foreground (#1391), and asks
  `GetForegroundWindow` for every batch that moved. The hook's events only say when to look
  again: a copy kept from them could stay "not in front" after an alt-tab back in, and then every
  report was dropped while the game held the mouse (#1471). A batch that finds the copy wrong
  corrects it and wakes the thread to fix the registration. The input system's own
  `WM_ACTIVATEAPP` handling (in the window procedure `0x10002640`: a joystick poll timestamp on
  activation, `ResetInputState` (slot 28, `0x10003420`) on deactivation) never touches the raw
  input registration.
- `GetRawInputBuffer` returns the 64-bit `RAWINPUT` layout in a WOW64 process (a 24-byte header,
  records aligned to 8); a native 32-bit process gets the 16-byte header (`for_each_raw_mouse`).
- Stop (the row off, or the client's shutdown) puts the game's registration back exactly as it
  was read, or removes the mouse's when there was none, before the thread reads what is left.

## A button's release (#2398)

- **Module:** `inputsystem.dll`, the window procedure (`0x10002640`) and the function that every button message ends in
  (`0x10002380`). It goes through the five buttons by the message's `MK_` mask. A button in the mask goes to the press
  handler (`0x10002100`), which adds an event only when the button's held bit is clear. A button that isn't in it and
  has the bit gets a release event.
- **A lost release:** a press whose release never reached the window makes the next press nothing. The Restart key on
  Mouse 4 had to be pressed twice when the button came up during the load, while the client's loading screen took the mouse.
- **A button that is up and still named:** Windows fills the mask from the buttons whose messages the game's thread got. The
  mouse thread takes them from it while the game holds the mouse, so a release then leaves the button in the mask of every
  later mouse move, until it is pressed again with Windows' messages on. The first move after a load restarted the level a
  second time, and the game then held the button, so the next press was lost.
- **What the client does:** `src/os/window_windows.cpp` keeps the buttons that went down for the game, by their own
  messages. A mouse message names only those to the game, so a move presses nothing, and neither does a click on a screen.
  The release of one of them reaches the game even when a screen took it. On Linux SDL's event names one button, so
  `src/os/window_linux.cpp` keeps a bit for each.
- **How found:** a player's demos with Restart on Mouse 4. First each press that is in them restarted, so the others never
  became a command. With only the release fixed, 7 of 83 restarts came at tick 12, the first input after the load, each
  one straight after a normal one. Then the code above, disassembled with capstone from the installed file.
- **Confidence:** the game's side observed; that Windows' mask is what named the button is inferred from the demos.
  **Status:** Windows verified in the game (`tests/game/mouse_restart.cfg`, which fails without
  it); Linux not tried in the game.

## A level's start (#2402)

After a load from the menu the game takes the mouse once the level shows, and drops what the hand did until then
(`mouse_taken`). On a restart from inside a level it keeps the mouse through the load, and drops nothing: the first read
that turns the view has the whole load in it. In a hidden game with 2,500 counts a second, that was 505 counts (11 degrees)
before the level's first frame.

The level also runs before anyone sees it: at 300 fps its first picture came 0.27 s after its first frame, at tick 84
instead of 68, in every restart. The view turned in that time too, by up to 17 degrees at 10,000 counts a second.

So the client drops the sums itself (`LoadMoves`): at `LevelInitPostEntity`, as the next read may come before a poll, and at
every `PollInputState` from there until one finds that a picture has shown since the level's first frame
(`RenderHook::shown_since`). It empties the latch, the input system's own sums (`+0x3dbc`, `+0x3dc0`) and, on Linux, the
launcher's (`+0x24`, `+0x28`), so it works with the thread on or off. An instant restart has only the last part. With the
same mouse, the view then stays at 0 until the first picture. Only movement is dropped: keys and buttons aren't touched.
With `m_rawinput` 0 the game turns the view by the cursor instead, which this doesn't change.

## Linux: the count divider's read (#1289)

The Linux client never asks the input system for raw sums. It reads the mouse from the engine client,
whatever `m_rawinput` is. The viewsnaps' count divider acts on that read, with the mouse thread on or off.

| File | SHA-256 |
|---|---|
| `portal2/bin/linux32/client.so` | `4fac338d52f587c0582eae527e6f1ecb000dbed19d160e75209b60bf3e603d76` |
| `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` |
| `bin/linux32/launcher.so` | `279807f46fe2c9cd62b1c1ff6c17118b9b81257f6aeb54874d89c74967c8757b` |
| `bin/linux32/inputsystem.so` | `68637105028c5444261d8b6c0a81c7416239a655bf49185d97d7d6e37fe28830` |

Read in IDA 9 (idalib), statically.

- `launcher.so`'s `CSDLMgr` (vtable `0x49a24`) pumps SDL's events (`0x395f0`) and adds each
  `SDL_MOUSEMOTION`'s `xrel` and `yrel` to `+0x24` and `+0x28`. Its slot 21, `0x36800`, hands the
  sums out as whole numbers, times the window's scale (`+0xd0`, `+0xd4`), and zeroes them. It
  ignores its third argument.
- `engine.so`'s `CEngineClient` (vtable `0x74e504`) slot 161, `0x38a240`, only forwards to that.
- `client.so`'s `C_Paint_Input` calls slot 161 in two places. AccumulateMouse (its slot 25,
  `0xb59310`, the call at `0xb5939a`) passes 0 and adds the counts to the player's sums, which
  MouseMove (`0xb594f0`) scales by the sensitivity and gives to ApplyMouse. ActivateMouse (slot 26,
  `0xb58590`, the call at `0xb585eb`) passes 1 and drops the counts: it empties the sums when the
  game takes the mouse.

### IVEngineClient::GetMouseDelta (slot 161)

- **Declared in:** `src/source_sdk/engine/engine_client.h`.
- **Module:** `engine.so` (Linux). `IVEngineClient`, `VEngineClient015`.
- **Function:** `GetMouseDelta(int& x, int& y, bool ignore_next)`, `0x38a240`.
- **Used by:** `RawMouse::GetMouseDelta` hooks the slot: the original, then the count divider. A
  read with `ignore_next` set is passed on as it is and isn't counted: its counts never turn the view.
- **Signature (Linux):** n/a, a vtable slot. The whole function:
  `A1 ? ? ? ? 0F B6 4C 24 10 8B 10 89 44 24 04 89 4C 24 10 FF 62 54`; its last byte is the launcher's
  slot 21 (`+0x54`).
- **Signature (Windows):** none, the divider acts on slot 50 above.
- **What it leads to:** its first instruction loads the engine's pointer to the launcher's object, 1
  byte in (`launcher_place`).
- **Matches:** 1.
- **Risks:** an update that moves the slot. When the function there isn't the engine's, or its bytes 1
  to 4 aren't the address of one of the engine's variables, nothing is hooked, and `viewsnaps` and the
  thread are unavailable with their reasons in `p2sr_status`.

## Linux: the thread (#1165)

What the stock game does with each report of the mouse, all on its main thread:

- The launcher asks SDL for relative mouse mode (`0x36b70`) while the game holds the mouse and
  `m_rawinput` is 1. SDL then takes its motion from XInput 2's raw motion events, which it asked for
  on the root window when it started, and drops the ordinary motion events.
- The engine's input step (`engine.so`, `0x5764d0`) calls the launcher's event pump (`CSDLMgr` slot 18,
  `0x395f0`), then the input system's `PollInputState` (slot 12), then hands every event to the
  game. A report goes through X, SDL, the launcher's queue, the input system's queue and the
  game's event handlers, one by one, although only the launcher's sums turn the view.
- One pump takes at most 100 events. The next one that waits is read and thrown away, and a
  report's counts with it. With enough reports for each pump, the stock game loses counts.

What the client does (`src/os/raw_input_linux.cpp`):

- The thread opens an X connection of its own to SDL's server and asks for the same raw motion. Since
  XInput 2.1 a server sends it to everyone who asks, also while another client has grabbed the
  pointer; an older server leaves the mouse with SDL. It sums the first two axes in whole counts, as
  SDL does.
- While SDL holds the mouse for the focused window (`SDL_GetRelativeMouseMode`,
  `SDL_GetKeyboardFocus`), the client takes raw motion out of what SDL asked its connection for
  (`XIGetSelectedEvents`, `XISelectEvents`), so no report comes to the main thread. When the game lets go of
  the mouse, or the row goes off, SDL's own request goes back as it was.
- It takes the mouse only once a report has come over the new connection from a device that says how
  far it moved. A server that sends it nothing, or a device that says where it is (a tablet, the
  mouse of some virtual machines), stays with SDL.
- After each `PollInputState` the sums go into the launcher's own (`CSDLMgr` `+0x24`, `+0x28`), where the
  pump would have put them. The scale, the zeroing and the count divider's read stay the game's.
- At the moment the mouse changes hands, a report on its way may be missed or, less likely, count
  twice. The game drops its first read after it takes the mouse anyway.
- A savestate stops the thread as it stops every other. Loading one while reports came worked 12 times in
  a row, and the game read every count sent after it.
- The libraries are the ones SDL has loaded. Their few structs are declared in the file, so a build
  needs no X headers.

### CSDLMgr::GetMouseDelta (slot 21)

- **Declared in:** `src/source_sdk/launcher/sdl_manager.h` has the two sums, `m_nMouseX` and
  `m_nMouseY`, and not the function: nothing of the client calls it.
- **Module:** `launcher.so` (Linux).
- **Function:** `CSDLMgr::GetMouseDelta`, `0x36800`: hands out the sums at `+0x24` and `+0x28` times the window's
  scale (`+0xd0`, `+0xd4`), and zeroes them.
- **Used by:** `RawMouse::latch` adds the thread's counts to the two sums. The object itself comes from the
  first instruction of `IVEngineClient::GetMouseDelta` above.
- **Signature (Linux):** n/a, a vtable slot. The whole function:
  `8B 44 24 04 66 0F EF C0 8B 54 24 08 F3 0F 2A 40 24 F3 0F 59 80 D0 00 00 00 F3 0F 2C C8 66 0F EF C0 89 0A
  8B 54 24 0C F3 0F 2A 40 28 F3 0F 59 80 D4 00 00 00 F3 0F 2C C8 89 0A C7 40 28 00 00 00 00 C7 40 24 00 00
  00 00 C3`.
- **Signature (Windows):** none, the counts go through slot 50 above.
- **Matches:** 1.
- **How found:** `CEngineClient`'s slot 161 jumps to it (`+0x54` of the launcher's vtable).
- **Evidence:** read in IDA 9 (idalib); in the game, `tests/game/mouse_cost.ps1` sends counts and reads
  the same ones back through it.
- **Confidence:** observed.
- **Status:** verified in game.
- **Risks:** an update that moves the sums: the client would add the counts somewhere else in the object. It
  shows in this code.

## Linux: what a fast mouse costs (#1165)

`tests/game/mouse_cost.ps1` measures it without a mouse and without anyone at the computer. It starts a
hidden game with a small library preloaded (`tests/game/mouse_feed_linux.cpp`). The library puts reports
into what the game's X connections read, as the server would have sent them: raw motion for each
connection that asked for it, and the ordinary motion event for the game's window. It times the three
calls of the engine's input step on the main thread, and compares the counts it sent with those the
game read from the launcher. The library finds that step by its code
(`83 EC 28 A1 ? ? ? ? 8B 10 50 FF 52 48 A1 ? ? ? ? 8B 10 89 04 24 FF 52 30`, 1 match).

2026-12-23, Ryzen 7 7800X3D, Ubuntu in WSL2 with Xvfb, `sp_a1_intro3` at `fps_max 300` with nothing
drawn, two rounds of 4 s a rate. What the reports add to the main thread's input:

| Reports a second | Row off | a report | Row on | a report |
|---:|---:|---:|---:|---:|
| 1000 | 4.1 ms/s | 4.1 us | 0.8 ms/s | 0.8 us |
| 4000 | 8.6 ms/s | 2.2 us | 1.8 ms/s | 0.5 us |
| 8000 | 14.8 ms/s | 1.9 us | 2.5 ms/s | 0.3 us |

The game read every count sent, on and off. What is left with the row on is the ordinary motion
event, which SDL reads and drops. The mouse thread itself took 142 ms/s at 8000 reports a second, on
another core: it wakes for almost every report, so that a read never misses one that has come. Part
of that is the test's own work in its `poll`.

With all of the main thread's time instead of the input's, runs differ by more than the mouse costs.

Without a thread, joining all of a pump's reports into one event saved only a third (13.2 to 9.1 ms/s
at 8000, without the ordinary motion events): most of the cost is in X and SDL, once for each report.

The stock game also lost counts in one run on a busy computer, when more than 100 events waited for a
pump: at 4000 a second it read 15,986 of 15,989, and at 8000 a second 31,975 of 31,991.

Not tested, as only a real mouse and screen could show it:

- A real X server's raw motion reaching the second connection while SDL has grabbed the pointer, under Xorg,
  XWayland and gamescope. If it doesn't come, SDL keeps the mouse.
- A real fast mouse, and how it feels.

## Open questions

- Whether the Steam overlay's input blocking reads `GetRawInputData` only: with the thread, mouse
  look reads `GetRawInputBuffer`. The maintainer's hand test checks the overlay.

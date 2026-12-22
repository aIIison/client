# Raw mouse: the input system's mouse path (#1162)

The raw mouse thread (`raw_mouse_thread`, `src/platform/raw_mouse.{h,cpp}` and
`src/os/raw_input*.{h,cpp}`) takes the mouse's raw input away from the game's window and hands the
deltas back through the input system's own getter. This note has every slot, offset and byte
check it depends on. Format: [README](README.md). The research it builds on is #1158, sections 2
and 4, and [latency.md](latency.md).

## Binaries

Build 27196539 (see [latency.md](latency.md), "The build check").

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/inputsystem.dll` | `1f7315aadc1d198ca5b5d8d142aaa130cbda6ba0d7c55a4557bc7a264e18f77c` | every fact below |
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` | the getter's caller |
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | the window class |

All analysis with REA 7.1 (Ghidra 12.2) on copies in `research/rea/bin/raw-input-1162/`. The
signature checks below were rerun for this note and exported to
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

### poll_input_state_slot (12)

- **Module:** `inputsystem.dll` (Windows); Linux not used.
- **Function:** `PollInputState`, `0x10003540` (RVA `0x3540`). Already in
  [latency.md](latency.md) and hooked by `KeyReleases`.
- **Used by:** `RawMouse::PollInputState` (`src/platform/raw_mouse.cpp`): after the original, it
  latches the thread's sums (the same read the pump would have summed their `WM_INPUT` in) and
  checks whether the game holds the mouse. The hook chains with `KeyReleases`'s (`VmtHook`).
- **Signature (Windows):** n/a, a vtable slot; `install` checks the slot and its target lie in
  the module.
- **Signature (Linux):** none, port issue #1165.
- **Matches:** n/a.
- **How found:** [latency.md](latency.md).
- **Evidence:** [latency.md](latency.md).
- **Confidence:** observed.
- **Status:** verified.
- **Risks:** none new.

### attached_window_code (slot 41)

- **Module:** `inputsystem.dll` (Windows).
- **Function:** `GetAttachedWindow`, `0x10001360` (RVA `0x1360`): `mov eax, [ecx+0x990] ; ret`.
- **Used by:** `RawMouse::install` checks this code before `InputSystemMouse::m_hAttachedWnd`
  (`+0x990`, `src/engine/interfaces/input_system.h`) is read; the thread posts the legacy messages
  to that window and checks it for the foreground.
- **Signature (Windows):** `8B 81 90 09 00 00 C3` at the slot's target
  (`platform_signatures_t::attached_window_code`).
- **Signature (Linux):** none, port issue #1165.
- **Matches:** 1 in the whole image (`0x10001360`, `search_bytes`, `ev_0c3a044ce792`); the client
  only compares it at the slot's target.
- **How found:** `AttachToWindow` (`0x10003390`, found from its `SetWindowLongW` and
  `RegisterRawInputDevices` imports) stores the window at `+0x990`; slot 41's two instructions
  return it.
- **Evidence:** `ev_0a96df759129` (the slot), `ev_0c3a044ce792` (the match).
- **Confidence:** observed.
- **Status:** verified.
- **Risks:** a game update that moves the field changes the code: the check fails, the row is
  unavailable and `p2sr_status` says why.

### set_cursor_icon_code (slot 44)

- **Module:** `inputsystem.dll` (Windows).
- **Function:** `SetCursorIcon(HCURSOR)`, `0x100019f0` (RVA `0x19f0`): stores the cursor at
  `+0x3e60` and calls `SetCursor`. The input stack (`0x100010b0`) calls it with 0 when the cursor
  is hidden.
- **Used by:** `RawMouse::PollInputState` reads `m_hCursor` (`+0x3e60`): null means no cursor,
  so no menu, console or client screen that shows one.
- **Signature (Windows):** `55 8B EC 8B 45 08 50 89 81 60 3E 00 00 FF 15`
  (`set_cursor_icon_code`).
- **Signature (Linux):** none, port issue #1165.
- **Matches:** 1 (`0x100019f0`, `ev_0a9f8efd8b75`).
- **How found:** the input stack's recompute (`0x100010b0`, see [frontend.md](frontend.md)) calls
  slot 44 with the cursor or 0, then 46 or 47; slot 44's body.
- **Evidence:** `ev_0a96df759129`, `ev_0a9f8efd8b75`.
- **Confidence:** observed.
- **Status:** verified.
- **Risks:** as above; fails closed.

### set_mouse_capture_code (slot 46)

- **Module:** `inputsystem.dll` (Windows).
- **Function:** `SetMouseCapture(HWND)`, `0x10001a30` (RVA `0x1a30`): compares and stores the
  window at `+0x3dc4`; `SetCapture` only when the game's window is in the foreground,
  `ReleaseCapture` otherwise. Slot 47 (`0x10001ab0`) calls it with 0.
- **Used by:** `RawMouse::PollInputState` reads `m_hCaptureWnd` (`+0x3dc4`): non-null while the
  game holds the mouse.
- **Signature (Windows):** `55 8B EC 56 8B 75 08 57 8B F9 39 B7 C4 3D 00 00`
  (`set_mouse_capture_code`).
- **Signature (Linux):** none, port issue #1165.
- **Matches:** 1 (`0x10001a30`, `ev_9a8011de8de3`).
- **How found:** the input stack's recompute calls slot 46 with `GetAttachedWindow` when the
  mouse is captured and slot 47 when it isn't.
- **Evidence:** `ev_0a96df759129`, `ev_9a8011de8de3`.
- **Confidence:** observed.
- **Status:** verified.
- **Risks:** as above; fails closed.

### raw_mouse_accumulators_slot (50), raw_mouse_accumulators_code

- **Module:** `inputsystem.dll` (Windows).
- **Function:** `GetRawMouseAccumulators(int& x, int& y)`, `0x10001a80` (RVA `0x1a80`): copies
  `+0x3dbc` and `+0x3dc0` out, zeroes them, `ret 8`.
- **Used by:** `RawMouse::GetRawMouseAccumulators` hooks the slot: the original (the game's own
  sums, non-zero only for reports its window got before the thread took the mouse or after the
  game registered it again), plus the latched thread sums. A non-zero original while the thread
  runs asks it to take the registration back (at most once every 100 reads).
- **Signature (Windows):** `55 8B EC 8B 81 BC 3D 00 00 8B 55 08 89 02 8B 81 C0 3D 00 00`
  (`raw_mouse_accumulators_code`).
- **Signature (Linux):** none, port issue #1165.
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
- **Risks:** as above; fails closed. A second caller of slot 50 would also get the thread's sums,
  as it would get the stock ones.

### mouse_taken_read, mouse_cleared_read

- **Module:** `client.dll` (Windows).
- **Function:** the two calls of slot 50 whose result is dropped: at `0x10159adb` in `0x10159a70`,
  which takes the mouse (after a map load, and after a menu), and at `0x1015a0e7` in `0x1015a080`,
  which clears both players' sums while a level is left. Each function returns right after its call.
- **Used by:** `RawMouse::GetRawMouseAccumulators` compares its return address with the end of each
  call (24 bytes in). Such a read empties the sums as before, but isn't counted and doesn't go through
  the count divider (#1645): what the hand did during a load would otherwise stay in the divider's
  carry and shift the map's first snap. Any other caller is divided. It is `ignore_next` on Linux, below.
- **Signature (Windows):** `8B 0D ? ? ? ? 8B 11 8B 92 C8 00 00 00 8D 45 FC 50 8D 45 F8 50 FF D2 5E 5F 8B E5 5D C3`
  and `8B 0D ? ? ? ? 8B 01 8B 80 C8 00 00 00 8D 55 FC 52 8D 55 F8 52 FF D0 5E 5F 8B E5 5D C3`.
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

## Linux: the count divider's read (#1289)

The thread isn't ported (#1165). The viewsnaps' count divider is: the Linux client never asks the
input system for raw sums. It reads the mouse from the engine client, whatever `m_rawinput` is.

| File | SHA-256 |
|---|---|
| `portal2/bin/linux32/client.so` | `4fac338d52f587c0582eae527e6f1ecb000dbed19d160e75209b60bf3e603d76` |
| `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` |
| `bin/linux32/launcher.so` | `279807f46fe2c9cd62b1c1ff6c17118b9b81257f6aeb54874d89c74967c8757b` |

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

### get_mouse_delta_slot (161), mouse_delta_code

- **Module:** `engine.so` (Linux). `IVEngineClient`, `VEngineClient015`.
- **Function:** `GetMouseDelta(int& x, int& y, bool ignore_next)`, `0x38a240`.
- **Used by:** `RawMouse::GetMouseDelta` hooks the slot: the original, then the count divider. A
  read with `ignore_next` set is passed on as it is and isn't counted: its counts never turn the view.
- **Signature (Linux):** `A1 ? ? ? ? 0F B6 4C 24 10 8B 10 89 44 24 04 89 4C 24 10 FF 62 54`, the
  whole function; its last byte is the launcher's slot 21 (`+0x54`). Checked at the slot's target.
- **Signature (Windows):** none, the divider acts on slot 50 above.
- **Matches:** 1.
- **Risks:** an update that moves the slot fails the check, and `viewsnaps` is unavailable with
  its reason in `p2sr_status`.

## Open questions

- Whether the Steam overlay's input blocking reads `GetRawInputData` only: with the thread, mouse
  look reads `GetRawInputBuffer`. The maintainer's hand test checks the overlay.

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
  path.)
- **Evidence:** `ev_0a96df759129`, `ev_94ce2b574006`.
- **Confidence:** observed.
- **Status:** verified; seen in game only as far as `p2sr_status` shows the row installed and the
  thread running (a hidden run has no mouse).
- **Risks:** as above; fails closed. A second caller of slot 50 would also get the thread's sums,
  as it would get the stock ones.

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

## Open questions

- Whether the Steam overlay's input blocking reads `GetRawInputData` only: with the thread, mouse
  look reads `GetRawInputBuffer`. The maintainer's hand test checks the overlay.

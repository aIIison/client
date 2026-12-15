# Latency: the frame trace's timestamp points

#1161 (step 0 of #1158). The frame trace (`p2sr_trace`, `src/core/frame_metrics.h`) times the
moments latency is made of. It adds **no signature and no byte pattern**: every point is a vtable
slot, frame stage or OS hook the client already used or that the public SDK defines. Format:
[README](README.md).

## Binaries

The supported build is Steam build **27196539** (`appmanifest_620.acf`, checked on the local
install on 2026-12-14). These are the Windows files the points below were checked against:

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` | the build `chat.md`, `coop.md` and `crosshair.md` use |
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | the build `cloud_config.md`, `console.md` and `coop.md` use |
| Windows | `bin/inputsystem.dll` | `1f7315aadc1d198ca5b5d8d142aaa130cbda6ba0d7c55a4557bc7a264e18f77c` | the file #1158's research analysed |
| Windows | `bin/shaderapivk.dll` | `652fddc3aef50ce54eb92509f271bc26c677edbd9ed7c17e1a802af661ae4552` | |
| Windows | `bin/dxvk_d3d9.dll` | `44a2e749694128710cce3a545c954bd9d986dd6a8ea61bb08d931c2ef0190488` | DXVK 3.0.2 x86 (`renderer.md`) |

### The build check (#1158, open question 1)

#1158's research found that its `inputsystem.dll`, `engine.dll` and `client.dll` differ from the
hashes in [fixes.md](fixes.md) (build 23973718, the copies p2boost analysed). The install is on
build 27196539, and its `engine.dll` and `client.dll` are the files the newer notes above were
written against, so 27196539 is the build the client runs on. The 23973718 hashes in `fixes.md`
and `frontend.md` are older copies; the facts the trace uses (below) were each confirmed in the
game on 27196539, so they hold for it. Signatures that later #1158 steps add are written against
the 27196539 files in this table.

## Timestamp points

Every point stamps `Qpc::now( )` (`std::chrono::steady_clock`: QueryPerformanceCounter on
Windows, `CLOCK_MONOTONIC` on Linux) and does nothing but one relaxed load while the trace is off.

### Frame start: `FrameStageNotify` stage 0 (used, not added)

- **Module:** `client.dll`, `VClient016` slot 35 ([engine_events.md](engine_events.md),
  `client_frame_stage_notify_slot`).
- **Used by:** `EngineBridge::FrameStageNotify` → `FrameMetrics::record_frame`. Unchanged: a
  sample is one frame from one `FRAME_START` to the next.

### Render start and end: `FrameStageNotify` stages 5 and 6

- **Module:** `client.dll`, the same hook.
- **Function:** `FRAME_RENDER_START` (5) and `FRAME_RENDER_END` (6), the public SDK's
  `ClientFrameStage_t` (Source SDK 2013 and Alien Swarm SDK `cdll_int.h`). The engine calls them
  on the game thread around the client's rendering of the frame.
- **Used by:** `FrameMetrics::record_render_start` (the frame's input is the last input read
  before it) and `record_render_end` (the frame is recorded and goes to the presenting thread).
- **Signature (Windows / Linux):** n/a, values of the hooked function's argument.
- **How found:** the public SDK enum; [engine_events.md](engine_events.md) ("slot 35 switches on
  the frame stage, 0 to 6") shows the same stages in the Linux `client.so`.
- **Evidence:** in the game (Windows, build 27196539, `scripts/latency_bench.ps1` in #1163):
  `render_end_qpc` is set in every in-map frame, between its frame's start and the next frame's,
  and 9989 of 9989 windowed frames were paired with a present.
- **Confidence:** observed. **Status:** Windows verified in the game; Linux static.
- **Risks:** a frame the engine draws without these stages (the loading screen) gets no input
  and no present; only in-map frames are measured.

### Input read: `IInputSystem::PollInputState` (slot 12, used, not added)

- **Module:** `inputsystem.dll` / `inputsystem.so`, `InputSystemVersion001` slot 12
  ([frontend.md](frontend.md), "Keys let go").
- **Function:** the engine's read of the input. On Windows it pumps the window messages: the
  `WM_INPUT` handler adds each raw mouse report to the input system's accumulators, which the
  client reads later in the frame (#1158 section 2). Everything the mouse sent up to the end of
  this call is in the frame that reads it, so its return is the frame's input time. The game
  calls it more often than it draws; the last call before `FRAME_RENDER_START` counts. In the
  game that call comes just before the frame's `FRAME_START`, in the engine's input step.
- **Used by:** `KeyReleases::PollInputState`, which already replaced the slot (#710), stamps
  `FrameMetrics::record_input` after the original returns. No second hook on the slot.
- **Not used:** slot 50 (the accumulated mouse deltas, the client's actual read). #1162 replaces
  it for its raw input thread; the trace stays off it so the two never stack hooks on one slot.
  With #1162's thread the deltas land between pumps, so `PollInputState` stays a valid "input
  read" for the frame: the deltas read are those up to the client's read, a moment later.
- **Confidence / Status:** the slot is verified in the game on Windows (`key_combo.cfg`); the
  timing use is observed through the trace.

### Present: `IDirect3DDevice9::Present` (slot 17, used, not added)

- **Module:** DXVK's `d3d9` device, the render hook ([renderer.md](renderer.md), "Present,
  Reset and the calling convention").
- **Function:** with `mat_queue_mode 2` the render worker calls it at the end of replaying a
  frame; with queued rendering off, the game thread does.
- **Used by:** `RenderHook::Present` stamps the call (before the client's UI draws) and the
  return of DXVK's Present, then `FrameMetrics::record_present`.
- **What the return means:** DXVK 3.0.2's D3D9 Present waits there for its frame latency limit,
  then queues the present to its own threads. `vkQueuePresentKHR` runs later on DXVK's
  presenter thread, which no client code sees without a Vulkan layer (#1158 option D). The trace
  times "DXVK took the frame".
- **Pairing a present with its frame:** a frame hands its number to the presenting thread at
  `FRAME_RENDER_END` (a lock-free ring); the next Present whose call comes after that frame's
  render end takes it. Frames are presented once each and in order. A present with no frame
  waiting (a load's) takes none; a frame from before the trace started is dropped.

### Mouse messages: a `WH_GETMESSAGE` hook on the game thread (Windows)

- **Module:** n/a: `user32`'s `SetWindowsHookExW( WH_GETMESSAGE, ..., nullptr, <game thread> )`,
  a hook on that one thread of the game's own process.
- **Used by:** `MouseMessageCount` (`src/platform/mouse_message_count_windows.cpp`), installed by
  `p2sr_trace 1` and removed by `p2sr_trace 0`. It counts every `WM_INPUT` and
  `WM_MOUSEFIRST`..`WM_MOUSELAST` message the game thread removes from its queue, which is what
  `inputsystem`'s pump dispatches one by one (#1158 section 4).
- **Linux:** SDL delivers the mouse in its own events, with no message per report; the count is
  `-1` (not counted) there.
- **Confidence:** documented Windows behaviour. **Status:** installs and runs in the game on
  Windows, but a hidden run gets no mouse input, so it counted 0; a count above 0 is not yet seen.
  A run with a real mouse (a human, #1158's polling-rate test) confirms it.

## Display modes and the present path (#1167)

Steps 2 and 3 of #1158. **No signature, byte pattern or hook is added**: the present path is read
from the public D3D9 present parameters the render hook already sees, and the rest is evidence for
what was left alone.

### The present path in `p2sr_status`

- **Module:** DXVK's `d3d9` device, the render hook's Present/Reset hooks (above).
- **Function:** `IDirect3DSwapChain9::GetPresentParameters` (swap chain 0) when the hook attaches,
  then the `D3DPRESENT_PARAMETERS` of every successful `Reset`.
- **Used by:** `RenderHook::present_path` (`src/platform/present_path.h`): windowed or
  fullscreen, back buffer size, `FullScreen_RefreshRateInHz`, `PresentationInterval` as a sync
  interval, `BackBufferCount`. `p2sr_status` prints it as `present:`, with "borderless" from the
  engine's video mode. The frames DXVK lets the CPU queue are its default maximum frame latency
  (3) capped at `BackBufferCount + 1` (#1158 section 2, DXVK's D3D9 device).
- **Signature:** n/a, public D3D9 state. **Confidence:** observed. **Status:** Windows verified in
  the game (`latency_bench.ps1` prints it per mode); Linux static (the same headers).

### Fullscreen refresh: the game already asks for the mode's own rate

- **Module:** `engine.dll` (Windows, build 27196539, SHA-256 `a9c3aa41…`, table above).
- **Function:** `FUN_101faef0` (RVA `0x1faef0`), the video mode set: it finds the mode for the
  width and height (`FUN_101fa5f0`), takes the refresh rate from that entry of the engine's mode
  list (`entry[3]`), then lets `-freq`, `-refresh` and `-refreshrate` override it, in that order
  (the `-refresh` string at `0x10395548` has this one reference, `0x101faf8d`).
- **In the game:** on a 360 Hz monitor, fullscreen 1280x720 made DXVK log
  `Setting display mode: 1280x720@360` with no `-refresh`: the game asks for the monitor's own
  rate. Forcing one number for every size would be worse: a size whose top rate is lower makes
  DXVK retry without a rate. So the client adds no `-refresh`; a player's own still wins.
- **Evidence:** `search_strings` `ev_634fa6f0cecb`, `xrefs` `ev_0a78c89999d9`,
  `procedure_pseudo_code` `ev_4b0a643bd788`; the DXVK logs of #1167's bench runs.
- **Confidence:** observed. **Status:** Windows verified (static and in the game); Linux not
  checked (`engine.so` reads the same three switches by name, unverified).

### Why fullscreen measured slower in #1163's bench

- **Cause:** the size of the swapchain presented on your desktop. The test copy refuses the
  display mode change (`scripts/lib/game_launcher.cs`), so a fullscreen 1280x720 back buffer is
  presented into a screen-sized swapchain (`Buffer size: 2560x1440` in DXVK's log), scaled every
  frame, while #1163's windows were 1024x576 and 1152x648 and ran on a desktop of their own.
  DXVK's Present returned about 0.6 ms later each frame (0.62 ms against 0.04 ms for a 1280x720
  window), which cost the fps and the lows. It is the size, not fullscreen:
  - on your desktop, fullscreen and borderless at the same 2560x1440 swapchain, both rendering
    1280x720 (`mat_viewportscale 0.5`): 806 and 831 fps, 1% low 553 and 547, input to present
    p50 2.29 and 2.21 ms; a 1280x720 borderless window there: 998 fps;
  - on a desktop of its own, a 2560x1440 borderless window runs at 999 fps with 0.70 ms: that
    desktop is never shown, so nothing composes its frames. The cost is presenting a screen-sized
    window on a shown desktop, most likely the composed copy of a window that isn't in front.
- **For a player:** fullscreen at a size below the screen's changes the display mode, so its
  swapchain is the back buffer's size and nothing is scaled; fullscreen at the screen's size and
  borderless present the same swapchain. `latency_bench.ps1` now measures borderless and
  fullscreen at the screen's size, and `-SameDesktop` compares them on the same desktop.
- **Still unknown:** whether a mode gets independent flip or a composed copy on a player's screen
  (PresentMon, with the game in front).

### Borderless and `mat_vsync`

- The game asks for `D3DPRESENT_INTERVAL_IMMEDIATE` in every window (#1158 section 2), and in the
  game `mat_vsync` 0 → 1 → 0 in a borderless window made **no** device Reset (DXVK logged no new
  `ResetSwapChain`). The interval DXVK uses comes only from the parameters of a creation or a
  Reset, so a Reset hook can't make borderless follow `mat_vsync` while the game runs. It needs a
  per-present switch of the present mode (DXVK's swapchains report `dynamic: yes`), which the
  Vulkan layer of #1168 can give (#1175).

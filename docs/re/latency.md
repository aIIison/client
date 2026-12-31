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
  `IBaseClientDLL::FrameStageNotify`).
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
- **Used by:** `MouseMessageCount` (`src/os/mouse_message_count_windows.cpp`), installed by
  `p2sr_trace 1` and removed by `p2sr_trace 0`. It counts every `WM_INPUT` and
  `WM_MOUSEFIRST`..`WM_MOUSELAST` message the game thread removes from its queue, which is what
  `inputsystem`'s pump dispatches one by one (#1158 section 4).
- **Linux:** SDL delivers the mouse in its own events, with no message per report; the count is
  `-1` (not counted) there.
- **Confidence:** documented Windows behaviour. **Status:** installs and runs in the game on
  Windows, but a hidden run gets no mouse input, so it counted 0; a count above 0 is not yet seen.
  A run with a real mouse (a human, #1158's polling-rate test) confirms it.

## The frame limiter's wait and Low latency's pacing (#1168)

#1168 replaces the engine's `fps_max` wait with the client's precise wait and adds Low latency's
pacing to it. It hooks one call: the fps_max check's call site in `CEngine::Frame`
("The fps_max check's call" below), and reads two `CEngine` fields and one tier0 export.

### How CEngine::Frame waits (Windows, `engine.dll` `a9c3aa41…`, build 27196539)

`CEngine::Frame` is `0x101fa230` in this build (the function holding the match of the host frame's call at
`0x101fa407`; it enters the `CEngine::Frame` VProf scope). Each call:
1. `call [Plat_FloatTime]` at `0x101fa264`; `fst double [esi+10h]`, then
   `fsub double [esi+20h]` gives the real time since the previous call (stored as a float at
   `[ebp-4]`), which is added to the float at `[esi+18h]` (`CEngine::m_accumulated_time`);
   `fstp double [esi+20h]` stores the new time. So `[esi+20h]` always holds when the last call
   added real time: on a frame, when that frame started.
2. `call 0x101fa140` at `0x101fa2a5`, the fps_max check (a thiscall, `ret 8`, args: the
   accumulated float and the address of the target local `[ebp-8]`): it writes `1/fps_max` (with
   `fps_max` clamped to 1000) to the target and returns 0 while the accumulated time is below it.
3. On 0: if `sleep_when_meeting_framerate` is set (`[0x106b5b3c]+30h`) and at least
   `sleep_when_meeting_framerate_headroom_ms × 0.001` remain (`[0x106b5d4c]+2Ch`, the constant
   0.001 at `0x103489a8`), `ThreadSleep(1)` (tier0, through `[0x10344600]`); then it adds the
   call's real time to the float at `[esi+28h]` and returns. The outer loop calls it again: below
   2.25 ms left it is a pure spin, so at a cap near 1000 the whole wait spins.
4. On a frame: `0x10202380` gets `[esi+28h]` (VProf's frame bookkeeping only: it ends in
   `0x10221200` / `0x10224120`, the VProf panel), clears it, then the host frame,
   then the tail that clears the accumulated time.

### What the client does instead

- **Where:** the call to the fps_max check goes to `FrameLimiter::FrameReady`
  (`src/fixes/latency/frame_limiter.cpp`), which calls the original check first, so the target and the
  answer are the engine's own. While a frame is due later (`frame_due`: the target less the
  accumulated interval for the limiter, and no earlier than the pacing interval after the last
  frame started for Low latency), the client waits on `os::PreciseWait`:
  - **Far from due**, it waits until the time the game's outer loop takes before the next call
    (`call_gap_t`, learned from the calls themselves, starts at 0.5 ms, falls fast and rises
    slowly) and answers "not yet" with the target local set to the accumulated interval, so the
    engine's 1 ms sleep (step 3) sees nothing left. The loop reads input once more, and its next
    call comes about when the frame is due.
  - **Close to due**, it waits the rest and makes the engine's next call itself: it stores
    `Plat_FloatTime` in `[esi+10h]` and `[esi+20h]` and adds the real time since the call, as a
    float, to `[esi+18h]` (`accumulate_time`, step 1's arithmetic), then calls the check again
    and runs the frame.
  Either way the accumulated interval, the host's frame time, is the real time since the last
  frame, as with the engine's own polls. Measured first in this order: waiting at the tail
  and returning lost about 1 ms a frame to the outer loop (219 fps at a cap of
  300); waiting in the check and always running the frame in it reached 300.0 fps but read input
  before the wait (input to present p50 2.6 ms, against 1.0); the split above gets both.
- **The clock:** tier0's `Plat_FloatTime` export (`src/source_sdk/tier0/platform.h`), the function the engine
  calls at step 1, so the due time is in the fields' own clock.
- **The wait:** `CreateWaitableTimerExW( CREATE_WAITABLE_TIMER_HIGH_RESOLUTION )` until a margin
  before the due time, then a `pause` spin (`os/precise_wait_windows.cpp`); `clock_nanosleep(
  CLOCK_MONOTONIC, TIMER_ABSTIME )` on Linux. The margin starts at 0.5 ms, rises at once to a
  late wake-up plus 25% and 50 µs, and decays back toward 50 µs while the timer wakes on time.
- **Pacing (Low latency, Reflex, Anti-Lag 2):** a frame that reaches the GPU or the display before the one ahead of it is
  out of the way only waits there, while its input gets older. The Vulkan layer tells when each frame's last commands went
  to the GPU, when the GPU had drawn it and, with vsync, when the display took it ("How a frame ends" below). From that
  `LatencyPacer` (`src/fixes/latency/latency_pacer.h`) learns how long a frame is on its way, and starts the next one just
  early enough to arrive when it is due: 0.1 ms before the GPU is free, 2 ms before the refresh.
  - A late frame costs frame rate and an early one only latency, so the lead grows fast (half of the error) and shrinks
    slowly (3%). A game that nothing holds back is never paced.
  - A frame that simulates takes longer. The frames before it start earlier by that much, so it holds nothing up.
  - With vsync each missed refresh adds 1 ms to the display's margin, up to half a refresh, and it shrinks again over some
    2000 frames. Where more than 5% of the refreshes go by without a frame, the GPU is the limit and the margin stays.
  - A frame it holds past the cap overshoots: the limiter's carry (under 10%) or a new schedule (over 10%) handles it, and
    #580's take-back keeps the host's frame time equal to real time.
- **The display's clock:** the driver reports a shown frame up to 2 ms late, by a different amount each time, so the
  earliest reports say where the refreshes are (`DisplayClock`). The system gives the refresh rate as a whole number
  (`os::refresh_rate`), so the real period is measured, first after 0.25 s and then over twice as long each time. A result
  more than 2% off the system's rate is thrown away: with a variable refresh rate the frames come at their own pace.
- **Priority (Low latency):** the game thread (in the check) and the presenting thread (in
  Present) run at `THREAD_PRIORITY_ABOVE_NORMAL` while the row is on and go back after. MMCSS
  "Games" was not used: its scheduling category puts threads above DXVK's own CS and presenter
  threads, which the frame waits on.

### The fps_max check's call, and the times CEngine keeps

- **Declared in:** `sdk::CEngine` (`frame_ready_call`) in `src/source_sdk/engine/engine.h`;
  `sdk::Plat_FloatTime` in `src/source_sdk/tier0/platform.h`.
- **Module:** `bin/engine.dll`; Linux: `bin/linux32/engine.so` (#1171).
- **Function:** `CEngine::Frame` (`0x101fa230`): the call to the fps_max check `0x101fa140` at
  `0x101fa2a5`; `fst double [esi+10h]` at `0x101fa26a`, `fsub double [esi+20h]` at `0x101fa272`
  and `fstp double [esi+20h]` at `0x101fa282`: the time of the call, in `Plat_FloatTime`'s clock.
- **Used by:** `src/fixes/latency/frame_limiter.cpp: FrameLimiter::install, FrameReady, frame_ready`.
- **Signature (Windows):**
  `8B CE D9 1C 24 E8 ? ? ? ? 84` (from the `mov ecx, esi` to the start of the `test al, al` in
  `fld [ebp-8]; lea eax, [ebp-8]; push eax; push ecx; mov ecx, esi; fstp [esp]; call <check>;
  test al, al; jnz; mov ecx, [sleep_when_meeting_framerate]`), with the `E8` at 5. The time of the
  last call is at `0x20`
  (`CEngine::m_previous_time`), this one's at `0x10` (`m_current_time`); `Plat_FloatTime` is a C
  export of tier0, the engine's import at `[0x103446f4]`.
- **Function (Linux):** `CEngine::Frame` (`engine.so` `0x578eb0`, the function the frame
  limiter's other two signatures already match in, docs/re/fixes.md):
  `call Plat_FloatTime; fstp [ebp-30h]; movsd xmm0, [ebp-30h]; subsd xmm1, [ebx+1Ch]; movsd [ebx+10h],
  xmm0; movsd [ebx+1Ch], xmm0` at `0x578edb`..`0x578efa`, CEngine in `ebx`. GCC aligns a double in
  a struct to 4 bytes, so the call's time sits at `+0x1c` after the float at `+0x18` (MSVC pads it
  to `+0x20`); the current time is at `+0x10` on both. The fps_max check is `0x578d80`, a cdecl
  `bool (CEngine*, float accumulated, float* target)` (its pseudocode has the "fps_max is being
  limited to a minimum of 30" warning and the `1.0 / fps_max` target, as `0x101fa140` on Windows),
  called at `0x578f2e` with every argument on the stack.
- **Signature (Linux):**
  `8D 45 E4 83 EC 04 50 83 EC 04 F3 0F 11 04 24 53 E8 ? ? ? ?` (`lea eax, [ebp-1Ch]; sub
  esp, 4; push eax; sub esp, 4; movss [esp], xmm0; push ebx; call <check>`),
  with the `E8` at 16. The time of the last call is at `0x1c`, this one's at `0x10`;
  `Plat_FloatTime` is `libtier0.so`'s export, the engine's import.
- **Matches (Linux):** 1, at `0x578f1e` in the `3bdd4bf7…` engine.so docs/re/fixes.md lists, and 1
  at `0x5793ce` in the installed build of 2026-12 (`1825b391…`), whose `CEngine::Frame` stores
  `[ebx+1Ch]` with the same instructions (`F2 0F 5C 4B 1C F2 0F 11 43 10 F2 0F 11 43 1C`, 1 match
  at `0x5793a0`); the limiter's other two signatures match once in both.
- **Matches:** 1 (`0x101fa2a0`), in the function the host frame's call is in.
- **How found:** `search_bytes` of the signature of the host frame's call, then the pseudocode and assembly
  of its function and of the fps_max check `0x101fa140`, and of `0x10202380` / `0x10224120` for
  what `[esi+28h]` feeds; `search_bytes` of the call site's signature. Linux: IDA 9 (idalib) on
  the stripped engine.so: the assembly of `0x578eb0` from the address docs/re/fixes.md gives for
  it, the pseudocode of the check `0x578d80`, then a byte search of each signature in both
  engine.so builds.
- **Evidence:** `search_bytes` `ev_123d96d5bdd9`, of the call site `ev_b3bceaa8f12a`,
  `procedure_pseudo_code` of `0x101fa230` `ev_6a104ab2af9f`, `procedure_assembly` of `0x101fa230`
  `ev_58c8eb9976f0`, of `0x101fa140` `ev_a5b34b2a29df`, `procedure_pseudo_code` of `0x101fa140`
  `ev_a765e0f8f48e`, of `0x10202380` `ev_e94bf65b61b2`, of `0x10224120` `ev_56aa937d5823`,
  `read_bytes` of the check's call site `ev_e34a9696ed37`; bundle
  `research/rea/low-latency-1168.evidence.json`.
- **Confidence:** `observed` for the instructions; `inferred` for the names.
- **Status:** runs in the game on Windows: game time equals wall time in every stretch of
  `tests/game/timescale_latency.cfg` and the paced jump matches tick for tick
  (`docs/verification.md`, "Frame limiter wait and Low latency"); before/after numbers in
  `docs/performance.md`. Linux (#1171): runs in a hidden copy in WSL2 (Xvfb, DXVK on llvmpipe,
  installed build `1825b391…`): `p2sr_status` lists `frame_limiter` as "precise wait" (712 frames
  held) and `low_latency` as active with the client's pacing, and game time equals wall time
  within 0.07% in 25 s stretches off, with the precise wait, with Low latency and with both, at
  fps_max 12 with `sv_cheats 1` (the software renderer reaches about 15 fps; the engine simulates
  at most 0.1 s a frame, so a cap under 10 fps runs game time slow whatever the client does). The
  pacing held no frame there: frames never queued behind that renderer. A Linux machine with a GPU
  is still owed for the pacing and a 300 fps cap.
- **Risks:** a game update that moves `[esi+18h]` changes `CEngine::frame_tail`, which clears it at
  the end of the same function. The limiter doesn't install without that signature, so it fails
  closed first. The hook calls the engine's own check first and never holds a call longer than
  250 ms.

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
- **Confidence:** observed. **Status:** Windows verified (static and in the game); Linux
  verified (static): `engine.so` starts from `entry[3]` and reads the same three switches in the same
  order (`0x57b200`, IDA).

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
  client's Vulkan layer gives (#1175, "A window follows mat_vsync" below).

## The client's Vulkan layer (#1177)

Reflex (`VK_NV_low_latency2`) and Anti-Lag 2 (`VK_AMD_anti_lag`) are device extensions: the game's
Vulkan device has to enable them when it is made, and the frames have to be marked on that device.
DXVK makes the device, so the client sits between DXVK and the driver as a Vulkan layer. Nothing
here is a signature, an offset or a hook in a game binary: the layer is the Vulkan loader's own
documented interface, and the DXVK facts below are from DXVK 3.0.2's public source (tag `v3.0.2`)
and its log.

### How the layer loads

- The core library is the layer. At boot, before the engine loads and DXVK makes its instance,
  `install_renderer_libraries` writes `<user data>/vulkan/p2sr_low_latency.json` (only when it
  changed) naming `VK_LAYER_P2SR_low_latency` and the core's own path, and adds that folder to
  `VK_ADD_LAYER_PATH` and the name to `VK_INSTANCE_LAYERS` in the process's environment. The loader
  loads the already loaded core (`LoadLibrary` / `dlopen` return it) and calls its exported
  `vkNegotiateLoaderLayerInterfaceVersion` (interface version 2; on x86 Windows exported undecorated
  from the stdcall name). Nothing is written to the game folder, the registry or any system list.
- It is installed at every start (#1176; it was only for a vendor's mode before). Since #1205 the
  vendor's extensions go on the game's device wherever the GPU and driver have them, whatever the
  rows say (on NVIDIA also `VK_KHR_present_id` and latency swapchains,
  `VkSwapchainLatencyCreateInfoNV`). The rows then only switch the per-frame mode, live:
  `vkSetLatencySleepModeNV` on or off (and boost) the frame after a change, Anti-Lag 2's mode in
  `vkAntiLagUpdateAMD` likewise; the client's pacing runs with both (#2298). Before #1205 the extensions went on only when a row was on at the start, so a change
  took a restart. The maintainer accepted the extension's idle cost without an A/B (most games
  keep it on; decisions.md). Without the layer (`P2SR_NO_VULKAN_LAYER=1`, or the manifest
  couldn't be written) `VulkanLayer::start_probe` makes a Vulkan instance of its own on a thread
  at boot for the list instead.
- The markers run only while the vendor path is in use or `p2sr_latency_timings 1` collects the
  driver's timings (the bench's `-DriverTimings`).
- The loader (1.3.234 and later; this PC has 1.4.357) ignores `VK_ADD_LAYER_PATH` in a process
  above medium integrity (run as administrator, which a game started from an elevated Steam is),
  and reads no user registry layers there either. Writing the layer into HKLM would change the
  whole system, so such a game gets the layer another way (#1201, next section).

### Under DXVK in a game run as administrator (#1201)

- **Module:** the bundled DXVK 3.0.2 (`dxvk/dxvk_d3d9.dll`, the release's x86 `d3d9.dll`, SHA-256
  `44A2E749…`). No signature, offset or game binary: only its PE import table and DXVK's public
  source.
- **What DXVK does:** its `vk::LibraryLoader` loads `winevulkan.dll`, else `vulkan-1.dll`, and
  takes `vkGetInstanceProcAddr` with `GetProcAddress`, which it imports from `KERNEL32.dll`
  (`objdump -p`: `GetProcAddress` and `LoadLibraryA` among its imports, no import of
  `vulkan-1.dll`). Every other Vulkan function comes through that `vkGetInstanceProcAddr` and the
  `vkGetDeviceProcAddr` it returns. The game's own older DXVK imports `vkGetInstanceProcAddr`
  from `vulkan-1.dll` directly instead, and loads with the engine, after the client.
- **How:** where `os::loader_ignores_environment` (the loader's own test: the token's integrity
  level above `SECURITY_MANDATORY_MEDIUM_RID`) is true, `install_renderer_libraries` writes no
  manifest and sets no variable; `VulkanLayer::place_under` points DXVK's import slot of
  `GetProcAddress` (`image::pe_import`, written with `VmtHook`) at `VulkanLayer::FindFunction`,
  which forwards every lookup and answers `vkGetInstanceProcAddr` with the layer's own, keeping
  the loader's. The layer's `vkCreateInstance` and `vkCreateDevice` find no loader link there and
  call the loader's functions next (the loader's `vkGetDeviceProcAddr` is kept with the
  instance); its `vkGetInstanceProcAddr` hands the global functions (no instance) to the loader.
  The loader's handles keep the dispatch key the layer files them under (the first pointer of a
  physical device, queue or device is its instance's or device's dispatch table), so the rest of
  the layer runs unchanged. It sits above the loader's implicit layers (the Steam overlay)
  instead of below them; presents and the device's extensions pass through them the same way.
- **Control Flow Guard:** `FindFunction` looks the name up through the client's own import
  (`os::module_export`), not through the slot's old value: the client is built with `/guard:cf`,
  and a call through a pointer to `kernel32!GetProcAddress` failed CFG's check and ended the
  process without an exception (reproduced in a CFG-built x86 program that loads the bundled
  DXVK, patches the slot the same way and calls `Direct3DCreate9`: `0xC0000409`; with the direct
  call it runs).
- **Testing it unelevated:** `P2SR_VULKAN_LAYER_UNDER_DXVK=1` takes this way in any game.
- **Only one way per game:** a game the loader reads the variables in gets them and no import
  change, a game it ignores them in gets the import change and no variables, so the layer is
  never in the chain twice.
- **Fail closed:** when the client's DXVK couldn't be loaded, or doesn't have the import, an
  elevated game has no layer, and `p2sr_status` says so. Either way the probe fills the Video
  page's list, as without the layer.
- **Evidence:** RTX 4070 SUPER, driver 621.24, a hidden game started from an elevated shell with
  `video_reflex = boost`: `p2sr_latency_mode` lists `video_reflex boost (shown)`, `p2sr_status`
  reads `low latency: Reflex, 9924 driver waits, 0 timed out` and `presented in FIFO (mat_vsync
  in a window, through the client's Vulkan layer)` with `mat_vsync 1`, IMMEDIATE with 0; game
  time against wall time 0.99963 over 30 s at `fps_max 300`. The same run unelevated
  (`P2SR_TEST_UNELEVATED=1`) loads it through the loader's manifest with the same lines.
- **Confidence:** observed. **Status:** Windows verified in the game (#1201); Linux n/a (its
  loader only ignores the variables in a setuid process).

### Choosing the path (`src/platform/latency_vendor.cpp`)

At `vkCreateDevice` the layer reads the GPU's vendor id and extensions: Reflex needs
`VK_NV_low_latency2`, `VK_KHR_present_id` and timeline semaphores; Anti-Lag 2 needs
`VK_AMD_anti_lag`. Intel has no Vulkan low-latency extension (XeLL is not offered for Vulkan), so every Intel GPU
uses the client's pacing, as does any GPU or driver missing a piece; the reason is kept for
`p2sr_status`. If the driver refuses the device with the added extensions, the layer makes it
again with DXVK's own request and the client's pacing runs. A device without a vendor path gets
the driver's own present and swapchain functions: the layer costs it nothing per frame.

### What DXVK 3.0.2 does that matters

- It knows `VK_NV_low_latency2` but leaves it off on 32-bit builds by default
  (`dxvk.disableNvLowLatency2`), so the layer enables it itself and DXVK never calls the latency
  functions: the layer is their only user.
- When `VK_KHR_present_id` is on, DXVK chains its own `VkPresentIdKHR` (one id per window, counted
  per successful acquire) and calls `vkWaitForPresentKHR` with those ids for FIFO modes. The layer
  replaces DXVK's ids with its own on the way down and translates them back in
  `vkWaitForPresentKHR` (a 128-entry map), so DXVK's waits still find their presents.
- DXVK presents from its own thread, one Vulkan present per D3D9 `Present`, in order; a swapchain
  is remade inside an acquire on the presenting thread after a failed acquire. The layer hands the
  game's frame id from each D3D9 `Present` (render hook) to the Vulkan present through a small
  ring and drops the older entries when a swapchain is made inside a `Present`.

### Frame ids and markers

The game's frame starts in `CEngine::Frame` (the frame limiter's hook) and ends at its tail. A
Present on the game thread belongs to the frame running; with queued rendering, a Present on the
render thread belongs to the oldest frame whose recording ended (entries older than 100 ms expire). The
present id is the frame's number times 1024; a Present without a frame takes the next id above the
last.

- **Reflex** gets `SIMULATION_START` at the frame's start, `SIMULATION_END` at its tail, `RENDERSUBMIT_START` at the frame's
  first `vkQueueSubmit2`, `RENDERSUBMIT_END` and `PRESENT_START` right before `vkQueuePresentKHR` and `PRESENT_END` after it.
  Submissions aren't tagged with `VkLatencySubmissionPresentIdNV`: with DXVK 3.0.2 and driver 621.24,
  `vkGetLatencyTimingsNV` gives a frame the GPU times of another one when they carry its own id, and no frames at all when
  they carry the next one's. Neither changed the latency.
- **Anti-Lag 2** gets `vkAntiLagUpdateAMD` with the input stage right before the frame's input is read, and with the present
  stage and the same frame index right before `vkQueuePresentKHR`, as the extension asks for.

### The driver's wait comes on top of the pacing (#2298)

Before #2298 the client's pacing stepped aside for Reflex and Anti-Lag 2. Measured alone, NVIDIA's wait beats the pacing in no
case here. With vsync it doesn't shorten the queue at all (50.8 ms input to display, as with everything off). Where the GPU is
the limit it gets the same input to display, but it holds frames in steps of about 1.6 ms, so short ones lose much of their
rate (frames of 0.7 ms: 1404 to 589 fps; of 1.2 ms: 859 to 512; of 1.8 ms: 564 to 513; of 2.45 ms and above nothing). So:

- The pacing runs whenever Low latency, Reflex or Anti-Lag 2 is on, and the driver's wait comes right after it.
- NVIDIA's `lowLatencyMode` and `vkLatencySleepNV` run only while frames take long enough: off below 2.5 ms on average, on
  again above 2.8 ms. The markers and boost stay on all the time. The sleep waits on the layer's timeline semaphore, 100 ms at
  most; three timeouts in a row give up to the client's pacing.
- Anti-Lag 2 always runs when enabled. On a Radeon RX 7600 with RADV 26.3.2 the uncapped rate went from 1,559 to
  1,539 fps with it on. None of the 20,750 waits timed out. The [Linux measurement](../performance.md#anti-lag-2-on-linux)
  gives no reason to apply NVIDIA's short-frame limit to this driver.

### Evidence

- RTX 4070 SUPER, driver 621.24, DXVK 3.0.2: DXVK's log lists `VK_NV_low_latency2` and
  `VK_KHR_present_id` among the device's enabled extensions, and `p2sr_status` reads
  `low latency: Reflex, 1156 driver waits, 0 timed out` after 7 s at `fps_max 240`, in a hidden
  game started unelevated. Before #1201 the same game started elevated had no layer.
- Low latency and Reflex against off, in front: `docs/performance.md`, "Input delay, in front".
- AMD and Intel: not run (no such GPU here); the choice is covered by `fixes_latency_path_choice`.

## Display time and a window's vsync through the layer (#1176, #1175)

No signature or game binary is involved: both use the Vulkan layer above and public Vulkan
extensions DXVK 3.0.2 already turns on. Its log on the test PC (RTX 4070 SUPER, driver 621.24)
lists `VK_KHR_present_id`, `VK_KHR_present_wait` and `VK_KHR_swapchain_maintenance1` among the
device's enabled extensions, with `presentId`, `presentWait` and `swapchainMaintenance1` on, and
its swapchain as `Present mode: VK_PRESENT_MODE_IMMEDIATE_KHR (dynamic: yes)`.

### The layer loads in every game

Both need the layer under DXVK, so it now goes into the loader's environment at every start, not
only for a vendor's path. What changed for a device without a vendor path is three
functions: `vkCreateSwapchainKHR`, `vkDestroySwapchainKHR` and `vkQueuePresentKHR` pass through
the layer (a slot lookup and a few atomic loads per present). Since #1205 the
vendor's extensions go on every device whose GPU has them (above), so the rows switch live. `P2SR_NO_VULKAN_LAYER=1` leaves the layer out for one start
(development: the cost measure). The cost is in `docs/performance.md`.

### Display time per frame (`p2sr_trace`)

- **Pairing:** the render hook takes the frame trace's frame for each D3D9 `Present` before
  calling DXVK (`FrameMetrics::present_frame`) and hands it to the layer with the vendor path's
  frame through the same ring (`PresentHandoff`); DXVK's `vkQueuePresentKHR` takes it.
- **The time:** when the frame ended, below: with vsync when the display took it, without when the GPU had drawn it, as the
  picture goes out right then.
- **What "shown" means:** the driver's own word that the present is complete, which the Vulkan
  specification leaves to the platform. With FIFO it is the vblank that scans the image out; in a
  composed window it is when the compositor took the frame. It is not light leaving the screen.
- **DXVK's own waits:** DXVK also calls `vkWaitForPresentKHR` for its FIFO presents, from its own
  thread; two waiters on one swapchain are what DXVK itself does with its frame thread.

### How a frame ends

`FrameEnds` (`src/platform/frame_ends.h`, #2298) follows each present of the game for the pacing and for the frame trace. It
costs nothing while neither runs.

- **The GPU:** DXVK submits with `vkQueueSubmit2`, and each submission signals DXVK's timeline semaphore with its next value.
  The layer keeps the value of the frame's last submission, and a thread waits for it with `vkWaitSemaphores`.
- **With vsync** the last submission only copies the finished picture to the swapchain's image, and it waits for the display
  to give that image back. It is the one that waits on a semaphore without a value (the acquire's). So there the signal of
  the submission before it says when the frame was drawn.
- **The display:** with vsync a second thread waits for the frame's present id with `vkWaitForPresentKHR`. It has its own
  thread because the GPU is done with the next frame while the display still waits for this one.
- **Handed over before the present:** `vkQueuePresentKHR` blocks while the display's queue is full, so a frame followed only
  after it would always seem to be drawn late.
- Both threads wait in slices of 5 ms, 200 ms at most, at raised priority. A swapchain or device going away retires every
  present until then and waits for the threads to leave their slice.
- **Without vsync** the driver's word for a shown frame comes up to 2 ms after the picture went out, in steps. Until #2298 the
  trace and the HUD's input delay used it there, so they showed 1.0 to 1.4 ms too much and hid most of what the latency
  settings gain.
- **From where:** the trace counts from the frame's input read. That span is as long at 60 fps as at 1000, as the GPU is done
  long before the next frame. The HUD counts from halfway to the read before it (#2333), since what a player does waits for the
  next read: half a frame on average, so its number follows the frame rate and its cap.

### A window follows `mat_vsync` (#1175)

- **The facts:** the game asks DXVK for `D3DPRESENT_INTERVAL_IMMEDIATE` in every window and makes
  no Reset when `mat_vsync` changes there (above). DXVK 3.0.2 makes its swapchains with
  `VkSwapchainPresentModesCreateInfoKHR` (`VK_KHR_swapchain_maintenance1`) and picks each
  present's mode from the D3D9 interval.
- **What the layer does:** at `vkCreateSwapchainKHR` it keeps the swapchain's own mode and the
  modes DXVK listed. While the game's present path is a window and `mat_vsync` is non-zero (the
  client checks once a frame, `GameDisplay::follow_window`), each `vkQueuePresentKHR` that would
  present IMMEDIATE (or MAILBOX) goes as FIFO instead: DXVK's `VkSwapchainPresentModeInfoKHR` is
  pointed at FIFO for that call only, or one is added. Only where FIFO is among the swapchain's
  modes; otherwise `p2sr_status` says it can't apply. No device Reset, no new swapchain.
- **Pacing:** DXVK believes the present is immediate, so it doesn't wait for it as it does for its
  own FIFO presents. FIFO holds the frames back at the swapchain instead (the driver blocks the
  next image) and DXVK's frame latency limit then holds the D3D9 `Present`; Low latency's pacing
  follows the display as it does in fullscreen. Measured in `docs/performance.md`.
- **`p2sr_status`:** the `present:` line adds the mode of the game's last Vulkan present, e.g.
  `presented in FIFO (mat_vsync in a window, through the client's Vulkan layer)`.
- **Status:** Windows, verified in the game (`docs/performance.md`); Linux static (the same layer
  and extensions; DXVK-native's own log will say whether its swapchains are dynamic there).

# Performance fixes

The client carries p2boost's performance fixes (task 2.7, issue #21). This
document explains every one: what problem it addresses, how the problem was
found, what exactly is patched, why the output stays the same, which feature
row controls it, and what p2boost measured. It is ported from p2boost's
`technical.md` (same author, GPL-3.0). The client measurements below identify
the machine, build and scene so they can be distinguished from p2boost's.

All addresses are preferred-image addresses in the supported Steam build
(`23973718`) on Windows. Production code never uses them directly; every
patch site is found through a byte signature that must match exactly once,
and every offset it relies on is part of that signature or of a
signature-verified function body. The signatures and offsets are declared
with the game class they belong to (`src/source_sdk/`) or beside the patch,
for Windows and Linux, each with a note in [re/fixes.md](re/fixes.md). Its
"Linux" section says which rows run there.

## Contents

- [How the client applies the fixes](#how-the-client-applies-the-fixes)
- [Measuring performance](#measuring-performance)
  - [Windows on an RTX 4070 SUPER](#windows-on-an-rtx-4070-super)
  - [Linux on a Radeon RX 7600](#linux-on-a-radeon-rx-7600)
- [Performance changes](#performance-changes)
- [Loads](#loads)
- [Investigated and rejected](#investigated-and-rejected)
- [Known remaining costs](#known-remaining-costs)
- [Source layout](#source-layout)

## How the client applies the fixes

p2boost is a Source server plugin and installs from its `Load`. The client's
core loads before the engine, so the fixes go in at the engine bridge's first
`frame` event, on the game thread (`Client::first_frame`): `Fixes`
(`src/fixes/fixes.h`) first refreshes the module snapshot and connects the
interfaces they share, then each fix goes in on its own. A signature that doesn't match exactly once
disables only that fix; the reason is listed under `issues:` in `p2sr_status`
and the row reads `unavailable`. The hooks use the primitives in
`src/util/memory/hook.h` (a VMT or function-pointer swap that remembers the
previous owner, a call-site rewrite, an in-place byte patch), which restore a
location only while the client still owns it, so SAR or another tool hooking
later is never overwritten. Every fix comes out at the game's own client
shutdown, while the modules it patched are still loaded.

Each fix is one row, in its own constructor (`performance( )` puts it in the group; run
status `allowed` since verifiers approved the fixes after #580, defaults and maxima copied from p2boost's fix
table). Players switch them on the *Settings → Performance* page (#1706), but the *Steadier frame
limiter* and *Low latency*, which are in *Settings → Video → Frame rate & latency*, and the two angle
decay rows, which are in *Settings → Viewsnaps → Angle decay*. *Performance fixes* has *All performance
fixes*, then *Faster rendering*, which switches `shadow_cache`, `multicore`, `flashlight_flush`,
`occlusion_skip`, `vgui_shadow_skip` and `shadow_depth_reuse` together, *Faster loads*, which
switches `load_screen_delays`, `load_uncap` and `wake_workers` together, and *Mouse on its own
thread*; its *Advanced* row unfolds the shadow and partner view rates, the render queue depth and
*Fewer controller probes*. *Game fixes* has the rest. A group's row is on while
any of its rows is; each row keeps its own setting and `p2sr_feature` switch. A row whose fix
didn't install is greyed with the reason (#263); a group's row only when none of its rows
installed. The setting is saved with the config. *All performance fixes* does what `p2sr_performance 0|1` does (#289), and a rate takes a typed value. The commands below are for development and benchmarks:

- `p2sr_performance 0|1` is p2boost's `p2boost_enable`, the global A/B switch:
  `0` switches every performance row off and remembers their values, `1`
  brings them back (or the defaults).
- `p2sr_feature [name] [value]` is p2boost's `p2boost_fix` for every row of
  the client: with no argument it lists them, with a name it prints
  the row, its counters (hits, skips, reuses) and help, with a value it sets
  it. A row whose fix didn't install refuses a non-zero value. The client
  registers it with the engine bridge, next to `p2sr_status`, so it exists on
  every OS and game, also where the fixes don't start.
- `p2sr_trace 0|1` is `p2boost_trace`: `1` records one sample per rendered
  frame, `0` writes them to `logs/frame_metrics.csv` in the user data folder
  (never next to the game). It belongs to the engine bridge, not the fixes,
  so it also works with the fixes off or on Linux. p2boost timed frames at
  the frame limiter's engine tail; the client times them at the start of
  each frame (the first `FrameStageNotify` stage), the same interval on
  every OS. The shadow cache still adds its work to each sample. Each sample
  also has the frame's input read, render end, Present and mouse messages,
  and `p2sr_trace 0` prints the trace's summary (#1161; columns in
  [benchmarking.md](benchmarking.md), "Latency and frame pacing").

Section headings below give each fix's row name.

**Defaults (#1180).** A row is on by default only when the measurements below show it a clear win
and the best choice for every user; mixed or unmeasured results stay off. The check of every
Performance and Video row, on the numbers already taken (no new runs):

| Row | Default | Why |
|---|---|---|
| Steadier frame limiter (`frame_limiter`) | on | exact cap (352 → 360 fps), steadier frames at every cap measured, game time exact |
| Low latency (`low_latency`) | on | the maintainer's call (#1185): a clear win with vsync (4.8 against 50.7 ms input to display at 60 Hz) and where the GPU is the limit (3.1 against 7.0 ms), at no measurable cost elsewhere (#2298) |
| Render queue depth (`frame_queue_depth`) | 1 (the game's own) | 2 is faster but the moderators asked for more tests first (#1011) |
| Faster rendering (six rows) | on | +3% to +11% fps each in the lit lobby, the picture unchanged |
| Shadow depth refresh rate (`shadow_depth_fps`) | 120 | +10% fps in the split-screen lobby; a moving caster's shadow is less than 8.3 ms old |
| Partner view rate (`partner_view_fps`) | 120 | 270 → 400 fps with remote view; only the partner's picture is capped |
| Mouse on its own thread (`raw_mouse_thread`) | on (unchanged) | the maintainer's call: no cost and identical input on any mouse, and it removes the frame rate drop of 4000/8000 Hz mice. On Linux 8000 reports a second cost the main thread 2.5 ms/s instead of 14.8 ([re/raw_mouse.md](re/raw_mouse.md)) |
| Fewer controller probes (`xinput_throttle`) | on | +10.7% fps without a controller; a new one is found within a second |
| Faster loads (`load_screen_delays`, `load_uncap`, `wake_workers`) | on | CM restart 5.8 → 0.6 s, same ticks; lifting the cap confirmed by the maintainer; on Linux another 0.5 to 0.7 s less per load, same ticks |
| Don't sleep when unfocused (`no_focus_sleep`) | **off** (was on) | full speed in the background costs power; not a win for everyone |
| Keep partners when Steam logon fails, Real frame time above 1000 fps | on | fixes with no cost: a dropped partner, game time running ahead |
| NVIDIA Reflex, AMD Anti-Lag 2 (Video) | Off | on top of Low latency's pacing, Reflex gains nothing measurable here (#2298); Anti-Lag 2 kept 99% of the uncapped frame rate on the RX 7600 (#2317) |

## Measuring performance

Unless stated otherwise, the numbers below come from p2boost's `scripts/bench.ps1`.

- It launches Portal 2 itself (`-novid -high -vulkan -netconport`), drives it
  through the net console (which works from the main menu, unlike RCON),
  loads the split-screen co-op lobby with `ss_map mp_coop_lobby_3`, and
  uncaps with `fps_max 0` plus `sar_frametime_uncap 1`.
- Each named variant is a list of console commands. Variants are measured in
  interleaved rounds whose order alternates (ABBA…), so heat and background
  activity cannot favor one side. Results are average FPS with a 95%
  confidence interval and a per-round paired delta against the first variant,
  plus median, 1% low, and PresentMon CPU/GPU busy time.
- PresentMon stalls the game for up to ~120 ms about two seconds before its
  trace session ends. The runner records three extra seconds and measures
  only the requested window.
- `p2boost_status` (`p2sr_status` here) is saved before and after the rounds, so each feature's
  counters prove it ran.
- `-ProfileSeconds N` adds an elevated WPR CPU profile per variant (about
  8 kHz sampling). `research/tools/etw_profile.py` splits it by thread,
  module, function (using Ghidra function ranges from
  `research/ghidra/scripts/ExportFunctionRanges.java`), and caller chain.
  Valve code is built without frame pointers, so only about 20% of samples
  carry full stacks; exclusive per-function samples are reliable, inclusive
  totals are not.

The retail build contains VProf scopes but never records them, so VProf is
not usable for inclusive timing. Subsystem costs were instead measured by
diffing profiles taken with one subsystem disabled (for example
`r_flashlightdepthtexture 0`).

Test system for the numbers below: i7-14700KF, RTX 4070 SUPER, 2560x1440,
DXVK 3.0.2. Absolute FPS varies between sessions; compare deltas from the
same run.

### Windows on an RTX 4070 SUPER

2026-12-29, `scripts/bench.ps1 -Preset overhead` with the build of #2252 (`9ea560c4`): the stock game against the client, a
fresh game per capture, three alternating rounds of 8 s, uncapped, at a player's priority, 1280×720 on a hidden desktop.
Averages and 1% lows with 95% intervals over the rounds; the longest frame is the worst of all three.

| Map and view | Average FPS | 1% low FPS | Longest frame (ms) | vs stock |
|---|---:|---:|---:|---:|
| `sp_a3_jump_intro`, stock | 1,155.8 ± 73.9 | 652.0 | 9.5 | — |
| Client, HUD hidden | 1,701.7 ± 67.0 | 806.5 | 2.6 | +47.3% ± 14.8% |
| `sp_a3_jump_intro`, stock | 1,165.6 ± 37.0 | 676.7 | 2.3 | — |
| Client, HUD shown | 1,706.9 ± 75.7 | 809.0 | 1.6 | +46.4% ± 6.1% |
| `mp_coop_doors`, split screen, stock | 818.4 ± 50.9 | 514.9 | 3.7 | — |
| Client, HUD hidden | 1,947.2 ± 17.2 | 879.5 | 2.1 | +138.0% ± 15.5% |

No frame of the client took 3 ms or more. The HUD costs nothing that these rounds can show.

### Linux on a Radeon RX 7600

[Issue #2170](https://github.com/aIIison/client/issues/2170), 2026-12-29. Release build
`f1bf1777`, Portal 2 build 27196539, Ryzen 5 3600, 30 GiB usable RAM, Ubuntu 26.04.1
(kernel 7.0.0-48-generic), Radeon RX 7600 with 32-bit RADV 26.3.2 and DXVK-native 3.0.2.
The game ran under headless gamescope 3.16.20 on a GNOME Wayland host. The hidden Xwayland
window lets us time the game and its presentation path. It cannot show how the desktop or
monitor presents those frames.

**First comparison.** Five alternating rounds on `f1bf1777`, five seconds per capture
after five seconds of warm-up and two seconds to settle. Mesa's 32-bit overlay timed presents in fresh games at
640×360, uncapped with vsync off. The averages and 1% lows are means of each round's figure.
The longest frame is the worst across all rounds. Changes in average FPS use paired 95% intervals.

| Map and view | Average FPS | 1% low FPS | Longest frame (ms) | vs stock |
|---|---:|---:|---:|---:|
| `sp_a3_jump_intro`, stock | 819.4 | 450.5 | 133.58 | — |
| Client, HUD off | 960.6 | 372.7 | 231.64 | +17.5% ± 7.0% |
| `mp_coop_lobby_3`, stock split screen | 180.0 | 131.2 | 16.07 | — |
| Client, one view, HUD off | 218.9 | 147.4 | 16.84 | +21.7% ± 4.8% |
| Client, one view, HUD on | 222.5 | 172.4 | 6.66 | +23.6% ± 2.2% |

Both single-player runs had their longest frame in round one. Stock's 1% low climbed
from 124 to 625 FPS over the five rounds. The longer test below checks that result.
The lobby used `ss_map` on both sides. By default the client fills the screen with the controlled
robot's view, so the lobby comparison includes a change in what the game draws.

With both views visible (`ss_fullscreen_active 0`), a separate five-round run in one
game gave 251.1 FPS with the HUD off and 252.0 with it on (+0.4% ± 4.0%). The 1% lows
were 120.0 and 118.5 FPS and the worst frames 15.71 and 18.93 ms. The partner view
was capped at 120 FPS. This run had no paired stock captures.

**Warm single-player comparison.** On `dc7a955b`, the client's 1% low was **39.0 ± 33.4 FPS
lower** than stock's. The earlier gain in average FPS did not repeat (−0.8% ± 1.3%).
The client took longer at the 99th percentile in every pair (+0.212 ± 0.043 ms).

After warming the shader cache, we ran `map sp_a3_jump_intro` on the same Radeon with
the same view and resolution. Each preset ran eight alternating pairs of 20-second
captures. Each fresh game warmed up for ten seconds and settled for two. The bench
checked `fps_max 0` before each capture. The table gives total frames, means of the
rounds and the longest frame seen. Differences use paired 95% intervals.
[All rounds and frame traces](https://github.com/aIIison/client/issues/2218#issuecomment-8203183176).

| Preset and view | Frames | Average FPS | 1% low FPS | p99 (ms) | Longest frame (ms) |
|---|---:|---:|---:|---:|---:|
| `overhead`, stock | 139,976 | 863.0 | 546.7 | 1.513 | 20.026 |
| Client, HUD off | 137,815 | 855.7 | 507.8 | 1.725 | 20.106 |
| `change`, client before, HUD on | 129,987 | 806.6 | 480.6 | 1.776 | 20.082 |
| Same build after, HUD on | 130,191 | 808.2 | 474.1 | 1.776 | 20.139 |

The first-round stalls over 100 ms disappeared. The client had fewer frames of at
least 10 ms (6 against 12), but many more from 1.6 up to 2 ms (2,509 against 617).
In two short client traces, the median time from frame start to render end for
those frames was 1.585 and 1.574 ms. They still occurred with Low latency off
and with all performance fixes off. The traces do not identify the function responsible.

With the same build on both sides, average FPS changed by +0.2% ± 1.3%, the 1% low
by −6.5 ± 36.7 FPS and p99 by less than 0.001 ms (±0.023 ms). That leaves substantial
uncertainty in the size of the 1% low loss. Changes around one percent, such as the
shadow refresh result below, fit within the variation seen here. The lobby tests
used a different scene and shorter captures, so this control cannot give them a
precise threshold or measure the HUD's cost.

**Reusing thread-local storage blocks.** On 2026-12-30 the client with
[`thread_blocks`](re/thread-blocks.md) averaged **57.5% more FPS** than the client
without it (paired 95% interval ±1.3 percentage points). Its p99 frame time was
shorter than stock's in all eight rounds, by 0.301 ± 0.032 ms on average.

Each round ran stock and both client builds on `sp_a3_jump_intro` on the same Radeon,
reversing the order every round. Fresh games warmed up for ten seconds and settled
for two before each 20-second Mesa capture. The frame rate was uncapped. Both client
builds had the HUD off and none of the three recorded a demo.
[Results by round](https://github.com/aIIison/client/pull/2331).

| Build | Average FPS | 1% low FPS | Median (ms) | p99 (ms) |
|---|---:|---:|---:|---:|
| Stock | 867.6 | 564.0 | 1.120 | 1.506 |
| Client before the cache | 857.4 | 514.9 | 1.127 | 1.591 |
| Client with the cache (`3a481b95`) | 1,350.6 | 681.9 | 0.711 | 1.205 |

The game loaded Ubuntu's 32-bit glibc 2.43-2ubuntu2.8. Its `___tls_get_addr` wrapper
saves and restores registers even when the thread already has the block. A cache hit
avoids that work. On older glibc versions without this wrapper we expect a smaller gain.

**One setting at a time.** Back on `f1bf1777`, both views in the lobby, one game per setting, three
alternating pairs of five-second captures. Each arrow goes from off to on unless
the row gives two values. The game ran uncapped except for the limiter comparison.
The last column gives the paired change in average FPS and its 95% interval.

| Setting | Average FPS | 1% low FPS | Longest frame (ms) | Paired FPS change |
|---|---:|---:|---:|---:|
| `shadow_cache` | 239.8 → 248.5 | 106.4 → 117.8 | 15.47 → 10.90 | +3.6% ± 1.4% |
| `multicore` | 247.6 → 251.7 | 121.7 → 121.9 | 9.22 → 9.61 | +1.8% ± 9.2% |
| `flashlight_flush` | 244.7 → 248.1 | 119.7 → 116.5 | 9.32 → 27.24 | +1.3% ± 11.0% |
| `occlusion_skip` | 249.4 → 256.8 | 111.5 → 121.7 | 18.97 → 9.65 | +3.0% ± 3.2% |
| `vgui_shadow_skip` | 249.9 → 256.2 | 115.3 → 120.4 | 17.14 → 19.05 | +2.53% ± 2.52% |
| `shadow_depth_reuse` | 227.2 → 258.4 | 121.2 → 125.1 | 10.96 → 8.72 | +13.7% ± 4.1% |
| `frame_limiter` at 120 FPS | 119.9 → 120.0 | 65.0 → 69.5 | 18.24 → 15.08 | +0.1% ± 0.3% |
| `low_latency` | 255.9 → 251.7 | 117.5 → 119.1 | 11.25 → 9.91 | -1.6% ± 7.2% |
| `raw_mouse_thread` | 246.2 → 251.0 | 119.5 → 110.2 | 14.61 → 19.35 | +1.9% ± 1.5% |
| `frame_queue_depth` (1 → 2) | 246.9 → 290.2 | 118.6 → 140.8 | 19.15 → 9.15 | +17.6% ± 6.7% |
| `shadow_depth_fps` (0 → 120) | 249.5 → 251.4 | 130.7 → 122.4 | 15.60 → 9.91 | +0.76% ± 0.84% |
| `partner_view_fps` (0 → 120) | 209.3 → 258.3 | 146.6 → 124.2 | 16.74 → 9.67 | +23.4% ± 5.7% |

Capping the partner view at 120 Hz raised average FPS, but the 1% low fell in all
three pairs. The same happened with the shadow refresh cap
([#2231](https://github.com/aIIison/client/issues/2231), [#2230](https://github.com/aIIison/client/issues/2230)).
Both have since been changed ("Which frames redraw" under Partner view cap) and not been measured again on Linux.
The intervals for multicore, flashlight flush and occlusion skipping include zero
([#2232](https://github.com/aIIison/client/issues/2232)). The 1.9% gain with the mouse idle is too small
to infer a benefit for mouse input. These captures measure throughput. The input tests below exercise the mouse thread.
Linux has no XInput, so `xinput_throttle` was unavailable.

With the game capped at 120 FPS, two more pairs isolated the partner refresh rate.
Drawing both views every frame gave 120.0 FPS with an 86.3 FPS 1% low. Refreshing the
partner at 120 Hz gave 119.9 FPS with a 63.1 FPS 1% low. The present intervals alternated
between roughly 3 and 13 ms. Their standard deviation rose from 1.9 to 5.2 ms.

The client traced three more pairs with Low latency off and on. The median time
from the last input read to driver-reported presentation was 7.68 ms off and
7.76 ms on. The 99th percentile went from 10.87 to 10.57 ms. This gave no clear
advantage in the uncapped lobby ([#2235](https://github.com/aIIison/client/issues/2235)).
See [latency and frame pacing](benchmarking.md#on-linux) for all three display modes
with vsync on and off.

**In the world.** Five-second traces with one overlay at a time in `sp_a3_crazy_box`.
The demo-backed traces needed a second session with access to the board. The recorded
partner was waiting at the start of a different level, `mp_coop_doors`.

| Drawing | Average FPS | 1% low FPS | Longest frame (ms) |
|---|---:|---:|---:|
| None | 393.2 | 213.1 | 6.00 |
| World record ghost | 390.6 | 222.3 | 9.68 |
| Route line | 389.5 | 240.8 | 5.65 |
| Triggers | 394.8 | 248.6 | 5.55 |
| Viewsnaps | 385.0 | 230.6 | 6.76 |
| Recorded partner | 794.8 | 437.4 | 5.88 |

**Mouse input.** In `tests/game/mouse_cost.ps1`, moving input to its own thread cut
the added main-thread cost from 2.64 to 0.24 ms/s at 1,000 reports/s, 8.28 to 0.97 at
4,000 and 14.64 to 1.78 at 8,000. The synthetic feed's counts matched in every case
except both 8,000/s trials with the thread off ([#2225](https://github.com/aIIison/client/issues/2225)).

**Menus.** Mesa timed presents for the stock and client menus. One capture per
menu at 640×360, uncapped with vsync off, after five seconds to settle. The pause
menu was over `sp_a1_intro3`. The client's longest paused frame was an isolated
20.59 ms interval. The next longest was 2.52 ms.

| Menu | Average FPS | 1% low FPS | Longest interval (ms) |
|---|---:|---:|---:|
| Stock main | 3,929 | 399 | 38.07 |
| Client main | 3,755 | 1,827 | 6.78 |
| Stock pause | 1,282 | 878 | 1.84 |
| Client pause | 1,516 | 795 | 20.59 |

The next two tables use the client's own game-thread clock. In `tests/game/menu_frames.cfg`
each trace lasted about four to five seconds. The level, pause menu and HUD editor use `sp_a1_intro3`.

| Scene | Average FPS | 1% low FPS | Longest frame (ms) |
|---|---:|---:|---:|
| Main menu | 4,339 | 1,824 | 12.28 |
| Challenge mode | 2,351 | 1,572 | 1.18 |
| Scrolling chapters | 2,343 | 1,176 | 5.71 |
| Workshop | 2,598 | 1,810 | 1.22 |
| Settings | 1,220 | 982 | 4.00 |
| First press and drag in Settings, 1,000 moves/s | 1,065 | 137 | 292.14 |
| Changing Settings pages | 1,405 | 134 | 24.49 |
| In the level | 1,402 | 647 | 2.16 |
| Pause menu | 1,421 | 977 | 1.86 |
| HUD editor | 1,234 | 605 | 2.22 |

The scripted drag began on the View heading at (290, 336). The 292 ms frame came
before the pointer moved. A fresh game reproduced the delay at 283.70 ms
([#2215](https://github.com/aIIison/client/issues/2215)). Each of the six Settings page
changes had a frame between 13.89 and 24.49 ms ([#2223](https://github.com/aIIison/client/issues/2223)).

**Menu interactions.** Further traces used the game's test pointer and UI probes.
The chamber board had 24 rows with pictures and Workshop's Popular list had 50 maps.
The board tabs switch between Your runs and Board. Workshop switches between Popular
and New. Each tab test made six changes.

| Action | Average FPS | 1% low FPS | Longest frame (ms) |
|---|---:|---:|---:|
| Scroll the board | 1,028 | 152 | 32.27 |
| Scroll the board while paused | 681 | 102 | 48.76 |
| Switch board tabs | 901 | 76 | 25.60 |
| Switch board tabs while paused | 619 | 64 | 26.28 |
| Scroll Workshop | 1,278 | 423 | 4.54 |
| Switch Workshop tabs | 845 | 71 | 184.98 |
| Open Settings from the main menu | 576 | 69 | 41.17 |
| Drag Field of view, 1,000 moves/s | 327 | 49 | 22.29 |
| Drag Field of view while paused, 1,000 moves/s | 235 | 41 | 24.77 |
| Change Settings pages while paused | 627 | 107 | 17.89 |
| Drag the HUD timer in the editor opened from pause | 1,121 | 223 | 8.89 |

The board had long frames both scrolling and switching tabs
([#2224](https://github.com/aIIison/client/issues/2224)). Workshop had one large
stall per tab test, 102.86 ms with the probe and 184.98 ms with the pointer
([#2236](https://github.com/aIIison/client/issues/2236)). Dragging at y = 356 changed
the field of view from 90 through 122 to 53. That trace had 187 frames over 16.67 ms.
At 125 and 8,000 moves/s the counts were 190 and 197
([#2237](https://github.com/aIIison/client/issues/2237)).

**Starting and saving.** With the startup film skipped, 8.104 s elapsed from the launcher
command to the end of the boot screen, which was up for 8.005 s. The first Challenge Mode
load of `sp_a1_intro3` took 5.391 s to reach `level_start`.

Restarting with instant savestates took 9.2 s from click to map. In a separate trace on
`sp_a1_intro3`, saving a 407 MB instant state took a 300.66 ms frame and restoring it
took a 97.99 ms frame (96 ms in the load log, [#2233](https://github.com/aIIison/client/issues/2233)).
The frame with the engine's ordinary `save` command took 10.99 ms. The trace gives no time
for the file to finish writing.

**Warm loads.** The `loads` preset timed three alternating pairs from the command to the
first controllable frame. Both sides ran the client with `p2sr_performance` off or on.

| Load | Off (ms) | On (ms) | Paired change (ms, 95% interval) |
|---|---:|---:|---:|
| Elevator to `sp_a1_intro4` | 6,935 | 1,386 | −5,550 ± 42 |
| Loading an engine save on `sp_a1_intro3` | 1,824 | 1,251 | −573 ± 56 |
| Co-op to `mp_coop_race_2` | 2,705 | 1,516 | −1,188 ± 55 |
| Challenge Mode restart on `sp_a1_intro3` | 1,901 | 1,154 | −747 ± 21 |

The old level and level start ticks matched for the elevator, co-op and restart.
The Challenge Mode timer started at tick 66 on both sides. The bench made a fresh
save each time. The restored ticks varied, with six ticks from `map_loaded` to
`level_start` in all six loads.

Switching one row at a time at a 60 FPS cap, `wake_workers` saved 755 ± 9 ms per
Challenge Mode restart and `load_uncap` saved 61 ± 16 ms. The difference with
`load_screen_delays` was +8.6 ± 8.9 ms ([#2239](https://github.com/aIIison/client/issues/2239)).
All three tests used three pairs and had identical timing ticks.

**Half an hour of restarts.** After one warm-up restart in Challenge Mode on
`sp_a1_intro3`, the game restarted every 12 seconds. The load counter advanced
on all 150 restarts. The player stayed still. Each five-second trace started
about four seconds after the restart, so it excludes the load itself.

| Point | Resident memory (MiB) | `p2sr.log` (bytes) | Average FPS | 1% low FPS | Longest frame (ms) |
|---|---:|---:|---:|---:|---:|
| Start | 575.56 | 1,690 | 1,502.6 | 642.9 | 2.140 |
| After 30 minutes | 590.05 | 1,690 | 1,502.9 | 651.5 | 2.110 |

Resident memory grew by 14.49 MiB, including 11.13 MiB in the first six minutes.
The log stayed the same size and the two traces showed no slowdown.

## Performance changes

### The client's DXVK

**Problem.** Portal 2 ships a DXVK of 2021 (1.9.1) whose per-draw translation cost
dominates CPU-bound scenes. GPU utilization stays low while the CPU feeds
draws.

**Change.** p2boost accepts exactly one replacement for the shipped binary:
the official DXVK 3.0.2 x86 `d3d9.dll`
(`44a2e749694128710cce3a545c954bd9d986dd6a8ea61bb08d931c2ef0190488`). p2boost
swaps it into `bin\`; the client never touches the game folder (plan section 2),
so it ships the same file in its own folder as `dxvk/dxvk_d3d9.dll` and loads it
there (#383). `scripts/lib/dxvk.ps1` downloads the pinned release, checks the
archive's and the DLL's hashes, and `scripts/install.ps1` and `scripts/package.ps1`
copy it into the client folder with DXVK's license; it is never committed.

The game always draws through it (#2173); it is allowed in runs (#720). Until 0.1.0-beta.18 a
row of Settings could switch it off. While `p2sr.exe` starts the core, before `launcher.dll`,
the core loads `<client>/dxvk/dxvk_d3d9.dll` by full path. `shaderapivk.dll` imports
`dxvk_d3d9.dll` by bare name, so when the engine loads it later the Windows
loader binds that import to the module already loaded under that name and
never opens `bin\dxvk_d3d9.dll` ([re/renderer.md](re/renderer.md#loading-a-different-dxvk-without-touching-the-game-folder)).
If the file is missing or the loader
refuses it, the game loads its own DXVK as usual and `p2sr_status` says why
under `issues:`. A game that doesn't end up on the `-vulkan` renderer (the boot
step always adds `-vulkan`, but `-noshaderapi` or gamepad UI mode with `-dx9`
win) never loads shaderapivk, so neither DXVK runs, and the render hook's own
line in `p2sr_status` says so.

On Linux (#389) the same release's DXVK-native `libdxvk_d3d9.so` ships as
`dxvk/libdxvk_d3d9.so`, with its SONAME set to the game's `libdxvk_d3d9.so` so
the dynamic loader gives `shaderapivk.so` the copy already loaded, and the core
sets `DXVK_WSI_DRIVER=SDL2` for it unless the player set it
([re/renderer.md](re/renderer.md#the-bundled-dxvk-native-linux-389)). The [Linux measurements](#linux-on-a-radeon-rx-7600) use this build.

**Result (p2boost's measurement).** Split-screen lobby: 2.03x frame rate
(3.94 → 1.94 ms mean) with GPU busy time unchanged, so the whole saving is CPU
translation cost. A light 1400 FPS scene is unchanged. The client loads the
byte-identical file, so these numbers stand; no new bench was run.

### Hitches in a run (#2297)

**Found with** a real run of Portal Gun (22.66 s), driven on a live server (`p2sr_test_drive`) from a fresh start of the game,
uncapped on an RTX 4070 SUPER. Each slow frame was taken apart with a kernel trace (xperf), a log of every pipeline
DXVK makes and a log of every layout of the UI. The hitches came at the same moments in every run.

**DXVK made shaders twice.** In a 32-bit game it lets go of the pipeline libraries it compiled while loading, to save memory, and
compiles them again on its render thread when a draw needs them. The first portal needs 144 at once: a frame of 14 to 25 ms.
The client sets `dxvk.trackPipelineLifetime = False` in `DXVK_CONFIG` before DXVK loads, so they stay; in the run DXVK then makes
5 libraries instead of 469. A `DXVK_CONFIG` of the player's own takes its place.

**Panels were laid out twice in every frame while they moved.** A HUD panel that grows (`src/ui/size_motion.h`) and a part that
opens or closes (`src/ui/fold_motion.h`) now move by whole pixels and are laid out only when they do. The timer's panel takes
about 1 ms to lay out, and each split makes it grow for 0.2 s: about 360 fps in that time before, about 1,200 now.

**Result.** The first lap from 1.5 s after its start, in front, borderless at 1920x1080, two runs of each in turn:

| | Before | After |
|---|---:|---:|
| Average | 2054, 2027 fps | 2080, 2040 fps |
| 1% low | 592, 590 fps | 777, 746 fps |
| 0.1% low | 275, 282 fps | 477, 445 fps |
| Frames over 2.5 ms | 81, 82 | 4, 6 |
| Longest frame | 15.8, 14.4 ms | 5.2, 5.1 ms |

**Cost.** The shaders that stay take about 150 MB of the game's 4 GB of address space on one map. It doesn't
add up from map to map: all 63 single-player maps loaded one after another in one session left at least 1,943 MB free, 1,762 MB
of it in one piece.

**A split laid the timer out three times** (#2308), in one frame of 4.8 ms. That frame now takes 2.2 ms, and the slow frames
while the panel grows add up to about 14 ms instead of 64:
- A new row's hidden parts were taken for parts that close, which cost a second layout. A part that was never laid out can't.
- A panel on its way to a new size is held in both directions, also in the one that stays as it is.
- A flex box that fits its content was laid out twice for its width (`third_party/rmlui/P2SR_PATCHES.md`), and so was every one
  inside it.

The same lap, three runs of each in turn, against the build before it:

| | Before | After |
|---|---:|---:|
| Average | 2050, 2042, 2023 fps | 2056, 2039, 2045 fps |
| 1% low | 734, 775, 778 fps | 824, 818, 829 fps |
| 0.1% low | 455, 460, 461 fps | 539, 501, 518 fps |
| Frames over 2.5 ms | 7, 6, 6 | 2, 3, 4 |

**What is left** in that run:
- The 1% low is now the frames with game ticks. Alone, the game runs its ticks in pairs (`sv_alternateticks`), so there are 30 of
  them a second. Such a frame takes about 0.74 ms longer: 0.30 ms the server's own simulation, 0.12 ms the state it packs and
  sends to the player (all of it while a demo is recorded), 0.03 ms the reports a demo gets (`DemoStamps::write_reports`), and the
  rest is spread over the engine's and the client's part of the tick. The first two are the game's own work: doing less of it, or
  doing it in another frame, would change the run or its demo. In the client's part nothing big stands out.
  The server also updates a line-of-sight cache on every tick that is always empty (`server.dll` `0x10224a40`). Skipping that would
  save an estimated 0.01 to 0.03 ms, but it means patching the server in a run, so it is left alone.

**The first lap after a load had a frame of 5 ms** (#2311), 1.5 to 4 s after its start. The game writes what changes from frame to
frame into one dynamic vertex buffer of 4 MB (`shaderapivk.dll+0x5b30`) and discards it when it is full. Each discard needs a fresh
copy while the card still reads the old ones, so at full speed many are in use at once. DXVK takes them from its pool of video memory
that the processor can write to, and that pool grew by 8 and 16 MB during the lap (`DxvkMemoryAllocator::allocateDeviceMemory`).
Windows takes 3 to 5 ms to provide such a block, and the frame waited for it.

`VertexMemory` (`src/fixes/loading/vertex_memory.h`) makes eight such buffers when a map has loaded, all at once, and releases them. The
pool has grown by then and keeps the memory. DXVK gives back a block that nothing used for 20 s, so after a long wait at the start the
frame may come back. Laps of Portal Gun, 8 s each:

| | Before | After |
|---|---:|---:|
| Average | 2144, 2137 fps | 2162, 2154, 2142 fps |
| 1% low | 871, 843 fps | 951, 920, 935 fps |
| 0.1% low | 471, 472 fps | 667, 619, 622 fps |
| Longest frame before the split | 4.8, 5.0 ms | under 2.5 ms |

**A game tick costs a frame no more than in the stock game** (#2263), unless a demo is recorded. The client records one by itself, and
the engine then leaves its shortcut for a local game off (`engine.dll+95a10`) and sends the player the full state, as the demo needs it.
`sp_a3_jump_intro` on Windows, HUD off, two runs each; how much longer a frame with ticks is than one without:

| | With ticks, longer by | 1% low |
|---|---:|---:|
| Stock game | 0.44, 0.44 ms | 907, 899 fps |
| Client, no demo | 0.47, 0.44 ms | 1074, 1111 fps |
| Client, recording | 0.53, 0.53 ms | 989, 986 fps |

- Even while it records, the client's whole frame with ticks is as long as the stock game's without a demo: 0.96 ms against 0.98.
- The stock game's time runs too fast above 1000 fps, which also spreads its ticks over more frames. `sv_cheats 1; host_timescale 1.001`
  stops that; the first two rows ran with it.
- So compare with a demo on both sides or on neither. `scripts/bench.ps1 -Preset overhead` records none.

### Multicore rendering (`multicore`)

**Problem.** `mat_queue_mode -1` (the default) already selects queued
multithreaded rendering on any CPU with two or more physical cores
(`CMaterialSystem::AllowThreading`), but the video options' "Multicore
rendering: Disabled" saves 0, and Portal Stories: Mel maps force 0 through a
`logic_auto` after spawn. Mode 0 renders single-threaded.

**Change.** The client runs `mat_queue_mode 2` through the engine's client
command path, so the change callback runs, and re-asserts it every frame.
The first time it raises the value, it remembers the game's own value and
restores it when `p2sr_performance 0`, `p2sr_feature multicore 0`, or the game's client shutdown
turns forcing off. `mat_queue_mode` is archived, so a config that already
saved 2 is left alone.

**Result.** One CPU-bound scene: 150 FPS at mode 0 vs 260 FPS at mode 2.
Split-screen lobby, stock: mode 0 158, mode -1 249 FPS. With the default
`-1` this fix changes nothing; it only matters where 0 was set.

### Frame limiter overshoot (`frame_limiter`)

**Problem.** `CEngine::Frame` accumulates elapsed time and compares it with
the `fps_max` interval. After producing a frame it zeroes the accumulator
(engine RVA `0x1fa043`), discarding the normal overshoot of the deadline
poll, so the real rate drifts about 2.2% below `fps_max`.

**Change.** That reset is replaced by a call that subtracts one interval
when the overshoot is under 10% of a frame and otherwise zeroes as before,
so real hitches still restart the phase and no catch-up frames occur. Each
frame is then due one interval after the previous one was due: the
deadline schedule the verifiers asked for.

**Game time (#580).** The accumulated interval is not only what `fps_max`
waits on: `CEngine::Frame` hands the same float to the host frame as the time
to simulate ([re/fixes.md](re/fixes.md#the-host-frames-call)). p2boost's carry was
therefore simulated twice, once in the frame that overshot and again in the
next, and game time ran ahead of real time by the overshoot. The verifiers
measured about 0.2%; the client's hidden game at `fps_max 300`, which ran
below the cap so most frames carried, measured +2.1% and +3.3% (1838 and 1860
ticks in 30 s instead of 1800, `tests/game/timescale.ps1`). The fix now also
rewrites that call and passes the interval minus the carry the last frame
left in it: the real time since the previous frame, exactly what the stock
engine simulates. After the change the same test reads 1800 to 1802 ticks in
every 30 s stretch, the fix on or off (docs/verification.md). Without that
call site the row stays unavailable; Linux has it since #594.

**The engine's minimum (#1377).** Taking the carry back out leaves the real time
since the last frame, and the engine counts a frame time under 1 ms as 1 ms
([re/frametime.md](re/frametime.md)) unless `frametime_uncap` is on. Near 1000
fps the carry let a frame start on less than that: at `fps_max 999` a frame
woken 20 µs late carries 20 µs, the next is due after 0.981 ms and is counted
as 1 ms, so the moderators measured 3616 ticks in 60 s. The fps_max check now
also holds a frame that carries time until 1 ms of new time has passed (the
interval, above 1000 fps), whatever the limiter's setting, so neither a change
of fps_max nor switching the limiter off lets a carry through. Without the
check's hook nothing is carried.

**Result.** `fps_max 360`: 352 → 360 FPS in both A/B orders (p2boost). In the
hidden test game at `fps_max 300`: 272 and 281 FPS against 259 to 277 off.

### Precise frame wait and Low latency (`frame_limiter`, `low_latency`)

**Problem.** Below the cap, `CEngine::Frame`'s fps_max check says "not yet" and the engine sleeps
1 ms (while 2.25 ms remain) or returns at once, and the game's loop calls again: a busy spin of
dozens of calls per frame whose last call lands anywhere in one loop turn, so frames start late
and unevenly. With vsync or a GPU-bound game, frames also queue behind the display: the game
samples input up to a few frames before that frame can be shown.

**Change (#1168).** The frame limiter's hook now also owns the fps_max check's call
([re/latency.md](re/latency.md#the-frame-limiters-wait-and-low-latencys-pacing-1168)): it
waits on a high-resolution timer and a short final spin until the frame is due, leaving the game's
loop the time it needs to read input just before the frame. Low latency (on by default) adds
just-in-time pacing: each frame starts just early enough to reach the GPU, or the display with vsync, when the one ahead
of it is out of the way, so its input doesn't get old in a queue. Since #2298 the pacing knows when that is from the real end
of each frame ([re/latency.md](re/latency.md#how-a-frame-ends)); before, it guessed from how long DXVK held each Present, and
missed most queues. It also raises the game and presenting threads' priority.
Neither changes the time a frame simulates ([verification.md](verification.md#measurements)).

**Result.** `scripts/latency_bench.ps1`, borderless at the screen's size (2560x1440, 360 Hz,
RTX 4070 SUPER), 20 s, defaults, before = `perf-latency` before #1168:

| Run | Avg FPS | 1% low | 0.1% low | Frame time SD ms | Input to present p50 / p90 / p99 / max ms |
|---|---:|---:|---:|---:|---|
| `fps_max 999`, before | 998.6 | 958.5 | 716.4 | 0.026 | 0.686 / 0.763 / 1.310 / 4.873 |
| `fps_max 999`, after | 999.0 | 988.7 | 943.1 | 0.004 | 0.695 / 0.779 / 1.297 / 1.978 |
| `fps_max 240`, before | 240.0 | 229.7 | 222.1 | 0.029 | 0.750 / 1.249 / 1.796 / 5.256 |
| `fps_max 240`, after | 239.8 | 222.5 | 200.7 | 0.050 | 0.758 / 1.246 / 1.605 / 2.602 |
| fullscreen, `mat_vsync 1` (360 Hz), before | 360.0 | 315.1 | 240.1 | 0.097 | 5.462 / 5.492 / 5.508 / 7.735 |
| fullscreen, `mat_vsync 1` (360 Hz), after | 360.0 | 335.0 | 275.3 | 0.060 | 0.992 / 1.320 / 1.780 / 2.649 |

With vsync, frames no longer wait in the queue: input reaches Present 4.5 ms sooner at the
median, with steadier frames. Uncapped and at 999 nothing queues, so the pacing stays idle and
the precise wait gives the steadier frames. At 240 the lows of this single run are lower (one
run each; a frame in a hundred started up to 0.3 ms late); input to present is unchanged or
better. In the hidden 640x360 test game at `fps_max 300`, the limiter alone reaches 298.7 to 299.1
FPS (frame time SD 0.137 ms) against 275 FPS (0.279 ms) with the engine's wait.

**Vendor paths (#1177).** NVIDIA Reflex (`VK_NV_low_latency2`) and AMD Anti-Lag 2
(`VK_AMD_anti_lag`) need the game's Vulkan device to enable an extension when it is made, which
DXVK's d3d9 doesn't on 32-bit. The client's own Vulkan layer does it
([re/latency.md](re/latency.md#the-clients-vulkan-layer-1177)) wherever the GPU has the
extension (#1205); without the layer, a probe at start (its own Vulkan instance, on a thread)
finds the GPU's path. Since #1180 the paths are their own rows on the
*Video* page, next to the FPS cap and vertical sync, as games show them: **NVIDIA Reflex** (Off,
On, On + Boost, which also keeps the GPU's clocks up) only on an NVIDIA GPU whose driver has the
extension, **AMD Anti-Lag 2** (Off, On) only on an AMD GPU whose driver has it, neither elsewhere
(Intel has no Vulkan extension). A row that isn't shown reads Off. A change applies on the next frames, with no restart
(#1205). Since #2298 both run together with the pacing, which stepped aside for them before: NVIDIA's own wait alone is no
faster in any case measured, does nothing with vsync, and costs short frames much of their rate
([re/latency.md](re/latency.md#the-drivers-wait-comes-on-top-of-the-pacing-2298)). DXVK itself leaves `VK_NV_low_latency2`
off on 32-bit for "driver issues". Both default to Off. The results are in "Input delay, in front" below.

**The layer's cost** (one run each, borderless, `fps_max 999`, Client pacing, `-SameDesktop`): no
layer 518.7 fps (1% low 398.9, 0.1% low 344.0, input to present p50 0.959 ms); layer loaded,
markers off 561.3 (417.7, 324.8, 0.916); layer and markers 568.6 (413.3, 388.6, 0.921). No cost
shows: the runs differ by the desktop's own variation.

### Input to display, and three calls taken again (#1176, #1175)

**Measure.** `p2sr_trace` now has each frame's display time: the client's Vulkan layer waits for
the frame's present with `VK_KHR_present_wait` on a thread of its own and stamps when the driver
says it was shown ([re/latency.md](re/latency.md#display-time-and-a-windows-vsync-through-the-layer-1176-1175)).
Input to display, from the frame's input read to that moment, is the end-to-end measure on any GPU
the driver supports it on; the bench prints it next to input to present. For that the layer now
loads in every game, not only for Reflex or Anti-Lag 2.

**A window follows `mat_vsync` (#1175).** The game asks DXVK for immediate presents in every
window and makes no Reset when `mat_vsync` changes there, so borderless always tore. The layer
now presents a window's frames in FIFO while `mat_vsync` is on, switching the mode per present on
DXVK's own swapchain (`VK_KHR_swapchain_maintenance1`), with no device Reset. Low latency's pacing
and DXVK's frame limit pace it as in fullscreen: borderless at `mat_vsync 1` ran at 360.0 fps on
the 360 Hz screen, as fullscreen did (table below), and the hidden 1280x720 test window at 360.0
fps (`tests/game/timescale_display.cfg`). `p2sr_status`'s `present:` line ends with the mode in
use, e.g. `presented in FIFO (mat_vsync in a window, through the client's Vulkan layer)`.

**The layer's cost.** `latency_bench.ps1 -SameDesktop -NoLayer` against the same run with the
layer (and its display thread timing every frame), `fps_max 999`, two pairs of runs:

| Run | Borderless FPS / 1% low | Fullscreen FPS / 1% low | Input to present p50 ms (borderless / fullscreen) |
|---|---|---|---|
| no layer, 1 | 591.6 / 442.5 | 592.0 / 475.6 | 0.902 / 0.918 |
| layer, 1 | 590.4 / 340.3 | 591.9 / 477.4 | 0.970 / 0.909 |
| no layer, 2 | 557.3 / 391.8 | 552.8 / 386.2 | 0.932 / 0.985 |
| layer, 2 | 561.1 / 419.9 | 507.8 / 362.6 | 0.966 / 1.043 |

No difference holds across the two pairs: each moves one way in one pair and the other way in the
other, by no more than the desktop's own run-to-run variation (the same case moved 590 to 561 fps
between pairs). The layer's work per present without a trace is a table lookup and a few atomic
loads. So it loads by default; `P2SR_NO_VULKAN_LAYER=1` leaves it out for a start.

**The three calls, end to end.** `latency_bench.ps1 -SameDesktop -Mode borderless,fullscreen`,
one 8 s run per case, `sp_a1_intro3`, 2560x1440 at 360 Hz, RTX 4070 SUPER (driver 621.24), DXVK
3.0.2, hidden game on the shown desktop. Baseline: Low latency on with Client pacing, no
`DXVK_CONFIG`. Input to display p50 / p99 ms, then average fps and 1% low:

| Case | Mode | Baseline | `d3d9.maxFrameLatency = 1` | `dxvk.latencySleep = True` | Low latency off |
|---|---|---|---|---|---|
| `fps_max 999` | borderless | 2.59 / 3.80; 590 fps, 340 | 5.50 / 7.02; 327 fps, 262 | 2.94 / 4.21; 60 fps | 4.89 / 6.37; 592 fps, 165 |
| `fps_max 999` | fullscreen | 2.55 / 3.75; 592 fps, 477 | 5.54 / 6.74; 326 fps, 252 | 2.88 / 4.06; 60 fps | 4.90 / 5.78; 614 fps, 439 |
| `fps_max 240` | borderless | 2.29 / 3.70; 239 fps, 180 | 2.31 / 3.50; 240 fps, 215 | 2.96 / 4.46; 59 fps | 2.61 / 4.84; 240 fps, 208 |
| `fps_max 240` | fullscreen | 2.30 / 3.92; 240 fps, 215 | 2.30 / 3.48; 240 fps, 218 | 3.21 / 4.69; 59 fps | 2.57 / 4.64; 240 fps, 205 |
| `mat_vsync 1` | borderless | 3.75 / 5.19; 360 fps, 325 | 3.83 / 5.52; 360 fps, 304 | 2.91 / 4.50; 59 fps | 8.26 / 10.58; 360 fps, 314 |
| `mat_vsync 1` | fullscreen | 3.78 / 5.51; 360 fps, 335 | 2.73 / 5.20; 360 fps, 301 | 2.90 / 4.15; 61 fps | 8.23 / 10.22; 360 fps, 298 |

A second pair at `fps_max 240` (Low latency on against off): borderless 2.69 / 5.17 ms against
2.51 / 4.87, fullscreen 2.60 / 4.91 against 2.58 / 5.00, 1% lows 211 / 210 against 211 / 212.

The maintainer's rule for defaults (2026-12-15): on only when it wins clearly in every case
measured. So:
- **`d3d9.maxFrameLatency = 1`: not set.** Uncapped it halves the frame rate (590 → 327 fps) and
  doubles input to display (2.6 → 5.5 ms): with one frame in flight the CPU waits for the GPU
  every frame. At 240 it changes nothing but p99; with vsync it ends fullscreen frames 1 ms sooner
  at the median but borderless not, and lowers the lows in both.
- **`dxvk.latencySleep = True`: not set.** It held the game at about 60 fps in every case. Its
  input to display looks short only because the frame then waits nowhere else.
- **Low latency: stays on by default** (the maintainer's call). It wins clearly with vsync and where the GPU is the limit. Where
  neither holds the frames back, nothing queues and there is nothing to remove. "Input delay, in front" has today's numbers.

### Input delay, in front (#2298)

The numbers above come from a game without focus, and from a trace that showed 1.0 to 1.4 ms too much without vsync. These are
from 2026-12-30: the game in front at 1920x1080 on a 60 Hz screen, RTX 4070 SUPER (driver 621.24), `sp_a1_intro3`, the player
standing still, 3 s a case. Input to display (median), frame rate and 1% low:

| | Off | Low latency | Reflex | Reflex + Boost |
|---|---:|---:|---:|---:|
| uncapped | 1.25 ms, 2588 fps, 1078 | 1.26 ms, 2591 fps, 1198 | 1.26 ms, 2604 fps, 1213 | 1.26 ms, 2597 fps, 1159 |
| 8x MSAA | 2.57 ms, 1396 fps, 789 | 1.28 ms, 1392 fps, 785 | 1.27 ms, 1384 fps, 768 | 1.26 ms, 1378 fps, 791 |
| 8x MSAA, every sample shaded | 9.48 ms, 409 fps, 299 | 3.10 ms, 400 fps, 302 | 3.10 ms, 401 fps, 306 | 3.11 ms, 401 fps, 302 |
| 360 fps cap | 1.25 ms, 360 fps, 350 | 0.91 ms, 360 fps, 351 | 0.91 ms, 360 fps, 359 | 0.91 ms, 360 fps, 351 |
| vsync (60 Hz) | 50.8 ms, 60 fps, 59 | 4.5 ms, 60 fps, 60 | 4.6 ms, 60 fps, 60 | 4.5 ms, 60 fps, 59 |

(Every sample shaded is `d3d9.forceSampleRateShading`, a stand-in for a slow GPU. Off had 7.0 ms in two other runs: the queue
holds one frame more or less.)

A Portal Gun lap, driven by `p2sr_test_drive`, 14 s a case. One lap each, with vsync the median of four to six:

| | Off | Low latency | Reflex |
|---|---:|---:|---:|
| uncapped | 1.17 ms, 2333 fps, 773 | 1.19 ms, 2299 fps, 837 | 1.20 ms, 2278 fps, 784 |
| 8x MSAA | 2.47 ms, 1393 fps, 630 | 1.55 ms, 1363 fps, 616 | 1.54 ms, 1365 fps, 616 |
| 240 fps cap | 1.22 ms, 240 fps, 234 | 1.22 ms, 240 fps, 237 | 1.22 ms, 240 fps, 234 |
| vsync (60 Hz) | 50.7 ms, 60 fps, 59 | 4.8 ms, 60 fps, 59 | 4.9 ms, 60 fps, 59 |

- **Uncapped and with a cap** the GPU is done long before the next frame comes. Nothing waits, so there is nothing to gain.
- **With vsync** three frames wait in line without the pacing. That line also hides most stalls of the
  game: with the pacing on, a frame that takes 14 ms or more shows as a repeated picture. That happened 3 times in 11 laps
  (154 s), against none in 4 laps with everything off. Two were the first uses of something in the first lap of a game, and
  once the game's own thread stood still for 42 ms (that lap's 1% low: 43 fps). No frame came late because of the pacing.
- **Boost** changes nothing that can be measured on this GPU.
- A screen with a variable refresh rate was simulated only (`tests/test_latency_pacer.cpp`).

#### Anti-Lag 2 on Linux

One 10 s pair per cap on `ccb3859b`, Ryzen 5 3600, RX 7600, RADV 26.3.2,
DXVK-native 3.0.2. The [latency bench](benchmarking.md#on-linux) ran `sp_a1_intro3` borderless at
1280×720 under headless gamescope, vsync off, Low latency on. The last column ends at the driver's
presentation timestamp under Xwayland.

| Cap | Anti-Lag 2 | Average FPS | 1% low FPS | Input to display p50 / p99 (ms) |
|---|---|---:|---:|---:|
| 999 | Off | 982.5 | 636.6 | 1.80 / 2.84 |
| 999 | On | 979.1 | 637.4 | 1.92 / 2.91 |
| None | Off | 1,559.2 | 708.9 | 1.71 / 2.52 |
| None | On | 1,539.3 | 685.6 | 1.78 / 2.58 |

With Anti-Lag 2 on, the driver reported 16,685 waits at the cap and 20,750 uncapped, none timed out.
Even at about 0.65 ms per frame, the average frame rate fell by only 1.3% in this pair. One pair
cannot establish a small cost or a latency benefit on a physical display.

### Projected-shadow cache (`shadow_cache`)

**Problem.** `C_EnvProjectedTexture` calls
`CClientShadowMgr::UpdateProjectedTexture` every client update, which
rebuilds BSP and client-leaf receiver projection for each projected light
(about 0.57 ms per frame in co-op), even when nothing changed. In a trace,
2,237 of 2,238 rebuilds had byte-identical input.

**Change.** The update (client VMT slot 24) is skipped when the complete
276-byte light record and the flashlight-model input are identical to the
last full rebuild. The engine's dirty-list cleanup (client `0x100f5690`)
still runs. Lights projected through the client leaf system stay cached
until the light changes or is destroyed, or a map, model-transfer,
shutdown, or A/B boundary invalidates all entries (p2boost also used focus
changes); the leaf system already
moves receivers between lit leaves as their bounds change. Lights bound to a
target entity are rebuilt after every completed entity update (in the
client, every frame), because their receivers come from that entity's live
child hierarchy. The leafless
flashlight mode bypasses the cache.

**Result.** Split-screen lobby: +6.4% and +6.6% average FPS in the two A/B
orders.

### Flashlight material-bucket flush (`flashlight_flush`)

**Problem.** `CShadowMgr::ClearAllFlashlightMaterialBuckets` (engine
`0x101222c0`) runs `CMaterialsBuckets::Flush` for every flashlight, twice
per world-list draw, for every view. `Flush` calls
`CUtlLinkedList<…, unsigned short, true>::RemoveAll` on the bucket's surface
list. For a multilist, Valve's `RemoveAll` scans every slot ever allocated
to rebuild the free list, so it costs the list's high-water mark, not its
current size. In the lobby this one function was 7.9% of the main thread.

**Change.** The function is replaced through a verified entry jump. For
each flashlight it increments the flush count as before, frees only the
elements on the chains of the sort IDs used since the last flush, resets
the list header, and calls the engine's own `RemoveAll` for the used-sort-ID
list.

**Why it is exact.** The decompiled `AddElement` (engine `0x10124450`)
always makes a new element the head of its sort ID's chain and records the
sort ID the first time it is used after a flush. Nothing else adds to the
list, so the used chains contain exactly the elements the full scan would
free. One exception: the buckets and every sort ID start with a flush count
of −1, so elements added before the very first flush are not recorded. That
first flush therefore uses the stock scan. The drawing code walks chains,
not slot indices, so a different free-list order cannot change output. A
unit test compares the result against a transcription of Valve's tier1 list
code over 200 randomized add/flush rounds.

**Result.** +10.6% ± 1.3 (lobby).

### Absent XInput controller probes (`xinput_throttle`)

**Problem.** Portal 2's `inputsystem.dll` `PollXDevices` (`0x10006ea0`)
calls `XInputGetState` for all four slots on every input poll, which is
every frame. With no controller attached each call fails, and under Steam
the call runs through the overlay's XInput hooks into SetupAPI/CfgMgr device
enumeration on the main thread. Valve's later inputsystem (CS:GO) re-probes
absent controllers only every 0.5–20 seconds.

**Change.** inputsystem's stored `XInputGetState` pointer is replaced. A slot
that last returned `ERROR_DEVICE_NOT_CONNECTED` returns that same result
without calling the driver until one second has passed. Connected
controllers are read on every poll exactly as before.

**Why it is exact.** `PollXDevices` acts on a not-connected result only for a
slot it still considers connected, and an absent slot reports nothing.
The only difference is that a newly plugged controller is noticed within one
second instead of one frame.

**Result.** +10.7% ± 1.5 (lobby, no controller). Together with the bucket
flush: +17.8% ± 0.8.

### Occlusion pass on maps without occluders (`occlusion_skip`)

**Problem.** `CClientLeafSystem::BuildRenderablesList` runs
`ExtractOccludedRenderables` (client `0x100e21c0`) for every view. For each
studio model and static prop it calls the engine's `IsOccluded`, which takes
a mutex, rebuilds the occluder edge list from `host_state.worldbrush`, and
returns false when that list is empty. The list comes only from the BSP
occlusion lump (`func_occluder` brushes), and that lump is empty in all 117
shipped single-player, co-op, and DLC maps. The pass never removes anything,
but the client loop alone cost 4.3% of the main thread in the lobby.

**Change.** The single call site in `BuildRenderablesList` goes through a
wrapper that returns the input count unchanged when
`worldbrush->numoccluders` is zero, and calls the original otherwise.
Workshop maps that do have occluders keep the stock pass.

**Why it is exact.** With no occluders every `IsOccluded` returns false, so
the stock function copies each entry onto itself and returns the same
count.

**Result.** +2.9% ± 0.8 (lobby, with the other fixes on).

### In-world VGUI screens in shadow-depth views (`vgui_shadow_skip`)

**Problem.** Every flashlight shadow-depth pass drew `C_VGuiScreen` entities
(in-world panels such as the lobby's wall displays). Each draw laid out and
painted the screen's panel tree, text included, through vguimatsurface into
a depth-only render target: 3.2% of the main thread in the lobby.

**Change.** `C_VGuiScreen::DrawModel` (renderable VMT slot 9) returns
"nothing drawn" while the current view is `VIEW_SHADOW_DEPTH_TEXTURE`. All
other views draw the screens normally.

**Visual effect.** The panels sit flush on walls, so they no longer occlude
projected light. The verifiers accepted that for the co-op hub, whose screens
are laid out that way, but not for every map, so the skip acts only in
`mp_coop_lobby_2` and `mp_coop_lobby_3` (#580); on any other map the hook
draws the screens as stock does. `p2sr_feature vgui_shadow_skip` says whether
it acts on the current map.

**Result.** Lobby: 400 → 430 FPS.

### Same-frame shadow-depth reuse (`shadow_depth_reuse`)

**Problem.** Each split-screen view, and a held `+remote_view`, runs
`ComputeShadowDepthTextures` and re-renders the depth map of every selected
flashlight, 19.5% of the main thread in the split-screen lobby. A depth map
is rendered from the light's point of view, so the second view usually
renders the same image again.

**Change.** `CViewRender::UpdateShadowDepthTexture` (VMT slot 29) records,
per depth texture, the frame number and the written fields of the light's
`CViewSetup`, and skips the render when both match. To make each light land
in the same texture in every view, `ProjectedShadowCache` hands the selected
lights over in handle order when all of them fit in the depth slots and none
needs the high-resolution range. Which lights receive shadows never changes.

Two things make a depth render more than a function of the light, and both
showed up as flicker in co-op:

- `C_Portal_Player::DrawModel` (Portal 2 `client.dll` `0x1027ae70`) skips
  the viewpoint player, `GetSplitScreenViewPlayer` of the active slot, in
  every view; `ShouldSkipRenderingViewpointPlayerForThisView`
  (`0x1027ad50`) has no view-id test, so depth views skip it too. A map
  rendered for player 1's view lacks player 1's body and has player 2's.
  Shared with player 2's view it showed player 2's own shadow and lost
  player 1's, and with the cross-frame cache whichever view refreshed the
  map decided which, so player shadows flickered. `ProjectedShadowCache`
  now reports each view's `CViewSetup` (the slot, and the player's eye as
  its origin) as its depth maps begin, each map remembers its view, and
  another view reuses it only when a box around neither player's eye
  (±48 units across, 80 below, 24 above) intersects the light's frustum.
- `CShadowDepthView::Draw` (`0x101f0e50`) calls
  `ClearColor3ub( 255, 255, 255 )` on the render context, and that state
  outlives the view. With the camera in solid space (out of bounds) the
  main view clears with the current clear color, so the void was white on
  frames that rendered a depth map and black on frames that reused every
  one. A skipped render now makes the same call. Measured above the lobby
  ceiling: the void alternated between brightness 44 and 214 before, and
  stays at 204 after, the same as with `shadow_depth_reuse 0`.

**Result.** Split-screen lobby: 430 → 470 FPS. Single-view online co-op does
not render a second view, so it gains only with `+remote_view` held.

### Partner view cap (`partner_view_fps`)

**Problem.** Holding `+remote_view` in co-op makes `CViewRender::Render`
render a complete second scene for the partner's picture every frame, and
local split-screen renders the second player's half the same way: about
0.80 ms per frame, 39% of the main thread in the lobby after every other
change.

**Change.** `RenderView` (VMT slot 6) renders the partner's slot on the
frames nearest to N times per second (default 120; "Which frames redraw"
below). After a real render a queued device call
copies the slot from the back buffer, and the skipped frames redraw that
copy. The partner's slot is the remote-view slot, or with two local players
the one `in_forceuser` does not send input to, so switching the controlled
player moves the cap to the other half. The controlled view always renders
every frame. With `ss_fullscreen_active` on, the default, local split-screen has
no partner picture to reuse: the other slot is one pixel past the corner. The
copy is the slot's finished picture: its unscaled rect
(`CViewSetup::m_nUnscaled*`), HUD included. `RenderView` paints the slot's
HUD itself, and the HUD's unscaled viewport is where `DisplayAdjustments`
expands a `mat_viewportscale` render, so by the time the copy runs the
scene is already full size; the copy finishes a still-pending expansion
first, for a slot that drew no HUD. An earlier version copied only the
scaled rect and redrew that, which left the rest of the slot to whatever
the back buffer still held: correct on DXVK, which keeps the previous
frame there, but undefined in D3D9.

**In the client** the copy needs the display adjustments' hooks (#497), as
in p2boost: their device `Reset` drops the copy, and their scaled-view finish
expands a pending `mat_viewportscale` picture before it. The fixes install on
the first frame and the display adjustments attach once the render hook
draws, usually a few frames later, so the row becomes available then
(`DisplayHandover`, `src/fixes/latency/display_handover.h`; #511). If they never
attach, the row stays unavailable and `p2sr_status` says why.

**Which frames redraw** (#2231). `RefreshPace` (`src/fixes/fps/refresh_pace.h`),
which the shadow refresh below uses too, counts from the start of a frame to
the start of a frame and redraws when waiting for another frame would miss N a
second by more. At 120 redraws every frame draws up to about 192 fps, every
second one at 240 and every third at 360. Before, a frame redrew only once a
full 1/N s had passed on a clock read in the middle of the frame. At 120 fps
every second frame has a game tick and gets to its drawing later, so the next
one always came too early: the partner's view, the shadows and the tick all
fell on the same frames, 60 times a second. Where some frames redraw neither,
the shadows come a frame before the partner's view, so no frame does both
(#2230).

How even the frames reach the display queue in the split-screen lobby (both
views, `ss_fullscreen_active 0`, RTX 4070 SUPER, 8 s a round, the client's own
frame log):

| Frame rate | | Deviation of the interval | 1% low of the presents |
|---|---|---:|---:|
| 120 cap | before | 2.30, 2.21 ms | 91, 92 fps |
| | after | 0.42, 0.94 ms | 107, 104 fps |
| 240 cap | before | 1.34, 1.37, 1.32 ms | 159, 157, 159 fps |
| | after | 1.22, 1.25, 0.48, 1.16, 1.18 ms | 163, 161, 196, 176, 174 fps |
| Uncapped | before | 0.37, 0.38, 0.41 ms | 419, 423, 400 fps |
| | after | 0.36, 0.36, 0.37 ms | 447, 457, 458 fps |

The uncapped average stays the same (1069 fps before and 1075 after). Between
about 120 and 190 fps every frame now draws both views, which costs some
average there. It is never less than with the row at 0.

**Visual effect.** The partner's picture updates at about N FPS instead of your
frame rate, and is never older than 1/N s. Set *Partner view rate* (Settings → Performance) to 0 to render it
every frame. Run mode allows 0 or 30 and up (#1011): 1 to 29 count as 0 there.

**Result.** Online co-op with remote view held: 270 → 400 FPS at 60.
Split-screen lobby: 495 → 605 (240), 682 (144), 704 FPS (120); not
rendering the second view at all measured 805.

### Cross-frame shadow-depth reuse (`shadow_depth_fps`)

**Problem.** After same-frame reuse the first view still re-renders every
selected flashlight's depth map each frame, although most lights and most
of what they shadow are static from one frame to the next.

**Change.** `shadow_depth_fps N` extends the same-frame cache: a depth map
whose light `CViewSetup` key is unchanged is also reused across frames and
redrawn about N times a second, on the frames that `RefreshPace` picks (above). A light whose position, angles, FOV, or projection
changes still re-renders immediately, because its key changes; only the
shadows of moving casters under a stationary light can lag, by under 1/N s.
`map_loaded` and device `Reset` drop the cache, since those can leave a depth
texture's contents undefined; the `Reset` listener is the display
adjustments' (#497), handed over once they attach (#511), as in p2boost.
`p2sr_feature shadow_depth_fps` prints how many maps were rendered and reused.

The earlier cross-frame experiment (see the rejected list) never matched
across frames because the key copied four bytes at `CViewSetup+0x34`, where
only the first is a written bool; the other three are leftover stack that
happens to agree between two views of one frame and differs between frames.
The key now compares one byte.

**Result.** Split-screen lobby, 3 × 10 s: 0 = 448, 60 = 494, 120 = 498 FPS
(2 × 10 s: 450 → 485). On by default at 120; it is a small visual trade-off
(moving casters only), and `p2sr_feature shadow_depth_fps 0` restores
per-frame rendering.

**Run mode (#580).** A very low rate keeps a moving caster's shadow up to
1/N s old (a whole second at 1), which a lineup could notice. The verifiers
accept 0 or 30 to 1000, so in Run mode a value from 1 to 29 counts as 0: the
row is off, the depth maps render every frame, and the badge and the demo's
stamp say off (`run_minimum( )` in its constructor). Practice mode
allows every value.

### Two frames in flight on the render thread (`frame_queue_depth`)

**Problem.** With `mat_queue_mode 2` the material system records each
frame into one of two `CMatQueuedRenderContext`s and hands it to a
thread-pool job at `CMaterialSystem::EndFrame`, which first waits for the
job still replaying the other context. Any frame whose replay takes longer
than the next game frame (the second split-screen view, a shadow refresh)
stalls the main thread: in the split-screen lobby 11% of the main thread
sat in that wait, 16% inside the slow frames.

**Change.** `EndFrame` is replaced by the same flip over a ring of three
contexts: the engine's two embedded ones and a third constructed with the
engine's own `CMatQueuedRenderContext` constructor and `Init`. Two jobs can
be in flight; each job waits on the completion event of the one before it
on the worker, so device calls stay serialized and the engine's
`m_pActiveAsyncJob` stays meaningful. What `EndFrame` calls and reads is declared
in the SDK, function by function (docs/re/fixes.md, "What EndFrame uses").

The render data the queued calls point into (bone matrices, decal and brush
model data, `LockRenderData`) lives in two static `CMemoryStack`s,
`CMatRenderContextBase::sm_RenderData[2]`, indexed by a static int that
`CMaterialSystem::BeginFrame` flips as `1 - index` before freeing the new
stack. With three frames in flight the frame being recorded would reuse
the stack of the frame still replaying, so a third stack is initialised in
the unused path buffer that follows the two (only written while the first
render context initialises). Each context records into its own stack;
the stack a frame frees is always that of the context whose job was just
waited for. A `BeginFrame` hook steers the engine's flip there. Before the
flip the indexed slot must hold the stack just recorded, and the slot the
flip lands on must hold the target; when either is the third stack, which
has no engine slot, its `CMemoryStack` is parked in that slot for the call
and swapped back after, so neither engine stack is ever reset while a job
may read it.

Context and stack numbers can differ. The engine flips its context index
only in queued `EndFrame`s but its stack index in every `BeginFrame`, so
after single-threaded frames context k may record into stack 1 - k. When
the ring adopts the engine's state it records each context's stack from the
index the current frame was recorded with.

Two bugs in the first version each freed a stack a job was still replaying,
and the frames recorded next overwrote its data. Portal Stories: Mel
crashed in `studiorender` within seconds of a load (`sp_a2_firestorm`: 2 of
2, and 3 of 10 after the first fix; none with `frame_queue_depth 1`).
First, the hook moved the index on only after the engine's flip had
already reset `sm_RenderData[1]`. Second, and the reason Mel was affected:
its maps force `mat_queue_mode 0` right after spawn and the `multicore` fix
restores 2, so the ring drains and re-adopts with context and stack
parities about half the time apart, and then waited for one context's job
while freeing the stack another job was still reading. Crash dumps showed
`sm_nRenderStack` 2 and the replaying job reading overwritten instance data
in stack 1. With both fixed: 0 crashes in 15 loads of `sp_a2_firestorm` and
`sp_a3_junkyard`.

Any other state (another thread mode, a pending mode switch,
VProf active, a focus loss) drains the ring: every job is waited for, a
frame recorded into the third context is replayed inline as mode 1 does,
and the engine's `EndFrame` runs unchanged.

`save` and `load` switch threading off between frames through
`CMaterialSystem::ForceSingleThreaded`, which replays and shuts down only
the engine's two contexts. When the third was the one recording (one save
in three), its half-recorded frame stayed in its call queue (`BeginQueue`
never clears it) and was replayed after the ring resumed, about a second
later, through functors whose objects were gone: a null or garbage vtable
on a worker thread (#201). A detour on `ForceSingleThreaded` now drains the
ring first, so that frame is replayed in order before the engine's two; a
config change that forces single-threaded from inside a ring frame ends
that frame the way the engine's `EndFrame` does, without the flip.

**Visual effect.** None; the display can lag the simulation by up to one
extra frame (about 1.3 ms at 750 FPS). It is off by default
(`frame_queue_depth 1`, the engine's two-context flip) until more tests have
been done, as the speedrun moderators asked (#1011); players can choose 2.

**Result.** Split-screen lobby, 2 × 8 s each, alternating: 1 = 679, 2 = 754
and 757 FPS. The map change and menu drains ran without a hitch.



Native-D3D9 tracing reproduced the first connected-portal hitch inside
NVIDIA's first-use D3D9 submission and the engine fence after it. Portal CPU
work, dynamic-buffer locks, portal geometry, visibility, and resource creation
were each too small to explain it, and removing or deferring the fence only
moved the stall to `Present`. The `-vulkan` path (shaderapivk + DXVK)
eliminates that hitch on the target system, so p2boost validated that
module chain and carried no native D3D9 renderer hooks; the client does the same
(AGENTS.md, "Vulkan only").

## Loads

Task #146: map changes, restarts and save loads as fast as the game allows, with the same
ticks counted. These rows are the client's own, not p2boost's; they sit in the performance
group, so `p2sr_performance` switches them too, and all are `allowed`: two match commands the
rules allow (`ui_loadingscreen_*`, `sar_loads_uncap`), and the third takes away a wait that only
Linux has. Where the time goes, and every signature, is in [re/loads.md](re/loads.md).

**Measuring.** `p2sr_loads` prints the last loads the client saw: the time from the command
(`p2sr_loads mark`, or the level shutting down when nothing marked it) to the level shutting
down, to the new map's entities being in, and to the first frame the player controls; the
client frames that ran; and the ticks the timers count: the old level's tick at the command, as
the load began (its first loading frame, or the shutdown) and at its shutdown, the new level's
tick at `level_start` and at the CM timer's start.
`scripts/bench.ps1 -Preset loads` runs a set of loads in rounds and makes the table
([benchmarking.md](benchmarking.md#presets)). `tests/game/fast_loads.ps1` runs each kind of load
with the rows off, on and off again in one game and fails unless the ticks match. It compares
the old level's ticks from the load's start: the ticks between the command and the start run
before any load code and depend on frame timing alone (#207).

### Loading screen waits (`load_screen_delays`)

**Problem.** On a map change and a restart the stock loading screen first fades in over the
paused game for about a second, and then the load itself waits for the screen's transition
and minimum time: the engine's progress repaint loops while the loading dialog says it is
still transitioning. A CM restart took about 5.8 s, of which about 5 s was the screen.

**Change.** The three client cvars behind those waits, `ui_loadingscreen_fadein_time`,
`ui_loadingscreen_transition_time` and `ui_loadingscreen_mintransition_time`, are 0 while the
row is on and back to the game's values when it is off. The game hides them as
development-only; the row lifts that flag while the fixes are installed. No signature, so it
works on every OS the fixes start on.

**Timing.** The old level is paused during the fade (its tick doesn't move), and the new level
starts at the same tick with the row on or off; see the table below.

### Uncapped loads (`load_uncap`)

**Problem.** The load call itself runs without frames, but the frames around it (before the old
level shuts down, and from the end of the call until the player is in the new level) each wait
for `fps_max` like any other frame.

**Change.** On a frame where a load runs (the bridge's `loading`, or the load hooks between the
plaque going up and down) or the client rushes the game (`Rush::hurries`) the row keeps the player's `fps_max` as text and sets 0, the uncapped
value the engine accepts without cheats; on the first frame without a load it sets the player's
exact value back, unless something else set `fps_max` meanwhile. Switching the row off,
`p2sr_performance 0` and the client's shutdown put it back at once. Demo loads are left alone.
`fps_max` isn't archived, so no config the game writes ever holds the 0 (re/loads.md). No
signature, so it works on every OS the fixes start on. SourceAutoRecord's `sar_loads_uncap` does
the same (reference only).

**Timing.** At a 60 FPS cap, the [Linux measurements](#linux-on-a-radeon-rx-7600) found
a shorter Challenge Mode restart with the same timing ticks.

**In the game.** `tests/game/load_uncap.ps1` prints `fps_max` before, during and after a
changelevel, a save load, a CM restart, a config write and a disconnect in the middle of a load,
and with the row off, and checks the player's exact value comes back each time.

**Unfocused game.** A game that isn't the active window sleeps on every frame (Portal 2 has no
cvar for it), during loads too: a hidden test copy ran about 30 to 40 frames per load against
about 500 in the bench's focused game, with the row on or off. So a player who alt-tabs during a
load doesn't gain from the row; skipping that sleep during loads would be a separate fix.

### Sleeping worker threads (`wake_workers`, Linux)

**Problem.** A load pauses the game's worker threads 7 or 8 times. On Linux a thread without a job sleeps for 100 ms at a
time and looks only in between whether it should pause, so each pause takes up to 100 ms: 0.6 to 0.75 s in one load. An
instant savestate pauses them four times, and most of its load was that wait. Windows' threads wake up at once.

**Change.** Around the game's own pause the row wakes the sleeping threads, so each finds the request and answers in 2 to
4 ms. Jobs run as before: one that comes during the pause waits for its end, as it always did. Three signatures check
that the pools are the ones we know ([re/loads.md](re/loads.md), "The threads that sleep through a pause").

**Timing.** `tests/game/fast_loads.ps1` passes on Linux: a level change, a save load and a CM restart count the same ticks
with the row on and off. The game also pauses these threads when it writes a save while a level is played, and that
changes no tick either ([verification.md](verification.md), "Sleeping worker threads").

**Nothing else runs more.** In a quiet level the worker threads use at most 10 ms of the processor in 8 s with the row off
and on, and the game's busier threads the same as without it (main thread 8 and 9%, render thread 20% both times).

### Results

Windows, `scripts/bench.ps1 -Preset loads` (own desktop, `fps_max 0`), warm loads, total time from
the command to the first controllable frame:

| Load | Rows off | `load_screen_delays` on |
|---|---:|---:|
| CM `restart_level` | ~5.8-6.0 s | ~0.6-0.7 s |
| `changelevel` (elevator) | ~6.0-6.2 s | ~0.8-1.0 s |
| save load | ~0.8-1.1 s | ~0.7-1.0 s |
| coop `changelevel` | ~1.3 s | ~1.2 s |

These come from a few rounds each, not the usual five: the runs kept ending in a Steam crash
unrelated to the client (#193). With `load_screen_delays` on the screen is up for well under a
second. A row that capped the loading screen's repaints (`load_progress_fps`, #146) made no
difference above the noise in those runs and was removed (#1240).

Linux (hidden game in WSL, drawn by the processor, `fps_max 60`), the row off and on in turns, every other row at its
default, medians of 6 loads:

| Load | `wake_workers` off | on |
|---|---:|---:|
| `changelevel` sp_a1_intro3 → sp_a1_intro4 | 2.38 s | 1.68 s |
| `changelevel` sp_a1_intro4 → sp_a1_intro3 | 2.63 s | 2.03 s |
| save load, sp_a1_intro3 | 1.83 s | 1.37 s |

An instant savestate loads in 89 ms instead of 346 ([re/savestates.md](re/savestates.md#linux)).

Windows, the client with its default rows against the game without it (2026-12-29, RTX 4070 SUPER, hidden, `fps_max 0`), timed
from outside the process: the command to the first ticks of the level, or the process's start to the engine's first
frame. One to six loads each, three starts.

| | The game without the client | With it |
|---|---:|---:|
| `map` from the menu | 5.9 s | 0.9 s |
| `changelevel` | 5.7-6.9 s | 0.3-0.6 s |
| `restart_level` | 5.7-5.8 s | 0.5-0.6 s |
| save load | 0.9-1.1 s | 0.6 s |
| the start, `-novid` | 1.25 s | 1.6 s |

The start is the one place where the client takes longer. It was 2.6 s until the signature search looked at 16 places at once
([#2259](https://github.com/aIIison/client/issues/2259)). What is left is the core's own start, the UI's first picture and
the rest of the search, each 0.05 to 0.1 s.

**Timing.** `tests/game/fast_loads.ps1` passes: with the row on and off, a changelevel and a CM
restart count the same ticks (old level after the command, the new level's start, the CM timer's
start), and a save load restores the same tick. A save load's first controllable tick varies by a
few ticks in the stock game itself (after the restore, ticks run behind the loading screen for as
long as it takes in real time), with or without the rows.

## Investigated and rejected


Recorded so they are not retried without new evidence. Details are in
p2boost's `research/report.md`.

- **2D UI as the bottleneck.** An early profile put half the main thread in
  vguimatsurface. It came from a session left in the main menu. In a clean
  lobby, turning off all VGUI (`r_drawvgui 0`) gains only about 1%.
- **VProf.** The retail build has scopes but records nothing.
- **Threaded bone setup** (`cl_threaded_bone_setup`) was slower: 517 vs
  500 FPS.
- **`D3DCREATE_MULTITHREADED`, timer-based limiter waits, extra render
  workers, PVS-decompression caching, portal mesh caching, and
  managed-texture preloading** were each measured as neutral or as only
  moving a stall.
- **Engine threading options that ship disabled on PC**, measured in the
  lobby (4 interleaved rounds): `host_threaded_sound 1` +0.8% ± 0.2,
  `r_threaded_shadow_clip 1` −0.1%, `r_queued_decals 1` +0.1%,
  `r_queued_post_processing 1` ±0. Too small to justify changing engine
  threading behavior.
- **Reusing shadow-depth maps across frames** was first recorded here as
  gaining nothing because the lobby's lights appeared to change their setup
  every frame. That was the key bug described under `shadow_depth_fps`
  (three uninitialized bytes after the bool at `CViewSetup+0x34`); with a
  one-byte compare the lights are stable and the cap gains about 8%. It is
  on by default at 120; moving casters' shadows lag by up to 1/N s.
- **Exact shadow-depth culling** (p2boost's `shadow_cull`, removed in
  #580). After the stock selection of shadow-depth lights, a separating-axis
  test between each light's frustum and the view frustum dropped lights whose
  volume missed the view. Only each player's main view builds a depth list;
  portal, monitor and reflection views reuse those maps, so a light seen only
  through a portal could lose its shadow. p2boost measured +0.6% in the lobby,
  within noise; the client's hidden test culled no light at all in the
  split-screen hub or in `sp_a1_intro3` (docs/verification.md). The
  verifiers would have allowed it only in practice, and the client keeps no
  practice-only performance fix, so it was removed.
- **Cached in-world screens** (p2boost's `vgui_screen_fps`, removed in #580).
  Each in-world VGUI screen (`C_VGuiScreen`: the lobby boards, chamber signs)
  was painted into a private render-target atlas at most N times a second and
  drawn from it in between: +8% in the split-screen lobby at 60 (740–770 to
  800–825 FPS). It changes what is drawn: screen content updates at N FPS,
  and art the panel draws additively or translucently loses its blend, so the
  lobby boards' orange and blue figures came out yellow and cyan. It also
  needs an atlas material that p2boost writes into the game folder, which the
  client never does, so it was never available in the client. The verifiers
  asked for it to be practice only; the client keeps no practice-only
  performance fix, so it was removed with its surface signatures.
- **DXVK options at start** (#1167, measured with `scripts/latency_bench.ps1`, Windows, RTX 4070
  SUPER, a 360 Hz screen, DXVK 3.0.2, hidden game, 6 s per variant, set through `DXVK_CONFIG`).
  None of these is set by the client:
  - `d3d9.maxFrameLatency = 1`: with vsync off, nothing measurable (fullscreen 920 → 907 fps,
    input to present p50 1.95 → 1.96 ms; at the screen's 2560x1440, 585 → 613 fps, 3.16 →
    3.09 ms). With vsync on (fullscreen FIFO at 360 Hz) input to present stayed 5.45 ms and the
    lows fell (1% low 309 → 201, frame time SD 0.12 → 0.62 ms). Our trace ends when DXVK's
    Present returns, so the time a frame then waits in the queue isn't seen; the queue this
    removes is DXVK's default 2 frames at `mat_vsync 1` (`BackBufferCount + 1`). Taken again
    end to end in #1176 (input to display): uncapped it halves the frame rate and doubles input
    to display, at 240 it changes nothing, with vsync it is mixed; not set
    ("Input to display, and three calls taken again" above).
  - `dxvk.latencySleep = True` (with the above): worse everywhere at 2560x1440 (613 → 474 fps,
    input to present 3.09 → 4.09 ms). #1158 expected this: the sleep happens on the render
    worker, a frame after the input was read. Alone, in #1176, it held the game at about 60 fps
    in every case.
  - `dxvk.tearFree = True` (mailbox) in fullscreen: 920 → 842 fps, input to present 1.95 → 2.20
    ms. The default already gives `IMMEDIATE` with vsync off and `FIFO` with it on.
  - A shader cache in the user data folder: DXVK 3.0.2 already keeps one across starts in
    `%LOCALAPPDATA%\dxvk` (its log: `Found cache file`, 2688 shaders); moving it would only cost
    every player one cold start.
  - `-refresh`: the game already asks DXVK for the mode's own top rate ([re/latency.md](re/latency.md#display-modes-and-the-present-path-1167)).
- **DXVK 3.2.1 instead of the bundled 3.0.2** (#1182). The official release's 32-bit `d3d9.dll`
  (archive SHA-256 `18798917…e522405c`, GitHub's asset digest; DLL `a55b3977…15bcfa99`) loaded as
  the bundled DXVK. `scripts/latency_bench.ps1 -SameDesktop -LatencyMode reflex -Commands
  'p2sr_latency_mode client' -DriverTimings` (the layer loaded, Client pacing), one 10 s run per
  case and version, alternating, Windows, RTX 4070 SUPER, 2560x1440 360 Hz. GPU end is NVIDIA's
  frame start to GPU end:

  | Case | 3.0.2 fps / 1% low / GPU end p50 / p99 ms | 3.2.1 fps / 1% low / GPU end p50 / p99 ms |
  |---|---|---|
  | borderless, `fps_max 999` | 575.8 / 444.6 / 1.485 / 2.641 | 466.3 / 203.0 / 2.472 / 3.413 |
  | fullscreen, `fps_max 999` | 501.7 / 148.8 / 2.832 / 7.949 | 523.6 / 256.5 / 1.540 / 4.161 |
  | borderless, `fps_max 240` | 239.7 / 208.1 / 2.289 / 3.271 | 239.7 / 208.6 / 2.390 / 4.064 |
  | fullscreen, `fps_max 240` | 239.6 / 204.8 / 2.296 / 3.394 | 239.7 / 207.8 / 2.520 / 4.004 |
  | fullscreen, `mat_vsync 1` | 359.9 / 321.5 / 0.999 / 3.720 | 353.0 / 165.4 / 1.302 / 6.987 |

  3.2.1 won only uncapped fullscreen, where 3.0.2's run had a bad stretch (an earlier run without
  the layer measured 428 for the 1% low); it lost borderless uncapped, was later at the 240 cap by
  0.1 to 0.2 ms (p99 0.6 to 0.8 ms) and halved the vsync lows (frame time SD 0.07 → 0.50 ms). 3.2's
  `VK_EXT_present_timing` pacing applies only with vsync or DXVK's own limiter, and the vsync case
  is where it got worse. Not a win in every case, so 3.0.2 stays. The client works on 3.2.1:
  Reflex through the layer (borderless 240: 239.8 fps, 1% low 214.7, GPU end p50 2.264 ms, every
  driver wait in time), the present path line, the render hooks, HUD and world overlay
  (`tests/game/world_overlay.cfg`'s captures) and `tests/game/timescale.ps1`.
  `tests/game/loading_present.ps1` finds one load of four on 3.2.1 and on 3.0.2 alike, so that is
  not DXVK's. 3.2.1 has no DXVK-native build for Linux, and the bench reads its version as unknown
  (its log drops the `v`).
- **Main-thread kernel time** in ETW profiles (~6–8%) is largely ETW's own
  user-stack walking (`RtlpWalkFrameChain`, `RtlpLookupFunctionEntryForStackWalks`)
  plus GPU-driver work, not something the game does.

## Known remaining costs


Measured in the split-screen lobby with every change above on (about
600 FPS), using diagnostic switches that change visuals and are not fixes:

| Disabled for measurement | FPS gain |
|---|---:|
| Projected-texture shadow depth maps (`r_flashlightdepthtexture 0`) | +13.6% ± 2.4 |
| The whole client shadow manager (`r_shadows 0`, includes the above) | +15.8% ± 2.6 |
| All 2D VGUI (`r_drawvgui 0`) | +0.8% ± 1.0 |

The render-thread wait that `frame_queue_depth` removes was measured by
sampling the main thread's stacks: 11% of its time in `EndFrame` waiting for
the previous frame's job (16% in frames above the median).

Before same-frame depth reuse, the depth maps cost +26.9%. A profile diff of
the remaining depth cost (about 230 µs of main-thread time per frame) shows:

- About 74 µs: the engine rebuilding a CPU-side dynamic mesh of every opaque
  world surface for each depth pass (`Shader_WorldShadowDepthFill` and
  `Shader_WorldZFillSurfChain_Single`, engine `0x100e4240`, `0x100e4120`,
  `0x100e70b0`, `0x100e7d90`). Valve's later engine draws that fill from
  static, position-only vertex buffers instead (`r_csm_static_vb`,
  `Shader_DrawDepthFillChainsStatic`); porting it could save the vertex-copy
  part (about 40 µs, ~2.5%).
- About 25 µs: frustum culling of each depth view's renderable list.

Other remaining main-thread costs are necessary per-view work:
`ComputeTranslucency` (about 78 µs per frame across the normal views), the
renderable frustum cull, BSP world-list building, and in-world VGUI screens.
The VGUI screens spend part of their time in `CFontTextureCache`'s per-glyph
RB-tree lookups (vguimatsurface `0x100150e0`), where a faster cache might
save 1–2%.


## Source layout

- `src/fixes/fixes.{h,cpp}`: `Fixes`, what the fixes share. `performance_switch.*`: `p2sr_performance`. `p2sr_trace`
  is the engine bridge's command; `FrameTrace` (`src/core/frame_trace.cpp`) writes the file. `latency/display_handover.h`:
  when the display adjustments' hooks reach the fixes (#511).
- `src/fixes/loading/loads.*`, `load_trace.*`: `p2sr_loads` and its trace; `load_screen_delays.*`: the load
  row (#146); `load_uncap.*`: `load_uncap` (#355); `wake_workers.*`: `wake_workers` (#1859).
- `src/fixes/<kind>/<fix>.{h,cpp}`: one class per row (`partner_view` serves
  `partner_view_fps`, `queued_frames` `frame_queue_depth`,
  `projected_shadow_cache` `shadow_cache`,
  `shadow_depth_reuse` `shadow_depth_reuse` and `shadow_depth_fps`).
- `src/core/frame_metrics.*`, `src/util/qpc.h`: the frame trace and the clock.
- `src/source_sdk/`: the game's classes, with every signature, offset and slot
  that isn't beside its patch.
- `src/fixes/fps/projected_frustum.*`: math that p2boost kept elsewhere and only the
  fixes use. The D3D9
  helpers (`d3d9_util.h`) and `display_hooks.h` are in `src/platform/`, which
  shares them with the display adjustments (#497).
- `src/core/client.cpp` and `client_status.cpp`: the rows and `p2sr_feature` (`Client::feature_command`).
- `src/boot/bundled_dxvk.*`, `install_renderer_libraries` (`src/platform/renderer_libraries.cpp`) and
  `scripts/lib/dxvk.ps1`: the client's DXVK.
- `tests/test_fixes.cpp`, `tests/test_fps_fixes.cpp` and `tests/test_frame_limiter.cpp`: p2boost's tests for the
  exact algorithms and the signature shapes.

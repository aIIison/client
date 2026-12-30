# Benchmarking

`scripts/bench.ps1` measures frame rate and frame times in the real game. It is p2boost's
`bench.ps1` ported to both OSes. It uses the same variant and round model and writes the same
output, and it launches through our boot binary. Every PR labelled `performance` includes its
numbers from before and after the change (plan section 3.1, style guide "Performance").

The script runs in Windows PowerShell 5.1 and in PowerShell 7 (`pwsh`, the only option on Linux).

## It measures the game at its full speed
The game starts through `scripts/lib/game_process.ps1`, the same helper `scripts/game_test.ps1`
uses (see [testing.md](testing.md)):
- **Windows:** `scripts/lib/game_launcher.cs` starts it muted, at the priority a player's game has
  (`-FullSpeed`), on a desktop of its own that is never switched to (the default for every test game).
  Being hidden costs nothing: in split screen the same build drew 572 fps there and 553 in front of
  everything (#2218, RTX 4070 SUPER). The lower priority that test games have does: 365 fps. Nothing
  on that desktop can appear, take focus or capture the cursor. There the game is the active
  window, which matters: an unfocused Source game throttles itself to about 18 fps, and Portal 2
  has no cvar to stop that. `game_test.ps1` instead runs the game on your desktop with its focus
  calls blocked, which is fine for a check but useless for frame times. The launcher uses a
  throwaway profile in `%TEMP%\p2sr-test\bench`,
  so your own `autoexec.cfg`, plugins and saves don't load and nothing is written to the install.
  The launcher's window is 1280x720. The script also checks the foreground window during the
  run, and the summary has a warning if the game ever owned it.
- **Linux:** the game runs in a 640x360 window inside `gamescope --backend headless` (or
  `xvfb-run`), so nothing reaches your display, with a throwaway profile under `/tmp/p2sr-test`
  like the Windows one (#868). Install gamescope to measure a graphics card: Xvfb has none, so
  every frame would be copied to it through the memory.
- The game is driven over its net console (`-netconport`, with a random password per run) and
  measured from outside. There are no screenshots and no input.
- If Portal 2 is already running (yours or another agent's), the script waits for it to close
  (`-WaitForGameSeconds`, 30 minutes by default) instead of sharing the machine with it.
- Only the processes the script started are ended. They are terminated, not quit, because
  quitting makes the engine write its config and other files on the way out.
- Results go to `artifacts/bench/<timestamp>/` (gitignored). Client runs get a fresh user data
  folder inside that folder (`-p2sr_data`), so a benchmark never touches your run history and
  loads none of your mods.

Close heavy programs, and build nothing meanwhile: they share the processor and the graphics card with
the game. Every variant runs under the same conditions, but noise widens the intervals.

A run of `scripts/game_test.ps1` that measures frames (`p2sr_trace`) needs `-FullSpeed` too.
## What it measures
A **variant** is `name=command;command` or `name@target=command;command`. The target says which
game runs:

| Target | Starts |
|---|---|
| `client` (default) | the game through `p2sr` from `-ClientDirectory` (default `build/<preset>/Release`) |
| `baseline` | the same, from `-BaselineClientDirectory`, e.g. a build of `main` |
| `stock` | `portal2.exe` / `portal2.sh` directly, with the same arguments. Nothing is installed or changed, so this is the stock game |

The commands run before every capture of that variant, so a variant must describe its whole
state. For example, use `on=p2sr_x 1` and `off=p2sr_x 0`, not only the one that changes. The first
variant is the baseline the others are compared with.

A **round** captures every variant once (`-Seconds`, 10 by default, after `-SettleSeconds`). The
order alternates every round (A B, B A, A B, ...), so slow drift like heat or background load
can't favour one variant. When every variant has the same target, they share one game and the
commands switch between them, as in p2boost. When the targets differ, every capture gets a fresh
game of its own, in the same ABBA order, with `-WarmupSeconds` after the map loads.

Every session loads `-Map` (`mp_coop_lobby_3` through `ss_map` by default, `-SinglePlayer` uses
`map`) and sets `fps_max` (`-FpsMax`, 0 = uncapped) and `mat_vsync 0`. The client target must answer `p2sr_status`. The
stock target must not answer it, which proves it really is stock.

### Presets
- `-Preset overhead`: `stock@stock` against `client@client` with the HUD off, the only thing of
  ours that shows in a map by itself. This is the client's whole cost per frame, the budget plan
  section 3.1 polices.
- `-Preset change`: `before@baseline` against `after@client`, two client builds, for PRs that
  change per-frame code.
- `-Preset loads`: times loads instead of frames (#146). Each round runs every
  `-LoadScenario` once per variant: `cm` (a challenge mode `restart_level` in `sp_a1_intro3`),
  `elevator` (the `changelevel` an elevator runs, `sp_a1_intro3` to `sp_a1_intro4`), `save`
  (`load` of a save made just before) and `coop` (a split-screen `changelevel` from
  `mp_coop_doors`). The setup for each runs untimed; the timed command goes in one console line
  after `p2sr_loads mark`, and the time is the client's own (`p2sr_loads`): from that line to the
  first frame the player controls. Every load is done once untimed first, so no round reads the
  maps cold. The default variants are `p2sr_performance 0` against `1`; pass `-Variant` to
  compare single rows. Loads are timed by the client, so the stock target isn't accepted;
  compare with the rows off or with a `baseline` build. `loads.csv` has every load,
  `summary.md` the mean per load and variant with a paired interval, and the ticks the timers
  count: the old level's ticks after the command, the new level's `level_start` tick and the CM
  timer's start after it. Those must match across variants.

### Server plugins
The throwaway profile runs none of your configs, so their `plugin_load` lines (SAR, p2boost)
don't run. A plugin that still loads would run in both targets and hide what is being
measured, so each session unloads every server plugin over the net console before measuring.
This happens at runtime only, the configs aren't changed. The summary lists what was loaded.
`-KeepPlugins` leaves them loaded.

The unload waits `-PluginSettleSeconds` (20 by default) after the menu comes up. SourceAutoRecord
checks its board API key on a thread of its own when it loads (`Set API key! Testing...`), and
nothing stops that thread when SAR unloads. Unloading SAR while the check still runs crashes the
game on SAR's thread (`sar+0x268c00`), with none of the client's code on the stack (#79). Wait
until the console has printed the check's result, or give it those seconds, before
`plugin_unload`.

## Frame times
`-Capture` picks the source:

| Capture | OS | Sees | Columns |
|---|---|---|---|
| `counter` | Windows | any target, from outside the game | frame times only; CPU/GPU busy are `NaN` |
| `presentmon` | Windows | any target, from outside the game | all, including CPU and GPU busy |
| `mesa` | Linux | any target, from outside the game | frame times only; CPU/GPU busy are `NaN` |
| `client` | both | client targets only: the client's frame log (`p2sr_trace`, `logs/frame_metrics.csv` in its user data) | frame times only; CPU/GPU busy are `NaN` |
| `auto` (default) | | `counter` on Windows, `mesa` on Linux | |

The stock game has no client log, so a stock variant needs an outside capture: the frame counter on
Windows, Mesa's overlay layer on Linux. The client log works for client-only comparisons
(`-Preset change`, feature switches). `p2sr_trace` is the engine bridge's command, so it works on Windows and Linux, with
the performance fixes on, off (`p2sr_performance 0`) or unavailable. When a client build has no
`p2sr_trace` (older builds, or the bridge never reached the console), `-Capture client` stops
with a message instead of measuring nothing.

### The frame counter (Windows)
`scripts/lib/frame_times.py` reads the engine's own frame count (the client's `gpGlobals->framecount`) out of
the game's memory, over and over, and writes down when it went up. It puts nothing into the game and needs
only Python. It keeps one processor thread busy, so it needs one that the game doesn't use.

### Getting PresentMon (Windows)
PresentMon is Intel's open-source frame-time tool (MIT). Download the console build,
`PresentMon-<version>-x64.exe`, from its official GitHub releases page,
<https://github.com/GameTechDev/PresentMon/releases>. The script was tested with 2.5.1. Use one of:
- put it on `PATH` as `PresentMon.exe`,
- save it as `.tools/PresentMon.exe` in this repository (gitignored),
- set `$env:PRESENTMON`, or pass `-PresentMon <path>`.

PresentMon reads ETW events. That needs an elevated shell, or your account in the
"Performance Log Users" group (sign out and back in after adding it). With `-vulkan`, DXVK's
presents show up as `DXGI` / `Composed: Flip`, and PresentMon times them for the hidden window
too. With NVIDIA's driver 621.24 it saw no frame of a game on a desktop of its own; `counter` does.

### Mesa's overlay layer (Linux)
`VK_LAYER_MESA_overlay` comes with Mesa's Vulkan drivers and works with any driver, NVIDIA's too.
The game is 32-bit, so its 32-bit build has to be there: `mesa-vulkan-drivers:i386` on Ubuntu and
Debian, `lib32-vulkan-mesa-layers` on Arch. The bench switches it on for its own games only, with
nothing on screen: it writes one line for each present. MangoHud does the same job, but Ubuntu 26.04
has no 32-bit build of it. The [Radeon measurements](performance.md#linux-on-a-radeon-rx-7600)
used the Mesa layer for both the stock game and the client.

## Latency and frame pacing
`scripts/latency_bench.ps1` (#1161) is the measuring tool for the `perf-latency` work (#1158). A
short hidden game run (through `scripts/game_test.ps1`) loads a fixed scene (`-Map`, default
`sp_a1_intro3`) at `-FpsMax` (default 999) and `-Vsync` (`mat_vsync`, default 0; a window follows it through the client's Vulkan layer, #1175), then for each display mode (`-Mode`, default
windowed, borderless and fullscreen) switches to it with `mat_setvideomode`, traces `-Seconds`
(default 10) with `p2sr_trace` and keeps the trace's summary.

On Windows the windowed modes run in one game on a desktop of its own. A fullscreen
Reset fails there and the game quits, so
fullscreen runs in a second game on your desktop, never shown, with its focus calls blocked, as
`tests/game/display_fullscreen.cfg` does. `-SameDesktop` runs every mode in that one game on your
desktop instead; use it to compare fullscreen with the windowed modes. A desktop of its own is
never shown, so nothing composes its frames, and there a screen-sized window costs nothing to
present, which it does on yours. Borderless and fullscreen take the
screen's size. The window is 1024x576 (#1167). The test copy can't
change the screen's mode, so a smaller fullscreen would present into a screen-sized swapchain,
scaled every frame, and measure that scaling ([re/latency.md](re/latency.md#why-fullscreen-measured-slower-in-1163s-bench)).
After each mode the bench runs `p2sr_status`, and the summary lists its `present:` line: the mode,
size, refresh rate and vsync the game asked DXVK for, and how many frames DXVK may queue, then its
`low latency:` line: the path Low latency took (Reflex, Anti-Lag 2 or the client's pacing, and
why). `-LatencyMode client|reflex|boost|anti_lag` sets the Video page's NVIDIA Reflex and AMD Anti-Lag 2
rows for the run (#1177, #1180; client is both Off, boost is Reflex's On + Boost). With
`-DriverTimings`, on an NVIDIA GPU with the layer loaded, each mode's trace also collects the
driver's own times of every frame (`p2sr_latency_timings`, `vkGetLatencyTimingsNV`, with Reflex's
markers set while it collects), and the summary lists each stage's median from the frame's start: the end-to-end measure to compare the
paths on, since input to present stops at the present call. `-Commands` runs console commands
before the warmup. `-DxvkConfig '<options>'` sets `DXVK_CONFIG` for the run's game (e.g.
`'d3d9.maxFrameLatency = 1'`), and `-NoLayer` starts it without the client's Vulkan layer
(`P2SR_NO_VULKAN_LAYER=1`), to measure what the layer costs.

**Input to display** (#1176) is the end-to-end measure on any GPU: from the frame's input read to
the driver saying it showed the frame's present (`vkWaitForPresentKHR`, timed by a thread of the
client's Vulkan layer while the trace runs; [re/latency.md](re/latency.md#display-time-per-frame-p2sr_trace)).
It needs the layer and a driver with `VK_KHR_present_wait`, which DXVK turns on where it exists;
the summary says why there is none otherwise. In a composed window "shown" is when the compositor
took the frame, not when light left the screen.

A game run as administrator (an elevated shell, or an elevated Steam) gets the client's layer
straight under the bundled DXVK, since the Vulkan loader ignores the layer's variables there
(#1201); a normal one through the loader, as a player's usually is. To run the second way from an
elevated shell, set `P2SR_TEST_UNELEVATED=1` and the launcher starts the game with a normal
user's token.

```powershell
pwsh scripts/latency_bench.ps1
pwsh scripts/latency_bench.ps1 -FpsMax 0 -Mode borderless -Seconds 20
pwsh scripts/latency_bench.ps1 -SameDesktop -Mode borderless -LatencyMode reflex -DriverTimings
pwsh scripts/latency_bench.ps1 -SameDesktop -Mode borderless -LatencyMode reflex -DriverTimings -Commands 'p2sr_latency_mode client'
pwsh scripts/latency_bench.ps1 -SameDesktop -Mode borderless,fullscreen -Vsync 1 -DxvkConfig 'd3d9.maxFrameLatency = 1'
```

`summary.md` in `artifacts/latency/<time>` has one row per mode: average fps, 1% and 0.1% lows
(the average rate of the slowest 1% and 0.1% of frames), the frame times' standard deviation,
input to present and input to display (p50, p90, p99, max), mouse messages per frame, and the present path DXVK chose
(its present mode and swapchain image count, from its log). The folder also keeps each run's frame
log, generated test script and user data (`<run>/logs`: the client's logs, `console.log`, DXVK's
`portal2_d3d9.log`, `portal2_linux_d3d9.log` on Linux). The summary's first line names DXVK's
version and the device it rendered on.

### On Linux
Run `pwsh scripts/latency_bench.ps1` on Linux (#1164). Both runs (the windowed modes,
then fullscreen) use gamescope's headless backend, or `xvfb-run` without gamescope.
Nothing reaches your display, so `-SameDesktop` changes nothing there.
DXVK-native's log goes to the run's `logs/` as on Windows. Mouse messages aren't counted
(SDL takes the mouse, with no window message per report), so that column says "not counted".
Input to display needs `VK_KHR_present_wait` from the driver, which Mesa's software rasterizer
(llvmpipe) doesn't have.

For [results on a Radeon RX 7600](performance.md#linux-on-a-radeon-rx-7600), the 32-bit
Steam Runtime Vulkan probe and the game's `logs/portal2_linux_d3d9.log` both identified
the card. Check the game's device and driver before reporting results. The host's
`vulkaninfo --summary` can list a different Mesa version from the one the 32-bit game uses.

Check each mode's size in the summary's `p2sr_status` lines. On `f1bf1777` the bench
asked for 1024×576 windowed and 1280×720 borderless and fullscreen, but the launcher
gave gamescope a 640×360 display. Both windows stayed at 640×360 and fullscreen failed
to reset ([#2227](https://github.com/aIIison/client/issues/2227)). For the measurements
below a temporary wrapper changed only gamescope's `-W 640 -H 360` to `-W 1280 -H 720`.

**Radeon RX 7600, 60 Hz.** Ten seconds per mode on `sp_a1_intro3` at the 999 cap.
The game confirmed the requested sizes in all six traces. Both latency columns start
at the last input read. Present ends when DXVK returns. Display ends when the driver
reports presentation to the hidden display. Neither measures a physical monitor.

| Mode | Vsync | Average FPS | 1% low FPS | Worst frame (ms) | Present p50 / p99 (ms) | Display p50 / p99 (ms) |
|---|---|---:|---:|---:|---:|---:|
| Windowed | Off | 990.9 | 684.7 | 4.20 | 1.02 / 1.96 | 1.73 / 2.74 |
| Borderless | Off | 992.7 | 740.3 | 4.13 | 1.02 / 1.96 | 1.79 / 2.83 |
| Fullscreen | Off | 991.2 | 666.3 | 5.18 | 0.99 / 2.02 | 1.76 / 2.95 |
| Windowed | On | 60.0 | 48.8 | 20.66 | 2.10 / 22.78 | 54.56 / 76.23 |
| Borderless | On | 60.1 | 48.6 | 20.73 | 2.16 / 23.29 | 55.13 / 77.07 |
| Fullscreen | On | 60.0 | 59.1 | 16.92 | 2.37 / 3.40 | 35.66 / 36.70 |

All modes used four swapchain images. With vsync on, `p2sr_status` reported FIFO even
in the two windows where DXVK logged IMMEDIATE. The client's Vulkan layer overrides
that request. At the same resolution, borderless took about 19 ms longer than fullscreen
at the median with vsync on ([#2234](https://github.com/aIIison/client/issues/2234)).

**Earlier run in WSL2.** With no GPU available under `xvfb-run`, DXVK used llvmpipe.
All three modes passed and every traced frame paired its input read and render end
with its Present. The 7 to 9 FPS below reflect software rendering.

| Mode | Frames | Avg FPS | Input to present p50 / p99 ms | Present mode | Images |
|---|---:|---:|---|---|---:|
| windowed | 89 | 8.8 | 112.6 / 122.1 | IMMEDIATE | 3 |
| borderless | 69 | 6.9 | 144.2 / 156.0 | IMMEDIATE | 3 |
| fullscreen | 68 | 6.7 | 144.9 / 188.0 | IMMEDIATE | 3 |

The test copy can't change the screen's mode, so "fullscreen" there is the swapchain the game and
DXVK make for it, not a mode change on your monitor. The game has no focus and no input, so mouse
messages stay near 0 and the numbers are a hidden window's: compare runs with each other, not with
a game in front.

### The frame trace's columns
`p2sr_trace 0` writes `logs/frame_metrics.csv` and prints the trace's summary on one line
(`[p2sr] trace summary: ...`). Each row is one frame of the game thread. Besides the earlier
columns (`qpc` is the next frame's start, `frame_ms` the frame's length) it has:

| Column | What it is |
|---|---|
| `frame` | the frame's running number |
| `frame_start_qpc` | the frame's first frame stage |
| `input_qpc` | the frame's last input read before it renders (`IInputSystem::PollInputState` returning) |
| `render_end_qpc` | `FRAME_RENDER_END`: the frame is recorded and goes to the presenting thread |
| `present_qpc`, `presented_qpc` | its `IDirect3DDevice9::Present` called and returned (DXVK took the frame) |
| `input_to_present_ms` | `presented_qpc - input_qpc` in ms; -1 where either is missing |
| `mouse_messages` | mouse messages the game thread took from its queue during the frame; -1 where not counted (Linux) |
| `displayed_qpc` | the driver said the frame's present was shown (`vkWaitForPresentKHR` returned in the client's Vulkan layer); 0 where not known |
| `input_to_display_ms` | `displayed_qpc - input_qpc` in ms; -1 where either is missing |

The `*_qpc` columns are the steady clock's ticks (QueryPerformanceCounter on Windows), in
nanoseconds on both OSes. How each point is found, and how a present is paired with its frame,
is in [re/latency.md](re/latency.md). Nothing is timed while the trace is off.

### The menus and what is drawn in the world
Two scripts trace the client's own frames for a few seconds a thing (#2170); the stock game can't be timed this way.
`tests/game/menu_frames.cfg` covers still menus, scrolling, a pointer drag, page changes, the pause menu
and the HUD editor. It drags Field of view and reads `cl_fov` meanwhile; the check in the script says whether the
drag moved it. The first frame with the test's own cursor has a trace of its own: with an empty graphics cache
it can take 0.3 s, and players never see that cursor (#2215).
`tests/game/world_frames.cfg` does the ghost, the route line, the map's
triggers, the viewsnaps and a recorded partner, each on its own and nothing before them.

```powershell
pwsh scripts/game_test.ps1 -Script tests/game/menu_frames.cfg -KeepData -FullSpeed
```

`logs/console.log` in the folder it keeps has a "trace summary" after each name. For the longest
frame, take the maximum `frame_ms` in the last N rows of `logs/frame_metrics.csv` just after
each trace stops. N is that summary's frame count. Save a copy at each stop for long scripts
because the file holds only the latest 65,536 frames across all traces. The maxima in the
console summary measure input latency.

### Present path
Whether a mode presents by **independent flip** or is **composed** by DWM is up to Windows and the
driver, and only PresentMon sees it. Neither script runs or ships it. To check, with the game in
front as you play (a hidden game says nothing about your screen):
1. Get PresentMon's console build as in "Getting PresentMon" above.
2. Start the game in the mode to check, then from an elevated shell:
   `PresentMon.exe --process_name portal2.exe --output_file presentmon.csv --v2_metrics --timed 20 --terminate_after_timed`
3. Read the `PresentMode` column (`Hardware: Independent Flip`, `Hardware Composed: Independent
   Flip` or `Composed: Flip` / `Composed: Copy with GPU GDI`) and, for an estimate of input to
   photon from the OS's own timestamps, `MsAllInputToPhotonLatency` while you move the mouse.
On NVIDIA the driver's "Vulkan/OpenGL present method" decides it: "Prefer layered on DXGI
swapchain" gives independent flip, "Prefer native" a composed copy (#1158 section 6).

On Linux, `DXVK_HUD=fps,frametimes` gives a quick look at the frame times. DXVK's own log (`DXVK_LOG_PATH`, which `game_test.ps1` points at the run's
`logs/`) has the swapchain's present mode and image count on both OSes.

## Output
The results folder holds:
- `<variant>-r<round>.csv`: the raw capture of each round.
- `results.csv`: one row per variant and round: `Frames, AverageFps, MedianMs, P99Ms, Low1Fps,
  CpuBusyMs, GpuBusyMs`. 1% low is the average rate of the slowest 1% of frames.
- `summary.md`: the table for your PR. "Avg FPS" is the mean over rounds with a 95% Student t
  interval. "vs baseline" pairs every round with the baseline's capture from the same round and
  gives the mean change with its 95% interval, which cancels drift between rounds.
- `p2sr-status*.txt`: what `p2sr_status` said, before and after (or per capture when every capture
  gets its own game), so it shows what was active.
- `bench.log`: every step with a timestamp, to see where a failed run stopped.

A game that exits before its capture finishes, for example a crash while starting, is started
again, up to three times. The summary lists it.

## Numbers for a `performance` PR
1. Build `main` and your branch. A second worktree is easiest:
   `git worktree add .claude/worktrees/main origin/main`, then run `scripts/build.ps1` in each.
2. Close anything heavy, and don't play a game on the same machine while it runs. Plug in the
   laptop.
3. Run, from your branch:
   ```powershell
   pwsh scripts/bench.ps1 -Preset change -BaselineClientDirectory .claude/worktrees/main/build/vs2022-x86/Release
   pwsh scripts/bench.ps1 -Preset overhead
   ```
   If the change has a switch, measure it in one game instead: for example,
   `-Variant 'off=p2sr_x 0','on=p2sr_x 1'`.
4. Paste both `summary.md` tables into the PR, with your OS, CPU and GPU. Use at least 5 rounds
   (the default). A change whose paired interval includes 0 is "no measurable difference". Say so,
   don't round it into a win.
5. A slowdown needs a written reason, or the PR doesn't merge (plan section 3.1).

## Other switches
- `-KeepGameOpen`: leave the game running after the rounds and print the net console port and
  password. `-NetconPassword` sets a known password. `scripts/lib/invoke-netcon.ps1 -Command
  'p2sr_status' -Password <password>` then talks to that game. Stop it yourself afterwards.
- `-GameRoot`: the Portal 2 folder. It is found through Steam's library list by default, or
  through `$env:P2SR_GAME_ROOT`.
- `-LaunchOption`: extra game arguments (default `-vulkan`). The script always adds `-nosound`
  and the net console switches, and the launcher adds its own (windowed, `-novid`). p2boost's
  `-high` is left out: a player's game doesn't have it either.

## Differences from p2boost's bench.ps1
- It launches through `p2sr` instead of loading a plugin. p2boost's `-Plugin` (copying a DLL into
  the game folder) is gone, because the install is never modified. Two builds are compared with
  the `baseline` target instead.
- Targets, the per-capture relaunch for mixed targets, and the `overhead` and `change` presets
  are new.
- The game is never brought to the front (`set-game-foreground.ps1` is gone). It runs hidden on a
  desktop of its own, through the shared launcher, where it is the active window and doesn't
  throttle itself.
- Server plugins that your configs load are unloaded before measuring.
- `-ProfileSeconds` (an ETW CPU profile from p2boost's research scripts) isn't ported.
- The summary line names the OS, the capture source, whether each capture had its own game, and
  the core's SHA-256 instead of the plugin's.

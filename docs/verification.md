# Verification against the speedrun rules

The pass of issue #580 (2026-12-03): every row of the feature table (`src/core/feature_table.h`)
checked against the Portal 2 speedrun rules, with measurements where a row could change timing,
physics, input or what is drawn. Each verdict says what was measured and what came out. Rows with
nothing to measure (they change no game state) say why.

The client as a whole still needs the verifiers' approval: the rules allow SourceAutoRecord as the
only external modification and make exceptions case by case (R-ext below). This page is the
evidence for that request. It is not the approval. What verifiers have approved so far is p2boost's
performance fixes, under the conditions in [Verifier notes](#verifier-notes-on-p2boosts-fixes),
which this pass met; the maintainer counts every performance row as allowed since (2026-12-03).

## Rules used

speedrun.com's Portal 2 rules point to the shared rules site, [rules.portal2.sr](https://rules.portal2.sr/).
Its source is [p2sr/rules](https://github.com/p2sr/rules); this pass read commit `3cb8816`.

| Ref | Section (rules.portal2.sr) | What this pass relies on |
|---|---|---|
| R-ext | General rules: External modifications | SAR is the only allowed modification; others need a moderator's exception |
| R-cmd | General rules: Commands, and its command list (`commands.csv`) | allowed values per command, e.g. `fps_max` 30 to 999, `cl_fov` 45 to 140, `sar_hud_precision` 0 to 2, `sar_ent_slot_serial` banned. Checked by the Run badge since #978 and #992 (below) |
| R-hud | General rules: Commands, HUDs | a HUD is allowed when the game or SAR has an allowed equivalent |
| R-gfx | General rules: Commands, Graphics | graphics commands are allowed unless they hide parts of the world or change default behavior majorly |
| R-script | General rules: Scripting | automation only of non-functional commands during a run |
| R-pre | General rules: Pre-run setup | no setup of a glitch before the run (e.g. EHM) |
| R-asset | General rules: Asset modifications | no edited game binaries; modpacks only as curated by moderators |
| R-coop | General rules: Cooperative play | no packet loss or fake lag that benefits the players |
| R-misc | General rules: Miscellaneous | tickrate unchanged, FPS at most 1000, EHM banned, `sar_prevent_ehm` recommended. The tickrate and `fps_max` are checked by the Run badge since #992 (below) |
| R-time | Timing | demo time; Challenge Mode uses the game's own timer |
| R-proof | Proof standards | demos for every segment |

**R-cmd and R-misc on the Run badge (#978, #992).** The badge checks every setting the command
list limits that the client can read, and what the rules' prose adds. The table is
`src/features/run/rules.h`, written by hand from p2sr/rules at `3cb8816` (`commands.csv`,
`01_commands.md`, `08_miscellaneous.md`). Each row is one of four kinds:

- **A range:** `fps_max` 30 to 999 (so FPS stays at most 1000; `fps_max 0` is outside),
  `cl_fov` 45 to 140, `cl_forwardspeed`, `cl_backspeed` and `cl_sidespeed` 0 to 175,
  `cl_mouselook`, `cl_showpos`, `developer` and `mat_fullbright` 0 or 1.
- **A number:** the list's "Non-NaN related values" (`sensitivity`, `cl_yawspeed`,
  `cl_pitchspeed`) and the other settings that scale input into view and movement (`m_yaw`,
  `m_pitch`, `m_forward`, `m_side`, `zoom_sensitivity_ratio`, `cl_anglespeedkey`): any value but
  NaN or an infinity, the commands page's ban on movement settings that make the engine produce
  NaN or infinite movement.
- **Banned, left at the game's own value.** The list writes some banned rows with a value
  (`cl_interp_ratio,Banned,2.0`, `cl_interp,Banned,0.1`, `rate,Banned,10000`, all added in
  p2sr/rules `88ba8e5`). The client reads them as: the player may not change the setting, and
  the value shown is the game's own. The same goes for the banned rows without a value
  (`vm_debug`, `net_fakelag`, `net_fakejitter`, `net_fakeloss`, all 0) and for the network rates
  the rules imply, `cl_cmdrate` (the game's 30) and `cl_updaterate` (20), which the list doesn't
  name. A value counts as the game's own when it is the list's (the game's default), or, for
  `rate`, the value the game started it at.
- **The tickrate:** the miscellaneous rules ban changing it. The client reads the game's tick
  interval as each map comes in; anything but 60 ticks a second (`-tickrate`, or anything else
  that changes the interval) is outside.

**What sets `rate` to 30000.** The engine itself, as it starts: its client start-up reads Steam's
own `Rate` value (`HKEY_CURRENT_USER\Software\Valve\Steam`, Steam's connection setting),
clamps it to 1000..30000 and sets `rate` to it; without the value it stays at its default,
10000. `rate` isn't archived, so `config.cfg` never holds it. Neither the client nor p2boost's
fixes set it. Evidence: docs/re/rules.md (REA on `engine.dll`, and a hidden game run printing
`"rate" = "30000" ( def. "10000" )`). Verifiers can confirm it with `rate` in the console of a
game started without the client: it shows Steam's value, capped at 30000. So the badge takes
`rate` at 10000, or at the value it had when the client first read the console (the first
frame), when that lies in 1000..30000. Anything else, such as `rate 50000`, reads as changed.
What it can't tell: a `rate` an `autoexec.cfg` sets within 1000..30000 before the first frame
reads as the game's own.

A value outside makes the badge "Run · not legal" with one line per setting ("rate was changed
from the game's 30000 (the rules ban changing it)", "fps_max is outside the rules (allowed
30–999)"), and the pre-run check sets it back with one click: to the best value for a run where the
rules give a range (`fps_max` 999, the movement speeds 175, `cl_mouselook` 1, `cl_showpos`,
`developer` and `mat_fullbright` 0), to the nearest allowed one for `cl_fov`, which is the player's
choice, and to the game's own for the rest. The tickrate has no button: the line says to start the
game without `-tickrate`. The values are read when Run mode starts and when one is set (the
console's change callback, which every `ConVar` change goes through), the tickrate as a map comes
in; nothing is read per frame.

**What the badge remembers.** `sv_cheats`, a `host_timescale` other than 1 and a setting outside the
rules mark the attempt or run they come up in while a map is played (not during a load), and still
mark it after they are set back (#911). The mark goes with the next attempt or run, with a reset,
with a map load outside a run, and with a switch of the mode. After a switch the attempt or run
itself still counts as practice.

Solo Co-op runs keep `sv_cheats` on for the robot switch, which the rules allow in that category
only. There the badge doesn't count it.

The game keeps a cheat mark of its own: once `sv_cheats` was on, it sends no result of that session
to the boards. The client clears it when a challenge mode level starts in Run mode with `sv_cheats`
off, in single player and for a coop host ([docs/re/coop.md](re/coop.md#the-sessions-cheat-mark-849)).

**What each reason on the badge means for the run.** A run that doesn't count is never a PB, and the
client blocks the game's upload of it. Some reasons only show (`counting_reasons` in
`src/features/run/run_mode.h`):

| Reason | Badge | The run counts |
|---|---|---|
| Practice mode | Practice | no |
| `sv_cheats` on, `host_timescale` not 1 or a setting outside the rules, now or earlier in the run | Run · not legal | no |
| a development command used in Run mode, or on when it began | Run · not legal | no |
| a game started with instant savestates, which replace its memory allocator until it closes | Run · not legal | no |
| another server plugin, a native mod other than the client's own, or `sv_cheats` or `host_timescale` that can't be read | Run · not legal | no |
| a content mod or a modpack that isn't approved, or a row still **pending** | Run · unverified, with what it is | yes |
| a development build, whose demos carry the development key | Run · not legal | yes |
| a scripted test (`-p2sr_test`) | Run · not legal | saved, never uploaded |

Banned commands: every banned game row on the list is a console variable (`vm_debug` is a client
cheat ConVar, the `net_fake*` rows cheat ConVars, per the game's own help), so setting one is the
change the badge sees; there is no banned game command to watch. The client's own counterparts
of banned SAR commands (teleports, savestates, noclip, debug drawing) are `practice_only` rows or
development commands refused in Run mode (#978), which the ones that print live gameplay are too
(#1761), and turned off with a switch to it (#1764).

The list's SAR rows aren't checked: the client keeps SAR out (R-ext). Where a client feature
mirrors one:

| SAR row | Allowed | The client's equivalent |
|---|---|---|
| `sar_hud_precision`, `sar_hud_velocity_precision` | 0 to 2 | HUD readouts show at most 2 decimals in Run mode, whatever the layout says (#596, `hud_readouts.h`); the timer shows hundredths |
| `sar_force_fov` | 45 to 140 | the held FOV is `cl_fov` itself (`hold_fov`), checked above; the Video page's field stops at 45 and 140 |
| `sar_force_viewmodel_fov` | any | `cl_viewmodelfov`, held by `hold_viewmodel_fov` |
| `sar_crosshair_*`, `sar_quickhud_*` | a set a category moderator approves; the crosshair may not change during the run | `crosshair_pixels`, `crosshair`, `portal_indicator`: allowed rows (#580). Every crosshair and portal indicator setting is locked while a map is loaded, in every mode, and changes only from the main menu (#1012, `tests/game/crosshair_map_lock.cfg`). The badge can't know which setups a moderator approved, and doesn't say so yet: a new badge reason touches the CM finish screen, which other work has open; see #995 |
| `ghost_type` 0, 1 or 4; `ghost_prop_model` banned | | the client's ghost (`pb_ghost`) is always the player model or its figure; there is no type or model to choose |
| `sar_hud_*` (allowed HUDs) | as the game's | the HUD rows above (R-hud) |

## Measurements

All runs were hidden test games (`scripts/game_test.ps1`, 640 × 360, unfocused, fresh user data)
on Windows, with the client's rows at their defaults unless a step changed them. Linux was not
measured, except for the row that only Linux has ("Sleeping worker threads"); see [Linux](#linux).

**Timescale** (`tests/game/timescale.ps1`). `sp_a1_intro3`, `fps_max 300`, six 30 s stretches
in one game: every performance row off, `frame_limiter` alone, off, `frame_limiter` alone, every
performance row on, off. Game time is the tick count between the stretch's first and last frame
line (`p2sr_debug_events 2`) over 60; wall time is the client log's timestamps of the two
markers, less the time any frame spent over the engine's 100 ms frame time ceiling (shown as
"stalled s"). The engine counts such a frame as 100 ms in the stock game too, so a test game
starved of CPU by other work on the machine (it runs below normal priority) loses that time
without any client change (#1234).

Before the fix (p2boost's frame limiter as it was):

| Stretch | Ticks in 30 s | FPS | Game / wall |
|---|---:|---:|---:|
| off | 1800 | 264.3 | 0.99950 |
| `frame_limiter` | 1838 | 278.5 | 1.02057 |
| off | 1800 | 274.9 | 0.99950 |
| `frame_limiter` | 1860 | 287.0 | 1.03278 |
| all performance rows | 1802 | 300.0 | 1.00064 |
| off | 1800 | 274.9 | 0.99957 |

After the fix (below):

| Stretch | Ticks in 30 s | FPS |
|---|---:|---:|
| off | 1802 | 259.0 |
| `frame_limiter` | 1802 | 271.8 |
| off | 1802 | 276.7 |
| `frame_limiter` | 1800 | 280.9 |
| all performance rows | 1800 | 299.9 |
| off | 1802 | 273.7 |

Game / wall after the fix: 0.99953 to 1.00068 in every stretch.

**Noise.** A tick is 1/60 s, so one stretch reads to ±1 tick (±0.06%); the two log clocks add
about 15 ms (0.05%). Over the twelve stretches of both games, the off stretches spread over 2 ticks
(0.11%). The test fails a stretch beyond 0.2%. The unfixed limiter's +2.1% and +3.3% are 20 to 30
times that noise.

**Physics** (`tests/game/physics.ps1`). `sp_a1_intro3`, `fps_max 300`: the same standing jump
three times, with every performance row off, on, then off. From the first airborne tick each jump
lasts 18 ticks and peaks at z = 997.3, and height, vertical speed and ground state are identical
on every tick across the three jumps. Frames run at different times in each jump (about 4 to 5
frames a tick), so this also shows the rows don't change how frames map to ticks.

**Frame limiter wait and Low latency** (#1168; `tests/game/timescale.ps1 -Script
tests/game/timescale_latency.cfg`, `tests/game/physics.ps1`). The frame limiter's precise wait
and Low latency's pacing only decide *when* the engine's own fps_max check finds a frame due; the
real time between frames is what the host simulates, as with the engine's polls (`docs/re/latency.md`,
"The frame limiter's wait and Low latency's pacing"). Measured in one game at `fps_max 300`, 30 s
each:

| Stretch | Ticks in 30 s | FPS | Game / wall |
|---|---:|---:|---:|
| off | 1800 | 266.4 | 0.99950 |
| `frame_limiter` (precise wait) | 1800 | 299.1 | 0.99950 |
| `low_latency` alone (engine's wait) | 1800 | 269.2 | 0.99957 |
| `frame_limiter` + pacing forced to 5 ms (Practice, `p2sr_pacing_test 5`) | 1800 | 198.2 | 0.99940 |
| off | 1800 | 267.6 | 0.99957 |

The forced 5 ms holds every frame past the cap, the pacing's worst case: game time still equals
wall time. The physics test's fourth jump, with every performance row on and the pacing forced to
5 ms, is identical on every tick to the first (18 ticks in the air, peak z = 997.3). Unit tests:
`fixes_frame_wait_game_time` simulates 10 s with the wait (precise, paced past the cap, pacing
alone, stock) and checks simulated time equals real time; `fixes_frame_due`, `fixes_call_gap`,
`fixes_latency_pacer`, `fixes_spin_margin`.

**Low latency's pacing by the real end of frames, and Reflex and Anti-Lag 2 on top of it** (#2298;
`tests/game/timescale.ps1 -Script tests/game/timescale_reflex.cfg`, `tests/game/physics.ps1`). The pacing, NVIDIA's sleep and
Anti-Lag 2's input stage only hold the game thread before a frame starts, in the same place as the frame limiter's wait. The
markers only tell the driver when each part of a frame ran, and the layer only listens for the GPU's and the display's
signals. None of it touches the time a frame simulates, which stays the real time since the previous frame. RTX 4070 SUPER,
driver 621.24, Windows, `fps_max 300`, 20 s stretches in one session: Low latency 1200 ticks (299.5 fps, 0.99950), Reflex 1200
(299.8, 0.99960), Reflex + Boost 1200 (299.8, 0.99955), Low latency again 1200 (299.8, 0.99960), PASS. The physics test's jumps
with every row on, with vsync in a window and with the pacing forced are identical on every tick to the one with everything off
(18 ticks in the air, peak z = 997.3). Unit tests: `fixes_pacing_*` (the pacing against a simulated game, GPU and display),
`fixes_latency_path_choice`, `fixes_latency_present_ids`, `fixes_latency_frames`, `fixes_present_handoff`,
`fixes_vulkan_layer_manifest`. Anti-Lag 2 was not run (no AMD GPU); it waits at the same point as Reflex.

**The latency modes are connected** (#2296; `tests/game/latency_waits.ps1`). From 2026-12-30 01:40 until #2296 nothing told Low
latency, Reflex or Anti-Lag 2 about the game's Presents, so none of them did anything, and no test noticed. The test reads two
counts a second apart from `p2sr_feature low_latency`: the frames whose end the pacing got and the waits of Reflex, with Low
latency on and off. On an RTX 4070 SUPER at `fps_max 200`: 200 to 202 frames, and as many waits, in a second (#2298).

**NVIDIA Reflex On + Boost** (#1180; `tests/game/timescale.ps1 -Script
tests/game/timescale_reflex.cfg -Config "video_reflex = boost"`, the script before #1205). Since #1180 the vendor paths are
the Video page's rows and run with Low latency on or off, and boost follows the row instead of
always being on; it raises only the GPU's clocks. Hidden game, RTX 4070 SUPER, Windows, `fps_max
300`, 30 s stretches: Reflex On + Boost with the default rows (Low latency on, its pacing then still
stepping aside; `Reflex, 9641 driver waits, 0 timed out`) 1800 ticks (298.1 fps, 0.99960); Reflex alone with
every performance row off (still `Reflex`, 9708 driver waits) 1802 (242.3 fps, 1.00054); Client
pacing, both rows Off, 1802 (299.2 fps, 1.00064); PASS. The same run printed the Video rows this GPU
shows: NVIDIA Reflex shown, AMD Anti-Lag 2 hidden. Again after #1176 made the layer load in every
game (the row now only decides the device's extensions): 1800 (299.5 fps, 0.99953), 1802 (262.9
fps, 1.00064, still Reflex) and 1802 (299.5 fps, 1.00064), PASS. Unit test: `settings latency rows
per GPU`.

**NVIDIA Reflex switched live** (#1205; `tests/game/timescale.ps1 -Script
tests/game/timescale_reflex.cfg`). The layer now enables the vendor's extension wherever the GPU
has it, so the row switches with no restart; the script goes Off, On, On + Boost, Off in one
session, 20 s stretches at `fps_max 300`. Hidden game, RTX 4070 SUPER, Windows, elevated (the
layer under the bundled DXVK): game/wall 0.99935, 0.99925, 0.99940, 1.00097, PASS. The feature
line follows each switch: `client pacing ... Reflex and AMD Anti-Lag 2 are off`, then `Reflex,
6064 driver waits`, `Reflex + boost, 12128 driver waits`, then client pacing again with its paced
frames counting; the driver's timings (`p2sr_latency_timings`) came back for 4096 frames in each
On stretch. The same run unelevated (`P2SR_TEST_UNELEVATED=1`, the loader's manifest): 0.99935,
0.99940, 1.00107, 1.00102, PASS, the same lines. AMD Anti-Lag 2 wasn't run (no AMD GPU).

**Latency on the Performance HUD** (#1207; `tests/game/hud_latency.ps1`). With the input delay
(and its 1% high), the render time and the input delay graph on, the HUD has the frame trace time
frames and the layer read the driver's timings, as `p2sr_trace` and `p2sr_latency_timings` do;
nothing in the game's timing changes. Hidden game, RTX 4070 SUPER, Windows, elevated (installed,
with the client's DXVK, so the layer runs), Reflex on, `fps_max 300`: the 20 s stretch with the readouts
on gave 1200 ticks (299.6 fps, 0.99935), PASS. Over the next 10 s, with the trace and the timings
running too, the HUD read input to screen 2.2 and 2.0 ms, 1% high 6.2 and 5.1 ms, and render
1.8 and 1.7 ms. The trace gave input to display p50 1.770 and p99 4.988 ms, and the timings
GPU end p50 1.641 ms. The HUD's input delay is an average over half a second, so it sits a
little above the trace's median. Since #2333 it also has the wait for the next frame's input read, half the time between two
reads, which the trace leaves out. Unit tests: `frame_metrics_live`, `perf_latency`,
`perf_latency_source`.

**The Vulkan layer in every game, display times and a window's vsync** (#1176, #1175;
`tests/game/timescale.ps1 -Script tests/game/timescale_display.cfg`, `tests/game/physics.ps1`).
The client's Vulkan layer now loads at every start. On a device without a vendor path it only
passes DXVK's swapchain and present calls on; while `p2sr_trace` runs a thread of its own waits
for each present to be shown (`vkWaitForPresentKHR`), which only reads; and while `mat_vsync` is on
in a window it presents in FIFO instead of immediately. That is the stock `mat_vsync` setting
reaching the window, as it reaches fullscreen: frames wait for the display, the time each frame
simulates stays the real time since the previous one. Measured in the hidden 1280x720 test
window, Windows, `fps_max 999`, trace and Low latency on throughout, 30 s stretches: no vsync 1800 ticks (793.5
fps, 0.99977), `mat_vsync 1` through the layer 1800 (360.0 fps, 0.99957, `p2sr_status` read
`presented in FIFO`), no vsync again 1800 (997.4 fps, 0.99977), PASS. The physics test's new
`window_vsync` jump (every performance row on, Low latency included, trace on, FIFO through the layer) is identical on
every tick to the jump with everything off (18 ticks in the air, peak z = 997.3), as are the
other four. Unit tests: `present path` (the `presented in` text), `fixes_present_handoff`
(the frame trace's frame carried to the Vulkan present), `frame_metrics_latency` and
`frame_summary` (input to display). Nothing here is a row: `mat_vsync` is the player's own setting.
The DXVK options measured with it in #1176 (`d3d9.maxFrameLatency`, `dxvk.latencySleep`) are not
set (`docs/performance.md`).

**Viewsnaps** (#1286, `docs/viewsnaps-plan.md`). The count divider sits on the input system's
raw mouse getter (`platform/raw_mouse.h`, `CountDivider`), which works as a mouse at a lower DPI
with X and Y apart: bins `n` raw counts wide on each axis, the hand in the middle of one when a
snap arms, and the game counts since then the bins the hand moved across (`floor((total + n/2) /
n)` of the net raw counts), however the reads split the movement. A snap sets `n` (500 by
default on both); Reset mouse sets it back to 1, where a read passes the sums untouched. Aiming
is never divided. With Automatic divider on, a snap sets `n` per axis to the raw counts the
player's own sensitivity needs to turn the snap's angle (`|angle| / (sensitivity × m_yaw)` for
x, `× 0.022` for y, rounded, at least 1), so it fires after the same hand movement as an
ordinary turn. The divider acts only with `m_rawinput 1`, which arming sets and Reset mouse puts
back as the player had it. On Linux the divider sits on the engine client's `GetMouseDelta`, the
client's only read of the mouse there, whatever `m_rawinput` is (#1289, `docs/re/raw_mouse.md`).
A hidden run (`tests/game/viewsnaps.ps1`) checks the live divider with
counts given to a copy of it (249 raw counts give no game count, 250 give one, 1 passes counts
unchanged; with Auto on, aiming 1:1 and Crazy Box's snap at 2045 × 1328 at sensitivity 2), the view one
count up and one right puts Crazy Box's snap on its target, a fullgame Run mode load arming
nothing, and a game closed by force getting the player's values back at the next start. A hidden
game has no mouse, so no real counts pass the read in that run.

**Mouse thread** (#1162, #1169). `raw_mouse_thread` moves where the mouse's raw input is read
(a client thread instead of the game thread's message pump), not what the game gets or when it
reads it: the input system's raw mouse getter returns the sums the stock pump would have summed
by the same read. `fixes_raw_mouse_equality` runs 64 seeded streams of 4000 steps each (reports,
including wrapping 31-bit deltas, `PollInputState`s and getter reads) through a model of the stock
path and of the thread's path: every read gives the same x and y whenever the thread had read the
report before the poll, and where a batch lands after a poll the totals still match exactly.
The one difference is a report that arrives within the thread's wake-up time (microseconds)
before a poll counting one poll later, the same kind of edge the stock pump has at the end of its
message loop. Game time is unchanged: a hidden run at `fps_max 300` read 1.00102 with the row on,
0.99940 off and 0.99945 on again (one tick of boundary, within the 0.2% the test allows). A
hidden game has no mouse, so these runs show timing only; the deltas rest on the unit test.
On Linux (#1165) the thread's counts join the launcher's sums right after the game's own event pump, where
the pump would have added them, and the game reads them as before. `tests/game/mouse_cost.ps1` sends a
hidden game 1000, 4000 and 8000 made-up reports a second: it reads every count, with the row off and on.
The stock pump throws an event away when more than 100 wait for it, and a report's counts with it; with
the thread those counts arrive.

**Every row on by default** (#1169). `tests/game/timescale.ps1` on the grouped page's defaults
(every performance row on, the mouse thread and Low latency included, `no_focus_sleep` on), Windows,
`fps_max 300`, 30 s stretches: off 1802, `frame_limiter` 1802 (299.3 fps), off 1802,
`frame_limiter` 1802, every row on 1800 (299.7 fps), off 1800 ticks; game / wall 0.99957 to
1.00071, PASS.

**Sleeping worker threads** (#1859; on Linux, `tests/game/fast_loads.ps1` and `tests/game/physics.ps1 -Script
tests/game/physics_save.cfg`). `wake_workers` wakes the game's worker threads when the game pauses them. Without it the
game waits there until they have slept for up to 100 ms. No tick does anything else, only the frame that waits gets
shorter, as it always was on Windows.

- **Loads:** a level change, a save load and a CM restart count the same ticks with the row off, on and off again.
- **While a level is played** the game pauses these threads in one case only: twice for each save it writes. The row's own
  count said so: none in 20 s of a quiet level, while walking and shooting portals, recording a demo or opening the
  pause menu. With a save in the middle of a slow fall, the player has the same height and speed with the row off, on
  and off again, on every tick that both falls show (19 with the row on, 15 with it off again).

**Shadows** (`tests/game/shadow_rules.cfg`). Split-screen coop hub and `sp_a1_intro3`, counters
from `p2sr_feature` over 10 s:

| Setting | Depth maps rendered | Reused | Reads as |
|---|---:|---:|---|
| `shadow_depth_fps 1`, Practice | 10 | 8131 | a moving caster's shadow up to 1 s (60 ticks) old |
| `shadow_depth_fps 30`, Practice | 293 | | at most 34 ms (2 ticks) old |
| `shadow_depth_fps 120`, Practice | 1120 | | at most 8 ms |
| `shadow_depth_fps 10`, Run mode, 10 frames | 12 | 3 | off in Run mode: rendered every frame |
| `shadow_depth_fps 30`, Run mode, 10 frames | 0 | 14 | active |
| `shadow_cull` (before its removal), hub and `sp_a1_intro3` | | | 0 lights culled on both maps |
| `vgui_shadow_skip`, hub | | | 21144 draws skipped |
| `vgui_shadow_skip`, `sp_a1_intro3` | | | idle, counter unchanged |

The three reuses in the Run mode window at 10 are same-frame reuse (`shadow_depth_reuse`), which
has no age.

**Demo stamps** (`tests/game/run_restrictions.cfg`). A Run mode CM attempt on `sp_a1_intro3` with
`shadow_depth_fps 10`, set to 60 during the attempt, then `p2sr_demo_verify`. The demo was
unchanged (then a CRC-32, signed since #1018), and the demo stamps all 58 rows of that build (before the two removals) at tick 0 with value, effective state and status: every
practice-only row reads "1 off", `shadow_depth_fps` reads "10 off" and the change at tick 18 reads
"60 active". So the stamps record what is in effect, not only the setting.

**Demo data and signature** (#980, #1018). Every demo the game records, the client's own or a
player's `record`, carries the client's data in the speedrun moderators' **Plugin Demo Data**
format, with the client as the one writer and signer the format gives SourceAutoRecord. Nothing of
SAR's older layout (message ids 0x01 to 0x14, 0xFE, 0xFF) is written any more. Writer, reader and
signature are `src/features/demos/stamp_format.*`; what goes in when is `demo_stamps.*`.

*Messages.* Every message is custom data on callback 0, the coop radial menu's: the last real
cursor the menu wrote (8 bytes, zeros until it writes one), then `0x15` PLUGIN_DATA, the plugin's
name (a length byte, then 1 to 16 printable ASCII bytes, case-sensitive) and its format version
byte, then its data. Nothing is written while the demo doesn't take data (between a level's
`SIGNONSTATE_NEW` and `SIGNONSTATE_FULL`, or before its first tick): it waits and goes in then (*What a demo is missing*, below).

*The client's namespace* is `P2SR`, format version 1. Its data starts with a type byte; text is
zero-terminated UTF-8, numbers little-endian:

| Type | Layout | Written |
|---|---|---|
| `0x00` record | u8 count, then entries: the loaded-plugin record from here on | at each file's start and when a library loads, unloads or registers a name |
| `0x01` record, continued | u8 count, then entries: more of the record just before | when the record needs more than one message (2048 bytes) |
| `0x02` variable | name, value (SAR's 0x02) | the variables a demo records that aren't at their default, at the start; each change |
| `0x08` pause | u32 ticks it lasted, u8 timed (SAR's 0x08), u32 ticks the fullgame timer counted for it (#1341; absent before) | when a pause ends, and at a file's end for the part of one that goes on (#2201). The length is measured time over the tick interval |
| `0x0A` speedrun | SAR's 0x0A layout: the run's splits, each one segment, and a `finish` segment for the time after the last one (none in a fullgame run, whose last split is its end, unless it has more than 256 splits); `0x36` goes on with it when they don't fit one message (2048 bytes) | at a finished run, in its last demo |
| `0x0B` timestamp | u16 year, u8 month (0 to 11), day, hour, minute, second, UTC (SAR's 0x0B) | at the start |
| `0x0C` file | u32 CRC-32, path relative to the game folder (SAR's 0x0C) | at the start, or once the client has hashed them; all of them again when the game looks in other folders or VPKs |
| `0x12` splits so far | SAR's 0x12 layout, as `0x0A`: a fullgame run's splits until now. | at the start of the level in each further demo of a running run; not in a demo of a level the run stands still in |
| `0x13` run ID | 16 random bytes (SAR's 0x13), the run's category (`fullgame:<id>`) | once in every demo of a fullgame run, the last one too; a coop guest's demos have the host's, unless one of the two clients is older than the message |
| `0x20` client | u32 CRC-32 of the client's binaries, build (`release` or `development`), version | at the start |
| `0x21` mode | `run` or `practice` | at the start; each change |
| `0x22` run status | the worst status of the rows in effect | at the start; each change |
| `0x23` feature | row name, `<value> <active\|off\|unavailable> <run status>` | every row at the start; each change |
| `0x24` timer | `<event> <yyyy-mm-dd hh:mm:ss.mmm> UTC <fields>` (start, split, pause, resume, finish, reset) | as they happen; one from before the recording, or from between two of its files, waits for the next file. A fullgame run has one finish or reset, its timer's: a level's end or a reload is none |
| `0x25` badge | the run badge's level class, its reasons (`; ` between them, or `none`) | at the start; each change |
| `0x26` test mode | `on` in a game test run (`-p2sr_test`), else `off` | at the start |
| `0x27` setting | name, value (a toggle `0`/`1`, a number, a colour or a choice's id as stored) | every client setting below at the start; each change |
| `0x28` picture | setting name, file (in `<user data>/crosshairs`, `/`), its 32-byte BLAKE3 (zeros: it couldn't be used, shapes are drawn) | for a picture loaded for the setting: at the start; each time it is loaded |
| `0x29` modpacks | u8 count (0: none), then each mounted modpack, first wins: its name, its manifest's 32-byte BLAKE3 hash | at the start; each change of what is mounted |
| `0x2A` modpacks, continued | u8 count, then modpacks: more of the list just before | when the list needs more than one message |
| `0x2B` hash missing | file (as the record entry names it), reason | after a record that lists a library whose file the client couldn't hash (#1340) |
| `0x2C` run save | start (`vault` or `container_ride`), u32 ticks it gives the run, the save's file name, its 32-byte BLAKE3, taken as the game opened it to load this level (zeros: the file couldn't be read, or the level didn't come from it) | required in the first demo of a fullgame run started from a save, optional in later demos of that run (#1344, #1972) |
| `0x2D` dropped | u32 count (0: not known), the maps of the first and the last (empty: not known), then (#2198; absent before) what they are about (`library`, `change`, `run`, `timer`, `input`, `action`, `game file`, `mod`, `timing`, `script`, `entity input`, `gameplay` or `state`), why they are missing, and the moments of the first and the last | when messages this demo should have aren't in it (#1345) |
| `0x2E` content mods | u8 count (0: none), then each loaded content mod: its id, u8 approved, the 32-byte BLAKE3 hash of its files (zeros: unreadable) | at the start; they load only with the game (#1758) |
| `0x2F` content mods, continued | u8 count, then content mods: more of the list just before | when the list needs more than one message |
| `0x30` input | `press <key>` or `release <key>` (the engine's key name), its Action commands (`; ` between them) | in Run mode, each key press or release whose bind ran an Action command (#1342) |
| `0x31` by place | setting, value, place (as `settings.ini` writes it; empty: the row's own value is back), trigger | each value by place holding at the start (trigger `holding at the start`); each one the client starts or stops by itself, with what made it (#1339) |
| `0x32` content HUD | u8 count (0: none), then each HUD element of a content mod that shows: its id, `<anchor> at <x> <y>` | at the start; each change (#1758) |
| `0x33` content HUD, continued | u8 count, then elements: more of the list just before | when the list needs more than one message |
| `0x34` held | a moment: `<yyyy-mm-dd hh:mm:ss.mmm> UTC, tick <n> of <map>`, the game's tick (only the time before any map); u8 what the message is of: 0 from before the file, 1 what is so as the file starts, 2 later in it | before a message that waited: the next message is of that moment, not of the demo's tick (#2198) |
| `0x35` end | `level over` or `stopped` | the client's last message in every file (#2198) |
| `0x36` more splits | SAR's 0x12 layout: more of the `0x0A` or `0x12` just before, whose list and total go on here | when the splits need more than one message (#2198) |
| `0x37` state | name, `<what it is doing> <value>=<what it is>…` | what each feature is really doing, which its row and its setting don't say: at the start; each change, looked for once a tick (#2199). [What a demo says of each feature](#what-a-demo-says-of-each-feature) lists them |
| `0x40` clamped frames | u8 paused, u8 count (up to 160), then each frame the engine counted as another length than it had: u32 tick, f32 seconds it had, f32 seconds it counted as | in play and pauses, in their order; together, once a second at most or when 160 are there (#2201) |
| `0x41` frame setup | `fps_max <n>[ lifted for a load], 1 ms floor <on\|off\|unknown>, fixed step <ms\|none>, forced pacing <ms\|none>` | what frames are counted under from the next one on: at the first frame of play in a file; each change in play (#2201) |
| `0x42` first frame | `at tick <n>: <ms> ms passed, <ms> ms to the engine, counted as <ms> ms; <frame setup>` | a level's first frame that is played, under the setup it was counted with, once per level and file (#2201) |
| `0x43` speed | `<speed>, <n> ticks in <ms> ms after tick <n>; all of it <the same>; a tick is <ms> ms` | when a stretch of play outside 0.9 to 1.1 ends: its worst window, then all of it (#2201) |
| `0x44` speed measured | `<speed>, <n> ticks in <ms> ms after tick <n>, <n> departures; a tick is <ms> ms, by the <server's\|guest's own> ticks`, or `nothing: <why>` | at a file's end, for all its play (#2201) |
| `0x45` pause measured | `at tick <n>: <ms> ms, <n\|unknown> idle server ticks; <the fullgame timer's policy>, <n> ticks credited; by <cause>, <single player\|host\|guest>` | with every `0x08` (#2201) |
| `0x50` mounts | u8 count, then what the game looks in for its files, first wins, the VPKs before the folders: u8 kind (1 a folder, 3 a VPK), name | at the start; when it changed at a map's load or as modpacks are switched (#2204, as all below) |
| `0x51` mounts, continued | u8 count, then mounts: more of the list just before | when the list needs more than one message |
| `0x52` not read | u8 kind (0 a file, 1 a folder, 2 a folder the client starts at, 3 a VPK, 4 the list of mounts), name, reason | with the files, for each that couldn't be looked at |
| `0x53` VPK | name, u32 entries, the 32-byte BLAKE3 of its directory file (zeros: unreadable), which of the game's own it is or how much of it is listed | with the files, each VPK of the mounts in their order |
| `0x54` VPK entries | u8 count, then each entry's path and the u32 CRC-32 that the directory gives | after a VPK that isn't one of the game's own, in the directory's order |
| `0x55` files | `complete`, `incomplete` or `unfinished`, u32 files with a checksum, u32 without, u32 folders not listed, u32 VPKs with a whole list, u32 without | after the files |
| `0x56` script | machine (`<owner> <n>`), u32 which of its texts, `loading` or `in the level`, name, u32 bytes, 32-byte BLAKE3 (zeros: none), why it has none | for each text the game gave a script machine to compile, after a `0x34` with its moment |
| `0x57` scripts | `observed` or `not observed`, why not | at the start |
| `0x60` gameplay | `<single player\|the host\|a guest>`, then for the entity inputs, the portals and crouch fly each `seen` or `not seen (<why>)` | at the first frame in a level; when it changes (#2200, as all below) |
| `0x61` entity inputs | map, u32 tick; u8 count, then texts (u8 length, bytes); u8 count, then each input: u16 ticks after that tick, a u8 each for the text of its target, class, input and parameter, u8 flags | together: once a second, when 255 are there or the message is full, and before any other message |
| `0x62` portal | `at tick <n>: <blue\|orange> portal of <who>, <there already\|placed by a shot\|opened without a shot\|moved without a shot\|gone> at <x> <y> <z>; pair <n>, entity <n>` | each portal that is open at the start, and each change |
| `0x63` crouch fly | `at tick <n>: <slot 0\|slot 1>, <active already\|not active\|acquired\|lost\|unknown>` | each player at the start, and each change |
| `0x64` challenge finish | `at tick <n>: by <slot 0\|slot 1\|an unknown player>; <how the client knows>` | when a challenge mode run ends finished, before the timer's `finish` |
| `0x65` entity serial | `after tick <n>: slot <n> has serial <n>, as asked for` | when a serial of Set slot serial takes effect |
| `0x70` run rules | the run's ID (16 bytes), its category and rules, `; ` between them | in every demo of a fullgame run, and when a setting changes one (#2202) |
| `0x71` run visits | the run's ID, u32 the start's ticks, u32 the visits so far, u32 the number of the first one here (from 1), u8 count, then visits: map, u8 end (0 level over, 1 coop transition, 2 challenge mode came on, 3 the run ended), u32 which visit to this map, u32 split (from 0), u32 own ticks, u32 paused, i32 adjusted, u32 total | each visit in the demo it ended in; all of them again in each further demo of the run, in as many messages as they need (#2202) |
| `0x72` run state | the run's ID, u8 state (0 goes on, 1 waits, 2 finished, 3 reset), u32 visits so far, u32 the run's ticks, map, what ended it | as a further demo's level starts, at a demo's end and at the run's (#2202) |
| `0x73` run pairing | the run's ID (zeros: none came), u8 side (0 no coop, 1 host, 2 guest), u8 pairing (0 no partner; the host's: 1 it sent the run and this ID, 2 no partner's client was sent the run; the guest's: 3 this ID came from the host, 4 no ID came, 5 no run came), the ID it had before the host's came (16 bytes, zeros: none) | in every demo of a fullgame run, and on a change; in a coop guest's demo of a level no run came for (#2202) |
| `0x80` history | what it begins with (`the level before it ended`, `the game left the menu`, `the client came in`), the buttons held then as in `0x84`, what there was no room for (empty: nothing) | in a recording's first file, before all that is of before the recording, after a `0x34` with the moment it begins (#2203, as all below) |
| `0x81` command | the command, where it came from, its result | each command the game's console ran or refused; one of before the recording after a `0x34` with its moment |
| `0x82` commands | `seen, with the refused ones`, `seen, the refused ones not (<why>)` or `not seen (<why>)` | at the start |
| `0x83` custom action | its number, then `<result>, <what made it run>; <mode>, <place>: <each step and what became of it>` | each time a custom action runs, ends or isn't at its place; `can run` at the start and on a change, for each that could |
| `0x84` buttons held | the `+` commands that no `-` has ended, `; ` between them, or `none` | at the start and at the end |

A loaded-plugin entry is: u8 kind (0 server plugin, 1 a library registered through the client,
2 a first-party game binary), u8 length and the registered name (empty for none), u8 length and
the file name (for a first-party binary its path in the game folder, with `/`), then the file's
32-byte BLAKE3, all zeros when the client couldn't read the file: the entry stays listed, in the
record and the summary, and a `0x2B` message names it with the reason (#1340). The record lists the client's core library as `P2SR`, each loaded native mod's
library (under the name it registered through the mod API, `sdk/p2sr_mod.h` 1.2), every other
library loaded from the client's folder under no name and by its path there (the bundled DXVK,
`dxvk/dxvk_d3d9.dll`, and any helper library; #1017), every server plugin and
every module loaded from the game's own folder. Overlays, graphics drivers (the Vulkan loader and
GPU driver libraries DXVK pulls in), Steam's own libraries and the operating system's are left
out, even when a listed library loads them. A native mod's own messages go under
its name, with its format version; a name binds to one library for the session.

*What a demo is missing* (#2198). A signature says that nobody changed the demo, not that everything
is in it. So each file also says whether it has every message the client had for it.
`p2sr_demo_verify` and `demo_validator` print it as `event history`, apart from the signature and
the format: it is for the verifier to weigh, and never fails a demo.

| Event history | Means |
|---|---|
| complete | the file ends with the client's `0x35`, has no `0x2D`, and its `0x80` had room for everything |
| INCOMPLETE | at least one `0x2D`, or a `0x80` with commands or input of before the recording that there was no room for: it says what is missing, how many, why, and from when to when |
| NOT CONFIRMED | no `0x35` ends the file: the client couldn't write it, or the demo is of a client from before it |

- *What waits.* A message the demo doesn't take, because of a load or because the engine refused the
  write, goes in as soon as the demo takes it, in the order they came, each after a `0x34` with its
  own moment. Only the loaded-plugin record and its `0x2B` have none, as nobody is listed before it.
  Up to 256 of each kind wait (the kinds `0x2D` names), so variables that a script sets in a load
  never push out the run's ID or its timer. The ones without room are counted (`no room`), and so is
  one longer than a message can be (`too long`).
- *What can't be said.* When the game's variables can't be all listed as a file starts, it says so (`unknown change
  messages`, `the game's variables couldn't be listed`): without that, a variable that isn't there is at its default. A
  component's state with more values or text than there is room for ends in `[cut here]`, and is counted
  (`state messages`, `no room for all values`). It is whole again once it is told without it.
- *Order in a file.* The loaded-plugin record comes first, then what waited from before the file,
  then what is so as the file starts. So the last line about a setting is what it is. Before the
  first file a run's ID, its save, its timer's entries and what the player and the client did wait
  (*Commands and input*, below): everything else is in what that file starts with.
- *Between two frames.* The mode and the feature rows are written as the client applies them;
  variables, settings, modpacks, the content mods' elements and keys as they change. So one that is
  back before the next frame is there both times. The badge, and that a challenge mode run allows the
  funnel row, are looked at once a frame: they only say what follows from the mode, the rows and the
  level. A variable changed on another thread than the game's shows at the next file's start.
- *The end.* `0x35` goes in as the level ends, once everything has heard of it, or right before the
  recording stops. What comes after it is the next file's. A recording that ends with its level (the
  game quits, or it is stopped during the load) has no next file: its last one says `level over`, and
  what happened after that isn't known. Nobody can play then.
- *The game's files* are read in the background. A demo that closes before they are says so
  (`unknown game file messages`, `not read yet`), and has what was read until then: `0x55` says
  `unfinished`, and a `0x52` names each file that was still open.
- *A savestate load* (Practice mode) takes the open demo back to an earlier tick, and what was
  written since is gone. The demo says so, and lists the mode and the rows again.
- *A signature that couldn't be added* (the file is gone or can't be written) leaves the demo
  unsigned, and the Signature row says `missing`.
- *The player* is told in Run mode, once per recording, as soon as a demo of it closes without all of
  its data or without its signature. The demo's card says it in the row *Data*.

*Timing* (#2201). What the client measured, not what it was set to: how fast the game ran, which frames the engine
clamped, how a load ended and what each clock made of a pause. A reading outside the limits says that it was so, never
why, and none of it is a verdict. All times are the client's monotonic clock's, read once a frame, so a change of the
computer's date or time moves nothing. A length is right to one frame at each end.

- *Speed* (`0x43`, `0x44`) is the ticks the game went on, times the tick interval, over the real time they took: 1 is
  normal. Limits, warm-up and window are SourceAutoRecord's: below 0.9 or above 1.1 counts (0.9 and 1.1 themselves
  don't), a level's first 60 ticks aren't measured, and a window has at least 30 ticks. SourceAutoRecord takes one
  window after the other. The client looks at the one that ends in each frame, so it also finds what falls between two
  of those. Only a window that begins or ends between two ticks of one frame isn't looked at, which can matter below
  about 12 fps.
  - One frame of more than about 75 ms is enough. The game catches up on its ticks in the frame after it, so it shows as
    a slow stretch and a fast one right after it. Whether time was lost is in the clamped frames and the file's total.
  - A pause, a load and a demo's start close the window, and the next one starts after them. Their time is in no speed.
    An earlier tick in the same level is a level that started over, with a new warm-up.
  - Stretches of fewer than 30 ticks between two of those are in the file's total and make no departure.
  - On a coop partner's side the ticks are that client's own, which follow the server's. The message says so.
  - `nothing` means that there was no play to measure. It isn't a speed of 0.
- *Clamped frames* (`0x40`) are those where the engine's own two frame times differ, the condition under which
  SourceAutoRecord writes its 0x0F. `floor`: a frame under 1 ms was counted as 1 ms, so the game ran ahead. The client's
  `frametime_uncap` takes that floor out in play. `ceiling`: one over 100 ms was counted as 100 ms, so the game fell
  behind. Frames of a load aren't written.
  - A fixed step (`host_framerate`, or the client's own while it hurries a load or a savestate) replaces the frame time
    and clamps nothing. It shows as a variable (`0x02`) or in the setup's `fixed step`, and in the speed.
  - With `host_timescale` other than 1 both times are scaled.
- *A load's end* (`0x42`, `0x41`). `load_uncap` lifts `fps_max` for a load and puts it back after it. The first played
  frame still ran under the load's values, which is why it has its own setup, and the change back to the player's is the
  `0x41` that follows. A value the player set during the load is the one that comes back, and also a `0x02`.
- *Pauses* (`0x45`). Three clocks, side by side: the real time, the ticks the server was called for without simulating,
  and what the fullgame timer credited. The timer credits real time, not idle ticks, and only on `sp_a1_wakeup` in a
  single player run (`counts pauses here`), so equal pauses can have other idle ticks and the same credit.
  `0 ticks credited` where it counts pauses is a pause that was too short. A chamber's attempt never counts a pause:
  the message says that one was going, next to the fullgame run's part when both were.
  - `it was on before`: the pause began before this file, or before the level came in. `it goes on`: the file ended in
    it. Then each file has its own part, and none of them has the time between two files.
  - A run that starts during a pause is credited from its own start; the length is still the whole pause's.
  - The cause is what the client knows to hold the pause: its pause menu, its console, a panel of its own, or the game's
    own menu. `an unknown cause` is anything else, such as the `pause` command or the partner's pause.
  - A guest has no server in its game: its idle ticks are `unknown`, not 0.
- *Not known.* If the engine's clamp isn't found (`p2sr_status` says so), there are no `0x40` messages and the setup says
  `1 ms floor unknown`: missing clamped frames then mean nothing. A demo playing back measures nothing.

*Fullgame runs* (#2202). A demo of a run says which run it is (`0x13`), what it is timed by, every visit to a map so far
and where the run is. Each further demo says all of that again, so the last one has the whole run.

- *Adding it up.* A visit is one stay on a map; a death's reload or a loaded save begins another one. The start's ticks
  and each visit's own, paused and adjusted ticks give the total next to it, and the last total is the run's time. Paused
  ticks are the ones the rules count on `sp_a1_wakeup`. Adjusted ticks are everything else since the visit before: loads
  and the menu where the rules count them, and on a coop guest what the host's count put right.
- *The check.* `p2sr_demo_verify` and `demo_validator --report` do that for each run in the demo: `all <n> visits` with
  the sum, `INCOMPLETE` with the numbers of the visits it lacks, or `DOESN'T ADD UP` with the first visit that doesn't.
  `after them` is time after the last visit: the level still played, or a load that counts. A demo of an older client
  says `not recorded`.
- *Missing demos.* A further demo lists every visit before it. Each of them ends in one of the demos you have, or is the
  level that demo's last run state names (the recording stopped before the level did): one that is neither is a missing
  demo.
- *Splits.* A visit has the number of the split it is part of, whether the player splits per map or per chapter. The
  splits' names are in the `0x24` entries and the lists. The timer keeps 256 splits; visits have no limit.
- *Where the run is.* `goes on`: the level is the run's. `waits`: it isn't (a chamber in challenge mode, a workshop
  map), and the run's time stands still. `finished` and `reset` say what ended it: its end rule, a reset in the client, a
  new game, another category, or the coop host. A level's end alone never ends a run.
- *The rules* are the client's own (`fullgame_categories.h`); no player can edit them. The revision goes up when one
  changes. The start choice, its rule and its ticks are the ones the run began with. A save's own hash is in `0x2C`.
- *Coop.* Each side says what it knows: the host that it sent the run's ID, the guest that it got one from the host. The
  host can't tell whether it arrived, so two demos are of one run only when both have the same ID. `UNRESOLVED` means
  that nothing ties this demo to the partner's. If the host's ID came late, the guest's demo has the earlier one too.
  A guest counts by the host's count, so single visits can differ by some ticks from the host's; its rules say that.
- *Not said.* The client can't tell whether a visit was played well, whether the partner's demo exists, or what happened
  in a level nobody recorded: then there is the visit, and no demo of it.

*Client settings outside the console* (#1020). The crosshair and portal indicator are set in
the client's Settings, so the demo's console variables don't show them. Every file records
each of their options (`crosshair_style`, `_size`, `_gap`, `_line_thickness`, `_outline`,
`_resolution_scale`, `_scaling`, `_colour`, `quickhud_style`, `_blue`, `_orange`; since #1415 the
styles name a picture or picture set, the colours carry the opacity, and the sizes may be
fractions) at its
start and each change at its tick, as the client applies it; a picture crosshair's file (under
`crosshair_style`), or each of a picture set's four files (under `quickhud_style`), goes in with
the BLAKE3 of the PNG the HUD loaded (#2502): the bytes it was decoded from, whatever the file on
disk became since. One loaded again goes in again, at its tick. Before #2502 it was the hash of the
file on disk as the demo started. What was on the screen, for each of the two:

| Shown | style | `0x28` | `0x37` (F59, F60) |
|---|---|---|---|
| a picture | `picture:` or `pictures:` and its name | the hash | `custom`, `picture=on` or `pictures=on` |
| shapes, as the picture couldn't be used | the same | zeros (for a set all four) | `custom`, `=off` |
| a shape | its name | none | `custom`, `=off` |
| the game's own look | `portal2` | none | `stock` |
| nothing: switched off | any | as its style has | `hidden`, and the row (`0x23`) is 0 |

Demos recorded before #1415 name the older settings
(`crosshair_alpha`, `_centre_dot`, `quickhud_hidden`, `crosshair_picture`, `quickhud_picture`), and
demos recorded before #1484 `crosshair_thickness` (in 0.25 steps) and `crosshair_size_mode`
(`pixels` or `resolution`). Since #1012 they can't change while a map is loaded, so within a
demo they normally stay as they were at its start; a recording still writes any change it sees. The rows that show them (`crosshair`, `portal_indicator`, and `crosshair_pixels`, the
crosshair's size in pixels across, which was `crosshair_scale`, a window height, before #1484)
are feature rows (`0x23`). `crosshair` and `portal_indicator` at 0 show nothing at all, and the style `portal2` is the
game's own look. Demos recorded before those rows have `custom_crosshair` and `custom_quickhud` in their place, where 0
was the game's own look and the style `hidden` showed no indicator. The rules' other limits on settings fall on console variables (`0x02`)
or feature rows, and the HUD's decimals are capped by Run mode itself (#596), so nothing else
the rules cover is kept outside the console. `p2sr_demo_settings` prints what a demo starting
now would record, with each picture's hash (`demos/setting_stamps.*`).

*Key presses and releases* (#1342). The scripting rules allow one Action command per key press
and one per release. In Run mode, while the game takes keys (a level is in, not paused, no demo
playing), each press or release whose bind ran an Action command is written at its tick with the
key and those commands, so two keys on one tick stay apart. What a key ran is what the game sends
for its bind: on a press its commands; on a release, for a bind starting with `+`, `-` of the
first and the bind's other commands again (so `+jump; +use` presses use again), then the
releases the client adds for the bind's other `+` commands (#710). A custom action's bind counts
as its one game action; so does a key an action has only in its place (#1707), whose own bind the
game doesn't run there unless the player set it to run too, and then both count. The Action commands are the command list's Action rows and the other
movement and view buttons the rules' definition covers (`run/rules.h`, `action_commands`);
`+remote_view` is Non-functional, so `+forward; +remote_view` and its release stay one each. A bind
that is never used writes nothing. The verifier report (`p2sr_demo_verify`, `demo_validator`)
prints every one that ran more than one as a `flag:` line with the tick, the press or release and
the commands; a flag doesn't fail the format. A bound alias counts as the commands it runs, read
from the game's alias list, aliases inside it 8 deep (#1360); where that list isn't found (Linux
until #1365) only the bind's own commands count.

*Values by place* (#1339). A Settings row's value by place changes the row without the player
touching it, so each demo file lists, at its start, every value by place holding then, set
before the recording began included, and then each one the client starts or takes back by
itself: the setting, the value it now acts on, the place (or none, the row's own value back) and
what made it (`map <map> loaded`, `level <map> started`, `level ended`, `mode changed to run`).
The report prints them as `by place:` at the start and `automatic by place:` after it, so a
verifier tells them from the player's own changes (`0x02`, `0x23`, `0x27` at the same tick
follow from it). A change while the demo doesn't take data (a load) goes in at the next file's
start. The crosshair and portal indicator stay fixed while a map is loaded (#1012).

*Modpacks* (#1013). Every file lists the modpacks mounted at its start and the whole list again
at the tick what is mounted changes (a modpack switched on or off, reloaded with other files,
or moved). A modpack's manifest hash is the BLAKE3 hash of its manifest's
lines, `<path> <file BLAKE3 hash as lowercase hex>\n` for each of its files in path order (a split
VPK's directory file and each of its archives are files of their own)
(`modpacks/modpack_approval.h`); it is the value the moderators' approved list is checked by, and
`p2sr_modpacks` prints it for each mounted modpack. A modpack whose VPKs are all among the community's verified ones
(by CRC-32 of the whole file, as SAR has it, #2404) is approved too. A modpack that is on a
list or supplies nothing but textures on the rules' allowed list (#1338) leaves the badge alone; any other
mounted in Run mode stays mounted and shows in the badge (`0x25`) as unverified (#1455), and the run still counts.
The badge goes by what is mounted now: a modpack switched off during a run leaves it, while the demo
keeps both lists. The rules' 50 MB cap on custom content isn't checked.

*Packs and scripts in the game's own folders.* A pack in `portal2_dlc3` or a later one, or a `.nut`
script anywhere in the game's folders, is the game's to load. Neither the badge nor the pre-run
check names it. Every demo lists these files with their checksums, and that list is where a
verifier sees them.

*The game's files and VPKs* (#2204). Each file lists what the game looks in (`0x50`), as its file
system says it, so a pack that is there and one that is in use are told apart. The client then goes
through every folder in that list, and every `portal2*` and `update` folder of the game that isn't in
it, links to folders followed once. `p2sr_demo_verify` sums it up as `game files`:

| Game files | Means |
|---|---|
| complete | every folder was listed, every file below has a checksum, every VPK is one of the game's own or listed whole |
| incomplete | the client was through, but the `0x52` and `0x53` name something it couldn't read or list |
| unfinished | the demo closed before the client was through |
| not recorded | the demo is of a client from before it |

- *Which files.* Every `.nut`, everything in `scripts/talker`, the directory files of the game's own
  VPKs, and every VPK in `portal2_dlc3` or a later one: their CRC-32 is in `0x0C`. Not looked at:
  maps outside a VPK and what is packed into them, the numbered files of the game's own VPKs, and any
  other file (configs, sounds, materials).
- *Names.* A path in the game folder is written from there (`portal2/scripts/a.nut`), one in the
  client's own data as `client/...`, and any other folder is `outside <n>`, the n-th of the list
  with the folders first. Where the player keeps the game is never in a demo.
- *A VPK's entries.* The CRC-32s are the ones its directory gives. The client doesn't check the files
  in the pack against them. The BLAKE3 is of the directory file. A demo lists up to 32,768 entries:
  past that a VPK says `INCOMPLETE`, and one whose directory is damaged `MALFORMED`.
- *When.* The client looks as the game starts, and again when the list of mounts is another at a
  map's load, a demo file's start or a change of modpacks. A file changed on disk in between shows at
  the next look. All of it is on a thread of its own.

*The game's own VPKs* (`demos/stock_archives.h`). A demo names one of these four by the BLAKE3 of its
directory file and doesn't list its entries. They are Steam's: the SHA-1 of each is in the manifests
8786616599162249757 (build 27196539) and 9044256803759256265 of depot 621. To check one, let Steam verify
the game's files, or download that depot, and hash the file.

| File | Bytes | Entries | CRC-32 | BLAKE3 of the directory file | SHA-1 |
|---|---|---|---|---|---|
| `portal2/pak01_dir.vpk` | 3817845 | 29657 | `c1c29bcf` | `2de964a17a38d63464576c207b3b37c4f1d6f285d19bfd12b8583121adf30d21` | `aadf5ba63ff8229a53e6a5f985dbc06617eb0d19` |
| `portal2_dlc1/pak01_dir.vpk` | 89696 | 449 | `b3e1986d` | `89087377293b65a85889e8ac1e975d73cfb619ccf8eaf17922fa67a7d2363438` | `064154e281a2078ccc97eb1cc4d2c5ec22d07eaf` |
| `portal2_dlc2/pak01_dir.vpk` | 168561 | 1206 | `f06dbd3e` | `181007dca158984e3cdc003138d6d7c2206cbfd8cec0688b1b42b087b650d5b1` | `0421837759955067e45394355fe7db5ffbad9805` |
| `update/pak01_dir.vpk` | 158226 | 18 | `8afbb9e1` | `f9a967c46697ba441e93939b558c631a030b8c74d45c3d3bd67aaa8214220fa3` | `3fcc2618397df01a3a4aeb9dcbf37c9b80f2d5ab` |

*Scripts* (#2204). A `0x56` is a text the game gave one of its script machines to compile, before it
was: what went in, not that it compiled or ran. So a script that is swapped and swapped back on disk
shows by its hash. The server has a machine for each level it loads (`server 3`) and the client one of
its own (`client 4`), each with a number that no other in the session has. `loading` ends as the level
of the machine starts. A demo starts with every text its machines had before
it, in their order, each after its moment. One that a machine gets again is there again, so a script
that goes back to what it was shows in the order.

- *Names* are the game's own: a script's file without its folder (`glados.nut`), or what ran a line of text
  (`InputRunScript`, an entity). Some texts have none, such as one from the console.
- *Without a hash*: an empty text, one over 8 MB, and one that comes while more than 8 MB wait for the
  worker. A machine has up to 4,096; what comes after is counted in a `0x2D` (`script messages`),
  also when the machine is gone before the next file.
- *Not seen*: the few lines the machine runs itself as it starts, which are part of `vscript.dll`, and
  what a script does with the texts it was given.
- *`scripts: NOT OBSERVED`* means the client couldn't reach the compiler ([re/vscript.md](re/vscript.md)).
  The rest of the demo is as good as any.

*Gameplay* (#2200). What happened in the level, by the server on the player's own computer, whether or
not a trigger set, a rule or a timer runs. `<who>` is the player in the server's slot 0 (alone the only one,
in coop the host), the one in slot 1, or no player.

- *Entity inputs* (`0x61`) are what the game sent to an entity, before the entity acted: that one is there
  doesn't say that it worked. An input is set off by the entity that started its chain of outputs: a player,
  another entity (a cube on a button) or the level itself. A text of 255 bytes is the start of a longer one
  (`[cut here]`). In the flags, the low four bits are the parameter's kind (0 none, 1 text, 2 a value without
  a text, 3 left out) and the high four who set it off (0 unknown, 1 the level, 2 another entity, 3 slot 0,
  4 slot 1). What `point_clientcommand`, `point_servercommand` and `point_broadcastclientcommand` get is a
  console command, so it is left out. In Finale 4 the shot at the moon is `@glados` getting `RunScriptCode` with
  `BBPortalPlaced()`, right before the timer's `finish`.
- *The inputs of a level's load* are in a demo whose recording comes from the level before it. One that starts
  in the level has them from the moment the file takes data on, which is after the map's first ones.
- *Portals* (`0x62`) are looked at once a tick, after it. A shot that opens none leaves nothing. `gone` has the
  last place of one that fizzled or that the map closed. `blue` is a pair's first portal and
  `orange` its second, whatever colours a coop player has. One that moves with its surface is told in every
  tick that it moved in; a jump by a map's or a script's input looks the same
  (`moved without a shot`), and so does the input (`0x61`). Coordinates have every digit of the game's own numbers.
- *Crouch fly* (`0x63`): `active already` and `not active` say how it was as the file started or the player came
  in; `acquired` and `lost` are changes the client saw. `unknown`: there is no player, or it can't be read.
  It is the glitch in the game's own count of funnels; the setup that a chapter 9 run may start with is another
  thing and isn't here.
- *Who finished* (`0x64`) is the player whose touch of the end flags ended the run, so the last one in coop.
  `the client saw the end flags` is the surest. `the game's result message` and `the partner's client said so`
  don't name a player. `worked out from the level's exit` is for the chambers without flags. A guest can have two:
  what the partner's client said, then the flags as it saw them.
- *Entity serials* (`0x65`) are those a player asked for in practice mode. What the protection against
  EHM changes isn't one, and a request that waits or was called off has no message.
- *A guest* doesn't see the server: its demo says `not seen` for the first three, and still has the finish. The
  host's demo has it all. No `0x60` at all means an older client: `gameplay: not recorded`.

*Commands and input* (#2203). What the player and the client did, from before the recording on: the
console's commands, the custom actions, the values by place, and each change of the mode and the rows.

- *Where it begins.* A level's history begins as the level before it ends, or with the last frame in the menu, so
  it has the whole load, the sign-on and all that was done in the level before the recording. `0x80` says which, when, and which
  buttons were down. What was done before that is of another level and isn't in the demo. A recording
  that starts later in the same level gets the same history again, up to its own start. The first 256 `input` and the
  first 256 `action` messages of a level are kept, and `0x80` has the number and the time of the rest, which makes the event history INCOMPLETE (#2249). A recording's further files have
  no `0x80`: what came between two of them waits as everything else does.
- *Order.* What is of before the file has a `0x34` with its moment, prints as `held, <moment>` and stands before what
  the file starts with. So a value that was changed for the setup and put back is there as two commands, and
  the file's own variables say what it was in the end.
- *A command's source* is what the client knows of who asked: `key <key>` (the key went down or up in this
  frame and its bind runs this command, straight or by an alias), `the client`, `the client's console`, `custom action <n>`,
  `the client's release for key <key>` (the game lets go of a bind's first button only), `a value by place`, or
  `the game's console, a script or the game`, which look the same to the client. An alias isn't listed, the
  commands it runs are.
- *A command's result:* `asked`: it ran, and the client doesn't know what it did. `applied, now <value>`: the variable has
  the value it was given. `asked, and is <value>`: it has another one. `blocked (<why>)`: the game refused it.
  `unknown (sent to the host)`: a coop guest's, which the host's game decides.
- *How much of a command.* What follows the name is there for gameplay commands only: cheats, the
  run rules' settings, the Action commands, a key that switches a feature's row or a gameplay option, the options the client itself changes, saves, loads, maps, restarts, portals and coop
  (`demos/recorded_commands.cpp` has the list). Any other has `[the rest left out]`, and so has one whose
  rest looks like a path, an address or another command, and a `script` command, which is free text. More than 160 bytes are cut (`[cut here]`). Never there, not even by name: chat, `connect`,
  passwords, `rcon` and the like, what the game itself keeps out of demos (`FCVAR_DONTRECORD`, `FCVAR_PROTECTED`),
  and a line whose first word is no command.
- *A custom action* (`0x83`) comes with its steps as they were when it ran, so a later edit doesn't matter. `asked for` is
  what the client sent, `refused` a row that didn't take it, `now` a client row's value after it. An option of the game's is
  a command, and the `0x81` after it says what became of it. The action's name is the player's own and isn't there.
- *A custom action that could run* (`0x83`, `can run`) works where the player is and has a step that matters for a run. It is
  there at a file's start, and again when its place or an edit changes what it does: `can't run here any more` ends it. Any
  other steps are only counted. `by key` is a key of the action's own; a normal bind to one is told as it is pressed.
- *A key that could change a setting* (`0x37 setting_binds`) is there before it is pressed: `toggle` switches the row, `hold_on`
  and `hold_off` hold it while the key is down, `switch` goes between a number's two values, and `hold_second` and
  `hold_first` hold one of them and leave the other. It changes with the bind, also while the key is held; what is held then is in
  `0x81` and `0x84`, and the setting's own value says what counts. A key without a gameplay setting (`demos/recorded_commands.cpp`)
  isn't there, nor one that gets to it through an alias. Custom actions have their own (`0x83`).
- *Buttons.* A press or release is the command `+attack <key code>` or `-attack <key code>`; of a bind with several, only the
  last one has the code. As a key with several goes up, the game lets go of the first and presses the others once more, and
  the client's releases follow. A bind that changes while its key is
  down leaves the first button held, as in the game. `0x84` at a file's end shows that. When a recording stops
  before its next file, a release in between is in no demo: the last file's `0x84` has the button.
  Keys that a menu, the console or a chat box takes run nothing and aren't written. More than 32 key events between two frames
  are counted as `input` messages lost (`too many keys at once`).
- *During a load* the console runs nothing until its turn comes, so a key pressed then has the moment its command ran.
- *Next to the demo's own console commands:* the game writes each command that ran while it records as a frame of its own
  (`dem_consolecmd`), without a source or a result. The same commands are there as `0x81`, less the private ones.
- No `0x82` at all means an older client: `commands: not recorded`.

*Next to SourceAutoRecord*, which writes a CRC-32 of the same files: a demo also names what it couldn't
read, what is mounted and in which order, the entries of a VPK that isn't the game's, and the scripts'
own texts. It doesn't name scripts that lie loose next to the game's folders, in none of them.

*Content mods* (#1758). Every file lists the loaded content mods and the HUD elements of theirs that
show, and the elements again at the tick they move, hide, show or another layout takes over. An
element's place is where its anchor point is on the screen, as fractions of it (`top_left at 0.4200
0.0300`). The hash covers every file in the mod's folder, read once as the mod loads, and the UI
draws those bytes (`src/mods/content_files.h`); it is what the approved list goes by
(`src/mods/approved_content_mods.cpp`). One that isn't approved shows in the badge (`0x25`) as
unverified, and the run still counts. `none` means the client looked and there were none; a demo of
an older client has no `0x2E` at all, and the report says `content mods: not recorded`.

*Files.* A recording that goes through level changes is one file per level: the engine closes
`<name>.dem` at the next level's sign-on and opens `<name>_2.dem` and so on at its full update
(`docs/re/engine_events.md`). Each file gets its own record and snapshot.

*Signature.* Once the engine has closed a file (its stop, a disconnect, a level change, the client
unloading or the game quitting), exactly one `0x16` PLUGIN_SIGNATURE frame is appended after its
stop: custom data at tick -1, slot 0, callback 0, a cursor of eight `0xFF`, `0x16`, the format's
version (1), u8 count and the summary (every library the file saw, in the record's entry layout),
u32 CRC-32 of the client's binaries, then a 64-byte Ed25519 signature over every byte of the file
before it: the demo and the block up to the signature. One changed byte anywhere fails it. The
client's own demos are signed before Demos moves them. A player's `record` file is signed where the
engine wrote it, usually the game folder: the one place the client writes into that folder, and
only into the player's own demo.

*Checking a demo* (`tools/demo_validator`, the moderators' steps): the frames read to the stop;
exactly one PLUGIN_SIGNATURE follows and nothing else; its signature holds under the release key
(`--allow-development` accepts the development key); with `--approved <list>` every summary hash is
on the list; a library listed without its hash makes it say **Library verification incomplete** and
list each such file with its reason, apart from the signature's result: that alone neither fails the
signature nor the demo, the verifier decides; every record's entries are in the summary; every PLUGIN_DATA comes from a name the
record in effect lists as registered; nothing on another callback (the engine's own table of
callback names, on -1, aside), at a negative tick or in SAR's older layout. `--report` also prints every client message with its tick, as `p2sr_demo_verify`
does. The Demos screen's Signature and Plugins rows and `p2sr_demo_verify` show the same
result. The Signature row says one of:

| Says | Means |
|---|---|
| valid (release build) | signed with the release key, unchanged since |
| development build | signed with the development key (a local or PR build): never counts as signed |
| missing | no signature: recorded before #1018's format, or not by the client |
| invalid (edited after signing) | the file changed after it was signed, or its block is malformed |

The release key ships inside the binary, so this stops casual editing, not a determined attacker
who digs the key out: the same limit SourceAutoRecord's signature has (docs/releasing.md).

## Verifier notes on p2boost's fixes

| Note | Reproduced? | Numbers | Applied |
|---|---|---|---|
| `frame_limiter` changes the timescale by about 0.2% | Yes, larger here | +2.1% and +3.3% at `fps_max 300` (1838 and 1860 ticks in 30 s) | Fixed: game time = wall time (1800 to 1802 ticks) |
| `vgui_shadow_skip` is safe in the lobby only | Not disproved: it acted only in the hub anyway | 21144 skips in the hub, 0 in `sp_a1_intro3` | Restricted to `mp_coop_lobby_2` and `mp_coop_lobby_3` |
| `shadow_depth_fps` at a very low value can matter | Yes | at 1, a shadow can be 60 ticks old; at 30, 2 ticks | Run mode: 1 to 29 count as off |
| `shadow_cull` is unsafe through portals for about 0.6% | Gain not reproduced | 0 lights culled in the hub and in `sp_a1_intro3` | Removed |
| `vgui_screen_fps` changes colors and timing on screen | Yes, by construction | orange and blue art drawn yellow and cyan; content at N FPS | Removed |

**Why the frame limiter changed game time.** `CEngine::Frame` gives the host frame the same float
it compares with `fps_max`. p2boost's carry left the overshoot in that float, so the next frame
simulated it again, and game time ran ahead by the overshoot. That happens on every frame that
reaches the cap, so the effect grows with how often the game hits `fps_max`. The fix keeps the
carry for the deadline (each frame is due one interval after the previous one was due, and a frame
more than 10% late restarts the schedule, so no catch-up frames) and passes the host frame the
real time since the previous frame, as the stock engine does ([re/fixes.md](re/fixes.md#the-host-frames-call)).
`tests/test_frame_limiter.cpp` (`fixes_frame_limiter_game_time`) simulates 10 s at 300 fps and checks
game time against real time within 1 ms.

**Input timing.** The game samples input once per frame and builds one command per tick. With the
fixed limiter the frame rate stays under `fps_max` (272 and 281 FPS against a cap of 300), so input
is sampled no more often than a player who sets that `fps_max`, which R-cmd allows up to 999.

## Every row

Status: **allowed** (counts in runs, badge unchanged), **pending** (`pending_approval`: works in
runs, the badge says "fixes not verified"), **practice** (`practice_only`: off in Run mode),
**removed** (taken out of the client in #580; the row stays here as the record).

"Baseline" means the row was on at its default in every timescale and physics stretch, so the
numbers above include it: game time = wall time within the noise and identical jumps.

### Client

| Row | Rule | Risk | How measured | Result | Status |
|---|---|---|---|---|---|
| `cm_timer` | R-time, R-hud (`sar_speedrun_*`) | a time other than the game's | baseline; `test_timer.cpp`, `tests/game/cm_finish.ps1`; stamp test: finish at 30 ticks | reads game ticks, changes none | allowed |
| `autosplitter` | R-time | none to the game; splits only | baseline; `test_fullgame.cpp`, `tests/game/fullgame.cfg` | reads map changes | allowed |
| `load_removal` | R-time | a run time other than demo time | `tests/game/fullgame_demos.ps1` (timer ticks = demo ticks) | counts the demos' ticks | allowed |
| `triggers` | R-cmd (`sar_mtrigger_legacy_*`) | none; zones only split | baseline; `test_triggers.cpp` | split only | allowed |
| `auto_demos` | R-proof, R-cmd (`sar_autorecord`) | none | stamp test (demo recorded and signed) | records | allowed |
| `hud` | R-hud (`sar_hud_*` 0 to 2 decimals) | information the game doesn't give | baseline; elements match SAR HUDs; `readout_run_mode` unit test | Run mode shows position, angles and velocity at most 2 decimals, as the rules allow; Practice up to 9 (#596, #1631) | allowed |
| `pb_ghost` | R-cmd (`ghost_*`) | none; drawn only | `test_ghost.cpp`, `tests/game/ghost.cfg` | drawn, never collides | allowed |
| `auto_restart` | R-script | an automated restart | `test_restart.cpp` | ends an attempt that is behind PB; nothing it ends can be submitted | allowed |
| `coop_link` | R-coop | network effect on the game | `test_coop.cpp`, `tests/game/coop_link.cfg` | a handful of sync lines per attempt over the game's connection, nothing per frame, nothing to a stock partner; no loss or lag | allowed |
| `leaderboards` | none | none in a run | `test_leaderboard.cpp` | menu only | allowed |
| `settings_screen` | none | none | `test_menus.cpp` | menu only | allowed |
| `hold_fov` | R-cmd (`cl_fov` 45 to 140) | a FOV outside the range | `tests/game/fov.cfg`; menu range 45 to 140 | keeps the player's allowed value through loads | allowed |
| `hold_viewmodel_fov` | R-cmd (`sar_force_viewmodel_fov`) | none; the gun model only | `tests/game/viewmodel_fov.cfg` | as SAR | allowed |
| `hide_coop_score` | R-cmd (`sar_disable_coop_score_hud`) | none | `tests/game/coop_hud.cfg` | as SAR | allowed |
| `hide_sar_chat` | none | none; chat display only | `tests/game/coop_hud.cfg` | messages still arrive | allowed |
| `keep_guest_settings` | R-coop | none; the host hears its partner's settings after many levels, as in the first ones | `test_coop_fixes.cpp`, `tests/game/coop_many_loads_host.cfg` | writes one counter of the host's server at a level's start; no message more or less | allowed |
| `leave_without_partner` | R-coop | none; a host whose partner is gone is back in the coop lobby after some seconds, where the run can go on | `test_coop_fixes.cpp`, `tests/game/coop_partner_back.ps1` | types the `disconnect` the host's server sends and the engine refuses; the connection of a partner who left the session is given up after 4 seconds of silence instead of 65; one question to the engine a frame, while hosting | allowed |
| `pace_taunt_accepts` | R-coop | none | `test_coop_fixes.cpp` | the accept of a partner's taunt goes out every two ticks instead of in every frame; the first one as early as before | allowed |
| `chat_takeover` | none | none; chat display only | `test_chat.cpp`, `tests/game/chat.cfg` | the client's chat feed and box in place of the game's; a message goes out as the game's own `say` | allowed |
| `ugc_download_guard` | R-cmd (`sar_workshop_*` banned) | none; pauses background downloads, plays no workshop map | `tests/game/ugc_download.cfg` | no gameplay effect | allowed |
| the client's DXVK (no row; always) | R-ext, R-asset (no edited binaries) | rendering differences | `tests/game/bundled_dxvk.ps1`; the game's own DXVK file is not touched | loaded from the client's folder at start | allowed (maintainer, 2026-12-04) |
| `modpacks` | R-asset (modpacks are curated) | uncurated assets | `test_modpacks.cpp`, `tests/game/modpacks.ps1`, `tests/game/modpacks_run_mode.cfg`, `tests/game/modpacks_demo.ps1` | any mounts in both modes, except that one with a `.phy` file isn't mounted in Run mode (#1455); in Run mode one not on the moderators' approved list (by content) and not of allowed textures only (`.vtf` at a path on rules.portal2.sr/textures) makes the badge unverified, the run still counts (#1013, #1338, #1455); the moderators approved the loader as it is (#1455), and the community's verified packs are on the list (#2404) | allowed; each pack still checked |
| `stock_cm_timer` | R-time | none | `tests/game/stock_cm_timer.cfg` | the game's own panel | allowed |
| `no_weapon_sway` | R-cmd (`sar_disable_weapon_sway`, allowed) | none; the gun model only | `tests/game/viewmodel.cfg` | as SAR | allowed (maintainer, 2026-12-03) |
| `no_viewmodel_shadow` | R-gfx | none; the gun model only | `tests/game/viewmodel.cfg` | the gun receives no shadows | allowed (maintainer, 2026-12-05) |
| `fix_viewmodel` | R-misc | a gun the level didn't give | `tests/game/viewmodel.cfg` | restores the gun the spawn gives, only when it is missing at level start | allowed |
| `send_heavy_entities` | R-coop | network advantage | `tests/game/server_fixes.cfg` | sends the same entities sooner; no loss or lag added | allowed |
| `keep_funnel_beams` | none | none; stops a crash of the stock game after a loaded save | `test_server_fixes.cpp`, `tests/game/funnel_beams.cfg` | sends a funnel's beam all the time, as a fresh map does; nothing moves or counts differently | allowed |
| `keep_steam_logon` | R-coop | none | `tests/game/server_fixes.cfg` | keeps the partner connected; one whom Steam reports as not logged on is still dropped, as the moderators asked | allowed (2026-12-11) |
| `prevent_ehm` | R-misc (`sar_prevent_ehm` recommended) | none | `test_server_fixes.cpp` | as SAR | allowed (maintainer, 2026-12-03) |
| `no_focus_sleep` | R-cmd (`sar_disable_no_focus_sleep`) | none | `tests/game/no_focus_sleep.cfg` | as SAR | allowed (off by default since #1180) |
| `frametime_uncap` | R-misc (tickrate) | none; undoes the stock 1 ms floor above 1000 fps | `tests/game/frametime_uncap.cfg` (#579): off 1.88 × real time, on 658 to 660 ticks in 10.97 s | game time = wall time | allowed |
| `coop_spawn_fix` | R-coop | coop timing: orange's respawn and drop change ticks | `test_server_fixes.cpp` (respawn on server tick + 6, one command per tick, 71-tick drop), `tests/game/coop_spawn.cfg` (#624), the PR's hand test with a partner | the same respawn and drop every attempt, not faster | allowed (maintainer, 2026-12-03) |
| `crosshair_pixels` | R-hud | none; the crosshair's drawn size only | `test_visual_fixes.cpp`, `tests/game/crosshair_pixels.cfg` (#773, #1484) | the game's crosshair, and a crosshair picture, drawn the chosen number of pixels across (21 is stock), in 1080p pixels with Scale with resolution | allowed |
| `crosshair`, `portal_indicator` | R-hud | none; draws the crosshair and portal indicator only, from the game's own state, or hides the game's own, as its `crosshair` and `hud_quickinfo` variables can | `test_crosshair.cpp`, `test_visual_fixes.cpp`, `tests/game/custom_crosshair.cfg`, `tests/game/custom_quickhud.cfg` (#774), `tests/game/crosshair_pictures.cfg` (#781) | the crosshair and portal indicator the game's own way (the default), in the player's style, or not at all | allowed |
| `dialogue_mute` | R-cmd (srconfigs' `snd_setmixer <group>VO vol 0.01` and `snd_disable_mixer_duck 1`) | a scene or trigger that waits on a voice line changes | `test_mixer_mute.cpp`, `test_fixes.cpp`, `tests/game/dialogue_mute.cfg` (#1060): sp_a1_intro1's two announcer scenes start and end at the same times with the row off and on | the lines play on at volume 0 and only voice ducking stops; srconfigs' route plays them at 1% and stops every duck and layer, so the effect isn't the same | allowed (maintainer, 2026-12-14) |
| `viewsnaps` | R-cmd (`sensitivity` and `m_yaw` non-NaN, `m_customaccel` and `m_rawinput` any, `sar_dpi_scale` any: all Functional), R-misc (scripting: one key press, Functional values only, no delay, no Action command) | a snap that moves the view by itself; a load that arms in a fullgame run; values left changed | `test_viewsnaps.cpp` (every srconfigs snap lands within 0.0001°, values finite, kept values exact, the auto divider per axis, the divider the same however reads split the hand), `tests/game/viewsnaps.ps1` (#1286) | a key sets sensitivity, `m_yaw`, `m_customaccel 0`, `m_rawinput 1` and the raw mouse read's count divider, which does what a mouse DPI change does, X and Y apart (see "Viewsnaps" below); the client never sets the view, `setang` or `+left`/`+right`; a load arms only in challenge mode, and only with *Arm when the map loads* on and a key for *Arm next snap*; Reset mouse and a crash put the values back as their own text | allowed (#1396: the divider is held to a mouse DPI change; verifiers haven't ruled on a per-axis one) |
| `no_minor_angle_decay`, `no_small_angle_decay` | R-cmd (`sar_patch_minor_angle_decay` and `sar_patch_small_angle_decay`, Functional, any value; the banned `sar_patch_major_angle_decay` has no counterpart here) | a view that holds still where the game lets it drift | `tests/game/angle_decay.cfg`: the game's own mouse code, 18000 passes per view (60 s at 300 fps) | at 60 degrees of pitch the game drifts by 0.000206 degrees, with the first row by 0.000008, with the second not at all; the second leaves a pitch under 15 degrees as it is (docs/re/angle_decay.md) | allowed (maintainer, 2026-12-17) |
| `load_delay` | R-cmd (`sar_load_delay`, Functional, any value) | a wait that changes where a map's clocks are when the players start (what runners use it for) | `tests/game/load_delay.cfg` (#1460): 2000 ms gives one 2050 ms frame gap at the load's end; in split screen the ball's cycle in Bridge Testing stays where it was relative to the start | as SAR: the same sleep at the same point of the load (docs/re/engine_events.md) | allowed |
| `ss_fullscreen_active` | R-hud | none; shows less (only the controlled robot), the other still plays | `test_visual_fixes.cpp`, `tests/game/splitscreen_fullscreen.cfg` (#772) | split screen shows the controlled robot full screen | allowed |

`coop_spawn_fix` and run status. Stock, orange's respawn follows orange's own clock, 0 to 8
ticks ahead of the server, and its 71-tick drop takes 68 to 74 server ticks depending on how its
commands arrive. The fix puts both on the host's server clock: the respawn always 6 ticks ahead
of the server, and the drop always 71 ticks. That is inside the stock range for both, so it
removes connection luck without making any attempt faster than a good stock one. The 6 is the
lead at which 2.267 is the fastest time that can still read 2.467 on an mtrigger. The
full-update hold only stops the game, with nothing counted. The player's timer counts server
ticks and keeps nothing across the pause, so a reset during the hold times the new attempt from
its own start (`test_timer.cpp`, "timer coop pause"). It only acts when the partner's client
follows. With a stock or SAR partner the host changes nothing. Hence allowed, as the maintainer
asked.

### Practice

| Row | Rule | Risk | How measured | Result | Status |
|---|---|---|---|---|---|
| `savestates` | R-cmd (`sar_teleport` banned) | moves the player | `tests/game/run_mode.cfg`; stamp test: "1 off" | off in Run mode; a game started with instant savestates is never legal, whatever the mode | practice |
| `teleports` | R-cmd (`sar_teleport` banned) | moves the player | as above | off in Run mode | practice |
| `noclip` | R-cmd | changes movement | as above; `tests/game/console_binds.cfg` with cheats on | off in Run mode, the game's own command too | practice |
| `timescale` | R-misc (tickrate) | changes game speed | as above | off in Run mode | practice |
| `trigger_view` | R-hud (`sar_hud_trace` and similar banned) | shows hidden triggers | as above | off in Run mode | practice |
| `trigger_editor` | R-hud | shows hidden triggers | as above | off in Run mode | practice |
| `custom_ehm` | R-cmd (`sar_ent_slot_serial` banned), R-pre | sets up EHM | as above | off in Run mode | practice |
| `route_line` | none settles it | shows more of the way ahead than a ghost does | `test_route_line.cpp`, `tests/game/route_line.cfg` | off in Run mode (maintainer) | practice |
| `instant_restart` | R-cmd | skips the wait and the load at a level's start | `test_instant_restart.cpp`, `tests/game/instant_restart.ps1` (coop maps too, `-Partner` for a recorded partner) | off in Run mode | practice |
| `button_stick` | R-cmd (`ent_fire`) | presses and releases a floor button for the player in split screen | `test_button_stick.cpp`, `tests/game/button_stick.cfg` | off in Run mode | practice |
| `takeover` | R-script, R-cmd | plays a run's demo as the player, then hands over its place, speed and portals | `test_takeover.cpp`, `tests/game/takeover.ps1`, `tests/game/takeover_retry.ps1`, `tests/game/takeover_coop.ps1`, `tests/game/takeover_menu.ps1` | off in Run mode | practice |
| `recorded_partner` | R-script | drives the other robot from a demo, places it and keeps it from being hurt | `test_partner_*.cpp`, `tests/game/partner_full_runs.ps1` | off in Run mode | practice |
| `funnel_into_portals` | R-cmd (`sv_player_funnel_into_portals`) | off changes how the player enters a portal | `test_game_options.cpp` ("funnel in challenge mode runs"): the row's lock, the badge and the stamp ("0 off allowed" in a challenge mode run) | on and locked in a fullgame run, also for a player whose own value is 0 (#2362); a challenge mode run may switch it off (maintainer, #1212) | practice, allowed off in CM runs |

### Performance

| Row | Rule | Risk | How measured | Result | Status |
|---|---|---|---|---|---|
| `frame_limiter` | R-misc (FPS ≤ 1000), R-cmd (`fps_max`) | timescale; input sampling | timescale test; physics test; unit test | was +2.1% and +3.3%; fixed: 1800 to 1802 ticks per 30 s, FPS 272 and 281 at cap 300; with the precise wait (#1168) 1800 ticks at 299.1 fps | allowed (maintainer, 2026-12-03) |
| `low_latency` | R-misc, R-gfx | timescale; input sampling | timescale test (alone and paced 5 ms); physics test (paced); unit tests | 1800 ticks per 30 s in every stretch; the paced jump identical on every tick; only *when* a frame starts moves, never the time it simulates (#1168). With Reflex: 1800 to 1802 ticks per 30 s, the jump identical on every tick (#1177); Reflex On + Boost, with the row on and alone: 1800 and 1802 (#1180) | allowed (#1168, #1177, proof here; on by default; Reflex and Anti-Lag 2 are Video rows, Off by default, #1180) |
| `raw_mouse_thread` | R-misc, R-cmd (`m_rawinput 1`, stock) | mouse movement other than the game's; input read on other frames | unit test `fixes_raw_mouse_equality`; decoder and accumulator tests in `test_os.cpp`; timescale test (#1166: on, off, on; #1169: every row on); on Linux `tests/game/mouse_cost.ps1`, made-up reports with the row off and on (#1165) | every read gives the same x and y as the stock pump would, and nothing is lost or counted twice; game / wall 1.00102, 0.99940 and 0.99945 (#1166); see "Mouse thread" below | allowed (#1169, proof here; on by default) |
| `shadow_cache` | R-gfx | stale shadow receivers | physics test; p2boost's image comparison | identical ticks; rebuilds skipped only when unchanged | allowed (maintainer, 2026-12-03) |
| `multicore` | R-cmd (`mat_queue_mode` is a stock option) | display latency | timescale and physics tests | identical ticks | allowed (maintainer, 2026-12-03) |
| `flashlight_flush` | R-gfx | none; the same draws, cheaper | physics test | identical ticks | allowed (maintainer, 2026-12-03) |
| `xinput_throttle` | R-misc | a controller found up to 1 s late | physics test | identical ticks; only empty slots | allowed (maintainer, 2026-12-03) |
| `occlusion_skip` | R-gfx | something not drawn | physics test | only on maps without occluders, where the pass culls nothing | allowed (maintainer, 2026-12-03) |
| `vgui_shadow_skip` | R-gfx | a screen's shadow missing | shadow test | 21144 skips in the hub; restricted to `mp_coop_lobby_2` and `mp_coop_lobby_3` in every mode | allowed (maintainer, 2026-12-03) |
| `shadow_depth_reuse` | R-gfx | none; the same map, same frame | shadow and physics tests | reuse within one frame only | allowed (maintainer, 2026-12-03) |
| `shadow_cull` | R-gfx | a shadow lost through a portal | shadow test | 0 culls in the hub and `sp_a1_intro3`; p2boost's +0.6% is within noise | removed |
| `partner_view_fps` | R-gfx | the partner's view less current | p2boost's numbers; not measured here (needs coop); `run_minimum` unit test | the controlled view renders every frame; the partner's picture is less than 8.3 ms old at 120, frame start to frame start (`fixes_refresh_pace` test); Run mode: 1 to 29 count as off (#1011) | allowed (maintainer, 2026-12-03) |
| `shadow_depth_fps` | R-gfx | a moving shadow up to 1/N s old | shadow test; stamp test; `run_minimum` and `fixes_refresh_pace` unit tests | Run mode: 1 to 29 count as off (stamp "10 off"); 30 and up act | allowed (maintainer, 2026-12-03) |
| `vgui_screen_fps` | R-gfx | changed colors; screen content at N FPS | p2boost's comparison | already unavailable in the client | removed |
| `frame_queue_depth` | R-gfx | display latency | timescale and physics tests | identical ticks; the display can lag by one frame, never lead; default 1 (#1011) | allowed (maintainer, 2026-12-03) |
| `load_screen_delays` | R-cmd (`ui_loadingscreen_*`, allowed) | ticks during a load | `tests/game/fast_loads.ps1` | same ticks on and off | allowed (maintainer, 2026-12-03) |
| `load_uncap` | R-cmd (`sar_loads_uncap`, allowed) | an `fps_max` left at 0 | `tests/game/load_uncap.ps1` | the player's value returns after every kind of load | allowed (maintainer, 2026-12-03) |
| `wake_workers` | R-ext | ticks during a load or a save | on Linux, the only OS that has it: `tests/game/fast_loads.ps1`; `tests/game/physics.ps1 -Script tests/game/physics_save.cfg` | same ticks on and off for every kind of load; a fall with a save in it is the same on every tick; see "Sleeping worker threads" above | allowed (maintainer's agent, on the maintainer's behalf, 2026-12-24, proof here; on by default) |

### Frontend

| Row | Rule | Risk | How measured | Result | Status |
|---|---|---|---|---|---|
| `hide_stock_menu` | none | none | `tests/game/frontend_trims.cfg` | menu only | allowed |
| `main_menu` | none | none | `test_menus.cpp` | menu only | allowed |
| `pause_menu` | R-time | pause timing | `test_pause.cpp`, `tests/game/pause.cfg` | pauses as the game's menu does | allowed |
| `loading_screen` | R-time | ticks during a load | `tests/game/loading.cfg` | drawn over the load; the load is the game's | allowed |
| `hide_cm_popup` | R-cmd (`sar_disable_challenge_stats_hud`) | coop start out of step | `tests/game/cm_popup.cfg` (single player) | single player as SAR; coop not measured (not needed, #597) | allowed |
| `coop_lobby` | R-coop | none | `test_coop_lobby.cpp`, `tests/game/coop_lobby.cfg` | starts the same maps as the game's lobby | allowed |
| `console` | R-cmd | none; the same commands | `test_console.cpp`, `tests/game/console_pause_parity.ps1` (#1062) | runs what the player types; pauses and unpauses tick for tick as the stock console | allowed |

`console` and paused time on Wakeup (#1062). Opening the client's console in a level pauses
through the stock console's own GameUI activation, and closing it (its key, `toggleconsole`,
Esc or its own close) unpauses through the stock `HideGameUI`, so a pause lands on the same
tick with either console; tricks that depend on it, such as Betsrighter in `sp_a1_wakeup`,
behave the same. The parity script compares the two per frame. The single player timer adds every
pause on `sp_a1_wakeup` and none elsewhere (`test_fullgame_categories.cpp`, "fullgame wakeup pause").
This is an approximation. [Pause abuse](https://rules.portal2.sr/#pause-abuse) depends on how the
pause helped the run. Where allowed, [time those pauses](https://rules.portal2.sr/#timing) even on
other maps. Check the video for pauses to add or remove. The client's log prints
"N paused ticks on sp_a1_wakeup are timed" when Wakeup ends, and `p2sr_status` shows the
run's paused ticks on Wakeup. Each pause's `0x08` record (one per file for a pause that goes over two) says how long it lasted and, from the
timer's own count, whether the timer counted it and how many ticks it added (#1341): one pause
on Wakeup is timed with its ticks, a pause anywhere else is untimed with none. The counted ticks
of every record add up to the run's paused ticks on Wakeup, each pause once, and
`p2sr_demo_verify` / `demo_validator --report` print that sum, so the timer's time is the demo
time plus it (`tests/game/demo_pause_records.ps1`).

### Checking fullgame results

Only a recording requested at level start can align the timer to its first recorded tick.
A later recording cannot discard earlier play. Check that the [required evidence](https://rules.portal2.sr/#proof-standards)
covers the whole run, including the time before any recording restarted.

For [cooperative categories](https://rules.portal2.sr/#categories), the client checks that every
chamber in courses 1–5 was visited for All Main Courses and Solo, and 1–6 for All Courses. The
hub preserves this history. Course 6 can come first. A visit alone cannot prove completion.
Any% permits glitch skips. The timer accepts a gap after a level transition and still flags
an unexplained direct jump within a course. Check the recorded route and commands to determine
how a skip happened, especially if the transition event was unavailable. A counted time alone
does not establish eligibility.

### Settings without a row of their own

These settings of the client's pages aren't in the feature table. Each sets something the game has.

| Setting | Rule | Why it may stay on in a run |
|---|---|---|
| Render scale (`mat_viewportscale`), Intensity (`p2sr_intensity`) and Brightness | R-gfx | any value: they only change how the finished picture is drawn (maintainer, 2026-12-08) |
| Fullbright (`mat_ambient_light_r`, `_g` and `_b`) | R-cmd (Non-functional, any value) | as srconfigs sets it (maintainer, 2026-12-12) |
| Slow walk and its speed (`cl_forwardspeed`, `cl_backspeed`, `cl_sidespeed`) | R-cmd (Functional, 0 to 175) | the speed stops at 175, the game's own; the rules check above covers the cvars (maintainer, 2026-12-12) |
| Always show partner's view (`+remote_view`) | R-cmd (Non-functional) | the game's own picture of the partner's view, kept open (maintainer, 2026-12-09) |
| Key binds and custom actions | R-script | up to one Action command per press or release is the player's to keep to; the badge doesn't check it, each demo lists every press that ran one (see *Key presses and releases*) |

### What a demo says of each feature

One line for each field of #2199: the record that proves it, and what it looks like. A `0x37` state begins with a word
for what the feature is doing now. `off`: the player has it off. `blocked`: it is on, and Run mode or the level keeps it
off. `unavailable`: this game can't have it. `unknown`: it is the coop host's, and a guest can't see it. Then come the
values that change what it does. Asking for 90 of them took 26.5 microseconds a tick, only while a demo records.

| Field | Name | Record | Example |
|---|---|---|---|
| F1 | `cm_timer` | `0x24`, `0x23 cm_timer` | `start …`, `finish …` |
| F2 | `autosplitter` | `0x37 autosplitter` | `timing category=sp start=vault began=save splits=chapters host_run=off`: the start the player chose, then how the level that the run began in really did, `new_level`, `save` or `transition` (`unknown` for a guest) |
| F3 | `load_removal` | `0x37 load_removal` | `unknown clock_owner=host` |
| F4 | `triggers` | `0x37 triggers` | `matching set=user digest=7c4f0a9be2d51386` |
| F5 | `auto_demos` | `0x23 auto_demos`, `0x2D`, `0x34`, `0x35` | `1 active allowed`; `level over` |
| F7 | `pb_ghost` | `0x37 pb_ghost` | `drawn source=world_record robot=none run_ticks=573 as=figure` |
| F8 | `auto_restart` | `0x37 auto_restart` | `armed margin_ticks=30` |
| F11 | `savestates` | `0x37 savestates`, `0x30` | `blocked ready=on guest_allowed=on asked_host=off` |
| F12 | `teleports` | `0x37 teleports`, `0x37 coop_peer` | `on guest_allowed=on` |
| F13 | `noclip` | `0x37 noclip` | `on flying=on` |
| F14 | `timescale` | `0x37 timescale`, `0x02 host_timescale` | `on`; `0.5` |
| F15 | `trigger_view` | `0x37 trigger_view` | `on scope=every_trigger drawn=on editing=off previewing=off` |
| F18 | `frame_limiter` | `0x37 frame_limiter`, `0x41` | `precise carry=on` |
| F19 | `shadow_cache` | `0x37 shadow_cache` | `on stable_order=on` |
| F20 | `multicore` | `0x37 multicore` | `enforcing queue_mode=2 own_queue_mode=-1` |
| F21 | `flashlight_flush` | `0x23 flashlight_flush` | `1 active allowed` |
| F22 | `xinput_throttle` | `0x23 xinput_throttle` | `1 active allowed` |
| F23 | `occlusion_skip` | `0x37 occlusion_skip` | `held_for_map` |
| F24 | `vgui_shadow_skip` | `0x23 vgui_shadow_skip` | `1 active allowed` |
| F25 | `shadow_depth_reuse` | `0x23 shadow_depth_reuse`, `0x23 shadow_depth_fps` | `1 active allowed`; `60 active allowed` |
| F26 | `partner_view_fps` | `0x37 partner_view_fps` | `on fps=30 remote_view=on split_view=off` |
| F28 | `frame_queue_depth` | `0x37 frame_queue_depth` | `queued frames=1 asked=2`: the last frame went the engine's way, though two are asked for |
| F32 | `pause_menu` | `0x37 pause_menu`, `0x08` | `suppressed open=off game_ui=on client_takes_input=on` |
| F33 | `load_screen_delays` | `0x37 load_screen_delays` | `on last_load=skipped`: all three waits or none |
| F34 | `loading_screen` | `0x37 loading_screen` | `on last_load=client workshop_map_for_two=off` |
| F37 | `hold_fov` | `0x37 hold_fov`, `0x02 cl_fov` | `on copies=2 held=2`; `90`: the game writes it in that many places, and held of them are skipped. `failed`: on, but not all could be. `still_on`: off, but one couldn't be put back. `unknown`: another tool changed the same place later |
| F39 | `hold_viewmodel_fov` | `0x37 hold_viewmodel_fov`, `0x02 cl_viewmodelfov` | `failed copies=2 held=0`; `50`: as F37 |
| F41 | `chat_takeover` | `0x37 chat_takeover` | `client takes_keys=off` |
| F42 | `load_uncap` | `0x37 load_uncap`, `0x02 fps_max` | `ready cap=300 last_for=load lifts=3`; the cap it put back |
| F44 | `dxvk_runtime` | `0x00`, `0x37 dxvk_shaders`, `0x37 vertex_memory` | `dxvk/dxvk_d3d9.dll` and its hash; without it the game's own runs. `client_default track_lifetime=off`: at the start the client asked DXVK to keep the shaders it makes while loading, which saves a slow frame at the first portal. `own_config`: the player's own `DXVK_CONFIG` stands instead, with what it asks for, `on`, `off` or `auto`; `unset`: it doesn't name the setting, and a `dxvk.conf` may; `unclear`: it names it in a way that says nothing certain. `failed`: it couldn't be set. All of it is what was asked for; what DXVK then did isn't known. `made buffers=8`: when this map had loaded, the client made 8 vertex buffers of 4 MB and released them, so that DXVK gets their memory before the run and not in it, which saves a slow frame. `failed`: only so many could be made. `pending`: the render thread hasn't got to it. `unavailable`: the client can't do it here. Whether DXVK then kept the memory isn't known |
| F45 | `modpacks` | `0x37 modpacks`, `0x29`, `0x2A` | `on mounts=2 change_waits=off waits_for_level_end=off waits_for_run=off old_sounds=0` |
| F47 | `no_weapon_sway` | `0x23 no_weapon_sway` | `1 active allowed` |
| F48 | `no_viewmodel_shadow` | `0x23 no_viewmodel_shadow` | `1 active allowed` |
| F49 | `fix_viewmodel` | `0x37 fix_viewmodel` | `restored` |
| F50 | `send_heavy_entities` | `0x37 send_heavy_entities` | `inactive` |
| F52 | `prevent_ehm` | `0x37 prevent_ehm` | `on` |
| F53 | `custom_ehm` | `0x37 custom_ehm`, `0x65` | `blocked` |
| F54 | `no_focus_sleep` | `0x23 no_focus_sleep` | `1 active allowed` |
| F55 | `frametime_uncap` | `0x23 frametime_uncap`, `0x41` | `1 active allowed`; `1 ms floor off` |
| F56 | `coop_spawn_timing` | `0x37 coop_spawn_timing` | `stock_partner` |
| F57 | `ss_fullscreen_active` | `0x37 ss_fullscreen_active` | `fullscreen slot=1` |
| F59 | `crosshair` | `0x37 crosshair`, `0x37 crosshair_pixels`, `0x27`, `0x28` | `custom picture=off scale=1 shown=on`; `resized pixels=24 reference_height=1080 brackets=on` |
| F60 | `portal_indicator` | `0x37 portal_indicator`, `0x27`, `0x28` | `stock pictures=off`; `custom` or `hidden` in place of `stock`, here and for the crosshair |
| F61 | `recorded_partner` | `0x37 recorded_partner` | `controlling robot=orange full_run=off run_over=off` |
| F63 | `funnel_into_portals` | `0x37 funnel_into_portals` | `kept_on game=1`: what the client asks for (`untouched` is the player's own value), then what the game has, `unknown` for a coop guest |
| F64 | `dialogue_mute` | `0x23 dialogue_mute` | `1 active allowed` |
| F65 | `raw_mouse_thread` | `0x37 raw_mouse_thread` | `running` |
| F67 | `viewsnaps` | `0x37 viewsnaps` | `ready route=Crazy_Box digest=51d0c7e4a9b36f28 steps=3 loads_arm=on last_load=no_key`; the player's own route is `own` |
| F68 | `no_minor_angle_decay` | `0x37 no_minor_angle_decay` | `on`; `failed`, `still_on` and `unknown` as F37; `unsupported` on Linux, whose game needs no fix |
| F69 | `no_small_angle_decay` | `0x37 no_small_angle_decay` | `on`; `failed`, `still_on` and `unknown` as F37 |
| F70 | `load_delay` | `0x37 load_delay` | `on ms=500 waited_ms=500` |
| F74 | `fullgame_start` | `0x70`, `0x2C` | `category sp; … start vault …`; the save and its hash |
| F76 | `fullgame_chapter_betsrighter` | `0x37 fullgame_chapter_betsrighter` | `applied chosen=on`: what the player got when the run's first map began, and what is chosen now. `requested` before the spawn; `not_given`: chosen, but no run began with it |
| F77 | `fullgame_chapter_fly` | `0x37 fullgame_chapter_fly` | `failed chosen=on`: the client tried and couldn't; the words are those of F76 |
| F79 | `timer_source` | `0x37 timer_source` | `following chamber=host full_game=own` |
| F80 | `slow_walk` | `0x37 slow_walk` | `on speed=100` |
| F81 | `multi_action_release` | `0x37 multi_action_release`, `0x30` | `on` |
| F82 | `setting_binds` | `0x37 setting_binds`, `0x81`, `0x84` | `ready hold_second=fps_max:60:300 toggle=feature_pb_ghost`; `+p2sr_setting_second fps_max 60 300 17 from key …`: what a key could switch and between what, then what one did and whether it is held |
| F83 | `custom_actions` | `0x37 custom_actions`, `0x83` | `active count=1 actions=4 can_run=2`; `ran, by key f; hold, anywhere: …`; `can run, by key f instead of its bind; hold, only in coop: +duck` |
| F84 | `key_remaps` | `0x37 key_remaps`, `0x83` | `replacing key=MWHEELUP_does_+jump_by_4 overridden=1 left_out=0` |
| F85 | `by_place` | `0x31` | `setting fps_max, 60, in sp_a1_intro3, holding at the start` |
| F88 | `viewsnap_armed` | `0x37 viewsnap_armed` | `by_load step=1 kind=Snap divider_x=40 divider_y=25 auto_divider=on sensitivity=1 yaw=0.022 from_pitch=89 …` |
| F90 | `viewsnap_hint` | `0x37 viewsnap_hint` | `on card=step` |
| F91 | `coop_peer` | `0x37 coop_peer`, `0x37 workshop_coop`, `0x02 ui_lobby_noautostart` | `guest partner=p2sr protocol=9 challenge=on mode_owner=host …`; `client`: a coop workshop map is loaded without the game's own way there and its history |
| F94 | `coop_remote_view` | `0x37 coop_remote_view` | `held` |
| F95 | `coop_demo_hold` | `0x37 coop_demo_hold` | `holding pause_picture_hidden=on` |
| F96 | `coop_progress_reset` | `0x37 coop_progress_reset`, `0x37 coop_run_reset` | `idle own=reset partner=answered failed=off`; `off own=reset partner=no_answer` |
| F97 | `coop_dialogue_reset` | `0x37 coop_dialogue_reset`, `0x37 coop_run_dialogue_reset` | `kept glados_spoken_flags0=cleared glados_spoken_flags1=failed …` |
| F99 | `coop_transition_skip` | `0x37 coop_transition_skip` | `on` |
| F100 | `coop_intro_skip` | `0x37 coop_intro_skip` | `on` |
| F101 | `clear_cheat_mark` | `0x37 clear_cheat_mark`, `0x02 sv_cheats_flagged`, `0x81` | `cleared side=coop_host`; `0`: what the level's start found of the session's cheat mark, whatever the engine's flag is. `clean`: no mark. `not_tried`: a mark, on a level that doesn't clear it. `failed`: it is still there. `unknown`: a guest, or no session to look at. `none`: the level hasn't started |
| F102 | `ss_robot_switch` | `0x37 ss_robot_switch` | `ready controls=orange own=blue cheats_by_it=on` |
| F103 | `cm_start_override` | `0x37 cm_start_override`, `0x37 coop_peer` | `challenge` |
| F105 | `console_pause` | `0x37 console_pause`, `0x08` | `client open=on holds_pause=on` |
| F106 | `fullbright` | `0x37 fullbright` | `on brightness=1` |
| F107 | `display_intensity` | `0x37 display_intensity` | `on multiplier=1.2` |
| F108 | `window_gamma` | `0x37 window_gamma` | `on gamma=1.9 curve=0.9` |
| F109 | `render_scale` | `0x37 render_scale` | `scaled scale=0.5 small_views_fixed=on` |
| F110 | `window_vsync` | `0x37 window_vsync` | `window width=1920 height=1080 mat_vsync=on client_waits=on present_mode=2` (Vulkan's number) |
| F111 | `frame_pacing` | `0x37 frame_pacing`, `0x41` | `reflex low_latency=on forced_ms=0 game_priority=raised present_priority=raised pacer=usable driver_wait=on`: what is chosen, then what of it works. `pacer`: the client's own pacing is `off`, `waiting` for the first frames to end, `usable` (also when there is nothing to wait for) or `lost`, when no frame has ended for 0.25 s. `driver_wait`: whether the graphics driver holds frames too. Reflex's goes off while frames are shorter than about 2.5 ms and on again above 2.8 ms, Anti-Lag 2's is always on with its path |
| F113 | `material_cache_flush` | `0x37 material_cache_flush` | `on` |
| F114 | `hud_layout` | `0x37 hud_layout`; an element without a field of its own: `0x37 hud_viewsnap` | `shown layout=cm` |
| F115 | `hud_timer` | `0x37 hud_timer`, `0x37 hud_attempt`, `0x37 hud_status`, `0x37 hud_fullgame`, `0x37 livesplit` | `shown chamber=on pace=on … comparison=pb comparison_ticks=1371 comparison_splits=6 partner_delta=off`; `loaded says=LiveSplit_connected` |
| F117 | `hud_inputs` | `0x37 hud_inputs` | `shown movement=on …` |
| F118 | `hud_speed` | `0x37 hud_speed` | `hidden` |
| F120 | `hud_position` | `0x37 hud_position` | `shown x=on y=on z=on … decimals_shown=2` |
| F121 | `hud_angles` | `0x37 hud_angles` | `hidden decimals_shown=0` |
| F122 | `hud_velocity` | `0x37 hud_velocity` | `hidden decimals_shown=0` |
| F123 | `hud_performance` | `0x37 hud_performance` | `shown fps=on …` |
| F124 | `hud_jump_stats` | `0x37 hud_jump_stats` | `hidden` |
| F125 | `hud_strafe_sync` | `0x37 hud_strafe_sync` | `hidden` |
| F126 | `hud_coop_connection` | `0x37 hud_coop_connection` | `hidden` |
| F127 | `instant_savestate_support` | `0x37 instant_savestate_support` | `installed threads_off=off mat_queue_mode=2 host_thread_mode=0 snd_mix_async=0 net_queued_packet_thread=1`: whether a savestate that waits asks for the game's threads to be off, then what the engine reads; `missing` for a variable that the client didn't find |
| F130 | `recorded_partner_timing` | `0x37 recorded_partner_timing` | `on blue=off orange=adaptive` |
| F132 | `server_plugin_block` | `0x37 server_plugin_block`, `0x00` | `installed blocked=1`: no plugin loads from here on, and how many tried. `unavailable`: they load as in the stock game. `unknown`: the engine wasn't seen; every server plugin that is loaded |
| F134 | `cvar_access_overrides` | `0x37 cvar_access_overrides`, `0x37 cvar_access_fixes` (loading), `0x37 cvar_access_display` | `changed cl_forwardspeed=16384 …`: the engine flags that the client took off, by who did; also when what they were for couldn't start. `none`: nothing is off. `restored`: all are back. `unavailable`: it never reached the console |
| F135 | `route_line` | `0x37 route_line` | `drawn why_hidden=none` |
| F136 | `instant_restart` | `0x37 instant_restart` | `armed start=landing landing_ticks=212 lead_seconds=0.5 refused=off` |
| F137 | `takeover` | `0x37 takeover`, `0x37 hud_takeover` | `playing blue=on orange=off target=900 lead_in=780 run_ticks=1100 retry_kept=on rushed=off` |
| F138 | `mod_hud` | `0x37 mod_hud`, `0x2E`, `0x32` | `unknown native_mods=2 allowed=2 elements=1`: another native mod than the client's own may draw what it likes |
| F141 | `replay_damage_protection` | `0x37 replay_damage_protection` | `on blue=off orange=on` |
| F142 | `coop_replay_start_hold` | `0x37 coop_replay_start_hold` | `held tick=212 level_held=off` |
| F143 | `simulation_rush` | `0x37 simulation_rush`, `0x41` | `rushing run_start=off takeover=on demo_skip=off start_held=off`; `fixed step 166.667 ms` |
| F145 | `debug_events` | `0x37 debug_events`, `0x26` | `off events=0 world_guides=off pause_trace=off fade_trace=off test_launch=off` |
| F148 | `world_overlay_depth` | `0x37 world_overlay_depth` | `depth_tested` |
| F149 | `replay_object_paths` | `0x37 replay_object_paths` | `on carried=on released=on falling=off` |
| F150 | `replay_outcome_correction` | `0x37 replay_outcome_correction` | `on blue=off orange=on` |
| F152 | `coop_command_pacing` | `0x37 coop_command_pacing` | `ready host_paces=on guest_corrects=on` |
| F153 | `wake_workers` | `0x23 wake_workers` | `1 active allowed` |
| F154 | `karaoke_subtitles` | `0x37 karaoke_subtitles`, `0x37 hud_subtitles` | `on language=english` |
| F155 | `button_stick` | `0x37 button_stick` | `inactive` |
| F156 | `partner_session` | `0x37 partner_session` | `on robot=blue map=mp_coop_doors waits=off ends_here=off` |
| F157 | `partner_recovery` | `0x37 partner_recovery` | `on blue=off orange=on goes_back=off` |
| F158 | `coop_hub_setup` | `0x37 coop_hub_setup` | `on courses=3 written=on debug=off` |
| F159 | `player_fade` | `0x37 player_fade` | `on blue=off orange=on debug=off` |
| F160 | `command_source` | `0x37 command_source` | `replaced blue=human orange=client debug_ticks=0 debug_placed=off` |
| F161 | `replay_player_correction` | `0x37 replay_player_correction` | `on blue=off orange=on blue_own_view=off orange_own_view=off` |
| F162 | `player_state_source` | `0x37 player_state_source` | `normal slot=-1` |
| F163 | `automatic_pause` | `0x37 automatic_pause`, `0x08` | `holding startup_film=off cm_results=on workshop_results=off` |
| F164 | `thread_blocks` | `0x37 thread_blocks` | `on` when the Linux game reuses thread-local storage blocks. `unavailable` on Windows or when the cache is off |

Some states tell a request from what came of it:

- `frame_queue_depth`: `frames` is how many the last frame's way to the render thread allows in flight, `asked` the row.
  `synchronous`: the game drew that frame without a queue. `unknown`: there was none yet.
- `viewsnaps`: `loads_arm` is the route and the row, `last_load` what the last load did, whatever the hint shows or the
  player does later: `armed`, `no_key` (*Arm next snap* has none), `not_challenge_mode`, `switched_off`, `no_route`,
  `failed`, or `none` before any load. `viewsnap_armed` is the step that is armed now, and by whom.
- `coop_progress_reset` (the lobby's *Reset progress*) and `coop_run_reset` (*Restart* of a coop run): how each player's
  progress looked after the last reset. The level the run begins in has that (the first one after the reset, or the one
  the lobby's reset ran in), a later one has `none`. The partner is
  told from the next one by Steam ID. No demo has that ID or a name.
  - `own` is what this player's game showed: `reset` (no completed map), `kept` (completed maps are still there),
    `unconfirmed` (the commands went out, and the game couldn't be read) or `none` (no reset).
  - `partner` is how the other side showed: `answered` (their client said its own game shows no completed map),
    `no_answer` (it was asked and didn't say so within 12 seconds), `not_asked` (the stock game, or a client that wasn't
    linked yet), `same_game` (splitscreen, so `own` counts for both) or `none` (no reset with this partner).
  - `unknown`: a guest that heard of no reset, a guest's host (it doesn't say what its own game shows), a reset that is
    under way or was cut short, or a partner whose Steam ID the session doesn't tell: they may be somebody else.
- `coop_dialogue_reset` (the lobby's *Reset progress*) and `coop_run_dialogue_reset` (*Restart* of a coop run): each flag is
  `cleared`, `failed`, `unavailable` or `not_tried`, and the state is `reset` with all of them cleared, `kept` with one that
  isn't and `none` without a reset. The first level after the reset has it, a later one has `none`. A guest has `unknown`.
- `key_remaps`: what each remapped key does now, the newest first. `overridden` counts older remaps of the same keys, which
  hold again once the newer one ends, and `left_out` the keys there was no room for.

Two things a state leaves out. What another native mod draws can't be known, so `mod_hud` says `unknown`. LiveSplit's
address is the player's own, and the client can't tell who looks at it.

A few numbers are the same in every build, so no demo has them. A coop spawn is 6 ticks of lead and 71 of drop, commands are
paced for the 90 ticks after it, and a coop demo's start is held for more than 0.2 and at most 10 seconds
(`src/fixes/coop/coop_spawn.h`). `frametime_uncap` never applies while the game loads.

## Open questions for the maintainer and verifiers

- **`vgui_shadow_skip` in the stamps.** The stamp says "1 active" on every map, but the fix acts
  only on the two hub maps. The demo header names the map, so a verifier can tell. Showing it as
  idle off the hub would need a per-map state in the feature table.
- **`m_run_minimum`.** `feature_info_t` in `core/feature_table.h` gained a field for the Run mode
  minimum. Settings are saved by name, so no saved file changes.

## Linux

None of the measurements above was taken on Linux, except those of `wake_workers` and the cost of made-up mouse
reports. The frame limiter's host call has had a Linux signature since #594;
its hidden run (software rendering, `fps_max 10`) kept game time within 0.01% of wall time with
the row off and on (docs/re/fixes.md, "The host frame's call"). The other rows' Linux state is
unchanged by this pass.

No Linux run on a real GPU is planned (maintainer, 2026-12-03). The Linux rows share the
Windows code paths and rest on the measurements above, plus hidden Linux runs with software
Vulkan that show each port active (`docs/re/fixes.md`).

# Benchmarking

`scripts/bench.ps1` measures frame rate and frame times in the real game. It is p2boost's
`bench.ps1` ported to both OSes. It uses the same variant and round model and writes the same
output, and it launches through our boot binary. Every PR labelled `performance` includes its
numbers from before and after the change (plan section 3.1, style guide "Performance").

The script runs in Windows PowerShell 5.1 and in PowerShell 7 (`pwsh`, the only option on Linux).

## It never gets in your way
- **Windows:** the game starts on a desktop of its own that is never switched to (`CreateDesktop`
  plus `STARTUPINFO.lpDesktop`), windowed at 640x360, muted, never activated. It can't appear,
  take focus or capture the cursor. The script checks the foreground window during the run, and
  the summary has a warning if the game ever owned it.
- **Linux:** the game runs inside `gamescope --backend headless`, so nothing reaches your display.
  `-Compositor` changes the command line.
- The game is driven over its net console (`-netconport`, with a random password per run) and
  measured from outside. There are no screenshots and no input.
- If Portal 2 is already running (yours or another agent's), the script waits for it to close
  (`-WaitForGameSeconds`, 30 minutes by default) instead of starting a second one.
- Only the processes the script started are ended. They are terminated, not quit, because quitting
  makes the engine write `config.cfg` and its other files into the install on the way out.
- **Nothing in the Portal 2 install is written by the script.** Results go to
  `artifacts/bench/<timestamp>/` (gitignored). Client runs get a fresh user data folder inside
  that folder (`-p2sr_data`), so a benchmark never touches your run history and loads none of your
  mods. One thing the script doesn't control: while the game runs, what your own configs make it
  do still happens. For example, `plugin_load` lines in `autoexec.cfg` load SAR or p2boost, which
  may write their own files (see "Server plugins" below).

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
`map`), sets `fps_max` (`-FpsMax`, 0 = uncapped) and `engine_no_focus_sleep 0`, because the game
is never focused and would otherwise sleep. The client target must answer `p2sr_status`. The
stock target must not answer it, which proves it really is stock.

### Presets
- `-Preset overhead`: `stock@stock` against `client@client` with all of the client's UI hidden.
  This is the client's whole cost per frame, the budget plan section 3.1 polices. Today nothing
  of ours is on screen in a map unless something opens it. When the HUD or the menu shell start
  showing by default, the commands that hide them go into the preset (`$hideUi` in the script).
- `-Preset change`: `before@baseline` against `after@client`, two client builds, for PRs that
  change per-frame code.

### Server plugins
If your configs load server plugins (`plugin_load sar`, `plugin_load p2boost` in `autoexec.cfg`),
they would run in both targets and hide what is being measured. Each session unloads them over
the net console before measuring. This happens at runtime only, the configs aren't changed. The
summary lists what was loaded. `-KeepPlugins` leaves them loaded.

## Frame times
`-Capture` picks the source:

| Capture | OS | Sees | Columns |
|---|---|---|---|
| `presentmon` | Windows | any target, from outside the game | all, including CPU and GPU busy |
| `client` | both | client targets only: the client's own `p2sr_frametimes` log (#72) | frame times only; CPU/GPU busy are `NaN` |
| `auto` (default) | | `presentmon` when PresentMon is found, else `client` | |

The stock game has no client log, so a stock variant needs an outside capture. On Windows that is
PresentMon. On Linux there is no outside capture yet, so `-Preset overhead` stops with a message
saying so. The client log works for client-only comparisons (`-Preset change`, feature
switches). When the client build has no `p2sr_frametimes` yet, `-Capture client` stops with a
message instead of measuring nothing.

### Getting PresentMon (Windows)
PresentMon is Intel's open-source frame-time tool (MIT). Download the console build,
`PresentMon-<version>-x64.exe`, from its official GitHub releases page,
<https://github.com/GameTechDev/PresentMon/releases>. The script was tested with 2.5.1. Use one of:
- put it on `PATH` as `PresentMon.exe`,
- save it as `.tools/PresentMon.exe` in this repository (gitignored),
- set `$env:PRESENTMON`, or pass `-PresentMon <path>`.

PresentMon reads ETW events. That needs an elevated shell, or your account in the
"Performance Log Users" group (sign out and back in after adding it). With `-vulkan`, DXVK's
presents show up as `DXGI` / `Composed: Flip`, and PresentMon times them on the hidden desktop
too.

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
   `git worktree add ../client-main origin/main`, then run `scripts/build.ps1` in each.
2. Close anything heavy, and don't play a game on the same machine while it runs. Plug in the
   laptop.
3. Run, from your branch:
   ```powershell
   pwsh scripts/bench.ps1 -Preset change -BaselineClientDirectory ../client-main/build/vs2022-x86/Release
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
- `-LaunchOption`: extra game arguments (default `-novid -vulkan`). The script always adds
  `-windowed -noborder -w 640 -h 360 -nosound` and the net console switches. p2boost's `-high` is
  left out, so the game never competes with your own programs at a raised priority.

## Differences from p2boost's bench.ps1
- It launches through `p2sr` instead of loading a plugin. p2boost's `-Plugin` (copying a DLL into
  the game folder) is gone, because the install is never modified. Two builds are compared with
  the `baseline` target instead.
- Targets, the per-capture relaunch for mixed targets, and the `overhead` and `change` presets
  are new.
- The game is never brought to the front (`set-game-foreground.ps1` is gone). It runs hidden, and
  `engine_no_focus_sleep 0` keeps it from throttling.
- `-ProfileSeconds` (an ETW CPU profile from p2boost's research scripts) isn't ported.
- The summary line names the OS, the capture source, whether each capture had its own game, and
  the core's SHA-256 instead of the plugin's.

## Linux status
The Linux paths are written but **haven't been run yet**: gamescope, finding `portal2_linux`
under it, ending the process tree, and starting `portal2.sh` outside Steam with `SteamAppId`
set. The first person to run them on Linux should attach the output to #22's follow-ups and fix
what breaks. `-Capture client` needs #72.

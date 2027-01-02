# Testing in the game

Unit tests (`scripts/build.ps1`) and `ui_sandbox` cover most of the client. When a change only
shows in the real game, `scripts/game_test.ps1` runs one scripted check there without getting in
the way of whoever is using the computer, and reports the result through its exit code.

```powershell
pwsh scripts/game_test.ps1 -Script tests/game/smoke.cfg
```

For real online coop between two games (a host and a guest) see [testing-coop.md](testing-coop.md).

| Exit code | Meaning |
|---|---|
| 0 | the script passed |
| 1 | the script failed, or gave no result within `-TimeoutSeconds` (default 300) |
| 2 | the run couldn't start: no build, no game found, (Linux) no headless display, or another Portal 2 still running after 15 minutes |
| 3 | the build has no test mode (below): a script that runs a series of tests stops at this one |

**Which builds have the test mode.** Its code is in `tests/in_game/`, not in `src/`, and goes into the core only with
CMake's `P2SR_IN_GAME_TESTS`. `scripts/build.ps1` always switches that on, and with `-Player` always off: that is the build
players get. It has none of the commands below, and ends before the game starts when it is given `-p2sr_test`.
`scripts/smoke_player.ps1` tries such a build in the game ([releasing.md](releasing.md#the-build-players-get)).

Before each game start the scripts make sure Steam is running and signed in, starting it minimised
(`-silent`) when it isn't and waiting up to 3 minutes for it; Steam goes down now and then while
games start and stop. A Steam that is running is never stopped or restarted.

When another Portal 2 is running (the user's, or another agent's test or bench), `game_test.ps1`
and `bench.ps1` wait for it to close and give up after 15 minutes; they never start beside it or
touch it. The exception is `game_test.ps1 -Fast` on Windows: it plays one server tick a frame, so a
busy computer can't change what happens, and it starts beside up to five other `-Fast` runs or
`coop_test.ps1`'s two copies. Never beside the user's game or a run at the game's own speed.

Options: `-Build <folder>` (default `build/vs2022-x86/Release` on Windows, `build/linux-x86/Release` on
Linux), `-Game <Portal 2 folder>` (default: found in Steam's libraries), `-TimeoutSeconds <n>`,
`-KeepData`, which keeps the run's user data folder (the client's logs, DXVK's
`portal2_d3d9.log` and the game's `console.log`) and prints where it is, and `-DataFolder <folder>`, which uses and keeps
that folder instead of a new one. Two runs given the same folder check what lasts across a game
restart (`tests/game/fov_restart_set.cfg`, then `fov_restart_check.cfg`). Give it a folder of the
test's own, never the player's user data folder.

`-InstantSavestates` starts the game with instant savestates, the only savestates there are; a
test that saves or loads one needs it. Without it the game starts as a player's does by default,
with none of their hooks (#1019). It leaves the mark a game with them leaves in the run's user data
folder and answers the boot step's question with them (#1218). Every run answers that question
through `P2SR_INSTANT_ANSWER` (`-InstantAnswer`, `without` unless given), which the boot step reads
only with `-p2sr_test`, so a hidden run never waits on the dialog.

The startup film plays at every start of a build that has it, but not under `-p2sr_test`. A test about the film sets
`P2SR_STARTUP_FILM`, as `tests/game/game_restart.ps1` does.

`-ProfileFiles <folder>` copies a folder of the test's own into the game's test profile
before the game starts. The profile is the game's first search path, so the game reads those files
as its own without anything written to the install: `tests/game/plugin_block.ps1` gives the engine
an `addons/*.vdf` that way (#933).

`-Installed` runs the client the way a player does: the build is installed into `client/` of the
run's folder (`scripts/install.ps1`) and started without `-p2sr_data`, so the client picks its
default user data folder. The game alone gets `APPDATA` (`XDG_DATA_HOME` on Linux) pointing at the
run's folder, so that default is `<run folder>/P2SR Client` (`p2sr-client` on Linux), laid out like
the player's own. `tests/game/history.ps1` uses it to check the run history across a restart (#354).
`tests/game/bundled_dxvk.ps1` uses it to check that the game draws through the client's DXVK, or
through its own when that is missing, and that nothing in the game's `bin/` changes (#383).
With `-Build` set to an extracted release package (docs/releasing.md), it installs and boots the
package the way a tester would.

## What the run does

1. Makes a user data folder for this run only, in the temp folder (or uses `-DataFolder`), and
   passes it with `-p2sr_data` (or, with `-Installed`, points the default folder at it). The
   player's own settings, history and logs are never read or written: the boot step's log and the
   core's first lines go to that folder too.
2. Starts the game through the boot binary with `-p2sr_test <script>`.
   - **Windows:** the game runs as a second copy beside any game the player has open, in its own
     profile under `%TEMP%\p2sr-test`, on a desktop of its own that is never switched to: none
     of its windows can appear on the player's screen and none of their mouse or keyboard input
     reaches it (#1387). `-SameDesktop` runs it on the player's desktop instead, for the few
     checks that need it (exclusive fullscreen, an unfocused game): there its window is never
     shown or activated and it can't make itself topmost or change the display mode; a game
     whose focus calls couldn't be blocked is ended before it runs. Either way the launcher
     ends the game at once if a window of it ever shows on the player's desktop or takes their
     foreground, and the run fails with the reason. It runs at below-normal CPU, GPU and memory
     priority, except for a run that measures performance (`-FullSpeed`): that one is never hidden,
     it runs in front at a player's priority. The game is
     muted in the Windows mixer from its first sound. It also stays out of
     the way of other Source games: they would otherwise make each other reload their GPU
     resources whenever one of them creates its device. See `scripts/lib/game_launcher.cs`.
   - **Both:** the game's network sockets bind to 127.0.0.1 only (`-ip 127.0.0.1`, added by
     `Start-BackgroundGame`), so a test copy never asks Windows Firewall for access. Each build
     folder's `p2sr.exe` would otherwise be a new program and prompt the player again.
     `Start-BackgroundGame` also adds `-p2sr_no_focus_sleep`, which turns the client's
     *Full speed in the background* row on in that run's data folder (#563): a game that never has
     focus would otherwise run at about 20 fps. A test that measures the stock unfocused rate
     turns it off with `p2sr_feature no_focus_sleep 0`.
   - **Linux:** the game runs under `gamescope --backend headless`, or `xvfb-run` when gamescope
     isn't installed, with no sound (`-nosound`, and SDL's dummy audio driver with `-Mixer`). Nothing appears on
     the player's screen. Both end with the game they started, so `tests/game/game_restart.ps1`,
     whose game starts itself again, brings an `Xvfb` of its own (`Start-HiddenDisplay`), with
     `picom` or `xcompmgr` on it for the startup film when the build has one. The
     game's profile is its own too (#868), made by `New-LinuxTestProfile` in
     `scripts/lib/game_process.ps1` under `/tmp/p2sr-test` like the Windows one: a `gameinfo.txt`
     that mounts the install's folders by absolute path, its own `cfg/` and hard links to the
     workshop maps. The engine lowercases the paths it opens, so a `TMPDIR` with capitals is
     refused. Without a graphics card (llvmpipe) a level runs at about 0.6 frames a second, in the
     stock game too, and both get slower while it runs: wait with `p2sr_wait_seconds`, or for few
     frames.
3. Waits for `[p2sr] test PASS` or `[p2sr] test FAIL: ...` in `logs/test.log` of that user data
   folder, or for the game to exit.
4. Closes the game it started (only that process), deletes its profile and, without `-KeepData`,
   the user data folder, and prints the test log.

Nothing is written to the game folder. Before each game start, the test folders that ended runs
left in the temp folder and that nothing changed for a day are removed, ones kept with `-KeepData`
there included.

### The player's own config (#866)

Portal 2 keeps `cfg/config.cfg` in Steam Cloud: `<Steam>/userdata/<account>/620/remote/cfg/`,
per Steam account, whatever folder the game runs from. Until #866 a test copy loaded the
player's cloud `config.cfg` over its profile's own at startup, and every config it wrote (at
quit, or a script's `host_writeconfig <name>`) went back into the player's cloud folder: a test's
`name2` and the launch's `cl_allowdownload 0` / `cl_allowupload 0` ended up in the player's
config (docs/re/cloud_config.md). Now:
- **Both:** the test profile's `cfg/config.cfg` is read-only (`game_launcher.cs` on Windows,
  `chmod 0444` in `New-LinuxTestProfile` on Linux; the Linux `engine.so` checks it the same way). The game
  can't copy the cloud's over it, and its config writer refuses it (`Config file
  cfg/config.cfg is read-only!!`) before it would copy it into the cloud. This holds for the
  stock game too (`bench.ps1`).
- **Both:** the client's test mode (`-p2sr_test`) keeps `cl_cloud_settings` at 0 from the first
  frame, so a config of any other name (`host_writeconfig p2sr_load_uncap.cfg`) is written into
  the test profile only. The value is set without the ConVar's change callback, which would
  write it into the player's registry.

`tests/game/cloud_config.ps1` checks it on both systems: every file in the player's Portal 2
cloud folders (`<Steam>/userdata/<account>/620/remote`, `~/.local/share/Steam` on Linux) and in
the install's own `portal2/cfg`, and on Windows Steam's cloud setting for the game, the same
before and after a run that writes `config.cfg` and another config. The Linux engine keeps no
such setting: there `cl_cloud_settings` starts at 0x7fff or 0 and its change callback writes
nothing. It waits until no other Portal 2 is open, so the player's own game can't change the
files during the run, and names files without the account folder.

`tests/game/quit.ps1` quits the game right after its start, from the menu, from a level and from split screen, and checks
that each one ends by itself and whole ([renderer.md](re/renderer.md#quitting-who-ends-the-device)). `game_test.ps1`
ends the game itself at PASS, so a crash while quitting doesn't show there.

`tests/game/config_saving.ps1` has the game write a real `config.cfg`: it makes the profile's own writable once
the game has shown, with a config of another name, that nothing it writes goes to the cloud. A test's own
`cfg/config.cfg` (`-ProfileFiles`) replaces the default one, read-only too.

Each Windows test profile also leaves a `HKCU\Software\Valve\Source\<profile path>\Settings`
registry key, named after its `%TEMP%\p2sr-test\<job>\portal2` folder: the engine's settings key
for that game folder, apart from the player's own `portal2` key. Nothing of the player's is in
it.

## Writing a test script

A script is a text file in `tests/game/`, one step per line. `//` starts a comment. The steps
run in order, one per frame, from the client's frame event, so the first step runs once the
engine draws its first frame.

| Line | What it does |
|---|---|
| any console command | runs it as if typed into the console (`map sp_a1_intro3`, `sv_cheats 1`) |
| `p2sr_wait <frames>` | waits that many frames; `game_test.ps1` runs the game at 60 a second unless the test's settings name a rate |
| `p2sr_wait_seconds <seconds>` | waits that long (an uncapped game runs thousands of frames a second, so frames don't keep time) |
| `p2sr_wait_event <event> [seconds]` | waits for a game event (`map_loaded`, `level_start`, `cm_timer_start`, ... the names in `events.h`); fails if it doesn't come within the limit (default 60 s) |
| `p2sr_expect_state map <name>` | fails unless the current map is `<name>` |
| `p2sr_expect_state challenge_mode 0\|1` | fails unless challenge mode is off or on |
| `p2sr_expect_state loading 0\|1` | fails unless the game is or isn't loading |
| `p2sr_expect_state demo_playback 0\|1` | fails unless a demo is or isn't playing |
| `p2sr_expect_state coop_role none\|host\|guest` | fails unless this game is in single player, hosts coop or is a coop guest |
| `p2sr_expect_state partner 0\|1` | fails unless the coop partner's player is or isn't seen (real coop: [testing-coop.md](testing-coop.md)) |
| `p2sr_expect_state match_session 0\|1` | fails unless the game's matchmaking has no session or has one, of any kind; `unknown` until the client found it |
| `p2sr_expect_state finished_courses <count>` | fails unless Solo Co-op's hub is set to have this many courses finished ([re/coop_campaign.md](re/coop_campaign.md)); -1 is off |
| `p2sr_expect_state saved_maps <count>` | fails unless the Steam account has this many coop levels saved as complete; -1 when the game can't say |
| `p2sr_time_limit <seconds>` | how long the whole test may take, counted from its start, instead of 300 seconds |
| `p2sr_pass` | ends the test as passed |
| `p2sr_fail <message>` | ends the test as failed with that message |

Reaching the end of the script passes the test. A step that fails ends it at once, and the
message names the script line. The whole test fails after 300 seconds, or its `p2sr_time_limit`. When the test ends the
client logs the result and quits the game.

The client always runs `cl_mouseenable 0` first, so a test copy never takes the mouse, whatever
the script does. The client's own commands (`p2sr_status`, `p2sr_debug_events`, a feature's
`p2sr_...` commands) are console commands like any other. The ones that print live gameplay
(`p2sr_debug_events`, `_pause_trace`, `_project`, `_coop`, `_drive`, `_client_player`) work in
Practice, and in Run mode only in a test launch. A switch to Run turns off whatever a development
command left on (also a drive, the drawing, `p2sr_coop_spawn_test`, `p2sr_pacing_test` and
`p2sr_debug_finished_courses`), in a test too: a script that needs a log after it turns it on again.
`p2sr_ui_probe` clicks, types and scrolls only in a test launch; elsewhere it just reports.

The client's status lines and traces (a feature's "the panel was kept hidden", the loading
lines, the recorded partner's waits) print only while Settings > General > Client details
is on (#1036). A script that reads them starts with `+p2sr_hold console_details`, which
holds the row on for the run without saving it; errors and command answers always print.

**Dragging in a screen and recording without slowing the game (#574).** Two test-mode-only
commands help scripts that show the client in use (the showcase's in-game footage):
- `p2sr_test_pointer <step>` drives the UI's own scripted pointer (`src/ui/test_pointer.h`)
  through the same input path as the window's events, never the OS's, and draws an arrow
  where it is, so a capture shows it. Steps queue and run one after another on the UI's clock:
  `glide <x> <y> [ms]` (eased; back buffer pixels), `glide @<screen> <action>[#n] [ms]` (an
  element by its click action, as `p2sr_ui_probe` finds it; `<action>~<text>` only one whose
  content has the text, `change:<action>` a text field by its change action; quote it for the
  console), `glide handle <name> <dx> <dy> [ms]`
  (the trigger editor's handle of the selected zone: right, left, front, back, top, bottom,
  centre), `press`, `release`, `click` (`right`/`middle` too), `wait <ms>`, `key <name>
  [shift|ctrl|alt]`, `type <text>`, `hide` and `rate <moves a second>` (glides then send as many moves
  as such a mouse, instead of one a frame). Wait in the script (`p2sr_wait_seconds`) for the
  steps to play.
- `p2sr_test_record <name> [fps] [seconds]` (and `p2sr_test_record stop`) records the game as
  the player sees it into `logs/<name>_<n>.qoi` without throttling it, unlike
  `p2sr_test_capture`: a frame is copied only when the next 1/fps s of wall time is due, the
  copy is mapped a few frames later when the GPU is done with it, and worker threads write it as
  QOI images, about a quarter of the bytes of a BMP (`src/ui/render/frame_recorder.h`). n counts 1/fps steps from the start, so the frames play back
  in real time at fps; a step without a frame is a gap in the numbers. `logs/<name>.txt` then
  holds the frames saved, dropped (no copy free) and skipped (the game was slower than fps),
  and the game's own frame rate and longest frame during the recording.

A script with a mistake (an unknown event, a missing number, or a word that starts like a test
step but isn't one, such as `p2sr_waitt`) fails before the
game does anything, and the log says which line is wrong.

A wait counts an event that fired after the last console command, even one that came in the
same frame as the step before it. Each wait uses up one firing, so two waits for `level_start`
need two level starts.

`tests/game/smoke.cfg` is the example: it loads a chamber from the challenge mode list, waits
for the map to load and the level to start, and checks the game state.

**Challenge mode from a script.** `p2sr_challenge_mode <map>` starts a chamber the way the
game's own challenge mode menu does, and the way the main menu's Continue does: an offline match
session with `options/play challenge`, which loads the map with challenge mode on
(docs/re/engine_events.md, "Starting a challenge mode run"). Wait for `level_start`;
`challenge_mode 1` holds right away and the game's CM timer starts. A `restart_level` keeps it
on. `tests/game/cm_timer.cfg` does this and checks the timer events; with `-KeepData` its
`p2sr_status` lines in `console.log` show the client's timer running. Setting
`sv_bonus_challenge 1` yourself also works once the level started (the bridge makes the cvar
settable), but every level load resets it.

## A session with a recorded partner, without the game

`partner_check <session.dem> <the partner's run.dem>` (built with everything else) reads both
demos and prints where the recorded partner was off its run's place, where it crouched in the air
and its run didn't, and what it pressed and held otherwise. It exits 1 when it printed any, 2 when
the two demos can't be compared. It only reads. The run is the board or All Main Courses demo the
session played (the client's `cache/demos` and `partner_sets`); `name2` in the session's stamps
names its runner.

It can't see an explosion of a robot that can't be hurt, or a door without the door's box. The
full-run tests see both in the game, and fail on what a player would notice of the partner
([recorded_partner.md](recorded_partner.md#testing)).

Session demos carry the player's name: never commit one, and copy those to keep, as the oldest go
at the limit of *Demos to keep*.

## Rules for test runs

The person running an agent is usually using the same computer (AGENTS.md, "Testing in the
game"). Start the game only through `game_test.ps1`, never with input injection or anything that
takes focus, and read results from logs, not from screenshots of their screen.

An agent run from a packaged app (the Claude desktop app on Windows, for one) may see a
virtualized `%APPDATA%`: files that processes of that app created there live in the app's own
`%LOCALAPPDATA%\Packages\<app>\LocalCache\Roaming` and hide the player's files of the same name.
What such an agent reads in `%APPDATA%\P2SR Client` (`history.db`, `logs\`) may then not be what
the player's game uses (#354). Say so when reporting on the player's data, and ask the player for
a copy when it matters.

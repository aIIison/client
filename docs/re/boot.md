# Boot screen: the engine's start-up stages and startup picture

Task #1226. Format: [README](README.md). Background: [renderer.md](renderer.md) (the device and
its Present hook), [loading_thread.md](loading_thread.md) (who may present while the game thread
is busy), [frontend.md](frontend.md) (the load hooks).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/tier0.dll` | `51cae0fcafb86b4a2794365d87dd1ac8936c928d9cd473127dfa8cdc4c98bf1b` | opened in REA (Ghidra 12.2) |
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | opened in REA (Ghidra 12.2) |

Copies in `research/rea/bin/` were opened; the game folder was only read. Linux is under "The
start-up stages" below (#1233).

---

## The start-up stages: `COM_TimestampedLog` (tier0)

`src/frontend/startup_stages.cpp`; the function is declared in `src/source_sdk/tier0/timestamped_log.h`.

- **Windows:** export `COM_TimestampedLog` of `tier0.dll` (0x10004b10 in this build), found by
  `55 8B EC 81 EC ? ? 00 00 0F`, which matches there and nowhere else in the module. The
  detour copies the first 9 bytes (`push ebp; mov ebp, esp; sub esp, 0x41c`), which are position
  independent.
- **Linux (#1233):** export `COM_TimestampedLog` of `bin/linux32/libtier0.so` (SHA-256
  `071273d86d2e4c82efb25a3aff20f6cfd84022ee2b58c8ee82b75adb343205c3`, the installed build of
  2026-12-18), `0x13310`, found by its dynamic symbol (`nm -D`) and read with `objdump`. The
  library isn't position independent, so no PC thunk: the export starts `push esi; push ebx;
  sub esp, 0x414` (8 bytes, moved by the detour), then `cmp byte [0x555d5], 0` and the same
  `movzx` of the switch byte (`0x555d8`) as on Windows; with neither set it returns at once.
  Found by `56 53 81 EC ? ? 00 00 80`, one match in the module. Runtime evidence: see
  "Evidence on Linux" below.

**What it is.** A cdecl varargs function, `void COM_TimestampedLog( const char* format, ... )`.
REA's decompile shows it formats the message into a 1 KB stack buffer and, only while its own
switch byte (the one the prologue's `movzx` reads) is set, writes
it with a timestamp. Every module calls it at each start-up step and at each step of a map load,
always with a literal format string, so the format string names the stage.

**How it was found.** Its strings (`CModAppSystemGroup::Create() - Start`, `game->Init`,
`AttachToWindow`, `IGameSystem::PostInitAllSystems - Finish`, ...) are each referenced from one
call to the same tier0 import in engine.dll, client.dll and materialsystem.dll; REA resolved the
import to the export above.

**Evidence at runtime** (hidden test copy, Windows, `tests/game/smoke.cfg`): 638 calls in one
boot to the menu and one map load, all on the main thread. The detour forwards the varargs by
formatting them once into a 512-byte buffer and calling the original with `"%s"`, so the
engine's own log is unchanged.

Stages one boot logs, seconds from process start (the boot screen's bar table,
`features/loading/boot_screen.cpp`, is the share of the time to the first frame at each):

| Stage | s |
|---|---:|
| `CSourceAppSystemGroup::Create()` | 7.25 |
| `game->Init` | 8.58 |
| `SetMode - Finish` (device created) | 8.79 |
| `DrawStartupGraphic - Finish` | 8.89 |
| `CModAppSystemGroup::Create() - Finish` | 9.04 |
| `AttachToWindow` | 9.18 |
| `materials->CacheUsedMaterials()` | 9.25 |
| `g_pVGuiLocalize->AddFile` | 9.36 |
| `g_ClientDLL->Init` | 9.43 |
| `InitGameSystems - End` | 9.83 |
| `IGameSystem::PostInitAllSystems - Finish` | 10.06 |
| first frame | about 10.2 |

**Evidence on Linux** (hidden test copies under WSL, software Vulkan, 2026-12-23): the client's log
says `the boot screen showed 6.631 s, 139 start-up stages, 20 presented, the bar at 100%`, and
`startup picture: 4 files the client's`.

The device exists from `SetMode`, so the render hook now hooks Present as soon as the DXVK
device is found and the UI attaches then; the UI's window input is still attached only at the
first frame, after `AttachToWindow`, so the window chain keeps the order #1220 needs.

## The startup picture (engine)

`src/frontend/startup_picture.cpp`. No new signature: it hooks `IFileSystem::OpenEx`, as `SaveRedirect`
does ([practice.md](practice.md)).

- `CVideoMode_Common::SetupStartupGraphic` (0x101fc4a0 here) first logs its own stage
  (`CVideoMode_Common::Init  SetupStartupGraphic`), then reads
  `materials/console/portal2_product_%d%s.vtf` (`%s` = `_widescreen` or empty),
  `materials/console/startup_loading.vtf` and `materials/vgui/portal2logo.vtf`, each through
  `g_pFullFileSystem`'s `IBaseFileSystem::ReadFile` (the +4 subobject's slot 14), and
  unserializes them as VTF for their sizes. A missing or broken file is a fatal `Error`.
- The draw (0x101fc620) then makes `UnlitGeneric` materials whose `$basetexture` names the same
  files, so the material system loads them again. It stretches the background over the whole
  back buffer and draws the title centred at y = 390, 240 x 60, in units of height / 480
  (380 and 300 x 75 with the gamepad UI). `startup_loading` is drawn only with
  `-debugstartupscreen`. It logs `DrawStartupGraphic - Finish` once all of it is drawn and freed.
- Both reads end in the file system's `OpenEx`. Between those two stages the client hooks that
  slot and hands the background and title names its own files: a solid background of the boot
  screen's colour and the boot screen's mark (`screens/boot/startup_title.png`, written as VTF
  7.2 BGRA8888 into the user data's `cache/startup`). Every other name passes through. The hook
  goes in only while the slot is still the file system's own and comes out at the second stage.
- **Evidence at runtime** (hidden smoke run, Windows): 4 opens were redirected (two engine
  reads, two texture loads). The back buffer read at `DrawStartupGraphic - Finish` showed the
  client's picture. Its background matched the boot screen's first frame exactly. The mark
  differed only along its edges, from resampling the 2048 x 512 picture to the window.
- The gamepad UI draws the title larger, so there the mark is a little off until the boot
  screen's first frame.
- The engine opens the files with the C library, so the cache path must be plain ASCII.
  Otherwise the game's own picture stays and `p2sr_status` says why.
- **Linux:** the same ("Evidence on Linux" above).

Evidence bundles: `boot-stages-tier0.json` and `boot-startup-picture-engine.json` (tier0 prologue bytes and decompile, the engine's
start-up picture functions), kept outside the repository; ask for it on the PR.

## Restarts: the switching screen and the cover window (#1226)

No signature: Win32, X11 and the client's own logs. A restart (`LoadingPart::restart_game`) is one screen:

1. The old game fades into the switching screen (`screens/boot/switching.rml`: the boot screen's
   look from `boot.rcss`, a caption, the bar at `switching_percent`) over a still of its last frame,
   saves that frame as a BMP in the user data folder's `cache` (the UI's capture queue), and
   starts p2sr.exe again with `P2SR_RESTART_COVER` naming its client rectangle, whether it had the
   foreground, whether it filled its monitor, its window and the picture (`os/restart_cover.h`).
2. The new p2sr.exe opens the cover before it waits for the old game: a borderless popup on a
   thread of its own at the old client rectangle, right above the old window in the z-order, or
   topmost and foreground when the old game had the foreground (the old game allows it with
   `AllowSetForegroundWindow`). It never activates otherwise. Its bar eases on from the picture's
   by moving the fill's rounded end, found from the picture's pixels; nothing else changes.
3. The old game quits once the cover shows (at most 3 s), the new one starts, and its boot screen
   (same caption) takes the cover's bar at its first present and closes the cover after its
   second, so the boot screen's first frame is on screen first. Without the boot screen (the
   Loading screen row off), the first frame closes the cover. A cover left alone goes after 90 s.

Exclusive fullscreen: the old game's display mode ends with it, so the display blinks once to the
desktop's mode while the cover (sized to the monitor again on `WM_DISPLAYCHANGE`) shows, and once
more when the new game takes its mode back. Borderless and windowed games don't blink.

**Linux** (#1844, `os/restart_cover_linux.cpp`): the same three steps, with these differences.

- `P2SR_RESTART_COVER` holds the window's place and size, the bar's percent and the picture, or in
  place of the numbers the reason why there is nothing to cover.
- `p2sr` becomes what starts the game, so the cover is a process of its own. It starts by two forks
  and isn't a child of `p2sr`: outside Steam's container that process becomes Steam's reaper, which
  waits for its children, while the cover waits for that process. In the container it becomes
  `portal2.sh`, and the cover runs in there too
  ([loader.md](loader.md#ld_preload-and-steams-container)). A restart that installs an update keeps
  its cover, as the new `p2sr` runs in the same process.
- The old game's picture and the resume file are in the user data folder. So in the container a
  restart and its cover need that folder writable (#1865). The cover itself writes no file.
- It is an X11 window (XWayland's on a Wayland desktop), drawn with the libX11 the game's SDL2 needs
  anyway. No window manager handles it (override-redirect), so it has no frame and never gets the
  keyboard, and clicks on it go nowhere. It says that it is a popup's kind of window, as sway and
  labwc would give it the keyboard otherwise. It is raised with every frame, because the new game's
  window would otherwise go above it before it has drawn anything.
- The picture is the window's background, so the server draws it by itself where another window was
  above it. When the bar moves, its part of the frame goes into that background, too.
- The cover sends nothing while the server doesn't take it. One that stands still for a moment, as it
  can during a change of the display mode, would hold the cover up, and the core would get no answer.
- Once the old game has closed, a program below the cover may have the keyboard until the new game's
  window gets it. On Windows the cover itself has it then.
- X11 doesn't scale, so the picture is made as large as the window. The bar is looked for before that
  and then placed in the larger picture. In that one it was often missed: the picture's first column
  is darker on Linux, and the bar's soft ends grow with it.
- The old game asks its SDL2 for the window. The cover opens only while that window has the
  keyboard: it is above everything, so another program in front would vanish below it. With another
  program in front, or without an X11 window, a display or libX11, the restart goes on without a
  cover: the old game waits its 3 s, and p2sr.log says why (`restart: no cover window: ...`).
- The cover listens at the abstract socket `p2sr-restart-cover-<process>`, named after `p2sr`'s
  process. The new game gets that number in `P2SR_RESTART_COVER_PROCESS`, as under Steam's tools the
  game is another process. The old game only looks whether somebody answers. The new game's core
  sends a byte, gets the bar's percent and keeps the connection.
- The cover goes when that connection closes, when the launch has ended (a pidfd of `p2sr`'s
  process, which needs Linux 5.3: an older one gets no cover), and after 90 s by `SIGALRM`, also when
  the display hangs.
- With `-exclusivefs` the display mode ends with the old game, and the cover keeps the old mode's
  size. Without it the game's fullscreen is a borderless window.
- Checked hidden under Xvfb without a window manager. On Ubuntu 26.04,
  `tests/game/game_restart.ps1` logged the cover opening before exit and closing when the
  next boot screen appeared. The restart into Practice reached the map in 13.1 seconds.
  Placement on GNOME, KDE, sway and Gamescope remains unchecked.

The resume (`loading/resume.h`) keeps each player's position, angles and velocity. A switch
into Practice starts the map and, once the server runs it, teleports the players back with the
engine teleport bookmarks use (both in split screen); a switch to runs starts the map from its
start. Split screen comes back through `ss_map` with both players; online coop still lands on the
menu with a note. A failed teleport leaves the players at the start and says why.

Stage times, hidden 1280x720 Windows runs (`tests/game/game_restart.ps1`, single player and
`-Splitscreen`, `-BackToRuns`), from p2sr.log:

| Stage | Before | After |
|---|---|---|
| Click until the boot step starts | 0 s (no switching screen) | 0.18 s (the switching screen's fade) |
| Old game's exit until the boot step goes on | 0.7 to 1.9 s | same then; see below |
| Engine start until the boot screen's first frame (cover shows) | 4.5 to 4.7 s | same |
| Boot screen to the resume (main menu, then `resume_delay_frames`) | 1.80 s (30 frames) | 1.31 to 1.38 s (5 frames) |
| Resumed map's load until the players are back | 1.7 to 2.0 s | same |

In all about 0.25 s faster than before, with the switching screen. Cut: the resume's wait at the
menu (30 frames to 5) and the switching screen's settle (the fade and one frame; its bar doesn't
ease, so 0.47 s became 0.18 s). Not cut: the engine's own start.

The old game's exit had grown to 6 to 9 s since the Settings pages are loaded ahead: closing them, RmlUi
walked every data view for every element that left (198 of 200 samples of the exit). RmlUi now finds an
element's views at once (`third_party/rmlui/P2SR_PATCHES.md`). A game that ends is stopped before its
process ends (`docs/map.md`, "When the game ends").

The window's close button ends the same way: `engine.dll`'s window procedure (`0x101fd720`, Windows, found
with REA through the references to `"quit\n"`) runs the game's own `quit` on `WM_SYSCOMMAND` with `SC_CLOSE`.

DXVK has to stay loaded until the process ends. The game unloads it when it shuts down, but on Windows its device
stays, with DXVK's threads ([renderer.md](renderer.md#quitting-who-ends-the-device)). So the UI holds a reference on that
module (`D3d9RenderInterface::set_device`); without it, a game that never loaded a map unloaded DXVK under the client's
own call and crashed as it stopped.

Hidden split screen run, `mp_coop_tbeam_polarity3`:

| Stage | Before | After |
|---|---|---|
| Click until the old game's engine has ended | 0.6 s | 0.6 s |
| Until the old process is gone and the core loaded | 6.2 s | 0.3 s |
| Until the boot screen shows | 0.9 s | 0.9 s |
| Until the resume | 1.5 s | 1.5 s |
| Until the players are back | 2.6 s | 2.5 s |
| In all | 11.7 s | 5.8 s |

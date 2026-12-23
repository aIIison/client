<p align="center">
  <img src="docs/images/main-menu.png" alt="The P2SR Client main menu: Challenge Mode, Fullgame, Practice, Demos and Settings on the left, a Continue card with PB, world record, attempts and recent PBs beside them, and the run badge and Run / Practice mode switch at the top" width="100%">
</p>

<h1 align="center">P2SR Client</h1>

<p align="center">
  <b>A speedrun client for Portal 2, on Windows and Linux.</b><br>
  Challenge Mode first, fullgame too. It boots straight into its own fast, clean menu with the tools runners actually use, and makes the game itself run faster.
</p>

<p align="center">
  <img src="https://img.shields.io/badge/status-in%20development-ff8a1f" alt="Status: in development">
  <img src="https://img.shields.io/badge/platform-Windows%20%C2%B7%20Linux-0d1117" alt="Windows and Linux">
  <img src="https://img.shields.io/badge/renderer-Vulkan-ff8a1f" alt="Vulkan renderer">
  <img src="https://img.shields.io/badge/game-Portal%202-2ea8ff" alt="Portal 2">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-6e7681" alt="GPL-3.0"></a>
</p>

<p align="center">
  <a href="#features">Features</a> ·
  <a href="#installing">Install</a> ·
  <a href="https://github.com/aIIison/client/wiki">Player guide</a> ·
  <a href="docs/modding.md">Writing mods</a> ·
  <a href="docs/plan.md">Plan</a> ·
  <a href="CONTRIBUTING.md">Contributing</a>
</p>

> [!NOTE]
> **Beta.** The client builds and runs on Windows and Linux, but some features are unfinished.
> Beta packages are on the [Releases](https://github.com/aIIison/client/releases) page.

> [!WARNING]
> **Not yet approved for Portal 2 speedrun submissions.** Until verifiers approve it, don't record
> runs you may want to submit with the client loaded.

## Features

New to the client? The [player guide](https://github.com/aIIison/client/wiki) on the wiki covers install, every screen and
setting, Run and Practice mode, coop, mods and troubleshooting.

### Its own front end, from the first frame
The client isn't a launcher or a plugin. It starts the game itself (`p2sr.exe` on Windows,
`p2sr` on Linux) with its core loaded before the engine, so it can change things a plugin can't.
- No intro videos and no menu background map. The game opens straight into the client's menu.
- Its own main menu, pause menu, loading screen, console and settings, in one design system.
- Everything has a menu control or a key bind. You never need the console.
- Nothing in the game install is touched. The client works in memory, and its files live in its
  own folder.

### Challenge Mode
- A chamber browser with your PB, the world record, your gap to it and your attempt history.
- One-key instant restart, auto-recorded demos and a PB ghost.
- Leaderboards inside the client: every chamber's board and your rank.
- A coop lobby with a Steam friends invite list.

### Fullgame
- Autosplits, load removal and categories, with a LiveSplit connection.

### Timer and HUD
- Splits with live deltas against your PB, and the map's split triggers from the moment it loads.
- A drag-and-drop HUD editor for the timer, splits, input display, speed and more.

### Run mode and Practice mode
- Practice tools (savestates, trigger zones, segment loops, noclip, timescale) live in Practice
  mode.
- Run mode locks them out and shows whether the run is legal. A run that used them is never saved
  or submitted.

### Faster game, lower input delay
- Performance fixes from p2boost come built in on the Vulkan renderer: shadow, flashlight and
  occlusion work skipped where it can't be seen, and faster loads and restarts.
- Lower input delay: **Low latency** starts each frame just in time when it would wait for the
  graphics card or the display, so what you do reaches the screen sooner.
- Steadier frames: a precise frame limiter that holds your frame cap exactly, and the mouse read
  on its own thread, so a 4000 or 8000 Hz mouse no longer lowers the frame rate.
- NVIDIA Reflex and AMD Anti-Lag 2 as Video settings on graphics cards that have them, and
  vertical sync in a borderless window as well as in fullscreen.
- Every performance row is allowed in runs. The client's own code costs close to nothing per
  frame, and features you turn off cost nothing.

### Mods
- Anything beyond what every runner needs can be a mod built on a stable, versioned API: themes,
  HUD layouts and elements, screens, or native code. See [docs/modding.md](docs/modding.md).
- Mods may use any license. The SDK in [`sdk/`](sdk/) is also MIT.

## Installing

You need Portal 2 on Steam. Download the package for your OS from the
[Releases](https://github.com/aIIison/client/releases) page; `SHA256SUMS.txt` there checks the
downloads. Nothing in the Portal 2 folder or in Portal 2's Steam settings is changed: the client
runs from its own folder and starts the game itself from its own shortcut.

**Windows:** extract `p2sr-client-<version>-win32.zip` anywhere and double-click `Install.cmd`. It
copies the client into `%LOCALAPPDATA%\Programs\P2SR Client` and adds a **P2SR Client** shortcut
to the desktop and the Start menu. Run it again from a newer package to update.

**Linux:** extract `p2sr-client-<version>-linux-x86.tar.gz` anywhere and run `install.sh` from it.
It copies the client into `~/.local/share/p2sr-client` and adds **P2SR Client** to the
applications menu.

You can also add the client to your Steam library as a non-Steam game; the
[install page](https://github.com/aIIison/client/wiki/Install-and-uninstall#add-it-to-your-steam-library-optional) has the steps. To
uninstall, use **Uninstall P2SR Client** in the Start menu (on Linux, `install.sh --uninstall`).
*Settings > General* shows the version you run and where it is installed.

### Building it yourself

**Windows:** Visual Studio 2022 (Desktop C++), CMake 3.24 or newer and PowerShell 7.
**Linux:** Clang (or GCC) with 32-bit multilib, Ninja, CMake 3.24 or newer and PowerShell 7.

```powershell
pwsh scripts/build.ps1
pwsh scripts/install.ps1
```

`build.ps1` builds the client and runs the tests. `install.ps1` copies the client into its own
folder and adds the shortcuts that start Portal 2 through it. `package.ps1` makes the
release packages; [docs/releasing.md](docs/releasing.md) says how a release is cut.

## How it's built

The work is split into waves of independent tasks, so several people, each with their own AI
agent, can build it in parallel. Shared interfaces are frozen first. Every task says which folders
it may touch and which OS it covers, and most can be built and tested without the game. Reverse
engineering is done with REA, and every signature comes with a written note.

New to the code? [docs/map.md](docs/map.md) shows what lives where, how the client runs and where to
add something. Then read [docs/plan.md](docs/plan.md), [AGENTS.md](AGENTS.md) and
[CONTRIBUTING.md](CONTRIBUTING.md).

## License

[GPL-3.0](LICENSE), with an additional permission that lets mods use any license. The mod SDK in
`sdk/` is also [MIT](sdk/LICENSE). See [docs/licensing-mods.md](docs/licensing-mods.md).

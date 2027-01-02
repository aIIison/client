<p align="center">
  <img src="docs/images/main-menu.png" alt="The P2SR Client main menu: your last chamber with its PB, the world record and your rank, and your places on the boards" width="100%">
</p>

<h1 align="center">P2SR Client</h1>

<p align="center">
  <b>A speedrun client for Portal 2, on Windows and Linux.</b><br>
  Take over the world record mid-run, practice coop with a partner who's always online, and get over 2x the performance.
</p>

<p align="center">
  <img src="https://img.shields.io/badge/verifiers-approved-ff8a1f" alt="Approved by the verifiers">
  <img src="https://img.shields.io/badge/platform-Windows%20%C2%B7%20Linux-0d1117" alt="Windows and Linux">
  <img src="https://img.shields.io/badge/renderer-Vulkan-ff8a1f" alt="Vulkan renderer">
  <img src="https://img.shields.io/badge/game-Portal%202-2ea8ff" alt="Portal 2">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-6e7681" alt="GPL-3.0"></a>
</p>

<p align="center">
  <a href="#features">Features</a> ·
  <a href="#installing">Install</a> ·
  <a href="https://github.com/aIIison/client/wiki">Wiki</a> ·
  <a href="https://discord.gg/Y8SS9pyhqe">Discord</a> ·
  <a href="docs/modding.md">Writing mods</a> ·
  <a href="CONTRIBUTING.md">Contributing</a>
</p>

> [!NOTE]
> **The verifiers approved the client, so you can use it for your runs.** The wiki says [what counts as a legal
> run](https://github.com/aIIison/client/wiki/What-counts-as-a-legal-run).

## Features

### Its own front end, from the first frame
The client starts Portal 2 itself and is there before the engine is. No intro videos, no background map: the first
thing you see is its own menu.
- **You never need the console.** Everything has a menu control or a key.
- **Settings that know where you are.** Give a setting its own value in coop, in challenge mode or on a single map.
- **Your setup comes with you.** Bring your binds, settings and splits from SAR, and your PBs, golds and attempts from
  LiveSplit. You see every change first, and you can undo it.

### Challenge Mode
- **The same coop drop every attempt.** Orange used to drop at a slightly different time each try, depending on their
  connection. When you both use the client, it's the same tick every time.
- **Watch any demo on the board.** One click plays it in the game, in coop from either player's side.
- **Race any demo on the board.** Pick a run, and its ghost runs the chamber with you.
- **Find out where you lose runs.** Your history shows which split you reset on most.
- **Stop playing dead runs.** Fall too far behind your PB, and the client can restart for you.
- **Swap hosts in coop.** You both press one button, and the other player hosts.
- **Viewsnaps without a config.** The community's routes for about fifteen maps are built in, and the HUD tells you
  which way to move your mouse.

### Fullgame
- **Watch full runs in the game.** Pick one from the board, and its demos play one after another, with a seek bar and
  the run's timer.
- **See which chapter ends your runs,** and how far your PB is from your sum of best.

### Workshop maps
- **Workshop maps from the menu.** Find, download and play single player maps, with a timer and a PB for each, and go
  straight on to the next one.

### Timer and HUD
- **Compare with anyone.** Your splits run against your PB, your golds, the world record or a run from the board.
- **Draw your own splits.** Place a zone in the level, drag it to size, and it's a split.
- **A HUD you drag into place,** with a separate layout for challenge mode, fullgame and practice.

### Run mode and Practice mode
Practice mode is where you get better:
- **Take over the world record.** Watch it play the chamber, then grab the controls wherever you like. Mess it up, and
  Restart puts you right back there.
- **Play coop with a recorded partner.** A player of the world record joins you. They wait for your
  portals, catch you mid-flight and tell you in chat what they need.
- **Save mid-fling, load mid-fling.** A savestate brings back the whole level, the timer and your splits, with no
  loading screen. It works in online coop too.
- **Restart without a load.** With savestates on, Restart puts you straight back at the start of the chamber.
- **See the route in the level.** A line shows where the world record, or any run you compare with, goes next.

Run mode locks all of it. Before a run starts, it checks your setup against the rules and helps you fix what's wrong.

### Faster game, lower input delay
- **Over 2x the performance** where Portal 2 struggles most.
- **Lower input delay,** with NVIDIA Reflex and AMD Anti-Lag 2 on cards that have them.
- **Shorter loads.** Restarts and map changes skip the loading screen's built-in wait.
- **Use a fast mouse.** Polling rates above 1000 Hz no longer cost you frames.

### Mods
- **Make it yours** with themes, HUD elements and whole screens, or write native code against a stable API.
- **Use any license you like.** [Writing mods](docs/modding.md) gets you started.

## Installing

You need Portal 2 on Steam.

- **Windows:** download the newest `setup.exe` from [Releases](https://github.com/aIIison/client/releases) and run it. If
  a release has none, extract its `win32.zip` and double-click `Install.cmd`.
- **Linux:** run this in a terminal:

  ```sh
  curl -fsSL https://raw.githubusercontent.com/aIIison/client/main/scripts/get.sh | sh
  ```

Then start **P2SR Client** from its new shortcut. It keeps itself up to date.

The client has its own folder and replaces none of the game's files, so Portal 2 still starts as usual from Steam. The
wiki shows how to [add it to your Steam library or remove
it](https://github.com/aIIison/client/wiki/Install-and-uninstall).

### Building it yourself

**Windows:** Visual Studio 2022 (Desktop C++), CMake 3.24 or newer and PowerShell 7.
**Linux:** Clang (or GCC) with 32-bit multilib, Ninja, CMake 3.24 or newer and PowerShell 7.

```powershell
pwsh scripts/build.ps1
pwsh scripts/install.ps1
```

The first builds the client and runs the tests, the second installs it with its shortcuts.

## How it's built

By a few people, each with their own AI agents, working side by side on small tasks. Everything the client knows about
the game comes from reverse engineering, with a written note for every signature.

Want to join in? [docs/map.md](docs/map.md) shows what lives where, and [CONTRIBUTING.md](CONTRIBUTING.md) how to pick
a task.

## License

[GPL-3.0](LICENSE), with an extra permission that lets mods use any license. The mod SDK in `sdk/` is also
[MIT](sdk/LICENSE). See [docs/licensing-mods.md](docs/licensing-mods.md).

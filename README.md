<p align="center">
  <img src="docs/mockups/main.png" alt="P2SR Client main menu mockup: Challenge Mode, Fullgame, Practice, Demos and Settings, with a Continue card for the last chamber" width="100%">
</p>

<p align="center">
  <img src="https://img.shields.io/badge/status-planning-ff8a1f" alt="Status: planning">
  <img src="https://img.shields.io/badge/platform-Windows-0d1117?logo=windows&logoColor=white" alt="Windows">
  <img src="https://img.shields.io/badge/game-Portal%202-2ea8ff" alt="Portal 2">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-6e7681" alt="GPL-3.0"></a>
</p>

<p align="center">
  <b>A speedrun client for Portal 2.</b><br>
  Challenge Mode first, fullgame too. Boots straight into a clean, fast shell with the tools runners actually use.
</p>

<p align="center">
  <a href="docs/plan.md">Plan</a> ·
  <a href="docs/mockups/">Mockups</a> ·
  <a href="docs/style.md">Code style</a> ·
  <a href="AGENTS.md">Working with AI agents</a> ·
  <a href="CONTRIBUTING.md">Contributing</a>
</p>

> [!NOTE]
> **Nothing is built yet.** This repository currently holds the plan, the design mockups and the
> contributor setup. Work is tracked as issues, grouped by wave and milestone.

> [!WARNING]
> **P2SR Client is not approved for Portal 2 speedrun submissions.** Until verifiers approve it,
> do not record runs you may want to submit with it loaded.

## What it is

- **Not a launcher, not a plugin.** `p2sr.exe` starts the game itself with the client already
  loaded before the engine, so it can change things a plugin can't: no intro videos, no menu
  background map, our own menu from the first frame.
- **Challenge Mode built in.** Chamber browser with your PB, the WR gap and attempt history,
  one-key instant restart, PB ghost, auto demos.
- **Run mode and Practice mode.** Practice tools (savestates, triggers, segment loops) live in
  Practice mode. Run mode locks them out and says so on screen.
- **Designed, not bolted on.** One design system across menus and HUD. See the [mockups](docs/mockups/).

<p align="center">
  <img src="docs/mockups/challengemode.png" alt="Challenge Mode browser mockup: chapter tabs, chamber table with PB, WR, gap and attempts, and a detail panel" width="49%">
  <img src="docs/mockups/hud.png" alt="In-run HUD mockup: timer with splits, input display, speed and attempt counter" width="49%">
</p>

## How it's being built

The work is split into waves of independent tasks so several people, each with their own AI
model, can build it in parallel. Shared interfaces are frozen first, every task declares which
folders it may touch, and most tasks can be done and tested without the game.

Start with [docs/plan.md](docs/plan.md), then [AGENTS.md](AGENTS.md).

## License

[GPL-3.0](LICENSE).

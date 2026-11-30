# LiveSplit

This mod connects the client to LiveSplit or LiveSplit One. It starts, splits and stops your
timer with the client's own challenge mode and fullgame times. Game time follows the client's
ticks, so loads and pauses never count. It only sends times and never changes gameplay, so it
is allowed in Run mode.

## LiveSplit (Windows)

1. In LiveSplit, right-click and pick **Control > Start TCP Server**. LiveSplit has to be told
   this again every time it starts. The port is 16834 unless you changed **Server Port** in
   the layout settings.
2. Set LiveSplit to compare against **Game Time** (right-click > Compare Against > Game Time).
3. Start the game through `p2sr`. The main menu shows "LiveSplit connected" once it is
   connected. If LiveSplit isn't running yet, the mod keeps retrying quietly.

## LiveSplit One (Linux, or any browser)

1. Turn on **Use LiveSplit One** in the mod's settings (it is on by default on Linux).
2. In LiveSplit One, open **Connect to Server** and enter `ws://localhost:16834`.
3. Set LiveSplit One's timing method to **Game Time**.

## Splits

- **Challenge mode:** you get one segment per split trigger in the chamber's trigger set, plus
  one for the end of the chamber.
- **Fullgame:** you get one segment per map, or one per chapter with the client's
  `fullgame_chapter_splits` setting.

A reset in the game resets LiveSplit. If LiveSplit connects in the middle of a run, the run
starts there at the current time, and the splits already done are not sent again.

## Settings

| Setting | What it does |
|---|---|
| Send times to LiveSplit | Turns the mod on or off |
| Use LiveSplit One | Waits for LiveSplit One to connect, instead of connecting to LiveSplit's TCP server |
| Host | The computer LiveSplit runs on. For LiveSplit One, the address it connects to |
| Port | 16834 by default, for both programs |

`p2sr_status` and the Mods page show the connection. HUD elements can bind
`{{ livesplit.status }}` and `{{ livesplit.connected }}`.

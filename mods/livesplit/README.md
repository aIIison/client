# LiveSplit

This mod connects the client to LiveSplit or LiveSplit One. It starts, splits and stops your
timer with the client's own challenge mode and full game times. Game time follows the client's
ticks, so loads and pauses never count. It only sends times and never changes gameplay, so it
is allowed in Run mode.

## LiveSplit (Windows)

1. In LiveSplit 1.8.34 or newer, right-click, pick **Settings**, set **Startup Behavior** to
   **Start TCP Server**, and start LiveSplit again. In an older one, pick
   **Control > Start TCP Server** each time it starts. The port is 16834 unless you changed
   **Server Port** in the same settings.
2. Set LiveSplit to compare against **Game Time** (right-click > Compare Against > Game Time).
3. Start the game through `p2sr`. **Settings > Mods & modpacks** says "connected to LiveSplit"
   under the mod once it is. If LiveSplit isn't running yet, the mod keeps retrying quietly.

## LiveSplit One (Linux, or any browser)

1. Turn on **Use LiveSplit One** in the mod's settings (it is on by default on Linux).
2. In LiveSplit One, open **Connect to Server** and enter `ws://localhost:16834`.
3. Set LiveSplit One's timing method to **Game Time**.

## Splits

- **Challenge mode:** you get one segment per split trigger in the chamber's trigger set, plus
  one for the end of the chamber.
- **Full game:** you get one segment per map, or one per chapter with **Split per chapter** on
  (Settings > Full game).

A reset in the game resets LiveSplit. If LiveSplit connects in the middle of a run, the run
starts there at the current time, and the splits already done are not sent again.

## Settings

| Setting | What it does |
|---|---|
| Send times to LiveSplit | Turns the mod on or off |
| Use LiveSplit One | Waits for LiveSplit One to connect, instead of connecting to LiveSplit's TCP server |
| Host | The computer LiveSplit runs on. For LiveSplit One, the address it connects to |
| Port | 16834 by default, for both programs |

The Mods & modpacks page and `p2sr_status` show the connection. HUD elements can bind
`{{ livesplit.status }}` and `{{ livesplit.connected }}`.

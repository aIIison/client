# What counts as a legal run

> The client is **not yet approved for Portal 2 speedrun submissions**. Until verifiers approve
> it, don't record runs you may want to submit with the client loaded. This page says what the
> client itself checks and shows, and what is waiting for approval.

The client doesn't decide what verifiers accept. It tells you, on screen, exactly what is on, and
it keeps runs that clearly aren't legal from being saved or submitted.

## Run mode and Practice mode

The **Run** / **Practice** switch ([The menus](menus.md#run-mode-and-practice-mode)) is the main
control.

- In **Run** mode, everything that changes gameplay is off and locked.
- In **Practice** mode those tools work, and no attempt is saved as a run, counts as a PB or is
  submitted to the boards.

## The run badge

The badge sits at the top right of the menus and in the HUD's **Status chips**. It reads:

| Badge | Meaning |
|---|---|
| **Run · legal** | Nothing the client knows about is in the way |
| **Run · fixes not verified** | Something the client does that verifiers haven't approved yet is on (see below) |
| **Run · modpacks not verified** | A modpack is loaded; verifiers haven't approved modpacks yet |
| **Run · unverified mods** | A native mod is loaded |
| **Run · unverified plugins** | A server plugin such as SourceAutoRecord runs in the game |
| **Run · unverified** | More than one of the reasons above, or the client can't read the game's `sv_cheats` or timescale and so can't vouch for the run |
| **Run · not legal** | `sv_cheats` is on or the game's timescale isn't 1 |
| **Practice** | You are in Practice mode |

## The pre-run check

Click the badge on any screen that shows it (the main menu, Challenge mode, Fullgame, Practice,
Demos or the pause menu) to open the **Pre-run check**. It lists everything about your setup that
is in the way, in two groups:

- **Keeps attempts from counting**: Practice mode, cheats, a changed game speed, game settings the
  client can't read, a server plugin and unverified mods.
- **Counts, but shows as not verified**: each setting verifiers haven't approved yet that is on
  (No shadows on the portal gun), Render scale below 100%, Intensity other than 1.0, and loaded
  modpacks.

Each line has a button that fixes it: **Switch to Run**, **Turn cheats off**, **Set to 1**, **Turn
off**, **Set to 100%**, **Set to 1.0** or **Turn them off**. Some fixes only take effect later, and
the line says when instead: mods switched off go from the next start, and modpacks
switched off in a level come out when you leave the map. A server plugin, or game settings the
client can't read, can't be fixed from inside the game: the line says what to do at the next
start. Use **↑** and **↓** to pick a line, **Enter** to fix it and **Esc** to go back.

With nothing left it says **Run · legal**. The check closes on its own when a level starts from
the menus, or when the game resumes from the pause menu.

## Which attempts count

An attempt is saved, counts as a PB and may be submitted only when the badge has none of: Practice
mode, cheats, a changed timescale, an unknown game setup, unverified plugins or unverified mods.
The **run-finished panel** says "Saved" or "Not saved", with the reason. A run that doesn't count
is also held back from the game's own leaderboard upload, and the panel says "Not submitted to the
boards".

"Fixes not verified" and "modpacks not verified" don't stop an attempt counting. They only tell
verifiers and you that part of the client is waiting for approval.

## What is what

Every feature has a status. This is the table the client works from.

### Allowed in a run

The timer, splits and comparisons, the fullgame timer, autosplitter and load removal, split
triggers, auto demos, the HUD, the ghost and auto-restart, the coop link and lobby, the
leaderboards, the client's own menus, loading screen and console, and keeping your field of view
through loads. The game's own challenge mode popups are hidden, the game's coop score panel is
hidden, the game's own challenge mode timer panel is hidden unless you turn it on, SourceAutoRecord's sync chat lines are kept out of the chat, the game's background
workshop downloads are paused while the client runs, a portal gun that went missing in single
player comes back when the level starts, a coop host (blue) sends heavy props to the partner all
the time so they don't arrive in one stalling burst, and a coop partner stays connected when Steam
can't confirm their logon. **Don't sleep when unfocused** (*Settings > Client > Fixes*) is allowed
too: it only keeps the game at full speed while its window isn't focused. None of these change
gameplay.

Above 1000 fps the stock game counts every frame as at least a millisecond, so game time and
physics run ahead of real time. The client takes that floor out while a level runs, so game time
follows real time at any frame rate; below 1000 fps nothing changes. It is always on, has no
setting, and is allowed in runs (#579).

Every row under *Settings > Client > Performance* is allowed too: the shadow, flashlight,
occlusion, frame limiter, loading and render-queue fixes, and **Newer DXVK**. They are timing-neutral,
measured against wall time ([the verification pass](../verification.md)), and verifiers approved
them on conditions the client meets: Run mode counts **Shadow depth refresh rate** as off below
30 a second, and **No shadows from in-world screens** acts only in the coop hub. The **All
performance fixes** switch turns them all off or on at once.

### Not yet approved: allowed in a run, but the badge says so

- **No shadows on the portal gun** (*Settings > Client > Portal gun*, off by default): it only
  changes how the gun looks to you.
- **Render scale** below 100% and **Intensity** other than 1.0 (*Settings > Video*). At 100% and
  1.0 they don't touch the badge. **Brightness** is the game's own setting and never does.
- **Modpacks**: files mounted over the game's (see [Mods and modpacks](mods.md#modpacks)). Verifiers
  haven't approved them, so while at least one modpack is loaded the badge says "modpacks not
  verified" (or "unverified" next to another reason), and times still count. With none loaded,
  modpacks don't touch the badge.

- **Instant savestates** (*Settings > Client > Practice*): savestates work in Practice mode only,
  but they replace the game's memory manager from its start.

Instant savestates are on by default, so on a stock setup the badge reads **Run · fixes not
verified**. To see **Run · legal**, turn them off (it applies from the next start), keep Render
scale at 100% and Intensity at 1.0, and load no modpack; the [pre-run check](#the-pre-run-check)
does each of these for you.
The badge is about your setup: the client itself isn't approved for submissions to the boards yet.

### Practice only: off in Run mode

Savestates, bookmarks and teleports, noclip, timescale, segment loops, custom EHM (the **Set slot
serial** key), the trigger view and the trigger editor. In Run mode their Settings rows are locked ("Practice mode only") and their keys
do nothing.

### Mods

Content mods are always fine. A native mod turns the badge to "Run · unverified mods" unless
verifiers approve it later. A mod that declares itself practice only is off in Run mode. See [Mods
and modpacks](mods.md).

## Demos carry the proof

Every recorded demo holds verification data: a checksum, the client's version and mode, the run
badge's status, the settings and their changes, game file checksums and the timer's events. It
uses SourceAutoRecord's layout, so verifiers check it with the tools they already have. The
Demos screen shows it for each demo ([Demos](demos.md#verification)).

## Runs follow the speedrun rules

Run mode allows what the main game's speedrun rules allow, no more:

- The fullgame timer counts exactly the ticks the run's demos hold, so a run's time is its demos'
  time.
- The only saves offered for a run are the approved Vault and Container Ride saves that come with
  the client ([Fullgame](fullgame.md)). You can't import your own.
- Coop runs are timed per level, and the rules ask for a full coop progress reset before an online
  run; the lobby has a button for it ([Coop](coop.md)).

# The menus

The client replaces the game's menus with its own. Everything is reachable with the mouse, and
the hints along the bottom of each screen list the keys.

## Main menu

![The main menu](../images/main-menu.png)

The left side lists where you can go:

| Entry | What it opens |
|---|---|
| **Challenge mode** | The [chamber browser](challenge-mode.md): all chambers, PBs, ghosts, instant restart |
| **Fullgame** | The [Fullgame screen](fullgame.md): autosplits, load removal, categories |
| **Practice** | A map list to start any map in [Practice mode](practice.md) |
| **Demos** | The [Demos screen](demos.md): auto-recorded runs and playback |
| **Settings** | [Settings](settings.md): HUD editor, binds, mods |
| **Quit to desktop** | Closes the game |

The right side shows the **Continue** card for the chamber you played last (your personal best,
the world record, your gap to it and your attempts) with a **Resume** button. On a fresh install it
says "Nothing played yet". Under it, **This session** counts your attempts, new PBs and play time,
and **Recent PBs** lists your latest personal bests.

The top right has the run badge (see [What counts as a legal run](legal-runs.md)) and the
**Run** / **Practice** switch. The bottom line shows the client's version and small status dots,
for example for Auto demos and Split triggers.

Keys: the arrow keys move, **Enter** selects, **Tab** switches between Run and Practice,
**F1** opens Settings.

The menu's background drifts through the chambers' pictures. *Settings > Client > Menu > Cycle
chamber pictures* turns that off for one still picture.

## Run mode and Practice mode

The **Run** / **Practice** switch is on the main menu and the pause menu.

- **Run** is for runs. Everything that changes gameplay, such as savestates, noclip and timescale,
  is switched off and locked. The badge says how legal the setup is.
- **Practice** turns those tools on. Nothing you do in it counts as a PB, is saved as a run or is
  submitted to the boards.

A Settings row that only works in Practice shows "Practice mode only: switch with Run / Practice
in the pause menu" while you are in Run mode. Details are in
[What counts as a legal run](legal-runs.md).

## Pause menu

![The pause menu](../images/guide-pause-menu.png)

Esc in a level opens the client's pause menu instead of the game's.

| Entry | What it does |
|---|---|
| **Resume** | Back to the game |
| **Restart chamber** | A new attempt, like the restart key. In a challenge mode chamber, or in any map in practice mode, where it starts the level again from its start |
| **Select chamber** | Another chamber, still in challenge mode. See below |
| **Swap host** | In coop with a partner on the client: you both press it, and the host role goes to the guest. See [Coop](coop.md#swapping-who-hosts) |
| **Settings** | Opens Settings (HUD editor, binds, mods) |
| **HUD layout** | Opens the [HUD editor](hud.md) to drag the HUD's elements into place |
| **Exit to menu** | Leaves the level for the main menu |
| **Quit to desktop** | Closes the game |

The same **Run** / **Practice** switch and the run badge are at the top right. Keys: arrows,
Enter, Esc to resume, Tab to switch mode, F1 for Settings.

### Select chamber

**Select chamber** swaps the entries for a list of chambers. It shows the chapters (or coop
courses when you are in coop) as tabs, a table with **Chamber**, **PB** and **Attempts**, and a
**Load chamber** button (Enter). **Back** returns to the pause menu. You stay in your current
session, so coop partners can change chamber together without a new invite.

In coop only the host chooses. For a guest, and while a demo plays, the entry is greyed out and its
second line says why. See [Coop](coop.md).

## Loading screen

Every load is covered by the client's own loading screen: the map's name, its chapter and a
progress bar, with the run badge. It replaces the game's loading screen.

## Console

The client has its own console in place of the game's. It drops down from the top of the screen.
Open and close it with the key bound to **Console** (Binds > Game). You never need it for normal
play.

It shows the game's output with a **Filter** box, a **Copy** button, a **Clear** button and
**Close**, plus **Jump to the newest line** when you have scrolled up. Typed commands run in the
game's console as usual, with completion. Keys: Enter runs, Tab completes, the up and down arrows
walk the history, Ctrl A selects all, Ctrl C copies, Ctrl F filters, Esc closes. A right click on a
line offers **Copy** and **Select all**.

*Settings > Client > Console > Console height* sets how far down the screen it reaches.

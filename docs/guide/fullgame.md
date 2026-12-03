# Fullgame

![The Fullgame screen](../images/guide-fullgame.png)

The **Fullgame** screen (main menu) times full game, chapter and course runs. It splits on map
changes and removes load time, so your time is the game's own: the time its demos hold.

## Choosing a category

The three tabs **Full game**, **Chapters** and **Courses** switch the list (Left and Right arrows).
Pick a category with the up and down arrows. Each row shows your PB or "No PB yet".

| Tab | Categories |
|---|---|
| **Full game** | **Single Player: No SLA**, **Cooperative: All Main Courses**, **Cooperative: Any%**, **Cooperative: All Courses**, **Solo Co-op** |
| **Chapters** | **Chapter 1: The Courtesy Call** to **Chapter 9: The Part Where He Kills You** |
| **Courses** | **Course 1: Team Building** to **Course 6: Art Therapy**, and the **Solo Co-op Course 1** to **6** versions |

*Settings > Client > Fullgame > Experimental categories* adds **Single Player: SLA** and the
**Chapter 1 SLA** to **Chapter 9 SLA** categories. SLA times menuing, and the client's own menu
makes those times differ from the stock game's.

The **Selected category** card shows your **Personal best**, **Sum of best** and **Attempts**.

**Stats** opens the category's attempt stats in place of the cards: **Attempts**, **Finished**,
**Finish rate**, the **Average** of your last 64 finished runs (at most), your **Best time** and
**Where attempts end**: your reset runs by the chapter split they were heading for, with the one
you reset in most highlighted.
They follow the category you pick. **Close** (Esc) goes back to the cards. A chapter's stats are
those of the setups it starts with now, like its PB.

## Starting a run

**Play** (Enter) starts the category in the current mode, and **Practice** (P) in Practice mode.
**Continue** (C) loads the game's newest save in the current mode.

### The start, and the bundled saves

For **Single Player** full game and chapter 1, the **Start** switch picks how the run begins:

| Start | What it is |
|---|---|
| **New game** | A fresh new game |
| **Container Ride save** | The approved Container Ride save, with the time the rules give it |
| **Vault save** | The approved Vault save, with the time the rules give it |

The two saves are the ones published in speedrun.com's Portal 2 resources. They come with the
client (in its `saves` folder) and are checked when it is installed. There is no way to import
your own save or make one, and no download button. If a save's file is missing (a build without
them), its button is greyed out and a note says "The Vault save is missing from this client:
reinstall it to add it", or the same for the Container Ride.

The same choice is in *Settings > Client > Fullgame > Single player start*, and the category is in
*Settings > Client > Fullgame > Category*.

### Coop categories

An online coop category needs a partner. **Play** on one opens the [coop lobby](coop.md) for a
campaign run, with a **Reset progress** step, since the rules ask for a full coop progress reset
before an online run. **Solo Co-op** runs are listed, but can't be started from the client yet: the
screen says "Solo Co-op runs can't start from the client yet."

## Timing

- The fullgame timer counts the game's ticks from the start rule, on map changes, and **Load
  removal** pauses it while the game loads. Both can be switched off in Settings (**Fullgame
  autosplitter**, **Load removal**).
- **Split per chapter** splits once per chapter, not on every map change.
- Chapter runs time from the chapter's first map to its last map's end. Coop levels are timed
  from the moment the players get their screens back to the transition.
- The **Fullgame timer** element of the [HUD](hud.md) shows the category, time and last split
  against your PB, its possible time save (gold and lit up for a moment when it beats your best
  segment), and the category's sum of best.

## LiveSplit

The built-in LiveSplit mod sends your challenge mode and fullgame times to LiveSplit or LiveSplit
One. See [Mods and modpacks](mods.md).

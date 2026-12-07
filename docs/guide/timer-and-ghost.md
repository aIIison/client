# Timer, splits, comparisons and the ghost

## The timer

In challenge mode the timer counts the game's own ticks, not wall-clock time, so a lag spike or a
slow load never changes your time. It starts and stops on its own. The switch is *Settings >
Client > Timer > Challenge mode timer*.

The **Timer** HUD element ([The HUD](hud.md)) shows the chamber's name with a **CM** tag, the
running time, your gap to the comparison (for example "vs PB 9.20"), and the chamber's splits.

In a fullgame run the **Fullgame timer** element shows the category, the time and the last split
against your PB, with its possible time save and the category's sum of best. How a fullgame run
is started and ended is in [Fullgame](fullgame.md).

## Splits

A split is a named point inside a chamber, like "Entry" or "Button". The client takes them from
the community's split triggers for that map (and from your own, if you made some, see
[Practice mode](practice.md#trigger-view-and-trigger-editor)). While you play, each split shows
its time and how far ahead or behind the comparison you are at that point. The base sets update
once a day unless you turn that off (*Settings > Client > Triggers > Update the community trigger
sets*). The switch for splitting at all is *Split triggers* in the same section.

Like in LiveSplit, the splits also show:

- **Possible time save**: how much faster the segment could have been, its time minus your best
  segment (your gold). A split you haven't reached yet shows your PB's possible time save there.
  It shows a dash until you have a best segment for it.
- **Golds**: a segment faster than your best one is a gold. Its numbers turn gold and the row
  lights up for a moment. Golds are saved only from runs that count (see
  [What counts as a legal run](legal-runs.md)).
- **Sum of best**: your best segments added up, with this run's golds in it and the time from the
  last split to the finish. It shows a dash until every one of them has a best segment. The route is your PB's splits, or the chamber's
  split triggers while you have no PB.

Each of the three has its own switch in the HUD editor ([The HUD](hud.md)).

The **Attempt** HUD element counts the attempt, your session best, your finished attempts and
the segments your resets happened in.

## Comparisons

*Compare against* decides what your splits and your final time are measured against. Set it in
the chamber browser or in *Settings > Client > Timer > Compare against*:

| Choice | What it is |
|---|---|
| **Personal best** | Your best run of the chamber |
| **Best segments** | Your best time for each split, added up |
| **World record** | The board's best run |
| **Board run** | A run you picked on the chamber's **Board** tab with **Compare** |

The comparison's name is shown on the timer ("vs PB", "WR" and so on). With **Board run**, the
Board tab says which run it is and how far its splits got. The golds on the run-finished panel are
splits where you beat your best segment. Your best segments start with the ones the first start
imported from your board runs (see [Challenge mode](challenge-mode.md#your-times-from-the-boards)),
so **Best segments** and the sum of best work before you play a chamber here. After that, the
splits of your board PB count as best segments too wherever you have no faster one.

In coop, the timer also shows your **Partner**'s delta.

## The ghost

The ghost races the run your splits compare against. It is drawn in the world as your own player
model (Chell, or the robot you play in coop) without its textures: one flat, see-through blue,
with a short trail. It fades out as you come close, so it never covers your view. If the game
can't draw the model, the ghost is a flat blue figure with an outline instead. With
**Personal best** it is your own best run; with **World record** or
**Board run** it is that run, built from its demo. It stays that run through restarts and finishes,
until you pick another comparison.

- Switch it with **Ghost** in the chamber browser (or press **G** there), or *Settings > Client >
  Challenge mode > Ghost*. It starts off.
- It stands, runs, crouches and jumps as the run did. A ghost from a board run's demo only stands and
  runs, as demos don't say more.
- A ghost is saved from your PB attempt. A very long attempt keeps its first 30 minutes.
- In coop the ghost is always the robot you play: Atlas races Atlas's run and P-body P-body's. Each has
  its own saved ghost, and a board run uses the demo of the player who was that robot. Without one
  there is no ghost. Your PB time and splits are shared by both.
- The ghost follows the timer. If a run's demo started late, some way into the elevator, the ghost
  waits there until the timer catches up. It also races the run of a demo you watch.
- The ghost never changes your run. It is a drawing only.

## Auto-restart

*Settings > Client > Challenge mode > Restart behind PB pace* restarts the chamber once you fall
behind your PB's pace by the **Auto-restart margin** (0.5 seconds by default). It starts off.

# Practice mode

Practice mode turns on the tools that help you learn a chamber and that a run may not use. It also
turns the game's cheats on for you, and Run mode puts back the value they had before. Nothing you do
in it counts as a PB, is saved as a run or goes to the boards. See [What counts as a legal
run](legal-runs.md).

## Starting practice

- Switch **Run** / **Practice** on the main menu or the pause menu (**Tab**), or
- press **Practice** in the [chamber browser](challenge-mode.md), or **Practice** (P) on the
  [Fullgame screen](fullgame.md), or
- open **Practice** on the main menu. It lists every map under the same chapter pills as
  challenge mode (with **Coop** pills for the courses), a table with **#**, **Map** and **File**,
  and **Start in practice** (Enter). It reopens on the map you started last. A coop map starts
  as Solo Co-op (both robots on your screen) unless you're hosting a coop game, where it starts
  with your partner. The **Challenge mode** switch beside the map starts it in challenge mode,
  with the challenge mode timer; it stays as you leave it. Off, the map starts as in the story.

## A recorded partner

A coop map on the **Practice** screen also has **With a recorded partner**. It starts the map as
Solo Co-op in challenge mode, whatever the switch says, and the other robot replays the partner of a board run: the run chosen on the
chamber's **Board** tab, or the world record. Its demo downloads from the boards, so you need to be
online the first time.

- The partner presses the same keys it pressed in the run, so it walks, jumps, shoots portals and
  presses buttons by the game's own rules.
- If it strays from where the run had it (by more than the **Recorded partner pull-back**
  distance), it's moved back, and a short notice says so. Turn the notice off with **Show partner
  pull-backs**.
- It follows the level's time: after a savestate load it is where the run was at that moment, and a
  restart starts it again. When the run ends, it stands still.
- **Recorded partner's robot** picks which robot it plays (Orange by default); you play the other.

## The tools

Each tool is a key. Set the keys on the [Binds page](binds.md) under **Practice**. The tools
switch on and off in *Settings > Client > Practice* and work only in Practice mode.

| Tool | Binds row | What it does |
|---|---|---|
| Bookmarks | **Save bookmark**, **Load bookmark** | Saves your position, and takes you back to it. The **Bookmark slot** setting (1 to 9) picks which of nine |
| Savestates | **Save savestate**, **Load savestate** | Saves the game, and loads it on the map it was saved on. The **Savestate slot** setting (1 to 9) picks which |
| Noclip | **Noclip** | Fly through walls, or stop |
| Timescale | **Timescale** | Switches between normal speed and the **Practice timescale** setting (0.5 by default, from 0.1 to 10) |
| Segment loops | **Restart segment**, **Loop between bookmarks**, **Loop between splits** | Go back to the start of the looping segment; loop from bookmark 1 to bookmark 2; or loop between two split zones |
| Custom EHM | **Set slot serial** | The next time the entity in the **EHM entity slot** setting is removed, its slot gets the **EHM serial** setting's serial (16384 by default, the one that causes entity handle misinterpretation). The game says which slot changed |

Savestates are kept in memory. They load in a moment without a loading screen, and they work in
challenge mode: the timer and the splits go back too. Each one takes about 350 MB of memory and
lasts until you change the map or quit. If that can't start, `p2sr_status` says why, and savestates
use the game's own save files instead: slower, and not in challenge mode.

In Solo Co-op (split screen) a savestate holds both robots, so it works there too. In online coop
it doesn't: your partner's game keeps going and couldn't follow a load.

There is no setting for this: savestates only work in Practice mode, so they don't affect the run
badge.

**Loop between splits** uses the two split zones named in *Settings > Client > Practice*:
**Loop start split** (**First split zone** by default) and **Loop end split** (**Next split zone**
by default). The lists show the current map's splits. The key starts the loop, or ends one that is
running.

## Trigger view and trigger editor

Split triggers are the zones that time your splits. In Practice mode you can see and edit them.

**Trigger view** (*Settings > Client > Triggers > Show triggers*, off at first) draws the zones in the world.
The ones your splits are tied to are drawn in the accent blue with their name, and the part of a
zone that lies behind a wall is dimmed with dashed edges. **Show every map trigger** also draws
every other trigger of the map in grey. (Linux draws zones only, for now.)

**Trigger editor** opens with the **Trigger editor** key (Binds > Triggers, F7 by default). The
game shows through the left side; the panel on the right has:

- **SPLITS, IN ORDER**: the rules, with **Zone where I stand**, **Up**, **Down** and **Remove**.
  The **Drop a split zone** key (F8 by default) also drops a zone where you stand.
- **SELECTED**: the chosen rule's kind (**Start**, **Split** or **Stop**) and **Turn left** and
  **Turn right**. Click a zone, a map trigger or its name in the world to select its rule. Drag a face's handle in the world to resize a zone, or its centre to move it.
- **Inputs**: opens a panel beside the editor. Play the map and the entity inputs that fire show
  there; click one to split on it.
- **Save and test**, **Hide** (the zones stay drawn), **Stop editing** and **Share**. An
  **Unsaved** tag shows while you have changes.

Switching to Run mode closes the editor, drops what you haven't saved and clears the zones from
the screen.

### Sharing a trigger set

**Share** opens a panel over the game, like the HUD editor's (see
[Sharing a layout](hud.md#sharing-a-layout)).

- **Export** names the set you are editing and gives it as a code (**Copy code**, one line
  starting with `p2sr.triggers.`) or as a `.p2sr-triggers.txt` file in the `shared` folder of
  your P2SR Client data folder (**Save as file**). Unsaved changes are included.
- **Import** reads a code (**Paste code**) or one of the files listed from the `shared` folder.
  The set must be for the map you have loaded. Its zones show in the world at once and the
  panel says how many rules and splits it has; change its name if you like. **Import** saves it
  as your own set for this map, the same as **Save and test**, and the next attempt uses it.
  **Close** puts back the set you were editing.

An imported set is your own set from then on: it is listed on the Triggers page, **Revert to
base** removes it, and it times your runs in Run mode like a set you made yourself. Importing is
part of the trigger editor, so it works in Practice mode only. A code that is cut short or
changed, one for another map or for a HUD layout, or one made by a newer version of the client
is refused with a line saying why, and your set stays as it was.

Your own sets for a map are listed in *Settings > Triggers*, see [Settings](settings.md#triggers-page).

# Binds

![The Binds page](../images/guide-binds.png)

*Settings > Binds* is the one page for every gameplay key, the client's actions included.

## How the keys are saved

Each key you set here is the **game's own bind** for that action. The game keeps it in its own
configuration, like a key you set in the stock options, and the client writes nothing of its own
for it. That means the keys work the same with or without the client's screens, and a key you set
here also shows up if you look at the game's binds some other way.

Keys used inside the client's own screens (arrows, Enter, Esc, a screen's shortcut letters) are
fixed and are not on this page.

## Changing a key

Each action lists the keys it has. An action can have several.

- **Add key**: click it, then press a key, a mouse button or the mouse wheel. The button says
  **Press a key** while it waits, and Esc cancels.
- The small **x** on a key removes just that key.
- **Clear** removes all of the action's keys. A row with none says **Not bound**.
- A row shows more than four keys as "+N".
- One key can do several things. Adding a key that is in use keeps what it did, and an **Also** line
  under the row lists the rest ("W: Remote view"), commands the page doesn't know included. The
  **x** there takes one of them off the key, and **Clear W** empties the key.
- The client lets go of every held action when the key goes up. Without the client the game only
  lets go of the first one.

The search box at the top finds an action by name, and every other setting too. The sections
on the left jump between the groups below.

## The actions

| Section | Actions |
|---|---|
| **Movement** | **Move forward**, **Move back**, **Move left**, **Move right**, **Jump**, **Duck** |
| **Portal gun** | **Fire blue portal**, **Fire orange portal** |
| **Interaction** | **Use**, **Zoom** |
| **Run** | **Restart**: restarts the challenge mode chamber the way the game's own Restart does (R by default). In practice mode it restarts any map from its start, challenge mode or not. Outside challenge mode in run mode it restarts the fullgame run |
| **Practice** | **Save bookmark**, **Load bookmark**, **Save savestate**, **Load savestate**, **Noclip**, **Timescale**, **Restart segment**, **Loop between bookmarks**, **Loop between splits**, **Set slot serial**. Practice mode only, see [Practice mode](practice.md) |
| **Triggers** | **Trigger editor** (F7 by default) and **Drop a split zone** (F8 by default). Practice mode only |
| **Coop** | **Ping**, **Gestures**, **Remote view** (your partner's view), **Voice chat**, **Chat**, **Team chat** |
| **Game** | **Quick save**, **Quick load**, **Pause**, **Screenshot**, **Console** (opens and closes the console, the client's own while its console is on) |

Keys you gave to Settings rows are listed under **Setting binds**. You can clear them there or from
the row's own menu ([Settings](settings.md#a-rows-menu-where-it-acts-and-its-keys)). A row goes away
when its last key is cleared.

Practice keys that are not bound do nothing. They are unbound until you pick them.

## If you used an older build

Keys that earlier builds kept in the client's own settings (the restart key, the practice keys and
the trigger editor keys) are moved to the matching game bind once, the first time a level starts,
and the old setting is cleared. The key then works as it did before.

Earlier builds bound **Quick save** and **Quick load** to commands the game doesn't have. Those keys
get the right command the first time a level starts; whatever else they do stays.

## The other pages next to it

*Settings > Controls* has only the mouse: **Mouse sensitivity**, **Invert mouse** and **Raw
input**. See [Settings](settings.md).

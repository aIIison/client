# The HUD and the HUD editor

![The HUD in a challenge mode chamber](../images/guide-hud.png)

The HUD is the set of small panels drawn over the game while you play. The switch for all of it
is *Settings > Client > HUD > HUD*.

## The elements

| Element | What it shows |
|---|---|
| **Timer** | The chamber's name, the time, your gap to the comparison, the splits with their possible time save and golds, and the sum of best (challenge mode only) |
| **Status chips** | The run badge ("Run · legal" and so on) and a "Recording demo" chip while a demo records |
| **Inputs** | The keys and buttons you hold: W, A, S, D, Space, Duck, M1 and M2 |
| **Speed** | Your speed in u/s, with a meter, and the horizontal and vertical parts |
| **Attempt** | The attempt number, session best, finished attempts, and resets by segment (challenge mode only) |
| **Fullgame timer** | In a fullgame run: the category, the time, the last split against your PB with its possible time save, and the sum of best |
| **Position** | Where you are: X, Y and Z in world units |
| **Angles** | Where you look: pitch and yaw (roll too, if you turn it on) in degrees |
| **Velocity** | Your velocity along X, Y and Z in u/s; the Speed element shows its length |
| **Performance** | Your frame rate; turn on more to see the frame time, the 1% low, the slowest and fastest frames, and graphs of the frame time and frame rate |
| **Jump stats** | Practice only. Your last jump: the speed you gained or lost in the air, your takeoff speed, and how far and how high it went |
| **Strafe sync** | Practice only. How well your mouse turns matched your strafe keys during the jump, in percent |
| **Coop connection** | Coop only. Your ping, packet loss and choke to your partner. It says **Good**, or **Lagging** in orange when the connection is the problem |

While a demo plays, the HUD shows the recorded run ([Demos](demos.md#the-hud-while-you-watch)).

A new HUD shows the timer (or the fullgame timer), the status chips and, in coop, the coop
connection. Inputs, Speed, Attempt, Position, Angles, Velocity, Performance, Jump stats and
Strafe sync are off at first. To add one, open the HUD editor, click **Add element** and turn
it on. A HUD you set up before keeps the elements it had.

### Jump stats and strafe sync

These two help you learn movement, so they only exist in the **Practice** layout: the editor's
picker lists them only while you edit that layout, and they never show in a run.

A jump starts when you leave the ground going up (walking off a ledge isn't one) and ends when
you land. **Gain** is your horizontal speed on your last tick in the air minus your **Takeoff**
speed on your first, in u/s: positive (blue) when air strafing sped you up, negative (orange)
when you lost speed. **Distance** is how far you landed from where you left the ground,
measured flat, and **Height** how far above that point you got, both in units. They show once
you land and stay until the next jump lands.

**Sync** counts every tick in the air where you held a strafe key or turned your view, and
shows the share of them where you did both the same way: turning left while holding the left
strafe key, or right with the right one. 100% means every turn had its key and every key its
turn. It updates live during a jump and keeps the last jump's number after you land.

Both read the game a tick at a time, so they need a frame rate of at least 60 to see every tick.

[Mods](mods.md) can add elements of their own; they show up in the editor too.

The Inputs element's **Shortest press shown** option, in the HUD editor, keeps every press lit
for at least that many milliseconds (0 to 1000, 100 by default; 0 shows the game's ticks exactly),
so a one-tick press such as a scroll-wheel jump stays visible. Like the element's other options it
is kept per layout. A value set before it moved there (Settings > HUD) carries over.

In coop the HUD works for both players, host and guest.

## One layout per mode

There are three layouts: **Challenge mode**, **Fullgame** and **Practice**. The client uses the one
that fits what you are playing, and you can place and set up the elements differently in each.

## The HUD editor

![The HUD editor](../images/guide-hud-editor.png)

Open it from the pause menu with **HUD layout**, or from *Settings > Client > HUD* with the **Edit
layout** button.

Every element the layout shows has a frame with its name; hidden elements aren't drawn. **Drag** an
element to move it; it snaps to the screen's
edges, the centre lines, a safe margin and to other elements, with guides showing what it lines up
with. Elements always stay on the screen: one dropped past an edge, or made bigger next to one, moves
back inside.

The bar (at the top; it moves to the bottom when an element sits in its way) has:

| Control | What it does |
|---|---|
| **Challenge mode** / **Fullgame** / **Practice** | Picks the layout to edit. A dot marks the one **In use now** |
| **Edit all layouts** | While it is on, every change lands in all three layouts at once: adding, removing, moving, resizing, restyling and resetting. The other two layouts light up to show it. A move or an option changes only that in the others, so an element hidden there stays hidden |
| The selected element's name and position | Shows where it is |
| Arrow keys (**Nudge**) | Move the selected element one pixel, ten with Shift |
| **Reset** | Puts the selected element back to its default place and options |
| **Copy to all** | Copies the selected element's place, visibility and options into the other two layouts |
| **Remove** (**Delete**) | Hides the selected element in this layout. Bring it back with **Add element** |
| **Add element** | Opens the element picker (see below) |
| **Reset layout** | Puts every element of this layout back (**Reset all layouts** with **Edit all layouts** on) |
| **Copy to all layouts** | Makes the other two layouts exactly like this one. **Cancel** undoes it |
| **Share** | Exports this layout or imports someone else's (see below) |
| **H** (**Hide**) | Hides the bar so you can see the layout. **H** again shows it |
| **Cancel** | Closes and puts every layout back as it was when you opened the editor. **Edit all layouts** is off again the next time it opens |
| **Done** | Saves and closes |

Hold **Alt** while dragging to move freely without snapping. **Tab** selects the next element.

### Adding elements

![The element picker](../images/guide-hud-picker.png)

**Add element** opens a list of every element there is: the client's own under **P2SR Client**,
then each mod's under its name, with how many of them are on. Type in the search box to find an
element by its name or its mod's; scroll the list with the mouse wheel. The switch beside an
element shows or hides it in the layout you are editing: one you turn on appears where it was
last placed (its default place the first time) and is selected, ready to drag. With **Edit all
layouts** on, each switch applies to all three layouts instead, and the picker says so. **Escape**
closes the picker.

### Sharing a layout

**Share** opens a panel over the middle of the screen with two sides.

**Export** names the layout you are editing (its own name, or "Challenge mode layout" and so on
the first time) and gives it to you two ways:

- **Copy code** puts a short code on the clipboard, one line starting with `p2sr.hud.`. Paste it
  in a chat or anywhere else.
- **Save as file** writes the same code to a `.p2sr-hud.txt` file in the `shared` folder of your
  P2SR Client data folder. **Show folder** opens that folder.

The code holds every element of the layout: whether it shows, where it sits and its options.

**Import** reads a code with **Paste code** (copy it first), or a file: the newest files in the
`shared` folder are listed, so to import a file someone sent you, put it there and click it.
The layout you are editing shows the import at once. The panel says how many of its elements
show, and lets you change its name. **Import** keeps it in the layout you are editing (**Done**
saves it as usual); **Close** puts back what was there.

What an import never does:

- It changes only the layout you are editing, and only the elements the code names. Your other
  elements stay as they are, and elements from mods you don't have are left out.
- Practice-only elements (jump stats and strafe sync) stay hidden outside the **Practice**
  layout, as they always are.
- A code that is cut short, changed, made for something else (a trigger set) or made by a newer
  version of the client is refused, with a line saying why, and nothing changes.

## Element options

![The options panel for the timer](../images/guide-hud-options.png)

Select an element and the **options panel** opens beside it, on the side of the screen away from
the element. Every change shows at once and is saved with the layout you are editing, so an
element can look different in each layout. **Cancel** puts the options back too.

Every element has these, the fullgame timer and mods' elements included:

| Option | What it does |
|---|---|
| **Size** | Makes the element smaller or larger (50% to 200%). It grows from the corner or edge it is attached to |
| **Opacity** | Makes the whole element see-through (20% to 100%) |
| **Background** | Turns the dark panel behind the element on or off. Without it the text gets a soft shadow |

And each one has its own:

| Element | Options |
|---|---|
| **Timer** | **Chamber name**, **Pace** (your gap to the comparison), **Comparison** (the "vs PB 9.42" line), **Splits shown** (0 to 16; the next split always stays in view), **Decimal places** (1 or 2), **Sum of best**, **Possible time save**, **Gold highlight** |
| **Status chips** | **Run status**, **Recording demo** |
| **Inputs** | **Movement keys** (W, A, S, D), **Jump**, **Duck**, **Mouse buttons** |
| **Speed** | **Meter**, **Horizontal speed**, **Vertical speed**, **Meter full at** (the speed that fills the meter, 500 u/s by default) |
| **Attempt** | **Attempt number**, **Session best**, **Finished**, **Resets**, **Reset segments** |
| **Fullgame timer** | **Sum of best**, **Possible time save**, **Gold highlight** |
| **Position**, **Velocity** | **X**, **Y**, **Z**, **Decimal places** (0 to 3, 2 by default; Run mode shows at most 2, as the speedrun rules allow), **Title**, **Axis labels**, **Layout** (**Column** or **Row**, all on one line) |
| **Angles** | **Pitch**, **Yaw**, **Roll** (off by default), and the same **Decimal places**, **Title**, **Axis labels** and **Layout** |
| **Performance** | **FPS** (on by default), **Frame time**, **1% low**, **Min / max**, **Frame time graph**, **FPS graph**, **Graph length** (2 to 10 s, 5 by default), **Frame time graph top** (20 ms by default), **FPS graph top** (300 by default), **Title**, **Labels**, **Layout** |
| **Jump stats** | **Speed gain**, **Takeoff speed**, **Distance**, **Height**, **Title**, **Labels**, **Layout** |
| **Strafe sync** | **Title** |

The Performance element's FPS and frame time average the last half second, and its 1% low (the
rate of your slowest 1% of frames) and min / max cover the last five seconds. The numbers change
four times a second. The frame time graph shows the slowest frame of each 1/30 s, so a stutter
stands out; anything past a graph's top is drawn at the top.

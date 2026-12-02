# The HUD and the HUD editor

![The HUD in a challenge mode chamber](../images/guide-hud.png)

The HUD is the set of small panels drawn over the game while you play. The switch for all of it
is *Settings > Client > HUD > HUD*.

## The elements

| Element | What it shows |
|---|---|
| **Timer** | The chamber's name, the time, your gap to the comparison and the splits (challenge mode only) |
| **Status chips** | The run badge ("Run · legal" and so on) and a "Recording demo" chip while a demo records |
| **Inputs** | The keys and buttons you hold: W, A, S, D, Space, Duck, M1 and M2 |
| **Speed** | Your speed in u/s, with a meter, and the horizontal and vertical parts |
| **Attempt** | The attempt number, session best, finished attempts, and resets by segment (challenge mode only) |
| **Fullgame timer** | In a fullgame run: the category, the time and the last split against your PB |
| **Position** | Where you are: X, Y and Z in world units |
| **Angles** | Where you look: pitch and yaw (roll too, if you turn it on) in degrees |
| **Velocity** | Your velocity along X, Y and Z in u/s; the Speed element shows its length |

Position, Angles and Velocity are off at first. To add one, open the HUD editor, turn on **Show
hidden**, select the element and turn on **Visible**.

[Mods](mods.md) can add elements of their own; they show up in the editor too.

*Settings > Client > HUD > Inputs: shortest press shown* keeps every press lit on the Inputs
element for at least that many milliseconds (100 by default; 0 shows the game's ticks exactly),
so a one-tick press such as a scroll-wheel jump stays visible.

In coop the HUD works for both players, host and guest.

## One layout per mode

There are three layouts: **Challenge mode**, **Fullgame** and **Practice**. The client uses the one
that fits what you are playing, and you can place and set up the elements differently in each.

## The HUD editor

![The HUD editor](../images/guide-hud-editor.png)

Open it from the pause menu with **HUD layout**, or from *Settings > Client > HUD* with the **Edit
layout** button.

Every element shows a frame with its name. **Drag** an element to move it; it snaps to the screen's
edges, the centre lines, a safe margin and to other elements, with guides showing what it lines up
with. Elements always stay on the screen: one dropped past an edge, or made bigger next to one, moves
back inside.

The bar (at the top; it moves to the bottom when an element sits in its way) has:

| Control | What it does |
|---|---|
| **Challenge mode** / **Fullgame** / **Practice** | Picks the layout to edit. A dot marks the one **In use now** |
| The selected element's name and position | Shows where it is |
| **Visible** | Shows or hides the selected element |
| Arrow keys (**Nudge**) | Move the selected element one pixel, ten with Shift |
| **Reset** | Puts the selected element back to its default place and options |
| **Show hidden** | Draws the hidden elements, dimmed, so you can bring them back |
| **Reset layout** | Puts every element of this layout back |
| **H** (**Hide**) | Hides the bar so you can see the layout. **H** again shows it |
| **Cancel** | Closes and puts every layout back as it was when you opened the editor |
| **Done** | Saves and closes |

Hold **Alt** while dragging to move freely without snapping. **Tab** selects the next element.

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
| **Timer** | **Chamber name**, **Pace** (your gap to the comparison), **Comparison** (the "vs PB 9.42" line), **Splits shown** (0 to 16; the next split always stays in view), **Decimal places** (1 or 2) |
| **Status chips** | **Run status**, **Recording demo** |
| **Inputs** | **Movement keys** (W, A, S, D), **Jump**, **Duck**, **Mouse buttons** |
| **Speed** | **Meter**, **Horizontal speed**, **Vertical speed**, **Meter full at** (the speed that fills the meter, 500 u/s by default) |
| **Attempt** | **Attempt number**, **Session best**, **Finished**, **Resets**, **Reset segments** |
| **Position**, **Velocity** | **X**, **Y**, **Z**, **Decimal places** (0 to 3, 2 by default), **Title**, **Axis labels**, **Layout** (**Column** or **Row**, all on one line) |
| **Angles** | **Pitch**, **Yaw**, **Roll** (off by default), and the same **Decimal places**, **Title**, **Axis labels** and **Layout** |

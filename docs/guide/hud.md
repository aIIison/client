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
| **Attempt** | The attempt number, session best, finished attempts, resets by segment, and a reminder of the restart key (challenge mode only) |
| **Fullgame timer** | In a fullgame run: the category, the time and the last split against your PB |

[Mods](mods.md) can add elements of their own; they show up in the editor too.

*Settings > Client > HUD > Inputs: shortest press shown* keeps every press lit on the Inputs
element for at least that many milliseconds (100 by default; 0 shows the game's ticks exactly),
so a one-tick press such as a scroll-wheel jump stays visible.

In coop the HUD works for both players, host and guest.

## One layout per mode

There are three layouts: **Challenge mode**, **Fullgame** and **Practice**. The client uses the one
that fits what you are playing, and you can place the elements differently in each.

## The HUD editor

![The HUD editor](../images/guide-hud-editor.png)

Open it from the pause menu with **HUD layout**, or from *Settings > Client > HUD* with the **Edit
layout** button.

Every element shows a frame with its name. **Drag** an element to move it; it snaps to the screen's
edges, the centre lines, a safe margin and to other elements, with guides showing what it lines up
with.

The bar (at the top; it moves to the bottom when an element sits in its way) has:

| Control | What it does |
|---|---|
| **Challenge mode** / **Fullgame** / **Practice** | Picks the layout to edit. A dot marks the one **In use now** |
| The selected element's name and position | Shows where it is |
| **Visible** | Shows or hides the selected element |
| Arrow keys (**Nudge**) | Move the selected element one pixel, ten with Shift |
| **Reset** | Puts the selected element back to its default place |
| **Show hidden** | Draws the hidden elements, dimmed, so you can bring them back |
| **Reset layout** | Puts every element of this layout back |
| **H** (**Hide**) | Hides the bar so you can see the layout. **H** again shows it |
| **Cancel** | Closes and puts every layout back as it was when you opened the editor |
| **Done** | Saves and closes |

Hold **Alt** while dragging to move freely without snapping. **Tab** selects the next element.

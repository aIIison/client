# What the screens look like

How each screen is laid out and what it shows. The parts they are made of, with their sizes and colours, are in the theme's
[README](../src/ui/theme/README.md); formats, texts and motion are in [style.md](style.md#ui).

[mockups/menus.html](mockups/menus.html) and [mockups/hud.html](mockups/hud.html) are the drawings the screens were built
from. They open in a browser: `menus.html?s=menu`, `cm`, `set`, `keys` or `keys2`, and `hud.html?s=run`, `coop`, `all`,
`states`, `edit` or `add`. Where a drawing and this page differ, this page is right.

`python scripts/screens.py <folder>` photographs the real screens.

## What holds everywhere
- **Clean, and it still pops.** One condensed typeface, large names and times, few boxes. No glow, neon, light streaks,
  shadows on boxes, rounded cards or slanted giant letters.
- **The picture stays open.** Text stands at the edges, and only the ground behind it is darkened, so lightly that the picture
  shows through. Nothing covers the middle of a menu.
- **Pictures are sharp and full of contrast.** Only the chambers' are softened, like a photo out of focus with its lights as
  small discs, as many screens are larger than they are. Where a player picks a map, and while it loads, the map's own
  picture shows; every other screen shows one of the game's pictures. Both get deeper darks and more colour, but what is
  bright keeps its detail.
- **A slight tilt, only in the menus.** The key map, the HUD, its editor, popups and everything over the running game are flat.
- **Only what a runner wants to see, and every function.** Labels, repeated numbers and explanations can go. Something a player
  can do never goes, and never hides until a row is pointed at.
- **White is where you are.** A white bar with dark text is what is selected or focused. A quiet fill is the current page or the
  player's own row. Blue is the one main action and a switch that is on. Light blue is ahead, orange is behind or a warning, gold
  is a gold.
- **Ranks keep the boards' colours** (`ui/rank_colour.h`). Gaps and world records have none.
- **Words before icons.** A button says what it does unless its icon is known from every player: play, compare, delete, a star.
- **Every question and dialog ends the same way.** The button that leaves comes first, the main action last, at the far right. It
  says Close where nothing is lost and Cancel where leaving drops something, with Esc on it wherever Esc works.
- **One name for one thing.** Board, Your runs, Race against, Back, and Move for the arrow keys, on every screen.

## Boards
Every board has the same row: rank, picture and name (or both names of a pair), play for its demo, compare, time. The buttons are
always there and stand as far from the time on every board. A run without a demo leaves the place of its play button empty. There
are no video buttons.

The full game's board is the one exception. Its runs come from speedrun.com, which has no splits to race, so they have no compare;
play stands only where the client can get both players' demos. It has no Steam pictures either.

## Main menu
- Top left the mark and the name. Top right the run's state, then Run and Practice.
- Left: Challenge mode, Full game, Practice, Workshop, Demos, Settings, and Quit in smaller letters.
- Bottom left the last chamber in large letters: Resume, personal best, world record, gap and rank.
- Bottom right the player: picture, name, role, the challenge mode rank, and their full game times with ranks.
- Behind it the game's own menu and loading pictures change slowly, read from the player's game.
- Left out on purpose: whether demos and split triggers are on, and the last chamber's attempts. The run's state at the top says
  when something is wrong, and Settings and the chamber's own page have the rest.

## Challenge mode
- Left the chapters and chambers, each with PB, rank and gap.
- Right the chamber: its times, then its board or the player's own runs with the PB history and the attempts.
- Below the board what to race: PB, WR or golds, as three words. A run picked on the board is raced with its compare button.

## Settings
- Left the pages in four groups: Favourites; Video, Audio, Keys & mouse, HUD & crosshair; Full game, Coop, Viewsnaps, Split
  triggers, Demos & boards; Performance, Mods & modpacks, Import, General. The open page lists its sections.
- In the middle the rows: name left, control right. A changed value has an arrow that resets it.
- Bottom right, on the picture, what the picked row does and which keys change it.
- Every control ends on the same line.

## Key map
- The whole keyboard with what each key does on it, then the mouse or the number pad. Tags on a key say that it works in one place only
  or does two things.
- Above it the places a key can work in, the search, and Keyboard or List.
- Below it everything a key can do, with filters, and beside it what the picked key does and what can be changed about it.

## HUD
- Dark, square, half see-through panels without borders. The digits all have one width, so nothing shakes.
- **Timer:** the chamber and its PB in one line, the time with smaller hundredths, the delta at its right, then the splits. The current
  split has a quiet fill from edge to edge and shows its target. In coop a column for each player, or two chips where each has a split
  of their own.
- **Status:** whether the run is legal, unverified (gold) or not legal (solid orange), then a red dot while a demo records.
- **Inputs:** a square for each key without a panel around them; a pressed one is white.

## HUD editor
- The picked element has a white outline, its name and a handle; the others a thin outline. Its options stand at the right, under Look
  and Content.
- One bar at the bottom holds the layouts, what goes for all of them, Add element, Share, Undo, Hide, Cancel and Done, each with its key.

# Settings

Open **Settings** from the main menu, or from the pause menu (F1 works on both). **Esc** goes back
and the **Close** button leaves.

## How the screen works

The left side lists the pages, in this order: **Client**, **Video**, **Audio**, **Controls**,
**Binds**, **Mods**, **Modpacks**, **Triggers** and **About**. **Client** has the sections below
it. Pick one to show it.

- **Search all settings** at the top of the page finds rows on every page: the client's own
  sections and mods, **Video**, **Audio**, **Controls** and **Binds**. It looks at a row's name,
  its description and its section, and every word you type has to appear somewhere ("hud scale"
  and "scale hud" find the same row). Pages without rows of their own, like **Triggers**, are
  found by their name. Matches are grouped by page, then by section; "No settings match your
  search." means nothing matched.
- Click a match, or move to it with Tab or the arrow keys and press Enter, to open its page at its
  section. The row stays highlighted until you pick another section or page. Enter in the search
  box opens the first match. **Esc** clears the search; with no search, it goes back.
- **Numbers** can be typed: click anywhere on the row. Enter or clicking away keeps the number, **Esc**
  puts the old one back. **Up** and **Down** step it like **-** and **+**; hold **Shift** (or use
  **Page Up** and **Page Down**) for ten steps at once, **Alt** for a tenth of one. The HUD layout
  editor's numbers work the same way.
- **Ctrl+F** jumps to the search box, here and on every other screen that has one. The search box
  on **Video**, **Audio**, **Controls** and **Binds** is the same one.
- A switch toggles with a click. A number has **-** and **+** buttons and can also be typed:
  press Enter or leave the field to apply it. A choice opens a dropdown.
- **Reset** on a row puts that setting back to its default.
- A grey row is locked. Its note says why: "Practice mode only: switch with Run / Practice in the
  pause menu", or "Unavailable: ..." with the reason the feature couldn't start in this game
  session. A row marked "Not approved for runs yet: while it's on, the run badge says so" works,
  but the run badge will say so while it is on ([What counts as a legal run](legal-runs.md)).
- Changes are saved at once.

### A row's menu: where it acts, and its keys

Right-click a row, or use the arrow button at its right end, for its menu. Keyboard and controller
reach the same button: move to it and press Enter. In the open menu, Up and Down move, Enter or
Space picks, and Esc closes it.

**Only in** limits where the row acts. There are three groups, and you can tick any mix:

- **Single player** or **Coop**
- **Blue** or **Orange**: the coop colour you play. The host is blue and the partner is orange. In
  splitscreen you count as both.
- **Challenge mode**, **Fullgame** or **Practice**. Practice means Practice mode is on, whatever
  you play.

Ticks in the same group are alternatives, and every group you ticked has to match. **Coop** plus
**Orange** means "only when I play orange in coop". **Anywhere** clears all the ticks. A limited
row shows where it acts as a tag next to its name. Where its limit doesn't match, the row acts
as off, or at its default for a number. Its note then says "Off here: it acts only in Coop", for
example. The row keeps its one value and its limit, both saved with your settings. At the menu
only the mode is known, so the colour and player ticks wait for the level to load.

**Bind** gives an on/off row a key:

- **Toggle** switches the row, like clicking it.
- **On while held** keeps the row on for as long as the key is down.
- **Off while held** keeps the row off for as long as the key is down.

A number row has one bind instead, **Switch between two values**: type the two values, then press
the key. Each press changes the row to the other value, and it stays there. The number rows on the
game option pages, such as the field of view, have it too, as a **Bind** button.

Picking one opens [Binds](binds.md) at **Setting binds**, already waiting for the key. Those keys
are listed there with every other key, so you can change or clear them later. A bound row's menu
shows its keys too, with a **Remove** entry for each one and **Remove all binds** when there are
several. A held key wins over
the row's limit. It never wins over Run mode: a practice-only row stays off in Run mode whatever
you hold, and a run's demo records what was really on.

Some rows have a smaller menu or none. **Newer DXVK** has none, because it applies at the next
start. **Demos to keep** and **Demo cache size (MB)** have none, because a limit could delete
demos. Choice and text rows have none either. **All performance fixes** offers only **Toggle**.

## Client

### Timer
| Row | What it does |
|---|---|
| **Challenge mode timer** | Times challenge mode runs from the game's ticks, with splits and comparisons |
| **Game's challenge mode timer** | Shows the game's own Portals and Time panel in challenge mode chambers, next to the client's timer. Off by default |
| **Compare against** | What the splits and final time are measured against: **Personal best**, **Best segments**, **World record** or **Board run** ([details](timer-and-ghost.md#comparisons)) |

### Challenge mode
| Row | What it does |
|---|---|
| **Restart behind PB pace** | Restarts the chamber once you fall behind PB pace. Off by default |
| **Auto-restart margin** | How many seconds behind your PB you must be for that restart (0 to 60, 0.5 by default) |
| **Ghost** | Races the run your splits compare against. Off by default |
| **Coop link** | Shares the timer and splits with a coop partner who also uses the client |

### Fullgame
| Row | What it does |
|---|---|
| **Fullgame autosplitter** | Splits fullgame runs automatically on map changes |
| **Load removal** | Pauses the fullgame timer while the game loads |
| **Solo Co-op: only your robot's view** | In split screen, the robot you control fills the screen instead of half of it; the Switch robot key switches the view with the controls. While it shows, the game's picture-in-picture option (`ss_pipsplit`) is set to 2 and put back afterwards. On by default |
| **Category** | The category runs are timed and kept under ([Fullgame](fullgame.md)) |
| **Split per chapter** | Splits once per chapter instead of on every map change |
| **Experimental categories** | Adds Single Player SLA and its chapters to the categories. Menuing is timed there, and the client's own menu makes those times differ from the stock game's |
| **Single player start** | How Single Player and chapter 1 runs start: **New game**, **Container Ride save** or **Vault save** |

### Practice
These work in Practice mode only. See [Practice mode](practice.md).

| Row | What it does |
|---|---|
| **Savestates** | Save and load the player's position and state |
| **Bookmarks** | Bookmark positions and teleport back to them |
| **Noclip** | Fly through walls |
| **Timescale** | Slow the game down or speed it up |
| **Segment loops** | Replay one segment of a chamber in a loop |
| **Recorded partner** | Offers **With a recorded partner** for coop maps on the Practice screen (on by default) |
| **Custom EHM** | Lets the **Set slot serial** key give an entity slot the serial you choose, to set up entity handle misinterpretation (EHM) on purpose |
| **Bookmark slot** | The bookmark, 1 to 9, that **Save bookmark** and **Load bookmark** use |
| **Savestate slot** | The savestate, 1 to 9, that **Save savestate** and **Load savestate** use |
| **Practice timescale** | The game's speed while the **Timescale** bind is on (0.1 to 10, 0.5 by default) |
| **Loop start split** | The split zone **Loop between splits** starts in |
| **Loop end split** | The split zone that ends a pass of **Loop between splits** |
| **EHM entity slot** | The entity slot, 0 to 8191, that **Set slot serial** changes (0 by default) |
| **Recorded partner's robot** | Which robot the recorded partner plays: Orange (P-body, the default) or Blue (Atlas); you play the other |
| **Recorded partner pull-back** | How far, in units, the recorded partner may stray from its run before it's moved back (0 to 256, 16 by default; 0 keeps it on the recorded positions) |
| **Show partner pull-backs** | A short notice when the recorded partner is moved back (on by default) |
| **EHM serial** | The serial, 0 to 32767, that **Set slot serial** gives the slot (16384 by default, the one that causes EHM) |

### Triggers
| Row | What it does |
|---|---|
| **Split triggers** | Splits chambers with the community's custom split triggers |
| **Show triggers** | Draws triggers and split zones in the world. Practice mode only. Off at first |
| **Trigger editor** | Makes and edits split triggers in the game. Practice mode only |
| **Update the community trigger sets** | Once a day, downloads newer split triggers from p2sr/portal2-mtriggers. Your own sets are never changed |
| **Show every map trigger** | **Show triggers** also draws the map's other triggers, in grey |

### HUD
| Row | What it does |
|---|---|
| **HUD** | Draws the in-run HUD: timer, splits, speed, inputs and status |
| **Edit layout** (button) | Opens the [HUD editor](hud.md) |

### Crosshair
Your own crosshair and portal indicator in place of the game's. Both are off by default and
allowed in runs. The section's heading shows a preview of both, twice their size, which follows
every change, and an **Open folder** button that opens the `crosshairs` folder in your user data
folder, where your own pictures go.

| Row | What it does |
|---|---|
| **Custom crosshair** | Draws your crosshair in place of the game's four dots |
| **Custom portal indicator** | Draws your portal indicator in place of the game's brackets: blue on the left, orange on the right, a side only for a portal your gun can fire. A side is solid while its portal is placed |
| **Crosshair size as on a window this high** | The game draws its crosshair at the same pixel size on every window, so it looks smaller on a taller one. Set a window height (0 to 4320, 0 by default: the stock size) and the crosshair is drawn as big, next to your window, as it is on a window that high: 1080 on a 1440p screen gives the 1080p look. The - and + buttons step through common window heights (480, 720, 768, 900, 1080, 1200, 1440, 1600, 2160, 2880 and 4320); any height can be typed. The game's dots move apart with it but stay one pixel each; a custom crosshair and indicator grow whole |
| **Crosshair picture** | A PNG file from the `crosshairs` folder drawn in place of the shapes, centred, at its own pixel size (up to 256 a side) and scaled by the size row above. **Shapes** by default. A file you add shows in the list within a second while Settings is open. A file that isn't a usable PNG gives a message, and the shapes are drawn instead |
| **Crosshair style** | Classic (four arms round a gap), T (no top arm) or Dot |
| **Arm length**, **Gap**, **Thickness** | In pixels: 6, 3 and 2 by default |
| **Outline** | A black border this many pixels wide (0 to 4, 1 by default), so the crosshair shows on any wall |
| **Colour** | As `#RRGGBB`, white by default; `#00FF00` is green. Anything else keeps the default |
| **Opacity** | 0 (unseen) to 255 (solid) |
| **Centre dot** | A dot on the centre as well as the arms |
| **Portal indicator pictures** | A folder in `crosshairs` holding four PNG files, `blue_placed`, `blue_empty`, `orange_placed` and `orange_empty`, drawn in place of the shapes: each side as far from the centre as the shapes' sides. **Shapes** by default; a set missing a file isn't listed |
| **Portal indicator style** | Brackets like the game's (dim while the portal isn't placed), bars or squares (an outline while it isn't) |
| **Blue portal colour**, **Orange portal colour** | Each side's colour as `#RRGGBB` |

### Portal gun
Both rows are off by default and only change how the gun looks to you. **No weapon sway** is
allowed in runs, as SourceAutoRecord's is. Verifiers haven't approved **No shadows on the portal
gun** yet, so while it is on the run badge says "fixes not verified".

| Row | What it does |
|---|---|
| **No weapon sway** | The portal gun stays fixed in view instead of trailing behind as you turn |
| **No shadows on the portal gun** | Projected lights and the shadows of things in front of you no longer fall on the gun |

A missing portal gun needs no row: when a single player level starts (a map or a save loads) and
your gun has gone missing, the client brings it back as the game itself would, every time.

### Demos
| Row | What it does |
|---|---|
| **Auto demos** | Records every attempt to a demo and keeps PB demos forever |
| **Demos to keep** | How many demos that aren't personal bests are kept (100 by default). A full game or chapter run's demos count as one. 0 keeps them all |

### Leaderboards
| Row | What it does |
|---|---|
| **Leaderboards** | Shows the challenge mode boards and downloads runs to watch |
| **Use the old boards when offline** | When the boards can't be reached, reads single player times and demos from board.portal2.sr instead |
| **Demo cache size (MB)** | How much disk downloaded board demos may use (32 to 65536, 1024 by default). The least recently watched go first |
| **Import my times** (button) | Reads your PBs, PB history and golds from the boards again, as the first start does (see [Challenge mode](challenge-mode.md#your-times-from-the-boards)). While an import runs, it says how far it got |

### Menu
| Row | What it does |
|---|---|
| **Cycle chamber pictures** | The main menu's background drifts through the chamber pictures. Off keeps one still picture |

### Console
| Row | What it does |
|---|---|
| **Console height** | How far down the screen the client's console reaches, in percent (20 to 90, 40 by default) |

### Updates
| Row | What it does |
|---|---|
| **Check for updates** | Once a day, asks whether a newer P2SR Client is out and says so in a short message and under **About**. Nothing is downloaded or installed. Takes effect at the next start |

### Fixes
Both rows are off by default and both are allowed in runs. **Prevent EHM** is a fix for the
game's server, from SourceAutoRecord, which the rules recommend; setting up EHM on purpose is still
practice only.

| Row | What it does |
|---|---|
| **Prevent EHM** | Keeps every entity slot's serial off 16384, so entity handle misinterpretation (EHM) can't happen |
| **Don't sleep when unfocused** | When the game window isn't the one you're using, the game normally pauses a little every frame to save power, which slows it down. With this on it keeps running at full speed in the background. Windows only for now |

Two more server fixes from SourceAutoRecord are always on, allowed in runs, and have no row:
- When you host coop (you play blue, Atlas), dynamic props, their bone followers and portal bumpers
  are sent to your partner all the time, not only while they can see them, so they don't all
  arrive at once and stall the game. Single player and playing as orange are left as they are.
- A coop partner stays connected when Steam can't confirm their logon or answers too late,
  instead of being dropped with "No Steam logon".

### Performance
Fixes the client applies to make the game run faster on the Vulkan renderer. Verifiers approved
them for runs, so they leave the run badge as it is. The top row, **All performance fixes**,
switches every fix below off or back on at once, for comparing the game with and without them.
**Newer DXVK** at the bottom isn't one of them, but it is allowed in runs too.

| Row | What it does |
|---|---|
| **All performance fixes** | Switches all the rows below |
| **Steadier frame limiter** | Keeps frames on the frame cap's schedule, so the game runs at your `fps_max` instead of about 2% below it; game time stays real time |
| **Shadow receiver cache** | Skips rebuilding unchanged projected-light shadow receivers |
| **Keep multicore rendering** | Keeps the game's multicore rendering on |
| **Faster flashlight flush** | Flushes flashlight surfaces faster |
| **Fewer controller probes** | Checks empty controller slots once a second, not every frame |
| **Skip empty occlusion pass** | Skips the occlusion pass on maps without occluders |
| **No shadows from in-world screens** | Keeps in-world screens out of shadow maps in the coop hub (the only map it acts on) |
| **Reuse shadow depth maps** | Reuses depth maps another view drew this frame |
| **Partner view rate** | How many times a second the coop partner's view renders (120 by default, 0 is every frame) |
| **Shadow depth refresh rate** | Reuses shadow depth maps across frames, refreshed this often (120 by default, 0 is off). Runs allow 0 or 30 and up: in Run mode 1 to 29 count as off |
| **Render queue depth** | How many frames the render thread may run behind the game (1 is the engine's own) |
| **Skip loading screen delays** | Skips the loading screen's fade-in and minimum time on map changes and restarts |
| **Loading screen repaint rate** | How often the loading screen repaints during a load (4 a second by default; 0 is the stock rate) |
| **Uncapped frame rate during loads** | Lifts the frame cap while a level loads and puts your value back afterwards |
| **Newer DXVK** | Renders through DXVK 3.0.2, the tested build that comes with the client, instead of the game's older one. Takes effect at the next start. The game's own file stays as it is. Windows only for now |

A fix whose place in the game the client couldn't find stays off, and its row says "Unavailable"
and why.

## Video
Sections **Display**, **Quality** and **Field of view**. These are the game's own options.

| Row | What it does |
|---|---|
| **Resolution** | The game's size in pixels |
| **Display mode** | **Fullscreen**, **Windowed** or **Windowed, no border** |
| **Render scale** | Draws the 3D view at 25% to 100% of the resolution and stretches it to fill the screen: lower is faster and blurrier. Verifiers haven't approved it yet, so below 100% the run badge says "fixes not verified". The client keeps it across restarts |
| **Brightness** | The display gamma, 1.6 to 2.6: lower is brighter. Works in every display mode |
| **Intensity** | Multiplies every colour on the screen, 0.2 to 2.0: 1.0 leaves the picture as it is. Verifiers haven't approved it yet, so at any other value the run badge says "fixes not verified". The client keeps it across restarts |
| **FPS cap** | The highest frame rate the game draws at, 30 to 999. The client keeps it across restarts |
| **Vertical sync** | Waits for the display before each frame: no tearing, more input delay |
| **Anti-aliasing** | **Off**, **2x MSAA**, **4x MSAA** or **8x MSAA** |
| **Anisotropic filtering** | **Off**, **2x**, **4x**, **8x** or **16x** |
| **Shader detail** | **Low**, **Medium**, **High** or **Very high** |
| **Effect detail** | **Low**, **Medium** or **High** |
| **Model and texture detail** | **Low**, **Medium** or **High** |
| **Motion blur** | Blurs the view while it turns fast |
| **Portal visibility optimization** | Draws through portals only what their visibility sets say can be seen. Off by default. The client keeps it through every load |
| **Screenshots with saves** | Takes a screenshot with every save. Off by default, which makes saving faster. The client keeps it through every load |
| **Field of view** | How wide the view is, 45 to 140 degrees. The client keeps it through every load |
| **Portal gun field of view** | How wide the portal gun is drawn, 40 to 90 degrees. The client keeps it through every load |

## Audio
Sections **Volume**, **Voice** and **Menus**.

| Row | What it does |
|---|---|
| **Master volume** | Every sound the game makes |
| **Music volume** | The soundtrack, on top of the master volume |
| **Mute in the background** | No sound while the game window isn't focused |
| **Voice volume** | Your coop partner's voice chat |
| **Menu sounds** | The client's menus play the game's own UI sounds. On by default |
| **Menu sound volume** | How loud the menu sounds are, on top of the master volume (80% by default) |

The menu sounds are Portal 2's own, played by the game's sound system, so the master volume and
**Mute in the background** apply to them and they never end up in a demo. Every screen uses the
same ones:

| When | Sound |
|---|---|
| The pointer reaches something you can click (at most one every 0.08 s) | `ui/menu_focus.wav` |
| A click that picks, confirms or opens | `ui/menu_accept.wav` |
| Back, Close, Cancel or Leave | `ui/menu_back.wav` |
| A switch turned on, or off | `ui/ui_menu_flip_single_01.wav`, `ui/ui_menu_flip_single_02.wav` |
| A number's **-** or **+**, a step through values | `ui/move.wav` |
| A screen opened or closed with a key (F1, Esc) | `ui/ui_coop_hud_activate_01.wav`, `ui/ui_coop_hud_deactivate_01.wav` |
| A message that something worked, or failed | `ui/beepclear.wav`, `ui/menu_invalid.wav` |

## Controls
Section **Mouse**.

| Row | What it does |
|---|---|
| **Mouse sensitivity** | How far the view turns for each count of the mouse (0.01 to 20) |
| **Invert mouse** | Moving the mouse forward looks down |
| **Raw input** | Reads the mouse directly, without the system's acceleration |

## Binds
Every gameplay key. Described on its own page: [Binds](binds.md).

## Mods
The mods page: [Mods and modpacks](mods.md).

## Modpacks
The modpacks page: [Mods and modpacks](mods.md#modpacks).

## Triggers page
The **Triggers** page is the list of split trigger sets, not rows. It has two sections, **Your
sets** and **Base sets**, each listing maps with their state.

- **Your sets** are the sets you made or changed in the trigger editor. Each one replaces its
  map's base set, and always wins over it.
- **Base sets** are the community's sets from portal2-mtriggers, for every map you haven't made
  your own set for.
- The set in use now is tagged **Loaded now**.
- **Export for SAR** writes your set in SourceAutoRecord's command syntax. **Revert to base**
  deletes only your own file for that map.

Make a set in game with the [trigger editor](practice.md#trigger-view-and-trigger-editor).

## About
Shows **P2SR Client**'s version and, when a newer release is out, "Version 0.x.y is out." with an
**Open release page** button that opens it in your browser. Without a connection it shows the
last answer it had. It also shows the **Client folder** it runs from ("Nothing in the Portal 2 folder
is changed"), and the **License** (GPL-3.0, with a permission that lets mods use any license).
`LICENSE.txt` and `THIRD_PARTY_NOTICES.md` in the client folder list the code it includes.

## Other sections you may see
A mod can add its own section of settings, shown under its name. Rows the client only uses to
remember things for itself (your last chamber, your last practice map) are not listed.

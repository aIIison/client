# Mods and modpacks

Mods add things the client doesn't have: themes, HUD layouts and elements, screens, or their own
logic. Modpacks replace game files, like materials and models. Both live in your data folder
([where](install.md#where-things-are)), never in the Portal 2 folder.

## Mods

*Settings > Mods* lists every mod. To add one, put its folder in `mods` inside your data folder
and restart the game. The page names the folder if you have none yet ("No mods yet. To add one,
put its folder in ...").

Each mod shows its name, version and author, a description, and tags:

| Tag | Meaning |
|---|---|
| **Native** | It has its own program code and runs inside the game. It turns the run badge to "Run · unverified mods" ([What counts as a legal run](legal-runs.md)) |
| **Content** | Only data: a theme, HUD layout, element or screen. It cannot change gameplay and is always fine in runs |
| **Practice only** | It is switched off in Run mode and comes back in Practice mode |
| **Built in** | Comes with the client (the **LiveSplit** mod). It can't be deleted |

Each mod has a switch. Mods load once, when the game starts, so a switch applies at the next
start, and its note says "Loads at the next start" or "Stays off from the next start". The state
reads **loaded**, **off in Run mode**, **off** or **error**, with the reason for an error.

Each mod's settings show on the Client page under the mod's name.

### LiveSplit

The built-in **LiveSplit** mod starts, splits and stops LiveSplit or LiveSplit One with the
client's challenge mode and fullgame times. It only sends times and is allowed in runs.

1. In LiveSplit, right-click and choose **Control > Start TCP Server** (again each time LiveSplit
   starts), and set it to compare against **Game Time**.
2. Start the game. The main menu shows "LiveSplit connected" once it is connected; the mod keeps
   retrying quietly until LiveSplit is up.

On Linux, or for LiveSplit One, switch on **Use LiveSplit One** in the mod's settings, open
**Connect to Server** in LiveSplit One and enter `ws://localhost:16834`, with timing set to
**Game Time**. The default port is 16834 for both.

## Modpacks

*Settings > Modpacks* lists the modpacks in their load order. A modpack is a folder in the
`modpacks` folder of your data folder, with loose files in the game's layout (`materials/...`,
`models/...`) or VPK files. A VPK put straight into the `modpacks` folder is a modpack too, named
after its file: one `.vpk` on its own, or a `name_dir.vpk` with its `name_000.vpk` and so on next
to it (those archives go with it and aren't modpacks of their own). The page names the folder if
you have none yet.

- **VPK files** go at the top of the modpack's folder: one `.vpk` file on its own, or a
  `name_dir.vpk` with its `name_000.vpk`, `name_001.vpk` and so on next to it. The game reads
  version 1 VPKs only; the row says so for another version and leaves it out. The client mounts a
  copy, so you can edit or replace your VPK while the game runs and press **Reload**.

- Each row has a switch to turn the modpack on or off, and **Up** and **Down** to change its place.
- **Load order**: the first modpack in the list wins where two hold the same file, and every
  modpack wins over the game's own files and its DLC.
- **Reload** reads the folders again and reloads what changed in the running game: the materials
  and textures that changed, and every model when a model changed. Sounds change when the game
  loads them again.
- **No collision changes.** A modpack that contains a collision file (`.phy`), anywhere in it,
  loose or inside a VPK, is refused: it is never loaded, whether you play a run or practice.
  Its row names the file it found. Take the `.phy` out of the modpack (or out of its VPK) and
  Reload. A modpack that gains one while it is on comes out at the next reload.
- **The level restarts by itself.** When a change applies while you are in a map (Reload, a change
  the folder watch applies, or switching a modpack on or off), the level loads again once, so what
  the game reads only when a map loads shows too. A challenge mode chamber restarts the way the
  Restart key restarts it, so a run's attempt ends as a reset. Any other map starts again from its
  start (for both players in coop, when you host; as a guest, the host restarts it), and a
  fullgame run keeps going, timed as for any level restart. Nothing restarts in the menu, or when
  nothing changed.
- **Models change as the level restarts.** When a model changes while you are in a map, the new
  model shows once the level has loaded again (or when you leave the map), never in the middle of
  a level, so nothing holds on to the old model.
- The game folder is never changed. A modpack's own VPK comes out when you leave the map, so a
  change to it or switching it off applies then.
- A modpack that has a problem shows its error under its name. The page's notice says why modpacks
  are off, or what the last change did.

Modpacks load in Run mode too. Verifiers haven't approved them yet, so while at least one is
loaded the run badge says "modpacks not verified", and your times still count. With none loaded
the badge is unaffected.

## Safe mode

If a mod stops the game starting, start it with **P2SR Client (safe mode)**: in the Start menu's
**P2SR Client** folder on Windows, in the applications menu on Linux. The game then starts with
every mod off (their switches stay as they are), and the Mods page says so.

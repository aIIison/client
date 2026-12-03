# Troubleshooting

## Reporting a bug

A good report has what you did, what you expected, what happened, and two things from the
client: its status and its log.

### 1. Copy the status

This is the one place the guide asks you to use the console.

1. Open the console with the key you set for **Console** (*Settings > Binds > Game*).
2. Type `p2sr_status` and press Enter.
3. Select the lines it prints (or press Ctrl A) and press Ctrl C, or use the **Copy** button.
   Paste them into your report.

The output starts with the client's version, your mode, the run status and your data folder, lists
every feature and whether it is on, and ends with an **issues** list when something couldn't start. That list is
usually what a developer needs.

### 2. Attach the log

The client writes a log every time the game starts. It is in your data folder:

| File | What it is |
|---|---|
| `logs/p2sr.log` | This run's log |
| `logs/p2sr.previous.log` | The run before it, kept for bug reports. Attach this one if the game just crashed and you restarted it |
| `logs/ui.log` | Messages from the client's screens |

Your data folder is `%APPDATA%\P2SR Client` on Windows and `~/.local/share/p2sr-client` (or
`$XDG_DATA_HOME/p2sr-client`) on Linux ([Install](install.md#where-things-are)). Don't edit or
delete the logs before sending them.

Please also say your version (*Settings > About*), your operating system and whether you were in
**Run** or **Practice** mode.

## Common problems

**The game starts with its own menu, not the client's.**
Portal 2 was started from its own Steam entry, which starts the game without the client. Start it
with the **P2SR Client** shortcut instead (or the client's own entry, if you added it to Steam). If
the shortcut is gone, run the installer again. See [Install](install.md).

**A message box titled "P2SR Client" says the game can't start.**
It names the reason and ends with the path of the log. Send that log.

**A Settings row is grey and says "Unavailable".**
That feature couldn't start in this game session. The row says why. Include `p2sr_status` in your
report: the same reason is in its issues list.

**A Settings row says "Practice mode only".**
Switch to **Practice** with the Run / Practice switch in the pause menu or the main menu.

**The badge says "Run · fixes not verified".**
Expected on a default setup: Newer DXVK isn't approved yet, and neither are Render scale below
100%, Intensity other than 1.0 or No shadows on the portal gun. The performance fixes are approved
and don't affect the badge. A loaded
modpack shows as "modpacks not verified" instead. See [What counts as a legal run](legal-runs.md).

**Newer DXVK changed nothing.**
It takes effect at the next start, and is Windows only for now.

**A mod or modpack seems to break the game.**
Start the game with **P2SR Client (safe mode)** (Start menu, or the applications menu on Linux) to
have every mod off, then switch the mod off on the Mods page. See [Mods and modpacks](mods.md#safe-mode). For a modpack, switch it off on the Modpacks page
and press **Reload**.

**The leaderboards show nothing.**
The boards need an internet connection. Check *Settings > Client > Leaderboards*: **Leaderboards**
is on, and **Use the old boards when offline** can fall back to board.portal2.sr for single
player times.

**The portal gun is gone, but you can still shoot portals.**
The game sometimes loses the gun's view model in single player. The client
puts it back each time a level starts: load a save or restart the map.

**Workshop maps don't download.**
The client pauses the game's background workshop downloads while it runs, on purpose.

## Starting fresh

To return a setting to its default, use its **Reset** button in Settings. To wipe everything
(settings, PBs, history, demos, logs, mods), close the game and delete your data folder. This
cannot be undone, so copy it somewhere first if you may want it back. The client folder itself
needs nothing.

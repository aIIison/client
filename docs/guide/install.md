# Install and uninstall

The client never changes the Portal 2 folder or Portal 2's settings in Steam. It runs from a
folder of its own and has its own shortcut: starting the client starts Portal 2 with the client
loaded. Nothing is copied into the game, no file of the game is replaced and no game setting file
is edited by the install. Starting Portal 2 from Steam as usual still starts the game without the
client.

You need Portal 2 on Steam.

## From a release package (Windows)

1. Download `p2sr-client-<version>-win32.zip` from the
   [Releases](https://github.com/aIIison/client/releases) page. `SHA256SUMS.txt` on the same page
   lets you check the download.
2. Extract it anywhere and double-click `Install.cmd`.
3. It copies the client into `%LOCALAPPDATA%\Programs\P2SR Client` and adds a **P2SR Client**
   shortcut to your desktop and a **P2SR Client** folder to the Start menu.
4. Double-click **P2SR Client** to play. Steam needs to be running.

To update, run `Install.cmd` again from a newer package. Your settings, history and demos are in
a separate folder and are not touched. The client tells you when a newer release is out: a short
message, and a line with a link to the release in *Settings > About*. It never downloads or
installs anything itself.

## From a release package (Linux)

1. Extract `p2sr-client-<version>-linux-x86.tar.gz` anywhere.
2. Run `install.sh` from the extracted folder (double-click it and choose *Run*, or
   `sh install.sh` in a terminal).
3. It copies the client into `~/.local/share/p2sr-client` and adds **P2SR Client** and
   **P2SR Client (safe mode)** to your applications menu.
4. Start **P2SR Client** from the applications menu. Steam needs to be running.

To update, run `install.sh` from a newer package.

## Add it to your Steam library (optional)

The shortcut is all you need, but you can also start the client from Steam:

1. In Steam, choose *Games > Add a Non-Steam Game to My Library*.
2. Press *Browse* and pick `p2sr.exe` in `%LOCALAPPDATA%\Programs\P2SR Client` (on Linux, `p2sr`
   in `~/.local/share/p2sr-client`). On Linux, set the file type to *All files* if it isn't listed.
3. Tick it and press *Add Selected Programs*.

**P2SR Client** then shows in your library next to Portal 2, which stays as it was. You can give
it the client's icon (`p2sr.png` in the client's folder) from its *Properties*.

## With the install script

If you build the client yourself, `scripts/install.ps1` does the same as `Install.cmd` (and, on
Linux, `install.sh`): it copies the client into its own folder and adds the shortcuts. See the
[README](../../README.md#building-it-yourself).

## What the shortcut does

The client finds Portal 2 through Steam's library files and starts the game itself, with its core
loaded before the game's engine, so it can show its own menu from the first frame. It also picks
the game's Vulkan renderer, which the client is built for, and skips the intro videos. There is
nothing to add to Portal 2's launch options.

**P2SR Client (safe mode)**, in the Start menu's **P2SR Client** folder (on Linux, in the
applications menu), starts the game with every mod off. See
[Mods and modpacks](mods.md#safe-mode).

## Where things are

| What | Windows | Linux |
|---|---|---|
| The client (its program files) | `%LOCALAPPDATA%\Programs\P2SR Client` | `~/.local/share/p2sr-client` |
| Your data: settings, history, demos, logs, mods | `%APPDATA%\P2SR Client` | `$XDG_DATA_HOME/p2sr-client`, or `~/.local/share/p2sr-client` |

On Linux the two are the same folder unless you install the client somewhere else. *Settings >
About* shows the client's version and the folder it runs from.

## Uninstall

On Windows, choose **Uninstall P2SR Client** in the Start menu's **P2SR Client** folder (or run
`Uninstall.cmd` in the client's folder). It removes the shortcuts and the client's folder.

On Linux, run `sh ~/.local/share/p2sr-client/install.sh --uninstall` in a terminal. It removes
the applications menu entries and the client's files; your settings, runs, mods and triggers stay.

If you added the client to Steam, right-click it in your library and choose *Manage > Remove
non-Steam game from your library*.

Optional: delete the data folder (the second row above) if you also want your settings, PBs,
demos and logs gone. This cannot be undone.

The game and its Steam settings were never changed, so there is nothing to repair.

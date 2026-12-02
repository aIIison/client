# Install and uninstall

The client never changes the Portal 2 folder. It runs from a folder of its own, and Steam starts
the game through it with a launch option. Nothing is copied into the game, no file of the game is
replaced and no game setting file is edited by the install.

You need Portal 2 on Steam.

## From a release package (Windows)

1. Download `p2sr-client-<version>-win32.zip` from the
   [Releases](https://github.com/aIIison/client/releases) page. `SHA256SUMS.txt` on the same page
   lets you check the download.
2. Extract it anywhere and double-click `Install.cmd`.
3. It copies the client into `%LOCALAPPDATA%\Programs\P2SR Client`, prints the Steam launch
   option and puts it on the clipboard.
4. In Steam, right-click Portal 2, choose *Properties*, then on the *General* tab paste the
   launch option into *Launch options*. It looks like this:

   ```
   "C:\Users\<you>\AppData\Local\Programs\P2SR Client\p2sr.exe" %command% -vulkan
   ```

5. Start Portal 2 from Steam.

To update, run `Install.cmd` again from a newer package. Your settings, history and demos are in
a separate folder and are not touched. The client tells you when a newer release is out: a short
message, and a line with a link to the release in *Settings > About*. It never downloads or
installs anything itself.

## From a release package (Linux)

1. Extract `p2sr-client-<version>-linux-x86.tar.gz` into `~/.local/share/p2sr-client`.
2. Set Portal 2's launch option to:

   ```
   "/home/<you>/.local/share/p2sr-client/p2sr" %command% -vulkan
   ```

## With the install script

If you build the client yourself, `scripts/install.ps1` does the same as `Install.cmd`: it copies
the client into its own folder and prints the launch option to paste into Steam. See the
[README](../../README.md#building-it-yourself).

## What the launch option does

`%command%` is Steam's own command to start Portal 2. The client starts the game itself with its
core loaded before the game's engine, so it can show its own menu from the first frame. `-vulkan`
selects the game's Vulkan renderer, which the client is built for. Leave both in.

## Where things are

| What | Windows | Linux |
|---|---|---|
| The client (its program files) | `%LOCALAPPDATA%\Programs\P2SR Client` | `~/.local/share/p2sr-client` |
| Your data: settings, history, demos, logs, mods | `%APPDATA%\P2SR Client` | `$XDG_DATA_HOME/p2sr-client`, or `~/.local/share/p2sr-client` |

On Linux the two are the same folder unless you extract the client somewhere else. *Settings >
About* shows the client's version and the folder it runs from.

## Uninstall

1. In Steam, open Portal 2's *Properties* and clear the *Launch options* box.
2. Delete the client's folder (the first row above).
3. Optional: delete the data folder (the second row) if you also want your settings, PBs, demos
   and logs gone. This cannot be undone. On Linux, where both are one folder by default, step 2
   already removes it.

The game was never changed, so there is nothing to repair. With the launch option cleared,
Portal 2 starts as it did before.

# Demo playback

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | |
| Linux | `bin/linux32/engine.so`, `portal2/bin/linux32/client.so` | not analysed | see Status |

### Held buttons after a demo

Issue #334: after watching a demo and leaving it, the player sometimes kept strafing
(`+moveleft` stayed on) in the menu map or the next map.

- **Module:** `engine.dll` (demo recorder and player), `client.dll` (the `+`/`-` button
  commands); `engine.so`, `client.so` on Linux.
- **Function:** a demo keeps the console commands its recording ran as `dem_consolecmd`
  messages (the recorder's message names are listed together in its header debug print at
  `0x100c98b0`), key binds' `+moveleft` / `-moveleft` among them, and plays them again as it
  plays back. A demo left between a `+` and its `-` (Stop, Esc, the playback controls,
  `stopdemo`, `disconnect`), or one whose recording ended with the key still held, leaves the
  button down. The `-moveleft` command (`client.dll`, registered at `0x106f2a10`, callback
  `0x10156ef0`) hands its argument to the button release routine `0x10155b60`: with a key
  number it lets go of that key's hold only; with no argument it clears both held keys and
  marks the button released. So `-name` with no argument lets go of a button whatever holds it.
- **Used by:** `src/engine/engine_bridge.cpp: EngineBridge::release_held_buttons`, with the
  pairing in `src/engine/held_buttons.cpp`. When `IsPlayingDemo` turns false, the bridge runs
  `-name` for every `+name` command that has a `-name` twin (cheat ones left out), found once by
  walking the command list (`cvar_command_list`, [console.md](console.md)). That covers every
  way a demo stops, the client's controls and the game's own commands alike.
- **Signature (Windows):** none: no signature or offset beyond the command list's, which
  console.md documents.
- **Signature (Linux):** none.
- **Matches:** n/a, nothing scanned.
- **How found:** reproduced first: a challenge mode attempt recorded with `+moveleft` run by
  the test, played back and stopped mid-way; the next map's user commands carried
  `buttons=0x200` (`IN_MOVELEFT`). The demo file holds `+moveleft` and `-moveleft` as plain
  text at the ticks they ran. Then the string `-moveleft` in `client.dll` (`0x1077a3c8`) → its
  one reference, the static `ConCommand` registration at `0x106f2a21` → the callback pushed
  there → the release routine it calls. The demo command names: the string `dem_consolecmd`
  in `engine.dll` (`0x1036d67c`) → its one reference in `0x100c98b0`.
- **Evidence:** `search_strings` ev_31ed209535555 (engine), ev_196ed13174c1 (client); `xrefs`
  ev_e5432ec0fd0f, ev_fd958ce271c0; `procedure_pseudo_code` ev_ef8903d35905 (`0x100c98b0`),
  ev_4d8aa93b64af (`0x10156ef0`), ev_6c11b1d78505 (`0x10155b60`); `read_bytes`
  ev_1d6e8cbae191 (the registration).
- **Confidence:** observed (Windows: the release routine statically, the replayed commands
  and the fix in game). That the player runs `dem_consolecmd` through the command buffer is
  inferred from the game test (the button is down after the demo, and not before it), not
  traced statically.
- **Status:** verified in game on Windows (`tests/game/demo_held_keys.cfg`: before the fix
  `buttons=0x200` in the next map, after it `buttons=0x0` for every way out). Linux:
  `unverified: needs the Linux binaries`; it uses the same command list offset and console
  commands, so the same test under the headless compositor confirms it.
- **Risks:** a physically held key is let go too when a demo stops; pressing it again works.
  The release runs only for the active split-screen slot, as any `-` typed at the console does.
  If the command list isn't reachable, nothing is released and the line
  `[p2sr] demo playback stopped: let go of 0 buttons` says so; nothing else changes.

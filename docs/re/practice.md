# Practice tools

Task 3.6 (#97). Format: [README](README.md).

The practice tools add no signature, slot or hook of their own. They use the engine bridge's
teleport (`CBaseEntity::Teleport`, see [coop.md](coop.md) and #91) and the game's own console
commands. This note records what the tools rely on and why savestates are unavailable.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | the save directory |

The copy was read with REA (Ghidra provider) and cross-checked against the p2decompiled
project's engine decompile. The game folder was only read.

## The game's commands

Checked in game (Windows, `tests/game/practice.cfg`):

- **`noclip 1` / `noclip 0`.** The game's noclip takes an explicit state as well as toggling.
  The log shows `noclip ON` and `noclip OFF`. The tools always send the explicit state, so
  putting it back never toggles it the wrong way. It needs `sv_cheats`.
- **`host_timescale`.** A cheat ConVar (`"host_timescale" = "2.000" ( def. "1.0" ) cheat
  replicated`). The tools set it with the locale-independent decimal format.
- **`sv_cheats`.** Its value and `host_timescale`'s are read before the tools change either,
  and are set back when the client switches to run mode, as is noclip.
- **Bookmarks and segment loops.** They move the local player through the bridge's teleport
  (position, angles, velocity), which doesn't need cheats. The game test uses `setpos` only to
  move the player for the test.

## Savestates: why the row is unavailable

The maintainer's default on #97: savestates use the game's own save and load, with the save path
redirected at runtime to `<user data>/savestates/`. If no redirect can be found, the rows stay
unavailable and there's no player-only fallback.

- **Where saves go.** `engine.dll` `0x1019ed40`, slot 6 of `CSaveRestore`'s vtable, is the
  save directory. The first time it is called it formats `SAVE/%llu/` (string `0x10389ea8`,
  with the player's Steam ID) into a static 260-byte buffer (`0x1068e9a8`). It then asks the
  filesystem to create that directory under the path ID `DEFAULT_WRITE_PATH`, and returns the
  buffer from then on.
- **How saves are written.** The save, autosave and file-ageing paths qualify every file as
  `//DEFAULT_WRITE_PATH/<save dir>…`. Autosave, for example, uses
  `//%s/%sautosave%s.sav` with `DEFAULT_WRITE_PATH`. So the folder a save lands in is the
  filesystem's default write path, which is the game's own `portal2` folder.
- **Why there's no safe redirect.** The save directory is relative to that write path, so
  changing the buffer alone can't leave the game folder. A redirect would mean moving the
  filesystem's `DEFAULT_WRITE_PATH` to `<user data>` for the duration of a save and its load.
  That affects every other file the game writes in that window, and saves can be written on a
  thread (`save_async`). Neither can be made safe from the evidence here.
- **Result.** The `savestates` row stays unavailable in `p2sr_status` (fail closed).
  Follow-up: #208.
- **Tried in the game (#208, Windows, a hidden test copy).** A temporary debug command put a
  folder at the head of `DEFAULT_WRITE_PATH` (`IFileSystem::AddSearchPath`, slot 10, add type
  0), ran `save p2sr_ss1` through `IVEngineClient::ExecuteClientCmd` with `save_async 0`, and
  took the folder off again (`RemoveSearchPath`, slot 11) right after the call returned:
  - the command returned before anything was saved: the engine writes the save later in the
    frame, so the `.sav` landed in the game's own write path. A plain `load p2sr_ss1` afterwards
    found it there (`Loading game from SAVE\<steamid>\p2sr_ss1.sav`) and restored the saved
    position;
  - the only file in the redirected folder afterwards was the game's `console.log`, written
    during that short window.
  So a write-path redirect around the command is unsafe twice over: it would have to stay in
  place until the deferred save ran, and anything else the game writes in that time goes there
  too. That rules out the search-path approach.
- **What could work instead.** Redirect by file, not by path: a hook on the file system's open
  (and its size, exists, rename and remove calls, which the save and load use on the same
  names) that rewrites only `//DEFAULT_WRITE_PATH/SAVE/<steamid>/p2sr_savestate_*` to the same
  name under `<user data>/savestates/`, and passes every other name through untouched. The
  level state files a save packs (`<map>.hl1` to `.hl3`) would still be written in the game's
  `SAVE` folder as every save writes them; only the savestate `.sav` and its screenshot would
  live in the user data. That needs the `IBaseFileSystem` slots on both OSes, a check of every
  name the save and load paths open, and an in-game run that lists the game folder before and
  after. The maintainer chose this design (docs/decisions.md, 2026-12-01, "Savestates redirect
  by file name"); #208 builds it.
- **Evidence (REA, Ghidra 12.1.2):** the string `ev_bb8a4db47a63`, and the save directory
  function's pseudocode `ev_9fa4b186027b`.
- **Confidence:** observed on Windows. Not checked on Linux.

# Practice tools

Task 3.6 (#97), the save redirect #208, run saves #393, instant savestates only #1019. Format: [README](README.md).

Bookmarks, noclip, timescale and segment loops add no signature, slot or hook of their own.
They use the engine bridge's teleport (`CBaseEntity::Teleport`, see [coop.md](coop.md) and #91)
and the game's own console commands. Savestates are instant ones only ([savestates.md](savestates.md)):
#1019 removed the savestates on the game's own `save` and `load`. The engine bridge hooks six
file system slots so that the run saves (#393) live in the client's folder, not in the game
folder ([The redirect](#the-redirect-208-393)). #208 built those hooks for the savestates on
the game's saves; the notes on them below are kept as the evidence for the slots.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | the save directory, the save and load, the save-restore file system; image base `0x10000000` |
| Windows | `bin/filesystem_stdio.dll` | `96150e5d9e605a651a0e1ebc0068fb5f8bb761d6fbe74d57a989ae849621ef5e` | `VFileSystem017` and its slots; image base `0x10000000`; added for #208 |
| Linux | `bin/linux32/filesystem_stdio.so` | `44a6ccc76805199cc2b17db3050df42e2b98888b38fa8f05e70364f861144dcd` | #351: `CFileSystem_Stdio` vtable at `0x99288` (primary entries from `0x99290`, the `IBaseFileSystem` part from `0x99520`); no method names; read with IDA (idalib) on a copy out of a WSL Linux install |

The copies in `research/rea/bin/` were read with REA (Ghidra provider). The game folder was only
read. Evidence bundles: `research/rea/savestates-208-engine.json` and
`research/rea/savestates-208-filesystem.json`.

## The game's commands

Checked in game on Windows and Linux with `tests/game/practice.cfg`.

- **`noclip 1` / `noclip 0`.** The game's noclip takes an explicit state as well as toggling.
  The log shows `noclip ON` and `noclip OFF`. The tools always send the explicit state, so
  putting it back never toggles it the wrong way. It needs `sv_cheats`.
- **Whether the player flies (#1771).** The key runs the game's own `noclip`, which the tools don't hear of, so
  `player_noclips` (`practice_client.cpp`) reads the player's `m_MoveType`: 8 (`move_type_noclip`) is noclip. The handler of
  `noclip` in `server.dll` (`012cfbc8…`, `0x10118f90`) does the same: it compares the player's byte at `0xda` with 8,
  returns at once while `sv_cheats` is 0, and with `0` does nothing unless the byte is 8 (off is `0x10118e80`). The
  field is found by its name in the player's data map (`EngineBridge::server_entity_field`; the string is at `0x105bb514`), so there is no
  signature and no offset for either OS. Evidence: `ev_e666c72ae3ec`,
  `ev_d64cb045d4d6`, `ev_999ee2369769`. A coop guest has no server to read: leaving Practice always sends its host
  `noclip 0` while the host has cheats on.
- **`host_timescale`.** A cheat ConVar (`"host_timescale" = "2.000" ( def. "1.0" ) cheat
  replicated`). The tools set it with the locale-independent decimal format.
- **`sv_cheats`.** Its value and `host_timescale`'s are read before the tools change either,
  and are set back when the client switches to run mode, as is noclip.
- **Bookmarks and segment loops.** They move the local player through the bridge's teleport
  (position, angles, velocity), which doesn't need cheats. The game test uses `setpos` only to
  move the player for the test.

On Linux, the test turned on noclip with the game's own command on Portal Gun. Bookmark 1
returned the player from `-1344 3760 -32` to `-160 -512 1024` (rounded). Switching back to Run
printed `noclip OFF` and restored `sv_cheats` from 1 to 0 and `host_timescale` from 2 to 1.

## Savestates: why a write-path redirect doesn't work (#97)

The history behind the redirect below. The maintainer's default on #97: savestates use the game's own save and load, with the save path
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
- **Result on #97.** The `savestates` row stayed unavailable in `p2sr_status` (fail closed)
  until #208.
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
- **What #208 builds instead.** Redirect by file, not by path: a hook on the file system's open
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
- **Linux:** the same in `engine.so` (IDA): the save directory is `0x48e540` (`SAVE/%llu/`, created
  under `DEFAULT_WRITE_PATH`), and the save and load paths name their files through
  `DEFAULT_WRITE_PATH` too.
- **Confidence:** observed on Windows; static on Linux.

## The redirect (#208, #393)

A single player run may start from the Vault save or the Container Ride save; the client keeps
them as `p2sr_vault` and `p2sr_containerride` (`vault_save_name`, `container_ride_save_name` in
`save_redirect.h`). The engine bridge (`src/engine/bridge/save_redirect.cpp`, installed by
`EngineBridge::redirect_saves`) hooks six `IFileSystem` slots. Each hook rewrites a name only
when it is a file in the game's save folder named exactly one of those, then an extension or
nothing: `[//<path id>/]SAVE<sep>[<digits><sep>]p2sr_vault[.<ext>]`, either slash, any case
(`redirect_save_name`). Such a name becomes `<client folder>/saves/<file>`, where the packages
and `install.ps1` bundle the approved saves (#398). Every other name passes through untouched:
the game's own saves (its `vault.sav` too) and the level state files a save packs. The run
saves only move where a file lives, so they are redirected in run mode too. The redirect is
installed at the first frame.

Each time the game opens a run save's `.sav` to read it, the hook hashes the file (`LoadedSave`,
#2281). The next level takes that hash as its own when the server says that it came from a save (`eLoadType`), and a demo's
`0x2C` record carries it. A failed open, or another save opened after it, takes the hash away (#2294).

Until #1019 the same hooks moved the savestates on the game's own saves
(`p2sr_savestate_<slot>`) to `<user data>/savestates/`. #1019 removed those savestates, since
they were no better than the game's own saves; the notes on them below are history.

Verified in game (Windows, `tests/game/vault_save_redirect.ps1`, a hidden test copy): in run
mode, with the `savestates` row off, `save p2sr_vault` on `sp_a1_intro1` (after
`map_wants_save_disable 0`, since the intro turns saving off) wrote `p2sr_vault.sav` and `.tga`
into the client folder's `saves`. After `disconnect`, `load p2sr_vault` logged "Loading game
from SAVE\<steam id>\p2sr_vault.sav..." and loaded `sp_a1_intro1`. The test profile's `SAVE`
folder only ever held `sp_a1_intro1.hl1` to `.hl3`; the install's `SAVE` folder (only listed:
names, sizes and times) was the same before and after.

### How the save and load name their files

- **Save** (`engine.dll` `0x101a37d0`, RVA `0x1a37d0`, the save-to-slot function: it prints
  "Saving game to %s...", string `0x1038a7e0`). It builds the name at `0x1019efd0`: `"%s%s"`
  (`0x1034df4c`) of the save directory (`CSaveRestore` vtable slot 6, above) and the name. It
  then gives the name the default `.sav` extension and turns every slash into `\` on Windows. A
  savestate is therefore `SAVE\<steam id>\p2sr_savestate_1.sav`, a name relative to the write
  path. The function first opens that name with `"wb"` as a test, and fails with "Save failed:
  invalid file name" when the open fails. It writes the file through an asynchronous write on
  the save-restore file system. The level state files are packed at `0x101a34b0` /
  `0x101a0560`. The screenshot name (`"%s%s%s.tga"`, `0x1038a710`) goes into `CSaveRestore`
  `+0x230` when the cvar at `0x1068e1a4` allows a screenshot.
- **Load** (`0x101a5740`, prints "Loading game from %s", `0x1038aa08`). It opens the same name
  with `"rb"` and the path ID `DEFAULT_WRITE_PATH` (`0x10354300`), then seeks and closes.
- **The save-restore file system.** Both go through `g_pSaveRestoreFileSystem`. The pointer is at
  `0x104425bc` and points to `0x106b1728`. That object's initializer `0x103388f0` sets the vtable
  `0x10392024` (23 entries). The object forwards to `g_pFileSystem` (`[0x1068a60c]`, the
  `VFileSystem017` object). Every slot the save and load use maps to a file system slot:

  | Save-restore slot | Function | Calls on `IFileSystem` |
  |---|---|---|
  | 0 open | `0x101e2520` | primary `+0x11c`: slot 71, `OpenEx` |
  | 1, 2, 3, 4, 5 | close, read, write, seek, tell | `IBaseFileSystem` (`+4`) `+0xc`, `+0`, `+4`, `+0x10`, `+0x14`: on a handle, no name |
  | 6 size | `0x101e2610` | base `+0x18`: slot 6, `Size( name, path id )` |
  | 7 size | `0x101e25f0` | base `+0x1c`: slot 7, `Size( handle )`, no name |
  | 8 exists | `0x101e24b0` | base `+0x28`: slot 10, `FileExists` |
  | 9 rename | `0x101e24f0` | primary `+0x4c`: slot 19, `RenameFile` |
  | 10 remove | `0x101e24d0` | primary `+0x48`: slot 18, `RemoveFile` |
  | 13 async write | `0x101e28a0` | primary `+0x13c`: slot 79, `AsyncWrite` |

  Slots 11, 12 and 14 to 22 copy, extract and list whole directories. They work on the level
  state files and the save directory, never on a savestate's own name.

  `IBaseFileSystem::Open` (base slot 2, `0x10001990`) forwards to `OpenEx` with flags 0. So a
  hook on `OpenEx` sees every open by name, whichever slot the caller used.

### `IFileSystem`: `OpenEx`, `RemoveFile`, `RenameFile` and `AsyncWrite`

- **Declared in:** `src/source_sdk/filesystem/file_system.h`.
- **Module:** `filesystem_stdio.dll` (Windows), `filesystem_stdio.so` (Linux).
- **Function:** slots of `VFileSystem017`'s primary vtable. The interface is registered at
  `0x100437f0`. Its factory `0x100141a0` returns the object `0x10052e48`, whose initializer
  `0x10043790` sets the primary vtable `0x10047424` and the `IBaseFileSystem` vtable `0x100473dc`
  at `+4`.
  - 71: `0x1000c2c0` (RVA `0xc2c0`), open with options, flags, path ID and the resolved name
    out. VProf "CBaseFileSystem::Open" (`0x10046798`), `ret 0x14`.
  - 18: `0x100069b0` (RVA `0x69b0`), remove file by name and path ID. "Unable to remove %s!
    (errno %x)", `ret 8`. It takes an absolute name as is.
  - 19: `0x10006a80` (RVA `0x6a80`), rename by old name, new name and path ID. "Unable to
    rename %s to %s!" (`0x100464a4`). An absolute new name is used as is; the old name is
    resolved through primary `+0x3c`.
  - 79: `0x10011870` (RVA `0x11870`), asynchronous write of a buffer to a name. Its job
    constructor `0x100113f0` copies the name with `g_pMemAlloc`, so the hook's stack buffer
    may go once the call returns.
- **Used by:** `SaveRedirect::install` (`src/engine/bridge/save_redirect.cpp`), through
  `EngineBridge::redirect_saves`, for the run saves (#393). Built for the savestates on the
  game's saves (#208), which #1019 removed.
- **Signature (Windows):** n/a, the interface slots above.
- **Signature (Linux):** the same numbers (#351). They were read in the primary vtable
  (`0x99290 + 4 * slot`), not assumed:
  - 71: `0x391c0`, the "CBaseFileSystem::Open" VProf scope (`0x96a10`). `IBaseFileSystem::Open`
    (base slot 2, `0x31260`) forwards to primary `+284`, slot 71, with flags 0, as on Windows.
  - 18: `0x33e90`, "Unable to remove %s! (errno %x)" (`0x9706c`).
  - 19: `0x33fa0`, "Unable to rename %s to %s!" (`0x967d8`).
  - 79: `0x46cf0`, the asynchronous write. It builds the write job (`CFileAsyncWriteJob`) and
    copies the name with `g_pMemAlloc` (`strlen`, then `strcpy`), as on Windows.
- **Matches:** n/a. `SaveRedirect::install` checks that every slot and its target lie inside
  `filesystem_stdio` and refuses otherwise.
- **How found:** from the save and load strings above to `g_pSaveRestoreFileSystem`. Then each
  save-restore slot's `call [eax+N]` gives the file system slot. That slot was read in the
  `VFileSystem017` vtable, and the function it points to was named by its VProf or error string
  and its `ret` size, which matches the argument count. The vtable entries and the short
  forwarding functions were read with a plain disassembly of the copied files (capstone). The
  named functions and strings were checked in REA.
- **Evidence:** engine bundle: save `ev_d5d3c94b4b71` / `ev_1fe8a9e347c3`; name building
  `ev_bda407f6d4ad`, `"%s%s"` `ev_ecd74cce7506`; load `ev_e1dabf77119a`, `ev_03056a2c651c`;
  `DEFAULT_WRITE_PATH` `ev_4353fb49e71e`; `g_pSaveRestoreFileSystem` `ev_8b9796fa4cad`, its
  initializer `ev_ba29680b63bf` / `ev_4a824aeae0e9`, its vtable `ev_4544e05887bc`. File system
  bundle: the interface registration `ev_73b34733333a`, strings `ev_8aabb4462224`, `RenameFile`
  `ev_c6d5f970f6a6` / `ev_7d33b2aee4ff`, `AsyncWrite` `ev_53295d572f71`, its job's name copy
  `ev_1785c7a061ac`.
- **Confidence:** observed (Windows).
- **Status:** verified in game (Windows, `tests/game/savestates.ps1`, a hidden test copy, which
  #1019 removed with those savestates; `tests/game/vault_save_redirect.ps1` checks the run saves).
  Practice mode on `sp_a1_intro3` saved savestate 1 with `save_async` 1 and savestate 2 with
  `save_async` 0. The player was moved, then savestate 1 was loaded. The log shows "Loading game
  from SAVE\<steam id>\p2sr_savestate_1.sav..." and the player back at the saved position.
  Afterwards the user data's `savestates` folder held `p2sr_savestate_1.sav`, `.tga`,
  `p2sr_savestate_2.sav` and `.tga`. The test profile's `SAVE` folder, watched while the game
  ran, only ever held `sp_a1_intro3.hl1` to `.hl3`. The install's `SAVE` folder (only read) was
  the same before and after.
- **Risks:** a game update that reorders `IFileSystem` moves the slots. The module check catches
  a slot that leaves the module, but not a reorder inside it; the in-game test does. When a hook
  can't go in, every hook comes out again, the run saves stay off and the reason is in
  `p2sr_status`. Another tool that hooks the same slots chains with ours. The originals stay
  stored after removal, so our function keeps forwarding.

### `IBaseFileSystem`: `Size` and `FileExists`

- **Declared in:** `src/source_sdk/filesystem/file_system.h`; `IFileSystem::base` leads to it.
- **Module:** `filesystem_stdio.dll` (Windows), `filesystem_stdio.so` (Linux).
- **Function:** the `IBaseFileSystem` vtable at `+4` in the `VFileSystem017` object (`0x100473dc`).
  - 6: `0x1000c7a0` (RVA `0xc7a0`), `Size( name, path id )`. VProf "CBaseFileSystem::Size",
    opens the name `"rb"`, `ret 8`. MSVC puts overloads in reverse declaration order, so the
    by-name overload is slot 6 and `Size( handle )` (`0x10002c10`, "FS: Tried to Size NULL file
    handle!", `ret 4`) is slot 7.
  - 10: `0x1000d0d0` (RVA `0xd0d0`), `FileExists( name, path id )`. VProf
    "CBaseFileSystem::FileExists", `ret 8`.
- **Used by:** as above.
- **Signature (Windows):** n/a, the slots above.
- **Signature (Linux):** `Size` is slot 7 and `FileExists` 10 (#351). The `IBaseFileSystem` part of
  `CFileSystem_Stdio`'s vtable has offset-to-top −4 and the class's own typeinfo (`0x99240`),
  so it sits at `+4` as on Windows. Its entries are thunks that subtract 4 and call the real
  function. GCC keeps the overloads in declaration order, so the two `Size` overloads swap:
  - 6: `0x33b50` → `0x33a00`, `Size( handle )`, "FS:  Tried to Size NULL file handle!";
  - 7: `0x39bb0` → `0x39890`, `Size( name, path id )`, "FS:  Tried to Size NULL filename!",
    opens the name `"rb"`;
  - 10: `0x3a400` → `0x3a230`, `FileExists( name, path id )`, the
    "CBaseFileSystem::FileExists" scope.
- **Matches:** n/a, as above.
- **How found, evidence, confidence, risks:** as above. Save-restore slots 6 and 8 call base
  `+0x18` and `+0x28`.
- **Status:** verified in game (Windows), the same run, as far as the save and load reached
  them. The run didn't log which of the six hooks fired. That size and exists see the
  savestate's name at runtime is inferred from the save-restore slots that call them.

### The search path

The file system writes only under one of its search paths' roots
([engine_events.md](engine_events.md), the `0x10003950` check). So `redirect_saves` first
adds `<client folder>/saves` at the tail with the path ID `P2SR_SAVES` (`VFileSystem017` slot
10, the same call the demo recorder uses). It takes the paths out again,
with slot 11, when the hooks come out. At the tail every game folder is searched first, so the
folder can't shadow a game file.

### What still lands in the game's save folder

Only the run save's own files move. The level state files a save packs (`<map>.HL1` to `.HL3`)
are written in the game's `SAVE/<steam id>/` folder, as every save writes them, and the next
save or load overwrites them. The game reads them back from there: #208's test load logged
"Loading game from //DEFAULT_WRITE_PATH/SAVE/<steam id>/sp_a1_intro3.HL1". The save's
screenshot (`p2sr_vault.tga`) takes the save's name, so it moves with the `.sav`.

### Linux

The slots above (#351), with the file system module `filesystem_stdio.so` (#414). Verified in
game (2026-12-01, a hidden Linux copy under WSL, a virtual X display, `-ip 127.0.0.1`,
`tests/game/savestates.cfg` run directly):
- `p2sr_status` shows `savestates 1 active practice_only`;
- run mode refuses, and "savestate 9 isn't saved";
- `p2sr_savestate save 1` and, with `save_async 0`, `save 2` wrote `p2sr_savestate_1.sav`,
  `_1.tga`, `_2.sav` and `_2.tga` into `<user data>/savestates`, and nothing into the test
  profile's `SAVE` folder;
- `p2sr_savestate load 1` loaded `sp_a1_intro3` again and put the player back at the saved spot
  (`getpos` before the save and after the load: `-1344 3760 -53.53`);
- the test passed.

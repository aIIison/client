# Practice tools

Task 3.6 (#97), savestates #208, run saves #393. Format: [README](README.md).

Bookmarks, noclip, timescale and segment loops add no signature, slot or hook of their own.
They use the engine bridge's teleport (`CBaseEntity::Teleport`, see [coop.md](coop.md) and #91)
and the game's own console commands. Savestates use the game's own `save` and `load`. The
engine bridge hooks six file system slots so that a savestate's files live in the client's user
data, not in the game folder ([Savestates: the redirect](#savestates-the-redirect-208)).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | the save directory, the save and load, the save-restore file system; image base `0x10000000` |
| Windows | `bin/filesystem_stdio.dll` | `96150e5d9e605a651a0e1ebc0068fb5f8bb761d6fbe74d57a989ae849621ef5e` | `VFileSystem017` and its slots; image base `0x10000000`; added for #208 |
| Linux | `bin/engine.so`, `bin/filesystem_stdio.so` | not checked | no Linux copy was available for #208; port issue #351 |

The copies in `research/rea/bin/` were read with REA (Ghidra provider). The game folder was only
read. Evidence bundles: `research/rea/savestates-208-engine.json` and
`research/rea/savestates-208-filesystem.json`.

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
- **Confidence:** observed on Windows. Not checked on Linux.

## Savestates: the redirect (#208)

The practice tools save and load savestate N with the game's own `save p2sr_savestate_N` and
`load p2sr_savestate_N`. The engine bridge (`src/engine/save_redirect.cpp`, installed by
`EngineBridge::redirect_saves`) hooks six `IFileSystem` slots. Each hook rewrites a name
only when it is a file in the game's save folder whose name starts with `p2sr_savestate_`:
`[//<path id>/]SAVE<sep>[<digits><sep>]p2sr_savestate_<anything>`, either slash, `SAVE` in any
case (`redirect_save_name`). Such a name becomes `<user data>/savestates/<file>`. Every other
name passes through untouched. That includes the game's own saves and the level state files a
save packs.

The run saves (#393) use the same hooks. A single player run may start from the Vault save or
the Container Ride save; the client keeps them as `p2sr_vault` and `p2sr_containerride`
(`vault_save_name`, `container_ride_save_name` in `save_redirect.h`). A file in the game's save
folder named exactly one of those, then an extension or nothing (`p2sr_vault.sav`,
`p2sr_vault.tga`), becomes `<user data>/saves/<file>`. The game's own `vault.sav` and any
other name keep theirs. Savestate names follow the `savestates` row (`practice_only`); the run
saves don't, since they only move where a file lives, so they are redirected in run mode too.
The redirect is installed at the first frame whatever the row says.

Verified in game (Windows, `tests/game/vault_save_redirect.ps1`, a hidden test copy): in run
mode, with the `savestates` row off, `save p2sr_vault` on `sp_a1_intro1` (after
`map_wants_save_disable 0`, since the intro turns saving off) wrote `p2sr_vault.sav` and `.tga`
into the user data's `saves` folder. After `disconnect`, `load p2sr_vault` logged "Loading game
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

### `file_system_open_ex_slot`, `file_system_remove_file_slot`, `file_system_rename_file_slot`, `file_system_async_write_slot`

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
- **Used by:** `SaveRedirect::install` (`src/engine/save_redirect.cpp`), through
  `EngineBridge::redirect_saves`, for the `savestates` row (#208) and the run saves (#393).
- **Signature (Windows):** n/a, interface slots. `file_system_open_ex_slot = 71`,
  `file_system_remove_file_slot = 18`, `file_system_rename_file_slot = 19`,
  `file_system_async_write_slot = 79` (`src/engine/signatures_windows.cpp`).
- **Signature (Linux):** unverified: needs the Linux binaries (#351). The fields stay 0, so the
  row is unavailable on Linux. GCC's vtables don't group overloads in reverse and carry two
  destructor slots, so the Windows numbers can't be reused. To check: `filesystem_stdio.so`'s
  `CBaseFileSystem` vtable symbols for `OpenEx`, `RemoveFile`, `RenameFile` and `AsyncWrite`,
  and that `engine.so`'s save-restore file system calls the same slots.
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
- **Status:** verified in game (Windows, `tests/game/savestates.ps1`, a hidden test copy).
  Practice mode on `sp_a1_intro3` saved savestate 1 with `save_async` 1 and savestate 2 with
  `save_async` 0. The player was moved, then savestate 1 was loaded. The log shows "Loading game
  from SAVE\<steam id>\p2sr_savestate_1.sav..." and the player back at the saved position.
  Afterwards the user data's `savestates` folder held `p2sr_savestate_1.sav`, `.tga`,
  `p2sr_savestate_2.sav` and `.tga`. The test profile's `SAVE` folder, watched while the game
  ran, only ever held `sp_a1_intro3.hl1` to `.hl3`. The install's `SAVE` folder (only read) was
  the same before and after.
- **Risks:** a game update that reorders `IFileSystem` moves the slots. The module check catches
  a slot that leaves the module, but not a reorder inside it; the in-game test does. When a hook
  can't go in, every hook comes out again, the row stays unavailable and the reason is in
  `p2sr_status`. Another tool that hooks the same slots chains with ours. The originals stay
  stored after removal, so our function keeps forwarding.

### `file_system_base_offset`, `base_file_system_size_slot`, `base_file_system_file_exists_slot`

- **Module:** `filesystem_stdio.dll` (Windows), `filesystem_stdio.so` (Linux).
- **Function:** the `IBaseFileSystem` vtable at `+4` in the `VFileSystem017` object (`0x100473dc`).
  - 6: `0x1000c7a0` (RVA `0xc7a0`), `Size( name, path id )`. VProf "CBaseFileSystem::Size",
    opens the name `"rb"`, `ret 8`. MSVC puts overloads in reverse declaration order, so the
    by-name overload is slot 6 and `Size( handle )` (`0x10002c10`, "FS: Tried to Size NULL file
    handle!", `ret 4`) is slot 7.
  - 10: `0x1000d0d0` (RVA `0xd0d0`), `FileExists( name, path id )`. VProf
    "CBaseFileSystem::FileExists", `ret 8`.
- **Used by:** as above.
- **Signature (Windows):** n/a. `file_system_base_offset = 4`, `base_file_system_size_slot = 6`,
  `base_file_system_file_exists_slot = 10`.
- **Signature (Linux):** unverified: needs the Linux binaries (#351). The offset of the second
  base under GCC needs checking too.
- **Matches:** n/a, as above.
- **How found, evidence, confidence, risks:** as above. Save-restore slots 6 and 8 call base
  `+0x18` and `+0x28`.
- **Status:** verified in game (Windows), the same run, as far as the save and load reached
  them. The run didn't log which of the six hooks fired. That size and exists see the
  savestate's name at runtime is inferred from the save-restore slots that call them.

### The search path

The file system writes only under one of its search paths' roots
([engine_events.md](engine_events.md), the `0x10003950` check). So `redirect_saves` first
adds `<user data>/savestates` at the tail with the path ID `P2SR_SAVESTATES`, and
`<user data>/saves` with `P2SR_SAVES` (`VFileSystem017` slot 10, the same call the demo
recorder uses). It takes the paths out again,
with slot 11, when the hooks come out. At the tail every game folder is searched first, so the
folder can't shadow a game file.

### What still lands in the game's save folder

Only the savestate's own files move. The level state files a save packs (`<map>.HL1` to `.HL3`)
are written in the game's `SAVE/<steam id>/` folder, as every save writes them, and the next
save or load overwrites them. They aren't savestates, and the game reads them back from there:
the test's load logged "Loading game from //DEFAULT_WRITE_PATH/SAVE/<steam id>/sp_a1_intro3.HL1".
The save's screenshot (`p2sr_savestate_N.tga`) takes the savestate's name, so it moves with the
`.sav`.

### Linux

Unavailable until #351. The slot fields are 0 in `src/engine/signatures_linux.cpp`, so
`EngineBridge::save_redirect_supported` is false; the `savestates` row says so in `p2sr_status`,
and so does a line for the run saves, which then stay off too.

## Save files (#398)

The Fullgame screen checks that a run save is a save of `sp_a1_intro1` before it lists or copies
it (`features/fullgame_screen/run_saves.h`). The layout below was read from saves the game itself
wrote in a hidden test run (`save p2sr_containerride` on `sp_a1_intro1`), not from
engine code:

| Offset | Size | What |
|---|---|---|
| 0 | 4 | `JSAV` |
| 4 | 4 | version (116 in Portal 2) |
| 8 | 4 | a size (905 in the test save; not used) |
| 12 | 4 | symbol count (4095: one slot per hash bucket) |
| 16 | 4 | symbol table size in bytes (4198) |
| 20 | table size | the symbol names, NUL-terminated one after another; an unused slot is a lone NUL |
| after | | records: a 16-bit size, a 16-bit symbol index, then size bytes |

The first record is `GameHeader` (4 bytes, its field count); its fields follow as records:
`mapName` (128 bytes, the map's name NUL-padded), `comment` (80 bytes: the map's name padded with
spaces, then the elapsed time), `originMapName`, `landmark`, then the `GLOBAL` block. The check
looks the two names up in the table, requires `GameHeader` first, and compares `mapName` with the
map, case ignored.

Make one saves where the community's saves sit relative to the run's start inputs, found from the
map's own I/O (the entity lump of `maps/sp_a1_intro1.bsp`) and the announcer's scene table
(`scripts/vscripts/choreo/glados_scenetable_include.nut`), both read from the install:

- the container ride turns saving off on map spawn (`@command` `map_wants_save_disable 1`) and
  `enter_chamber_trigger` turns it back on; the wall break's third case fires
  `transition_out_of_container_rl.Trigger`, whose `OnTrigger` sends
  `camera_1.TeleportPlayerToProxy` 2.7 s later (the Container Ride start rule). Make one saves on
  the frame after that relay, with `map_wants_save_disable` 0 for the one save.
- the announcer's first relaxation vault line (`PreHub01RelaxationVaultIntro01`) fires
  `@glados.RunScriptCode(sp_a1_intro1_vault_start())` as it starts; its fourth line fires
  `@glados.RunScriptCode(GladosRelaxationVaultPowerUp())` (the Vault start rule) as it ends.
  Make one saves on the frame after the first.

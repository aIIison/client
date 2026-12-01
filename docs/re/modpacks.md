# Modpacks

#230 (first PR #413). Format: [README](README.md).

Modpacks are folders in the client's user data (`modpacks/<name>/`) with loose files in the
game's layout or VPKs. The client mounts them while the game runs, through the file system's
own VPK list, and reloads the materials and textures whose file changed through the material
system's own reload. No hook and no patch: three file system slots and one material system
slot, called on the game thread between frames. This note answers the questions #230 asked
before any code: how to add and remove content at runtime, what has to be flushed, what can
reload live, and what keeps a running map safe.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/filesystem_stdio.dll` | `96150e5d9e605a651a0e1ebc0068fb5f8bb761d6fbe74d57a989ae849621ef5e` | `VFileSystem017`: search paths, the VPK list, the read queue; image base `0x10000000` |
| Windows | `bin/materialsystem.dll` | `b8f69f58a3c9b2021343d9e961fbbbdccf571f2c7fd59301e58dbea90953c449` | `VMaterialSystem080`: material and texture reloads; image base `0x10000000` |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | strings only: the reload, flush and preload commands that lead to the model and sound split-offs |
| Windows | `portal2/pak01_dir.vpk`, `portal2_dlc1/pak01_dir.vpk`, `portal2_dlc2/pak01_dir.vpk` | not pinned | read for their header only: VPK version 1 |
| Linux | `bin/filesystem_stdio.so`, `bin/materialsystem.so` | not checked | no Linux copy was available; port issue #414 |

The copies were read with REA (Ghidra provider, its CLI with a snapshot per call, because the
shared MCP session was switching targets under another agent). Vtables and data were read with
a plain PE reader on the same copies. The game folder was only read. The REA outputs are in
`research/rea/modpacks-230/` (gitignored): `d_<address>.json` is the pseudocode of that
function, `s_engine.json` and `s_ms.json` the string searches.

## How the file system finds a file

`VFileSystem017` (object `0x10052e48`, primary vtable `0x10047424`, see
[practice.md](practice.md) for how it was found) keeps two lists:

- **Search paths** at `this+0x48` (a vector of `0x18`-byte entries, count at `+0x54`): folders
  and pack files with a path ID (`GAME`, `MOD`, ...).
- **VPKs** at `this+0x1dc` (a vector of `CPackedStore*`, count at `+0x1e8`): the game's
  `pak01_dir.vpk` and its DLC's.

Opening a relative name (`OpenEx`, slot 71 `0x1000c2c0`, through `0x1000c010` and the search
path iterator `0x1000bb00`) ends in the per-search-path open `0x10009b10`. For a relative name
it **first walks every VPK in the list, in order, with no path ID filter**, and only then the
search path's own folder. So any VPK in the list wins over every loose folder, the game's own
included, and the first VPK in the list wins over the later ones.

Consequences for modpacks:

- A loose file in an extra search path never beats a file the game has in `pak01`. Loose
  modpack files therefore can't simply be a search path: the client packs a modpack's loose
  materials into a VPK of its own and mounts that.
- A VPK added at the head of the list beats the game and its DLC. That is how a modpack wins.

Evidence: `OpenEx` `ev_afd0722926eb`, read open `ev_ae1d0b23b301`, iterator
`ev_ad03dbd563ea`, per-path open `ev_fd8d47882c56`. Confidence: observed.

## Adding and removing at runtime

### `file_system_add_vpk_file_slot`, `file_system_remove_vpk_file_slot`

- **Module:** `filesystem_stdio.dll` (Windows), `filesystem_stdio.so` (Linux).
- **Function:** slots of `VFileSystem017`'s primary vtable.
  - 110: `0x10008d40` (RVA `0x8d40`), `AddVPKFile( const char* base, int add_type )`. It
    normalizes the name, returns if a VPK of that name is already listed, constructs a
    `CPackedStore` (`0x2ac4` bytes, constructor `0x1002e0b0`, which opens `"%s_dir.vpk"` and
    the numbered archives next to it), then appends it (`add_type` 1) or inserts it at index 0
    (any other value). The client passes 0: head.
  - 111: `0x10005d30` (RVA `0x5d30`), `RemoveVPKFile( const char* base )`. Finds the VPK by
    name, takes it out of the list and destroys the store, whose teardown `0x1002dbf0` closes
    up to 512 archive handles.
- **Used by:** `src/engine/asset_mounts.cpp` (`AssetMounts::mount`, `unmount`, `remove`), #230.
- **Signature (Windows):** n/a, interface slots. `file_system_add_vpk_file_slot = 110`,
  `file_system_remove_vpk_file_slot = 111` (`src/engine/signatures_windows.cpp`).
- **Signature (Linux):** none yet; the fields stay 0 and the `modpacks` row is unavailable
  (port issue #414). GCC's vtables order overloads differently and
  carry two destructor slots, so the Windows numbers can't be reused.
- **Matches:** n/a. The slots were read in the vtable at `0x10047424 + 4 * slot` and each
  target named from its body (the `"%s_dir.vpk"` constructor, the list insert and erase).
- **How found:** the string `"_dir.vpk"` leads to the `CPackedStore` constructor; its only
  callers are `AddVPKFile` and the search path code that mounts `pakNN_dir.vpk`; `AddVPKFile`'s
  address is in the vtable at slot 110, the function after it (slot 111) is its inverse.
- **Evidence:** vtable bytes `ev_7f6ce370c044`; `AddVPKFile` `ev_70ac138fcc85`;
  `RemoveVPKFile` `ev_8021d931dbf6`; `"_dir.vpk"` trace `ev_93380a890ed2`; store teardown
  `ev_47aed1c1583d`.
- **Confidence:** observed.
- **Status:** verified in game on Windows, see [Checked in game](#checked-in-game).

What a removed VPK takes with it: any file handle the engine still holds into it reads from a
closed archive. Materials and textures are read whole when they load, so a VPK holding only
those can come out at any time. A sound the game streams keeps its handle open for as long as
it plays, so a VPK that may hold sounds must not come out while a map is loaded.

### `AddSearchPath` and `RemoveSearchPath` (not used)

Slot 10 `AddSearchPath` (`0x1000b330`) and slot 11 `RemoveSearchPath` (`0x10009610`) are what
the engine itself uses. Both call slot 44 first (below). `AddSearchPath` adds through
`0x1000b0a0` (at the head for type 0, else the tail; the same path and ID is never listed
twice). When the path holds `portal2` and the ID is `GAME`, `MOD` or `PLATFORM`, it also mounts
`xlsppatch`, `update` and every `<base>_dlcN` folder (skipping one with `dlc_disabled.txt`)
with their `pakNN_dir.vpk`, and then the path's own `pakNN_dir.vpk` through `AddVPKFile` at the
tail. `RemoveSearchPath` takes none of those VPKs out again.

So a modpack mounted as a search path would either lose to `pak01` (loose files) or drag DLC
mounting along with it, and its VPKs would stay behind when it is removed. The client doesn't
call either; the game's own DLC mounting is never touched, as decided for #16 (lean mounts
dropped). Evidence: `AddSearchPath` `ev_7f63995d8f9a`, internal add `ev_20e43ce3f0b8`,
`RemoveSearchPath` `ev_9cc99ef87552`.

### `file_system_async_finish_all_slot`

- **Module:** `filesystem_stdio.dll`.
- **Function:** slot 44, `0x10011020` (RVA `0x11020`): waits until the file system's queue of
  asynchronous reads at or above a priority has finished. `AddSearchPath` and
  `RemoveSearchPath` call it through `[vtable+0xb0]` with `0x80000000` (every priority) before
  they touch the search path vector, which has no lock of its own (lookups copy the list under
  the critical section at `this+0x28`, edits don't take it).
- **Used by:** `AssetMounts::finish_reads` and `settle`, before every mount change, the way the
  file system does it itself.
- **Signature (Windows):** `file_system_async_finish_all_slot = 44`. **Linux:** none yet (#414).
- **How found:** the indirect call at the start of `AddSearchPath` and `RemoveSearchPath`;
  slot 44 of the vtable is `0x10011020`, which loops on the job queue's count.
- **Evidence:** `ev_d620b8985182`, and the two callers above.
- **Confidence:** observed. **Status:** verified on Windows.

`AddVPKFile` and `RemoveVPKFile` don't call it themselves. The client calls it first, and
before that makes the material system single-threaded for the frame (below), so neither the
read queue nor the render thread opens a file while the list changes. A thread that opens a
file in that window anyway (a sound starting on the mixer thread) is the same risk the engine
takes in its own `AddSearchPath`; the client never changes mounts while a load runs.

## Reloading what changed

### `material_system_reload_files_slot`

- **Module:** `materialsystem.dll` (Windows), `materialsystem.so` (Linux).
- **Function:** slot 131 of `VMaterialSystem080` (object `0x1010b9d8`, vtable `0x1009c804`):
  `ReloadFilesInList( IFileList* )` at `0x100120c0` (RVA `0x120c0`). For every material it
  calls the material's slot 96 (`0x10004fd0`), which builds `"materials/<name>.vmt"` and asks
  the list's slot 0 (`IsFileInList`), also for the material's include and patch files, then
  slot 97 (`0x10006520`) reloads the flagged ones. Then the texture manager (object
  `0x101209f8`, vtable `0x100a1574`) slot 37 (`0x100451b0`) walks every texture: each
  `CTexture` (vtable `0x1009f45c`) slot 54 (`0x1002ff60`) skips procedural textures (slot 23)
  and render targets (slot 20), names the file `"materials/%s.vtf"` (`0x1002ff10`), asks
  `IsFileInList` and, when listed, downloads it again (slot 13). Slot 1 of the list
  (`Release`) isn't called.
- **Used by:** `AssetMounts::reload_files` with `sdk::FileList`
  (`src/engine/interfaces/filesystem.h`), whose `IsFileInList` asks the modpacks' sorted list of
  changed paths.
- **Signature (Windows):** `material_system_reload_files_slot = 131`. **Linux:** none yet (#414).
- **How found:** the strings of `mat_reloadmaterial`, `mat_reloadallmaterials` and
  `mat_reloadtextures` lead to `ReloadMaterials` (slot 80, `0x10012740`) and
  `ReloadTextures` (slot 79, `0x1000d920`); next to them in the vtable, slot 131 takes one
  interface pointer and calls the per-material and per-texture checks above.
- **Evidence:** reload strings `ev_ff023d7d6979`; `ReloadFilesInList` `ev_268ace9437b9`;
  material slot 96 `ev_ac73223ab05b`, slot 97 `ev_d039870f9557`; texture manager walk
  `ev_0c56344c6610`; `CTexture` slot 54 `ev_607652b16678`, its name `ev_b9d4104d49b6`;
  `VMaterialSystem080` trace `ev_a55e722d5573`.
- **Confidence:** observed. **Status:** verified on Windows.

`ReloadFilesInList` doesn't make the material system single-threaded; `ReloadMaterials` does.
`ReloadMaterials( filter )` (slot 80) first calls `0x1000d360` ("Can't force single thread from
within thread", "Forcing queued mode off!"), which flushes the queued render thread and runs
single-threaded for the rest of the frame; with a null filter it uncaches every material
(slot 76) and caches the used ones again (slot 78), with a filter it reloads the materials
whose name holds it (a `*`-separated list). The client calls it with a filter no material name
holds (`"|p2sr|"`) to get the single-threaded frame without a reload, then changes the mounts,
then calls `ReloadFilesInList`. Evidence: `ReloadMaterials` `ev_8d362f44f4cf`,
`ForceSingleThreaded` `ev_2152b8c576bc`. `ReloadMaterials( nullptr )` and `ReloadTextures( )`
(`IMaterialSystem`'s own slots, already in `interfaces/materials.h`) are the full reload the
client falls back to when more than 4096 files changed.

There is no engine command that reloads one texture; `mat_reloadtextures` reloads all of them.
`ReloadFilesInList` is the only per-file path found.

## Live, at the next load, or not at all

| Content | Live | How |
|---|---|---|
| Materials (`.vmt`) and textures (`.vtf`) | yes | `ReloadFilesInList`, above: only the changed ones |
| Models (`.mdl` and friends) | not yet | the engine has `r_flushlod` ("Flush and reload LODs.") and purges unreferenced models when a map loads (`CResourcePreloadModel`, "Purging", `-nopreloadmodels`); whether a model can be reloaded in place is a split-off issue |
| Sounds (`.wav`, `.mp3`) | not yet | `snd_async_flush` ("Flush all unlocked async audio data"), `playflush` ("Play a sound, reloading from disk") and the map load purge (`CResourcePreloadSound`, `-nopreloadsounds`) are the leads; a split-off issue |

Evidence for the engine strings: `ev_47d8ae0caa5d`. Confidence: observed (strings); what they
do is inferred from their help text and not yet checked.

So this first PR reloads materials and textures live. A modpack's own VPK may hold models and
sounds too: they are mounted with it and the game reads them whenever it loads them next.
That a model or sound the game has already cached stays as it was is inferred, not checked. Loose `models/` and `sound/` files aren't
mounted yet; the Modpacks page says so for each modpack that has some.

## Crash safety while a map runs

- Mounts change only on the game thread, between frames, never while a load runs
  (`game_state_t::m_loading`), and only after `settle( )`: the material system single-threaded
  for the frame and the read queue empty.
- A VPK the client built holds materials and textures only, which are read whole: it comes out
  at any time.
- A modpack's own VPK may hold a sound that is streaming: when a change would take one out
  while a map is loaded, the whole change waits until no map is loaded and the page says
  "Applies when you leave the map".
- At shutdown the engine bridge takes every mounted VPK out in `remove_hooks` (the game's
  `ClientShutdown`, or the client's removal while `client.dll` is loaded), never at process exit
  when the file system module may be gone.
- Every mounted VPK's base path is absolute and ASCII as the file system takes it; the client's
  user data folder with letters outside ASCII is a known limit (the file system's `char*` paths
  are the ANSI code page on Windows).

## Run mode

Modpacks change what the game shows, which can change what a runner sees (a see-through wall
texture). The `modpacks` row is `practice_only`: in Run mode nothing is mounted, and leaving
Practice takes every modpack out (a modpack's own VPK when the map is left). Allowing purely
cosmetic content in runs is a verifier question, not settled here.

## The VPK format

The game's VPKs (`portal2/pak01_dir.vpk` and both DLC folders) are version 1: signature
`0x55aa1234`, version 1, tree size, then the tree (extension, folder, name, each level ending
with an empty string; a space for an empty part), each entry with CRC-32, preload byte count,
archive index, offset, length and the `0xffff` terminator. Read from the files' headers with a
plain reader. The client writes the same version (`src/features/modpacks/vpk.cpp`): one
`<base>_dir.vpk` with no preload data and one archive `<base>_000.vpk`, the layout of the
game's own (`CPackedStore`'s constructor opens `"%s_dir.vpk"`). It reads version 1 and 2
directories of a modpack's own VPKs to know which files they hold.

## Checked in game

Windows 11, `tests/game/modpacks.ps1` (one hidden run of `tests/game/modpacks.cfg`), in
`sp_a1_intro4` while the map runs:

- `mat_crosshair` named the wall in view, `metal/black_wall_metal_005a`. The test's modpack then
  held a VMT of that name (UnlitGeneric over a 4x4 magenta VTF). Switching the modpack on built
  its VPK, mounted it at the head and reloaded 2 files: the walls turned magenta, no restart,
  no crash.
- The VTF repainted green on disk, then Reload: a new VPK, the old one out, 1 file reloaded, the
  walls green.
- The modpack switched off: nothing mounted, 2 files reloaded, the map's own wall back. The
  material system then prints `"materials/p2sr_test/solid.vtf": can't be found on disk` once:
  the modpack's own texture, which nothing uses any more, is reloaded too and is gone.
- Nothing was written into the game folder but the game's own `steam_appid.txt` (see the
  decisions log, 2026-11-28).

Not checked in game: a modpack's own VPK (unit tested), the wait for leaving the map, and the
fallback to a full reload.

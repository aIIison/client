# Modpacks

#230 (first PR #413), models #415. Format: [README](README.md).

Modpacks are folders in the client's user data (`modpacks/<name>/`) with loose files in the
game's layout or VPKs. The client mounts them while the game runs, through the file system's
own VPK list, reloads the materials and textures whose file changed through the material
system's own reload, and every loaded model when a model's file changed through the engine's own
model reload. No hook and no patch: three file system slots, one material system slot and one
engine command's callback, called on the game thread between frames. This note answers the questions #230 asked
before any code: how to add and remove content at runtime, what has to be flushed, what can
reload live, and what keeps a running map safe.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/filesystem_stdio.dll` | `96150e5d9e605a651a0e1ebc0068fb5f8bb761d6fbe74d57a989ae849621ef5e` | `VFileSystem017`: search paths, the VPK list, the read queue; image base `0x10000000` |
| Windows | `bin/materialsystem.dll` | `b8f69f58a3c9b2021343d9e961fbbbdccf571f2c7fd59301e58dbea90953c449` | `VMaterialSystem080`: material and texture reloads; image base `0x10000000` |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | the model reload (`r_flushlod`, `CModelLoader`), the map load's model purge; strings for the sound split-off |
| Windows | `bin/datacache.dll` | `83b003117f814dc8d5c0b931be966c72c0eb18b3ae6b4445511cbacc3a6a3fc6` | `MDLCache004`: the model cache's flush flags; image base `0x10000000` |
| Windows | `portal2/pak01_dir.vpk`, `portal2_dlc1/pak01_dir.vpk`, `portal2_dlc2/pak01_dir.vpk` | not pinned | read for their header only: VPK version 1 |
| Linux | `bin/filesystem_stdio.so`, `bin/materialsystem.so` | not checked | no Linux copy was available; port issue #414 |

The copies were read with REA (Ghidra provider, its CLI with a snapshot per call, because the
shared MCP session was switching targets under another agent). Vtables and data were read with
a plain PE reader on the same copies. The game folder was only read. The REA outputs are in
`research/rea/modpacks-230/` (gitignored): `d_<address>.json` is the pseudocode of that
function, `s_engine.json` and `s_ms.json` the string searches. The models' (#415) are in
`research/rea/modpacks-415/`, one JSON per REA CLI call, named after the command and address.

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
| Models (`.mdl`, `.vvd`, `.vtx`, `.ani`) | yes | the engine's reload of every loaded model, [Models](#models-415) |
| Collision (`.phy`) | no | never flushed by that reload; read when the model loads fresh, after a map without it or a restart |
| Sounds (`.wav`, `.mp3`) | not yet | `snd_async_flush` ("Flush all unlocked async audio data"), `playflush` ("Play a sound, reloading from disk") and the map load purge (`CResourcePreloadSound`, `-nopreloadsounds`) are the leads; a split-off issue |

Evidence for the engine strings: `ev_47d8ae0caa5d`. Confidence: observed (strings); what they
do is inferred from their help text and not yet checked.

So materials, textures (#230) and models (#415) reload live. A modpack's loose model files
(`.mdl`, `.vvd`, `.vtx` of any LOD or renderer, `.ani`, `.phy` under `models/`) are packed into
the VPK the client builds for it, with its materials; anything else under `models/` isn't. A
modpack's own VPK may hold sounds too: they are mounted with it and the game reads them whenever
it loads them next. Loose `sound/` files aren't mounted yet; the Modpacks page counts them as
"not loaded yet".

## Models (#415)

Can a model reload in a running map? Yes, through the engine's own reload of every loaded
studio model, the one `r_flushlod` ("Flush and reload LODs.") runs and the LOD settings' change
callback runs (`0x100ef1e0`, which calls it after `UpdateStudioRenderConfig` when the value
changed). There is no reload of one model: the engine flushes them all and reads every loaded one
again, so the client runs it once per change that touched a model's file, and only then.

### `model_reload_command`

- **Module:** `engine.dll` (Windows), `engine.so` (Linux).
- **Function:** the callback of the console command `r_flushlod`, `0x100ef240` (RVA `0xef240`):
  `UpdateStudioRenderConfig( )` (`0x100edc20`), then, unless the byte at `0x106176ec` is set
  (the engine skips it in the same check in a dozen other places; inferred: text or dedicated
  mode), the model loader's (`CModelLoader`, object `0x106194e8`, vtable `0x10371dd4`, reached
  through the pointer at `0x10435b08`) slot 19, `0x100ff600`, with 1. Slot 19 ignores its
  argument (`ret 4`, never read) and:
  1. calls slot 67 of the client DLL's `VClient016` (`g_ClientDLL`, `0x105001d8`) and slot 34 of
     the server's game DLL (`0x106b4e9c`, the one `serverGameDLL->DLLInit` uses), each only when
     loaded: inferred to be each side's `InvalidateMdlCache`, which drops every entity's cached
     model data (`CStudioHdr`) so it is built again from the new header;
  2. calls slots 10 and 14 of the model renderer (`0x106167d8`, vtable `0x1036f9ec`, next to the
     static props' colour mesh allocator), which release and restore its per-instance data;
  3. calls `IMDLCache::Flush( 0x7ffffffb )` (`MDLCache004`, `0x106d4698`, slot 26): every flush
     flag but collision (`0x4`) and the lock override (`0x80000000`);
  4. for each model in its list that is loaded and a studio model (type 3), between
     `BeginLock` and `EndLock` (slots 30, 31), `GetStudioHdr` (slot 13) and `GetHardwareData`
     (slot 15) with the model's handle: the header, the meshes and the vertices are read again
     from the file system, which finds the winners of the mounts as they are now.
- **The flush flags** (`datacache.dll`, `CMDLCache` vtable `0x1002f0dc`, RTTI `.?AVCMDLCache@@`):
  slot 26 (`0x1000cb70`) walks every handle and calls slot 25 (`0x1000fa10`, per handle), which
  frees by flag in `0x1000f900`: `0x1` the header, `0x2` the hardware data (meshes), `0x4`
  collision (releases the `.phy` data, notifying the cache type 2), `0x8` animation blocks,
  `0x10` the virtual model, `0x20` the autoplay list, `0x40` the vertices. Slot 27 is
  `GetModelName` ("models/error.mdl" for an invalid handle), slot 13 prints
  "CMDLCache::GetStudioHdr(0x%X) : invalid" for a missing one.
- **Used by:** `src/engine/model_reload.cpp` (`ModelReload`, owned by `AssetMounts`):
  `AssetMounts::reload_models` after `settle( )` and the mount change, in the same frame
  (`Modpacks::apply`).
- **Signature (Windows):** n/a, a console command by name: `model_reload_command =
  "r_flushlod"` (`src/engine/signatures_windows.cpp`). `ModelReload::install` finds it with
  `ICvar::FindCommand` and takes its callback only when the command's callback flags have neither
  the `CCommand` bit (`0x02`) nor the callback interface bit (`0x04`), as the argument-less
  constructor `0x102781a0` leaves them (`and byte [esi+0x20], 0xf9`), and the callback is in
  executable memory. It calls it directly, so the reload runs in the frame the mounts changed,
  not at the next command buffer run.
- **Signature (Linux):** none yet; the field stays null, models change only when the game loads
  them again (port issue #414; modpacks are off on Linux until then).
- **Matches:** one command of that name; the callback is one function.
- **How found:** the string `r_flushlod` (`0x1036fc78`) has one reference, the command's static
  registration at `0x103305d0`: `push 0` (flags), `push 0`, the help text, the callback
  `0x100ef240`, the name, `mov ecx, 0x10615c04`, `call 0x102781a0`. The model loader is the
  object `CModelLoader::m_ModelPool`'s constructor names (`0x101013a0`, static init
  `0x10331700`); slot 19's calls named the client and server DLL pointers by the strings next to
  their other uses ("VClient016", "serverGameDLL->DLLInit - Start") and the model cache by slot
  26 matching `CMDLCache`'s flush-all.
- **Evidence:** string search `ev_dfc62ad981ee`, xref `ev_62049d4b4b2b`, trace
  `ev_4fff76a4ae95`; registration bytes `ev_c1e5d2833490`; callback bytes `ev_dba58c89fe7c`;
  `CModelLoader` vtable `ev_d9f664ed23cb`; slot 19 pseudocode `ev_505677747bd0`; `CMDLCache`
  vtable `ev_961b6ebc2326`, flush-all `ev_7a09b5106806`, per-model flush `ev_78560cfc96a1`;
  engine strings `ev_3b1518a979ee`, datacache strings `ev_c0c0084e3e62`.
- **Confidence:** observed (calls, flags, slots); inferred (what the client and server slots are
  called, the guard byte). **Status:** verified in game on Windows, see
  [Checked in game](#checked-in-game).

### What a map load does with models

`CResourcePreloadModel`'s purge (`0x10101670`, "CResourcePreloadModel: Purging: %s") runs at a
map load: a studio model the new map touched (flag `0x8000` on the model, cleared as it goes)
stays loaded with all its data, every other one is unloaded, and the anim blocks of all are
flushed (`Flush( 0x8 )`). With its argument set it purges every model. So without a reload a
changed model the next map uses again keeps its old data: "at the next map load" isn't a promise
the engine keeps, which is one more reason the client always runs the reload when a model's file
changed, in a map or in the menu. Evidence: trace `ev_4d071475976c`, pseudocode `ev_e51e4bf19da4`.

### What is unsafe, and what the client does about it

- **A model in use by an entity.** Its header, meshes and vertices are freed and read again
  while entities point at the old ones. The engine's reload handles that itself: the client's
  and the server's per-entity model data is dropped first (step 1) and the renderer's
  per-instance data released and restored (step 2). What it can't handle is a model whose
  skeleton or sequences changed: an entity keeps its sequence number and bone setup, so a model
  with fewer bones or sequences than the one it replaces can read past the new arrays. That is a
  content rule for modpack authors: change a model's look freely, keep its skeleton, or reload
  the map.
- **Ragdolls and physics.** Collision is never flushed by the reload (flag `0x4` is left out):
  physics objects keep the collision data they were made from. A changed `.phy` is read only when
  the model loads fresh, after a map that doesn't use it (the purge above) or a restart; the page
  and `p2sr_modpacks` say so. A ragdoll's bone mapping comes from the model it was made from, the
  same skeleton rule.
- **The model cache's asynchronous loads.** The model cache reads parts of a model when it needs
  them (`mod_load_mesh_async`, `mod_load_anims_async`, `mod_load_vcollide_async`; animation
  blocks by offset into the `.ani` file, "MDLCache: Begin load Anim Block %s (block %i, bytes
  %d)"). Two consequences:
  - the read queue must be empty when the mounts change: `settle( )` waits for every queued read
    (`file_system_async_finish_all_slot`) after making the material system single-threaded for
    the frame;
  - a model's files must never change under the cache without the reload right after, or it
    pairs an old header with new vertices or animation blocks from the new `.ani`. So the client
    runs the reload in the same frame as the mount change, before anything draws, and the reload
    flushes the animation blocks too (`0x8`). Without the reload (an OS where the command isn't
    known), a change that touches a model's file waits until no map is loaded.
- **The built VPK while a map is loaded.** A VPK the client built may now hold models. It can
  still come out while a map runs: the `.mdl`, `.vvd` and `.vtx` are read whole, and the `.ani`
  blocks that are read later come from the new winner after the reload, never from the VPK that
  went. A modpack's own VPK still waits until the map is left (it may hold a streaming sound).
- **Bounds.** The engine's `model_t` keeps the bounds it read at load; the reload doesn't refresh
  them (slot 19 never writes the model). A model that grew may be culled by its old box at the
  edges of the view until the map loads again. Not seen in the in-game check.

## Crash safety while a map runs

- Mounts change only on the game thread, between frames, never while a load runs
  (`game_state_t::m_loading`), and only after `settle( )`: the material system single-threaded
  for the frame and the read queue empty.
- A VPK the client built holds materials and textures, read whole, and models, which reload in
  the same frame (see [Models](#models-415)): it comes out at any time.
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
texture). #230 kept them to Practice mode; on 2026-12-01 the maintainer allowed them in runs (see
the decisions log). The `modpacks` row is `pending_approval`: active in both modes, the run badge
says not verified while it is on, and `run_mode::counting_reasons` leaves that reason out, so
attempts still count, as with the performance fixes. Whether verifiers accept them, or only
purely cosmetic content, is still their question.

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
- Models (#415): the modpack also held `models/p2sr_test/swap.*` (`.mdl`, `.vvd`, `.dx90.vtx`,
  `.vtx`, `.phy`), the game's `props/lab_desk01` copied out of its own `pak01` (read only).
  Switching the modpack on reported 4 model files and 1 collision file along with the materials.
  `prop_dynamic_create p2sr_test/swap` put the desk in view (a model with `prop_data`, such as
  the cube, is refused by `prop_dynamic`). The wrapper then wrote `props/testchambersign`'s files
  over it, and Reload ran `r_flushlod`'s callback in the running map: "Reloaded every loaded
  model: 4 model files changed", the desk gone from the frame and the sign in its place, no
  crash and nothing new in the console. Switching the modpack off reloaded the models again;
  the engine then prints `Failed to load models/p2sr_test/swap.mdl!` once, since the prop's
  model exists nowhere any more, and the game runs on.
- Nothing was written into the game folder but the game's own `steam_appid.txt` (see the
  decisions log, 2026-11-28).

Not checked in game: a modpack's own VPK (unit tested), the wait for leaving the map, the
fallback to a full reload, a changed `.phy` after the model loads fresh, a model with more bones
or other animations than the one it replaces, and a model in use by a ragdoll or a physics
object.

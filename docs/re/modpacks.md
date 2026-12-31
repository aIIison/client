# Modpacks

#230 (first PR #413), models #415, sounds #416, model changes and own VPKs #606. Format:
[README](README.md).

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
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | the model reload (`r_flushlod`, `CModelLoader`), the map load's model purge; how the sound system keeps a sound (#416); image base `0x10000000` |
| Windows | `bin/shaderapivk.dll` | `90dfb4c5427074aa1f3c4c097aa5711d65323c601c28ede9f4cb25bd4400b868` | #519: the sampler bind that faulted on a deleted texture, the command buffer executor; image base `0x10000000` |
| Windows | `bin/datacache.dll` | `83b003117f814dc8d5c0b931be966c72c0eb18b3ae6b4445511cbacc3a6a3fc6` | `MDLCache004`: the model cache's flush flags; image base `0x10000000` |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | #606: the bone blend a crash dump faulted in; image base `0x10000000` |
| Windows | `portal2/pak01_dir.vpk`, `portal2_dlc1/pak01_dir.vpk`, `portal2_dlc2/pak01_dir.vpk` | not pinned | read for their header only: VPK version 1 |
| Linux | `bin/linux32/filesystem_stdio.so` | `44a6ccc76805199cc2b17db3050df42e2b98888b38fa8f05e70364f861144dcd` | #414: `VFileSystem017`, `CFileSystem_Stdio` vtable at `0x99288` (slot 0 at `0x99290`); no method symbols |
| Linux | `bin/linux32/materialsystem.so` | `b3926e4624570baccb87e6cf8eae2971c030a666f965a32bf4e3fec086a18458` | #414: `CMaterialSystem` vtable at `0x119800` (slot 0 at `0x119808`) |
| Linux | `bin/linux32/engine.so` | `3bdd4bf75ed7e03e7795dc0ad12128ad7549852b5f15053e9d54a164df74a199` | #414: `r_flushlod` |

The Linux copies (#414) were taken from a native Linux install (Steam under WSL) and read with
IDA (idalib). The vtables were read as raw words and each slot was named from its function's
body, since these modules export no method names.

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

### `IFileSystem::AddVPKFile` and `RemoveVPKFile`

- **Declared in:** `src/source_sdk/filesystem/file_system.h`.
- **Module:** `filesystem_stdio.dll` (Windows), `filesystem_stdio.so` (Linux).
- **Function:** slots of `VFileSystem017`'s primary vtable.
  - 110: `0x10008d40` (RVA `0x8d40`), `AddVPKFile( const char* base, int add_type )`. It
    normalizes the name, returns if a VPK of that name is already listed, constructs a
    `CPackedStore` (`0x2ac4` bytes, constructor `0x1002e0b0`, which opens `"%s_dir.vpk"` and
    the numbered archives next to it, or the name itself, see [The VPK format](#the-vpk-format)),
    then appends it (`add_type` 1) or inserts it at index 0 (any other value). The client
    passes 0: head.
  - 111: `0x10005d30` (RVA `0x5d30`), `RemoveVPKFile( const char* base )`. Finds the VPK by
    name, takes it out of the list and destroys the store, whose teardown `0x1002dbf0` closes
    up to 512 archive handles.
- **Used by:** `src/engine/assets/asset_mounts.cpp` (`AssetMounts::mount`, `unmount`, `remove`), #230.
- **Signature (Windows):** n/a, the interface slots above.
- **Signature (Linux):** the same numbers, `110` and `111` (#414). They were read in the
  `CFileSystem_Stdio` vtable (`0x99290 + 4 * slot`), not assumed: this vtable has no destructor
  slots before them, and the overloads keep Windows' order here.
  - Slot 110 (`0x38cf0`) builds the `"<path>"` VPK object (10948 bytes) unless the list at
    `this+488` (count `this+500`) already has one of that name. It opens it and inserts it at
    the tail for add type 1, else at the head.
  - Slot 111 (`0x2fe50`) finds the entry by name, frees it and closes the gap.
  - `AddSearchPath` (slot 10, `0x3f790`) adds each `pakNN` through `+440`, slot 110, with 1,
    which ties the add down independently.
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

### `GetSearchPath` and `GetVPKFileNames`: what is mounted

A demo lists what the game looks in (#2204, `SearchPaths::mounted`). Read with a plain disassembly (capstone) of
`filesystem_stdio.dll`, SHA-256 `78d4c8050ccb838cfaaa616a3d8029810a8bf52d9f0782f8369bbcfc426617a6`, build 27196539.

- Slot 16 (`0x1000bcf0`), `GetSearchPath( id, with map packs, out, size )`: the folders of a path ID in their order,
  `;` between them. It returns the whole length, also when that didn't fit.
- Slot 112 (`0x10008f00`), `GetVPKFileNames( CUtlVector< CUtlString >& )`: the name of every VPK of the list, first wins.
  The texts and the list are from `g_pMemAlloc` (`tier0`), so the client frees them there.
- **Linux:** taken to be the same numbers and not read in a Linux file. Slots 10, 11, 18 and 19 around the first and 110
  and 111 before the second are the same there, and this vtable has no destructor slots before them.

### `AddSearchPath` and `RemoveSearchPath` (not for modpacks)

Slot 10 `AddSearchPath` (`0x1000b330`) and slot 11 `RemoveSearchPath` (`0x10009610`) are what
the engine itself uses. Both call slot 44 first (below). `AddSearchPath` adds through
`0x1000b0a0` (at the head for type 0, else the tail; the same path and ID is never listed
twice). When the path holds `portal2` and the ID is `GAME`, `MOD` or `PLATFORM`, it also mounts
`xlsppatch`, `update` and every `portal2_dlcN` folder (skipping one with `dlc_disabled.txt`)
with their `pakNN_dir.vpk`, all looked for in the folder above the path, and then the path's own `pakNN_dir.vpk` through `AddVPKFile` at the
tail. `RemoveSearchPath` takes none of those VPKs out again.

So a modpack mounted as a search path would either lose to `pak01` (loose files) or drag DLC
mounting along with it, and its VPKs would stay behind when it is removed. The client doesn't
call either for one; the game's own DLC mounting is never touched, as decided for #16 (lean mounts
dropped).

It does call both for `<user data>/workshop`, the client's own workshop maps
(`SearchPaths::use_workshop`): at the tail of `GAME`, so the game's own copy of a map wins. There is no VPK in
it and no `portal2_dlcN` beside it, so nothing else mounts, also when the user data's path holds `portal2`. A savestate
brings the list of search paths back as it was, so the folder is put in again after each one. Evidence: `AddSearchPath` `ev_7f63995d8f9a`, internal add `ev_20e43ce3f0b8`,
`RemoveSearchPath` `ev_9cc99ef87552`.

### `IFileSystem::AsyncFinishAll`

- **Declared in:** `src/source_sdk/filesystem/file_system.h`.
- **Module:** `filesystem_stdio.dll`.
- **Function:** slot 44, `0x10011020` (RVA `0x11020`): waits until the file system's queue of
  asynchronous reads at or above a priority has finished. `AddSearchPath` and
  `RemoveSearchPath` call it through `[vtable+0xb0]` with `0x80000000` (every priority) before
  they touch the search path vector, which has no lock of its own (lookups copy the list under
  the critical section at `this+0x28`, edits don't take it).
- **Used by:** `AssetMounts::finish_reads` and `settle`, before every mount change, the way the
  file system does it itself.
- **Signature (Windows):** n/a, slot 44. **Linux:** the same (#414):
  `0x46680` takes the job queue at `this+204` and runs its finish-all (its slot 17) with the
  priority mapped as on Windows. `RemoveSearchPath` (slot 11, `0x387f0`) calls `+176`, slot 44,
  with `0x80000000` first, as the Windows one does.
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

### `IMaterialSystem::ReloadFilesInList`

- **Declared in:** `src/source_sdk/materialsystem/material_system.h`.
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
  (`src/source_sdk/filesystem/file_system.h`), whose `IsFileInList` asks the modpacks' sorted list of
  changed paths.
- **Signature (Windows):** n/a, interface slot 131. **Linux:** the same (#414):
  `0x473e0` walks the material dictionary at `this+460` and calls each material's `+384` (slot
  96) with the list, then `+388` (slot 97), then the texture manager's `+148` (slot 37) with the
  list: Windows' structure exactly. The list's own vtable keeps `IsFileInList` at slot 0 and the
  `Release` that frees it at slot 1 on Linux (filesystem_stdio's `CFileSystemReloadFileList`,
  vtable `0x98054`, two entries), so `sdk::FileList` fits both.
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
(`IMaterialSystem`'s own slots) are the full reload the
client falls back to when more than 4096 files changed.

There is no engine command that reloads one texture; `mat_reloadtextures` reloads all of them.
`ReloadFilesInList` is the only per-file path found.

### A texture's handles (#519)

The crash: with a modpack mounted, the map loaded again (so the wall's material and texture came
from the modpack at the load), then the modpack's texture repainted. The live reload ran, and the
next draw died on the main thread in `shaderapivk+0x199c3`, reading address 0. Two dumps from the
#503 run (Windows, 2026-12-02) and one hidden run of `tests/game/modpacks.ps1 -Watch` on `main`'s
code (the step below) all died the same way, within a second of the repaint.

**The faulting code** (`shaderapivk.dll`, `90dfb4c5…`, image base `0x10000000`, read with REA; the
dumps' module has the same timestamp, `0x6a4466fc`). `0x10019880` sets one sampler's texture:
`this` is the shader API, the arguments the sampler, the state flags and a `Texture_t*` (`esi`). Its
`+8` byte is the texture's number of copies: with 1 the D3D texture is `+0xc` itself, else `+0xc` is
an array indexed by the byte at `+9`. The fault is `mov eax, [edx + ecx*4]` at `0x100199c3` with
`edx = [esi + 0xc] = 0` and `ecx = 0`: a `Texture_t` with no copies and no array, which is what a
deleted texture's entry looks like. The stack, read from the dumps (a plain minidump reader; the
texture itself isn't in their memory), goes from `stdshader_dx9.dll` into the shader API's command
buffer executor `0x100151e0`, then through its command 2 (a subroutine call into another command
buffer, `vtable + 0xc0`) and its command 10 (`vtable + 0x1e8`, a sampler and a texture handle taken
from the buffer, return address `0x10015547`) to `0x10019880`. In the Alien Swarm SDK's public
`commandbuffer.h`, commands 2 and 10 are `CBCMD_JSR` and `CBCMD_BIND_SHADERAPI_TEXTURE_HANDLE`: the
shader bound a texture handle it had written into a command buffer earlier.

**Where the old handle lives.** The SDK's stock shaders build a material's "semi-static" command
buffer once and keep it in the material's context data (`CBasePerMaterialContextData`, public
`IShader.h`), with every texture's shader API handle written in. They build it again only when the
context's `m_bMaterialVarsChanged` (`+8`) is set. `materialsystem.dll`'s shader system sets it in
its draw (`0x1003b4d4`: `cmp [ctx + 4], edx; je; mov byte [ctx + 8], 1; mov [ctx + 4], edx`) when the
change number the material passes differs from the one the context saw. `CMaterial`'s draw (slot 70,
`0x10003ea0`) passes `[this + 0x78]` (xored with a number made from config values in
`BeginFrame`, `0x1000e8c0`).

**When a texture's handles change.** `ReloadFilesInList` downloads a listed texture again through
`CTexture` slot 13 (`0x1002f910`) and slot 32 (`0x10033d40`), which loads it in `0x10033010`. That
reads the file's header and compares the texture's size, depth, mip count, frame count and flags
before and after. When any differs, or the texture has no shader API textures yet (bit `0x2` of
`+0x18` clear), it releases them (slot 57, `0x10030e70`: the shader API's `DeleteTexture` for each
handle) and creates new ones (slot 56, `0x10030cf0`: `CreateTextures` into the same array at `+0x40`),
with new handles. Otherwise it writes the new bits into the handles it has (`0x100300a0`). The
material system then tells no material: `ReloadFilesInList` reloads only the materials whose own
files are listed (slots 96 and 97), and `ReloadTextures` (slot 79, `0x1000d920`: texture manager
slots 11 and 12) doesn't either. So every material that doesn't reload but uses the texture keeps the
deleted handle in its command buffer, and its next draw binds it.

Why the handles were made again here, though the repainted 4x4 texture keeps its size and format,
wasn't observed: none of these runs read the texture's fields. Inferred: the map load left the
texture without its shader API textures, or with other values in the compared fields, so the reload
took the release and create path. A modpack can also change a texture's size, which takes that path
anyway.

**What the client does.** After `ReloadFilesInList` reloaded any texture, and after the full reload's
`ReloadTextures`, it marks every material changed. Then each material's shaders build their command
buffers again at its next draw, with the handles as they are now. This happens in the same
single-threaded frame, before anything draws (`AssetMounts::reload_files`, `reload_all`):

- `VMaterialSystem080` slots 84 `FirstMaterial` (`0x10010fd0`: the dictionary at `this + 0x1d0`),
  85 `NextMaterial` (`0x10010fe0`), 86 `InvalidMaterial` (`0x1000f020`, `0xffff`) and 87
  `GetMaterial` (`0x10018100`: the dictionary entry's material at `+8`): the walk
  `ReloadFilesInList` itself does, in the public `IMaterialSystem`'s order.
- `IMaterialInternal` slot 87 `ReportVarChanged` (`CMaterial` vtable `0x10099c6c`, RTTI
  `.?AVCMaterial@@`: `0x10005520`, `inc dword [ecx + 0x78]; ret 4`; it doesn't read the var). Slot
  88 (`0x10005530`) returns the same field (`GetChangeID`). `CMaterialSubRect` (vtable `0x1009a36c`)
  forwards its slot 87 to its inner material's slot 87. Slots 96 and 97 are
  `DecideShouldReloadFromWhitelist` and `ReloadFromWhitelistIfMarked`, the public
  `imaterialinternal.h`'s last slots but one, which ties the numbering down.

One call per material, once per change; nothing per frame. The materials draw a little slower once
while their buffers are built again.

- **Declared in:** `src/source_sdk/materialsystem/material_system.h` (`IMaterialSystem`, `IMaterial`).
- **Used by:** `src/engine/assets/asset_mounts.cpp` (`AssetMounts::mark_materials`, `ReloadGate`).
- **Signature (Windows):** n/a, the interface slots above. Neither class has a virtual destructor before
  them, so GCC numbers them the same.
- **Signature (Linux):** the same five slots (#527), read in `materialsystem.so` (`b3926e46…`)
  with IDA 9 (headless):
  - `CMaterialSystem`'s primary vtable (typeinfo name `15CMaterialSystem`, offset to top 0, slot 0
    at `0x119808`) is the interface: its slot 131 is `0x473e0`, `ReloadFilesInList`, as #414
    found. Slot 84 `FirstMaterial` (`0x4e1c0`) walks the dictionary from its head index at
    `this + 0x1dc`; 85 `NextMaterial` (`0x4e8f0`) adds `0x1cc` to `this` and jumps into the
    dictionary's next-index helper; 86 `InvalidMaterial` (`0x4d030`) is `mov eax, 0xffffffff;
    ret`, which the walk's 16-bit handles read as `0xffff`; 87 `GetMaterial` (`0x4d040`) reads
    the entry's material at `+8` of the 16-byte entry in the array at `this + 0x1d0`.
  - `CMaterial`'s vtable (`9CMaterial`, slot 0 at `0x116e84`): slot 87 (`0x3b620`) is
    `mov eax, [esp+4]; add dword [eax+0x6c], 1; ret`, the change counter (at `+0x6c` here,
    `+0x78` on Windows), and slot 88 (`0x3b630`) returns it. `CMaterialSubRect`'s (`0x11720c`)
    slots 87 and 88 (`0x41440`, `0x41460`) forward to its inner material's (`[this+4]`, `jmp
    [edx+0x15c]` and `+0x160`). `ReloadFilesInList` calls a material's slots 96 and 97 (`call
    [..+0x180]` at `0x47434`, `+0x184` at `0x47480`), and `CMaterialSubRect` forwards those too
    (`0x413cd`, `0x413ed`): IMaterial has no virtual destructor, so GCC numbers them as MSVC does.
- **How found:** the faulting instruction and the dumps' stack (above); `CTexture`'s vtable
  (`0x1009f45c`, from the texture manager's walk in the note above) slots 13, 32, 56 and 57;
  `ReloadTextures`' body; the material dictionary's walk in `ReloadFilesInList`, matched to the
  `IMaterialSystem` slots that use the same two walk functions; the field `+0x78` from
  `CMaterial`'s draw to the shader system's compare.
- **Evidence:** the faulting function `ev_1ea0958f9d27` (containing procedure),
  `ev_bc2549563ece` (pseudocode), `ev_875ecac45b8c` (assembly); the command buffer executor
  `ev_5f42002252ee`. In `materialsystem.dll`: `ReloadFilesInList` and the texture walk
  `ev_9bc4ca318fb7`, `CTexture` vtable bytes `ev_cc70440a5bfe`, slot 13 `ev_25ae4c0849f5`, slot 32
  `ev_7bdbbb90c9fe` and `ev_399c70b8b0f3`, the load and its compare `ev_b78dbae05d8e`, create and
  release `ev_8a94351551fa`, the header read `ev_72bdf9cb644f`, `ReloadTextures`' texture manager
  slots `ev_170bd4e90a51`, `CMaterial` slot 96's xref (the vtable) `ev_5ada8e8c4207`, the change
  number's other user `ev_f52b443f5b2f` and `BeginFrame` `ev_5419d0bdf25b`. The slots 84 to 87, the
  materials' slots 87 and 88, `CMaterial`'s draw and the shader system's draw were read with a
  plain disassembler over the same copy. REA's open file was checked on every result (another agent
  shares the server).
- **Confidence:** observed (the fault, the stale handle's command, the release and create path,
  the slots, the change compare); inferred (why this texture's handles were made again).
- **Status:** verified in game on Windows and Linux (#527), see [Checked in game](#checked-in-game).

## Live, at the next load, or not at all

| Content | Live | How |
|---|---|---|
| Materials (`.vmt`) and textures (`.vtf`) | yes | `ReloadFilesInList`, above: only the changed ones, then every material marked changed after a texture ([A texture's handles](#a-textures-handles-519)) |
| Models (`.mdl`, `.vvd`, `.vtx`, `.ani`) | yes | the engine's reload of every loaded model, [Models](#models-415) |
| Collision (`.phy`) | with the models | a model's collision file: it changes as the level loads again, as models do. it isn't an allowed texture, so Run mode leaves out a modpack that holds one unless it is approved; [Collision in Run mode](#allowed-textures-in-run-mode-1338) |
| Sounds (`.wav`, `.mp3`) | the first play only | a sound the game hasn't played yet reads the winner's file when it first plays; one it has played keeps its header and data until a restart, [Sounds](#sounds-416). A change that takes out a VPK a sound may stream from waits until no map is loaded |

So materials, textures (#230) and models (#415) reload live; sounds (#416) are mounted live
within the rule of what may come out of a loaded map, and a changed sound reaches the game the
first time it plays. A modpack's loose model files (`.mdl`, `.vvd`, `.vtx`
of any LOD or renderer, `.ani` under `models/`) are packed into the VPK the client
builds for it, with its materials; anything else under `models/` isn't. Its loose sounds
(`.wav`, `.mp3` under `sound/`) go into a second VPK of their own, which may stream and so
follows the rule of a modpack's own VPK; keeping them apart lets an edited texture reload in a
running map without taking a sound's VPK out. Any other loose file is counted on the Modpacks
page as "not loaded".

## Models (#415)

Can a model reload in a running map? Yes, through the engine's own reload of every loaded
studio model, the one `r_flushlod` ("Flush and reload LODs.") runs and the LOD settings' change
callback runs (`0x100ef1e0`, which calls it after `UpdateStudioRenderConfig` when the value
changed). There is no reload of one model: the engine flushes them all and reads every loaded one
again, so the client runs it once per change that touched a model's file, and only then.

### `r_flushlod`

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
- **Used by:** `src/engine/assets/model_reload.cpp` (`ModelReload`, owned by `AssetMounts`):
  `AssetMounts::reload_models` after `settle( )` and the mount change, in the same frame
  (`Modpacks::apply`).
- **Signature (Windows):** n/a, a console command by name. `ModelReload::install` finds it with
  `ICvar::FindCommandBase` and takes its callback only when the command's callback flags have neither
  the `CCommand` bit (`0x02`) nor the callback interface bit (`0x04`), as the argument-less
  constructor `0x102781a0` leaves them (`and byte [esi+0x20], 0xf9`), and the callback is in
  executable memory. It calls it directly, so the reload runs in the frame the mounts changed,
  not at the next command buffer run.
- **Signature (Linux):** the same (#414). `engine.so`
  registers it at `0x260178` with the callback `0x4a7130`, flags 0 and no completion, through
  the constructor `0x5b54a0`. That constructor stores the callback at `+0x18` and clears bits
  `0x02` and `0x04` of the flag byte at `+0x20`, the argument-less form `ModelReload::install`
  accepts. The callback runs the model loader's slot 19 (`+76`) with 1 unless the text-mode byte
  is set, as on Windows.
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
  with other bones or sequences than the one it replaces reads past the new arrays, which
  crashed the game (#606). So a model change in a loaded map applies only as the level shuts
  down, when no entity draws any more, and the level loads again with the new models:
  [Models change as the level shuts down](#models-change-as-the-level-shuts-down-606).
- **Ragdolls and physics.** Collision is never flushed by the reload (flag `0x4` is left out),
  so a modpack's `.phy` applies only when the level loads again, with its model; Run mode leaves
  such a pack out unless it is approved, as any that holds more than allowed textures ([Collision in Run mode](#allowed-textures-in-run-mode-1338)).
  A ragdoll's bone mapping comes from the model it was made from, the same skeleton rule.
- **The model cache's asynchronous loads.** The model cache reads parts of a model when it needs
  them (`mod_load_mesh_async`, `mod_load_anims_async`, `mod_load_vcollide_async`; animation
  blocks by offset into the `.ani` file, "MDLCache: Begin load Anim Block %s (block %i, bytes
  %d)"). Two consequences:
  - the read queue must be empty when the mounts change: `settle( )` waits for every queued read
    (`IFileSystem::AsyncFinishAll`) after making the material system single-threaded for
    the frame;
  - a model's files must never change under the cache without the reload right after, or it
    pairs an old header with new vertices or animation blocks from the new `.ani`. So the client
    runs the reload in the same call as the mount change, before anything draws, and the reload
    flushes the animation blocks too (`0x8`). Without the reload (an OS where the command isn't
    known), a change that touches a model's file waits until no map is loaded.
- **The built VPK while a map is loaded.** A VPK the client built may now hold models. It can
  still come out while a map runs: the `.mdl`, `.vvd` and `.vtx` are read whole, and the `.ani`
  blocks that are read later come from the new winner after the reload, never from the VPK that
  went. A modpack's own VPK still waits until the map is left (it may hold a streaming sound).
- **Bounds.** The engine's `model_t` keeps the bounds it read at load; the reload doesn't refresh
  them (slot 19 never writes the model). A model that grew may be culled by its old box at the
  edges of the view until the map loads again. Not seen in the in-game check.

## Sounds (#416)

How the engine keeps a sound, from the copy above (REA, Ghidra; addresses at image base
`0x10000000`). Names are inferred from strings, RTTI and the callers named here.

- **The sound table.** Every sound the engine has precached or played is a `CSfxTable` (RTTI
  `.?AVCSfxTable@@`, vtable `0x10348990`) in a `CUtlMap< FileNameHandle_t, CSfxTable* >` at
  `0x104303cc`: nodes at `+4` (16 bytes: left, right, parent, tag, key, value at `+0xc`), the
  root's index at `+0x10`, `0xffff` for none (the public SDK's `utlrbtree.h` layout; the in-order
  walk `0x10015d00` reads exactly these). `S_FindName` (`0x1001a800`) finds or adds a name under
  the fast mutex `0x10459f28`. A `CSfxTable`'s slot 0 (`0x10015040`) writes its name into a
  buffer and returns it; the name may start with the characters that pick how it mixes, which
  the engine skips with `0x10001030` (`* ? ! # @ ( > < ^ ) } $`). Its `CAudioSource*` is at
  `+8`, null until the sound loads.
- **The source.** A `CAudioSourceWave` (`MemWave` for cached, `StreamWave` for streamed; MP3
  alike) holds the header it read: format, sample count, where the data starts. Slot 17 is
  `CacheUnload`: a cached source (`0x1003f210`) gives its handle back to the wave data cache
  (`0x1043185c`, `CAsyncWavDataCache`, slot 10); a streamed one does nothing (`0x1004eae0`,
  `ret`). Slot 0 is the deleting destructor.
- **The data.** A cached source's samples live in the async wave data cache and are read again
  from the file whenever the cache dropped them; a streamed source reads from the open file for
  as long as it plays. `snd_async_flush` ("Flush all unlocked async audio data", callback
  `0x1003cbd0`) only drops that data: the source keeps its old header, so a new file of another
  length would be read with the old offsets.
- **The header cache.** `audiosourcecache` (pointer `0x10431aac` to the object `0x10431ab8`,
  `CAudioSourceCache`, vtable `0x1034ded8`) keeps each file's header in a
  `CUtlCachedFileData< CAudioSourceCachedInfo >` (the master cache at `+0x44`, the map's
  `maps/soundcache` at `+0x48`). Slot 4, `GetInfo( type, stream, sfx )` (`0x10044320`), formats
  `"sound/%s"` and looks it up (`0x10043d30`): the entry's file size is checked against the
  stored one only the first time (a stamp of `-2` means not checked yet), so a file that changes
  after its first use keeps its old header. The game's own cache doesn't even check once
  ([below](#the-cache-the-game-ships-never-looks-at-the-files-1654)). A source asks for it when it is made (type 1 from
  the wave source, `0x1003f6b0`; 2 from the MP3 source, `0x10035e70`). Slot 6,
  `RebuildCacheEntry( type, stream, sfx )` (`0x10044400`), resets that entry's stamp and reads
  the header again (`0x10043df0`, then `CAudioSourceCachedInfo` slot 2 `0x100414c0`, which makes
  a throwaway source of that type to parse the file); `stream` isn't read.
- **What `playflush` does.** "Play a sound, reloading from disk in case of changes"
  (callback `0x1001d160`, per name `0x1001cfe0`): finds the sound and calls only its source's
  `CacheUnload` before playing it. The data comes again from disk, the header stays: not enough
  for a file that changed length.
- **The map load's purge.** `CResourcePreloadSound` (vtable `0x103487ac`) slot 0 (`0x10019d10`)
  calls `0x10017c40` at a map load: for every sound with a source that the new map doesn't
  use (bit `0x20` of the byte at `+0xc`), `CacheUnload`, delete the source, null the pointer;
  the next play makes a new source from the file. It runs with no channel playing and takes no
  lock. Sounds the new map uses keep their source, so "the next map load" isn't a promise the
  engine keeps for a changed sound either.
- **The channels.** `S_StopAllSounds` (`0x10017880`) takes the mixer's `CThreadMutex` at
  `0x10459e18` (tier0's `?Lock@CThreadMutex@@QAEXXZ` and `?Unlock@CThreadMutex@@QAEXXZ`), copies
  the active channel list (count `int` at `0x1044f0b8`, `int16` channel indices at
  `0x1044f0bc`) and stops each channel of the array at `0x1044f818` (`0x14c` bytes each,
  128 of them: it clears `0xa600` bytes), whose `CSfxTable*` is at `+8`.
- **`soundlist`** (callback `0x10019990`) walks the same table and prints each loaded sound's
  sample size and length with its name, `"(%2db) %6i : %s"`: the in-game check reads it.

### Dropping a played sound (#459)

So a sound the engine has played keeps its old version: its `CSfxTable` keeps the source (the
old header), a cached source's data comes back from the file with the old offsets, and the
header cache doesn't check the file's size again. Neither `snd_async_flush` nor `playflush`
changes that, and the map load's purge drops only the sounds the new map doesn't use. Measured
in game: a modpack's beep played at 2205 samples, written over with 8820 and applied in the
menu, still lists at its old length in `soundlist` without the client's drop.

The client does what the purge does, per changed sound (`src/engine/assets/sound_reload.cpp`,
`SoundReload`):
1. it walks the sound table;
2. under the mixer's mutex, it skips any sound an active channel plays, and for each other one
   that has a source it calls the source's `CacheUnload` (slot 17), deletes it (slot 0 with 1)
   and nulls the pointer;
3. it flushes the async wave data cache, as the purge's last step does (below);
4. for each changed sound in the table no channel plays, loaded or not, it calls `audiosourcecache`'s `RebuildCacheEntry` (slot 6, type 1
   for `.wav`, 2 for `.mp3`), so the header is read again from the file the file system finds
   now.

The functions and the globals they name are declared in `src/source_sdk/engine/sound.h`. Everything is
unique in `engine.dll`:

- `S_StopAllSounds`: `55 8B EC 81 EC 8C 02 00 00 B9 ? ? ? ? FF 15 ? ? ? ? 8B`: the mutex at `+0x0a`, the active
  count at `+0x49`, the active list at `+0x64`, the channel array at `+0x92`.
- The purge (`0x10017c40`): `E8 03 24 01 B9 ? ? ? ?`: the sound table at `+0x05`.
- The purge's tail (at `0x10017d6d`, one match):
  `? ? ? ? 8B 01 8B 50 48 6A 01`. It is `mov ecx, [0x1043185c]`,
  the pointer to the `CAsyncWavDataCache` (object `0x104e0198`, constructor `0x1003beb0`), then
  its slot 18 with 1. The pointer's address is at `+0x00`. Slot 18 (`0x1003ca20`) runs, once the
  cache is up (`+0x88`), the same flush of every unlocked entry as `snd_async_flush`'s callback
  (`0x1003cbd0`: `0x1003c790`, then `0x1003b840( 0 )`).
- The sound system's start: `0D ? ? ? ? 8B 15 ? ? ? ? 8B 01 8B 00 83`: the
  `audiosourcecache` pointer at `+0x01`.

**Linux (#471)**, `engine.so` (`3bdd4bf7…`, the copy in the Binaries table). It has no names for
these functions, so each one was found by the same strings as on Windows, with IDA (idalib):

- `S_StopAllSounds` (`0x2d75c0`, the one user of `"Stopping All Sounds...\n"`):
  `55 89 E5 57 56 53 81 EC B8 02` (one match). The operands:
  - the mixer's mutex at `+0x10` (`0x9f0a80`, the `push` before `pthread_mutex_lock`);
  - the active count at `+0x77` (`0x9f0ac0`);
  - the channel array at `+0x129` (`0x9f0be0`, the `push` before its `0xa600`-byte `memset`);
  - the active list at `+0x1c6` (`0x9f0ac4`, the `push` before its `memcpy`).

  All four lie past the signature's bytes in the same function. They are read only after
  the signature matched once, and each global must lie in `engine.so`. A channel is `0x14c`
  bytes (`83` dwords), 128 of them, its `CSfxTable*` at `+8`, as on Windows.
- **The mutex.** `libtier0.so` (`071273d8…`) exports no `CThreadMutex::Lock` or `Unlock`. The
  engine locks the mixer's `CThreadMutex` inline, `pthread_mutex_lock( &mutex )` on the
  `pthread_mutex_t` at its start. So on Linux the client calls `libc.so.6`'s
  `pthread_mutex_lock` and `pthread_mutex_unlock` (`CThreadMutex` in
  `src/source_sdk/tier0/threads.h`), which take that same pointer.
- The purge (`0x2de790`, the user of `"CResourcePreloadSound: Purging: %s\n"`):
  `FF 52 50 C7 04 24 ? ? ? ? 83`
  (one match): the sound table at `+0x06` (`0x9fbde0`; its nodes pointer `0x9fbde4`, the same
  `CUtlMap` layout). Per sound it calls the source's `+72` (slot 18, `CacheUnload`), then `+4`
  (slot 1, GCC's deleting destructor, with `this` only), and nulls `+8`.
- Its tail: `? ? ? ? 83 EC 08 8B 10 6A 01 50 FF 52 48` (one
  match, `0x2de861`). The pointer to the wave data cache is at `+0x00` (`0x9d13a4`), and the cache's
  slot 18 (`+72`) is called with 1, as on Windows.
- The `audiosourcecache` pointer is the global `0x9d13cc`, holding the static object `0xa67400`.
  Its vtable `0x7436dc` (stored by the static initializer `0x256270`) has `GetInfo` at slot 4
  (`0x342e20`, the `CAudioSourceCache::GetInfo` VProf scope and `"Forced rebuild of bsp cache
  sound '%s'"`) and `RebuildCacheEntry` at slot 6 (`0x342fe0`, the other `"sound/%s"` user), the
  same slots as Windows. It is reached through the sound system's start, which calls the cache's
  `Init( memory >> 2 )`: `C4 0C 6A 00 68 ? ? ? ? 68 ? ? ? ? E8 ? ? ? ? 8B 15 ? ? ? ?`
  (one match, `0x2d7910`; the pattern without its first
  two bytes matches twice, in both branches), the pointer's address at `+0x15`.
- A `CSfxTable`'s name is its slot 0, called by `S_StopAllSounds` with a buffer and 260, as on
  Windows.

**What crashed in #416's attempt, and why the new path is safe.** Hidden runs of
`tests/game/modpacks.ps1` with `cdb` attached before the `disconnect` (Windows, 2026-12-01):

- **#416's code as it was**, the drop run right in `Modpacks::apply`: the game died at the
  `disconnect` in `server.dll`'s level shutdown (`0x1016fad0` → a deleting destructor
  `0x1032e7b0` → `g_pMemAlloc->Free`). The fault was inside tier0's allocator: the heap was
  already corrupt. The only sound call made before it was `RebuildCacheEntry` inside the running
  map, for the beep's entry before it had ever played. `RebuildCacheEntry` (`0x10044400`) works
  on the map's own cache when a map is loaded (`+0x48`), else the master cache (`+0x44`). Its
  lookup (`0x10043770`) adds the entry when it is missing. `0x10043df0` then resets the stamp to
  `-2` and marks the cache dirty (bit `8` of `+0x54`), so the map's cache, torn down at that
  shutdown, had a new entry.
- **The same code with the drop switched off** (a local-only switch): the run passed, and the
  beep kept its old length.
- **The drop only once no map is loaded**, without the wave cache flush: the `disconnect` went
  through and the beep read its new length. The game then died at the next model flush
  (`datacache`, `IMDLCache::Flush( 0x7ffffffb )` → `g_pMemAlloc->Free`), again in the allocator.
  The engine's purge ends with the wave data cache's flush after deleting sources; without it,
  that cache keeps entries of the deleted sources.
- **Both fixes** (this code): the run passed every check, and the game also loaded
  `sp_a1_intro3`, played the beep there and left it again (the cfg's extra step).

So the client:
- never calls the sound system while a map is loaded or loading;
- queues the changed sounds and drops them after `Modpacks::sound_drop_frames` (30) frames in a
  row with no map, never in the frame one was left;
- rebuilds the header of every changed sound in the table but those playing (#1654; before, only
  of those it dropped);
- flushes the wave data cache as the purge does.

- **Evidence:** string searches `ev_81312a826f34`, `ev_c8d7ccc356b7`, `ev_93d53e2721ff`,
  `ev_0cd1e274e0c6`; xrefs `playflush` `ev_7b0a0a4b5199`, `snd_async_flush` `ev_e6f015d8bdfb`,
  purge string `ev_c2a7d0d8219e`, `Stopping` `ev_0430bf6f1f66`, forced rebuild
  `ev_b22888b49c7a`; pseudocode `playflush`'s per-name step `ev_0114ecadd616`, the purge
  `ev_c71b99666276` and its caller `ev_2d4a2c4009c5`, `GetInfo` `ev_dfaacc355ff2`, the cached
  file data lookup `ev_2bfb5e50695`, `soundlist` `ev_b0b19266a2f2`, the cached info's rebuild
  `ev_0dd10d8479ac`. The instructions of `S_StopAllSounds`, `S_FindName`, the source slots and
  `RebuildCacheEntry` were read with a plain disassembler over the same copy. The bundle is
  `research/rea/modpacks-416/sounds-416.evidence.json`.
- **Confidence:** observed (layouts, slots, calls, the old length in game); inferred (the names,
  and that bit `0x20` marks a sound the new map doesn't use).

### The cache the game ships never looks at the files (#1654)

`tests/game/modpacks.ps1` failed at the beep's first play: `Failed to load sound
'p2sr_test\beep.wav'. File is missing from disk/repository.`, for every player since modpacks
exist. The tests passed until #784 because their profile had no `_master.cache`, so the game built
one ("`.cache load failed, forcing rebuild`") that does look at the files. From `engine.dll`
(SHA-256 `a9c3aa41…`, the build of 2026-12-07; REA, Ghidra):

- **The master cache** is loaded from `maps/soundcache/_master.cache` (`0x10044d00`, then
  `0x10044850`) with the version 3 (`+0x44`), the check type 1, the file's size (`+0x50`), and bit
  `1` of the flags at `+0x54` set: never check the files. The folder is the game's highest
  `<game>_dlcN` one, counted up from 1, and the game's own only without any: `portal2_dlc2` in a
  stock install, the profile's own folder in a test. The save writes to the same path.
- **The entries** are a `CUtlMap` by file name handle at `+0x4` (nodes of `0x18` bytes): the size of
  the file the header is from, the file's size now (`-2`: not compared yet) and the header's index.
  The load (`0x10043bd0`) sets every listed entry's second size to the first with that bit, so they
  all count as compared. No entry is ever taken out.
- **The lookup** (`0x10043960`): with that bit, an entry not compared yet takes its stored size for
  the file's too, so nothing is rebuilt. A file the cache doesn't list gets an empty entry: its source
  can't be made (`0x10040ee0`) and `S_LoadSound` (`0x10017ce0`) calls it missing. A listed one
  keeps the listed header, whatever the modpack's file holds: `button_synth_positive_01.wav`,
  replaced by a beep of 8820 bytes, still played as 259620 bytes in 4-bit samples. Without the
  bit it asks the file system for the size and reads the header again when it differs.
- **The write.** A rebuild sets bit `8` (changed), and the sound system's shutdown (`0x10043920`,
  `0x10043360`) then saves the cache (`0x10042ca0`). So after `RebuildCacheEntry` the game wrote
  that `_master.cache` at quit. Seen in a test profile: with the modpack on at quit the
  file changed, and the next start without any modpack played the stock sound with the modpack's
  length.

So the client (`SoundReload::read_files`, after every change of the mounts) clears the never-check
bit while a VPK that may hold sounds is mounted and sets it again after. The entries of the files
that changed get the sizes `0` and `-2`, so the engine's next lookup reads the header from the file,
in a running map too. A source copies its header when it is made (`0x1003f4e0`), so a loaded sound
keeps its own. `SoundReload::remove`, in the game's `ClientShutdown`, clears the changed bit, so the
engine has nothing to save. The file name handles come from the file system's
`FindOrAddFileName` (slot 39, `0x100433a0` calls it for the entries' own keys).

The master cache's offset in `audiosourcecache` is read from `GetInfo` (`0x10043f50`), which picks
the map's cache or the master one: `F0 EB 03 8B 76 44` (one match,
`0x10043fab`), the offset's byte at `+0x05`. The version and the check type have to be what is said
above, else the sound reload does nothing.

**Linux** (`engine.so` of 2026-12-07, SHA-256 `1825b391…`; IDA, as REA's Windows build doesn't
decompile ELF files) keeps the same cache in the same way:

- `GetInfo` (`0x342d50`, slot 4 of the vtable `0x7436dc`) and `RebuildCacheEntry` (`0x342f10`,
  slot 6) take the map's cache at `+0x48`, else the master one at `+0x44`:
  `73 44 85 F6 75 A4` (one match, `0x342e19`), the offset's
  byte at `+0x01`.
- The cache's constructor (`0x3416d0`, `0x58` bytes) sets the version 3 at `+0x44`, the check type 1
  at `+0x50` and the flags at `+0x54`. The master cache's load (`0x343140`) passes 1 for them: never
  check the files.
- The lookup (`0x348270`), the rebuild (`0x348bc0`) and the entry's search (`0x347c90`) use nodes of
  `0x18` bytes from `+0x8`, with the sizes at `+0xc` and `+0x10` and the header's index at `+0x14`,
  the never-check bit `1` and the changed bit `8`. The key is the handle of `FindOrAddFileName`,
  slot 39 (`+0x9c`) as on Windows.
- **In game** (WSL, 2026-12-23, sound on with SDL's dummy driver, as the Linux test launch is
  `-nosound`): `modpacks.ps1 -SoundFiles` found all three sounds at the modpack's lengths. In the
  main case's sound steps, run without the rest of it, the beep was 4410 bytes, then 17640 once the
  map was left. The game's 117 sound cache files stayed as they were.

- **Evidence:** the master cache's load `ev_d1eb45f28ac3`, `ev_4bd6c7967d19` and constructor
  `ev_f8cab4f4d574`, its folder `ev_c8da8c14c8f7`, `ev_0205929205e4` and the save `ev_08ab0d5c3a0b`,
  the entries at the load `ev_2eee1a757727`, adding one `ev_bb1dcbbe97bf` and
  `ev_a281a7d11126`, the lookup `ev_9809360b7a85`, `GetInfo` `ev_96ee25e372a8`, the source
  `ev_87a3d222745d` and its copy of the header `ev_cb3a88fa16de`, `S_LoadSound` `ev_5859bd0ed3af`, the rebuild `ev_d96127ab8031`, the shutdown
  `ev_6d08e723c16b`, `ev_faeea934e238` and the save's callers `ev_a7235d709726`. The bundle is
  `research/rea/modpacks-1654/sounds-1654.evidence.json`, for the folder and the save
  `sounds-1654-folder.evidence.json`.
- **Confidence:** observed (offsets, flags, the write, the lengths in game).

### When a VPK holding sounds can come out

A streamed sound reads from the file it opened for as long as it plays, and a cached one reads
its data again from the file whenever the wave data cache dropped it. So a VPK that may hold a
sound can come out only when no sound of it can play: when no map is loaded. A change that would
take such a VPK out of a loaded map waits ("Applies when you leave the map"); a change that only
adds VPKs at the head applies in the running map. Either way a changed sound reaches the game
the first time it plays. One already played is dropped once no map has been loaded for a moment
(#459, above), and the page and `p2sr_modpacks` say so ("N sound files change the first time the
game plays the sound; one already played reloads once no map is loaded.", then "Reloaded N
played sound files: the next play reads the new one."). Where the sound reload isn't found on a
build, one already played keeps its old version until a restart, and the text says so.

## Crash safety while a map runs

- Mounts change only on the game thread, between frames, never while a load runs
  (`game_state_t::m_loading`), and only after `settle( )`: the material system single-threaded
  for the frame and the read queue empty.
- The VPK the client built of a modpack's materials and models holds materials and textures,
  read whole, and models, which reload in the same frame (see [Models](#models-415)): it comes
  out at any time.
- A modpack's own VPK, and the VPK of its loose sounds, may hold a sound that is streaming
  (`mount_t::m_streams`, the rule is `apply_wait`): when a change would take one out
  while a map is loaded, the whole change waits until no map is loaded and the page says
  "Applies when you leave the map".
- A modpack's own VPKs are mounted from copies in the client's cache (#606), never where they
  are: the engine keeps a mounted VPK's files open and reads its files by the tree it read at
  the mount, so a modpack author who rewrote or deleted the original would have the engine read
  the wrong bytes. A changed VPK is copied again under a new name; the old copy stays mounted
  until the change applies and is deleted by the next scan's clean up.
- A change of a model's files in a loaded map applies as the level shuts down (#606), see
  below.
- At shutdown the engine bridge takes every mounted VPK out in `remove_hooks` (the game's
  `ClientShutdown`, or the client's removal while `client.dll` is loaded), never at process exit
  when the file system module may be gone.
- Every mounted VPK's base path is absolute and ASCII as the file system takes it; the client's
  user data folder with letters outside ASCII is a known limit (the file system's `char*` paths
  are the ANSI code page on Windows).

## Switching a modpack off (#488)

The maintainer's report: turning a loaded modpack off on the Modpacks page crashed the game.
Hidden runs of `tests/game/modpacks.cfg` and of throwaway packs (Windows, 2026-12-02), each
driven by `p2sr_modpacks_enable`, all switched a modpack off without a crash:

- in `sp_a1_intro4` with its material on the walls and its model on a prop in view: the wall
  came back, the prop showed the error model ("Failed to load models/p2sr_test/swap.mdl!"), and
  the map played on (the step is now part of the game test);
- with the player model replaced (`player/chell/player` by the egg bot's files, 77 bones then
  119, another include model), on and off in `sp_a1_intro4`;
- with the ball bot replaced by a one-bone prop (122 bones, then 1, then 122) in a splitscreen
  coop map (`ss_map mp_coop_doors`).

So neither the mount change nor the model reload is what crashed, as far as these runs reach.
What differs on the page is the thread. A temporary probe that printed thread ids showed the
page's `toggle` running on a thread other than the game thread (game `15132`, the clicks
`2392` and `34704`): RmlUi runs a screen's bound events where it processes input, in the frame
drawn from the Present hook, and with `mat_queue_mode 2` that is the material system's render
thread ([renderer.md](renderer.md): "Present likely runs on the material system's render
thread"). Everything a switch did from there was game thread work: it saved the order through
the config and its listeners, started the scan worker and wrote the scan's state, added the
frame listener (`Events` tables, which take no lock), stopped or restarted the folder watch
(#417) while the game thread's frame read its count, and refreshed the page and the run badge.
Any of those can race the game thread's frame, which runs `Modpacks::on_frame` and applies the
change; how it ends depends on timing, which fits a crash the scripted runs (which switch from
the console, on the game thread) never hit.

#488 first queued the page's clicks in a hand-off of its own, run by a frame listener of the
page. [#504](https://github.com/aIIison/client/issues/504) replaced it for every screen: the UI
backend queues each bound event where RmlUi raises it (`UiBackend::raise_event`, a fixed
lock-free ring) and the client runs the queue first thing in every frame, on the game thread
(`UiBackend::run_events`), so the page's clicks call `toggle`, `move` and the rest directly
again, one frame after the click. Every other step of a switch already ran on the game thread,
between frames, after `settle( )`, and never while a load runs (`apply_wait` returns
`wait_t::loading`; the change stays queued and applies after the load, with nothing said
meanwhile).

Not checked in game: the crash itself was not reproduced (the maintainer's own modpack was not
used), so that the thread is what crashed is inferred, not observed. The same pack crashed
again after #504; that crash's dump showed another cause, below.

## Models change as the level shuts down (#606)

The maintainer's report: unloading a modpack that replaces the player models (Chell, both bots
and `models/player/male_anims.mdl`, with their materials) still crashed the game after
#488/#504.

**The dump.** The crash's minidump (Steam's `dumps/` folder, read with a plain minidump reader;
not committed) is an access violation reading `0x8e0a9000` at `client.dll+0x4ee654`. The
module's time stamp (`0x6aa07473`) is the game's own `portal2/bin/client.dll`
(SHA-256 `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d`), image base
`0x10000000`. The stack still holds the string `models/players/keel`, a model path of the
maintainer's pack.

**The function.** `0x104ee654` is in `0x104ee4f0` (REA, Ghidra: containing procedure
`ev_86c8d094321b`, pseudocode `ev_a77119fc7261`): a bone blend of two poses over a model's
bones, the shape of the SDK's `SlerpBones` (`bone_setup.cpp`, Source SDK 2013). It takes the
sequence's description, then `virtualModel->m_seq[ sequence ].group`, multiplies it by
`0x90` (the size of a `virtualgroup_t`) and adds `m_group.Base( )`, then reads that group's
`masterBone[ i ]` for every bone. The fault is that last read: the group pointer came from an
index that isn't one of the virtual model's groups (`edx` was the garbage `0x8e0a9000`).

**The cause (inferred).** The modpack's change applied in the frame event, at
`FrameStageNotify( FRAME_START )`, with the engine's model reload right after the mount change
([Models](#models-415)). The reload drops every entity's `CStudioHdr` and reads the models again,
but an entity keeps its sequence number, its pose and its blend state, which index the old
model's sequences and bones. In the same frame the entities set up their bones for drawing:
with the stock player model replacing the pack's (another skeleton, other sequences, another
include model), the sequence index and the bones it blends point past the new model's virtual
model. Nothing reads the old model's numbers once its entities are gone, so the fix is to
change the models only then.

**The fix.** `apply_wait` returns `wait_t::level_end` for a change of a model's files while a
map is loaded (with the engine's model reload found; without it the change waits for the menu as
before). `Modpacks` then asks for the level to load again, once (#503: the chamber's restart, or
the level's console line), and listens to the `level_end` event. The engine bridge dispatches it
from the client's `LevelShutdown` hook before the original runs ([engine_events.md](engine_events.md)),
after the last frame of the level: no entity draws or thinks again. There the change applies as
it would in the menu (settle, mounts, material reload, model reload), and the next load builds
every entity from the new models. A change that leaves the map (the player loads another map,
or disconnects) applies at the same point. A coop guest can't restart the host's level: the
change waits for the host's restart or for leaving the map, and the page says so.

No new signature: the `level_end` event, the restart and the reload exist already.

**Checked in game** (Windows, `tests/game/modpacks.ps1 -Players`, one hidden run): a pack built
in the run's own data folder from the game's `pak01` (read only), with Chell replaced by the ball
bot's files and the two bots by each other's (other bones, sequences and animations), and the
ball bot's shell material. On in `sp_a1_intro4`, off through the Modpacks page's toggle, then on
and off in the coop hub (`mp_coop_lobby_3`, splitscreen): each step applied after the
`level_end` event, with exactly one level load between its markers, said "Reloaded every loaded
model: 12 model files changed. Restarted the level so every change shows.", and the run played
on to its end. A ball bot prop in view showed the egg bot with the pack (colour difference 31.9
against the stock frame) and the stock ball bot after it went off (10.2). The engine printed
`Error Vertex File for 'player/ballbot/ballbot.mdl' checksum ... should be ...` while models
reloaded in single player: the engine refusing a header and vertex file that don't match, which
it then draws without; it went away once the pack was off.

Not reproduced: the original crash. The crossed stock models above, Chell as the ball bot alone,
a patched `male_anims.mdl` and third person view didn't crash on the old code either, in hidden
runs before the fix; the maintainer's pack wasn't used. That this is the crash's cause rests on
the dump, not on a reproduction.

## Run mode

Modpacks change what the game shows, which can change what a runner sees (a see-through wall
texture). #230 kept them to Practice mode; on 2026-12-01 the maintainer allowed them in runs; on
2026-12-11 the speedrun moderators asked for only the ones they approved in Run mode (#1013); on
2026-12-12 the maintainer made the rest *pending approval* instead (#1110); on 2026-12-18 the
moderators' follow-up (#1338) replaced that: any modpack loads in Practice, and Run mode loads a
modpack only when it is approved or every file it supplies is a texture on the rules' allowed
list ([Allowed textures in Run mode](#allowed-textures-in-run-mode-1338)). One still mounted in
Run mode makes the run unverified; it finishes and submits (#1455).

- **Approved by content.** A modpack's manifest is every file in its folder that the client can
  list (or the VPK that is the modpack, with its archives), each file's path as `normalize_path` spells it and its
  BLAKE3 hash (`modpack_approval.h`, #1454). It is approved only when that manifest is exactly an entry of
  the list compiled into the client (`approved_modpacks.cpp`, covered by the demos' checksum of
  the client's binaries, like #979's first-party mods), whatever the folder is called. A file
  changed, added or removed is no longer approved; the reason names the first file that differs
  from an approved modpack of the same name. `scan` hashes the files of every modpack it mounts
  and keeps the hashes by size and write time, so a Reload hashes only what changed. Every mount
  carries whether Run mode allows its modpack by that scan (`mount_t::m_run_allowed`: approved,
  or allowed textures only).
  `p2sr_modpacks` prints each mounted pack's manifest hash, and `p2sr_modpacks_manifest <name>`
  prints the entry to paste into the list once the moderators approved it. None is yet.
- **The community's verified modpacks** (#2404) are a second list in `approved_modpacks.cpp`, by checksum: the
  moderators name each pack by the CRC-32 of its whole VPK, as SAR writes it into demos and the client's `0x0C`
  does. Two packs of the list, in a player's `portal2_dlc3`, have exactly those sums. A modpack is approved when
  every VPK in it is on that list and any loose file beside them is an allowed texture (`verified_pack`). A VPK with
  numbered archives isn't: the sum covers its directory file only, not the archives. A CRC-32 can be forged; the
  demo's manifest hash can't, so a verifier who doubts a pack compares that.
- **Switching to Run mode** (`Modpacks::set_approved_only`) plans the mounts `run_mounts`
  keeps: those of the modpacks Run mode allows (`mount_t::m_run_allowed`). A change that only
  takes mounts out takes just those out (`removal_only`, `leaving`), so in a loaded map what
  doesn't stream comes out at once (`removal_now`) and the level loads again (#503); what may
  stream a sound (a modpack's own VPK, its sounds' VPK) comes out once no map is loaded, as any
  such change does.
- **In Run mode** (#1455) a modpack with a collision file (`pack_info_t::m_physics_file`, the
  scan's first `.phy`, `physics_file`) is never mounted (`run_mounts`, `mount_t::m_run_refused`),
  approved or not; its row says "Not loaded in Run mode: changes physics (<file>). It loads in
  Practice mode." Every other modpack stays mounted. A switched-on pack Run mode doesn't
  allow (`run_warned`) gets the warning "Not approved for runs. Runs using this pack may be
  banned." under its row on the Modpacks page and in `p2sr_modpacks`, in every mode.
- **The badge checks what is mounted** (`Modpacks::unapproved_mounted`, the first mount Run mode
  doesn't allow), every time the mounts change: such a modpack mounted in Run mode makes the
  run unverified (#1455, replacing #1338's not legal). The badge reads "Run · unverified
  modpack", `p2sr_status` names it with the reason "Unverified modpack loaded: ...", and the
  pre-run check's line "Unverified modpack loaded" says the times still count (it offers "Turn it
  off", which switches off every switched-on pack Run mode doesn't allow).
  `run_mode::counting_reasons` leaves the reason out, so the attempt counts and the challenge
  mode finish submits it; the demo's badge record (`0x25`) carries the reason. Allowed modpacks leave the badge alone. `Client::run_status( )`
  follows the feature rows only. The moderators approved the loader as implemented (#1455), so
  the `modpacks` row is `allowed` in the table and active in both modes; the badge reads what is
  mounted, never the row (#464). No pack is approved by that: each pack is still checked as above.
- **Demos record what is mounted.** Every demo file lists each mounted modpack, first wins, with
  its manifest hash (`mount_t::m_manifest_hash`, from the scan that mounted it) in the client's
  signed demo data: the list at the file's start and again whenever it changes
  (`Modpacks::visit_mounted`, written by `DemoStamps::modpacks_changed` from the same change
  callback the badge follows). Message `0x29` in `docs/verification.md`.

### Allowed textures in Run mode (#1338)

The rules list the textures a runner may change without a verified modpack
(<https://rules.portal2.sr/textures/>): `.vtf` files at exact paths, such as the portal gun's,
the cubes', the buttons' and the loading screens'. The list is compiled into the client
(`allowed_textures.cpp`, from that page at rules commit `3cb88169`, 73 paths, lowercase and
sorted; `allowed_texture` looks a path up). A modpack loads in Run mode without approval only
while every file it supplies is one of them: `scan` reads its loose files in the game's layout
(any folder, any case, mounted or not) and every file in its own VPKs together (a VPK's
directory is read for a pack that is off too, so the page knows before the pack is switched on).
A VPK that can't be read can't be vouched for and counts as another file; files at the pack's
top other than its VPKs (a readme) aren't game content and don't count. `pack_info_t::m_unlisted`
is the first other file in path order, empty when there is none (`run_allowed`). A `.phy`
(collision, #517, #1110) is one such file, so a pack that changes collision still needs
approval. In Run mode such a pack still mounts, and its row on the page and `p2sr_modpacks` say why
(the warning above; `p2sr_modpacks` also names the first file and why it isn't approved). A mounted pack that gains another file (the folder
watch, or Reload) is marked at the next scan. The rules' 50 MB cap on custom content isn't checked.
Nothing of this needs the game: it is unit tested.

## The VPK format

The game's VPKs (`portal2/pak01_dir.vpk` and both DLC folders) are version 1: signature
`0x55aa1234`, version 1, tree size, then the tree (extension, folder, name, each level ending
with an empty string; a space for an empty part), each entry with CRC-32, preload byte count,
archive index, offset, length and the `0xffff` terminator. Read from the files' headers with a
plain reader. The client writes the same version (`src/features/modpacks/vpk.cpp`): one
`<base>_dir.vpk` with no preload data and one archive `<base>_000.vpk`, the layout of the
game's own. It reads version 1 and 2 directories of a modpack's own VPKs to know which files
they hold.

What the game opens (#606; `filesystem_stdio.dll`, REA, Ghidra):

- **`CPackedStore`'s constructor** (`0x1002e0b0`, pseudocode `ev_766584b6a583`) opens
  `"%s_dir.vpk"` of the name it was given; when that fails it opens the name itself. It reads the
  12-byte header; a version above 1 calls the engine's `Error( "Unknown version %d for vpk %s" )`,
  which ends the game. So the game mounts version 1 only: the client never mounts a modpack's
  VPK of another version, and the page names it ("<file> is a version 2 VPK: the game reads
  version 1 only"); its directory is still read, so what it holds still counts for Run mode.
- **The archive names** (`0x1002bc00`, pseudocode `ev_f685930a2142`, found from its caller at
  `0x1002bc54`, `ev_19489c22f06c`, and the `".vpk"` strings, `ev_20598c964c0e`): for the
  archive index `0x7fff` (the data after the tree, in the directory file itself) it formats
  `"%s"` when the store's name holds `".vpk"`, else `"%s_dir.vpk"`; any other index
  `"%s_%03d.vpk"`.
- So a **single file VPK** (everything after its tree, archive `0x7fff`) mounts by its whole
  path, `.vpk` included, and a **set** by its name without `_dir.vpk`, with its archives next
  to it.

A modpack's VPKs are the `.vpk` files at the top of its folder (`list_pack`): a
`<name>_dir.vpk` with its `<name>_NNN.vpk` archives is one set, any other `.vpk` (an archive
whose directory file is missing included) a single file. The client copies each into its cache
(`cache/modpacks/<pack>_<n>.vpk`, or `<pack>_<n>_dir.vpk` and `_NNN.vpk`; see
[Crash safety while a map runs](#crash-safety-while-a-map-runs)) and mounts the copy.

**Checked in game** (Windows, `tests/game/modpacks.ps1 -Vpk`, one hidden run): VPKs the
wrapper wrote (version 1, an UnlitGeneric of one colour over the material under the crosshair,
`metal/black_wall_metal_005b`, on `sp_a1_intro3`'s end node looking down) in modpacks of their own.
`b_single`, one `Single.vpk`, went on in the running map: that surface red. `a_set`, a
`pak01_dir.vpk` with `pak01_000.vpk`, first in the order, went on: green. Its archive and
directory rewritten blue, Reload said "Applies when you leave the map" and applied after
`disconnect`; the map loaded again blue. Both off in the map waited the same way and, after
leaving it, the map showed its own surface. `c_phy`, a VPK holding a `.phy`, was refused with
its file named, and the run played on to its end.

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
- A texture edited in a map loaded with the modpack (#519): the modpack switched on, then
  `map sp_a1_intro4` again, so the map's materials were built with the modpack's texture. On
  `main` the first repaint (blue) crashed the next draw in `shaderapivk` (`0x100199c3`, the
  sampler bind on a deleted texture). With every material marked after the reload, the VTF
  repainted blue then green, each Reload said "Reloaded 1 material and texture file.", the
  walls showed blue, then green, and the map played on through the rest of the run.
- Models (#415): the modpack also held `models/p2sr_test/swap.*` (`.mdl`, `.vvd`, `.dx90.vtx`,
  `.vtx`; a `.phy` was part of this run before #517 refused them), the game's `props/lab_desk01`
  copied out of its own `pak01` (read only). Switching the modpack on reported 4 model files
  (and a collision file, then) along with the materials.
  `prop_dynamic_create p2sr_test/swap` put the desk in view (a model with `prop_data`, such as
  the cube, is refused by `prop_dynamic`). The wrapper then wrote `props/testchambersign`'s files
  over it, and Reload ran `r_flushlod`'s callback in the running map: "Reloaded every loaded
  model: 4 model files changed", the desk gone from the frame and the sign in its place (the
  test checks the patch of the frame where the prop spawns: of the pixels the prop covers
  against the scene without it, over half differ between the desk and the sign), no
  crash and nothing new in the console. Switching the modpack off reloaded the models again;
  the engine then prints `Failed to load models/p2sr_test/swap.mdl!` once, since the prop's
  model exists nowhere any more, and the game runs on.
- Sounds (#416): at "[modpacks] sound" the wrapper wrote a 2205-sample 16-bit beep into the
  modpack's `sound/p2sr_test/`. Reload built the sounds' VPK and mounted it in the running map
  (only the materials' VPK came out and went back in); `play p2sr_test/beep.wav` then
  `soundlist` listed it at 4410 bytes, the modpack's file. The wrapper wrote an 8820-sample beep
  over it; Reload said "Applies when you leave the map: a modpack's own VPK or its sounds can't
  come out while a map is loaded."; after `disconnect` the change applied in the menu and the
  next play's `soundlist` still listed 4410: the played sound kept its old version, as the page
  says. The modpack then went off in the menu with both material files reloaded.
- Nothing was written into the game folder but the game's own `steam_appid.txt` (see the
  decisions log, 2026-11-28).

Linux (#527), one hidden run under WSL (virtual X display, `-ip 127.0.0.1`, no sound) of
`tests/game/modpacks.cfg`'s steps for #519 with a watcher doing `modpacks.ps1 -Watch`'s writes, in
`sp_a1_intro4`: the modpack's VMT for `metal/black_wall_metal_005a` mounted, the map loaded again
with it, then the VTF repainted blue and green. Each Reload said "Reloaded 1 material and texture
file.", the frame captured after each one showed the walls blue, then green, and the map played on
to `test PASS` with no fault. Switching the modpack off reloaded both files.

A modpack's own VPKs (#606) and a model with other bones and animations than the one it
replaces (#606) were checked in game: see [The VPK format](#the-vpk-format) and [Models change
as the level shuts down](#models-change-as-the-level-shuts-down-606).

Not checked in game: the fallback to a full reload, a model in use by a ragdoll or a physics
object, an `.mp3`, a sound VPK coming out while a sound of it streams in the menu, and the
#606 changes on Linux.

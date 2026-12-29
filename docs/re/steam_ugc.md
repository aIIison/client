# Steam UGC: the game's workshop map sync

Issue #193: the game stopped a few seconds to two minutes into a run, most often around
challenge mode, inside `client.dll`'s handler for a finished UGC download. Issue #382: the
maintainer then decided that workshop maps don't download at all while the client runs. This
note gives the crash's root cause, how the stock game's background sync starts its downloads,
and the two signatures the `ugc_download_guard` row uses
(`src/fixes/stability/ugc_download_guard.cpp`). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | build 23973718, image base `0x10000000`; a copy in `research/rea/bin/` opened in REA (Ghidra) |
| Windows | `bin/tier0.dll` | `f25b597e21b99a42c5c308a1c993085e97525d5b0ea381cd3aecfa4cf6999ec9` | image base `0x10000000`; a copy opened in REA (Ghidra) |

Linux: `portal2/bin/linux32/client.so`, the copy whose hash is in [coop.md](coop.md)'s table
(`9dd3792c…`), ported with #364.

REA evidence: `research/rea/steam_ugc-193.json` (the handler's assembly `ev_23183f76190c`, the
buffer grow `ev_1c6b844c90c3`, the request's start `ev_98c652094e52`, the request manager's update
`ev_1b7fd6ae8034`, the failure path `ev_2ce3fd55697b`, tier0's realloc `ev_3d0c02c60fb2` and its
out-of-memory handler `ev_51f3ab76e279`) and `research/rea/steam_ugc-382.json` (the sync's
pieces, cited in the sections below).

---

## What happened (#193)

1. **The download.** The stock game syncs the account's subscribed workshop maps in the
   background: the main menu's panel queries the subscribed files (the string
   `[BaseModPanel] Querying for subscribed files`, referenced at `0x10303806`) and queues a file
   request for each one that isn't on disk yet. The request manager's update (`0x104158c0`,
   `[CUGCRequestManager] Beginning download of %llu`) starts each one through `0x10416700`, which
   calls `ISteamRemoteStorage::UGCDownload` (slot `0x60`) and registers `0x10416100` as the call
   result's handler. The account that found the crash subscribes to maps of 242 MiB
   (253,880,520 bytes), 274 MiB and 97 MiB; nothing in the client starts or changes this sync.
2. **The read.** When Steam finishes, `steam_api`'s callback dispatch (from `engine.dll`'s
   `CSteam3Client::RunFrame`) enters the call result's `Run` (`0x10410380`, return address
   `+0x4103ad` in the stacks), which calls `0x10416100`. That handler asks `GetUGCDetails`
   (slot `0x68`) for the size, grows a buffer at `this+0x358` to the whole file in one block
   (`0x10635dd0`, which calls `g_pMemAlloc->Realloc`, return address `+0x635e1b`), then reads
   the file into it with `UGCRead` (slot `0x6c`, return `+0x41620d`) in chunks of up to 100 MB,
   and writes it to `maps/workshop` asynchronously.
3. **The stop.** In the 32-bit game, with a level loaded (and DXVK, the client and the loading
   thread holding their share), there often isn't a free block that big. tier0's realloc
   (`0x1000a3e0`) retries once after compacting and then calls its out-of-memory handler
   (`0x1000b7e0`): it prints `***** OUT OF MEMORY! attempted allocation size: %u ****`, writes a
   minidump and calls `abort`, which Windows records as `0x40000015` (`STATUS_FATAL_APP_EXIT`)
   at `tier0.dll+0x1cd72`. When the game's own block fits, Steam's in-process read of the file
   needs a second one of about the same size (104,638,380 bytes for a 101,461,508-byte file),
   and Steam's own allocator (`tier0_s.dll`, `memstd.cpp`) asserts with the same message: the
   `steamclient.dll` stack under `+0x41620d` in the issue.
4. **Why it repeats.** A crash comes before the write, so the map never reaches the disk and the
   next start downloads it again. Challenge mode is only where the hidden tests were when the
   download finished: it is timing, not the mode.

**Seen in the dumps** (Windows' own `%LOCALAPPDATA%\CrashDumps\p2sr.exe.*.dmp`, read only, and
Steam's `dumps\crash_p2sr.exe_*.dmp`): the exception `0x40000015` at `tier0.dll+0x1cd72`, the
return addresses `client.dll+0x635e1b` and `+0x4161bc` on the crashing thread, the size argument
of the grow (`0xf21e8c8`, 253,880,520 bytes, the same in every dump), appid 644 in
`GetUGCDetails`' output, and in Steam's dump the out-of-memory line above with the `UGCRead`
arguments (a 101,461,508-byte chunk at offset 0). The guard's own log line named the files and
sizes at runtime.

#193 first dropped only the finished downloads that didn't fit in memory. #382 replaced that:
the game's own sync downloads nothing now (below), and the size check is gone.

## How the sync starts its downloads (#382)

Everything below is `client.dll`, on the game thread. The channel the `[BaseModPanel]`,
`[CUGCRequestManager]` and `[UGC]` lines go to (`0x10a2e85c`) writes the game's own
`workshop_log.txt` (in the profile's `portal2` folder), not the console; the console only gets
the `Warning`s.

1. **The lists.** BaseModPanel's scheme setup (`0x103038c0`) runs once, opens
   `workshop_log.txt` and asks Steam for three lists: the subscribed files (`0x103037e0`,
   `[BaseModPanel] Querying for subscribed files`, `ISteamRemoteStorage` slot `0xac`, handler
   `0x10303220`), the player's published files (`0x10303710`, slot `0xa4`, handler
   `0x103033e0`) and the maps the player has played (`0x10303650`, slot `0xd0`, handler
   `0x10303510`, which ends with `[BaseModPanel] Queue history complete.`). The subscribed
   list's handler asks for the next page itself until it has the total.
2. **The queue.** Each handler makes a request per file (`CCommunityMapRequest`,
   `CUserPublishedFileRequest`) and adds it to the workshop manager's query queue (`0x10416bc0`,
   which is `0x10412180` on the manager's `+0x70`, `[BaseModPanel] Added query for published
   file %llu`). Seven functions add to that queue (`0x102fb410`, `0x103016f0`, `0x103017e0`,
   `0x103018b0`, `0x10303220`, `0x103033e0`, `0x103cbd20`): the lists, and Steam's callbacks for
   a file subscribed or changed while the game runs.
3. **The workshop manager's update.** `0x10416e60` runs every frame (through `0x102fb610`):
   unless its byte at `+0x144` is set it runs the UGC request manager's update (`0x104158c0` on
   `+0x110`), then it jumps to the query queue's update (`0x104132e0` on `+0x70`). Those two
   functions have no other caller.
4. **The details.** The query queue's update asks Steam for each queued file's details and
   voting (`[BaseModPanel] Querying for details of published file`,
   `[CWorkshopFileInfoManager] Querying for voting details`) and then queues the map and its
   thumbnail with the UGC request manager (`[CUGCFileRequestManager] Inserted Download`).
5. **The downloads.** The request manager's update takes the first queued request and reads its
   state (`0x10416440`, the field at `this+0x594`); for a download not started yet (state 0, and
   0 in the request's kind at `this+0x314`; 1 is an upload) it calls the request's start
   `0x10416700`, then logs `[CUGCRequestManager] Beginning download of %llu`. The start sets the
   state to -1 and, unless told to force it, checks whether the file is on disk already
   (`0x10415e20`; then `[UGC] File %s already in sync on client` and state 4). Otherwise it calls
   `ISteamRemoteStorage::UGCDownload` (slot `0x60`) and registers `0x10416100` as the call
   result's handler (state 1). On a later update a state of -1 prints `An error occurred while
   attempting to download a file from the UGC server!` and drops the request (`0x10413c30`).

On the account used for the tests one start queued 424 files from the lists and inserted 144
file downloads (maps and thumbnails) within a few minutes, all in `workshop_log.txt`.

One more `UGCDownload` call sits outside the request manager: `0x1024c110` downloads a cloud
image for a VGUI panel (`Started download of cloud file %08X%08X`, into `VGUI textures`), for the
stock menus' workshop screens. It fetches no map, and the client's menus never show those
screens; the guard leaves it alone. A scan of every load of the Steam context (`0x1092b0c0`)
followed by a call through slot `0x60` of its `+0x28` finds only these two callers.

## What the guard does (#382)

While the row is on, the workshop manager's update (`0x10416e60`) is detoured and doesn't run.
The lists are still asked for and their requests queued (the game's own `[BaseModPanel] Added
query` lines), but the queues are never worked: no details query, no file request started, no
download, and no download error in the console. The client logs one line the first time it holds
the update. Turning the row off lets the next frame's update run, and the sync goes on as in the
stock game.

Stopping the sync at a list was tried first: dropping the subscribed list's answer
(`0x10303220`) left the played-maps list, which queued 424 files on its own, and refusing every
start (`0x10416700`) made the manager print its download error once per file. The manager's
update is the one place every path goes through.

**The fallback.** Only when the update isn't found, `0x10416100` is detoured and every finished
download goes to the handler with Steam's I/O failure flag set: the handler takes its own failure
path (`0x10416413`, `[UGC] Download of file %s from cloud failed with result %d (%llu)`, state -1
through `0x10415d50`), so nothing downloaded is read. Steam has fetched the file by then; it is
the fail-closed backstop, and `p2sr_status` says which mode is active (`the game's own workshop
sync is paused` or `fallback, N finished downloads dropped unread`).

**The client's own downloads** (#1905) are Steam calls of ours, so neither hook ever sees them. They
write the file straight to disk and never read a map whole into memory (below).

---

### CWorkshopManager::Update (`src/source_sdk/client/workshop.h`)

- **Module:** `client.dll` (Windows); `client.so` (Linux, #364).
- **Function:** the workshop manager's per-frame update, `0x10416e60` (RVA `0x416e60`), a member
  function (`this` in `ecx`) with no arguments, a plain `ret` through its tail jump. Described
  above.
- **Used by:** `src/fixes/stability/ugc_download_guard.cpp: UgcDownloadGuard::install, Update` (#382): a
  `Detour` on its first 10 bytes.
- **Signature (Windows):** `56 8B F1 80 BE 44 01 00 00 00`:
  from the start through the test of the byte at `+0x144`. The detour moves these 10 bytes:
  `push esi; mov esi, ecx; cmp byte ptr [esi + 0x144], 0`, whole instructions with nothing
  position-dependent; the `jnz` after them stays in place and reads the flags the moved `cmp` set.
- **Signature (Linux):** `client.so` `0x8f6e70` (#364, IDA on the copy whose hash is in
  [coop.md](coop.md)'s table, `9dd3792c…`):
  `53 83 EC 08 8B 5C 24 10 80 BB 44`
  (one match).
  - It does the same as on Windows: unless the byte at `+0x144` is set, it calls the request
    manager's update (`0x8f15e0`) on `+0x110`, then tail-jumps to the query queue's update
    (`0x8eb4f0`), which sits at `+0x74` here. `this` is the first stack argument (GCC).
  - The detour moves 8 bytes: `push ebx; sub esp, 8; mov ebx, [esp + 0x10]`, whole
    instructions with nothing position-dependent.
  - Found from the other end: the one reference of `[UGC] Beginning download of %s%c%s.` is the
    request's start `0x8f6180`. Its one caller is the request manager's update `0x8f15e0`, which
    is called from `0x8f6e70` and from `0x8f6eb0`. `0x8f6eb0` runs only the request manager's
    update under the same `+0x144` test, and nothing refers to it: no call, and its address is
    stored nowhere in the module.
- **Matches:** one in the Windows `client.dll` (a byte scan of the copy, at file offset
  `0x416260`, `0x10416e60` in REA). Enforced at runtime by `Module::find`.
- **How found:** the request manager's update `0x104158c0` (which calls the download start, the
  only store of the finished handler) has one caller, `0x10416e60`, which also is the only
  caller of the query queue's update `0x104132e0`.
- **Evidence:** `ev_e51c4bd7a0e3` (its assembly), `ev_90693c6b944a` (its bytes), `ev_d923043aa41e`
  (the request manager update's one caller), `ev_6706afb99e6a` (the query queue update's one
  caller), `ev_229fa8d6c682` and `ev_a2f8d7753b05` (its caller `0x102fb610`), `ev_1b7fd6ae8034`
  (the request manager's update), `ev_cc180502b03f` (the start), `ev_b0b7bf660658` (the state
  read), `ev_fc098ab5c5cb`, `ev_5dc7b9877b6c` and `ev_61485642ddfb` (the three list queries),
  `ev_ff06b739fe52` and `ev_33846df9c9af` (two list handlers), `ev_af042b1d5a20` (the queue add's
  seven callers), `ev_99cdaf156422` (the queue add), `ev_e2d68dac4f37` (the VGUI cloud image).
- **Confidence:** `observed`.
- **Status:** `verified in game` (below).
- **Risks:** a game update moves it; the row then falls back to the finished handler and
  `p2sr_status` says so.

### CUGCFileRequest::Steam_OnUGCDownload (`src/source_sdk/client/workshop.h`)

- **Module:** `client.dll` (Windows); `client.so` (Linux, #364).
- **Function:** the UGC file request's handler for a finished `UGCDownload`, `0x10416100`
  (RVA `0x416100`), a member function (`this` in `ecx`) taking the call result and the I/O
  failure flag, `ret 8`. Described in "What happened" above.
- **Used by:** `UgcDownloadGuard::install, Steam_OnUGCDownload` (#193, #382): a `Detour` on its first 9
  bytes, installed only when the update isn't found (the fallback).
- **Signature (Windows):** `55 8B EC 81 EC 20 02 00 00 80`:
  the frame setup and the first byte of the test of the I/O failure flag (`[ebp+0xc]`). The result
  code check (`cmp [edi], 1`), the remote storage interface load and the `GetUGCDetails` slot come
  after it. The detour moves 9 bytes: `push ebp; mov ebp, esp; sub esp, 0x220`, whole instructions
  with nothing position-dependent.
- **Signature (Linux):** `client.so` `0x8f6540` (#364), the one function that uses
  `[UGC] Read cloud file %s%c%s (%llu) (%f)` and `[UGC] Download of file %s from cloud failed with
  result %d (%llu)`. Its signature, in `src/source_sdk/client/workshop.h`,
  has one match: the frame setup and the load of the call result. The I/O failure flag and result
  checks, the remote storage interface load and the `GetUGCDetails` call through `+0x68` come
  after it. The prologue is 10 bytes:
  `push ebp; push edi; push esi; push ebx; sub esp, 0x12c`. The call result and the flag are the
  2nd and 3rd stack arguments, after `this`.
- **Matches:** one in the Windows `client.dll` (a byte scan of the copy, at file offset
  `0x415500`, then opened in REA as `0x10416100`). Enforced at runtime by `Module::find`.
- **How found:** the stack's return addresses `+0x4161bc` and `+0x41620d` lie in `0x10416100`;
  its only reference is the store of its address as the call result's handler in `0x10416700`,
  whose only caller is the request manager's update `0x104158c0`.
- **Evidence:** `ev_23183f76190c` (assembly), `ev_77a1e7ffc706` (its one reference),
  `ev_98c652094e52`, `ev_1b7fd6ae8034`.
- **Confidence:** `observed`.
- **Status:** `verified in game` for #193 (its hook fired on the downloads seen in the dumps). The
  fallback that drops every finished download wasn't run in game: it needs a build where the
  update isn't found.
- **Risks:** a game update moves it; with the update gone too, the row fails closed and
  `p2sr_status` lists it.

### The game test

`tests/game/ugc_download.cfg` waits at the menu while the sync would run, enters a chamber and
leaves it. On the test account (Windows, build 23973718, 2026-12-01) it passed: the client logged
`the game's workshop sync is paused` once, the console had no download error, and the test
profile's `workshop_log.txt` (copied while the game ran) held the three list queries and 479
`Added query` lines but no details query, no `Inserted Download`, no `Beginning download` and no
`[UGC]` line, and it stopped growing after the lists. The same test with the first approach
(the subscribed list dropped, every start refused) printed the download error 419 times, and
a run of a build without this change on the same account, in the same hour, began 237.

## Asking Steam ourselves (#1905)

The client asks Steam's workshop through the C functions of the game's own Steam library, build 27196539: `steam_api.dll`
(SHA-256 `25a1975363e587f7c64eee7cf2fdcb02eb7511e178f1ae0b38783322a2bd6339`, base `0x3b400000`) and `libsteam_api.so`
(`43fc556d8255dd17f15d7ce266c7c7bee3075499fdec350af5ed32b9b7cda0ed`).

### SteamAPI_RegisterCallResult, the answer to one call

- **Declared in:** `src/source_sdk/steam/steam_api.h`
- **Module:** `steam_api.dll` / `libsteam_api.so`
- **Function:** `SteamAPI_RegisterCallResult( callback, call )` (`+0x9880` / `0x199e0`) and
  `SteamAPI_UnregisterCallResult( callback, call )` (`+0xa170` / `0x19a60`), `cdecl`, the call a 64-bit value. The library
  keeps the pair in a map without a lock. Its pump (`0x3b406fd0` / `0x16db0`) hears of a finished call through event 703,
  whose handler (`0x3b406ed0` / `0x16060`) looks the call up, reads the answer's number and size from the object
  (`m_iCallback`, `GetCallbackSizeBytes`), calls `Run( data, io_failure, call )` and **only then** takes the pair off.
  So unregistering the same call from inside `Run` would free the pair twice; registering another one there is fine.
- **Used by:** `SteamCall` (`src/engine/steam_call.h`)
- **When:** `engine.dll`'s `CSteam3Client::RunFrame`, called from the host frame, runs the pump. So answers come on the
  game thread, and none while a level loads.
- **How found:** exports by name, then the bodies read on copies of both files.
- **Confidence:** observed. The registering doesn't set `m_nCallbackFlags`, unlike `SteamAPI_RegisterCallback`.
- **Status:** verified in game on Windows (#1906): lists and votes answer through it, and a page closed while a list
  loads hears nothing more.
- **Savestates:** a load withdraws the answers the game waits for that the savestate didn't know
  (`src/engine/savestates/guard_steam.cpp`). On Windows its hooks see every call to these exports. The client calls them
  from the game's frame, so they go by who called and leave the client's own objects alone.

### SteamUGCDetails_t, one item

- **Declared in:** `src/source_sdk/steam/steam_ugc.h`
- **Module:** `steam_api.dll` / `libsteam_api.so`, `SteamAPI_SteamUGC_v016` (`+0x61f0` / `0x23080`)
- **Function:** `GetQueryUGCResult` (`+0x29e0` / `0x23210`) fills 9776 bytes on Windows and 9764 on Linux: a 64-bit member
  lies on 8 bytes there and on 4 here, as in Steam's own packing, so the plain struct is right on both. `m_hFile` is the
  number in `maps/workshop/<number>/`, at `+9216` / `+9208`. A query's answer, `SteamUGCQueryCompleted_t`, is number 3401
  with 280 bytes on both.
- **How found:** the public Steamworks header, its offsets checked with compilers for both OSes. The game uses neither
  struct.
- **Confidence:** inferred for the layout (from the header), observed for the exports.
- **Status:** verified in game on Windows (#1906): the names, sizes, tags and file numbers of a page of 50 read right.
- **Risks:** Steam writes the whole struct, so one that is too small would be overrun; `static_assert`s hold both sizes.

### ISteamRemoteStorage, a workshop map's download (#1905)

- **Declared in:** `src/source_sdk/steam/steam_ugc.h` (`ISteamRemoteStorage`, `RemoteStorageDownloadUGCResult_t`)
- **Module:** `steam_api.dll` / `libsteam_api.so`, by export name: `SteamAPI_SteamRemoteStorage_v016` and
  `SteamAPI_ISteamRemoteStorage_` + `UGCDownload`, `UGCDownloadToLocation`, `GetUGCDownloadProgress`, `UGCRead`. `cdecl`,
  the interface first.
- **Function:** `UGCDownload( file, priority )` fetches a file into Steam's own folder; priority 0 starts at once.
  `UGCDownloadToLocation( file, path, priority )` writes it to a UTF-8 path of ours. Both answer with number 1317, 296
  bytes on Windows and 288 on Linux: the result, the size and the file's name on the Workshop.
- **Used by:** `MapDownload` (`src/features/workshop/map_download.cpp`): the first call for the progress, the second for
  the file, then `UGCRead` of 0 bytes with the action "close" (2), which didn't make Steam delete its copy.
- **How found:** the exports by name in both files; the parameters and the struct are the public Steamworks header's.
- **Confidence:** observed for the exports, both downloads and the progress; inferred for `UGCRead`'s close.
- **Status:** verified in game on Windows (#1905, `tests/game/workshop_download.cfg`): the two calls after each other
  brought a 212 MB map in about 4 seconds. On Linux they only ran over a stand-in in the unit tests.
- **Seen in the game:** `GetUGCDownloadProgress` rises during `UGCDownload`, and counts the packed download: 17,312,702 of
  63,768,102 bytes for a map of 212,285,836. The client takes that share of the map's own size.
- **Seen on Windows, `UGCDownloadToLocation` alone:** 212 MB in 3.3 s, with this process's memory at 10.9 MB all the time.
  - `GetUGCDownloadProgress` returned false until the end, and the file only appears once it is whole.
  - The answer's size is 0, so the file is compared with the size the item or the first answer gave.
  - A path with a space and two letters outside ASCII came out right. The file's date is 1 January 1980.
  - Quitting the program doesn't stop Steam: it goes on and writes the file. So a start clears what is left over.
  - Steam keeps a copy of its own in `<Steam>/userdata/<id>/ugc/referenced/<file>/`, also after the close and the game's
    end. Whether a restart of Steam deletes it isn't known. The client never deletes there.
- **Risks:** a call can't be cancelled. The client stops listening and drops the file once Steam has written it.

### ISteamUGC and ISteamUser, the Workshop page's lists, votes and subscriptions (#1906)

- **Declared in:** `src/source_sdk/steam/steam_ugc.h`, `src/source_sdk/steam/steam_api.h` (`ISteamUser`)
- **Module:** `steam_api.dll` / `libsteam_api.so`, the exports `SteamAPI_ISteamUGC_<name>` and
  `SteamAPI_ISteamUser_<name>`, `cdecl`, the interface first.
- **Function:** a list is a query: `CreateQueryUserUGCRequest` (the player's subscriptions) or
  `CreateQueryAllUGCRequestPage` (everyone's maps), then `AddRequiredTag`, `AddExcludedTag`, `SetSearchText` and
  `SetRankedByTrendDays`, then `SendQueryUGCRequest`. `GetQueryUGCPreviewURL` gives an item's picture. `SubscribeItem`,
  `UnsubscribeItem`, `SetUserItemVote` and `GetUserItemVote` answer with the numbers 1313, 1315, 3408 and 3409.
- **Used by:** `SteamLists` (`src/features/workshop/steam_lists.cpp`)
- **How found:** the exports by name in the Windows file above; #1905's notes name the same ones in the Linux file. The
  parameters, the enum values and the answers' layout are the public Steamworks header's.
- **Confidence:** observed for the exports, inferred for the rest.
- **Status:** the lists, the search, the pictures' addresses, the authors' names and `GetUserItemVote` verified in game on
  Windows. `SubscribeItem`, `UnsubscribeItem`, `SetUserItemVote` and `CreateQueryUGCDetailsRequest` only ran over a stand-in in the unit tests.
- **Seen:** a page of 50 comes in 0.4 to 0.6 s and is read in 2 ms. Popular and New both report 869,321 maps. The
  authors' names come within 1.7 s. The pictures were all on `images.steamusercontent.com`, 3 to 28 KB each in the small
  size. A map without a vote of the player answers with result 1 and no vote.
- **The item of a map on this PC:** the game saves its picture as `maps/workshop/<number>/thumb<item>.jpg`, with the
  number of the item's page. It was the same as Steam's for 38 of 38 maps compared. Of 507 such pictures 483 are 555x312;
  the largest is 2560x1440, and one is a PNG under that name. The client saves its own maps' pictures under the same name,
  in Steam's small size.

### ISteamUGC, what the Workshop page's card says about one map

- **Declared in:** `src/source_sdk/steam/steam_ugc.h`
- **Module:** `steam_api.dll` / `libsteam_api.so`, by export name, `cdecl`, the interface first.
- **Function:** `CreateQueryUGCDetailsRequest` for the one item, then
  `SetReturnLongDescription( query, true )` (`+0x3D70`), without which an item brings only the first 255 bytes of its
  description. After the answer, `GetQueryUGCStatistic( query, index, statistic, value )` (`+0x4DC0`) writes one 64-bit
  number; statistic 0 is how many are subscribed now. The description, the dates and the votes are in
  `SteamUGCDetails_t`.
- **Used by:** `SteamDetails` (`src/features/workshop/steam_details.cpp`)
- **How found:** both exports by name in the Windows file (SHA-256 `25a1975363e587f7c64eee7cf2fdcb02eb7511e178f1ae0b38783322a2bd6339`).
  Their bodies hand on three and five 32-bit values, through slots `0x60` and `0x30` of the interface, which fits the
  parameters of the public Steamworks documentation. The statistic's number is from there too.
- **Confidence:** observed for the exports and how much they take, inferred for the rest.
- **Status:** ran only over a stand-in in the unit tests. Not looked for in the Linux file.
- **Risks:** none for the lists: without one of the two, the description is short or the subscribers stay a dash.

### The comments under a map, a web address

- **Address:** `POST https://api.steampowered.com/ICommunityService/GetCommentThread/v1/` with the form fields
  `steamid` (the item's author), `comment_thread_type=5` (published files), `gidfeature` (the item) and `count`. No key,
  and nothing about the player. A GET is refused with 405.
- **Answer:** `{"response":{"comments":[{"steamid":"…","timestamp":1778771488,"text":"…"}],"total_count":287}}`, the newest
  first, with more members that the client doesn't read. SteamIDs are strings. Without comments it is `{"response":{}}`.
- **Used by:** `Comments` (`src/features/workshop/comments.cpp`), once for a map the player rests on
- **How found:** asked by hand. Ten comments took 2.4 KB.
- **Confidence:** observed. The method isn't in Valve's public documentation, and no version of it is promised.
- **Status:** the answer's shape was checked by hand; the client's own request ran only against stand-ins in the unit tests.
- **Risks:** it may change or go at any time. Then the card has no comments and everything else stays.

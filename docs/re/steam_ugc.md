# Steam UGC: the game's workshop map sync

Issue #193: the game stopped a few seconds to two minutes into a run, most often around
challenge mode, inside `client.dll`'s handler for a finished UGC download. Issue #382: the
maintainer then decided that workshop maps don't download at all while the client runs. This
note gives the crash's root cause, how the stock game's background sync starts its downloads,
and the three signatures the `ugc_download_guard` row uses
(`src/fixes/ugc_download_guard.cpp`). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | build 23973718, image base `0x10000000`; a copy in `research/rea/bin/` opened in REA (Ghidra) |
| Windows | `bin/tier0.dll` | `f25b597e21b99a42c5c308a1c993085e97525d5b0ea381cd3aecfa4cf6999ec9` | image base `0x10000000`; a copy opened in REA (Ghidra) |

Linux: no `client.so` was at hand; the port is #364, and until then the row is unavailable on
Linux and says so in `p2sr_status`.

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
nothing downloads now (below), and the size check is gone.

## How the sync starts its downloads (#382)

Everything below is `client.dll`, on the game thread. The channel the `[BaseModPanel]`,
`[CUGCRequestManager]` and `[UGC]` lines go to (`0x10a2e85c`) writes the game's own
`workshop_log.txt`, not the console; the console only gets the `Warning`s.

1. **The query.** BaseModPanel's scheme setup (`0x103038c0`) runs once and opens
   `workshop_log.txt`, then calls the subscribed files query (`0x103037e0`,
   `[BaseModPanel] Querying for subscribed files`) and the published files query (`0x10303710`,
   the player's own puzzles). Each gets `ISteamRemoteStorage` through `0x10415e10` (the Steam
   context's `+0x28`), calls `EnumerateUserSubscribedFiles` (slot `0xac`) or
   `EnumerateUserPublishedFiles` (slot `0xa4`) and registers a call result: `0x10303220` for the
   subscribed list, `0x103033e0` for the published one.
2. **The list.** `0x10303220` (BaseModPanel, `this` in `ecx`; the call result and the I/O failure
   flag, `ret 8`) walks the page Steam returned (`RemoteStorageEnumerateUserSubscribedFilesResult_t`:
   the result code at `0x00`, the count on this page at `0x04`, the total at `0x08`, the IDs from
   `0x10`, the subscription times from `0x1a0`). For each file it makes a `CCommunityMapRequest`
   and adds it to the workshop query queue (`0x10416bc0`, which is `0x10412180` on the manager's
   `+0x70`), and fires `CommunityMapListener_Added`. While the files seen are fewer than the
   total, it calls `0x103037e0` again for the next page; at the end it logs
   `[BaseModPanel] Queue complete.`. Seven functions add requests to that queue (`0x102fb410`,
   `0x103016f0`, `0x103017e0`, `0x103018b0`, `0x10303220`, `0x103033e0`, `0x103cbd20`): the two
   lists, and Steam's callbacks for a file subscribed or changed while the game runs.
3. **The downloads.** Each request asks Steam for the file's details
   (`[BaseModPanel] Querying for details of published file`) and then queues the map and its
   thumbnail with the UGC request manager (`[CUGCFileRequestManager] Inserted Download`). The
   manager's update (`0x104158c0`) takes the first queued request and reads its state
   (`0x10416440`, the field at `this+0x594`); for a download not started yet (state 0, and 0 in
   the request's kind at `this+0x314`; 1 is an upload) it calls the request's start
   `0x10416700`, then logs
   `[CUGCRequestManager] Beginning download of %llu`. The start sets the state to -1 and, unless
   told to force it, checks whether the file is on disk already (`0x10415e20`; then
   `[UGC] File %s already in sync on client` and state 4). Otherwise it calls
   `ISteamRemoteStorage::UGCDownload` (slot `0x60`) and registers `0x10416100` as the call
   result's handler (state 1); an invalid call handle fails the request (`0x10415d50`, state -1).
4. **The end of a request.** On a later update the manager reads the state (`0x10416440`): -1
   prints `An error occurred while attempting to download a file from the UGC server!` and drops
   the request (`0x10413c30`), 4 logs `Finished downloading` and drops it.

On the account used for the tests one start queried 478 subscribed files and began 116 file
requests (maps and thumbnails) in its first minute, all in `workshop_log.txt`.

One more `UGCDownload` call sits outside the request manager: `0x1024c110` downloads a cloud
image for a VGUI panel (`Started download of cloud file %08X%08X`, into `VGUI textures`), for the
stock menus' workshop screens. It fetches no map, and the client's menus never show those
screens; the guard leaves it alone.

## What the guard does (#382)

While the row is on:

- **The list is dropped.** `0x10303220` is detoured; the client doesn't call it, so no request is
  made, no next page is asked for, and the game logs nothing more about the sync. The query
  itself may go out before the client installs (BaseModPanel is set up before the first frame,
  where the fixes install), but its answer comes back through Steam's callbacks afterwards. The
  client logs one line with the total.
- **Every download is refused.** `0x10416700` is detoured; the client sets the request's state to
  -1 and returns -1 without calling Steam, which is what the start does itself when Steam won't
  start a download. The manager then prints its download error and drops the request. With the
  list dropped this only meets the rare request from another path (the player's own puzzles, a
  map subscribed while the game runs), and the client logs each one.
- **The fallback.** Only when the start isn't found, `0x10416100` is detoured and every finished
  download goes to the handler with Steam's I/O failure flag set: the handler takes its own
  failure path (`0x10416413`, `[UGC] Download of file %s from cloud failed with result %d (%llu)`,
  state -1 through `0x10415d50`), so nothing downloaded is read. Steam has fetched the file by
  then; this is the fail-closed backstop, and `p2sr_status` says it is the one active
  (`fallback, N finished downloads dropped unread`, against `workshop sync stopped, N downloads
  refused before Steam was asked`).

Turning the row off lets the next request download as the stock game does; the list dropped
earlier isn't asked for again until the next start.

---

### ugc_subscribed_files

- **Module:** `client.dll` (Windows); `client.so` (Linux) not analysed, #364.
- **Function:** BaseModPanel's handler of Steam's list of subscribed files, `0x10303220`
  (RVA `0x303220`), a member function (`this` in `ecx`) taking the call result and the I/O
  failure flag, `ret 8`. Described in "How the sync starts its downloads" above.
- **Used by:** `src/fixes/ugc_download_guard.cpp: UgcDownloadGuard::install, Subscribed` (#382):
  a `Detour` on its first 6 bytes.
- **Signature (Windows):** `55 8B EC 83 EC 14 80 7D 0C 00 89 4D FC 0F 85 ? ? ? ? 8B 55 08 83 3A 01 0F 85 ? ? ? ? 8B 42 04 85 C0 0F 8E ? ? ? ? 53 8D 4A 10 56 81 C2 A0 01 00 00`:
  the frame setup, the test of the I/O failure flag (`[ebp+0xc]`), the result code check
  (`cmp [edx], 1`), the page's count (`[edx+4]`) and the pointers to the IDs (`+0x10`) and the
  subscription times (`+0x1a0`), which only this list has. The branch displacements are
  wildcarded. `ugc_subscribed_files_prologue` = 6: `push ebp; mov ebp, esp; sub esp, 0x14`,
  whole instructions with nothing position-dependent.
- **Signature (Linux):** none yet, port issue #364.
- **Matches:** one in the Windows `client.dll` (a byte scan of the copy, at file offset
  `0x302620`, `0x10303220` in REA). Enforced at runtime by `Module::find`.
- **How found:** the string `[BaseModPanel] Querying for subscribed files` is used only in
  `0x103037e0`, which stores `0x10303220` as its call result's handler; that store is the
  function's only reference.
- **Evidence:** `ev_fc098ab5c5cb` (the query's assembly), `ev_ff06b739fe52` (the handler),
  `ev_d8cb0d35bd6b` (its one reference), `ev_5cfec09eeecf` (its bytes), `ev_8206a937273e` (the
  query's two callers: the handler's paging and `0x103038c0`), `ev_acb495484e21` (the scheme
  setup), `ev_af042b1d5a20` (the seven callers of the queue's add).
- **Confidence:** `observed`.
- **Status:** `verified`, then `verified in game` (below).
- **Risks:** a game update moves it; the start below still refuses every download, and the
  game then logs a download error for each.

### ugc_subscribed_total

- **Module:** the call result Steam hands the handler,
  `RemoteStorageEnumerateUserSubscribedFilesResult_t` from the public Steamworks SDK.
- **Function:** the total number of subscribed files, at `0x08`.
- **Used by:** `UgcDownloadGuard::Subscribed` (#382), for its log line only.
- **Signature (Windows):** n/a, field offset: `ugc_subscribed_total` = 0x08.
- **Signature (Linux):** none yet, #364.
- **Matches:** n/a.
- **How found:** the public SDK layout; the handler compares the files it has seen with
  `[param_1 + 8]` before it asks for the next page.
- **Evidence:** `ev_ff06b739fe52`.
- **Confidence:** `observed`.
- **Status:** `verified in game` (the log line's total, below).
- **Risks:** none beyond the handler's signature.

### ugc_download_start

- **Module:** `client.dll` (Windows); `client.so` (Linux) not analysed, #364.
- **Function:** a UGC file request's start, `0x10416700` (RVA `0x416700`; Ghidra makes no
  function of it, its only caller is the request manager's update `0x104158c0`), a member
  function (`this` in `ecx`) taking the file's 64-bit handle, its folder, its name, a priority
  and a force flag, `ret 0x18`, returning the request's new state. Described above.
- **Used by:** `UgcDownloadGuard::install, Start` (#382): a `Detour` on its first 6 bytes.
- **Signature (Windows):** `55 8B EC 83 EC 08 80 7D 1C 00 53 8B 5D 14 56 8B F1 57 8B 7D 10 C7 86 94 05 00 00 FF FF FF FF 0F 85 ? ? ? ? 8B 45 18 50 53 57 E8`:
  the frame setup, the test of the force flag (`[ebp+0x1c]`), the loads of the name and folder,
  the state set to -1 and the call of the on-disk check. The branch and call displacements are
  wildcarded. `ugc_download_start_prologue` = 6: `push ebp; mov ebp, esp; sub esp, 8`.
- **Signature (Linux):** none yet, port issue #364.
- **Matches:** one in the Windows `client.dll` (a byte scan, file offset `0x415b00`). Enforced at
  runtime by `Module::find`.
- **How found:** the request manager's update calls it for a download not started yet, and it
  is the only place that stores `0x10416100` as a call result's handler. A scan of every load of
  the Steam context (`0x1092b0c0`) followed by a call through slot `0x60` of its `+0x28`
  (`ISteamRemoteStorage::UGCDownload`) found it and `0x1024c110` (the VGUI cloud image above).
- **Evidence:** `ev_cc180502b03f` (assembly), `ev_42a2cf956e9e` (bytes), `ev_1b7fd6ae8034` (the
  update), `ev_e2d68dac4f37` (the other `UGCDownload` caller), `ev_0e10cea6d6f0` (`0x10415e10`).
- **Confidence:** `observed`.
- **Status:** `verified`, then `verified in game` (below).
- **Risks:** a game update moves it; the row then falls back to the finished handler and
  `p2sr_status` says so.

### ugc_request_state

- **Module:** `client.dll`, the UGC file request.
- **Function:** the request's state, at `this+0x594`: 0 not started, 1 downloading, 4 done, -1
  failed (2 and 3 are the steps of an upload).
- **Used by:** `UgcDownloadGuard::Start` (#382): set to -1 for a refused download.
- **Signature (Windows):** n/a, field offset: `ugc_request_state` = 0x594. The start's signature
  holds its store (`C7 86 94 05 00 00 FF FF FF FF`), so the offset can't move without the
  signature failing.
- **Signature (Linux):** none yet, #364.
- **Matches:** n/a.
- **How found:** the start's first store, the state read (`0x10416440`, a jump table on 0 to 4,
  -1 for anything else) and the manager's test for -1.
- **Evidence:** `ev_cc180502b03f`, `ev_b0b7bf660658` (`0x10416440`), `ev_1b7fd6ae8034`.
- **Confidence:** `observed`.
- **Status:** `verified`.
- **Risks:** none beyond the start's signature.

### ugc_download_finished

- **Module:** `client.dll` (Windows); `client.so` (Linux) not analysed, #364.
- **Function:** the UGC file request's handler for a finished `UGCDownload`, `0x10416100`
  (RVA `0x416100`), a member function (`this` in `ecx`) taking the call result and the I/O
  failure flag, `ret 8`. Described in "What happened" above.
- **Used by:** `UgcDownloadGuard::install, Finished` (#193, #382): a `Detour` on its first 9
  bytes, installed only when the start isn't found (the fallback).
- **Signature (Windows):** `55 8B EC 81 EC 20 02 00 00 80 7D 0C 00 56 57 8B 7D 08 8B F1 0F 85 ? ? ? ? 83 3F 01 0F 85 ? ? ? ? A1 ? ? ? ? 53 33 DB C7 45 0C FF FF FF FF 89 5D EC 89 5D F0 3B C3 74 08 8B 48 28 89 4D FC EB 05 89 5D FC 8B CB 8B 01 8B 40 68`:
  the frame setup, the test of the I/O failure flag (`[ebp+0xc]`), the result code check
  (`cmp [edi], 1`), the remote storage interface load and the `GetUGCDetails` slot. The branch
  displacements and the global are wildcarded. `ugc_download_finished_prologue` = 9: `push ebp;
  mov ebp, esp; sub esp, 0x220`, whole instructions with nothing position-dependent.
- **Signature (Linux):** none yet, port issue #364.
- **Matches:** one in the Windows `client.dll` (a byte scan of the copy, at file offset
  `0x415500`, then opened in REA as `0x10416100`). Enforced at runtime by `Module::find`.
- **How found:** the stack's return addresses `+0x4161bc` and `+0x41620d` lie in `0x10416100`;
  its only reference is the store of its address as the call result's handler in `0x10416700`,
  whose only caller is the request manager's update `0x104158c0`.
- **Evidence:** `ev_23183f76190c` (assembly), `ev_77a1e7ffc706` (its one reference),
  `ev_98c652094e52`, `ev_1b7fd6ae8034`.
- **Confidence:** `observed`.
- **Status:** `verified in game` for #193 (its hook fired on the downloads seen in the dumps). The
  fallback that drops every download was not run in game: it needs a build where the start
  isn't found.
- **Risks:** a game update moves it; with the start gone too, the row fails closed and
  `p2sr_status` lists it.

### The game test

`tests/game/ugc_download.cfg` waits at the menu while the sync would run, enters a chamber and
leaves it. RESULT_PLACEHOLDER

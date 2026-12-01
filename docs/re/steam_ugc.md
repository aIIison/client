# Steam UGC: the crash in the game's workshop map download

Issue #193: the game stopped a few seconds to two minutes into a run, most often around
challenge mode, inside `client.dll`'s handler for a finished UGC download. This note gives the
root cause and the one signature the `ugc_download_guard` row uses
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
out-of-memory handler `ev_51f3ab76e279`).

---

## What happens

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

**Fixed by** `ugc_download_guard`: before the handler runs, the client tests whether the file
fits (below) and, when it doesn't, calls the handler with Steam's I/O failure flag set. The
handler then takes its own failure path (`0x10416413`: it logs
`[UGC] Download of file %s from cloud failed with result %d (%llu)` and `0x10415d50` sets the
request's state to -1), the request manager prints `An error occurred while attempting to
download a file from the UGC server!` and drops the request, and the next start tries again.

---

### ugc_download_finished

- **Module:** `client.dll` (Windows); `client.so` (Linux) not analysed, #364.
- **Function:** the UGC file request's handler for a finished `UGCDownload`, `0x10416100`
  (RVA `0x416100`), a member function (`this` in `ecx`) taking the call result and the I/O
  failure flag, `ret 8`. Described in "What happens" above.
- **Used by:** `src/fixes/ugc_download_guard.cpp: UgcDownloadGuard::install, Downloaded` (#193):
  a `Detour` on its first 9 bytes.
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
- **Status:** `verified in game`: the hook's log line fired with the sizes seen in the dumps,
  and the hidden test below ran to the end.
- **Risks:** a game update moves it; the row then fails closed and `p2sr_status` lists it.

### ugc_download_result, ugc_download_size, ugc_download_name

- **Module:** the call result Steam hands the handler, `RemoteStorageDownloadUGCResult_t` from
  the public Steamworks SDK (packed to 8 bytes on Windows).
- **Function:** the result code at `0x00`, the file's size in bytes at `0x14` and its file name
  (260 characters) at `0x18`; the handle is at `0x08`.
- **Used by:** `UgcDownloadGuard::Downloaded` (#193).
- **Signature (Windows):** n/a, field offsets: `ugc_download_result` = 0x00,
  `ugc_download_size` = 0x14, `ugc_download_name` = 0x18.
- **Signature (Linux):** none yet, #364 (Steam packs callbacks to 4 bytes there, so expect
  0x00, 0x10 and 0x14).
- **Matches:** n/a.
- **How found:** the public SDK layout; the handler itself reads the result code at `[edi]`, the
  handle at `[edi+8]`/`[edi+0xc]` and the name at `edi+0x18`, which fixes the packing.
- **Evidence:** `ev_23183f76190c`. The size at `0x14` was seen at runtime: the guard logged
  253,880,520 bytes, the size `GetUGCDetails` gave the game in the dumps.
- **Confidence:** `observed` for the result, handle and name; `inferred` (SDK layout, then seen
  at runtime) for the size.
- **Status:** `verified in game`.
- **Risks:** none beyond the handler's signature.

### The room test

`ugc_download_fits( size )` commits three blocks of `size + 64 MiB` side by side
(`os::allocate_pages`, no access), then frees them. One block is the game's buffer, one Steam's
read, one what other threads allocate meanwhile. Two blocks with 16 MiB each were tried first:
the 242 and 274 MiB maps were dropped, but a 97 MiB one passed and Steam's own read then ran
out of memory during the menu load after a `disconnect`. The test errs on dropping, which costs
a player only that map's background sync until the next start.

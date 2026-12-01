# Steam UGC: the crash in the game's cloud file download

Issue #193: a fatal assert inside `steamclient.dll` a few seconds to two minutes after
challenge mode is entered or left. This note names the two `client.dll` frames on the
crashing thread. No client code is involved, and nothing here is a signature the client
uses. Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | build 23973718, image base `0x10000000`; a copy opened in IDA (idalib) |

The game folder was only read. The dumps from #193 are on the reporter's machine and were
not opened, so the frames below are matched by their return addresses in the issue's stack,
not checked against a dump.

Linux: not analysed.

---

### The call-result dispatch, `client.dll+0x4103ad`

- **Module:** `client.dll` (Windows).
- **Function:** `0x10410380` (RVA `0x410380`), a Steam call-result `Run`. It compares the
  finished API call's 64-bit handle with the one it stored (`this+0x10`, `this+0x14`). On a
  match it clears the stored handle and calls the stored member function (`this+0x1c`) on the
  stored object (`this+0x18`) with the result and the I/O-failure flag. `+0x4103ad` is the
  return address right after that `call eax` (`0x104103ab`).
- **Used by:** nothing in the client. It is the frame `steam_api.dll`'s callback dispatch
  (`SteamAPI_RunCallbacks`, from `engine.dll` `CSteam3Client::RunFrame`) enters.
- **Signature:** n/a, not used.
- **How found:** the issue's stack offset, then the containing function's instructions.
- **Confidence:** `observed` for the code; `inferred` that this is the frame in the dump.

### The UGC download-finished handler, `client.dll+0x41620d`

- **Module:** `client.dll` (Windows).
- **Function:** `0x10416100` (RVA `0x416100`). It is the game's handler for a finished UGC
  (cloud file) download, the code around the strings `[UGC] Read cloud file %s%c%s (%llu) (%f)`
  (`0x1083fa1c`), `[UGC] Failed call to UGCRead on cloud file %s (%llu)` (`0x1083f9e4`) and
  `[UGC] Async write started for %s (%llu) (%f)` (`0x1083f984`). In order, it:
  1. asks `ISteamRemoteStorage::GetUGCDetails` (vtable `+0x68`) about the file;
  2. reads it in chunks of up to 100 MB with `UGCRead` (vtable `+0x6c`) into a buffer at
     `this+0x358`;
  3. writes it to disk asynchronously.

  The `UGCRead` call is `UGCRead( handle, buffer + offset, size, offset, 0 )`, with the 64-bit
  handle from `this+0x388` / `this+0x38c`. `+0x41620d` is the return address right after it
  (`call edx` at `0x1041620b`).
- **Used by:** nothing in the client.
- **Signature:** n/a, not used.
- **How found:** the issue's stack offset; the instructions before it (`mov edx, [edx+0x6c]`,
  the pushes of `0`, the size, the offset, the buffer and the two handle halves); the three
  `[UGC]` strings in the same function.
- **Confidence:** `observed` for the code; `inferred` that this is the frame in the dump.

### What it means for #193

- The fatal assert is raised inside `steamclient` during the stock game's `UGCRead` for a UGC
  download that has just finished. That fits the UGC downloads in Steam's cloud log right
  before a crash, and the game's own line `An error occurred while attempting to download a
  file from the UGC server!` when challenge mode is left.
- Nothing of the client's is on that thread, and none of the client's hooks touch Steam's
  remote storage or this handler.
- **Not known yet**, and needs the dumps or a run:
  - the handle at `this+0x388` and the size `GetUGCDetails` reported;
  - whether the request object (`this`) is still alive at that point. A request reset or
    freed while its download was in flight, for example when challenge mode is left from
    the console instead of the menu, would explain an assert on a stale handle;
  - whether the stock game (without the client) does the same when challenge mode is
    entered or left from the console.

# The game's config and Steam Cloud

Why a game test run wrote the player's own `config.cfg` (#866), and what keeps it from doing
that now. Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | the config reader and writer, `cl_cloud_settings` |
| Windows | `portal2/bin/client.dll` | not hashed | only reads `cl_cloud_settings` (the Options' Cloud page) |

---

### `cl_cloud_settings` and the config's Steam Cloud copy

- **Module:** `engine.dll` (Windows). Linux: the same ConVar by name in `engine.so`, unverified
  (#868).
- **Function:** Portal 2 keeps `cfg/config.cfg` in Steam Cloud (ISteamRemoteStorage,
  `<Steam>/userdata/<account>/620/remote/cfg/`), gated by the ConVar `cl_cloud_settings`
  (registered at `0x1032f3c0`: default `"-1"`, flags `0x10` hidden, not archived, change callback
  `0x10097230`). Its integer value is a bit set; bit 0 is the config.
  - **At startup** (`0x10097330`, called from the engine's init at `0x10198f5e`) `0x100972a0`
    reads `HKEY_CURRENT_USER\Software\Valve\Steam\Apps\620\Cloud` (32767 when the value is
    missing) into the ConVar. Then `Host_ReadConfiguration` (`0x101979d0`) copies the remote
    `cfg/config.cfg` over the profile's own (`0x10197290`: the remote file's bytes, written with
    `"wb"` to `cfg/config.cfg` in the `MOD` path, `[Cloud]: SUCCEESS retrieved %s from remote
    storage into %s`) while bit 0 is set, and runs `exec config.cfg mod`. With the value at -1
    and no remote config it sets 0x7fff (`[Cloud]: Default setting with remote data
    non-existent, sync all`).
  - **The config writer** (`0x101976d0`, `Host_WriteConfiguration`; `host_writeconfig [name]`
    and the engine's shutdown call it, docs/re/loads.md) builds `cfg/<name>`. If that file
    exists in the `MOD` path and isn't writable it prints `Config file %s is read-only!!` and
    returns. Otherwise, while the Steam quota is non-zero and `cl_cloud_settings` is not -1 with
    bit 0 set, it writes the text into remote storage under the same name (`FileWrite`, slot 0;
    `[Cloud]: SUCCEESS saving %s in remote storage`), then writes the local file and prints
    `Host_WriteConfiguration: Wrote %s`. Every name goes to the cloud, not only `config.cfg`:
    `tests/game/load_uncap.cfg`'s `host_writeconfig p2sr_load_uncap.cfg` left
    `cfg/p2sr_load_uncap.cfg` in the player's cloud folder.
  - **The change callback** (`0x10097230`) writes the new value into the registry value above
    (`[0x106d46e8]`, slot 14), so a `cl_cloud_settings` set through the console or `SetValue`
    changes the player's Steam setting for the game.
- **Why the Windows test profile didn't cover it:** `scripts/lib/game_launcher.cs` gives the test
  copy its own `-game` folder, but the remote storage is per Steam account and app, not per
  folder. At startup the player's cloud `config.cfg` replaced the profile's own (so the test ran
  with the player's binds and settings), and every config the test copy wrote, at quit or with
  `host_writeconfig`, went into the player's cloud folder: the test's `name2` (#865) and its
  `cl_allowdownload 0` / `cl_allowupload 0` were found there.
- **Used by:**
  - `scripts/lib/game_launcher.cs`: the profile's `cfg/config.cfg` is read-only, so the startup
    copy fails (`"wb"` can't open it) and the writer refuses it before the cloud write. Covers
    the stock game too (`scripts/bench.ps1`).
  - `src/engine/engine_bridge.cpp: EngineBridge::install_game_thread`, when the client runs
    with `-p2sr_test` (`keep_config_out_of_cloud`, set by `Client::install_engine`): finds
    `cl_cloud_settings` by name through `ICvar::FindCommand` and sets its parent's integer
    (`+0x30`, `con_var_t::m_integer`) and float (`+0x2c`) to 0 directly, so no config file of any
    name reaches the cloud from the first frame on. `SetValue` would run the change callback and
    write the player's registry. The value's string keeps the registry value; nothing reads it.
- **Signature (Windows):** n/a, found by name.
- **Signature (Linux):** n/a, found by name; not checked (#868).
- **Matches:** n/a.
- **How found:** the strings `cl_cloud_settings`, `[Cloud]: SUCCEESS saving %s in remote
  storage` and `HKEY_CURRENT_USER\Software\Valve\Steam\Apps\%d\Cloud` and their one reference
  each: the ConVar's registration (`push callback; push help; push 0x10; push "-1"; push name;
  mov ecx, 0x1050f330; call ConVar::ConVar`), the writer and the callback. The writer and the
  reader both test `[[0x1050f34c] + 0x30]`, the ConVar's `m_pParent` (`0x1050f330 + 0x1c`) and
  its integer value. File system slots on its `IBaseFileSystem` part: 2 `Open`, 10
  `FileExists`, 11 `IsFileWritable`.
- **Evidence:** REA (Ghidra) on `engine.dll` `a9c3aa41…`: `ev_8c7cb5d55251` (the writer's
  pseudocode), `ev_120ca75219bf` (the reader's), `ev_2af72c47bf8f` (the change callback's); the
  registration, the registry read and the callers by disassembly of the same file. In the game:
  `tests/game/cloud_config.ps1` (#866).

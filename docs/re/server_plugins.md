# Server plugins: keeping them out

Issue #933: Valve removed the `plugin_load` command, so other server plugins (SourceAutoRecord
and the like) load only from `addons/*.vdf` files, which the engine reads while it starts. The
client keeps every such plugin from loading, at runtime and in memory, without touching the
game folder (`src/fixes/stability/plugin_block.cpp`). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | image base `0x10000000`; a copy in `research/rea/bin/plugins-933/` opened in REA (Ghidra 12.1.2) |
| Linux | `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` | image base `0x0`; Portal 2 build 27196539, the same build as the Windows file; IDA 9 (headless idalib) on a copy (#942) |

REA evidence: `research/rea/server_plugins-933.evidence.json`. Match counts come from a byte
scan of the copied file, each hit then opened in REA (README, "Byte scans"). Linux (#942): the
addresses come from IDA's disassembly of the stripped `engine.so` (the names are ours, placed by
the same strings and call graph as on Windows), the match counts from IDA's byte search and a
second scan of the whole file, and the relocations from `readelf -r`.

---

## How the engine loads plugins

Seen in REA on Windows (the names are ours; the strings and the call graph place them):

- **CServerPlugin::LoadPlugins** (`0x101381d0`, RVA `0x1381d0`, thiscall on the plugin
  handler). It lists `addons/*.vdf` through the file system's find-first and find-next (every
  search path, no path ID), prints `Plugins: found file "%s"` (a developer message) for each,
  checks that `addons/<name>` exists, reads it into a `KeyValues` named `Plugins`, and when the
  vdf has a non-empty `file` key calls **LoadPlugin** with that value. After the loop it asks
  for `PluginHelpersCheck001`. Evidence: `ev_5c93a1f5b7e7`, `ev_dc6b849b55c0` (its assembly),
  `ev_2708d5b1fda0` (the one reference to `addons/*.vdf`), `ev_c10314bbaf80` (`file` at
  `0x10375be0`).
- **CServerPlugin::LoadPlugin** (`0x10138110`, thiscall, one argument, `ret 4`, returns a
  bool). It allocates a `0x90`-byte plugin record, calls the record's load (`0x10137350`,
  which loads the module) and on success appends the record to the handler's list; on failure
  it frees it. Its one direct caller is LoadPlugins (`ev_51db4727d0e6`), and the record's load
  has LoadPlugin as its one direct caller (`ev_7a3cfb352fe6`). Evidence: `ev_02fec3d9f7c9`,
  `ev_f4ca9e0d80d5`.
- **Who calls LoadPlugins** (`ev_5f614a41a552`): `SV_InitGameDLL` (`0x10132be0`, named by its
  `COM_TimestampedLog` string), right after the server DLL's `DLLInit`, unless the command
  line has `-NoLoadPluginsForClient`; with that switch `SV_SpawnServer` (`0x10134250`) calls it
  once, at the first map load. Evidence: `ev_0508f9023bd4`, `ev_cef700bdf0ad`.
- No `plugin_load` / `plugin_unload` command string is left in `engine.dll`
  (`ev_6e080a6eacff`, a search for `plugin_`), so a vdf is the only way in.

### Linux (`engine.so`, #942)

The same loader, cdecl (`this` is the first stack argument):

- **CServerPlugin::LoadPlugins** at `0x568b60`: the one reference to `addons/*.vdf`
  (`0x7b759c`, from `0x568be5`), the same loop (`Plugins: found file "%s"` through `DevMsg`,
  `addons/%s`, a `KeyValues` named `Plugins`, `GetString( "file", "" )`), then
  `PluginHelpersCheck001`. Its two callers are at `0x55d719` and `0x560280`, as Windows' two.
- **CServerPlugin::LoadPlugin** at `0x568a70` (`this`, `file`; returns a bool in `al`): it
  allocates the same `0x90`-byte record (zeroing `+0x84`, `+0x8c`, `+0x80` and `+0`), loads it
  and appends it to the handler's list. Its one direct caller is LoadPlugins (`0x568c7f`).
- As on Windows, no `plugin_load` command is left: the only `plugin_` string is
  `plugin_animations`. (An `engine.so` from before build 27196539, sha256 `3bdd4bf7…`, still
  registered `plugin_load`, `plugin_unload`, `plugin_print` and the pause commands; that build
  is gone from Steam, and the signatures below don't depend on it.)
- `engine.so` has text relocations (`DT_TEXTREL`). Those inside the call site's match
  (`0x568c57`, `0x568c6c`, `0x568c71`) fall on wildcarded immediates; none is on the `E8` call
  or its displacement, and none is in LoadPlugin's match. The module load watch runs at the
  loader's `RT_CONSISTENT` notification, before relocation, which leaves the rewritten call
  alone.

`SV_InitGameDLL` runs while the engine starts, long before the client's first frame, so a hook
placed then (where the fixes install) would come too late. The block goes in when `engine.dll`
is mapped, before any of its code runs (`os::watch_library_loads`, below).

---

### CServerPlugin::LoadPlugins' call of LoadPlugin

- **Declared in:** `src/fixes/stability/plugin_block.h`, `load_plugin_call`.
- **Module:** `engine.dll` (Windows); `engine.so` (Linux, #942).
- **Function:** inside CServerPlugin::LoadPlugins: the vdf's `file` read
  (`KeyValues::GetString( "file", "" )`) and the call to LoadPlugin it feeds, at `0x1013828f`
  (RVA `0x13828f`); the call itself is at `0x101382b6`.
- **Used by:** `src/fixes/stability/plugin_block.cpp: PluginBlock::place` (#933).
- **Signature (Windows):** `6A 00 68 ? ? ? ? 8B CE E8 ? ? ? ? 85 C0 74 1A 68 ? ? ? ? 68 ? ? ? ? 8B CE E8 ? ? ? ? 8B 4D FC 50 E8`,
  with the `E8 rel32` call to LoadPlugin at 39. The pushes of the
  `file` key and the default string are wildcarded (relocated), as is every call displacement.
- **Signature (Linux):** `6A 00 68 ? ? ? ? 56 E8 ? ? ? ? 83 C4 10 85 C0 74 1F 83 EC 04 68 ? ? ? ? 68 ? ? ? ? 56 E8 ? ? ? ? 5A 59 50 57 E8`,
  with the call at 43: from the `push 0; push "file"; push esi` of the first
  `GetString` (`0x568c54`) to the `E8` call to LoadPlugin at `0x568c7f`. The pushes of the
  strings are wildcarded (relocated), as is every call displacement.
- **Matches:** 1 in `engine.dll` (`0x1013828f`); 1 in `engine.so` (`0x568c54`).
- **How found:** `addons/*.vdf` (`0x10378650`) has one reference, in `0x101381d0`; its
  assembly shows the loop above and the one call into `0x10138110`.
- **Evidence:** `ev_2708d5b1fda0`, `ev_1d8ab61d3545`, `ev_dc6b849b55c0`, `ev_0249e6e20004`
  (the bytes from `0x10138261`).
- **Confidence:** observed.
- **Status:** verified in game on Windows and Linux (below).
- **Risks:** a game update that moves the code changes the bytes: the scan finds nothing, the
  block stays off and says why in `p2sr_status` (`server plugins: not blocked, the engine's
  plugin loader wasn't found; …`), and the engine loads plugins as before, which the engine
  bridge's detection still marks as unverified.

### CServerPlugin::LoadPlugin

- **Declared in:** `src/source_sdk/engine/server_plugin.h`.
- **Module:** `engine.dll` (Windows); `engine.so` (Linux, #942).
- **Function:** CServerPlugin::LoadPlugin( file ), from its start through the zeroing of its
  new plugin record, at `0x10138110` (RVA `0x138110`).
- **Used by:** `PluginBlock::place`: the call site's target must match it before anything is
  written, so a call site that moved to another callee is never patched.
- **Signature (Windows):** `55 8B EC 53 56 57 68 90 00 00 00 8B F1 E8 ? ? ? ? 33 FF 83 C4 04 3B C7 74 1A 89 B8 84 00 00 00 89 B8 8C 00 00 00 C6 80 80 00 00 00 00 C6 00`.
- **Signature (Linux):** `57 56 53 83 EC 1C 8B 74 24 2C 68 90 00 00 00 E8 ? ? ? ? C7 80 84 00 00 00 00 00 00 00 89 C3 C7 80 8C 00 00 00 00 00 00 00 C6 80 80 00 00 00 00 C6 00 00`
  (cdecl: `this` from `[esp+0x2c]`, the record's allocation, its zeroing).
- **Matches:** 1 in `engine.dll` (`0x10138110`); 1 in `engine.so` (`0x568a70`).
- **How found:** the call above's target.
- **Evidence:** `ev_02fec3d9f7c9`, `ev_f4ca9e0d80d5`, `ev_f18f634fe9b5` (its first 48 bytes),
  `ev_51db4727d0e6` (its one caller).
- **Confidence:** observed.
- **Status:** verified in game on Windows and Linux (below).
- **Risks:** as above.

---

## What the block does

`PluginBlock::install` runs as the client starts (`Client::install_features`, before the
engine loads). It registers a module load watch (`os::watch_library_loads`: ntdll's
`LdrRegisterDllNotification` on Windows, the dynamic loader's debugger hook on Linux), shared
with instant savestates, which now takes up to four watches. When `engine.dll` is mapped, still
under the loader lock and before its code runs, the watch finds the call site, checks its
callee and rewrites the `E8` call to the client's `LoadPlugin` (`CallSitePatch`). That function
lists the file and returns false; LoadPlugins ignores the result and goes on to the next vdf.
No plugin module is ever loaded, so none of its code runs and none of its commands or cvars
exist. The engine itself, the client and its mods are untouched: mods are loaded by the
client's mod loader, not as server plugins.

The block lists up to eight files (more are only counted). At the first frame the client prints
`[p2sr] server plugin <file> wasn't loaded: the client keeps server plugins out` for each, and
shows one toast. `p2sr_status` has a `server plugins:` line: `blocked, none tried to load`,
`blocked N: <name> (<file>), …`, or `not blocked, <why>; a plugin that loads makes the run
unverified`.

Fails closed: with no signatures for the OS, no module load watch or no match, nothing is
written and the engine loads plugins as before. The engine bridge's detection
(`EngineBridge::server_plugins_loaded`, a module answering `ISERVERPLUGINCALLBACKS00x`) still
turns the run badge to "unverified plugins" in that case.

## Verified in game

Windows, `tests/game/plugin_block.ps1`, one hidden run: the game test profile (`-game` in
`%TEMP%\p2sr-test`, the game's first search path) gets an `addons/p2sr_test_plugin.vdf` through
`game_test.ps1 -ProfileFiles`, naming the game's own sample plugin `bin/serverplugin_empty`
(Valve's, shipped with Portal 2; its command is `empty_version`). The game folder isn't written.
The console log showed the client's line for that file, `server plugins: blocked 1:
serverplugin_empty (…)` in `p2sr_status`, `Unknown command "empty_version"`, no line from the
plugin, and no plugin reason on the run badge. The listed file proves LoadPlugins read the vdf
and reached the call; no run without the block was made.

Linux (#942), one hidden run of `tests/game/plugin_block.cfg` in WSL (Ubuntu 24.04, Xvfb,
Steam signed in, muted, `-ip 127.0.0.1`, no file transfers), Portal 2 build 27196539. Linux runs
have no test profile of their own yet (#868), so the run used a hand-made profile under `/tmp`
(a `gameinfo.txt` mounting the game's folders by absolute path) holding
`addons/p2sr_test_plugin.vdf`. Linux ships no `serverplugin_empty`, so the vdf named a test
plugin built for the run, whose constructor writes a marker file when the module is opened. The
game's console showed the client's line for that file and `server plugins: blocked 1:
p2sr_test_plugin (…)` in `p2sr_status`, the run badge had no plugin reason, and the marker was
never written: the module was never opened. The client was built with g++ 10 for that run (WSL
has no clang); CI builds and tests it with clang.

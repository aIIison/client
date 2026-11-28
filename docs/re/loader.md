# Game loader: how Portal 2 starts, on Windows and Linux

Task 0.7 (#18). Feeds the boot tasks #6 (Windows) and #19 (Linux). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2.exe` | `18b57b16d8cf8de731d91bff236bf84fbfe1e08c67169f582086dec0e100a8c8` | MSVC 2010 CRT (Ghidra library match) |
| Windows | `bin/launcher.dll` | `9aeb4f3b16f4020f2c5d6b48454db630e06a6f1f9287d870f91be765993f3d12` | |
| Windows | `bin/materialsystem.dll` | `b8f69f58a3c9b2021343d9e961fbbbdccf571f2c7fd59301e58dbea90953c449` | only for the `-vulkan` switch |
| Linux | `portal2.sh` | `4ced4319746eedf494b7fbd0ce2979fec6af68f314ed7ec04be81ef1bee80144` | text script, read directly |
| Linux | `portal2_linux` | `c07135ba6066deaa5a01de7d5398ae402faf71957d78faf7cb466a5b73643606` | present in the Windows install, **not analysed** (see below) |
| Linux | `bin/launcher.so`, `bin/engine.so`, … | — | not on this machine |

Evidence bundles: `research/rea/portal2_exe.evidence.json`, `research/rea/launcher_dll.evidence.json`,
`research/rea/materialsystem_dll.evidence.json`.

**Why `portal2_linux` wasn't analysed.** The Steam install on the analysis machine includes
`portal2.sh` and `portal2_linux`, but REA on this Windows host can't read a 32-bit ELF: its
Ghidra provider accepts PE only on Windows, and `inspect_binary_layout` supports x86-64 ELF only.
So every Linux binary claim below is unverified. Analyse it on a Linux host (Ghidra provider)
or with IDA configured for REA.

---

## Windows

### What `portal2.exe` does before `LauncherMain`

`portal2.exe` is a 350 KB stub. Its whole job is in one function (Ghidra `FUN_00401090`,
`0x401090`), which is `WinMain`: the MSVC CRT entry `___tmainCRTStartup` calls it with
`( 0x400000, 0, __wincmdln( ), nShowCmd )`, and it returns with `ret 0x10` (stdcall).

In order:

1. Reads `PATH` with `getenv`.
2. `GetModuleFileNameA( hInstance )`: the full path of `portal2.exe` itself. On failure it shows
   "Failed calling GetModuleFileName" and returns 0.
3. Cuts the file name off, giving the game root with no trailing slash (`FUN_00401000`; the path
   is passed in `EAX`).
4. `_putenv( "PATH=<root>\bin\;<old PATH>" )`. It changes the process environment only.
5. `LoadLibraryExA( "<root>\bin\launcher.dll", NULL, 8 )`. `8` is
   `LOAD_WITH_ALTERED_SEARCH_PATH`, so the DLLs `launcher.dll` imports (`tier0.dll`,
   `vstdlib.dll`, `steam_api.dll`) are searched first in `bin\`. On failure it formats
   `GetLastError` into "Failed to load the launcher DLL" and returns 0.
6. `GetProcAddress( launcher, "LauncherMain" )` and calls it with its own four `WinMain`
   arguments unchanged. The result is `WinMain`'s return value.

What it does **not** do: no `SetCurrentDirectory`, no `SetDllDirectory`, no argument parsing,
no change to the command line. The only imports touching this are `LoadLibraryExA`,
`GetCommandLineA` (used by the CRT only) and the CRT's environment functions.

- **Evidence:** `search_strings` `ev_aede3c6ea82e` (the four launcher strings), `xrefs`
  `ev_8652f0c2a534`, `procedure_pseudo_code` `ev_52246c4fe786` (WinMain), `procedure_assembly`
  `ev_33752fd6d782` (argument order, `ret 0x10`, `add esp, 0x10` after the call),
  `ev_dddd0033b718` (root from path), `ev_fddf925c1464` (CRT call site),
  `search_procedures` `ev_afdab1f39942` (imports).
- **Confidence:** observed. **Status:** verified (static, Windows).

### `LauncherMain` signature

- **Module:** `bin/launcher.dll`, export `LauncherMain` (ordinal 2), `0x10004cc0`, RVA `0x4cc0`.
- **Signature (C):**
  ```c
  int __cdecl LauncherMain( HINSTANCE instance, HINSTANCE prev_instance, LPSTR cmd_line, int show_cmd );
  ```
- **How found:** export table; then the call site in `portal2.exe`: four `push`es in
  `WinMain` argument order, `call eax`, then `add esp, 0x10`. The caller cleans the stack, so it
  is `__cdecl`, not `WINAPI`.
- **What it actually uses:** only `instance`. Its first call stores it in a global
  (`FUN_10009170`), which later goes into the engine's startup info (`FUN_10004a80`). The other
  three arguments are ignored. **The command line comes from `GetCommandLineA( )`**, which it
  hands to tier0's `CommandLine( )->CreateCmdLine`. Whatever we pass as `cmd_line` has no effect.
- **Return:** 0 on a normal exit, `-1` on early failures (hardware-key check, second instance).
- **Evidence:** `procedure_pseudo_code` `ev_cc7e315ab4cb` (LauncherMain), `ev_e88f29167b91`
  (stores `instance`), `ev_484571c27b7b` (passes it on), `ev_33752fd6d782` (call site).
- **Confidence:** observed. **Status:** verified (static, Windows).

### What `LauncherMain` derives from the process

These matter because `p2sr.exe` lives outside the game folder.

| What | How launcher.dll gets it | Override | Evidence |
|---|---|---|---|
| Command line | `GetCommandLineA( )` → tier0 `CommandLine( )` | none in launcher | `ev_cc7e315ab4cb` |
| Base dir (`DAT_10029fe0`) | `GetModuleFileNameA( GetModuleHandleA( NULL ) )`, file name cut off (`FUN_100024c0`) | `-basedir <path>` replaces it | `ev_49febe05031d` |
| Working directory | `_chdir( base dir )`, done inside `LauncherMain` after the priority switch | follows base dir | `ev_cc7e315ab4cb` |
| Module loads (`engine.dll`, `materialsystem.dll`, …) | tier1-style module loader `FUN_1000bc90`: if the name isn't absolute, try `<cwd>/bin/<name>`, else plain `LoadLibrary` search | follows cwd | `ev_125e0c6c638a` |
| `filesystem_stdio.dll` path | `FileSystem_GetExecutableDir` (`FUN_10001310`): `GetModuleFileNameA( GetModuleHandleA( NULL ) )`, cut, then append `\bin` unless the folder already ends in `bin` | **none** (only a tools mode with `-vproject`/`VProject`) | `ev_c0db4faa7d66`, `ev_4d5feb8c2e38`, `ev_ae3df13e764e` (`"bin"`) |

It also: loads Steam's `GameOverlayRenderer.dll` if it isn't loaded yet, starts Winsock, enforces
one instance (unless `-hijack` or `-textmode`), applies `-high` (and one more switch, not read, that sets idle priority), adds `-insecure` when
`-steam` is missing, and after the engine exits opens the "Relaunch URL" from
`HKCU\Software\Valve\Source` if set.

- **Confidence:** observed for each row. **Status:** verified (static, Windows). Whether a
  missing `filesystem_stdio.dll` is fatal at that point is `inferred` from the code path; confirm
  in #6.

### `-vulkan` is read by materialsystem

`CMaterialSystem`'s constructor (`materialsystem.dll`, `FUN_10018310`) picks the shader API from
tier0's command line, so `-vulkan` must be in the command line `GetCommandLineA` returns:

- `-noshaderapi` → `shaderapiempty`.
- Gamepad UI mode (`-gamepadui`, or the `SteamDeck` environment variable, unless
  `-nogamepadui`): Vulkan by default, `-dx9` for D3D9.
- Otherwise: `-vulkan` → `shaderapivk`, else `shaderapidx9`.

The index-to-module mapping (1 = dx9, 3 = vk, 4 = empty) is `inferred` from the string table
next to it (`shaderapidx9`, `shaderapivk`, `shaderapiempty`, `-vulkan`, `-dx9`, `-noshaderapi`);
the code that turns the index into a module name wasn't traced.

- **Evidence:** `search_strings` `ev_cdd4d847ee8d`, `procedure_pseudo_code` `ev_cf69941b987b`,
  `ev_788854d03627` (gamepad UI check), `read_bytes` `ev_9433c5213f63`.
- **Confidence:** observed (switches), inferred (index mapping). **Status:** verified (static,
  Windows).

### Consequences for `p2sr.exe` (task #6)

Steam runs `"<client>\p2sr.exe" "<game>\portal2.exe" <game args>`. Repeating what `portal2.exe`
does is easy: find `<game>` from the first argument, prepend `<game>\bin\` to `PATH`, and
`LoadLibraryExW( "<game>\bin\launcher.dll", NULL, LOAD_WITH_ALTERED_SEARCH_PATH )`. `SetDllDirectoryW( "<game>\bin" )`
is a harmless extra. None of this touches the game folder.

Three things don't come for free, because launcher.dll reads them from the process, not from
its arguments:

1. **The exe path.** Both the base dir and the `filesystem_stdio.dll` path come from
   `GetModuleFileNameA( NULL )`, which would name `p2sr.exe` in the client folder. Passing
   `-basedir "<game>"` fixes the base dir and working directory, but not
   `<client>\bin\filesystem_stdio.dll`. Other modules (tier0, engine, filesystem, steam_api)
   weren't checked for the same call; assume they do it too.
2. **The command line.** `GetCommandLineA` returns p2sr's own command line, which starts with
   `p2sr.exe "<game>\portal2.exe"`. The engine needs `"<game>\portal2.exe" <game args> -vulkan`
   (and possibly `-basedir`).
3. **`instance`.** Passing p2sr's own `HINSTANCE` is fine as far as launcher goes; the engine
   receives it as the app instance (icon, window class owner). Not checked further.

Options for 1 and 2, all in memory, all for #6 to choose and test:

- **(a) Hook `GetModuleFileNameA/W` and `GetCommandLineA/W` process-wide** (inline hook in
  kernelbase, installed by `p2sr.exe` before loading `launcher.dll`): `NULL` or the exe's module
  reports `<game>\portal2.exe`; the command line reports the rewritten one. Covers every module,
  uses only documented APIs, lives in `src/os/`.
- **(b) Rewrite the main module's loader entry** (`LDR_DATA_TABLE_ENTRY.FullDllName` /
  `BaseDllName` and `RTL_USER_PROCESS_PARAMETERS.ImagePathName`/`CommandLine` in the PEB).
  No hooks, but undocumented structures, and `GetCommandLineA` caches its ANSI copy at process
  start, so the command line still needs (a) or an IAT patch.
- **(c) Patch the imports per module** (`launcher.dll`'s IAT for `GetCommandLineA` and
  `GetModuleFileNameA`, then each module as it loads). Narrow, but every module that calls them
  needs it.

Recommendation: (a) for both, with `-basedir "<game>"` added to the rewritten command line as
a belt-and-braces. It is the only option that covers modules nobody has checked yet. This needs
the game to confirm (#6).

---

## Linux

### The start script, `portal2.sh`

Read directly (it is text). In order:

1. `GAMEROOT` = the script's own folder (`cd "${0%/*}" && pwd`).
2. On Linux: `export LD_LIBRARY_PATH="$GAMEROOT/bin/linux32:$LD_LIBRARY_PATH"`.
3. `GAMEEXE` defaults to `portal2_linux` (overridable from the environment).
4. `ulimit -n 2048`.
5. `cd "$GAMEROOT"`: the working directory is the game root.
6. Runs `${GAME_DEBUGGER} "$GAMEROOT/$GAMEEXE" "$@"` in a loop **while it exits with 42**
   (the engine's restart code), then exits with the game's status. `GAME_DEBUGGER=gdb` runs it
   under gdb.

Consequences: the environment, including `LD_PRELOAD`, is inherited by every restart, and the
script itself (bash) also gets `LD_PRELOAD`. A 32-bit preload in a 64-bit bash makes ld.so print
a "wrong ELF class" warning and skip it; harmless, but the core must also check that it is
inside `portal2_linux` (for example `/proc/self/exe`) before initialising.

- **Confidence:** observed. **Status:** verified (the script on this install; the Linux depot
  could ship a different one).

### `portal2_linux` and `launcher.so`

**Unverified: needs the Linux binaries.** Expected shape, from the Windows stub and the public
Source SDK 2013 launcher stub (not checked against Portal 2): `portal2_linux` `dlopen`s
`bin/launcher.so` relative to its own path or the working directory, looks up `LauncherMain`
and calls `int LauncherMain( int argc, char** argv )`. On Linux the command line would then come
from `argv`, not from a process-wide call, which would make the argument rewrite easier than on
Windows.

Checks that would confirm it (REA on a Linux host or with IDA):

1. `portal2_linux`: imports (`dlopen`, `dlsym`, `dlerror`), the strings near `launcher.so`, and
   the call through the `dlsym` result: number of arguments and who cleans the stack.
2. `bin/launcher.so`: the `LauncherMain` symbol (Linux modules keep symbols), its prototype in
   the decompile, and whether it reads `argv` or `/proc/self/cmdline`.
3. `launcher.so`: how it derives the base dir (`readlink( "/proc/self/exe" )`, `getcwd` or
   `-basedir`) and where it loads `filesystem_stdio.so` and `engine.so` from. This decides
   whether a wrapper outside the game folder needs the same tricks as on Windows.
4. `materialsystem.so`: the same `-vulkan` / gamepad UI switch as on Windows.

### `LD_PRELOAD` and the Steam Linux Runtime

**Unverified.** Nothing about the container can be checked from binaries on this machine. What
is known and what to test:

- With launch options `<client>/p2sr %command%`, Steam replaces `%command%` with the whole
  launch chain, which for a game running in the Steam Linux Runtime includes the runtime's entry
  point before `portal2.sh`. So `p2sr` would run **outside** the container and its environment
  is passed into it.
- The container tool (pressure-vessel) is designed to carry `LD_PRELOAD` across (Steam's own
  overlay is preloaded that way), but it rewrites preload paths so they resolve inside the
  container. A library under the user's home directory should be visible; one under a system
  path may not be.
- Whether Portal 2 runs in a container at all depends on the user's "compatibility tool"
  setting. By default it may run on the older LD_LIBRARY_PATH runtime with no container.

Test for #19, on a Linux machine: a 32-bit preload library that writes its PID, `/proc/self/exe`
and `getenv( "LD_PRELOAD" )` to a file in the user data folder, launched via `p2sr %command%`
(1) with no compatibility tool forced and (2) with "Steam Linux Runtime" forced. Pass: the file
shows `portal2_linux` with our library loaded before `launcher.so` in both. Fallback if it
fails: the plan's Windows-style approach, `dlopen` `launcher.so` from `p2sr` and call
`LauncherMain`.

---

## The client outside the game folder: summary

| | Windows (verified static) | Linux (unverified) |
|---|---|---|
| Working directory | `LauncherMain` sets it to the base dir; pass `-basedir "<game>"` or spoof the exe path | `portal2.sh` sets it to the game root; keep running the script |
| DLL / .so search path | `PATH` += `<game>\bin\`, `LOAD_WITH_ALTERED_SEARCH_PATH` for `launcher.dll`, cwd-relative `bin\` for the rest | `LD_LIBRARY_PATH` set by `portal2.sh`; `launcher.so` path to confirm |
| Exe path seen by the game | `p2sr.exe` unless spoofed; breaks the `filesystem_stdio.dll` path | `portal2_linux` (the wrapper `exec`s the real script), so no spoofing expected |
| Command line seen by the game | p2sr's own; must be rewritten (`GetCommandLineA`) to drop `p2sr.exe` and add `-vulkan` | append `-vulkan` to the `exec`'d arguments |

Nothing here writes to the game folder. Everything is process state: environment, working
directory, loader search path, and in-memory hooks.

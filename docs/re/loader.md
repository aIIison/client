# Game loader: how Portal 2 starts, on Windows and Linux

Task 0.7 (#18). Feeds the boot tasks #6 (Windows) and #19 (Linux). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2.exe` | `18b57b16d8cf8de731d91bff236bf84fbfe1e08c67169f582086dec0e100a8c8` | MSVC 2010 CRT (Ghidra library match) |
| Windows | `bin/launcher.dll` | `9aeb4f3b16f4020f2c5d6b48454db630e06a6f1f9287d870f91be765993f3d12` | |
| Windows | `bin/materialsystem.dll` | `b8f69f58a3c9b2021343d9e961fbbbdccf571f2c7fd59301e58dbea90953c449` | only for the `-vulkan` switch |
| Linux | `portal2.sh` | `4ced4319746eedf494b7fbd0ce2979fec6af68f314ed7ec04be81ef1bee80144` | text script, read directly |
| Linux | `portal2_linux` | `c07135ba6066deaa5a01de7d5398ae402faf71957d78faf7cb466a5b73643606` | analysed in #36 (IDA); the same file as in the Windows install |
| Linux | `bin/linux32/launcher.so` | `279807f46fe2c9cd62b1c1ff6c17118b9b81257f6aeb54874d89c74967c8757b` | from a native Linux Steam install (#36) |
| Linux | `bin/linux32/engine.so` | `3bdd4bf75ed7e03e7795dc0ad12128ad7549852b5f15053e9d54a164df74a199` | `DT_NEEDED` only |

Evidence bundles: `research/rea/portal2_exe.evidence.json`, `research/rea/launcher_dll.evidence.json`,
`research/rea/materialsystem_dll.evidence.json`.

**Why `portal2_linux` wasn't analysed.** The Steam install on the analysis machine includes
`portal2.sh` and `portal2_linux`, but REA on this Windows host can't read a 32-bit ELF: its
Ghidra provider accepts PE only on Windows, and `inspect_binary_layout` supports x86-64 ELF only.
Task 0.7b (#36) analysed the Linux binaries with IDA (idalib) instead, copied from a native
Linux Steam install; REA on Windows still can't open them.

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

### The executable's header

- **Module:** `portal2.exe` (Windows). n/a on Linux: a 32-bit process on a 64-bit kernel always
  gets the full 4 GB.
- **Function:** n/a, a PE header field. `IMAGE_FILE_HEADER.Characteristics` is `0x0122`:
  `IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_LARGE_ADDRESS_AWARE | IMAGE_FILE_32BIT_MACHINE`.
- **Used by:** `CMakeLists.txt`, the `p2sr` target links with `/LARGEADDRESSAWARE`.
- **Signature (Windows):** n/a. **Signature (Linux):** n/a.
- **How it was found:** a hidden test copy started through `p2sr.exe` with `-vulkan` exited
  with code 1 a few seconds into every map load, while `portal2.exe` with the same arguments
  loaded the map. Under a debugger the exit was an access violation (a write through a null
  pointer) inside the NVIDIA Vulkan driver, `nvoglv32.dll`, called from DXVK. It happened with
  the client's render hook turned off too. The header of `p2sr.exe` read `0x0102` (no
  large-address-aware bit) against `0x0122` for `portal2.exe`. The process takes its address
  space from its executable, so the game got 2 GB instead of 4, and the driver failed an
  allocation during the map load. With the bit set on a copy of `p2sr.exe`, the same map loaded.
- **Evidence:** the header bytes, read with a short script (offset `e_lfanew + 4 + 18`), and the
  test runs above. No REA bundle: nothing was disassembled.
- **Confidence:** observed. **Status:** verified (Windows, one NVIDIA GPU, `sp_a1_intro3`).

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

Task 0.7b (#36): verified statically with IDA (idalib) and GNU binutils, on binaries copied
from a native Linux Steam install (see [renderer.md](renderer.md#linux) for why not REA).
`portal2_linux` has the SHA-256 listed above.

**`portal2_linux` is a thin stub.** Its `main` (`0x2900`) is, in full:

```c
void* launcher = dlopen( "bin/linux32/launcher.so", RTLD_NOW );
if( !launcher ) { fprintf( stderr, "Failed to load the launcher (%s)\n", dlerror( ) ); return 0; }
LauncherMain_t entry = dlsym( launcher, "LauncherMain" );
if( !entry ) { fwrite( "Failed to load the launcher entry proc\n", ... ); return 0; }
return entry( argc, argv );
```

- `launcher.so` is opened by a path **relative to the working directory**, so the working
  directory must be the game root (`portal2.sh` makes it so).
- `LauncherMain` is `int LauncherMain( int argc, char** argv )`, cdecl, and gets `main`'s own
  `argc` and `argv` unchanged.

**What runs before `main`.**

1. `portal2_linux`'s dependencies are loaded and initialised first. Its `DT_NEEDED` list is
   `libmimalloc.so`, `libdl.so.2`, `libpthread.so.0`, `libc.so.6`, `ld-linux.so.2`, so
   **mimalloc replaces `malloc` for the whole process**: every module, ours included, that
   calls `malloc` without defining it gets mimalloc's.
2. Its own `.init_array` (at `0x1e4f0`, run by `__libc_csu_init`): `frame_dummy`,
   `set_fast_math` (GCC's `crtfastmath`: when the CPU has SSE it sets the MXCSR flush-to-zero
   and denormals-are-zero bits for the main thread) and libstdc++'s exception pool
   (`_GLOBAL__sub_I_eh_alloc.cc`).
3. `portal2_linux` also carries Valve's case-insensitive file layer statically
   (`pathmatch`, `__wrap_fopen`, `__wrap_open`, `__wrap_stat` and ~25 more `__wrap_*`
   functions). None of them is called from the stub itself.

By the dynamic loader's rules, a library in `LD_PRELOAD` is loaded before these dependencies
and its initialisers run before `portal2_linux`'s own `.init_array` (`inferred`, standard
glibc behaviour; nothing in the stub changes it).

**`LauncherMain` (`launcher.so`, `0x171c0`)**, in order:

1. Registers a logging listener, checks `Plat_VerifyHardwareKeyPrompt`.
2. `CommandLine( )->CreateCmdLine( argc, argv )` (vtable slot 1): the engine's command line is
   built from `argv`, **not** from `/proc/self/cmdline` (`launcher.so` has no `/proc/self`
   string). A wrapper that calls `LauncherMain` itself controls the command line completely.
3. The base directory is `-basedir` if given, otherwise empty, and `LauncherMain` calls `chdir`
   on it, so without `-basedir` the working directory stays what the caller set.
4. Command-line handling much like Windows: `-game portal2` becomes `portal2_sixense` when
   that folder exists, `-insecure` is added without `-steam`, `-textmode`, `-buildcubemaps`,
   `-leakcheck`; on a video restart it strips `-w`, `-h`, `-windowed`, `-fullscreen` and
   similar before looping.
5. After the engine exits, it reads `/tmp/hl2_relaunch` and runs `xdg-open` on its contents.

**Where the modules come from.** `FileSystem_GetExecutableDir` (`launcher.so`, `0x10de0`)
takes `dirname( argv[0] )` and appends `bin/linux32` (unless the path already ends in it);
`filesystem_stdio.so` is then loaded from there (`0x11960`, `"%s%cfilesystem_stdio.so"`). In
tools mode it uses the `VProject` environment variable instead. So on Linux **`argv[0]` plays
the role the exe path plays on Windows**: it must point into the game folder (for example
`<game>/portal2_linux`). `portal2.sh` passes `"$GAMEROOT/$GAMEEXE"`, an absolute path, so a
preload approach keeps this for free. `engine.so` and the other modules are loaded by bare name,
which the dynamic loader resolves through `LD_LIBRARY_PATH` (set by `portal2.sh` to
`bin/linux32`) and `launcher.so`'s `RUNPATH $ORIGIN` (`inferred` from `readelf -d` and glibc's
search order; the module table that names `engine.so` was not traced).

**Renderer and window.** `launcher.so` links `libtogl.so` and `libSDL2-2.0.so.0` and creates
the SDL window itself; the `-vulkan`, `-opengl` and gamepad UI switches it reads are in
[renderer.md](renderer.md#the-module-chain-1). It also reads `-nomousegrab`, useful for test
launches.

- **Confidence:** observed (decompiled `main`, `LauncherMain`, `FileSystem_GetExecutableDir`;
  `readelf` dynamic sections), inferred where marked. **Status:** verified (static, Linux
  binaries). Checks 1 to 4 of #18 are done; `materialsystem.so`'s switch is in renderer.md.

### `LD_PRELOAD` and Steam's container

- **Preloading:** `portal2_linux` runs no code of its own before `main` except the C runtime, mimalloc's initialisers and
  `set_fast_math` (#36), so a preloaded core initialises first. The core shouldn't assume glibc's allocator:
  `libmimalloc.so` provides `malloc` for the process.
- **What Steam starts:** with the launch options `<client>/p2sr %command%`, `%command%` is Steam's whole launch line. For
  Portal 2, with no compatibility tool chosen, it is

  ```
  steam-launch-wrapper -- reaper SteamLaunch AppId=620 --
  SteamLinuxRuntime_soldier/_v2-entry-point --verb=waitforexitandrun --
  SteamLinuxRuntime/scout-on-soldier-entry-point-v2 -- portal2.sh -game portal2 -steam
  ```

  So the game runs in a container (pressure-vessel) with the soldier runtime and the scout libraries on top. That is
  Steam's default for native games since autumn 2024; its switch `-compat-force-slr off` turns it off. The first `p2sr`
  runs outside of it and becomes this line.
- **Without `%command%`** (the applications menu, or `p2sr` as a non-Steam game) `p2sr` puts `portal2.sh` in front by
  itself and adds `-game portal2` (`add_linux_game`, #2009). Without a `-game` the engine ends with "Setup file
  'GameInfo.txt' doesn't exist in subdirectory 'hl2'" (`observed`, not traced in `launcher.so`); Windows needs none.
  `-steam` is left out on both. Seen in WSL (2026-12-26, `portal2.sh` unchanged): the menu entry's command and a
  non-Steam game in Steam, in and out of its container, all reach a level.
- **Outside of the container** the game uses the system's own 32-bit libraries. Where `libSDL2-2.0.so.0`,
  `libuuid.so.1` or `libpng12.so.0` is missing, it ends with "Unable to load module engine.so!" or
  `vguimatsurface.so`. Where only `libopenal.so.1` is missing, it runs without voice lines: `libMiles.so`, which
  `vaudio_miles.so` needs for every MP3, doesn't load, and each line ends in "Failed to load sound '…'. Can't create
  mixer." Seen on Ubuntu 26.04 (2026-12-28, `ldd` on every library in `bin/linux32`, and runs with and without it).
- **Steam's runtime outside of the container** (#2157): `SteamLinuxRuntime/steam-runtime/run.sh` starts a program with
  the runtime's libraries behind the system's own, so it only fills in what the system lacks. `p2sr` puts it in front of
  the game (`give_steam_runtime`) unless the command has a part of the runtime already or the start is inside of the
  container (`/run/pressure-vessel`). Without that tool in Steam the game has the system's libraries alone, which
  `p2sr`'s log says.
- **`p2sr` itself in that runtime** (#2137): the update that goes in under the startup film comes through a 32-bit
  libcurl, which a desktop system rarely has (Ubuntu 26.04 has only the 64-bit one). The runtime has
  `usr/lib/i386-linux-gnu/libcurl.so.4`, so without one `p2sr` starts itself again through `run.sh` (`start_over_with_libcurl`),
  which takes 0.05 s. `run.sh` sets `STEAM_RUNTIME` to its folder; that ends it after one try. Steam's container takes
  that folder out of `LD_LIBRARY_PATH` again (`_v2-entry-point`).
- **Requests at the same time** (#2013): the runtime's libcurl uses OpenSSL 1.0.1, which takes its locks from the program.
  The client set none, so requests on two threads at once broke the state of its random numbers, and the game crashed in
  its first second, in SHA-1 (`libcrypto.so.1.0.0+0x506e5`). `os/http_linux.cpp` sets them now (`lock_openssl`). Measured
  with that file in a small program that starts eight requests at once: 80 of 300 starts crashed before, none after.
- **Without Steam** (#2013) the game opens its window for 0.3 s and closes, with the reason only in its console log.
  `steam_api` reads the number of Steam's process from `~/.steam/steam.pid`, and so does `p2sr` before the start
  (`steam_was_closed`).
- **The runtime's own programs** (#2013): `run.sh` also puts its `usr/bin` in front of `PATH` and keeps the old one in
  `SYSTEM_PATH`. A zenity of GTK 2 is in there, which ends with 127 without the runtime's libraries, and a desktop
  program doesn't get those. So `run_desktop_program` and `xdg_open` look their programs up in `SYSTEM_PATH`
  (`find_desktop_program`).
- **In the container:** the processes, the network, `/tmp`, `/dev/shm`, the home folder and the environment are the
  host's, `LD_PRELOAD` included. The file system view (mount namespace) is its own.
- **A restart from the game** (`src/os/relaunch_linux.cpp`): the core starts `p2sr` again as a child of the game, so that
  one runs in the container. There the whole line fails with `bwrap: execvp true: No such file or directory`: the
  container's loader is a link into `/run/host/`, which a second container doesn't get. So in there `p2sr` runs only the
  part from `portal2.sh` on (`linux_game_part`, #1860); everything before it is running already. It still remembers the
  whole line, for the restart after.
- **What the game has open stays behind** (#1890): a program on Linux gets every open file of the one that starts it,
  unless the file is marked close-on-exec, and the game marks few of its own. Every restart handed about 55 more of them
  on: VPKs, logs, the recorded demo, sockets (counted in `/proc/<pid>/fdinfo`). The new game even got port 27016,
  because it held the old one's 27015 itself. Now everything from file 3 on is marked right before the new `p2sr` starts.
  Steam's launch wrapper does the same at the first start.
- **How `p2sr` knows:** `remember_boot` keeps the name of the first start's mount namespace (`/proc/self/ns/mnt`) in
  `P2SR_BOOT_MOUNTS`. A restart that has another one is inside a container that the launch line made. Without one the
  whole line runs again, so wrappers such as `gamescope --` stay. The container's own marks (`/run/pressure-vessel`,
  `/run/host/container-manager`) wouldn't be enough: Steam's client can run in such a container too
  (`pressure-vessel-wrap --for-steam-client`), and then the first start has them as well.
- **Evidence:** hidden runs with Steam itself in WSL (2026-12-24): a non-Steam entry for `portal2.sh` in this container,
  with the launch options `p2sr %command%`. Without the fix the old game quit and nothing of the launch was left. With it
  the new game was there within the same second, from the main menu and from a level, and Steam counted the game as
  running until the second one quit.
- **Read-only:** the container mounts the folder of every preloaded library read-only on top of the home folder. That is
  the client's folder, and by default the user data folder too. Left like that, nothing the client saves is kept, and no
  update can be installed (#1865).
- **Writable again:** `PRESSURE_VESSEL_FILESYSTEMS_RW` is the container's list of folders that can be written, with `:`
  between them. It wins over the read-only mount, and a folder in it that doesn't exist does no harm. `p2sr` adds the
  client's folder and the user data folder at its end (`keep_writable`), so what the player listed there stays.
- **Moving files:** each folder on that list is a mount of its own, so a `rename` into or out of one gives `EXDEV`. The
  client's moves stay inside one folder, or copy the file when the rename fails.
- **Evidence for the folders:** hidden runs of the same kind, with the client in its default folder. Without the list,
  none of the files in that folder could be written from the moment the game ran. With it, a changed setting, the log,
  the run history and the demos of two attempts were on the disk after the game. A restart from the game installed the
  update that was waiting, and the game came back with the new version.
- **Confidence:** `observed`. **Status:** `verified in game` on Linux (hidden, WSL, with Steam).
- **Risks:** Steam may put another tool into the line; what counts is only that `portal2.sh` or `portal2_linux` is named
  in it. A line without either runs whole.

---

## The client outside the game folder: summary

| | Windows (verified static) | Linux (verified static, #36) |
|---|---|---|
| Working directory | `LauncherMain` sets it to the base dir; pass `-basedir "<game>"` or spoof the exe path | `portal2.sh` sets it to the game root; keep running the script |
| DLL / .so search path | `PATH` += `<game>\bin\`, `LOAD_WITH_ALTERED_SEARCH_PATH` for `launcher.dll`, cwd-relative `bin\` for the rest | `launcher.so` from the cwd-relative `bin/linux32/launcher.so`; `filesystem_stdio.so` from `dirname( argv[0] )/bin/linux32`; the rest by name through `LD_LIBRARY_PATH` (set by `portal2.sh`) |
| Exe path seen by the game | `p2sr.exe` unless spoofed; breaks the `filesystem_stdio.dll` path | `argv[0]` decides the module folder; with `portal2.sh` it is `<game>/portal2_linux`, so no spoofing needed |
| Command line seen by the game | p2sr's own; must be rewritten (`GetCommandLineA`) to drop `p2sr.exe` and add `-vulkan` | `argv` as passed to `LauncherMain`; append `-vulkan` to the `exec`'d arguments |

Nothing here writes to the game folder. Everything is process state: environment, working
directory, loader search path, and in-memory hooks.

# Renderer: the `-vulkan` chain and the D3D9 device

Task 0.7 (#18). Feeds the render hook #7 and the boot tasks #6 and #19. Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/materialsystem.dll` | `b8f69f58a3c9b2021343d9e961fbbbdccf571f2c7fd59301e58dbea90953c449` | |
| Windows | `bin/shaderapivk.dll` | `90dfb4c5427074aa1f3c4c097aa5711d65323c601c28ede9f4cb25bd4400b868` | image base `0x10000000` |
| Windows | `bin/dxvk_d3d9.dll` as shipped by the game | `7bf7c95d81ff33b951ff985037401ff5a792474f1e3b9c5d2f521affb92b9073` | on this machine kept as `dxvk_d3d9.dll.p2boost-original` |
| Windows | `bin/dxvk_d3d9.dll` installed by p2boost | `44a2e749694128710cce3a545c954bd9d986dd6a8ea61bb08d931c2ef0190488` | official DXVK 3.0.2 x86 (the hash p2boost accepts) |
| Windows | `bin/engine.dll`, build 27196539 | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | [quitting](#quitting-who-ends-the-device) |
| Windows | `bin/launcher.dll`, build 27196539 | `f3c8ef5b713bdc096c788c2987c07418712aa0c601009540f1c13c16952fbce0` | quitting |
| Linux | `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` | quitting |
| Linux | `bin/linux32/shaderapivk.so` | `3c498c16a452e834f112bf8de8143443284c041b3bc282b6164a89be3e300a0d` | imports named, internal functions not; has `TEXTREL` |
| Linux | `bin/linux32/libdxvk_d3d9.so` | `4e85ee635c0cfe804d6e33ba3c2768efae2637c6d54120799c0bd591cd078945` | stripped; DXVK-native, the game's log says `DXVK: v2.0` |
| Linux | `bin/linux32/materialsystem.so` | `b3926e4624570baccb87e6cf8eae2971c030a666f965a32bf4e3fec086a18458` | only for the `-vulkan` switch |
| Linux | `bin/linux32/launcher.so` | `279807f46fe2c9cd62b1c1ff6c17118b9b81257f6aeb54874d89c74967c8757b` | window creation |

In build 27196539, `materialsystem.dll` and `shaderapivk.dll` have other hashes but the same code.

The game folder has no `vulkan-1.dll` (checked: install root and `bin/`), so the Vulkan loader
comes from Windows (`SysWOW64` for this 32-bit process; inferred, standard loader search).

Evidence bundles: `research/rea/shaderapivk_dll.evidence.json`,
`research/rea/shaderapivk_dll_present.evidence.json`, `research/rea/dxvk_d3d9_stock.evidence.json`,
`research/rea/dxvk_d3d9_p2boost.evidence.json`, `research/rea/materialsystem_dll.evidence.json`.

---

## Windows

### The module chain

```
materialsystem.dll  -vulkan  ->  shaderapivk.dll  --D3D9 API-->  dxvk_d3d9.dll  -->  vulkan-1.dll (system)
```

1. **materialsystem picks the shader API.** With `-vulkan` (or gamepad UI mode without `-dx9`)
   it selects `shaderapivk`, otherwise `shaderapidx9`. Details in [loader.md](loader.md#-vulkan-is-read-by-materialsystem).
2. **shaderapivk talks only D3D9 to DXVK.** Its one import from DXVK is
   `DXVK_D3D9.DLL!Direct3DCreate9`, a static import by bare module name. It imports nothing from
   Vulkan and contains no `vk*` names or `vulkan` strings. (`search_procedures`
   `ev_7ccc267bd028`, `search_strings` `ev_e8f925467c94`.)
3. **The shipped DXVK links Vulkan statically.** It imports `VULKAN-1.DLL!vkGetInstanceProcAddr`
   and exports `Direct3DCreate9` and `Direct3DCreate9Ex` (`ev_70ec5ca02e75`, strings
   `ev_24d4ca4f5617`). It calls itself `native-1.9.1a-4-g37690dde+`, in the file (`0x215c86`) and in its log: a build
   of August 2021.
4. **p2boost's DXVK 3.0.2 differs.** It has no static Vulkan import; it loads `vulkan-1.dll`
   with `LoadLibraryA` ("Failed to load vulkan-1 library."), and also exports
   `Direct3DCreate9On12` / `Direct3DCreate9On12Ex` (`ev_2931a5a91cdb`, `ev_8f0c7b2fba9b`). The
   game's own `portal2_d3d9.log` on this machine says `DXVK: v3.0.2` because that is the build
   currently installed.

Both DXVK builds export the same `Direct3DCreate9` that shaderapivk imports, so the module
check in `platform/` should accept the chain by module name and exports, not by DXVK's hash.

- **Confidence:** observed (imports, exports, strings). **Status:** verified (static, Windows).

### Where the D3D9 device is created

All in `shaderapivk.dll`. Names are ours.

| Step | Function | What it does | Evidence |
|---|---|---|---|
| Create D3D9 | `FUN_10021b40` (RVA `0x21b40`) | `Direct3DCreate9( 32 )` (`D3D_SDK_VERSION`), stores the `IDirect3D9*` at `this+0x30`; "Failed to create D3D9!" on null | `ev_752c2ae60fb2` |
| Device init | `FUN_10023260` (RVA `0x23260`) | `IDirect3D9::GetDeviceCaps` (slot 14), picks behaviour flags, calls the create helper, then stores the device in the global `0x100da5d8` | `ev_0b6b52a40923` |
| Create helper | `FUN_10023150` (RVA `0x23150`) | `IDirect3D9::CreateDevice` (slot 16, `+0x40`) with `D3DDEVTYPE_HAL`, the focus window and the present parameters at `this+0x2c`; on failure sleeps 1 s and retries, then retries once more with changed present parameters | `ev_96d26cb6ea6a` |
| Release | unnamed code at `0x100227e0` (Ghidra made no function there) | `IDirect3DDevice9::Release` (slot 2) on the global, then writes 0 to it | `read_bytes` `ev_198cd192d979` |
| Constructor | `FUN_10022100` | sets the global to 0 | `ev_a3995ed5cba8` |

So there is exactly **one device global**, `0x100da5d8` (RVA `0xda5d8`, in `.data`). Three
instructions write it: `0x10022191` in the constructor (stores `ebx`, which is 0 there),
`0x10023357` in device init (stores the new device), and `0x100227f4` in the release path
(stores 0). The address appears about 430 times in the file; nearly all are reads
(`xrefs` `ev_116debfe1e97`). The writes were found with a byte scan for store opcodes followed
by the address, then each was checked in REA.

- **Confidence:** observed. **Status:** verified (static, Windows). Whether any in-game action
  (video mode change, alt-tab, `mat_` commands) runs the release-and-create path again instead
  of `Reset` is not known: confirm in the game for #7.

### Present, Reset and the calling convention

| Call | Slot | Where | Evidence |
|---|---|---|---|
| `IDirect3DDevice9::Present` | 17 (`+0x44`) | `FUN_10024840` (the shader device's present), twice: full window, or with source and destination rects for a separate view window | `ev_af5161e990ad`, assembly `ev_03c2f7fced14` |
| `BeginScene` / `EndScene` | 41 / 42 (`+0xa4` / `+0xa8`) | same function: `EndScene` before Present, `BeginScene` after | same |
| `IDirect3DDevice9::Reset` | 16 (`+0x40`) | `FUN_100244f0` ("ResizeWindow: Reset failed"), and `FUN_10024590` (device-lost recovery, called from present) | `ev_34184c3a0313` |

- **Calling convention:** COM `__stdcall`. The caller pushes the arguments right to left and the
  device (`this`) last, calls through the vtable, and doesn't clean the stack (no `add esp`
  after `call edx` at `0x10024928` and `call eax` at `0x1002498c`). Hooks use
  `HRESULT __stdcall Present( IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA* )`,
  exactly as p2boost does.
- **Return codes handled:** `D3DERR_DRIVERINTERNALERROR` (`0x88760827`) is a fatal "Internal
  driver error at Present"; `D3DERR_DEVICELOST` (`0x88760868`) sets a flag that triggers the
  reset path.
- **Present is skipped while the window is minimised** (`IsIconic`), and the function checks
  `ThreadInMainThread( )`, so with queued rendering (`mat_queue_mode`) Present likely runs on the
  material system's render thread, not the main thread. This is `inferred`; confirm in the game.
  A UI drawn from the Present hook must not touch main-thread state without synchronisation.
- **Reset keeps the device pointer.** `Reset` is called on the same device; the global isn't
  rewritten. Resources the UI creates in `D3DPOOL_DEFAULT` must be released before `Reset` and
  recreated after, which is why p2boost hooks both.
- **DXVK hooks the game's window handler in exclusive fullscreen (#1220).** DXVK's d3d9 (public
  source, `src/d3d9/d3d9_window.cpp` and `d3d9_swapchain.cpp`, v3.0.2) subclasses the focus
  window (`GWLP_WNDPROC`) in `EnterFullscreenMode`: at device creation when `Windowed` is false
  and at every `Reset` into fullscreen. `LeaveFullscreenMode` (a `Reset` back to a window) puts
  the saved handler back **only if DXVK's is still first**, and drops its record either way. A
  handler left in the chain without its record calls `DefWindowProc`, so with the UI's input
  subclass above it every message after the switch skips the game's and the input system's
  handlers: no keys, no Alt+F4, the cursor clip never released. The next switch into
  fullscreen hooks above the UI's subclass, whose saved handler is DXVK's own: an endless loop.
  So the Reset hook takes the UI's subclass out before the original `Reset` and puts it back
  first after (`os::suspend_window_input`, `os::resume_window_input`). No signature involved.

- **Confidence:** observed (slots, convention, codes), inferred (thread). **Status:** verified
  (static, Windows).

### `d3d_device`

- **Declared in:** `src/source_sdk/shaderapi/shader_device.h`.
- **Module:** `shaderapivk.dll` (Windows). Linux: `shaderapivk.so`, see [`d3d_device` on Linux](#d3d_device-on-linux).
- **Function:** shader device init (`FUN_10023260`, `0x10023260`, RVA `0x23260`), right after
  the device is created.
- **Used by:** `src/engine/portal2_context.cpp: find_dxvk_device`, seeded from p2boost in PR #30.
- **Signature (Windows):** `1D ? ? ? ? E8 ? ? ? ? 8B 55 08`,
  the global's address at 1. It matches at `0x10023358`; from `0x10023348` the code reads:
  ```
  53                push ebx              ; the new device
  8B CE             mov  ecx, esi
  E8 A0 FD FF FF    call 0x100230f0       ; takes the device (post-create setup)
  68 E1 0D 74 5E    push 0x5e740de1       ; a marker passed to FUN_10021190
  8B CE             mov  ecx, esi
  89 1D D8 A5 0D 10 mov  [0x100da5d8], ebx ; the match starts at its `1D`
  E8 2E DE FF FF    call FUN_10021190
  8B 55 08          mov  edx, [ebp+8]
  ```
  The operand is `0x100da5d8` (relocated at load). `find_dxvk_device` reads that pointer, then
  reads the device from it: two dereferences.
- **Signature (Linux):** see [`d3d_device` on Linux](#d3d_device-on-linux).
- **Matches:** exactly 1 in the analysed `shaderapivk.dll` (whole file, every section). Counted
  with a byte scan of the copy, then the hit was checked in REA. The same scan finds p2boost's
  `viewport_commit_skip` once, at `0x100127b7`.
- **How found:** from the `Direct3DCreate9` import to its caller, from the `IDirect3D9*` stored
  there to the `CreateDevice` call (slot 16), from the create helper to its caller
  `FUN_10023260`, which stores the result in `0x100da5d8`.
- **Evidence:** `read_bytes` `ev_4245590c8e89`, `procedure_pseudo_code` `ev_0b6b52a40923` and
  `ev_96d26cb6ea6a`, `xrefs` `ev_116debfe1e97`, `resolve_containing_procedure`
  `ev_84f214272c8e`.
- **Confidence:** observed. **Status:** verified (static, Windows). Not yet seen in the game by
  this project; p2boost finds the same global in its released builds, with a longer signature
  around the same store.
- **Risks:** the global is 0 until the shader device initialises and after it shuts down, so
  `find_dxvk_device` returns `nullptr` before the engine has created the window, which is
  exactly when our core starts. Callers must treat `nullptr` as "not yet", not as failure, and
  read it again later. A game update that changes the store or the two instructions after it breaks
  the pattern; the feature then stays off.

### Getting the device reliably when the core loads before the engine

p2boost loads as a plugin after the engine is up, so reading the global once is enough there.
Our core loads before `launcher.dll`, so at install time the device doesn't exist. Two ways,
best first:

1. **Catch it at creation, using only the public D3D9 ABI.** Watch for `shaderapivk.dll` loading
   (`LdrRegisterDllNotification`, in `src/os/`). When it loads, before its code runs, patch its
   import of `DXVK_D3D9.DLL!Direct3DCreate9` to our wrapper. The wrapper calls the real one and
   hooks the returned `IDirect3D9`'s `CreateDevice` (slot 16). Our `CreateDevice` calls the real
   one and receives the device, then hooks Present (17) and Reset (16) on its vtable. No game
   signature is needed, it works with either DXVK build, and the first frame is covered.
2. **Read the `d3d_device` global** at an engine event that comes after device creation (the
   engine's first frame, or map load). Use it as a cross-check of (1) and as the fallback if the
   module notification arrives too late.

Both stay inside `platform/` (AGENTS.md: only `engine/`, `platform/`, `fixes/`, `frontend/` hook).

### Loading a different DXVK without touching the game folder

Because shaderapivk imports `DXVK_D3D9.DLL` by bare name, the Windows loader resolves it
against modules already loaded under that name. When `<client>\dxvk\dxvk_d3d9.dll` is loaded by
full path before the engine loads shaderapivk, that copy is used and `bin\dxvk_d3d9.dll` is never
loaded. This is how *Newer DXVK* (#383, `newer_dxvk`) works without replacing the game's file:
the core loads the copy while `p2sr.exe` starts it, before `launcher.dll`.

- **Evidence:** `tests/game/newer_dxvk.ps1` on Windows (2026-12-01), two hidden runs through an
  installed client. With the row on, the boot log's module list shows exactly one
  `dxvk_d3d9.dll`, `<client>\dxvk\dxvk_d3d9.dll`, loaded right after `p2sr_core.dll`; the game
  reached the main menu and a chamber, and DXVK's log in the run's `logs/` says `DXVK: v3.0.2`.
  With it off, the only one is `bin\DXVK_D3D9.DLL`, loaded by the engine. The 202 files in `bin\`
  hashed the same before and after. (On that machine `bin\dxvk_d3d9.dll` was already p2boost's
  3.0.2, see the table above, so the paths and not the version tell the runs apart.)
- **Confidence:** observed. **Status:** verified (Windows, in the game). Linux: below.

### The bundled DXVK-native (Linux, #389)

The same idea on Linux. `shaderapivk.so` names `libdxvk_d3d9.so` in `DT_NEEDED`, and glibc's
loader gives a needed name an object that is already loaded when the name is that object's
SONAME. The core loads `<client>/dxvk/libdxvk_d3d9.so` by full path while the boot binary starts
the game, before `launcher.so`, so `bin/linux32/libdxvk_d3d9.so` is never loaded.

- **The SONAME.** The game's own library's SONAME is `libdxvk_d3d9.so` (`readelf -d`). The
  release's 3.0.2 build says `libdxvk_d3d9.so.0`, which the loader wouldn't match: the game would
  load its own beside ours. `scripts/lib/dxvk.ps1` rewrites the one `\0libdxvk_d3d9.so.0\0` in
  the dynamic string table to `\0libdxvk_d3d9.so\0\0\0`, so nothing moves
  (THIRD_PARTY_NOTICES.md lists it as altered).
- **The window system.** The game's 2.0 build needs `libSDL2-2.0.so.0` and uses SDL2 by itself
  (its log says `SDL2 WSI`). 3.0.2 needs no SDL and picks a window system at run time from
  `DXVK_WSI_DRIVER`: without it the library threw `dxvk::DxvkError`, uncaught, right after
  `DXVK: v3.0.2`, and the game ended. The core sets `DXVK_WSI_DRIVER=SDL2` before it loads the
  copy, unless whoever started the game set it (`os::dxvk_environment_name`, through
  `os::set_environment_default`); the log then says `Platform WSI` and the game renders.
- **Evidence:** a hidden Linux copy under WSL (virtual X display, `-ip 127.0.0.1`, no sound,
  2026-12-02), loading `sp_a1_intro1`.
  - With `dxvk/libdxvk_d3d9.so` in the client folder, the game's output says `DXVK: v3.0.2`,
    and `p2sr_status` shows `newer_dxvk 1 active`.
  - Without it, the output says `DXVK: v2.0` and `SDL2 WSI` (the game's own), and `p2sr_status`
    shows the row off with "`dxvk/libdxvk_d3d9.so` is missing from the client folder".
  - The files in `bin/linux32` hashed the same before and after both runs.
- **Confidence:** observed. **Status:** verified (Linux, in the game, software-rendered).

---

## Linux

Task 0.7b (#36). Analysed statically on Windows with **IDA (idalib) and GNU binutils in WSL**,
not REA: REA on this Windows host still accepts PE files only (`open_binary` succeeded, then
every analysis call returned `provider_unavailable`: "Windows Ghidra P0 accepts PE targets
only", no Hopper on Windows, REA's IDA provider not configured). The check list in #18 allowed
"REA on a Linux host, or IDA". The binaries were copied out of a native Linux Steam install of
Portal 2 (inside WSL); `portal2_linux` has the same SHA-256 as the copy listed in
[loader.md](loader.md#binaries), so it is the same build. No game was run for this task; the
DXVK log quoted below was written by an earlier run on that install.

### The module chain

```
launcher.so        -vulkan  ->  SDL window with SDL_WINDOW_VULKAN
materialsystem.so  -vulkan  ->  shaderapivk.so  --D3D9 API-->  libdxvk_d3d9.so  --dlopen-->  libvulkan.so.1
```

1. **The launcher creates a Vulkan window.** `launcher.so` (`0x37ba0`, the game window
   creation) calls `SDL_CreateWindow` with flags `0x10000008` (`SDL_WINDOW_VULKAN |
   SDL_WINDOW_SHOWN`) in Vulkan mode and `0xA` (OpenGL) otherwise, and creates a GL context only
   in OpenGL mode. At start-up (`0x38240`) it skips `SDL_GL_LoadLibrary` in Vulkan mode.
2. **materialsystem picks the shader API** (`materialsystem.so`, `0x498c0`): `-noshaderapi`
   gives `shaderapiempty`; otherwise, in gamepad UI mode, `shaderapivk` unless `-opengl`;
   otherwise `shaderapivk` with `-vulkan` and `shaderapidx9` without. The choice (3 = vk,
   2 = dx9, 4 = empty) is stored at `this+0x2b88` and mapped to the module name at `0x45620`.
   On Linux `shaderapidx9.so` is the OpenGL path through `libtogl.so`.
3. **Gamepad UI mode makes Vulkan the default.** `launcher.so` (`0x1fe10`) and
   `materialsystem.so` (`0xad3f0`) decide it the same way: `-nogamepadui` turns it off,
   `-gamepadui` on, and otherwise it is on when the environment variable `SteamDeck` is a
   non-zero number. Windows has the same switch with `-dx9` in place of `-opengl`.
4. **shaderapivk talks only D3D9 to DXVK.** `shaderapivk.so` lists `libdxvk_d3d9.so` in
   `DT_NEEDED` (a link-time dependency, not a `dlopen`) and imports exactly one symbol from it,
   `Direct3DCreate9`. It has no Vulkan dependency.
5. **DXVK-native loads Vulkan itself.** `libdxvk_d3d9.so` (`SONAME libdxvk_d3d9.so`) needs only
   libc, libdl, libm, libpthread and `libSDL2-2.0.so.0`. It contains the names `libvulkan.so.1`,
   `libvulkan.so` and `vkGetInstanceProcAddr`, so it opens the Vulkan loader at run time, and it
   uses SDL2 for the surface (`SDL_Vulkan_CreateSurface`). Exports: `Direct3DCreate9`,
   `Direct3DCreate9Ex`, `Direct3DShaderValidatorCreate9`,
   `Direct3D9EnableMaximizedWindowedModeShim`, `Direct3D9ForceHybridEnumeration`,
   `DXVK_RegisterAnnotation`, `DXVK_UnRegisterAnnotation`.
6. **Seen at run time** (`portal2_linux_d3d9.log` from an earlier run on this install, not a run
   for this task): `Game: portal2_linux`, `DXVK: v2.0`, "Built-in extension providers: SDL2
   WSI", instance extension `VK_KHR_xlib_surface`, device `llvmpipe` (WSL has no GPU Vulkan
   driver). So the chain above is the one the game uses.

All of these modules live in `bin/linux32/`, not `bin/`.

- **Confidence:** observed (dynamic sections, imports, exports, strings, disassembly).
  **Status:** verified (static, Linux binaries).

### Where the D3D9 device is created

All in `shaderapivk.so`, the same steps as on Windows. Names are ours.

| Step | Address | What it does |
|---|---|---|
| Create D3D9 | `0x56920` (vtable entry at `0xcf400`) | `Direct3DCreate9( 32 )`, stores the `IDirect3D9*` at `this+0x30`; "Failed to create D3D9!" on null |
| Device init | `0x54f90` | `IDirect3D9::GetDeviceCaps` (slot 14, `+0x38`), the create helper, then stores the device in the global `0x11aff8` at `0x550fd` |
| Create helper | `0x54e60` | `IDirect3D9::CreateDevice` (slot 16, `+0x40`); sleeps 1 s and retries, then retries with changed present parameters ("Failed to create %s device!") |
| Present | `0x56380` | `EndScene` (`+0xa8`), then `IDirect3DDevice9::Present` (slot 17, `+0x44`) at `0x565fb` (with rects) or `0x56688` (full window), then `BeginScene` (`+0xa4`); checks `ThreadInMainThread` as on Windows |
| Device lost | `0x55b80` | `TestCooperativeLevel` (slot 3, `+0x0c`); handles `D3DERR_DEVICELOST` (`0x88760868`) and `D3DERR_DEVICENOTRESET` (`0x88760869`) |
| Reset | `0x55740` | `IDirect3DDevice9::Reset` (slot 16, `+0x40`) on the global; "ResizeWindow: Reset failed" |

There is one device global, `0x11aff8` (in `.data`).

### Calling convention of the D3D9 methods

**cdecl, with `this` as the first stack argument.** Not stdcall. Both sides agree:

- **Callers in `shaderapivk.so` clean the stack.** Every call through the device or
  `IDirect3D9` vtable is followed by `add esp`. `Reset` in `0x55740`:
  ```
  mov  eax, ds:dword_11AFF8   ; the device
  mov  edx, [eax]
  push esi                    ; D3DPRESENT_PARAMETERS*
  push eax                    ; this
  call dword ptr [edx+40h]    ; IDirect3DDevice9::Reset
  add  esp, 10h               ; the caller cleans
  ```
  `Present` at `0x56688`: four pushes and one pre-stored argument, `call [edx+44h]`,
  `add esp, 20h`.
- **DXVK's implementations return with a plain `ret`.** The `D3D9DeviceEx` vtable in
  `libdxvk_d3d9.so` was found from its RTTI: type name `N4dxvk12D3D9DeviceExE` at `0x258a10`,
  typeinfo `0x34be10`, vtable address point `0x34c1ec`, `offset_to_top` 0 (the primary vtable).
  Slot 17 (`0x66320`) takes five arguments and forwards them, plus a 0 flags argument, to
  `PresentEx` (`0x662e0`), then `retn`. Slot 16 (`0x61c70`) takes `this` and the present
  parameters and ends with `retn`. The slot numbers match Windows (Present 17, Reset 16).

So on Linux the hooks are `HRESULT Present( IDirect3DDevice9*, const RECT*, const RECT*, HWND,
const RGNDATA* )` with no calling-convention attribute, which is what `__stdcall` already
means in the Linux build. The inference in #18 from the vendored DXVK-native headers
holds for the game's own, older (v2.0) build.

- **Confidence:** observed. **Status:** verified (static, Linux binaries).

### `d3d_device` on Linux

- **Module:** `shaderapivk.so`.
- **Function:** device init (`0x54f90`), right after the device is created: the same place as
  the Windows signature.
- **Signature (Linux):** `2D ? ? ? ? 68 E1 0D 74 5E`,
  the global's address at 1. It matches at `0x550fe`; from `0x550fa` the code reads:
  ```
  83 EC 08              sub  esp, 8
  89 2D F8 AF 11 00     mov  [0x11aff8], ebp    ; the new device; the match starts at its `2D`
  68 E1 0D 74 5E        push 0x5e740de1         ; the marker the Windows code pushes too
  53                    push ebx
  E8 ...                call 0x51be0
  ```
  The operand at offset 1 carries an `R_386_RELATIVE` relocation (`readelf -r`:
  `000550ff R_386_RELATIVE`) and the module has `TEXTREL`, so in memory those four bytes are the
  global's absolute address, as on Windows, and `find_dxvk_device` can read it the same way.
- **Matches:** exactly 1 in the whole file (IDA `find_bytes`); the marker push alone is also
  unique.
- **How found:** from the `Direct3DCreate9` import to its caller, to the `CreateDevice` helper
  (`IDirect3D9` slot 16), to its caller `0x54f90`, which stores the result in `0x11aff8`.
- **Declared in:** `src/source_sdk/shaderapi/shader_device.h`, `d3d_device`.
- **Confidence:** observed. **Status:** verified (static, Linux binaries). Not yet seen in the
  game by this project.
- **Risks:** as on Windows, the global is 0 until the shader device initialises.

### What this means for #7 and #19

- One D3D9 render backend serves both OSes; only the calling convention of the hooks differs, and
  `__stdcall` covers both, as it is nothing in the Linux build.
- The Windows plan to catch the device at creation (patch the `Direct3DCreate9` import when
  shaderapivk loads) has a Linux equivalent: `shaderapivk.so` reaches `Direct3DCreate9` through
  its GOT, bound to `libdxvk_d3d9.so`, so a preloaded library can either define
  `Direct3DCreate9` itself (the global lookup finds the preload first) or patch that GOT entry
  after `shaderapivk.so` loads. `inferred` from ELF symbol resolution rules; confirm in the game.
- Test launches can pass `-nomousegrab` (read by `launcher.so`) so the game never grabs the
  cursor.

---

## Quitting: who ends the device

Every D3D9 object holds a reference on its device, so the device ends with the last of them, on the thread that lets go
of it. The game gets there in this order (#1930; the addresses are those of build 27196539):

1. The engine's `Host_Shutdown` (`engine.dll` `0x101993c0`, `engine.so` `0x484200`) writes the config and disconnects.
   `Host_Disconnect` (`0x1019a700`, `0x488f50`) calls `IMaterialSystem::AllowThreading( false )`, which waits for the
   render thread's last frame, and nothing lets that thread work again.
2. `Host_Shutdown` runs `ClientDLL_Shutdown`. The client's hook there tells its features that the game quits
   (`client_shutdown`).
3. After the rest of `Host_Shutdown` (the engine's menus, the sound, the models) the engine destroys the window
   (`engine.dll` `0x101fdc10`; `engine.so` `0x57d610`, which calls `launcher.so` `0x370c0`).
4. The launcher shuts the game's systems down (`launcher.dll` `0x100086d0`). In the material system's part
   (`materialsystem.dll` `0x1000fee0`) shaderapivk lets go of the device (`shaderapivk.dll` `0x100227e0`).
5. On Linux SDL closes its connection to the X server (`launcher.so` `0x36a20`), and the game's `main` returns. Only then
   does the client itself stop (`stop_core`).

What the client still held after step 4 used to end the device after step 5. Each system has its own reason why that is
wrong, and the client does what each needs in step 2 (`GamePart::leave_device`). The render thread has stopped by then:
no D3D9 call may run beside another ([loading_thread.md](loading_thread.md#the-device-is-not-multithreaded)).

- **Linux: the device has to end before the connection to the X server closes.** After that, the driver closes a swap
  chain whose connection is gone: 2 of 12 hidden quits from the menu crashed in libxcb, called by Mesa through DXVK. So
  the client keeps nothing there, and step 4 ends the device, from the menu and from a level.
- **Windows: the device mustn't end at all while its pipelines are being built.** After every start DXVK's threads build
  what its state cache names: about a minute for the 14,845 entries on this PC, longer with fewer cores. DXVK before
  1.9.3 destroys its pipelines first and stops those threads after that
  ([its fix](https://github.com/doitsujin/dxvk/commit/3e64e1b3f5)), and the game's `dxvk_d3d9.dll` is 1.9.1. The threads
  then work with freed memory, and one of them crashes, in the driver (`nvoglv32.dll` `+0xbdd62b`, version 32.0.15.9649)
  or in DXVK. A hidden game can stay for good after that: the thread waits at Windows' error box, and the others spin on
  its lock. Right after the start, 2 of 22 quits ended like that, and 6 of 8 on two cores. So the client takes one
  reference on the device and never gives it back; with it, all of 40 were whole.
  - That is what the game does itself after a level: after `sp_a1_intro3` it leaves 1758 references of its own, with the
    client's safe mode as without it. Only a quit from the menu ended the device.
  - The process's end stops the threads and takes the device along. DXVK stays loaded until then
    (`D3d9RenderInterface::set_device` holds a reference on the module).
  - Only a client that draws through the game's own DXVK was hit: with *Newer DXVK* off, or without its file, as in a
    development build. The client's 3.0.2 has the fix. The device is kept with both, as it costs nothing: with either
    DXVK the hidden game was gone 0.1 to 0.4 s after the client's last line, with the device kept as without.

---

## Recommendation for #7

**Use D3D9 through DXVK on both OSes: hook `IDirect3DDevice9::Present` and `Reset`, and write a
small RmlUi render interface on D3D9.** Fall back to `vkQueuePresentKHR` plus RmlUi's Vulkan
renderer only if the game ever stops using the D3D9 interface; on Linux it does use it (#36).

Why:

- **It is the game's own interface to the renderer.** On Windows shaderapivk sees nothing but
  D3D9; the device, its vtable slots and the calling convention are all public and stable, and
  verified above. Vulkan is hidden inside DXVK.
- **It survives DXVK changes.** The stock DXVK and p2boost's 3.0.2 differ in how they load
  Vulkan, but both export the same `Direct3DCreate9`. A Vulkan-level hook would depend on DXVK's
  internals: which `VkDevice` and queue it uses, its own submit thread, and swapchain
  recreation.
- **It is proven.** p2boost draws its gamma pass through the same Present and Reset hooks on
  the same device.
- **It is simpler to draw correctly.** D3D9 state blocks (`CreateStateBlock`) save and restore the
  game's state around our draw. A Vulkan overlay must insert its own render pass, image layout
  transitions and synchronisation into DXVK's present.

Costs to plan for in #7:

- RmlUi has no D3D9 backend upstream, so #7 writes one (textures, vertex and index buffers,
  scissor, transform). It is small.
- The Present hook may run on the render thread (see above); UI data must be handed over without
  locks on the frame path, for example double-buffered.
- The Linux calling convention is cdecl (verified in #36, see
  [above](#calling-convention-of-the-d3d9-methods)): only the hook prototypes differ, as
  `__stdcall` is nothing in the Linux build; the backend stays the same.

This recommendation is a design choice built on the facts above, not a measured result. No game
was run for this task.

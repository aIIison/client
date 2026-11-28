# Renderer: the `-vulkan` chain and the D3D9 device

Task 0.7 (#18). Feeds the render hook #7 and the boot tasks #6 and #19. Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/materialsystem.dll` | `b8f69f58a3c9b2021343d9e961fbbbdccf571f2c7fd59301e58dbea90953c449` | |
| Windows | `bin/shaderapivk.dll` | `90dfb4c5427074aa1f3c4c097aa5711d65323c601c28ede9f4cb25bd4400b868` | image base `0x10000000` |
| Windows | `bin/dxvk_d3d9.dll` as shipped by the game | `7bf7c95d81ff33b951ff985037401ff5a792474f1e3b9c5d2f521affb92b9073` | on this machine kept as `dxvk_d3d9.dll.p2boost-original` |
| Windows | `bin/dxvk_d3d9.dll` installed by p2boost | `44a2e749694128710cce3a545c954bd9d986dd6a8ea61bb08d931c2ef0190488` | official DXVK 3.0.2 x86 (the hash p2boost accepts) |
| Linux | `bin/shaderapivk.so`, `bin/libdxvk_d3d9.so`, `bin/materialsystem.so` | — | not on this machine |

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
   `ev_24d4ca4f5617`). No version string was found in it; p2boost's docs call it a 2020-era build.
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

- **Confidence:** observed (slots, convention, codes), inferred (thread). **Status:** verified
  (static, Windows).

### `dxvk_device`

- **Module:** `shaderapivk.dll` (Windows). Linux: none yet.
- **Function:** shader device init (`FUN_10023260`, `0x10023260`, RVA `0x23260`), right after
  the device is created.
- **Used by:** `engine_signatures_t` (`dxvk_device`, `xref_dxvk_device_global`), declared in
  `src/engine/engine_signatures.h` with values in `src/engine/signatures_windows.cpp`, and
  `src/engine/portal2_context.cpp: find_dxvk_device`, seeded from p2boost in PR #30.
- **Signature (Windows):** `53 8B CE E8 ? ? ? ? 68 ? ? ? ? 8B CE 89 1D ? ? ? ? E8 ? ? ? ? 8B 55 08`,
  `xref_dxvk_device_global = 17`.
  At `0x10023348` it reads:
  ```
  53                push ebx              ; the new device
  8B CE             mov  ecx, esi
  E8 A0 FD FF FF    call 0x100230f0       ; takes the device (post-create setup)
  68 E1 0D 74 5E    push 0x5e740de1       ; a marker passed to FUN_10021190
  8B CE             mov  ecx, esi
  89 1D D8 A5 0D 10 mov  [0x100da5d8], ebx ; <- offset 15; the operand at 17 is the global's address
  E8 2E DE FF FF    call FUN_10021190
  8B 55 08          mov  edx, [ebp+8]
  ```
  Offset 17 holds `0x100da5d8` (relocated at load). `find_dxvk_device` reads that pointer, then
  reads the device from it: two dereferences, as its comment says.
- **Signature (Linux):** none. Needs a port issue once the Linux binaries are analysed.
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
  this project; p2boost uses the same signature and offset in its released builds.
- **Risks:** the global is 0 until the shader device initialises and after it shuts down, so
  `find_dxvk_device` returns `nullptr` before the engine has created the window, which is
  exactly when our core starts. Callers must treat `nullptr` as "not yet", not as failure, and
  read it again later. A game update that recompiles shaderapivk breaks the pattern; the feature
  then stays off.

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
2. **Read the `dxvk_device` global** at an engine event that comes after device creation (the
   engine's first frame, or map load). Use it as a cross-check of (1) and as the fallback if the
   module notification arrives too late.

Both stay inside `platform/` (AGENTS.md: only `engine/`, `platform/`, `fixes/`, `frontend/` hook).

### Loading a different DXVK without touching the game folder

Because shaderapivk imports `DXVK_D3D9.DLL` by bare name, the Windows loader resolves it
against modules already loaded under that name. If `p2sr.exe` loads
`<client>\dxvk\dxvk_d3d9.dll` by full path before the engine loads shaderapivk, that copy
should be used and `bin\dxvk_d3d9.dll` never loaded. This is how the plan's Wave 4 DXVK upgrade
can work without replacing the game's file. `inferred` from documented loader behaviour; confirm
in the game (check which `dxvk_d3d9.dll` path is loaded).

---

## Linux

**Everything in this section is unverified: needs the Linux binaries.** Nothing Linux-specific
was available to REA (see [loader.md](loader.md#binaries)).

What is expected, and why:

- **Module names:** `bin/materialsystem.so` → `bin/shaderapivk.so` → `bin/libdxvk_d3d9.so`
  (DXVK built as a native Linux library) → `libvulkan.so.1` from the system or the Steam Runtime.
  The names come from the task description, not from a file listing.
- **D3D9 API to DXVK:** on Windows shaderapivk speaks only D3D9 to DXVK and nothing else. If the
  Linux shaderapivk is the same code built for Linux, it calls `Direct3DCreate9` in
  `libdxvk_d3d9.so` and uses `IDirect3DDevice9` through the same vtable layout. That would let
  one D3D9 render backend serve both OSes.
- **Calling convention of the D3D9 methods (32-bit):** the most important open question. On
  Windows they are `__stdcall` (callee cleans the stack). The DXVK-native v3.0.2 headers vendored
  in `third_party/dxvk_native_headers` define `STDMETHODCALLTYPE`, `__stdcall` and `WINAPI` as
  nothing and declare COM methods as plain C++ virtual functions (`windows/windows_base.h`,
  "Ignore these." and the `STDMETHOD` macros). Code built against those headers uses the default
  i386 System V convention for member functions: `this` as the first stack argument, caller
  cleans the stack. Slot numbers stay the same, because the Itanium C++ ABI vtable puts its
  offset and RTTI fields before the address point the object points to. So on Linux the hooks
  are expected to be `HRESULT Present( IDirect3DDevice9*, const RECT*, const RECT*, HWND,
  const RGNDATA* )` with no `stdcall` attribute. This is `inferred` from public headers, not
  from the game's binaries: the game's `libdxvk_d3d9.so` and `shaderapivk.so` may come from an
  older DXVK-native build with different headers. The answer decides the alias in `os/abi.h` for
  D3D9 hooks on Linux.

Checks that would confirm each point (REA on a Linux host, or IDA):

1. `shaderapivk.so`: dynamic imports. Expect `Direct3DCreate9` from `libdxvk_d3d9.so` and no
   `vk*` imports. Record `DT_NEEDED`.
2. `shaderapivk.so`: the shader device's present function (Linux modules keep symbols, so
   search for `Present` in the class that also references `"Internal driver error at Present"`).
   Look at the call through vtable offset `+0x44`: does the caller `add esp, 0x14` after the call
   (cdecl) or not (stdcall)? Do the same for `CreateDevice` (`+0x40` on `IDirect3D9`) and `Reset`
   (`+0x40` on the device).
3. `libdxvk_d3d9.so`: the device's `Present` implementation. Does it end with `ret 0x14`
   (stdcall) or `ret` (cdecl)? Its vtable: confirm Present at slot 17 and Reset at 16.
4. `shaderapivk.so`: the device global and a Linux `dxvk_device` signature, found from
   `Direct3DCreate9` the same way as on Windows. Compare the Windows and Linux functions with
   REA's `compare_functions`.
5. `materialsystem.so`: the same `-vulkan` switch.

---

## Recommendation for #7

**Use D3D9 through DXVK on both OSes: hook `IDirect3DDevice9::Present` and `Reset`, and write a
small RmlUi render interface on D3D9.** Fall back to `vkQueuePresentKHR` plus RmlUi's Vulkan
renderer only if check 2 or 3 above shows Linux does not use the D3D9 interface.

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
- The Linux calling convention must be confirmed first (checks 2 and 3). If it is cdecl, only the
  hook signatures in `os/abi.h` change; the backend stays the same.

This recommendation is a design choice built on the facts above, not a measured result. No game
was run for this task.

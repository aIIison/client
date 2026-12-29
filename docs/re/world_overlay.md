# World overlay: where the scene's depth is intact

Task #408. The world overlay (`engine/world/world_draw.h`) is drawn against the scene's depth so
that a wall can hide part of it. This note says where in the frame that depth still holds the
world. Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | image base `0x10000000` |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c…` (full hash in [coop.md](coop.md)) | #446: IDA (idalib) on a copy out of a native Linux install under WSL; no names for these functions |

Evidence bundle: `research/rea/client_dll_world_overlay_408.evidence.json`. REA's session was
restarted during the work, so the bundle holds the records re-run at the end (the call site's
bytes, DrawViewModels and RenderView); the other Evidence IDs below are from the first session.

---

## Windows

### The order of a 3D view

`CViewRender::RenderView` (names are ours; `0x101f2640`, RVA `0x1f2640`) is slot 6 of the
view renderer's vtable at `0x10790cbc` (slot 5, `0x101d6d40`, is the frame's `Render`). For a
view that isn't skipped it does, in order:

1. the skybox and the world and entities (`FUN_101edfb0`, or a virtual draw when a portal
   view is set), with the scene begun and ended around them;
2. a virtual call through `this+0x90`, then the screen-space effects (`FUN_101e8230`);
3. **DrawViewModels** (`FUN_101f2090`), called directly at `0x101f2a90`;
4. post-processing and the screen overlays (`FUN_101e8060`, `FUN_100b3770`, `FUN_101e82f0`,
   `FUN_101e8f90`), then the render target is put back;
5. the letterbox bars when `FUN_101cc3f0` says so (`return 1 < DAT_109372d8`), each drawn with
   a clear;
6. the 2D view (pushed through the render interface's `+0xa4`), the HUD (`VGui_DrawHud`), and
   the view popped (`+0xa8`).

DrawViewModels pushes a 3D view of its own. When `FUN_10278b40` is false it narrows the depth
range to 0 to 0.1 (the render context's `+0x2c`) and draws the view model in front of
everything; when it is true (the player holds something or a handle is set) it **clears the
depth** (`+0x30` with depth only). So the depth holds the world reliably only up to the call
to DrawViewModels, and that call is where the overlay is drawn.

- **Confidence:** observed (the calls and their order); that the depth stencil bound at the
  call is the scene's is inferred from the order and was seen in the game (below).
- **Status:** verified in game on Windows: `p2sr_status` reports the frames drawn against the
  depth, and the captures of `tests/game/world_overlay.cfg` show zones behind walls dimmed and
  dashed while the parts in view stay whole.

### `CViewRender::draw_view_models_call`

- **Declared in:** `src/source_sdk/client/view.h`.
- **Module:** `client.dll` (Windows), `client.so` (Linux)
- **Function:** the call from RenderView to DrawViewModels: `DrawViewModels( view, draw )` is
  a `__thiscall` on the view renderer with the view setup and a bool (whether the view model
  is drawn, bit 0 of RenderView's flags). The call is at `0x101f2a90` (RVA `0x1f2a90`); its
  target is `0x101f2090` (RVA `0x1f2090`).
- **Used by:** `src/engine/world/scene_depth.cpp: SceneDepth::install`, which patches the call to
  run the overlay's projection and queue its draw first, then calls the original (#408).
- **Signature (Windows):**
  `B6 D1 52 53 8B CE E8 ? ? ? ?`
  with the `E8` of the call to DrawViewModels at 6. It starts in the `movzx` of the bool built from
  the flags and ends with that call. The virtual call through `+0x90` and the call to the
  screen-space effects come before it, the call to post-processing after it.
- **Signature (Linux):** `client.so` (#446):
  `01 50 53 FF 75 08 E8 ? ? ? ?`
  with the call at 6. One match, at `0xda6986`; the call is at `0xda698c` and its
  target is `0xda2090`.
  - RenderView is `0xda6230`, slot 6 of `CViewRender`'s vtable (docs/re/fixes.md,
    `CViewRender::RenderView`). It opens the `CViewRender::RenderView` VProf scope and, further on,
    `VGui_DrawHud`.
  - The order is the same as on Windows:
    1. the virtual call at `this+0x94` (one slot later, from GCC's two destructors). GCC inlined
       its default body, guarded by `cmp eax, 0xd98ab0`;
    2. the screen-space effects, `0xda17a0( this, view )`;
    3. DrawViewModels, `0xda2090( this, view, flags & 1 )`, all three on the stack. The flags
       are RenderView's fifth argument (`[ebp+0x18]`);
    4. the post-processing, `0xda18d0( this )`, and the screen overlays.
  - `0xda2090` is DrawViewModels:
    - it opens the `CViewRender::DrawViewModel` VProf scope;
    - it keeps only renderables that cast to `C_BaseViewModel` (`__dynamic_cast` from
      `IClientRenderable`);
    - it either sets the render context's depth range to 0 to 0.1 (`+0x2c`) or clears the depth
      (`+0x30`), as on Windows.
  - The hook takes `this` first on the stack, which is how GCC passes it.
- **Matches:** exactly one in the analysed `client.dll` (file offset `0x1f1e8a`, VA
  `0x101f2a8a`), counted with a byte scan of the copy and the hit opened in REA.
- **How found:** the string `VGui_DrawHud` (search_strings) leads to its one user, RenderView;
  its address is slot 6 of the vtable that also holds `Render`. Its pseudocode and assembly
  give the order above; DrawViewModels was identified by its `C_BaseViewModel` RTTI check and
  the depth range and clear it does.
- **Evidence:** search_strings `ev_1edf68922c3b`; xrefs `ev_651d31b06a99`, `ev_dc632f242e10`;
  vtable bytes `ev_04a54bf14a04`; RenderView pseudocode `ev_22ce412ce3fc`; DrawViewModels
  pseudocode `ev_bee79b59a59f`; `FUN_10278b40` `ev_ff4e7c8982ba`; `FUN_101cc3f0`
  `ev_00421470fb85`; the screen-space effects `ev_19923771204b`; bytes at the call
  `ev_7af7bb7d1d54` and `ev_142fbd9b543b`; bytes at DrawViewModels `ev_41ce2524a597`; bytes
  near the letterbox call `ev_ef3b2ae1bc50` and at `0x101cc3f0` `ev_b95bd1b29387`.
- **Confidence:** observed.
- **Status:** verified in game on Windows, and on Linux (#446, 2026-12-01: a hidden copy under
  WSL, a virtual X display, `-ip 127.0.0.1`, the first part of `tests/game/world_overlay.cfg`).
  `p2sr_status` showed `world overlay  against the scene's depth (110 frames drawn so, 0 whole)`,
  and `overlay_hidden` shows the zones behind the wall dimmed and dashed.
- **Risks:** a game update that changes the six bytes before the call: the scan finds
  nothing, or the call's target is outside the client, and the overlay is drawn whole, with
  the reason in `p2sr_status`. The patch checks the call's five bytes before writing.

### What the overlay relies on at that call (runtime facts)

- The material system's call queue (`IMatRenderContext::GetCallQueue`, slot 142, which
  `fixes/fps/partner_view.cpp` uses too) orders the draw on the render thread after the world
  and before the view model; with `mat_queue_mode 0` there is no queue and the draw runs at the
  call. The queued context's getter is `lea eax, [ecx + offset]; ret` (`8D 81 ? ? ? ? C3`), the
  immediate one's `xor eax, eax; ret` (`33 C0 C3`): the client doesn't compare them, so do it
  here after a game update. Seen in game: drawn frames counted, none whole.
- The view renderer's `WorldToScreenMatrix` at the call is the view's own: the overlay
  projected there lines up with the world in the captures.
- The depth stencil bound at the call is the back buffer's size and holds the scene with
  0 at the near plane and 1 at the far one: zones in view pass `LESSEQUAL`, the parts behind
  walls fail it. The UI checks the size and that the viewport covers it (one full-screen view)
  and otherwise draws the overlay whole.
- **Linux (#446):** read in `materialsystem.so` (`b3926e4624570bac…`, the copy in [renderer.md](renderer.md)'s
  table, IDA):
  - `GetCallQueue` is the same slot (142) in `_ZTV23CMatQueuedRenderContext` (`0x11f3e0`): `0x65d50`,
    `mov eax, [esp+4]; add eax, 0x29c; ret` (`8B 44 24 04 05 9C 02 00 00 C3`). Its constructor stores the
    `CCallQueueExternal` vtable (`0x119794`) at `+0x29c`.
  - `_ZTV17CMatRenderContext` and `_ZTV21CMatNullRenderContext` hold `0x63da0` there:
    `xor eax, eax; ret`, encoded `31 C0 C3`.
  - `QueueFunctor` is slot 0 of the external queue (`0x4dc90`). It wraps the functor, AddRefs
    it (slot 0) and Releases the caller's reference (slot 1, a tail jump), as on Windows. The
    wrapper's `operator()` (`0x4d870`) calls the functor through a member function pointer
    stored as `0x11`: a virtual call at vtable offset `0x10`, slot 4. A Linux `CFunctor`'s
    vtable (`_ZTV15CMemberFunctor0…`, `0x11f914`) has AddRef, Release, two destructors and
    then `operator()`. So `source_sdk/tier1/functor.h` puts `RunAfterDestructors` in slot 4; it
    forwards to `Run`, which stays in slot 3 for Windows.
- **Status:** verified in game on Windows at 1280x720 with the test run's default video
  settings (whether their depth was multisampled wasn't checked). Split screen: see below.

### Split screen: one call per player's view (#1081)

No new signature or slot; this is how the overlay uses the call above when two players share the
screen.

- **What happens.** With two local players RenderView runs once per player's view, so the patched
  call to DrawViewModels comes twice a frame, in slot order, each time with that view's
  `CViewSetup` (its first argument) and with `WorldToScreenMatrix` holding that view's matrix. The
  bound viewport is the view's rect, and the depth holds that view's scene inside it.
- **The rect.** `SceneDepth` reads the view's rect from the `CViewSetup` it is called with, the
  unscaled fields: `m_nUnscaledX` `+0x04`, `m_nUnscaledY` `+0x0c`, `m_nUnscaledWidth` `+0x14`,
  `m_nUnscaledHeight` `+0x1c` (the twins of x, y, width and height in [fixes.md](fixes.md);
  `src/source_sdk/client/view.h` asserts the layout, the same on both OSes). These are the rect
  before Render scale (`mat_viewportscale`) shrinks the view, so they are in the back buffer's
  pixels.
- **What the client does with it.** `EngineBridge::scene_frame` projects each view on the screen
  into its own frame (`WorldDraw::frame_view`) with that view's matrix; a view not on the screen
  (the other robot's, past the corner, while `ss_fullscreen_active` holds one full screen,
  [splitscreen.md](splitscreen.md)) is skipped, and one covering the screen is drawn as the only
  view. The render thread draws each frame against the depth when the viewport is its rect,
  scissored to it, into the one picture of the frame (`draw_scene_shapes`); a later view of the
  frame clears only its own rect. Where the viewport doesn't match (Render scale below
  100%), the view's shapes go in without the depth test, still kept to its rect (by the code's
  checks; not run in game).
  `ScreenLines::show` joins the second view's labels to the first's for the present, and the
  labels are laid out per view and kept inside it.
- **Status:** verified in game on Windows (`tests/game/world_overlay_split.cfg`, 1280x720 window,
  horizontal split on `mp_coop_doors`): each half shows the debug box, line and label and the
  trigger zones from its own robot's camera, against its own depth, cut at the split; the held
  full-screen layout and the switched robot draw as one view; `p2sr_status` counted every frame
  against the depth, none whole.
- **Linux (#2013).** In the same test at 640×360 on Mesa, the debug labels and lines stayed
  in each half after the robots turned. The held view and the view after switching robots each
  filled the window. The client counted 404 frames drawn against the scene's depth and zero whole.
- **Risks:** a picture-in-picture layout (`ss_pipsplit`) puts the second view over the first; its
  rect is cleared before its shapes go in, so the inset shows only its own. Not run in game.

### A view's centre (#1412)

No new signature. `scene_frame` gets each view's rect before it projects anything; in split screen
it also notes, for the active slot, the rect's centre from the screen's (`view_centre`, the pixel
screen rects are centred on) and the frame it was on the screen in. `EngineBridge::split_view_centre`
answers for a slot seen in this frame or the one before; the view past the corner (the other robot
held full screen) is never noted. The crosshair's pictures, drawn by a HUD document over the whole
screen, are placed from there. Outside split screen nothing is noted or read.
- **Status:** verified in game on Windows (`tests/game/split_pictures.cfg`, Solo Co-op on
  `mp_coop_doors`, 1280x720): each half shows its own ring and pads at its own centre; one gun gone
  takes the pads from that half only.
- **Linux.** A hidden 640×360 run of `tests/game/split_pictures.cfg` with shorter waits
  showed the ring and both pads at each view's centre, (320, 90) and (320, 270).
  After slot 1 lost its gun, the lower view kept the ring and lost both pads.
  The upper view kept all three pictures.

### Which slot a view is (#1399)

No new signature: `IVEngineClient::GetActiveSplitScreenPlayerSlot` (slot 127, already listed in
[engine_events.md](engine_events.md)).

- **What happens.** While RenderView draws a player's view, the engine's active split-screen slot
  is that view's own, so `scene_frame` reads it to tell the views apart (`view_slot`,
  `src/engine/bridge/coop_logic.h`). Counting the calls wouldn't do: a view not on the screen is skipped,
  and with orange held full screen the only view drawn is slot 1's.
- **What the client does with it.** `WorldDraw::set_slot` before the view is projected; a screen
  rect added for one slot (each robot's portal indicator) shows only in that slot's view. The
  projection outside the views (a load, no depth call) uses the controlled slot (`in_forceuser`).
- **Status:** verified in game on Windows (`tests/game/split_quickhud.cfg`, Solo Co-op on
  `mp_coop_doors`): with both views shown, view 0 logs slot 0 and view 1 slot 1; held full screen,
  the one view logs slot 0, then slot 1 after Switch robot.
- **Linux.** The picture check above included a robot switch. With the view held full screen,
  the ring and pads were centred at (320, 180). Switching to the robot without a gun left
  just the ring there. The console logged the gun change for slot 1. This checked the result
  on screen, without a separate log of the engine's view slots.

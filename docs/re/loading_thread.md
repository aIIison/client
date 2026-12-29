# Loading screen: who may present during a load

Task #312. Format: [README](README.md). Background: [renderer.md](renderer.md) (the device and its
Present hook), [frontend.md](frontend.md#the-load-hooks-ienginevguionlevelloadingstarted-onlevelloadingfinished-and-updateprogressbar)
(the load hooks), [loads.md](loads.md) (where a load's time goes).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/shaderapivk.dll` | `90dfb4c5427074aa1f3c4c097aa5711d65323c601c28ede9f4cb25bd4400b868` | opened in REA (Ghidra 12.1.2) |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | |

Copies in `research/rea/bin/` were opened; the game folder was only read. Linux: see each section.

No new signature or slot: the loading screen's presents use the Present the render hook already
holds (`renderer.md`) and the progress slot the load hooks already swap (`frontend.md`).

---

## What a load looks like from the loading screen

Measured with `tests/game/loading_present.cfg` and `tests/game/loading_bench.cfg` on Windows
(hidden 640x360 test copy, `p2sr_performance 0`). Each load logs one
`[p2sr] loading: presents ...` line (`LoadingScreen::load_closed`, from `UiBackend::trace_presents` and
`LoadingScreen::timing`).

| Load | Total | Engine presents | Presents apart (avg / max) | Engine progress calls | Longest gap between them |
|---|---:|---:|---|---:|---:|
| CM `restart_level` | 1.4 to 3.4 s | 10 to 16 | 150 to 330 ms / 0.5 to 1.25 s | ~7,400 | 0.5 to 1.2 s |
| `changelevel` (first of a session, elevator) | 6.3 to 7.5 s | 13,000 to 16,000 | 0.5 ms / 0.5 to 1.1 s | ~7,000 | 3.0 s |
| `changelevel` (later ones) | 1.4 to 3.0 s | 11 to 13 | 150 to 240 ms / 0.5 to 1.2 s | ~7,400 | 0.5 to 1.2 s |

- **Every present during a load is on the game thread** (0 off the game thread in every load
  measured): the engine's repaint inside `UpdateProgressBar` presents from the thread that
  loads, not the material system's render thread.
- **The game thread goes 0.5 to 1.2 s without any engine call back** in every load, always
  before stage 16 (local table: 56 % to 58 %). What it runs then was not traced; no load hook
  or frame is called during it.
- **The 3.0 s "gap" in a first changelevel is inside one progress call**: the stock loading
  dialog's transition, during which the engine repaints in a loop (thousands of presents at
  0.5 ms). It is the transition that `load_screen_delays` shortens.

### Which parts of a load run frames

Seen on Windows with `tests/game/coop_hung_load_host.cfg` and `coop_hung_load_guest.cfg` (#2146):

| Part | Frames |
|---|---|
| A guest's `connect` until the server answers (the bar stands at 10% to 11%; another try every 6 s, without an end) | yes, thousands a second |
| A guest at a map change, until the host's new level answers | yes |
| Loading the map itself | no: only the engine's progress calls, and single frames of up to 0.24 s between two stages |

Keys, clicks and commands act in frames, so nothing can leave the last part. A host's and a single player load are that
part from start to end. In the map change that went on, the guest stood still for 1.6 s at most.

### Why the stock loading screen showed on a restart

The client's loading screen opened with its fade (#260) starting at opacity 0. The open is
applied at the first present after `OnLevelLoadingStarted`, so that present drew it at about
opacity 0, over the stock loading screen GameUI had just opened. On a restart the next present
came 100 ms to 1.3 s later, so that frame stayed on screen: the stock screen for up to a
second. Measured before the fix: 3 or 4 presents per restart without the client's screen fully
opaque, the first fully opaque one 148 to 1343 ms into the load. After the fix
(`p2sr-open="instant"`, the screen is opaque on the frame it opens): 0 in every load, the first
present already covered.

---

## The device is not multithreaded

- **Module:** `shaderapivk.dll` (Windows).
- **Function:** device init (`0x10023260`, see `d3d_device` in [renderer.md](renderer.md)) picks
  the behaviour flags and passes them to the create helper (`0x10023150`), which calls
  `IDirect3D9::CreateDevice` (slot 16) with them:
  `D3DCREATE_HARDWARE_VERTEXPROCESSING` (`0x40`), with `D3DCREATE_PUREDEVICE` (`0x10`) when the
  caps allow it, or `D3DCREATE_SOFTWARE_VERTEXPROCESSING` (`0x20`) on a device without hardware
  T&L, always `| D3DCREATE_FPU_PRESERVE` (`0x02`). **`D3DCREATE_MULTITHREADED` (`0x04`) is never
  set**, and the create helper's three tries pass the same flags.
- **What that means in DXVK:** DXVK's D3D9 device takes its device lock only when it was created
  with `D3DCREATE_MULTITHREADED` (DXVK's public source, `D3D9Multithread`; zlib-licensed, not
  game code). Without it no D3D9 call, on the device or on any resource (`Lock`, `Unlock`,
  `UpdateTexture`, ...), is synchronised. Two threads calling into the game's device at the same
  time race inside DXVK.
- **Signature:** n/a, no signature; the flags are read from the two functions above.
- **How found:** from `d3d_device` (renderer.md) to device init, decompiled; its `CreateDevice`
  helper decompiled.
- **Evidence:** REA `procedure_pseudo_code` of `0x10023260` `ev_0b6b52a40923` and of `0x10023150`
  `ev_96d26cb6ea6a`.
- **Confidence:** `observed` (static) for the flags; `inferred` for DXVK's locking, from its
  public source, for both DXVK builds the game may run (the shipped one and p2boost's 3.0.2).
- **Status:** `verified` (static, Windows and Linux). `shaderapivk.so`'s device init (`0x54f90`,
  `3c498c16…`) passes `0x42`, `0x52` or `0x22` to its create helper (`0x54e60`), the same three
  sets as on Windows, and all three tries there pass them on unchanged: never `0x04` (read in IDA).

---

## The design: present on the game thread, where the engine presents

**Who owns the device:** the game thread, as always. The loading screen never presents from a
thread of its own.

**When it presents:** `LoadingScreen::progress`, the load hooks' listener for
`IEngineVGui::UpdateProgressBar`, runs on every engine progress call (about 7,000 a load), on
the thread that started the load, before the engine's own update. It eases the bar towards the
engine's stage percentage and calls `RenderHook::present_ui( present_interval_us )`, which
draws the UI on the back buffer and calls the device's original Present, at most 60 times a
second counting the engine's own presents. A call on any other thread returns at once (the
engine's own update does the same; it only repaints on the main thread).

**Why that is safe:** the engine's own repaint presents from inside this very call
(`0x10216f10` from `UpdateProgressBar`, frontend.md), on the same thread, so at that point no
other thread uses the device and the engine is ready for a present. The UI's frame saves and
restores the device state it changes (a state block, the render target and depth surface,
render_d3d9.h), as it does inside the engine's own Present.

**What is locked:** nothing new. **What is suppressed:** nothing; the engine's own repaints
still run and are still covered by the client's screen in the Present hook.

**Fail closed:** without a device or an attached UI `present_ui` does nothing and the engine's
own repaints are all the screen gets, as before. A failed Present (a lost device) stops its
presents for the rest of that load and is written to the render log.

**Measured** (`loading_bench.cfg`, same machine, the same build with and without the loading
screen's own presents):

| | Restart presents | apart, avg | apart, max | own presents' time per load |
|---|---:|---:|---:|---:|
| without | 10 to 14 | 170 to 330 ms | 0.8 to 1.25 s | 0 |
| with | 35 to 68 | 37 to 96 ms | 0.5 to 1.2 s | 8 to 41 ms (21 to 52 presents) |

Load totals (command to first playable frame), six restarts: 3.41, 2.03, 1.63, 2.47, 2.40,
2.42 s without (mean 2.39 s); 3.60, 2.45, 2.53, 1.33, 1.49, 1.39 s with (mean 2.13 s). Four
changelevels: 7.53, 2.98, 2.21, 2.60 s without; 6.91, 2.74, 1.39, 1.67 s with. The spread
between loads is far larger than what the presents add (about 10 ms a load), so loads are not
measurably slower.

**What this doesn't reach:** the 0.5 to 1.2 s stretches in which the game thread makes no
engine call back. No frame is presented in them, so the bar and the screen stand still there.
Presents during them need a thread other than the game thread.

---

## Why not present from a second thread on the game's device

Rejected; each option below was weighed against the facts above.

1. **Present from our own thread while the game thread loads.** The device isn't
   multithreaded, so any of our calls can race any call the game thread makes, including the
   texture and buffer uploads a load is made of. A race corrupts DXVK's state; it can't be made
   to fail closed.
2. **Create the device with `D3DCREATE_MULTITHREADED`.** It would need `CreateDevice` caught
   before shaderapivk calls it (today the render hook finds the device afterwards), and every
   D3D9 call of the whole session would take DXVK's lock, also when no load runs. It still
   isn't enough: the lock is per call, so the game thread's state changes can land between our
   frame's calls, and our state block's restore would then overwrite them, leaving the device
   and shaderapivk's shadow of its state out of step after the load.
3. **Our own lock around every device and resource method** (a copied vtable per interface
   while a load runs): over a hundred device methods plus every resource interface's, each
   with its own thunk, on every call of the load. Too wide a change to be confident nothing is
   missed, and a miss is a race.
4. **A device and window of the loading screen's own** (a borderless window over the game's
   during a load, its own D3D9 device on DXVK, presented by a thread of ours): the only design
   that is independent of the game thread. Its risks are product decisions, not just code: a
   window over a fullscreen game (exclusive fullscreen, focus, alt-tab), a second Vulkan device's
   memory and start-up time, a second RmlUi render interface for the loading document, and a
   separate Linux path. The maintainer declined it
   ([#323](https://github.com/aIIison/client/issues/323), decisions log): the client keeps to the
   game's one device, so the game-thread presents above are the final design.

## The still a load's screen fades in over (#1226)

No signature: this is what the device and the load hooks showed in hidden runs
(Windows, DXVK, 640x360 and 1920x1080), recorded frame by frame with `-p2sr_test`
scripts and the per-load `frames <map>` line.

- **The back buffer is not the last frame.** By the first UI draw after
  `OnLevelLoadingStarted`, the engine has often drawn and presented its own frames
  already: a first map load presented at +32 ms with the first progress call at
  +48 ms, a save load presented at +3 ms with the first progress call at +168 ms.
  DXVK also rotates its back buffers, so `StretchRect` from the back buffer gave a
  black or stale frame for these loads.
- **The front buffer is.** `IDirect3DSwapChain9::GetFrontBufferData` returns the image
  last presented, which at the first UI draw after the load starts is the game's last
  frame (or, for the cases above, the engine's first load frame, which is the same
  picture before its own loading panel appears). Read back into a system-memory surface
  and `UpdateSurface`d into a texture, it costs 2.5–3.5 ms once per load at 1080p and
  640x360 alike, which the `loading:` detail line reports ("still ... read in").
- **Alpha.** The front buffer's alpha is undefined; the still is drawn with blending
  off, so the readback needs no fix-up.
- **When it fails** (no swap chain, a lost device, a size change), the loading screen
  opens opaque at once instead, as before: no gap frame either way.
- **The pause menu at a load's start.** The game activates its UI as a load starts,
  before the frame's state says loading; the pause takeover now answers that activation
  itself without opening the client's menu, so neither menu shows under the fade.

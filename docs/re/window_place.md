# The game's window on Linux: its place after borderless, and a rotated monitor (#2182, #2181)

What the stock game does with its window when the display mode changes, what the window managers make of it, and what
the client adds (`src/os/window_place_linux.cpp`). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Linux | `bin/linux32/launcher.so` | `279807f46fe2c9cd62b1c1ff6c17118b9b81257f6aeb54874d89c74967c8757b` | `CSDLMgr`, the window's owner |
| Linux | `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` | who asks it |

Read with `objdump`, not REA: its Windows host has no provider for 32-bit ELF files. The calls to SDL were also written
down in the running game, by a preloaded library in front of SDL's functions. The client looks nothing up in these two
modules, so a game update can't break it.

## The engine moves the window before its size and frame are back

- **Module:** `engine.so`, `0x57b680`; no signature, the client doesn't use it.
- **What it does,** in this order: it centers the window on its display (`0x57b4c0`, through the launcher's
  `MoveWindow`, slot `+0x40`), changes fullscreen if it must and centers again (`SetWindowFullScreen`, `+0x38`), sets
  the size (`SizeWindow`, `+0x44`), and last, for a window, gives it its frame or takes it away
  (`SDL_SetWindowBordered`, the call at `0x57b748`).
- **So** from borderless to a window it moves a window that is still as large as the screen and has no frame. Nothing
  remembers where the player had put it: the stock game always asks for the center.
- **GNOME (Mutter, XWayland):** SDL takes the frame it last knew, 39 pixels, off the asked height, and the window ends
  39 pixels too high.
- **Plasma (KWin, X11):** KWin doesn't move a window that fills the screen, so it stays in the top left corner.
- **Confidence:** the order is observed in the binary and in the calls; KWin's reason is inferred from its result.
- **Status:** verified in game (Linux).

## What the client does

`os::keep_window_place( )` runs once a frame on the game thread. While the window is neither borderless nor fullscreen
it remembers the content's place and size. When the window is ordinary again with the same size, it asks the window
manager once to put it back, with a `_NET_MOVERESIZE_WINDOW` message (EWMH). The message goes over SDL's own
connection, so it comes after everything the engine asked for, and it names the content's place (`StaticGravity`), so
the frame's size doesn't matter. With another resolution the window stays where the engine centers it. If SDL or Xlib
lacks a function, or SDL isn't on X11, nothing is moved.

Seen on Ubuntu 26.04, 2026-12-29, one run each, a 640x360 window on 1280x800. GNOME's numbers are the frame's, Plasma's
are the content's:

| Step | GNOME, stock | GNOME, client | Plasma, stock | Plasma, client |
|---|---|---|---|---|
| moved by hand to | 200, 150 | 200, 150 | 200, 178 | 200, 178 |
| window after borderless | 320, 142 | 200, 150 | 0, 28 | 200, 178 |
| window after a borderless one of its own size | 320, 142 | 200, 150 | 320, 248 | 200, 178 |
| window after fullscreen | 320, 259 | 200, 150 | 320, 276 | 200, 178 |

On a second, rotated monitor under GNOME the client's window came back to 1330, 281 after borderless and after
fullscreen.

Windows has the empty version of the function, and where its window goes wasn't looked at.

## Fullscreen on a rotated second monitor: the stock game's own fault

GNOME on Wayland, a 1280x800 monitor and a second one rotated to 800x1280 on its right, the window on the second one,
then `mat_setvideomode 1280 800 0 0`:

| | Stock game | Client |
|---|---|---|
| right after the switch | 1280x839 at 800, 201, with a frame, not fullscreen | the same |
| after Alt+Tab away and back | 800x1280 at 1280, 0, fullscreen | the same |
| `mat_setvideomode 800 1280 0 0` | 1280x839 at 800, 201 | the same |

- **Module:** `launcher.so`, `CSDLMgr::SetWindowFullScreen`, `0x36e40`: it takes the display's desktop mode, moves the
  window to that display and asks SDL for desktop fullscreen. That much is right: 800x1280 at 1280, 0.
- **Then** DXVK resets the device 0.17 seconds later and asks SDL for exclusive fullscreen at 1280x800. The window gets
  wider than the monitor, and Mutter takes it out of fullscreen. After Alt+Tab the launcher sets the 800x1280 mode
  again, which fits.
- **The client changes nothing here.** Until it is fixed in DXVK or the game, Alt+Tab away and back puts it right.
- **Status:** verified in game (Linux), the stock game and the client, one run each.

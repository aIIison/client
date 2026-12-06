# Crosshair

Issue #773: the `crosshair_scale` fix draws the game's crosshair as it looks on a window of a
chosen height. Format: [README](README.md). Read with IDA 9 (idalib) on copies of the shipped
binaries.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | image base `0x10000000` |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c3a12eeb9bfa6b6befe6340da20820287c9ac06189755515555fa8143` | image base `0x0` |

---

### What draws the crosshair: CHUDQuickInfo

- **Module:** `client.dll` / `client.so`.
- **Class:** `CHUDQuickInfo` (RTTI `.?AVCHUDQuickInfo@@`, source path string
  `portal\hud_quickinfo.cpp`, HUD element name `HUDQuickInfo`). Its `Panel` part is at
  `+0x38` in the object on Windows. `CHudPortalCrosshair` (constructor `0x102a1090`) loads
  `crosshair_default` but isn't what Portal 2 shows.
- **Paint** (Windows `0x1028c200`), relative to the `Panel`:
  - the four dots: a helper (Windows `0x1028bdb0`, called with the object) fills 1 by 1
    rects at the screen centre and the dot gap away from it, up, down, left and right;
  - the portal brackets: four `CHudTexture`s at `+0x16c` to `+0x178`, set in VidInit
    (Windows `0x1028bd40`) from `portal_crosshair_{left,right}_{valid,invalid}`. Each one is
    drawn at its width and height times the bracket scale (`CHudTexture` Width `0x1012d230`,
    Height `0x1012d290`, DrawSelf `0x1012cd80`), centred on the bracket x and y offsets from
    the screen centre.
- **The textures' size:** `scripts/mod_textures.txt` gives the brackets as 44 by 64 pixels of
  `sprites/hud/portal_crosshairs`. The hud texture loader (Windows `0x10130b20`) keeps them as
  source pixels (`rc` at `+0xa0`), not scaled to the screen.
- **ApplySchemeSettings** (Windows `0x1028bca0`, Linux `0xbc5060`) sets the sizes, after the
  base panel's:

  | Size | Value | Windows (Panel +) | Linux (Panel +) |
  |---|---|---|---|
  | dot gap | 10 | `0x180` | `0x17c` |
  | bracket x offset | 6 | `0x184` | `0x180` |
  | bracket y offset | 10 | `0x188` | `0x184` |
  | bracket scale | 1.0f | `0x18c` | `0x188` |

  Nothing else writes them. So the crosshair has the same pixel size on every window, and on a
  1440p window it covers 3/4 as much of the screen as on a 1080p one.
- **When it runs:** when the HUD is built (before the client's fixes install), and again on
  every scheme reload and screen size change (vgui reapplies schemes). The client's
  `hud_reloadscheme` command reloads the HUD's scheme, which runs it for every HUD panel.
- **The vtable slot:** each copy of the function is in exactly one vtable slot of its module.
- **Signatures:**
  - Windows: `55 8B EC 8B 45 08 56 50 8B F1 E8 ? ? ? ? 8B 16 F3 0F 10 05 ? ? ? ? B8 0A 00 00 00 89 86 ? ? ? ? 89 86 ? ? ? ? 8B 82 ? ? ? ? 6A 00 8B CE C7 86 ? ? ? ? 06 00 00 00 F3 0F 11 86`.
    The displacements are at `+0x20` (dot gap), `+0x36` (x), `+0x26` (y) and `+0x42` (scale).
  - Linux: `53 83 EC 10 8B 5C 24 18 FF 74 24 1C 53 E8 ? ? ? ? 8B 03 C7 83 ? ? ? ? 0A 00 00 00 C7 83 ? ? ? ? 06 00 00 00 C7 83 ? ? ? ? 0A 00 00 00 C7 83 ? ? ? ? 00 00 80 3F`.
    The displacements are at `+0x16`, `+0x20`, `+0x2a` and `+0x34`, in the same order.
  - Both are unique in their module. Found on Windows from the `portal_crosshair_*` strings
    (VidInit) and the Paint that reads these fields; on Linux, which has no game symbols here,
    by the same four constant stores.
- **Confidence:**
  - `observed`: the functions, the fields and the values (pseudocode and disassembly on both
    OSes);
  - `inferred`: on Linux, which 10 is the dot gap and which the y offset (both are 10, so
    swapping them changes nothing);
  - the drawn size is checked in game by `tests/game/crosshair_scale.cfg`.

### The fix

`crosshair_scale` replaces the vtable slot. After the game's ApplySchemeSettings it keeps the
sizes the game set as the panel's stock ones and, while the row is a window height N, writes them
scaled by the window height over N:
- the dot gap and the bracket offsets rounded to whole pixels;
- the bracket scale as a float.

A change of the row rewrites the panels already seen (one per split-screen slot). The HUD is built
before the slot is replaced, so the first non-zero value runs `hud_reloadscheme` once to bring the
panels through. The dots stay 1 pixel each.

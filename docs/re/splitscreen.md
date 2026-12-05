# Split-screen layout

Issue #772: in split-screen coop (Solo Co-op) the robot you control fills the screen, and the
`ss_fullscreen_active` fix. Format: [README](README.md). Read with IDA 9 (idalib) on copies of the
shipped binaries; the Windows function sits next to the layout update that [fov.md](fov.md)
describes.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | image base `0x10000000` |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c3a12eeb9bfa6b6befe6340da20820287c9ac06189755515555fa8143` | image base `0x0` |

---

### The layout: ComputeSplitscreenRendererViewports

- **Module:** `client.dll` / `client.so`.
- **Function:** Windows `0x101ccfa0`, Linux `0xd7f2d0`. Both are `cdecl`, take
  `( count, x, y, width, height )`, and are called with the slot count and `0, 0` and the screen
  size. The two copies of the layout update (Windows `0x101cd330` and `0x101cd9d0`, Linux
  `0xd7f840`; see [fov.md](fov.md)) call them. Those copies run when a split-screen player is added
  or removed, which happens on every load, respawn and restart. They also run from the change
  callback of `ss_force_primary_fullscreen` (Windows `0x101cdd90`, a thunk to `0x101cd330`).
- **What it writes:**
  - a table of slot viewports, 20 bytes per slot (x, y, width, height, and one more), indexed by
    the split-screen slot (Windows `0x109f4f44`, Linux `0x198fc40`);
  - just past the two slots' entries (table + `0x28`), the whole screen's x, y, width and
    height. These are the function's first stores.
- **Two players (`count == 2`):**
  - with `ss_force_primary_fullscreen` on, the first slot gets the whole screen and the second
    `( width, height, 1, 1 )`: a 1 by 1 viewport past the corner, so it is never seen;
  - otherwise, the screen is split in halves (`ss_verticalsplit`), or the second slot is a
    picture-in-picture (`ss_pipsplit`, `ss_pipscale` and its offsets, as online coop's
    `+remote_view` uses).
- **Afterwards** the update reads each slot's viewport (Windows `0x101ccc30`, Linux `0xd7ee40`)
  and sizes that slot's VGUI root panel to it, so each robot's HUD follows its viewport.
- **The game resets the cvar:** `C_Portal_Player::ClientPlayerRespawn` runs
  `ss_force_primary_fullscreen 0` (1 only on the credits map), so the cvar alone can't hold a
  layout.
- **Signatures:**
  - Windows `55 8B EC 83 EC 14 8B 45 0C 8B 4D 10 53 8B 5D 18 56 A3 ? ? ? ? 33 C0 57 8B 7D 14 33 F6 89 0D ? ? ? ? 89 3D ? ? ? ? 89 1D`.
    The store of the whole screen's x has its address at `+0x12`. The prologue
    `push ebp; mov ebp, esp; sub esp, 14h` (6 bytes) is what the detour moves.
  - Linux `55 31 D2 89 E5 57 56 8D 7D D4 31 F6 53 31 DB 83 EC 3C 8B 45 0C C7 45 D4 00 00 00 00 C7 45 D8 00 00 00 00 C7 45 DC 00 00 00 00 C7 45 E0 00 00 00 00 A3 ? ? ? ? 8B 45 10`.
    The address is at `+0x32`. The detour moves `push ebp; xor edx, edx; mov ebp, esp` (5 bytes).
- **Local slots:** the fix applies only while both slots are local players. The local-slot mask
  is the one `partner_view_fps` already reads from `GetSplitScreenViewPlayer` ([fixes.md](fixes.md)).
  A slot that online coop's partner view (`+remote_view`) fills isn't local.
- **Confidence:** `observed` for the function, its callers, the table and the store order
  (pseudocode of both OSes' functions agrees case by case). The viewport effect is checked in game
  by `tests/game/splitscreen_fullscreen.cfg`.

### The fix

`ss_fullscreen_active` detours the layout and, after it has run with two local players, writes the
table as `ss_force_primary_fullscreen` would, with the slot `in_forceuser` names (0 or 1) in place
of the first. The Switch robot key (`p2sr_switch_robot`) queues `in_forceuser` and then
`ss_force_primary_fullscreen 1; ss_force_primary_fullscreen 0`, so the change callback lays the
slots out again for the new robot. The cvar ends at its stock 0. The `cl_fov` write in that update
is the one `hold_fov` skips.

# Crosshair

Issue #773: the `crosshair_pixels` fix (`crosshair_scale` before #1484) draws the game's
crosshair a chosen number of pixels across. Issue #774: the client's crosshair and portal indicator hide the stock dots and brackets and
read the portal gun's state; either one switched off hides them too. Format: [README](README.md). Read with IDA 9 (idalib) on copies of the shipped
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
- **How the brackets look** (measured from captures over pure black and white fog, the same pixels at 1080p and 1440p): the
  outline (`invalid`) is always drawn at alpha 150 of 255, and once its portal is placed the filled one (`valid`) over it at
  255, both tinted 111, 184, 255 (blue) or 255, 184, 86 (orange) and blended in linear light. Each takes a little less than its
  44 by 64 pixels (42.8 by 62.0, filtered), which is why the lines look soft. The sampling and the two layers give the captures back
  with an error of 0.001 in alpha. The preview in Settings draws its likeness that way (`crosshair_stock.cpp`), with each
  alpha to the power of 0.6: the menu doesn't blend in linear light, and that comes closest over bright and dark together.
- **Where the likeness gets its shape:** the texture itself isn't shipped. The outline's 25 corners, its width, how far
  inside the filling starts and the columns in the middle (a part of a pixel apart) are numbers fitted by least squares to those
  captures and to how opaque the texture's two cells are. The shape is off by 0.04 in alpha (root mean square) at sizes 14 to 63.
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
- **Signatures** (`CHUDQuickInfo::ApplySchemeSettings` in `src/source_sdk/client/hud.h`):
  - Windows: `55 8B EC 8B 45 08 56 50 8B F1 E8 ? ? ? ? 8B 16 F3 0F 10 05 ? ? ? ? B8 0A 00 00 00 89 86 ? ? ? ? 89 86 ? ? ? ? 8B 82 ? ? ? ? 6A 00 8B CE C7 86 ? ? ? ? 06 00 00 00 F3 0F 11 86 ? ? ? ?`.
    The displacements are at `+0x20` (dot gap), `+0x36` (x), `+0x26` (y) and `+0x42` (scale).
  - Linux: `53 83 EC 10 8B 5C 24 18 FF 74 24 1C 53 E8 ? ? ? ? 8B 03 C7 83 ? ? ? ? 0A 00 00 00 C7 83 ? ? ? ? 06 00 00 00 C7 83 ? ? ? ? 0A 00 00 00 C7 83 ? ? ? ?`.
    The displacements are at `+0x16`, `+0x20`, `+0x2a` and `+0x34`, in the same order.
  - Both are unique in their module. Found on Windows from the `portal_crosshair_*` strings
    (VidInit) and the Paint that reads these fields; on Linux, which has no game symbols here,
    by the same four constant stores.
- **Confidence:**
  - `observed`: the functions, the fields and the values (pseudocode and disassembly on both
    OSes);
  - `inferred`: on Linux, which 10 is the dot gap and which the y offset (both are 10, so
    swapping them changes nothing);
  - the drawn size is checked in game by `tests/game/crosshair_pixels.cfg`.

### The fix

`crosshair_pixels` replaces the vtable slot. After the game's ApplySchemeSettings it keeps the
sizes the game set as the panel's stock ones. The stock dots span 21 pixels (the dot gap of 10
each way of the centre pixel), the row's default; while the row is a size N other than that, or
Scale with resolution is on (#1484), it writes them scaled by N / 21, and with Scale with
resolution also by the window height over 1080 (beside a crosshair drawn as a shape, which has its own sizes, N is 21):
- the dot gap and the bracket offsets rounded to whole pixels;
- the bracket scale as a float.

A change of the row or the toggle rewrites the panels already seen (one per split-screen slot).
The HUD is built before the slot is replaced, so while no panel has been seen, sizes other than
the stock ones or hidden brackets run
`hud_reloadscheme` to bring the panels through: on the change, and when the fix installs, for a
value set before then (a saved setting at start-up, #1001). The dots stay 1 pixel each.

### The dots helper (#774)

- **Function:** Windows `0x1028bdb0` (`thiscall`, called from Paint with the object through
  `lea ecx, [esi-38h]`), Linux `0xbc5d00` (`cdecl`, the object first). Its other arguments are
  the dots' colour and alpha. It draws the four dots and nothing else: returning at once leaves
  the brackets as they are.
- **Signatures** (`CHUDQuickInfo::DrawDots`, a name of ours, in the same file):
  - Windows `55 8B EC 83 EC 08 53 56 57 8B D9 E8 ? ? ? ? 99`.
    The detour moves `push ebp; mov ebp, esp; sub esp, 8` (6 bytes).
  - Linux `55 57 56 53 83 EC 1C F3 0F 10 44`.
    The detour moves `push ebp; push edi; push esi; push ebx; sub esp, 1Ch` (7 bytes).
  - Both are unique in their module. Found from Paint's calls on Windows; on Linux by the same
    shape (half the screen width and height from the two calls, then the four rects) next to
    ApplySchemeSettings. The bytes are in `test_visual_fixes.cpp` (`fixes_stock_crosshair_dots`).
- **Confidence:** `observed` (pseudocode on both OSes; the dots go in game in
  `tests/game/custom_crosshair.cfg`, frame `custom_crosshair_classic`).

### Hiding the brackets

The portal indicator, in a style of the client's or switched off, sets the bracket scale (the table above) to 0 through the same
ApplySchemeSettings slot `crosshair_pixels` replaces, so the brackets are drawn 0 pixels big.
The dots don't use the scale. Checked in `tests/game/custom_quickhud.cfg`.

### The portal gun's state

Paint reads the held `CWeaponPortalgun`'s networked fields, which the client finds by name in the
client classes (`C_WeaponPortalgun` in `src/source_sdk/client/entities.h`, no signature):

| Prop | What it is |
|---|---|
| `CPortal_Player::m_hActiveWeapon` | the held weapon's handle; its entity's client class is `CWeaponPortalgun` while it's the portal gun |
| `m_bCanFirePortal1`, `m_bCanFirePortal2` | which portals the gun fires (Windows `+0xE98`, `+0xE99`) |
| `m_vecBluePortalPos`, `m_vecOrangePortalPos` | where each portal is; `vec3_invalid` (`FLT_MAX` on each axis) while it isn't placed |

The quickhud reads them for each split-screen slot's player (slot 0 is entity 1, blue; slot 1
entity 2, orange) and keeps each slot's shapes to that slot's view (#1399, see
[world_overlay.md](world_overlay.md), "Which slot a view is"), or for the local player outside
split screen. The crosshair's shapes and both kinds of picture are per view too (#1412): the
pictures get a row set for each view on the screen, placed from its centre ("A view's centre"
there).
`observed` from Paint's pseudocode; checked in game by `tests/game/custom_quickhud.cfg`, which
logs each portal as it is placed.

### When the game draws its crosshair (#957)

The custom crosshair and portal indicator draw only where the stock crosshair would. The HUD asks
each element every frame whether to draw it, and the engine bridge keeps the stock crosshair's
answer (`EngineBridge::crosshair_drawn`). In split screen each slot's HUD asks its own panel
with that slot active (the checks below read the active slot's player and client mode), so the
hook keeps one answer per slot, by `GetActiveSplitScreenPlayerSlot`, and each view draws by its
own robot's answer (#1412). Outside split screen there is one answer, as before.

- **Binary:** Windows `client.dll`, SHA-256
  `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` (the build at the time of
  #957; the addresses above are from an older one).
- **Function:** `CHUDQuickInfo::ShouldDraw`, `0x1028ba70`, `thiscall`, no arguments, returns
  `bool`. Found from the constructor (`0x1028b880`, the only reference to the `HUDQuickInfo`
  string), which stores the CHudElement part's vtable `0x107c081c` at the object's start; the
  function is slot 11 of that table, the class's own override among the base's shared entries
  (slot 14, `0x1012cb60`, is SetHiddenBits, which the constructor calls with `0x100`). It's
  reached only through the vtable, so Ghidra hadn't made a function of it; read from its bytes.
- **What it checks**, in order (from the disassembly):
  1. the four bracket textures (`+0x1a4` to `+0x1b0`) are loaded;
  2. the client mode's virtual at `+0x70` says yes (the getter at `0x1028a0a0` returns the client
     mode);
  3. `C_BasePlayer::GetLocalPlayer( -1 )` isn't null;
  4. the `crosshair` cvar (`0x109e3d34`, its int value at `+0x30`) isn't 0;
  5. the coop radial menu isn't open (`0x103bf030` looks up the `CRadialMenu` HUD element);
  6. the player's observer mode (player virtual `+0x514`, for the active split-screen slot) is
     2 (in eye), or it observes nobody, or itself;
  7. `CHudElement::ShouldDraw` (the HUD's hide bits: dead, cutscenes, the `HIDEHUD` inputs);
  8. the engine isn't drawing the loading picture (engine client virtual `+0x6c`).
- **Signature (Windows):** `57 8B F9 83 BF ? ? ? ? 00 74 ? 83`,
  from the start, unique in the module (checked on the file); the bridge also requires exactly one
  vtable slot, which it replaces with a call-through that keeps the answer.
- **Linux** (#968): `portal2/bin/linux32/client.so`, SHA-256
  `4fac338d52f587c0582eae527e6f1ecb000dbed19d160e75209b60bf3e603d76` (Portal 2 build 27196539,
  the build the Windows file above is from), analysed in IDA 9 (headless idalib); the module is
  stripped. The RTTI name `13CHUDQuickInfo` (`0x12e541c`) leads to its typeinfo (`0x12e542c`,
  two bases: `11CHudElement` at offset 0, `N4vgui5PanelE` at `0x34`) and to the primary
  vtable, CHudElement's part, whose functions start at `0x12e5838`. `CHUDQuickInfo::ShouldDraw`
  is slot 12 there, `0x12e5868` -> `0xbc6e70`: the Windows slot 11 plus one, as the Itanium ABI
  gives a class two destructor slots. It's cdecl (`this` on the stack). It checks the same
  things in the same order:
  1. the bracket textures at `+0x1a4`, `+0x19c`, `+0x1a8` and `+0x1a0`;
  2. the client mode's virtual at `+0x74`, the Windows `+0x70` shifted by the same extra slot;
  3. `GetLocalPlayer( -1 )`;
  4. the `crosshair` cvar's int at `+0x30`;
  5. the radial menu (`0xd486f0`);
  6. the observer mode, through player virtual `+0x608` for the split-screen slot from engine
     client virtual `+0x1fc`, and the observer target (`+0x16a0`);
  7. `CHudElement::ShouldDraw` (`0xb1a010`);
  8. engine client virtual `+0x6c`, negated.
- **Signature (Linux):** `57 56 53 8B 5C 24 10 8B 83 ? ? ? ? 85 C0 74 ? 8B`,
  from the start through the first texture's test: one match in `client.so` (IDA's byte search),
  and one vtable slot holds the function (`0x12e5868`). The field offset and the branch length
  are wildcarded.
- **Not covered by it:** the pause menu. Observed in game: the answer stays yes with the pause menu
  open, so the feature also hides while `game_state_t::m_paused` is set. Whether Paint draws
  nothing without a weapon wasn't settled from the code: Paint reads the active weapon at its
  start (`0x1028bb40`, player virtual `+0x3c8`), and the quickhud already draws no side without
  a portal gun.
- **Observed in game** (`tests/game/crosshair_game_draws.cfg`, Windows): yes in
  sp_a2_laser_intro with the gun, no while the player wakes up at the start of sp_a1_intro1
  (after a moment of yes as the level starts), unchanged with the pause menu open.
- **Observed in game** (same script, Linux, a hidden copy under Xvfb, #968): the hook installs
  and forwards both answers: yes for a moment as sp_a1_intro1 starts, then no. In
  sp_a2_laser_intro this copy answered no throughout, also after `give weapon_portalgun`; a build
  without the Linux signature (no hook) captured the same frame with no stock crosshair either,
  so that's the game's own answer in this setup, not the hook's.
- **Confidence:** `observed` for the function, slot and the checks' order (bytes and pseudocode of
  the callees); `inferred` for the names of the client mode and engine virtuals, from what the
  public SDK's `hud_quickinfo.cpp` checks. Evidence bundle:
  `research/rea/crosshair_should_draw_957.evidence.json` (gitignored).

### Everything that hides the crosshair (#1001)

Read on the same Windows `client.dll` as #957 (SHA-256 `6435058…a8f`) with REA (Ghidra 12.1),
from `CHUDQuickInfo::ShouldDraw` and Paint. No new signature or offset: the client reads only what
the #957 hook already returns, and the `hud_quickinfo` console variable by name.

- **Holding an object.** ShouldDraw's client mode check (step 2 above) is
  `ClientModePortalNormal::ShouldDrawCrosshair`, `0x1028a260`, slot `+0x70` of the client mode
  vtable `0x107bf404` (the objects at `0x10a08070`, one per split-screen slot, handed out by the
  getter `0x1028a0a0`). It says no while `GetLocalPlayer( -1 )`'s byte at `+0x1fd4` is set, and
  otherwise calls the base's, which always says yes (`0x1011d9e0`). The receive table built at
  `0x10276f80` names that field: `C_Portal_Player::m_bIsHoldingSomething` (`push 0x1fd4` next to
  its name). So the #957 hook already sees it.
- **HUD hide bits.** `CHudElement::ShouldDraw` (`0x10130430`) asks `CHud::IsHidden`
  (`0x1012d1a0`) with the element's bits, `0x100` (`HIDEHUD_CROSSHAIR`, set by the constructor).
  The bits come from the player's `m_iHideHUD` (`+0x13e0`) or the `hidehud` variable; `0x4`
  (`HIDEHUD_ALL`) hides every element. Cutscene cameras and map logic that hide the HUD go this
  way. `HIDEHUD_PLAYERDEAD` (`0x10`) isn't among the element's bits.
- **The rest of ShouldDraw** (the list above): the bracket textures, `crosshair 0`, the coop
  radial menu (pings and gestures), the observer mode and target (spectating the partner) and the
  loading picture.
- **Paint** (`0x1028bb40`, Panel vtable `0x107c053c` slot 100, reached only through the table):
  the dots are drawn whenever Paint runs and there's a local player, in white with alpha 255
  minus the screen fade's (view effects `GetFadeParams`, vtable `0x1078de24` `+8`). Nothing in it
  reads a held object, a zoom or a taunt. The brackets also need:
  1. an active weapon (player virtual `+0x3c8`) that is a `CWeaponPortalgun` (RTTI cast);
  2. `hud_quickinfo` (`0x10a0824c`, int at `+0x30`) not 0;
  3. the gun able to fire at least one portal (`0x103de820`, `0x103de830`).
  `hud_quickinfo_swap` (`0x10a082a4`) swaps which side is which colour.
- **What the client does:** the crosshair and portal indicator draw only while the #957 hook says
  yes and the game isn't paused; the portal indicator also needs the portal gun able to fire a side
  (as before) and `hud_quickinfo` on, read through `crosshair_sources_t::m_quickinfo`, never set.
  Neither function checks a zoom, so zooming keeps both (not checked in game).
- **Observed in game** (Windows, hidden runs): `tests/game/crosshair_held_object.cfg` (a cube
  picked up and dropped in sp_a1_intro2: the hook says no while it's held, the stock dots and the
  custom crosshair are gone, both back after the drop); `tests/game/quickhud_hidden_start.cfg` (the
  setting saved on: no stock brackets from the first frame, `hud_quickinfo` still 1).
- **Confidence:** `observed` for the functions, the field name and the checks (disassembly, the
  receive table); `inferred` for the names of the view effects call and the hide bits, from the
  public SDK's `hud.cpp` and `shareddefs.h`. Evidence bundle:
  `research/rea/crosshair_hide_rules_1001.evidence.json` (gitignored).

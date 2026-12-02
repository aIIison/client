# Challenge mode HUD: the game's own timer panel

Issue #492: the `stock_cm_timer` row (`src/fixes/stock_cm_timer.cpp`). Format: [README](README.md).
Read with REA (Ghidra provider) on a copy of the shipped `client.dll`
(`research/rea/bin399/client.dll`, the same file as below); the RTTI walk and the byte count were
done with a script (pefile) on a second copy (`research/rea/bin/cm-hud-492/client.dll`) and every
hit was opened in REA. The evidence bundle is `research/rea/cm_hud-492.json` (9 records). No
Linux binaries were on the machine: Linux is #514.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | build 23973718, image base `0x10000000`; same file as in coop_hud.md |
| Linux | `portal2/bin/linux32/client.so` | n/a | not analysed, #514 |

## The panel

The Portals and Time counters a challenge mode chamber shows are one HUD element,
`CHUDChallengeStats` (the string at `0x10816f18`, its RTTI name `.?AVCHUDChallengeStats@@`). Its
layout comes from `resource/ui/hud_challenge_stats_panel.res` (`0x10816f2c`) with the labels
`TimeCountLabel` and `PortalCountLabel`; it formats the time with `%02d:%02d`. It has no cvar of
its own: its one console command, `hud_set_challenge_font_color r g b`, only changes the colour.
So the cleanest way to hide it is its draw test, as for the coop score panel (coop_hud.md).

---

### `cm_stats_should_draw`

- **Module:** `client.dll` (Windows).
- **Function:** the panel's draw test, `CHUDChallengeStats::ShouldDraw`, at `0x103b1b40` (RVA
  `0x3b1b40`). It calls the panel's own challenge mode test (`0x103b19b0`, `this` in ecx) and, when
  that says yes, tail-jumps to the `CHudElement` base's draw test `0x101305b0` (the one that walks
  the element's hidden bits, coop_hud.md); otherwise it returns false. The challenge mode test
  asks the game rules (the global `0x109a9ccc`, its slot at `+0x84`, and the Portal game rules'
  slot at `+0xc0` through a dynamic cast), then compares the current map's name with the one the
  panel last saw (a copy at `+0x1d8`), refreshes its state when the map changed and returns a
  cached byte at `+0x258`. Calling it every frame is what the stock game does.
- **Used by:** `src/fixes/stock_cm_timer.cpp: StockCmTimer::install` (#492). The row replaces the
  function's one vtable slot (`Module::unique_slot`), calls the original and keeps its yes only
  while the row is on.
- **Signature (Windows):** `56 8B F1 E8 ? ? ? ? 84 C0 74 08 8B CE 5E E9 ? ? ? ? 32 C0 5E C3`, the
  whole function (24 bytes); the wildcards are the call to the challenge mode test and the tail
  jump's displacement.
- **Signature (Linux):** none yet, port issue #514. `cm_stats_should_draw` is null there, the row
  is unavailable and `p2sr_status` says the panel shows as the game has it.
- **Matches:** 1 in `client.dll` (script byte count). The function's address is stored once in
  the module, at `0x10817370` (REA xrefs list only that reference).
- **How found:**
  1. The RTTI name `.?AVCHUDChallengeStats@@` gives the type descriptor `0x109495c8`. Its three
     complete object locators give three vtables: the panel's primary one at `0x10817344`
     (offset 0), and two for later bases (offsets `0x38` and `0x264`).
  2. `CHudElement` is the primary base here: the primary vtable lines up with `CHudElement`'s own
     (`0x1077203c`, coop_hud.md step 3) in slots 0 to 3 and 10 to 17. Slot 10 is the same GetName
     (`0x1056e4f0`), slot 12 the same IsActive (`0x1060bbc0`), and slot 11, the base's draw test
     `0x101305b0`, is replaced by `0x103b1b40` (at `0x10817370`). Slots 4, 5 and 8 are the panel's
     own overrides of base stubs, not needed here.
  3. The function at `0x103b1b40` ends in a jump to `0x101305b0`, the base draw test, as an
     override that adds a condition does.
- **Evidence:** `procedure_pseudo_code` of `0x103b1b40` (`ev_d5dff57e137e`) and of `0x103b19b0`
  (`ev_c0849cc44d57`); `procedure_assembly` of `0x103b1b40` (`ev_25c7dbb59114`); `read_bytes` of
  the function (`ev_fc859466e933`) and of the primary vtable's first 18 slots (`ev_b1e9367f6203`);
  `xrefs` to `0x103b1b40` (`ev_a39b7079b698`, one: `0x10817370`). Bundle
  `research/rea/cm_hud-492.json`.
- **Confidence:** `observed` for the vtable, the slot and the function; `inferred` that slot 11 is
  ShouldDraw (the base vtable's neighbours, the SDK's `hudelement.h` order, and the tail call to
  the base's slot 11), confirmed in game below.
- **Status:** `verified in game` on Windows (2026-12-02, one hidden run):
  `tests/game/stock_cm_timer.cfg` in a challenge mode attempt of `sp_a1_intro3` logs, after the
  map loads and not before, `stock_cm_timer: the challenge mode timer panel asked to draw and
  was kept hidden` with the row off, `... the challenge mode timer panel draws` once it is switched
  on, and the hidden line again when it is switched off. Linux: #514.
- **Risks:** a game update that changes the function's bytes or adds a second reference to it:
  then the signature or `unique_slot` fails, the row is unavailable, the panel shows as stock and
  `p2sr_status` says why. Another tool that hooks the same slot after us wins ("a later owner
  wins"); ours then never runs and the panel draws as that tool decides.

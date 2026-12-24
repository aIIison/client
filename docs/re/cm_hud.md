# Challenge mode HUD: the game's own timer panel

Issue #492: the `stock_cm_timer` row (`src/fixes/visuals/stock_cm_timer.cpp`). Format: [README](README.md).
Read with REA (Ghidra provider) on a copy of the shipped `client.dll`
(`research/rea/bin399/client.dll`, the same file as below); the RTTI walk and the byte count were
done with a script (pefile) on a second copy (`research/rea/bin/cm-hud-492/client.dll`) and every
hit was opened in REA. The evidence bundle is `research/rea/cm_hud-492.json` (9 records). Linux
(#514): a copy of the shipped `client.so` read with IDA 9 (headless), every match checked with a
byte scan of the whole file.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | build 23973718, image base `0x10000000`; same file as in coop_hud.md |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c3a12eeb9bfa6b6befe6340da20820287c9ac06189755515555fa8143` | as in coop_hud.md (#347) |

## The panel

The Portals and Time counters a challenge mode chamber shows are one HUD element,
`CHUDChallengeStats` (the string at `0x10816f18`, its RTTI name `.?AVCHUDChallengeStats@@`). Its
layout comes from `resource/ui/hud_challenge_stats_panel.res` (`0x10816f2c`) with the labels
`TimeCountLabel` and `PortalCountLabel`; it formats the time with `%02d:%02d`. It has no cvar of
its own: its one console command, `hud_set_challenge_font_color r g b`, only changes the colour.
So the cleanest way to hide it is its draw test, as for the coop score panel (coop_hud.md).

---

### `CHUDChallengeStats::ShouldDraw` (`src/source_sdk/client/hud.h`)

- **Module:** `client.dll` (Windows).
- **Function:** the panel's draw test, `CHUDChallengeStats::ShouldDraw`, at `0x103b1b40` (RVA
  `0x3b1b40`). It calls the panel's own challenge mode test (`0x103b19b0`, `this` in ecx) and, when
  that says yes, tail-jumps to the `CHudElement` base's draw test `0x101305b0` (the one that walks
  the element's hidden bits, coop_hud.md); otherwise it returns false. The challenge mode test
  asks the game rules (the global `0x109a9ccc`, its slot at `+0x84`, and the Portal game rules'
  slot at `+0xc0` through a dynamic cast), then compares the current map's name with the one the
  panel last saw (a copy at `+0x1d8`), refreshes its state when the map changed and returns a
  cached byte at `+0x258`. Calling it every frame is what the stock game does.
- **Used by:** `src/fixes/visuals/stock_cm_timer.cpp: StockCmTimer::install` (#492). The row replaces the
  function's one vtable slot (`Module::unique_slot`), calls the original and keeps its yes only
  while the row is on.
- **Signature (Windows):** `56 8B F1 E8 ? ? ? ? 84 C0 74 08 8B CE 5E E9 ? ? ? ? 32 C0 5E C3`, the
  whole function (24 bytes); the wildcards are the call to the challenge mode test and the tail
  jump's displacement.
- **Signature (Linux):** `client.so` `0xd26100` (#514):
  `53 83 EC 14 8B 5C 24 1C 53 E8 ? ? ? ? 83 C4 10 84 C0 75 0B 83 C4 08 31 C0 5B C3 8D 74 26 00 89 5C 24 10 83 C4 08 5B E9 ? ? ? ? 66 90 90 B8`
  (one match).
  - The body does the same as on Windows, cdecl with `this` on the stack: it calls the panel's
    challenge mode test `0xd25b20` (the game rules' slot at `+0x88`, one later than on Windows,
    the `C_PortalGameRules` dynamic cast, the map name copy at `+0x1d0` and the cached byte at
    `+0x250`) and, on a yes, tail-jumps to the base draw test `0xb1a000`, which many other
    HUD elements' draw tests also end in.
  - It is slot 12 of the panel's primary vtable. The typeinfo name `18CHUDChallengeStats`
    (`0x13de2d0`) belongs to the typeinfo `0x13de2e8`, which two vtables point at: the panel's
    own (offset to top 0, entries from `0x13deb2c`) and a later base's (offset to top `-0x34`,
    entries from `0x13dec0c`). `CHudElement` is the primary base here, as on Windows: slot 11 of
    the primary vtable is `0xa0f0c0`, the base GetName (coop_hud.md), and slot 12, at
    `0x13deb5c`, holds `0xd26100`. GCC emits no this-adjusting copy, since the override belongs
    to the primary base; `0xd26100`'s only reference is that slot.
  - The 41 bytes of the function alone match twice: `0xea2b60`, another class's draw test with
    the same shape (its own test `0xea2af0`, a tail jump to `0xea2a40`), which IDA finds no
    reference to. The signature adds the alignment and the start
    of the next function (`mov eax, 0x13de1b4`), which makes it one match.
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
  on, and the hidden line again when it is switched off. Linux (#514, 2026-12-02): the same run
  on a hidden Linux copy under WSL (virtual X display, `-ip 127.0.0.1`, no sound) logs the same
  three lines in the same order.
- **Risks:** a game update that changes the function's bytes or adds a second reference to it:
  then the signature or `unique_slot` fails, the row is unavailable, the panel shows as stock and
  `p2sr_status` says why. Another tool that hooks the same slot after us wins ("a later owner
  wins"); ours then never runs and the panel draws as that tool decides.

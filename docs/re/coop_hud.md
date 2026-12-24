# Coop HUD: the score panel and SAR's chat lines

Issue #335: the `hide_coop_score` and `hide_sar_chat` rows (`src/fixes/coop/hide_coop_score.cpp`,
`src/fixes/coop/hide_sar_chat.cpp`). Format: [README](README.md). All of it was read with REA
(Ghidra provider) on a copy of the shipped `client.dll`; byte counts and vtable walks were done
with a script (pefile and capstone) on the same copy and every hit was opened in REA. The
evidence bundle is `research/rea/coop_hud-335.json` (40 records). SAR was only used to learn
that such a panel and such chat lines exist; nothing here comes from its code. The Linux lines
(#347) were read with IDA (idalib) on a `client.so` copied out of a native Linux install under
WSL; the module has no names for these functions, so each was found through its class's RTTI or
a string, as on Windows.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | build 23973718, image base `0x10000000`; same file as in fov.md |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c…` (full hash in [coop.md](coop.md)) | #347; the same copy as coop.md and steam_ugc.md |

---

### `CHudMultiplayerBasicInfo::ShouldDraw` (`src/source_sdk/client/hud.h`)

- **Module:** `client.dll` (Windows).
- **Function:** the coop score panel's draw test, `CHudMultiplayerBasicInfo::ShouldDraw`, at
  `0x103b2d00` (RVA `0x3b2d00`). It answers yes only while a game-rules style object (global
  `0x109a9ccc`, its slot at `+0x84`) says so and the engine interface at `0x10a0af88` (its slot at
  `+0x10c`) says no; it never reads `this`.
- **Used by:** `src/fixes/coop/hide_coop_score.cpp: HideCoopScore::install` (#335). The fix replaces
  the function's one vtable slot (`Module::unique_slot`) and answers no while the row is on.
- **Signature (Windows):** `8B 0D ? ? ? ? 85 C9 74 28 8B 01 8B 90 84 00 00 00 FF D2 84 C0 74 1A 8B 0D ? ? ? ? 8B 01 8B 90 0C 01 00 00 FF D2 84 C0 75 06 B8 01 00 00 00 C3 33 C0 C3`,
  the whole function; the wildcards are the two globals.
- **Signature (Linux):** `client.so` `0xd29eb0` (#347):
  `A1 ? ? ? ? 85 C0 74 3F 83 EC 18 8B 10 50 FF 92 88 00 00 00 83 C4 10 84 C0 75 0C 31 C0 83 C4 0C C3 8D B6 00 00 00 00 A1 ? ? ? ? 83 EC 0C 8B 10 50 FF 92 10 01 00 00 83 C4 10 83 F0 01 83 C4 0C C3 8D 74 26 00 90 31 C0 C3 8D 74 26 00 90 53 83 EC 20`
  (one match).
  - The body does the same as on Windows. The two interface slots are one later, `+0x88` and
    `+0x110`, because GCC's vtables carry two destructors.
  - It is slot 12 of the panel's `CHudElement` vtable. The typeinfo name
    `24CHudMultiplayerBasicInfo` (`0x13e13b0`) belongs to the typeinfo `0x13e13cc`, which two
    vtables point at: the panel's own (offset to top 0, entries from `0x13e1c7c`) and the
    `CHudElement` one (offset to top −388, so `+0x184`, entries from `0x13e2044`). Slot 11 of the
    latter is `0xa0f0c0`, the base GetName that the HUD's element search (`0xb194c0`) tests for.
  - GCC emits the override twice. It overrides a function of a non-primary base, so the panel's
    own vtable gets a new last entry for it (`0x13e2038`, holding `0xd29e60`), and the
    `CHudElement` slot gets a this-adjusting copy. The function never reads `this`, so the copy
    has the same bytes. The HUD calls ShouldDraw through `CHudElement` pointers, so the hook
    goes on `0xd29eb0`.
  - The body alone matches twice (`0xd29e60` and `0xd29eb0`, which follow each other). The
    signature ends with the padding and the first bytes of the next function
    (`push ebx; sub esp, 0x20` at `0xd29f00`): the first copy is followed by the second
    one's `mov eax, …` instead. Each address is stored once in the module.
- **Matches:** 1 in `client.dll` (script byte count). The function's address is stored once in
  the module, at `0x108179e0`.
- **How found:**
  1. String `CHudMultiplayerBasicInfo` at `0x10817894` and the RTTI name
     `.?AVCHudMultiplayerBasicInfo@@` at `0x10949618` (`ev_bd6e7c2ed0df`).
  2. The type descriptor (`0x10949610`) is referenced by four RTTI records (`ev_fb495a06ff58`).
     Their complete object locators give three vtables: the panel's own at `0x10817a04`
     (offset 0), the `CHudElement` base's at `0x108179b4` (offset `0x188`) and a third base's.
  3. `CHudElement`'s layout comes from its own vtable (type descriptor `0x10929078`, vtable
     `0x1077203c`): slot 10 returns the field at `+0x18` (the element's name: GetName),
     slot 11 is the base draw test `0x101305b0` (it walks the element's hidden-bits list) and
     slot 12 returns the byte at `+0xc` (IsActive), the order of the public SDK's `hudelement.h`.
  4. In the panel's `CHudElement` vtable (`ev_ccdb3e249bce`), slot 11 (`0x108179e0`) holds
     `0x103b2d00`; every other slot from 5 to 10 is the base's or an empty stub. Its pseudocode is
     `ev_f5d251add19e`.
- **Confidence:** `observed` for the vtable, the slot and the function; `inferred` that slot 11 is
  ShouldDraw (from the base vtable's neighbours and the SDK order), confirmed in game below.
- **Status:** `verified in game` on Windows: `tests/game/coop_hud.cfg` in `mp_coop_doors`
  (splitscreen) logs `hide_coop_score: the coop score panel asked to draw and was kept hidden`
  while the map loads. Linux: see "Linux test" below.
- **Risks:** a game update that changes the function's bytes or adds a second reference to it:
  then the signature or `unique_slot` fails, the row stays unavailable and `p2sr_status` says the
  panel shows in coop.

### `CHudChat::MsgFunc_SayText2` (`src/source_sdk/client/hud.h`)

- **Module:** `client.dll` (Windows).
- **Function:** `CHudChat`'s handler of the `SayText2` user message, a player's chat line, at
  `0x10138000` (RVA `0x138000`). It reads the sender's index and a chat flag (a byte each),
  then five strings: the format (a localization token, looked up), the sender's name, the text and two more parameters. It builds the line through the localizer,
  shows it with the chat HUD's print method (slot 22, `+0x58`) and, when the chat flag is set,
  prints it to the console with `Msg`. Dropping the call drops both.
- **Used by:** `src/fixes/coop/hide_sar_chat.cpp: HideSarChat::install` (#335). The fix replaces the
  handler's one vtable slot (`Module::unique_slot`), reads the text from a copy of the
  `bf_read`'s state and skips the original for SAR's lines.
- **Signature (Windows):** `55 8B EC 81 EC 04 0F 00 00 53 56 8B 75 08 89 4D FC 8B 4E 14 57 83 F9 08 7C 60`,
  from the first byte to the first test of the bits left (esi holds the `bf_read`).
- **Signature (Linux):** `client.so` `0xb294f0` (#347):
  `55 57 56 53 81 EC 1C 1B 00 00 8B 9C 24 34 1B 00 00 8B 43 14 8B 53 10 83 F8 07 89 54 24 04 0F 8F ? ? ? ? 8B 73 1C 8B 4B 18`.
  - It covers the prologue, up to the loads of the `bf_read`'s next word and end. `ebx` holds
    the `bf_read`, the second stack argument after `this`.
  - One match. The address is stored once, at `0x12bd4a8`: slot 35 of `CHudChat`'s primary
    vtable (typeinfo `0x12bc6f0`, offset to top 0, entries from `0x12bd41c`).
  - Found the same way as on Windows. `SayText2` (`0x1204ffe`) is registered in `0xb28c50` with
    the static callback `0xb28bd0`. That callback finds the element named `CHudChat` (through
    `0xb194c0`) and calls its `+0x8c`.
  - The body reads the same message as on Windows: two inlined byte reads, the format string,
    the sender's name and the text (the third string), then two more strings. The line goes to
    the chat HUD's print method (`+0x64`), and to the console with `Msg` when the chat flag is
    set.
- **Matches:** 1 in `client.dll` (script byte count). The address is stored once, at `0x107751cc`:
  slot 28 of `CHudChat`'s vtable `0x1077515c` (`ev_20bc5aaf5e6e`); slot 27 (`0x10138320`) is the
  `SayText` handler.
- **How found:** the strings `SayText` and `SayText2` (`ev_ed4d058dbe6f`) are pushed in
  `CHudChat`'s Init (`0x10137c90`, `CHudChat` vtable slot 4) with a static callback each. The
  `SayText2` callback `0x10137c30` (`ev_34aa47094676`) finds the `CHudChat` element by name and
  calls its slot at `+0x70`, which is `0x10138000`; its pseudocode is `ev_e5a2e9e1eaea`. The
  three string reads after the two bytes each go through `bf_read::ReadString` (`0x10634870`);
  the third string is the text.
- **Confidence:** `observed`.
- **Status:** `verified in game` on Windows: in `tests/game/coop_hud.cfg`, `say "&^!$..."` is
  logged as hidden and not printed, `say "p2sr normal chat line"` is printed as chat, and with
  the row off a SAR line is printed again. Linux: see "Linux test" below.
- **Risks:** as above; a failed match leaves SAR's lines in chat, and `p2sr_status` says so. A
  message the fix can't read is shown, as the game would show it.

### `bf_read::m_nInBufWord`, `bf_read::m_nBitsAvail`, `bf_read::m_pDataIn`, `bf_read::m_pBufferEnd`

- **Module:** `client.dll` (Windows); the `bf_read` the handler gets.
- **Function:** the reader's state, as the handler's inlined byte reads and
  `bf_read::ReadString` use it: `+0x10` the buffered word, whose unread bits are at the bottom
  (a byte is `word & 0xff`, then `word >>= 8`); `+0x14` how many of its bits are left; `+0x18`
  the next 32-bit word to load; `+0x1c` the end of the words. A word is loaded while the next
  pointer is below the end; at the end the reader marks an overflow. `+0x4` is the overflow flag.
  This matches the field order of `CBitRead` in the public Alien Swarm SDK's `bitbuf.h`.
- **Used by:** `src/fixes/coop/hide_sar_chat.cpp: HideSarChat::hides`, which copies the four fields
  and reads with `read_byte` (lowest bit first, a word at a time). The game's `bf_read` is never
  written.
- **Signature (Windows):** offsets `0x10`, `0x14`, `0x18`, `0x1c`.
- **Signature (Linux):** the same offsets (#347), read in the handler at `0xb294f0`:
  - its inlined byte reads take the word at `+0x10` and the bits left at `+0x14`;
  - a word is loaded from `+0x18` while it isn't past `+0x1c`;
  - past the end, the reader sets the byte at `+0x4`.
- **How found:** the handler's pseudocode `ev_e5a2e9e1eaea` (the two inlined byte reads) and the
  start of `ReadString` at `0x10634870` (script disassembly, the same accesses).
- **Confidence:** `observed`.
- **Status:** `verified in game` on Windows (the test above reads the text correctly).
- **Risks:** a changed layout reads garbage: then no SAR prefix matches and every line is shown.

## Linux test

2026-12-01 (#347), a hidden Linux copy under WSL (virtual X display, `-ip 127.0.0.1`, no sound):
`tests/game/coop_hud.cfg` with shorter waits, because the hidden copy runs at a few frames per
second and the test mode stops at 300 s. The test passed:
- `p2sr_status` shows both rows `active`;
- `hide_coop_score: the coop score panel asked to draw and was kept hidden` was logged in
  `mp_coop_doors`;
- the SAR sync line was logged as hidden and never printed as chat;
- the normal line was printed twice (once per splitscreen player's chat HUD);
- with `hide_sar_chat 0`, the SAR line was printed again.

## What SAR sends

Learned from SAR's behaviour, not its code: SAR syncs coop partners through `say`. Each sync
message starts with one of `&^!$`, `&^!%`, `&^?$`, `&^?%` (start or continuation, for blue or
orange) or `&^@$` (its reply to a hello), and it announces itself with
`Hello! I have SourceAutoRecord, a plugin mainly used for speedrunning.`, its name wrapped in
`\x07` colour codes. `sar_chat_line` hides a text that starts with one of the prefixes, or that
is the hello once control characters are left out. A text with those bytes later on is kept.

Older SAR versions (read from SAR's public tags, not its code) said the same sync messages,
split (`srtimer`) and toast messages included, in a plain format: `!SAR:`, then the message type
(lower case letters, digits, `-`, `_`; for example `srtimer`, `nettoast`, `__sync`), a `:` and
the payload, where each byte is a letter or digit, or `#` and two upper case hex digits. SAR
1.12.2.2 to 1.12.4 (April to August 2021) sent `!SAR:<type>:<payload>`. SAR 1.12.5 (January
2022) to 1.13.0-pre3 (February 2024) put the sender first, `!SAR:b:<type>:<payload>` for blue and
`!SAR:o:...` for orange. 1.13.0-pre4 (April 2024) moved to the `&^` prefixes above. `sar_chat_line`
hides a text that is exactly one of those shapes, with at most one line end after it; a text with
a space, a lower case hex digit, a missing type or anything after the payload is kept. The
current SAR's own mtrigger text (`sar_mtrigger_legacy`) is printed only on the player's own
screen, never said, so there's nothing to hide.

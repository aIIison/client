# Chat

Issue #989: the client's own chat feed and chat box. The client needs every line the game's chat
HUD prints, and the say and say_team binds that open the game's chat box, so both go to its own
chat instead. Format: [README](README.md). All of it was read with REA (Ghidra 12.1.2 provider)
on a copy of the shipped `client.dll`; the bundle is `research/rea/chat-989.evidence.json`
(the records re-run in its last session). Evidence IDs are the first 12 hex digits. The bulk
vtable walks (slot listings, the RTTI locator, direct-call scans) were checked with a local
pefile and capstone script on the same copy, as earlier notes did.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` | image base `0x10000000`; the build `docs/re/crosshair.md` and `coop.md` use |
| Linux | `portal2/bin/linux32/client.so` | not read | port issue (below) |

The design choice: no byte signatures. `CHudChat` has RTTI, so the takeover finds its vtable by
the type name (`memory/rtti.h`) and swaps two slots. One vtable serves every chat HUD, so split
screen's second player's chat goes the same way.

---

### CHudChat's vtable

- **Module:** `client.dll` (Windows).
- **Function:** the complete-object vtable of `CHudChat` at `0x10774184` (RTTI type
  `.?AVCHudChat@@`, its locator at `0x108ec648`), 37 slots. The base `CBaseHudChat` has its own
  at `0x1077326c`. The slots read: 21 `0x101326b0`, 22 `0x10135630`, 23 `0x10135e60`,
  24 `0x10135180`, 25 `0x10133e70`, 26 `0x10661fb0`, 27 `0x10138050`, 28 `0x10137d30`,
  29 `0x10134d50`, 30 `0x10684fb0`.
- **Used by:** `src/frontend/signatures_windows.cpp` (`chat_type`, `chat_printf_slot`,
  `chat_start_message_mode_slot`), `src/frontend/chat_takeover.cpp: ChatTakeover::hook`.
- **Signature (Windows):** `chat_type = ".?AVCHudChat@@"`, slots 22 and 23.
- **Signature (Linux):** none yet (#998). The SayText2 handler sits at slot 35 of the Linux vtable
  (`docs/re/coop_hud.md`) against 28 here, and the slots before it don't line up one for one, so
  22 and 23 can't be carried over by an offset. `chat_type` stays null: the takeover reports
  unsupported and the game's own chat stays.
- **Matches:** one type descriptor, one complete-object locator, one vtable.
- **How found:** the type name `.?AVCHudChat@@` → its descriptor → the locator that points at it
  → the vtable after the locator's pointer. Slot 28 is the SayText2 handler `hide_sar_chat`
  already finds by signature (`docs/re/coop_hud.md`), which ties the vtable to the chat HUD.
- **Evidence:** `read_bytes` ev_952606355f36 (slots 21 to 30), `procedure_pseudo_code`
  ev_bad2f4a01e98 (slot 28, the SayText2 handler calls slot 22 with filter 0 and then `Msg`s the
  line when the chat flag is set).
- **Confidence:** observed (Windows).
- **Status:** verified (Windows, static).
- **Risks:** a client update that changes the class. The lookup fails closed: no vtable, no hook,
  p2sr_status lists `chat_takeover unavailable: the client's CHudChat wasn't found`.

### CHudChat::ChatPrintf (slot 22)

- **Module:** `client.dll` (Windows).
- **Function:** `0x10135630`, a cdecl varargs method `( this, int player, int filter,
  const char* format, ... )`. It formats into a 4096-byte buffer, drops a trailing line end and
  leading control characters, returns when the chat has no history panel (`this+0x1d0`), then
  applies the filter: a non-zero filter with bit `0x1` (join and leave) or `0x10` (team change)
  never shows; any other non-zero filter shows only when it shares a bit with slot 30's flags
  (`cl_chatfilters`, default 31, registered at `0x106efdc0`). It then colours the sender's name
  (player 0 is "Console") and adds the line to the history panel. It doesn't print to the
  console; the SayText2 handler does that itself.
- **Used by:** `ChatTakeover::ChatPrintf`, which formats the same way, hands the line, the player
  and the filter to `features/chat` and calls the original with `"%s"` only when the client's
  chat doesn't take it. `chat_logic.cpp: judge_line` mirrors the filter above.
- **Callers:** slot 21 (`0x101326b0`, `Printf( filter, format, ... )`, player 0), the SayText2
  handler (slot 28), and `ClientModeShared`'s `player_changename` event, which localizes
  `#game_player_changed_name` ("Player %s1 changed name to %s2") and prints it through slot 21
  with filter 2. No direct call reaches `0x10135630` (a scan for `E8`/`E9` to it finds none), so
  the slot sees every line.
- **Evidence:** `procedure_pseudo_code` ev_77d842057ae7.
- **Confidence:** observed (Windows).
- **Status:** verified (Windows, static).

### CHudChat::StartMessageMode (slot 23)

- **Module:** `client.dll` (Windows).
- **Function:** `0x10135e60`, thiscall `( int mode )`, `ret 4`: stores the mode at `this+0x208`
  (1 say, 2 say_team), shows the entry line with keyboard and mouse input, centres the cursor
  and runs `gameui_preventescapetoshow`.
- **Caller:** `ClientModeShared::StartMessageMode` (`0x100e6e90`, slot 21 of
  `ClientModePortalNormal`), which `KeyInput` (`0x100e77b0`) calls for a key bound to
  `messagemode` / `say` (1) or `messagemode2` / `say_team` (2). It returns at once when
  `gpGlobals->maxClients` (`0x1092937c`, `+0x14`) is 1, so the chat box only opens with two
  players (coop, split screen), as in the stock game; otherwise it jumps to its chat element's
  slot 23 (`this+0x14`, `vtable+0x5c`).
- **Used by:** `ChatTakeover::StartMessageMode`, which opens the client's chat box for the mode
  and skips the original when it opens.
- **Evidence:** `procedure_pseudo_code` ev_b6c1873c3321 (`0x10135e60`), ev_d1702c9e4125
  (`0x100e6e90`), ev_cb4800e3bbf0 (`KeyInput`); `search_strings` ev_549df0f5e80e
  (`messagemode`); `xrefs` ev_adc1e952522f and `resolve_containing_procedure` ev_614fa185cd02
  (the string's use in `KeyInput`).
- **Confidence:** observed (Windows).
- **Status:** verified (Windows, static).

## What the client keeps out

`features/chat/chat_logic.cpp: judge_line`:
- the game's own filters, as above (join and leave, team change, `cl_chatfilters`);
- a name change (filter 2) that names a name the client just gave or took back: the recorded
  partner taking the runner's name in Solo Co-op and giving it back (#855, `name2`);
- a player's line whose message is one of SourceAutoRecord's sync lines (`sar_chat_line` from
  `fixes/hide_sar_chat`, which still drops them before they reach the console).

## Linux

Port issue #998: the Linux slots of `CHudChat` (`8CHudChat`) for ChatPrintf and StartMessageMode, from
`client.so`'s symbols.

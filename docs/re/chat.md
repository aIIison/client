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
| Linux | `portal2/bin/linux32/client.so` | `4fac338d52f587c0582eae527e6f1ecb000dbed19d160e75209b60bf3e603d76` | build 27196539, as `crosshair.md`; read in IDA 9 (headless idalib), stripped |

The design choice: no byte signatures. `CHudChat` has RTTI, so the takeover finds its vtable by
the type name (`util/memory/rtti.h`) and swaps two slots. One vtable serves every chat HUD, so split
screen's second player's chat goes the same way.

---

### CHudChat's vtable

- **Declared in:** `src/source_sdk/client/hud.h`.
- **Module:** `client.dll` (Windows).
- **Function:** the complete-object vtable of `CHudChat` at `0x10774184` (RTTI type
  `.?AVCHudChat@@`, its locator at `0x108ec648`), 37 slots. The base `CBaseHudChat` has its own
  at `0x1077326c`. The slots read: 21 `0x101326b0`, 22 `0x10135630`, 23 `0x10135e60`,
  24 `0x10135180`, 25 `0x10133e70`, 26 `0x10661fb0`, 27 `0x10138050`, 28 `0x10137d30`,
  29 `0x10134d50`, 30 `0x10684fb0`.
- **Used by:** `src/frontend/chat_takeover.cpp: ChatTakeover::hook`.
- **Signature (Windows):** the type name `.?AVCHudChat@@`; `ChatPrintf` is slot 22, `StartMessageMode` 23.
- **Signature (Linux):** the type name `8CHudChat`, slots 25 and 26 (#998, section Linux below).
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
  and the filter to `features/coop` and calls the original with `"%s"` only when the client's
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

### CHudChat::StopMessageMode (slot 24) and the message mode

- **Module:** `client.dll` (Windows).
- **Function:** `0x10135180`, thiscall `( bool )`: runs `gameui_allowescapetoshow`, takes the keyboard and mouse input
  off the chat and sets the mode at `this+0x208` back to 0. `StartMessageMode` set it to 1 or 2, so it is not 0 exactly
  while the box is open.
- **Used by:** `ChatTakeover::game_box_open`, which reads the field (`CHudChat::MessageMode`) of the chat HUD whose
  box the game opened last: a key of a custom action must not run while the player types. Nothing is hooked for it.
- **Linux:** slot 27 of `client.so`, `0xb237d0`, cdecl `( this, bool )`: runs `gameui_allowescapetoshow` and sets the
  mode at `this+0x1f4`, which slot 26 stores it in (below), back to 0.
- **Evidence:** `procedure_pseudo_code` ev_85824b15cb31 (`0x10135180`), ev_53b17d8529a6 (`0x10135e60`);
  `search_instructions` ev_4b117de73c30 (every use of `+0x208` in the chat's code). Linux: IDA, pseudocode of slot 27.
- **Confidence:** observed (Windows, Linux).
- **Status:** verified (Windows and Linux, static). `tests/game/game_chat_box.cfg` checks it in the game.

## What the client keeps out

`features/coop/chat_logic.cpp: judge_line`:
- the game's own filters, as above (join and leave, team change, `cl_chatfilters`);
- a name change (filter 2) that names a name the client just gave or took back: the recorded
  partner taking the runner's name in Solo Co-op and giving it back (#855, `name2`);
- a player's line whose message is one of SourceAutoRecord's sync lines (`sar_chat_line` from
  `fixes/coop/hide_sar_chat`, which still drops them before they reach the console).

## Linux

Issue #998. `client.so` is stripped, but its RTTI names stay.

- **Module:** `client.so` (Linux), the file in the table above.
- **Vtable:** the name `8CHudChat` (`0x12bc6e4`) is used by one type_info, `0x12bc6f0`. The one
  vtable whose offset-to-top is 0 points at that type_info, at `0x12bd414` (offset-to-top 0, then
  the type_info). Its functions start at `0x12bd41c`; `rtti::find_gcc_vtable` returns that
  address, and the slots below count from it. `12CBaseHudChat` has its own type_info at
  `0x12b5120`.
- **Slots read:** 24 `0xb21bf0`, 25 `0xb229f0`, 26 `0xb271f0`, 27 `0xb237d0`, 35 `0xb29500` (the
  SayText2 handler `docs/re/coop_hud.md` finds), 38 `0xb27870` (the `cl_chatfilters` flags).
  Itanium vtables have two destructor slots and order the rest differently, so this is not
  Windows plus a fixed offset: slots 22 and 23 there are 25 and 26 here, but 28 there is 35 here.
- **ChatPrintf, slot 25** (`0xb229f0`):
  - cdecl varargs `( this, int player, int filter, const char* format, ... )`, `this` on the
    stack, as `ChatTakeover::ChatPrintf` expects there;
  - the same steps as on Windows: it formats into 4096 bytes, drops the trailing line end and
    leading control characters, and returns without a history panel (`this+0x1c8`);
  - the filter: bits `0x11` never show; any other non-zero filter shows only when it shares a
    bit with slot 38's flags;
  - it names player 0 "Console" and adds the line to the history panel;
  - before adding it, it also hands the line to virtual `+4` of the object at `0x18af104`, the
    same object that `0x938cb0` gives `(time_int)` and `(time_float)` every frame. Not
    identified: inferred to be a key/value log, not the console. When the client's chat takes
    a line, the original isn't called, so that object doesn't get it either.
- **StartMessageMode, slot 26** (`0xb271f0`): cdecl `( this, int mode )`. It stores the mode at
  `this+0x1f4`, shows the entry line with the `ChatFont`, centres the cursor and ends with
  `gameui_preventescapetoshow` (the string's only use in the module, `0xb27437`), as on Windows.
- **Callers:** none direct. The only references to the two functions are three vtables
  (`0x12bc24c`/`0x12bc250`, `0x12bcf68`/`0x12bcf6c`, and CHudChat's own
  `0x12bd480`/`0x12bd484`). The SayText2 handler reaches slot 25 through `+0x64` (`0xb2967a`), so
  hooking the slot sees its lines.
- **Signature (Linux):** the type name `8CHudChat`, slots 25 and 26.
- **Matches:** one `8CHudChat` name, one type_info, one vtable with offset-to-top 0.
- **Confidence:** observed (Linux) for the vtable, the slots and both functions (Hex-Rays
  pseudocode); inferred for what the object at `0x18af104` is.
- **Status:** observed in a hidden Linux game on Doors. With the HUD off, the stock box
  opened and closed on submit and Escape. The Jump key worked again once it closed.
  With the client chat on, `tests/game/chat.ps1` checks the two messages in the feed, the
  partner rename, copy and paste, and the absence of a second copy in the stock feed.
- **Linux test setup (#2080).** A 32-bit glibc outside its usual installation needs its own
  character conversion modules. Without them here the game supplied empty text for both
  messages and the rename. The input box still worked. Pointing `GCONV_PATH` at that
  glibc's `gconv` directory in the isolated test environment restored all three lines.

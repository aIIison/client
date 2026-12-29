# Subtitles: when a voice line starts, and keeping the game's own away

The karaoke subtitles (#2014) follow the game's captions. The code is `src/engine/bridge/captions.cpp`, the
feature `src/features/subtitles/`. There is no signature: it uses the client's `DispatchUserMessage`, which the bridge
hooks anyway, and one more engine function by its slot.

Found with REA. Evidence: `ev_00ad5fb08c281090`, `ev_a80a9653cdbc9159`, `ev_671fa9294cb0c561`, `ev_f5bbdd9bdf3505e5`.

| OS | File | SHA-256 |
|---|---|---|
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` |
| Linux | `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` |

## The CloseCaption message

- **When.** The server sends user message `CloseCaption` as a voice line starts, to each player whose `closecaption` is
  1. The default is 0, and then nothing comes: 0 lines on `sp_a1_wakeup` with it off, 4 in the same time with it on.
- **Which.** The function that registers the messages (`0x102b46c0`) names 63 of them. `CloseCaption` is the 21st, so
  number 20, `CloseCaptionDirect` the 22nd. The same 63 names come in the same order on Linux ([coop.md](coop.md)).
- **What is in it.** 6 bytes. `CloseCaption`'s handler (`0x10140750`, then `0x1013fcb0`) reads:

| Bits | What |
|---|---|
| 32 | the CRC-32 of the sound entry's name in lower case |
| 15 | how long the line is, in tenths of a second |
| 1 | whether the player said it |

- **Taking it.** The client's handler is what draws the game's subtitle, so a message that isn't passed on shows nothing.
- **The clock.** The words follow the server's ticks since the message. Measured against the mixer's position
  (`snd_print_channels`, 7 lines of Wheatley's on `sp_a1_wakeup`, 937 readings): the two are 0.025 s apart at most. What
  is heard comes later by the engine's mix-ahead (`snd_mixahead`, up to 0.1 s), so a word fills slightly early.

## The game's sound descriptions

"[Door Opening]" and the like don't come from the server. The client makes them itself while `closecaption` is 1, unless
`cc_subtitles` is 1. Seen in game: with only the message taken they still showed; with `cc_subtitles` 1 they don't.

So while the karaoke subtitles are on, the client holds both variables at 1. It puts them back to 0 as it turns them off
or unloads, and what it held never reaches the player's config (`Captions::add_held`).

## The language of the texts

The game reads `resource/subtitles_<language>.txt`. The HUD's constructor (`0x10141620`) asks the engine for the language
through `IVEngineClient::GetUILanguage`, vtable slot 93 (`+0x174`).

- **Linux:** the slot is 93 in `engine.so` too (`0x38c090`). It copies the text of the engine's `cl_language` into the
  caller's buffer (IDA).
- **Status:** verified in game on Windows and Linux with English.

## Seen in the game on Linux

A hidden game on `sp_a1_wakeup`, in Practice, at 11 to 20 frames a second:

- Wheatley's lines filled word by word, and nothing of the game's own subtitles showed.
- `p2sr_status` named 3,037 texts (English), 2,445 of them with word times, and the lines so far.
- `closecaption` and `cc_subtitles` were 1 while it was on and 0 after. A config the game wrote had both at 0 each time.
- A savestate load three seconds later went back into the line at the word it was saved at.

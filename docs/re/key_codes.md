# Key codes

Which key of the player's keyboard the game takes for which of its button codes. The key map (issue 1707) draws the
player's own layout with it.

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/inputsystem.dll` | `1f7315aadc1d198ca5b5d8d142aaa130cbda6ba0d7c55a4557bc7a264e18f77c` | build 27196539 |
| Linux | `bin/linux32/inputsystem.so` | `68637105028c5444261d8b6c0a81c7416239a655bf49185d97d7d6e37fe28830` | build 27196539 |
| Linux | `bin/linux32/launcher.so` | `279807f46fe2c9cd62b1c1ff6c17118b9b81257f6aeb54874d89c74967c8757b` | build 27196539 |

### scan code to button code

- **Module:** `inputsystem.dll` (Windows); Linux has another way, below.
- **Function:** the key messages' button code. `0x10004960` takes a message's `lParam`, reads the scan code
  (`lParam >> 16 & 0xff`) and looks it up in a table of 128 codes at `0x100271a8`. The extended bit picks the right
  Alt and Ctrl, the number pad's Enter and divide, and the arrows from the number pad's keys. The window procedure
  `0x10002640` and `0x100014d0` (vtable slot 36) call it.
- **The table:** built once, as the input system starts (`0x10004aa0`, called from `0x10001dd4` and `0x10004b50`), from
  a US keyboard's table at `0x1001f650`. It asks for the current layout (`GetKeyboardLayout( 0 )`) and the US one
  (`LoadKeyboardLayoutA( "00000409" )`). When they differ, it goes over the US scan codes in ascending order. For each
  one whose code `0x10004030` lets through (letters, digits and signs; not the backquote, Enter, Space or Backspace) it
  asks the US layout for the virtual key, asks the current layout for that key's scan code and writes the button code
  there. Entry 0 is cleared at the end.
- **What it means:** a letter or digit is the key that types it on the player's layout: Z on a German keyboard is the
  game's Z. A sign goes by its virtual key, so on a German keyboard the game takes `ß` for `[`, `ü` and `ö` for `;`,
  `ä` for `'`, `#` for `/` and `^` for backslash. The extra key beside the left Shift has no code, and no key gives the
  backquote. A layout changed while the game runs isn't seen.
- **Used by:** `src/os/keyboard_layout_windows.cpp` (`game_places`), which works out the same through the same Windows
  calls; it reads nothing from the game. `src/features/settings/keyboard.cpp` turns it into the codes and names the
  menus show.
- **Signature (Windows):** n/a, nothing is hooked or read.
- **Matches:** n/a.
- **How found:** the import of `MapVirtualKeyExA` has one caller, `0x10004aa0`; the table it writes is read by
  `0x10004960`, whose callers are the window procedure and slot 36.
- **Evidence:** REA, assembly and pseudocode of the functions above, and the bytes of both tables, read again for this
  note's build. No bundle was kept.
- **Confidence:** `observed` for the code; the German example is `inferred` from Windows' own German layout.
- **Status:** Windows `verified` (static).
- **Risks:** a wrong place puts a name on the wrong key of the picture; the binds and what a key does in the game don't
  depend on it.

### SDL scancode to button code (Linux)

- **Module:** `launcher.so`, then `inputsystem.so`.
- **Function:** `launcher.so` `0x395f0` polls SDL's events and `0x39300` makes the game's own of a key's: its key is
  `keysym.scancode` (event `+0x10`), and `keysym.sym` only says which modifier it is. `inputsystem.so` `0x11940` takes
  them from the launcher (`SDLMgrInterface001`, vtable `+0x2c`) and looks the scancode up in 256 button codes at
  `0x51580`; a negative one is a button code itself.
- **The table:** filled as the input system starts (`0x10790`), with constants: a US keyboard's codes by SDL scancode.
  Scancodes 50 (`#` beside Enter, which SDL gives as 49 on Linux) and 100 (the extra key beside the left Shift) have
  none.
- **What it means:** the game takes a key for the one in its place on a US keyboard, whatever the layout: on a French
  keyboard the key with `A` is the game's Q, and `bind q` is on it. Every key but the extra one has a code. The other
  table there (`0x38540`, copied to `0x55380`), of Windows' scan codes, has no part in it.
- **What it types:** comes as `SDL_TEXTINPUT`, apart from the key.
- **Used by:** `src/os/keyboard_layout_sdl.cpp`, which gives each place its own code and the name SDL's layout has for
  it (`SDL_GetKeyFromScancode`); it reads nothing from the game. A key pressed over the client's menus goes by what it
  types, for shortcuts such as Ctrl+Z; `settings::typed_key` turns it into the game's code.
- **Signature:** n/a, nothing is hooked or read.
- **How found:** the SDL imports of `launcher.so`, and `SDLMgrInterface001` in `inputsystem.so`, which has the event
  loop.
- **Evidence:** IDA, pseudocode of the four functions, and the constants the table is filled with.
- **Confidence:** `observed`.
- **Status:** `verified` (static). `tests/test_key_map.cpp` has a French and a German layout, and `tests/game/binds.cfg`
  checks a bound key in the game.
- **Risks:** as above, and a key captured for a bind would go on another one.

# Key codes

Which key of the player's keyboard the game takes for which of its button codes. The key map (issue 1707) draws the
player's own layout with it.

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/inputsystem.dll` | `1f7315aadc1d198ca5b5d8d142aaa130cbda6ba0d7c55a4557bc7a264e18f77c` | build 27196539 |
| Linux | `bin/linux32/inputsystem.so` | n/a | not at hand; nothing below was checked on it |

### scan code to button code

- **Module:** `inputsystem.dll` (Windows); `inputsystem.so` (Linux) unverified.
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
- **Signature (Linux):** n/a.
- **Matches:** n/a.
- **How found:** the import of `MapVirtualKeyExA` has one caller, `0x10004aa0`; the table it writes is read by
  `0x10004960`, whose callers are the window procedure and slot 36.
- **Evidence:** REA, assembly and pseudocode of the functions above, and the bytes of both tables, read again for this
  note's build. No bundle was kept.
- **Confidence:** `observed` for the code; the German example is `inferred` from Windows' own German layout.
- **Status:** Windows `verified` (static). Linux `unverified: needs the Linux binaries`. There
  `src/os/keyboard_layout_linux.cpp` assumes a letter or digit is the key that types it and a sign is the key in its
  place on a US keyboard. To check: what `inputsystem.so` does with an SDL key event, its scancode or its keysym.
- **Risks:** a wrong place puts a name on the wrong key of the picture; the binds and what a key does in the game don't
  depend on it.

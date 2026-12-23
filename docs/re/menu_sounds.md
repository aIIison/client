# The menus' sounds (#584)

What the client's menu sounds rely on: the engine's client sound interface and the stock UI
sound files it plays. No signature and no hook: one interface fetched by name and one vtable slot.

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | copy in `research/rea/bin/menu-sounds-584/` |
| Windows | `bin/vguimatsurface.dll` | `74f8f5633094a01da9321de29f1b53286147cf1e9547fbd71c4556230045bab0` | looked at for the stock path; nothing used from it |
| Linux | `bin/linux32/engine.so` | `3bdd4bf75ed7e03e7795dc0ad12128ad7549852b5f15053e9d54a164df74a199` | stripped; read in IDA (idalib), #591 |

REA evidence is in `research/rea/menu_sounds-584.evidence.json`.

### `IEngineSound::emit_ambient_sound_slot` (`EmitAmbientSound`)

- **Module:** `engine.dll` (Windows), `engine.so` (Linux).
- **Function:** the client sound interface's ambient play: it takes a sample name under `sound/`,
  a volume, a pitch, flags and a start time, finds or adds the sample in the engine's sound table
  and starts it on the local player, not placed in the world. A local sound: it goes to no server
  and into no demo, and the engine's master volume applies. `0x10001350` (RVA `0x1350`), slot 12
  of the `IEngineSoundClient003` object's vtable at `0x1034611c`.
- **Used by:** `src/engine/interfaces/sound.h` (`sdk::IEngineSound::EmitAmbientSound`), fetched in
  `src/engine/portal2_context.cpp` and called by `EngineBridge::play_ui_sound` for the menus'
  sounds, #584.
- **Signature (Windows):** none; interface `IEngineSoundClient003` from `engine.dll`'s
  `CreateInterface`, slot 12.
- **Signature (Linux):** none; the same interface name and slot 12, checked (#591). The class
  has no virtual destructor, so GCC's vtable keeps the same order. In `engine.so` the name
  string (`0x797059`) has one reference, the registration in the static initialiser `0x25ae50`.
  It sets the object `0xaafb9c`'s vtable to `0x797100` in place and registers the factory
  `0x440de0` (`mov eax, 0xaafb9c; ret`) under the name. Slot 12 of that table, `0x441130`, is
  cdecl `( this, sample, volume, pitch, flags, time )` with the Windows body: a non-zero time
  made relative to the engine's clock, the sample resolved to the engine's sound entry
  (`0x2d84a0`), the volume, flags, pitch and time stored into the start parameters, then the
  start (`0x2da480`).
- **Matches:** n/a (no pattern). The name string `IEngineSoundClient003` is defined once.
- **How found:** the string `IEngineSoundClient003` (`0x1034628c`) has one reference, the
  interface's registration at `0x1032aac0` (`push name; push 0x100011d0; mov ecx, reg; call`).
  The factory `0x100011d0` returns the static object `0x10430038`; its constructor at `0x1033bdd0`
  writes the vtable `0x1034611c` into it. Slot 12 of that table, `0x10001350`, takes five stack
  arguments: the sample (resolved to the engine's sound entry), the volume, the pitch and the
  flags (stored into the start parameters), and a start time that is made relative to the
  engine's clock when not 0; then it starts the sound. That is `EmitAmbientSound` in the public
  Alien Swarm SDK's `IEngineSound`, at the same slot (12: four precache and query methods,
  `GetSoundDuration`, two `EmitSound`, `EmitSentenceByIndex`, `StopSound`, `StopAllSounds`,
  `SetRoomType`, `SetPlayerDSP`, then `EmitAmbientSound`).
- **Evidence:** `b523a98dfd48` (search_strings), `f98262dab7b4` (xrefs to the name),
  `2b32957bc59f` (read_bytes of the registration), `e13995f1c99a` (the factory's assembly),
  `bb4d72b881d5` (xrefs to the object), `521ec42bc11c` (the constructor's vtable store),
  `4386619486e1` (read_bytes of the vtable), `4a381e5c451f` (slot 12's pseudocode).
- **Confidence:** `observed` (the registration, the vtable and slot 12's arguments), `inferred`
  that it is `EmitAmbientSound` (its shape and slot match the public SDK's).
- **Status:** `verified in game` (Windows): `tests/game/menu_sounds.cfg` in a hidden game logged
  `ui sound click: ui/menu_accept.wav at 0.80` and `ui sound back: ui/menu_back.wav at 0.80`
  from the interface call, without a crash; the run is muted, so whether it is heard was not
  checked by ear. Linux (#591): one hidden WSL run of the same script (Xvfb, `-ip 127.0.0.1`,
  the engine's sound on, SDL's dummy audio driver) logged the same click and back lines, none
  ending in "not played", and passed. The engine's `snd_print_channels` listed
  `ui/menu_accept.wav` and `ui/menu_back.wav` on channels with `vol( 204 )` (0.8 of 255),
  `pitch( 1.00 )` and `ent( -1 )` (no entity): the sample, volume and pitch arrived in their
  places. They were still listed three seconds after the paused click and back, held by the
  pause: that is #601.
- **Risks:** a game update that reorders `IEngineSound` changes the slot; the interface name
  would likely change with it. Without the interface the client plays nothing and `p2sr_status`
  says "menu sounds: on, but the engine's sound interface (IEngineSoundClient003) wasn't found".

### The stock UI sounds

- **Module:** the game's content, `portal2/pak01_dir.vpk` and `portal2/scripts/game_sounds_ui.txt`,
  read only.
- **What:** `sound/ui/` holds the menus' sounds. The stock main menu (`client.dll`) names
  `UI/menu_focus.wav`, `UI/menu_accept.wav`, `UI/menu_back.wav`, `UI/menu_invalid.wav`,
  `UI/ui_menu_flip_single_01.wav` and `_02.wav`, `UI/buttonclick.wav` and
  `UI/menu_countdown.wav` (strings in the binary); `game_sounds_ui.txt` adds `ui/move.wav`
  (`GameUI.ButtonMoveSound`), `ui/back.wav`, `ui/next.wav`, the coop HUD's
  `ui/ui_coop_hud_activate_01.wav` and `ui/ui_coop_hud_deactivate_01.wav`, and the instructor's
  `ui/beepclear.wav`. The client's picks per action are in `src/ui/ui_sounds.cpp` and
  the wiki's [Settings](https://github.com/aIIison/client/wiki/Settings) page.
- **How found:** the VPK's directory tree listed read only with a small parser (nothing written
  to the game folder), and a text search of the stock binaries for `ui/*.wav` names.
- **Status:** `verified` (Windows content; the Linux game ships the same VPK).

## Playing while paused (#600)

What the pause menu's sounds need: the engine plays a menu sound asked for while the game is
paused only when the sound is marked a UI sound, as the stock menus' sounds are. Same Windows
`engine.dll` as above (SHA-256 `49ac3268…`, the installed copy matched it on 2026-12-03). REA
evidence is in `research/rea/menu_sounds_pause-600.evidence.json`.

### Why nothing was heard

- **Requested, started, held.** Measured in a hidden game (`snd_print_channels`, a second
  diagnostic script): in the main menu a click's `ui\menu_accept.wav` is gone from the channel
  list 2 s later; in the pause menu the same click's channel is still listed 2 s later with its
  whole length left (`timeleft( 0.40)`), and gone 2 s after Resume. So the client asked, the
  engine started the channel, and the mixer held it until the game resumed.
- **The mixer's hold.** The mixer's per-channel paint loop (`0x10031540`) decides per channel
  whether to skip it while paused: with `snd_pause_all` on ("Specifies to pause all sounds and
  not just voice", default `1`, ConVar `0x104a0160`, its value read through `0x104a017c` `+0x30`)
  a channel is held unless its `CSfxTable` (channel `+8`) has bit `0x02` of the byte at `+0xc`
  set; with it off, the channel's own should-pause bit decides. The paused test is a virtual
  call (slot 16, `+0x40`) on the object at `0x10430180`; a held channel isn't painted and keeps
  its position.
- **What `EmitAmbientSound` does.** Slot 12 (`0x10001350`, above) calls `0x1001aa00` with the
  sample name, then starts the sound with that `CSfxTable`; it never sets the mark, so an
  ambient sound pauses with the world.

### The stock path

- `vgui_controls` in the engine plays its sounds through `surface()->PlaySound( name )`
  (`ISurface` slot 80, `+0x140`; e.g. `0x1029cfc0` with `"UI/menu_focus.wav"`). The material
  system surface forwards it to the function the engine installs at start: `0x10219bd0` pushes
  `0x10217c30` and calls `IMatSystemSurface` slot 158 (`+0x278`, `InstallPlaySoundFunc`).
- That function (`0x10217c30`, source name `vgui_baseui_interface.cpp`) calls `0x1001aa00` for the
  name, then `0x1000bf30`, which only does `sfx[0xc] |= 2`: the UI sound mark. Then it starts
  the sound on the local player at full volume. The mark stays on the engine's entry for that
  file, so the stock menu's own sounds play while paused.
- The stock path takes no volume, so the client doesn't use it: the menu sound volume would
  be lost.

### `find_sound` (`0x1001aa00`) and the UI sound mark

- **Module:** `engine.dll` (Windows).
- **Function:** finds or adds a sound by name (`S_FindName`, `0x1001a800`, docs/re/modpacks.md
  "Sounds"), loads it (`0x10017e90`) and returns its `CSfxTable*`; null when the sound system is
  off. `cdecl`, one argument.
- **Used by:** `src/engine/bridge/engine_bridge.cpp: EngineBridge::play_ui_sound` (found by
  `install_ui_sound`, `bridge_install.cpp`): before each `EmitAmbientSound` the client finds the sound and sets the
  mark, as the stock path does, then plays it at the menu sound volume. Only when a menu sound
  plays, never per frame. The sound stays local: no server, no demo.
- **Signature (Windows):** `emit_ambient_sound` =
  `55 8B EC 83 EC 68 0F 57 C0 F3 0F 10 4D 18 0F 2E C8 9F F3 0F 11 45 FC F6 C4 44 7B 17 E8 ? ? ? ? F3 0F 10 45 18 F3 0F 5C 80 ? ? ? ? F3 0F 11 45 FC 8B 45 08 56 50 E8`,
  matched at the address the `IEngineSoundClient003` vtable's slot 12 holds (no image scan);
  the direct call at `xref_emit_ambient_sound_find` = `0x38` is `find_sound`, which must land in
  the engine. `sfx_flags` = `0xc`, `sfx_ui_sound` = `0x02`.
- **Signature (Linux):** `emit_ambient_sound` =
  `83 EC 7C 66 0F EF C9 F3 0F 10 84 24 94 00 00 00 0F 2E C1 0F 8A ? ? ? ? 0F 2F C1 0F 85 ? ? ? ? F3 0F 11 84 24 94 00 00 00 83 EC 0C FF B4 24 90 00 00 00 E8`,
  `xref_emit_ambient_sound_find` = `0x35`, `sfx_flags` = `0xc`, `sfx_ui_sound` = `0x02` (#601).
  Read in IDA (idalib) on the copy of the stripped `engine.so` (SHA-256 `3bdd4bf7...a199`, above).
  - The pattern is slot 12 (`0x441130`, "EmitAmbientSound" above) from its entry through the
    start time test to its first call, `0x2d84a0` with the sample.
  - `0x2d84a0` is the find-or-precache, cdecl with one argument. It returns null while the sound
    system is off; otherwise it finds or adds the name (`0x2d8170`), loads it (`0x2cb240`) and
    returns the `CSfxTable*`.
  - The mark: the engine has one `or byte [reg+0Ch], 2`, in `0x2cb590` (`mov eax, [esp+4]; or
    byte [eax+0Ch], 2; ret`). Its callers are `0x440e60` and `0x58a3e0`. `0x58a3e0` names
    `vgui_baseui_interface.cpp`, calls `0x2d84a0` with the name, then `0x2cb590`, then starts the
    sound on the local player: the stock VGUI path as on Windows. Same byte and bit.
  - Not found by a byte scan: the mixer's own test of the bit. The game run below shows it.
- **Matches:** the pattern is checked at one address only, the interface's slot 12.
- **How found:** `snd_pause_all`'s string (`0x1034bd20`) to its ConVar's registration
  (`0x1032c28f`), its value's one reader (`0x1003163d` in `0x10031540`); the bit it tests to
  its one setter `0x1000bf30`, called from `0x10217c30`, whose one reference is the
  `InstallPlaySoundFunc` call at `0x10219be3`; slot 12's assembly for the `find_sound` call.
- **Evidence:** search_strings (`snd_pause_all`, `snd_show`), xrefs `0x1034bd20`, `0x104a0160`,
  `0x104a017c`, `0x103ede64`, `0x10217c30`; pseudocode of `0x10031540`, `0x10001350`,
  `0x1001bdb0`, `0x1001bcf0`, `0x10217c30`, `0x1000bf30`, `0x1001aa00`, `0x1029cfc0`; assembly
  of `0x10001350`; read_bytes `0x10001350`, `0x10219bd0`, `0x10347e4c` (the default `"1"`).
- **Confidence:** `observed` (the mixer's test, the setter, the stock path, the call in slot
  12), `inferred` (the names).
- **Status:** `verified in game` (Windows): `tests/game/menu_sounds.ps1` on 2026-12-03 clicked
  in the pause menu and pressed Close in Settings opened from it; the channel list three
  seconds later held no `ui\` sound while the world's sounds stayed held and the game stayed
  paused. Muted run, so checked by the channels, not by ear. Linux (#601): one hidden WSL run of
  `tests/game/menu_sounds.cfg` (Xvfb, `-ip 127.0.0.1`, the engine's sound on, SDL's dummy audio
  driver) passed. Three seconds after the paused click and the paused back, `snd_print_channels`
  listed the world's held sounds but no `ui/` sound; the same run without the mark (#591)
  listed `ui/menu_accept.wav` and `ui/menu_back.wav` then. `p2sr_status` read "menu sounds: on,
  volume 80%", no longer "held while the game is paused".
- **Risks:** the mark is on the engine's entry for the file, so a stock sound the client uses
  that the game also plays in the world (`ui/beepclear.wav`, the instructor's) plays through a
  pause from then on, as a stock-menu sound would. A game update that changes slot 12's code
  fails the match, and the sounds go back to waiting for the resume.

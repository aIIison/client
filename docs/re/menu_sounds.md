# The menus' sounds (#584)

What the client's menu sounds rely on: the engine's client sound interface and the stock UI
sound files it plays. No signature and no hook: one interface fetched by name and one vtable slot.

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | copy in `research/rea/bin/menu-sounds-584/` |
| Windows | `bin/vguimatsurface.dll` | `74f8f5633094a01da9321de29f1b53286147cf1e9547fbd71c4556230045bab0` | looked at for the stock path; nothing used from it |
| Linux | `bin/engine.so` | n/a | not analysed; port issue #591 |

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
- **Signature (Linux):** none; the same interface name and slot are assumed (the class has no
  virtual destructor, so GCC's vtable has the same order). Unverified: port issue #591.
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
  checked by ear. Linux: `unverified: needs the Linux binaries` (#591).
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
  `docs/guide/settings.md`.
- **How found:** the VPK's directory tree listed read only with a small parser (nothing written
  to the game folder), and a text search of the stock binaries for `ui/*.wav` names.
- **Status:** `verified` (Windows content; the Linux game ships the same VPK).

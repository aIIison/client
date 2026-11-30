# Loads: where the time goes, and what the load rows change

Task #146. Format: [README](README.md). The fixes and their numbers are in
[performance.md](../performance.md#loads).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | build 23973718; opened in REA (Ghidra 12.1.2) |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | strings only: REA's Ghidra analysis of this module didn't finish within the tool's time limit (two tries) |

Copies in `research/rea/bin/` were opened; the game folder was only read. Evidence bundle:
`research/rea/loads-engine-windows.json` (gitignored).

Linux: `engine_vgui_update_progress` was read from `bin/linux32/engine.so` for #151; the
rest below isn't checked on Linux yet. See each note.

---

## Where a load's time goes

Measured with `p2sr_loads` (`src/fixes/load_trace.*`) through `scripts/bench.ps1 -Preset loads`,
Windows, the client with every performance row off (`p2sr_performance 0`), `fps_max 0`. A load
is timed from its command (`p2sr_loads mark; <command>` in one console line) to the first frame
the player controls (the bridge's `level_start`). Three rounds, warm (each map loaded once
before):

| Load | Total | command to level shutdown | shutdown to map_loaded | map_loaded to level_start |
|---|---:|---:|---:|---:|
| CM `restart_level` | ~5.77 s | ~1.02 s | ~4.74 s | ~13 ms |
| `changelevel` (elevator) | ~5.99 s | ~1.02 s | ~4.95 s | ~15 ms |
| `load` of a save | ~1.09 s | ~40 ms | ~1.04 s | ~12 ms |

What the numbers and the binary say:

- **The second before the level shuts down is the loading screen fading in.** The old level is
  paused meanwhile: its tick moves by 0 (restart) or 2 (changelevel, the frame the command lands
  in) between the command and the shutdown, the same in every round. So the fade costs time
  but no game ticks.
- **Most of the 4.7 s "load" is the loading screen waiting, not loading.** A save load of the
  same map takes about 1 s. The engine's progress repaint (`update_progress_bar`, below) asks
  the GameUI loading dialog whether it is still transitioning and, while it is, repaints in a
  loop. With the screen's transition and minimum times at 0 the same restart takes about
  0.6 s (`load_screen_delays`, below).
- **The new level starts at the same tick every time:** tick 98 after a CM restart, 94 after the
  changelevel to `sp_a1_intro4`, with the CM timer starting at tick 96. A save load's tick
  depends on the save (100 to 122 here).

---

### `ui_loadingscreen_fadein_time`, `ui_loadingscreen_transition_time`, `ui_loadingscreen_mintransition_time`

- **Module:** `portal2/bin/client.dll` (Windows), the GameUI loading screen (BaseModUI's
  `LoadingProgress`). Linux: assumed the same cvars in `client.so`, unverified.
- **Function:** three client cvars the loading screen reads: how long it fades in from the
  last game frame, how long its transition runs, and the shortest time it stays up. The game
  marks them development-only (`help ui_loadingscreen_fadein_time` answers `"1.0" client`, but
  `cvarlist` doesn't list them and the console can't set them).
- **Used by:** `src/fixes/load_screen_delays.cpp: LoadScreenDelays` (#146), found by name through
  `ICvar::FindCommand`. The row takes the development-only and hidden flags off (restored when
  the fixes' console registry disconnects) and sets the three to 0 through the engine's client
  command path; off puts back the values read at install.
- **Signature (Windows):** n/a, found by name. The names are in `client.dll` once each
  (`0x7efc44`, `0x7efc20`, `0x7efc64`, file offsets, by a byte scan of the hashed copy).
- **Signature (Linux):** n/a, found by name; not checked.
- **Matches:** n/a.
- **How found:** SourceAutoRecord's fast-load preset sets the same three (reference only, no code
  taken). Confirmed in the game: `help` shows them as client cvars, and the timings above change
  when they are 0.
- **Evidence:** runtime only (the bench runs in `artifacts/bench/`). REA couldn't finish
  analysing `client.dll`, so the code that reads them isn't described from the binary.
- **Confidence:** `observed` (runtime) for what they change; `inferred` for which wait each one
  controls (from the names).
- **Status:** `verified in game` on Windows (the bench); Linux unverified.
- **Risks:** a renamed or removed cvar leaves the row unavailable with a `p2sr_status` issue. If
  the game ever archives them, the zero would be saved to the profile's config; the row puts
  the originals back when it is switched off and when the client shuts down.

### `engine_vgui_update_progress`

- **Module:** `bin/engine.dll` (Windows); `bin/linux32/engine.so` (`3bdd4bf7…`, Linux, #151).
- **Function:** `CEngineVGui::UpdateProgressBar( progress )` at `0x10217960` (RVA `0x217960`),
  the only entry at slot 26 of CEngineVGui's vtable (`0x1039d454`, the vtable the constructor at
  `0x10342b35` stores into the `VEngineVGui001` object at `0x10443ea8`). It returns at once
  unless it is on the main thread, the GameUI is up and the new progress isn't lower than the
  last (`+0x9c`). It then repaints only when the progress stage changed or 50 ms passed since
  the last repaint (`0x106b89ec`, a `Plat_FloatTime` stamp), and the repaint (`0x10216f10`)
  hands the progress to the GameUI loading dialog and redraws the screen (`0x10127ae0`), in a
  loop for as long as the dialog reports it is still transitioning.
- **Used by:** `src/fixes/load_progress.cpp: LoadProgress::install, UpdateProgressBar`
  (#146, row `load_progress_fps`). The scan result must be the target of exactly one vtable slot
  in `engine.dll` (`Module::unique_slot`); that slot is swapped.
- **Signature (Windows):** `55 8B EC 51 83 3D ? ? ? ? 00 56 8B F1 0F 84 ? ? ? ? FF 15 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 0D ? ? ? ? 8B 01 8B 90 A4 00 00 00 FF D2 84 C0 0F 85 ? ? ? ? 83 3D ? ? ? ? 00 0F 84 ? ? ? ? 8B 86 9C 00 00 00`
  (the prologue through the read of the last progress at `+0x9c`).
- **Signature (Linux):** `8B 15 ? ? ? ? 85 D2 74 4E 57 56 53 83 EC 10 E8 ? ? ? ? 84 C0 74 31 A1 ? ? ? ? 83 EC 0C 8B 10 50 FF 92 A4 00 00 00 83 C4 10 84 C0 75 19 A1 ? ? ? ? 85 C0 74 10 8B 44 24 20 8B 98`
  (#151). `UpdateProgressBar` is `0x58bac0` in `engine.so`. It is the only entry at slot 27
  of the `VEngineVGui001` vtable `0x7c1938` (at `0x7c19a4`, the function's only reference),
  one later than on Windows for GCC's destructor pair, as SAR's offsets suggested. The body
  matches the Windows one: it returns unless the GameUI is up and it is on the main thread,
  then repaints when the stage changed or 50 ms passed. The last stage is at `+0xa4` on Linux
  (Windows `+0x9c`), which the hook doesn't read. The signature runs from its first load
  through the GameUI check and the start of the stage read. It matches once (byte scan of
  `engine.so`). Found from the vtable read for #187 (docs/re/frontend.md, "The load
  hooks") and decompiled in IDA (idalib) on a copy; REA's Ghidra provider on this host reads
  only PE files.
- **Matches:** 1 in the hashed `engine.dll` (byte scan of the file); the function's address
  appears once in the module (`0x1039d4bc`, slot 26).
- **How found:** `VEngineVGui001` (`0x1039e074`) is referenced once, by the interface
  registration at `0x1033a570`, whose factory `0x10216880` returns `0x10443ea8`. The constructor
  stores vtable `0x1039d454` there. SAR hooks `UpdateProgressBar` at `Paint + 12` (`Paint` is slot
  14 here, the client's `IEngineVGui::paint_slot`), so slot 26; its body (above) matches what a
  progress update does.
- **Evidence:** REA `search_strings` `ev_6161fc1743e6`, `xrefs` `ev_d7e1b989691e`,
  `procedure_assembly` of the factory `ev_3f4c155bffb2`, vtable bytes `ev_ff16c8f73e43`,
  `procedure_pseudo_code` `ev_0a39f3c8d0fc` and `procedure_assembly` `ev_6b585ba96c25` of the
  method, the repaint `ev_aa897a91cb92`. Bundle `research/rea/loads-engine-windows.json`.
- **Confidence:** `observed` (static) for the body and the slot; `inferred` that `0x10127ae0`
  draws and presents a frame (it is what the repaint loop calls; not decompiled further).
- **Status:** `verified` on Windows (static), and in the game through `tests/game/fast_loads.ps1`
  (the hook installs, loads finish and count the same ticks; one changelevel with the row on
  let 8 repaints through and skipped about 14,000 calls). Linux: `verified` statically
  (#151); not run in the game there (game launches are stopped on that machine, decisions
  log 2026-11-30), so no Linux bench.
- **Risks:** a game update moves it; the scan or the unique slot fails and the row stays
  unavailable with a `p2sr_status` issue. Another tool hooking the same slot after us is never
  overwritten (`VmtHook`). The client's own loading screen (#172) may need the same method; it
  should then take the hook over into `src/frontend/` and hand `load_progress_fps` the call
  instead of hooking the slot a second time.

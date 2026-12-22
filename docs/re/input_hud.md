# Input HUD: every user command's buttons

Task #145. Feeds `player_state_t::m_buttons_seen` (`engine/game_state.h`), which the input HUD
(`features/hud/`) shows. Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/server.dll` | `deb9fc303fdf4b0b0edcf58c4e1b17fbf20276f047728180f7ba7c8bf510f6b6` | image base `0x10000000`; the same build as [engine_events.md](engine_events.md) |
| Linux | `portal2/bin/linux32/server.so` | `cf5326a75931256500afc870af767c5a4bf2fc9e41ced337171e1e13cd96b6f0` | image base `0x0`; opened in IDA 9 (idalib), #152 |

The copy in `research/rea/bin/` was opened in REA (Ghidra 12.1.2). Evidence bundle:
`research/rea/input_hud_server_dll.evidence.json`.

## Why the last command isn't enough

The bridge sampled each player's `m_LastCmd` once per server tick (`GameFrame`) and the HUD
read the snapshot once per frame. That loses a press in two ways:

- **More than one command per tick.** A player's commands arrive in batches. When the client
  sends several in one packet (a frame that ran more than one tick, or a choked packet), the
  server runs the whole batch in one tick and `m_LastCmd` ends up holding only the last of
  them.
- **More than one tick per frame.** When a frame runs two ticks, the second tick's sample
  overwrites the first before the HUD reads it.

A `+jump` from the scroll wheel goes down and up within one frame, so it is set in exactly one
command (the public SDK's `kbutton_t` half-press). Either case above can drop it, and even when
it gets through it is lit for one tick, about 15 ms.

The bridge now ORs the buttons of every command in every batch (the hook below), plus each
tick's `m_LastCmd` (which covers OSes without the hook), into a per-player value that the
frame snapshot hands over as `m_buttons_seen` and then clears.

---

### `player_process_usercmds`, `player_process_usercmds_prologue`

- **Module:** `server.dll`.
- **Function:** `CBasePlayer::ProcessUsercmds( commands, count, total, dropped, paused )`, at
  `0x101f9bf0`, RVA `0x1f9bf0`. It is thiscall with `ret 0x14`, so it takes 5 stack
  arguments. It copies `total` commands from the array into the player's newest command
  context and stores `count` (`+0x14`), `total` (`+0x18`), `dropped` (`+0x1c`) and `paused`
  (`+0x20`) next to them. When `paused` is set it clears `buttons` (`+0x24`) in the copies.
  The server runs the commands later, in the player's simulation.
- **Used by:** `EngineBridge::ProcessUsercmds` (`src/engine/bridge/engine_bridge.cpp`) ORs the
  batch's buttons (`batch_buttons`, `src/engine/bridge/bridge_logic.cpp`) into the player's
  `m_buttons_seen[ ]` before the original runs, #145.
- **Signature (Windows):** `55 8B EC 83 EC 10 53 56 8B D9 8B 83 ? ? ? ? 57 50 8D 8B ? ? ? ? E8 ? ? ? ? 8B 93 ? ? ? ? 8D 0C C0 8B 45 10 8D 34 8A 8D 48 FF`.
  The command context field offsets (`0xc4c`, `0xc40`) and the call are wildcards.
  `player_process_usercmds_prologue = 6`: `push ebp / mov ebp, esp / sub esp, 0x10`. These are
  three whole instructions with no relative operand.
- **Signature (Linux):** `55 57 56 53 83 EC 38 8B 44 24 60 8B 74 24 4C 89 44 24 14 88 44 24 1B 56 E8 ? ? ? ? 8B 6C 24 5C 83 C4 10 89 C3 8B 7C 24 44 83 ED 01 78 ? 90 83 EC 04 83 ED 01 57 83 C7 60`
  (#152), at `0x93a080` in `server.so`. GCC cdecl with `this` as the first stack argument,
  which `P2SR_THISCALL_HOOK` covers. The call and the short `js` distance are wildcards.
  `player_process_usercmds_prologue = 7`: `push ebp / push edi / push esi / push ebx /
  sub esp, 0x38`, five whole instructions with no relative operand. 1 match in `server.so`.
- **Matches:** 1 in `server.dll` (a byte scan of the copy; the hit is the function opened in
  REA). The function's address appears 5 times in `server.dll`'s data: the player classes
  share it, so it is detoured, not hooked per vtable.
- **How found:**
  1. The string `CBasePlayer::ProcessUsercmds: too many cmds %i sent for player %s\n`
     (`0x105ec008`) has one reference, in `0x10170da0`. That function is
     `CServerGameClients::ProcessUsercmds`: `ret 0x1c` (edict, buffer, count, total,
     dropped, ignore, paused).
  2. It sets up a stack array of 64 `CUserCmd`s, 0x60 bytes each, with the `CUserCmd` vtable
     `0x105eb9b8` at `+0`. It reads `total` commands into it from the last index down to 0, so
     index 0 is the newest. It refuses more than 62.
  3. Then, for a player entity (`IsPlayer`, vtable `+0x154`) and when not ignoring, it calls
     the player's `[vtable + 0x710]` (slot 452) with the array, `count`, `total`, `dropped`
     and `paused`.
  4. `CPortal_Player`'s vtable is `0x10670b2c`: its RTTI locator `0x106fb7b8` points to the
     type descriptor of `.?AVCPortal_Player@@`. Slot 452 (`0x1067123c`) holds `0x101f9bf0`.
- **Which commands count:** the newest `count` commands, at indices `0 .. count - 1`, and the
  `dropped` backups after them that the server replays after packet loss, capped at `total`.
  The remaining backups duplicate commands from earlier batches. The indices are observed
  (the reading loop and the stored counts). Which commands the simulation then runs is
  inferred from the public SDK's `CBasePlayer::PhysicsSimulate`, whose behaviour this code
  matches.
- **`CUserCmd` stride:** `sizeof( sdk::CUserCmd ) == 0x60` (`src/engine/interfaces/server.h`),
  from both functions' `0x60` steps. `buttons` is at `+0x24`, as in `m_LastCmd`
  ([engine_events.md](engine_events.md)).
- **How found (Linux, #152):** IDA 9 (idalib) on `server.so`; REA's Ghidra provider reads only
  PE files on this host.
  1. The same string (`0xd8bc5c`) has one reference, in `0x803ee0`
     (`CServerGameClients::ProcessUsercmds`). It builds the same 64-entry array with a `0x60`
     stride and calls the player's `[vtable + 0x714]` (slot 453: GCC's two destructors put
     it one slot after Windows' 452) with the array, `count`, `total`, `dropped` and `paused`.
  2. `CPortal_Player`'s vtable: the type name `14CPortal_Player` (`0xde23d4`) belongs to the
     typeinfo at `0xde23e8`; the primary vtable has that typeinfo at `0xde3b0c` and starts at
     `0xde3b10`. Slot 453 (`0xde4224`) holds `0x93a080`.
  3. `0x93a080` steps through the commands by `0x60`, stores `count`, `total`, `dropped` and
     `paused` at `+0x14 .. +0x20` of the command context, and clears `+0x24` (buttons) in the
     copies when `paused` is set, as on Windows. So the stride, the `buttons` offset and
     `batch_buttons` are the same on both OSes.
- **Thread:** inferred to be the game thread. The engine processes client packets in the
  server's frame, and the snapshot is read on the same thread. The hook takes no lock.
- **Evidence:** `search_strings` `ev_9e3551ea9cbd`, `xrefs` `ev_200c54825592`,
  `resolve_containing_procedure` `ev_15fca452c583`, `procedure_assembly` of the caller
  `ev_d009b805ba90`, the RTTI chain `ev_a886902e3af8` / `ev_ea42553ecbf2` / `ev_36933ae0edd0`,
  the vtable slot `read_bytes` `ev_3c3d373c1589`, `procedure_assembly` of the function
  `ev_c13b250ba9ea`, and the prologue bytes `ev_e5a956905749`.
- **Confidence:** observed (static) for the function, arguments and signature; inferred for
  the commands that run and for the thread.
- **Status:** verified (static, Windows). In the game: see the PR for `tests/game/input_hud.cfg`.
- **Risks:**
  - an update that changes the function's first bytes or its context offsets: the signature
    then misses, the detour isn't installed, `p2sr_status` says so and the HUD falls back to
    one command per tick;
  - another tool detouring the same prologue: our bytes don't match, so we stay out.

---

### Supplying a player's commands (#796)

`EngineBridge::set_command_source` lets a feature give one player (0 or 1) the inputs of its
choice: the `ProcessUsercmds` detour above runs `replace_commands` (`src/engine/bridge/bridge_logic.cpp`)
on the batch before the original copies it into the player's command context. No new signature.

- **`CUserCmd` layout:** the server's `ReadUsercmd` fills one command from the previous one.
  - Windows, `server.dll` (the p2decompiled Ghidra output): `0x1027c6b0`, called by
    `CServerGameClients::ProcessUsercmds` (`0x10170da0`) once per command, newest last. It writes
    `+0x04` number, `+0x08` tick, `+0x0c .. +0x14` view angles, `+0x18 .. +0x20` forward, side and
    up moves, `+0x24` buttons, `+0x28` impulse (byte), `+0x2c` weapon, `+0x30` weapon subtype,
    `+0x34` random seed (worked out from the number, `& 0x7fffffff`), `+0x38` and `+0x3a` mouse x
    and y (16 bits), then Portal 2's `+0x3e`, `+0x40`, `+0x42` (16 bits) and `+0x44` (byte), and the
    head-tracking angles at `+0x48 .. +0x50` and offset at `+0x54`. `+0x3c` is the public SDK's
    `hasbeenpredicted`; the reader leaves it.
  - Linux, `server.so` (IDA 9): `CServerGameClients::ProcessUsercmds` (`0x803ee0`) builds its
    64 commands with a constructor that clears the same widths at the same offsets (bytes at
    `+0x28`, `+0x3c`, `+0x44`; 16 bits at `+0x38`, `+0x3a`, `+0x3e`, `+0x40`, `+0x42`; 32 bits
    elsewhere) and reads each with `sub_5FAD20`. The layout is also what both compilers give the
    same members on x86, so `sdk::CUserCmd` (`src/engine/interfaces/server.h`) is one struct.
- **What is replaced:** view angles, the three moves, buttons, impulse, the mouse and what the
  command uses (`+0x3e`, `+0x40`, below). Kept: the number, tick and random seed (so the server
  still orders the commands, drops repeats and seeds its randomness as before), the weapon (an
  entity index of the game that made the inputs) and `+0x42` and `+0x44`.
- **What a command uses:** `+0x3e` is the entity its client found for `+use` and `+0x40` the
  `prop_portal` it found it through, both entity indices, 0 for none (`m_used`,
  `m_used_through`).
  - **Module:** `server.dll`, SHA-256 `012cfbc8…6c84ad`. Read with a capstone disassembly of a
    copy (REA had no decompiler on that computer): a byte scan for 16-bit reads at `+0x3e`, then
    the reads of the player fields it fills. No signature is needed: only the fields' offsets are
    used, checked by `static_assert`.
  - The function at `0x1035e060`, given the player and a command, takes both (at `0x1035e3cd`
    and `0x1035e3e2`), makes one below 0 or not below 2048 a 0, and keeps the two entities'
    handles in the player at `+0x135c` and `+0x1360`, -1 for none.
  - The player's use, at `0x1035fa20`, takes the entity at `+0x135c`. Only when there is none it
    calls the server's own search (`0x10371210`).
  - The WR demos agree: Buttons' blue has 49 at `+0x3e` in its command 624 (its `prop_button`,
    pressed at 625), 44 through portal 1122 at 1037; Catapult Catch's orange 1001 (the cube it
    picks up at 567) at 565.
  - **Linux:** `CServerGameClients::ProcessUsercmds` clears 16 bits at the same two offsets
    (above); the reads weren't looked for there.
- **Every command in the batch:** the backups too, each by its own `tick_count`. The server runs
  the newest `count` and, after packet loss, `dropped` backups (see above), so each gets the
  inputs for its own tick whichever runs.
- **Nothing else runs the player's commands:** the command context this function fills is the
  only one `PhysicsSimulate` runs (the public SDK's `CBasePlayer::PhysicsSimulate`, which this
  code matches; docs/re/coop_spawn.md). In Solo Co-op the second player is a client of the
  server like the first, so its batches come through here too. Observed in the game run below.
- **Prediction:** the second player's own client still predicts its own inputs, so its view is
  corrected to the server's each tick. The Solo Co-op player is the first one, whose view isn't
  affected.
- **Paused:** the original still clears the buttons of a paused batch after the replacement.
- **In the game (Windows):** `tests/game/player_commands.cfg`: Solo Co-op on Doors,
  `p2sr_debug_drive 1 120` (forward at walking speed along player 1's view). Player 1 went from
  `-9760 -1216` to `-9554 -1216`, player 0 stayed at `-9760 -1408`.
- **Confidence:** observed (static) for the layout on both OSes and for the effect in the game on
  Windows; inferred that nothing else runs the commands. **Status:** Windows verified in the
  game; Linux by the static layout and the shared hook, not run in the game.

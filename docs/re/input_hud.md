# Input HUD: every user command's buttons

Task #145. Feeds `player_state_t::m_buttons_seen` (`engine/game_state.h`), which the input HUD
(`features/hud/`) shows. Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/server.dll` | `deb9fc303fdf4b0b0edcf58c4e1b17fbf20276f047728180f7ba7c8bf510f6b6` | image base `0x10000000`; the same build as [engine_events.md](engine_events.md) |
| Linux | `portal2/bin/linux32/server.so` | n/a | not available on the analysis machine; port issue #152 |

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
- **Used by:** `EngineBridge::ProcessUsercmds` (`src/engine/engine_bridge.cpp`) ORs the
  batch's buttons (`batch_buttons`, `src/engine/bridge_logic.cpp`) into the player's
  `m_buttons_seen[ ]` before the original runs, #145.
- **Signature (Windows):** `55 8B EC 83 EC 10 53 56 8B D9 8B 83 ? ? ? ? 57 50 8D 8B ? ? ? ? E8 ? ? ? ? 8B 93 ? ? ? ? 8D 0C C0 8B 45 10 8D 34 8A 8D 48 FF`.
  The command context field offsets (`0xc4c`, `0xc40`) and the call are wildcards.
  `player_process_usercmds_prologue = 6`: `push ebp / mov ebp, esp / sub esp, 0x10`. These are
  three whole instructions with no relative operand.
- **Signature (Linux):** none yet, port issue #152. `player_process_usercmds` is null there,
  so the bridge lists the problem in `p2sr_status` and keeps to one command per tick.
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
- **`CUserCmd` stride:** `sdk::user_command_size = 0x60` (`src/engine/interfaces/server.h`),
  from both functions' `0x60` steps. `buttons` is at `+0x24`, as in `m_LastCmd`
  ([engine_events.md](engine_events.md)).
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

# Restart

Task 3.3 (#94). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 (first 16) | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c912` | read in the p2decompiled Ghidra project |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8` | read in the p2decompiled Ghidra project |
| Linux | `portal2/bin/linux32/client.so` | | opened with IDA (idalib) |

---

### What the stock challenge mode Restart runs

- **Windows:** `client.dll`, `RestartLevelOkCallback` at `0x1033f160`. It matches the public
  `vingamemainmenu.cpp` layout by four shared strings: `#PORTAL2_WaitScreen_RestartLevel`,
  `MsgPreRestartLevel`, `restart_level` and `gameui_hide`.
  - When a wait screen is up, it posts `MsgPreRestartLevel` and returns.
  - Otherwise it calls the engine client's slot 7 (`ClientCmd`) with `gameui_hide`, then
    slot 6 (`ServerCmd`) with `restart_level, reliable`.
- **Also on Windows:** the challenge mode results panel (`CPortalLeaderboardPanel`, vtable slot
  266, `0x103521d0`) restarts with `restart_level` in single player and `mp_restart_level` in
  coop. The in-game menu's coop entry (`InGameMainMenu` slot 271, `0x1033f140`) sends
  `mp_restart_level`.
- **Linux:** `client.so` stores `restart_level` as the tail of `mp_restart_level` (`0x1388d30`;
  `restart_level` is at `+3`).
  - Its seven references are in four functions: `sub_CB2B70`, `sub_CB31B0`, `sub_CB3E70` and
    `sub_CDFA60` / `sub_CE6B20`.
  - `sub_CB31B0` is `RestartLevelOkCallback`: the same wait-screen branch, then `gameui_hide`
    through the engine client's `+28` (slot 7) and `restart_level, 1` through `+24` (slot 6).
- **So:** the stock restart is the console command `restart_level` (`mp_restart_level` for a
  coop host), sent to the server. `EngineBridge::run_command` queues console lines through
  `ClientCmd_Unrestricted` (docs/re/engine_events.md), which reaches the same server command
  in single player and on a coop host. No hook is needed.
- **Status:** the command path was checked in the game: `tests/game/cm_timer.cfg` and
  `tests/game/restart.cfg` see `cm_timer_stop finished=0`, `restart` and the next
  `cm_timer_start`.
- **Outside challenge mode (#832):** in practice the Restart key sends the same commands on any
  map. `tests/game/practice_restart.cfg` checked it on `sp_a1_intro3` outside challenge mode:
  after a `setpos` away, `restart_level` ran `Host_Changelevel` and `getpos` showed the player
  back at the level's start. The client's own console prints `Unknown command: restart_level`
  first, since the command lives on the server. The line still goes on to the server, as it does
  in challenge mode.

### `con_is_visible_slot` (11)

- **Module:** `engine.dll`, `CEngineClient` (vtable `0x103553f4`).
- **Function:** slot 11 (`0x10079d80`) gets the engine's `VEngineVGui001` object
  (`0x10443ea8`; see [frontend.md](frontend.md)) and tail-calls its slot 18, the console's
  visibility. That is `Con_IsVisible`: it sits between `TextMessageGet` and `GetLocalPlayer`
  (slot 12, already used), the Alien Swarm SDK order, which Portal 2 keeps up to slot 12.
- **Signature (Windows):** n/a, vtable slot 11 of `VEngineClient015`.
- **Signature (Linux):** the same slot. `IVEngineClient` has no virtual destructor, so GCC adds
  no slots; the client's other engine-client slots are shared by both OSes.
- **Used by:** `EngineBridge::console_visible( )`, for `p2sr_console`'s status line.
- **Evidence:** the p2decompiled Ghidra record of slot 11 (`CEngineClient_vfunc_11`,
  "unique direct vtable slot") and its callee returning the `VEngineVGui001` object.
- **Status:** static only. A hidden test copy can't open the console the way a player does.

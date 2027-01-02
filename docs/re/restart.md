# Restart

Task 3.3 (#94). Format: [README](README.md).

## Binaries

| OS | File | SHA-256 (first 16) | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c912` | read in the p2decompiled Ghidra project |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8` | read in the p2decompiled Ghidra project |
| Linux | `portal2/bin/linux32/client.so` | | opened with IDA (idalib) |
| Windows | `portal2/bin/server.dll` | `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` | #993, REA (Ghidra) on a copy in `research/rea/bin/guest-restart-993/` |
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` | #993, the build installed on 2026-12-10; REA strings and xrefs, the code around them by a capstone script |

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
- **Workshop maps (#1904):** one that is played alone restarts with the same command in run mode
  too. A hidden run on Windows saw `restart` and the next `level_start` in one;
  `tests/game/workshop_finish.cfg` checks the Restart of the panel at its end.

### `IVEngineClient::Con_IsVisible` (11)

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

### A coop guest's restart (#993)

The question: does the stock game let orange (the online guest) restart a coop chamber, and how?

- **Module:** `server.dll` (Windows).
- **Function:** the player's client command handler, `0x10366a00` (RVA `0x366a00`), reached
  through one vtable entry at `0x1067117c`. It is the one that takes `taunt`, `taunt_auto`,
  `signify` ("Ill-formed signify command from client!"), `CoopPingTool`, `pre_go_to_hub`,
  `go_to_hub`, `mp_restart_level`, `mp_select_level`, `restart_level`, `transition_map`,
  `select_map` and the rest, and passes anything else on to the base handler (`0x10103710`).
  - `mp_restart_level` has exactly one reference in `server.dll` (`0x103670ea`), here: it is a
    client command, not a console command, so it reaches the server only as some player's
    command. That is how the host's own Restart key sends it too (it isn't a command on the
    host's client, so the engine passes it on as player 1's).
  - Its branch checks nothing about who sent it: no player index, no "is the host" test.
    It flushes each player's coop statistics when a match session is up (`0x1034e550`, a loop
    over every player), then calls the engine server's slot 0 (`ChangeLevel`) with the current
    map name (`gpGlobals` `+0x3c`). Both players are on that server, so both restart.
- **Client side (the stock pause menu):** `client.dll`.
  - The in-game menu disables its Restart button (`BtnRestartLevel`) only in the coop hub: its
    open function (`0x10340bf0`) asks whether the map name contains `mp_coop_lobby`
    (`0x102a10e0`) and, if so, turns off `BtnGoToHub` and `BtnRestartLevel`. Nothing there
    looks at whether this player hosts, so the guest's pause menu offers Restart too.
  - The button's command `RestartLevel` opens the confirmation `#Portal2UI_RestartLevelQ`
    whose OK callback is `0x1033e850`. In a multiplayer session it shows the wait screen
    `#PORTAL2_WaitScreen_RestartLevel` and posts `MsgPreRestartLevel`; that message
    (`0x1033e7e0`, menu vtable `0x107edf44`) sends `pre_go_to_hub` through the engine client's
    `ServerCmd` (slot 6) and posts `MsgRestartLevel`, whose handler (`0x1033e830`, vtable
    `0x107edf48`) sends `mp_restart_level` the same way. In single player it sends
    `gameui_hide` and `restart_level`, as noted above.
- **So:** yes. The stock game has its own guest restart: either player's `mp_restart_level`
  reaches the host's server, which restarts the level for both. A stock host takes it from a
  P2SR guest as it takes it from its stock pause menu.
- **Used by:** `restart::plan_level` gives a guest in a chamber (in practice any map, and with
  Reload level any coop level, a full game run's too) `reset_kind_t::host_level` with
  `mp_restart_level`, run through `EngineBridge::run_command` like the host's. The guest waits for
  nothing: the server never refuses the command, and the guest's own level ends only once the host's
  server has loaded, 2 to 6 seconds later. In challenge mode the host's client sees the same restart its own key makes
  (`cm_timer_stop`, `restart`, the next start), so its attempt ends as a reset, and the guest's
  follows the host's over the coop link.
- **What the server can't do:** reset a coop fullgame run. That is the host's client's work
  (progress reset, first map, the fullgame timer; #399, #400), so a guest's run reset
  (`reset_kind_t::host_run`) asks a P2SR host's client over the coop link: the guest's
  userinfo setting `p2sr_coop_restart` = `<session>.<request>`, which the host reads every few
  frames ([coop.md, userinfo](coop.md#userinfo-settings-what-a-server-does-with-a-key-it-doesnt-know))
  and answers with the sync line `restart <session>.<request> done|busy|refused`. A host in a
  menu or loading answers `busy`. A host that is between two levels hears nothing, so the guest's
  client asks again in the next level, unless the host's run is over by then: both pressed Restart.
  A player who goes to another level from a menu meanwhile wants that one, and their Restart is over.
  Each request costs the guest one of the 1000 userinfo pairs
  a connection takes, which is why chambers use the server's command instead: a guest may
  restart a chamber hundreds of times in one session. With a stock host a run can't be reset
  by the guest: it is told "Only the host can restart this run", and `p2sr_status` says so on
  its `coop restart` line.
- **Signature (Windows / Linux):** none; a command line.
- **Matches:** n/a.
- **How found:** `search_strings` for `restart_level` in each module, their xrefs, the
  containing function's pseudocode in `server.dll`. In `client.dll` Ghidra didn't make
  functions at the references, so the code around them (the menu's message map entries for
  `MsgRestartLevel` and `MsgPreRestartLevel`, the confirmation, the open function that finds
  `BtnRestartLevel`) was disassembled from the copy with capstone.
- **Evidence:** `server.dll`: `search_strings` `ev_e44e4c1b77fc`, xrefs `ev_0ab28c2c99b9`
  (`mp_restart_level`), `ev_5f8502f3cae3` (`restart_level`), containing function
  `ev_3605794cdc34`, pseudocode `ev_0b4656d95f86`, the statistics flush `ev_06e8d686c6b6`,
  the handler's one reference `ev_169cb1cf2a5b`. `client.dll`: `search_strings`
  `ev_5b83885b5535` and `ev_4485f405f7df`, xrefs `ev_ca63a9fbe44e`. Bundle
  `research/rea/guest_restart_993.evidence.json`; the capstone listing is
  `research/rea/guest_restart_993_client_script.txt`.
- **Confidence:** observed (static) for both modules. That the guest's engine passes
  `mp_restart_level` on to the host's server is inferred: the host's own key and the
  single-player `restart_level` go the same way, seen in game above, and the stock guest's
  pause menu depends on it.
- **Status:** verified (static, Windows). The guest's side is unverified in game: online coop
  with two clients can't be run hidden here. Split screen (both players on the host) was run
  hidden, on Windows and Linux: `tests/game/coop_guest_restart.cfg` (#993). Linux, static: in `server.so`
  the handler is `0x9a2200`, and its `mp_restart_level` branch (`0x9a2f0e`) flushes the statistics
  of a match session and calls `ChangeLevel` with the current map, with no player test (IDA).
- **Risks:** a game update that made the command host-only would make a guest's chamber
  restart do nothing, without a word; nothing breaks.

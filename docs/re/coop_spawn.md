# Coop spawn fix: orange's respawn and drop on the server's clock

Issue #624 makes the coop partner's (orange's) respawn and drop take the same server ticks on
every attempt. The design follows SourceAutoRecord's open PR p2sr/SourceAutoRecord#393. SAR was
read as a reference only. The hooks below were found with REA, and the code
(`src/fixes/coop_spawn.cpp`) is our own. Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/server.dll` | `deb9fc303fdf4b0b0edcf58c4e1b17fbf20276f047728180f7ba7c8bf510f6b6` | image base `0x10000000`; copy in `research/rea/bin/coop-spawn-624/`, opened in REA (Ghidra) |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | image base `0x10000000`; same folder |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | image base `0x10000000`; same folder |

Linux: none yet. The port is #630. Until it lands, `coop_spawn_fix` is unavailable on Linux,
`p2sr_status` says it isn't ported, and coop plays as stock. A Linux guest also never posts the
setting that would make its host pace it.

REA evidence: `research/rea/coop_spawn-624-server.json`, `coop_spawn-624-engine.json` and
`coop_spawn-624-client.json`. Match counts come from a byte scan of the copied files, with each
hit then opened in REA (README, "Byte scans").

---

## How the game does it, and what the fix changes

- **The respawn.** A dead player's respawn is a think on the player, `m_nNextThinkTick`. It
  doesn't run in the server's own think pass. It runs in `CPlayerMove::RunThink` inside
  `PlayerRunCommand`, when the player's own clock (`m_nTickBase`) reaches it. Orange's clock runs
  0 to 8 ticks ahead of the server, depending on its connection, so orange respawned on a
  different server tick every attempt. While orange is dead, the fix takes the think out (`-1`)
  and keeps it. On the server tick where the think is due within `spawn_lead_ticks` (6), the fix
  runs `Think` itself, with `gpGlobals->curtime` set to that tick plus 6. The drop's commands
  then run at consecutive tick bases from there, and `m_bGamePaused` is cleared, until orange
  lands.
- **The drop.** `CBasePlayer::PhysicsSimulate` runs every command a player has waiting. When
  `gpGlobals->simTicksThisFrame` is at least the command limit (1 in coop), it runs only
  `waiting - (simTicksThisFrame - 1)` of them, the oldest, and keeps the rest for the next tick.
  From the moment the respawn is known, the host announces a schedule
  (`spawn schedule <first command> <start tick>`, more than 3 ticks ahead). Every command waits
  until the start tick. After that, the fix sets `simTicksThisFrame` so exactly the commands
  due run: one per tick, or more to catch up after late packets. With the server paused, pacing
  stops and the game runs commands as they come.
- **Orange's prediction.** `CL_PreprocessEntities` passes the commands a snapshot acknowledged
  (`command_ack - last_command_ack`) to `CPrediction::PreEntityPacketReceived`. While it follows a
  schedule, orange's client lowers `command_ack` to the newest command the host has really run by
  that snapshot's server tick, never below `last_command_ack`. Prediction then re-runs the
  held commands instead of correcting to a position that hasn't moved yet.
- **The full update hold.** A client that starts a demo asks for a full update, and the server
  sends nothing else until the client acknowledges it (`m_nForceWaitForTick > 0`). Above 200 ms
  of ping, that wait can land in the drop. Until orange has first been alive in the level, the
  host first tells orange's client (`spawn hold 1`), and both clients set
  `cl_showpausedimage 0`. The host then pauses with `IVEngineServer::ServerPause(true, true)` and
  unpauses once the wait is over, or after 10 s. While held, every player's commands are dropped,
  because commands run while paused still move the players' clocks and the CM timer with them. A
  server pause opens neither the CM board nor any menu. The board opens only from
  `+leaderboard`, and our pause screen only follows the game UI.

---

### portal_player_constructor

- **Module:** `server.dll` (Windows), `server.so` (Linux).
- **Function:** `CPortal_Player::CPortal_Player()` at `0x10367ab0`. It stores the vtable
  `0x10670b2c` (RTTI `.?AVCPortal_Player@@`, as in [input_hud.md](input_hud.md)) at `+0x1a`.
- **Used by:** `coop_spawn.cpp` install: the vtable whose slots are hooked.
- **Signature (Windows):** `55 8B EC 51 53 56 57 8B F1 E8 ? ? ? ? C7 86 ? ? ? ? ? ? ? ? C7 06 ? ? ? ? C7 86`,
  `xref_portal_player_vtable = 0x1a`.
- **Signature (Linux):** none yet (#630).
- **Matches:** 1.
- **How found:** xrefs to the vtable's address: the constructor and the destructor both store
  it. The constructor's prologue, its base constructor call and first field stores make the
  match.
- **Evidence:** xrefs `ev_18c0c0d099db…`, constructor bytes `ev_2f148605b988…`, destructor bytes
  `ev_4996edd7ebd2…` (server bundle).
- **Confidence:** observed. **Status:** verified (static and the game test below).
- **Risks:** an update moves it. The fix then fails closed and coop plays as stock.

### player_physics_simulate_slot, player_run_command_slot, entity_think_slot

- **Module:** `server.dll`. Slots of the `CPortal_Player` vtable.
- **Values (Windows):** 108 `CBasePlayer::PhysicsSimulate` (`0x101f97f0`, VPROF name
  "CBasePlayer::PhysicsSimulate"); 453 `CPortal_Player::PlayerRunCommand` (`0x1035e020`,
  called from PhysicsSimulate through `[vtable + 0x714]` with the command and the move helper);
  51 `CBaseEntity::Think` (`0x1004e9b0`, `mov eax, [ecx + 0xc]; jmp eax`: it calls `m_pfnThink`).
- **How found:** PhysicsSimulate by its VPROF string, and its slot in the vtable. Its call to slot
  453 is the run command. The rollover (`0x101f99f0`) reads `gpGlobals + 0x24`
  (simTicksThisFrame) and the limit from `0x100f52e0` (2 only with one player and
  `sv_alternateticks`). `RunCommand`'s think check (`0x101fb0b0`) compares
  `GetNextThinkTick` (`0x100f5860`) with `m_nTickBase`, calls `SetNextThink(-1)`
  (`0x100f8d10`, which writes `+0xa4`), and calls through `[vtable + 0xcc]`, slot 51.
- **Evidence:** PhysicsSimulate pseudocode `ev_4f373da3d172…`, RunCommand containing procedure
  `ev_9d268e5bdde9…`. Ghidra's pseudocode drops the rollover as unreachable, so the rollover was
  read from the assembly.
- **Confidence:** observed. **Status:** verified.

### entity_next_think, player_tick_base, player_game_paused, player_command_contexts

- **Module:** `server.dll`. Offsets in the player.
- **Values (Windows):** `m_nNextThinkTick` `0xa4` (datamap FIELD_TICK, and the field
  SetNextThink writes); `m_nTickBase` `0xed0` (send table); `m_bGamePaused` `0xed4`
  (ProcessUsercmds writes it at `0x101f9d5f`, and RunCommand zeroes the frame time while it is
  set, at `0x101fae9a`); `m_CommandContext` `0xc40`, a CUtlVector (elements `+0`, count `+0xc`).
  A context is `0x24` bytes: its commands' CUtlVector `m_Size` at `+0xc` (non-zero means it has
  commands), `numcmds` `+0x14`, `dropped_packets` `+0x1c`. PhysicsSimulate counts
  `numcmds + dropped` for each context with commands, and counts dropped only below 24.
- `m_lifeState` and `m_fFlags` are the engine's existing `player_life_state` (`0x229`) and
  `entity_flags` (`0xcc`).
- **How found:** PhysicsSimulate's context loop, and ProcessUsercmds' and RunCommand's field
  accesses.
- **Confidence:** observed. **Status:** verified.

### engine_server_net_info_slot, engine_server_paused_slot, engine_server_pause_slot

- **Module:** `engine.dll`. The `CVEngineServer` vtable `0x10379904` (`VEngineServer022`).
- **Values:** 21 `GetPlayerNetInfo(int)` `0x10140900` (for a 1-based index up to maxclients, it
  returns the client's net channel, `client + 0xe0`); 81 `IsPaused` `0x101401b0`
  (`sv.m_State == 3`); 121 `ServerPause(bool pause, bool force)` `0x10140350`. With force, the
  last one sets `sv_pausable` for the call and calls `sv.SetPaused` (`0x10142f70`), which sends
  SVC_SetPause to the clients. It ends with `ret 8`.
- **Evidence (engine bundle):** slot 21 `ev_f96ce7c1…`, slot 81 `ev_f005bf5f…`, slot 121
  `ev_f7bf8452…`, ServerPause's assembly `ev_741ac9b1…`.
- **Confidence:** observed. **Status:** verified.

### net_channel_latency_slot, net_channel_handler_slot, client_force_wait_tick

- **Module:** `engine.dll`. The `CNetChan` vtable `0x1038d95c`.
- **Values:** 10 `GetAvgLatency(int flow)` `0x101b73d0` (`fld [this + 0x564 + flow * 0x1e2c]`);
  50 `GetMsgHandler()` `0x101b70a0`, which returns `[this + 0x4210]`, the handler whose slot 4
  (PacketStart) the channel calls at `0x101bccc8`. On the server the handler is the
  `CGameClient` at `+4` in the full object. `CBaseClient::UpdateAcknowledgedFramecount`
  (`0x10066580`, "Client forced immediate full update.") keeps `m_nForceWaitForTick` at full
  `+0x208`, which is handler `+0x204`.
- **Evidence (engine bundle):** slot 10 `ev_902b470d…`, slot 50 `ev_430d9e9e…`,
  UpdateAcknowledgedFramecount's assembly `ev_9baa8b81…`.
- **Confidence:** observed. **Status:** verified (static).
- **Risks:** a wrong force-wait offset would only mean no hold. The hold is also capped at 10 s.

### client_state_acks

- **Module:** `engine.dll`. `CL_PreprocessEntities` (`0x100928b0`) from its second
  `GetBaseLocalClient` call (`0x100928e7`).
- **Signature (Windows):** `E8 ? ? ? ? 8D B0 ? ? ? ? E8 ? ? ? ? 8B 36 2B B0 ? ? ? ? E8 ? ? ? ? 8B B8 ? ? ? ? E8 ? ? ? ? 2B B8 ? ? ? ? 8B 0D ? ? ? ? 8B 19 57 E8`.
  The call at `+0` reaches `GetBaseLocalClient` (`0x1009eaf0`:
  `mov eax, [0x10433fcc]; add eax, 8; ret`). The operands are `command_ack` `0x4a0c` (`+7`),
  `last_command_ack` `0x4a04` (`+20`) and `m_nServerTick` `0xc4` (`+31`).
- **Matches:** 1.
- **How found:** the function computes `commands_acknowledged = command_ack - last_command_ack`
  and `server_ticks_elapsed = m_nServerTick - last_server_tick`. It passes them, with
  `cl + 0x7c`, to slot 4 of the prediction (`[0x105001dc]`, through `[ebx + 0x10]`). The fix
  reads the offsets from the operands, so it never assumes them.
- **Evidence (engine bundle):** containing procedure `ev_dab6cb22…`, assembly `ev_ab41190d…`.
- **Confidence:** observed. **Status:** verified (static).

### prediction_packet_slot

- **Module:** `client.dll`. `CPrediction` (`VClientPrediction001`), vtable `0x10781634`.
- **Value:** 4 `PreEntityPacketReceived(int commands_acknowledged, int current_world_update_packet, int server_ticks_elapsed)`
  `0x10196cb0`, `ret 0xc`.
- **Evidence (client bundle):** slot `ev_0fde9225…`, assembly `ev_5ad34d24…`.
- **Confidence:** observed. **Status:** verified (static).

---

## The game test

`tests/game/coop_spawn.cfg`, a hidden split-screen run on Windows. `p2sr_coop_spawn_test 1`
treats the split-screen partner as a remote partner that follows. The log showed orange's first
spawn in the level as "respawned on server tick 177, its clock at 183". After `cmd2 kill` it
showed "respawned on server tick 836, its clock at 842" and "landed 71 server ticks after its
respawn". `p2sr_status` listed no `coop_spawn_fix` problem. The network parts need two machines:
schedules reaching orange's client, the prediction correction, and the hold. The hand test is in
#624's PR.

# Coop spawn fix: orange's respawn and drop on the server's clock

Issue #624 makes the coop partner's (orange's) respawn and drop take the same server ticks on
every attempt. The design follows SourceAutoRecord's open PR p2sr/SourceAutoRecord#393. SAR was
read as a reference only. The hooks below were found with REA, and the code
(`src/fixes/coop/coop_spawn.cpp`, and its rules in `coop_spawn_pacing.cpp`) is our own. Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/server.dll` | `deb9fc303fdf4b0b0edcf58c4e1b17fbf20276f047728180f7ba7c8bf510f6b6` | image base `0x10000000`; copy in `research/rea/bin/coop-spawn-624/`, opened in REA (Ghidra) |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | image base `0x10000000`; same folder |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | image base `0x10000000`; same folder |
| Windows | `portal2/bin/server.dll` | `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` | build 27196539 (#1634); copy in `research/rea/bin/1634/new/` |
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | build 27196539 (#1634); same folder, opened in REA (Ghidra) |
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` | build 27196539 (#1634); same folder |
| Linux | `portal2/bin/linux32/server.so` | `cf5326a75931256500afc870af767c5a4bf2fc9e41ced337171e1e13cd96b6f0` | image base `0`; stripped; opened with IDA (idalib) on a copy |
| Linux | `bin/linux32/engine.so` | `3bdd4bf75ed7e03e7795dc0ad12128ad7549852b5f15053e9d54a164df74a199` | image base `0`; same |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c3a12eeb9bfa6b6befe6340da20820287c9ac06189755515555fa8143` | image base `0`; same |

Linux (#630) was found with IDA (idalib) on copies of the Linux binaries, as in
[server_fixes.md](server_fixes.md). The vtables come from their `_ZTV` symbols, and the functions
from their VPROF names. Match counts come from IDA's byte search over the whole file.

REA evidence: `research/rea/coop_spawn-624-server.json`, `coop_spawn-624-engine.json` and
`coop_spawn-624-client.json`. Match counts come from a byte scan of the copied files, with each
hit then opened in REA (README, "Byte scans").

The Windows addresses below are build 23973718's. Build 27196539 (#1634) moved the code but kept
every slot and offset: the functions in slots 51, 108 and 453 of `CPortal_Player` (vtable
`0x10670b3c`; `0x1004eb90`, `0x101f9c90`, `0x1035e290`), 21, 81 and 121 of `CVEngineServer`
(`0x10379814`), 10 and 50 of `CNetChan` (`0x1038da6c`) and 4 of `CPrediction` (`0x10780654`) are the
same instructions as before, and so is `UpdateAcknowledgedFramecount` (`0x100662a0`, still
`+0x208`). Only `GetBaseLocalClient`'s signature had to change, see there.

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
  `cl_showpausedimage 0`. Orange's client does that on its next frame (#2456): inside the line, which
  runs as a command the server sent, the engine refuses the setting, as in
  [coop.md](coop.md) for the guest's answer to a reset. 0.1 s after the line, at every frame rate, the
  host pauses with `IVEngineServer::ServerPause(true, true)`, and unpauses once the wait is over, or
  after 10 s. While held, every player's commands are dropped,
  because commands run while paused still move the players' clocks and the CM timer with them. A
  server pause opens neither the CM board nor any menu. The board opens only from
  `+leaderboard`, and our pause screen only follows the game UI.

---

### CPortal_Player's vtable

- **Declared in:** `src/source_sdk/server/portal_player.h`, `CPortal_Player::table`.
- **Module:** `server.dll` (Windows), `server.so` (Linux).
- **Function:** `CPortal_Player::CPortal_Player()` at `0x10367ab0`. It stores the vtable
  `0x10670b2c` (RTTI `.?AVCPortal_Player@@`, as in [input_hud.md](input_hud.md)) at `+0x1a`.
- **Used by:** `coop_spawn.cpp` install: the vtable whose slots are hooked.
- **Signature (Windows):** `EC 51 53 56 57 8B F1 E8 ? ? ? ? C7 86 ? ? ? ? ? ? ? ? C7 06 ? ? ? ?`,
  the vtable's address at `0x18`.
- **Signature (Linux):** `45 08 83 EC 0C C7 00 ? ? ? ? 05`,
  the vtable's address at 7. The constructor is `0x9a7e90`. GCC inlines the base
  constructors, so the vtable `0xde3b10` (`_ZTV14CPortal_Player + 8`) is stored at `0x9a7fc0`, in
  the middle. The match starts 5 bytes before that store and ends with the first byte after it.
- **Matches:** 1 on each OS.
- **How found:** xrefs to the vtable's address: the constructor and the destructor both store
  it. The constructor's prologue, its base constructor call and first field stores make the
  match. On Linux the vtable has the same two xrefs: the destructor `0x9a72c0` and the
  constructor.
- **Evidence:** xrefs `ev_18c0c0d099db…`, constructor bytes `ev_2f148605b988…`, destructor bytes
  `ev_4996edd7ebd2…` (server bundle).
- **Confidence:** observed. **Status:** verified (static and the game test below).
- **Risks:** an update moves it. The fix then fails closed and coop plays as stock.

### PhysicsSimulate, PlayerRunCommand, Think

- **Declared in:** `src/source_sdk/server/portal_player.h` (the first two), `src/source_sdk/server/entities.h`.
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
- **Values (Linux):** one more each, for GCC's two destructor slots. 109 is `0x9397a0`
  (VPROF "CBasePlayer::PhysicsSimulate"). It reads simTicksThisFrame at `gpGlobals + 0x24` and
  calls `[vtable + 0x718]`, slot 454. 454 is `0x996c80`, CPortal_Player's override: it checks the
  command's angles and ends in a jump to the base class's. 52 is `0x43bb80`, which calls the
  member function pointer at `+0x10`. `CPlayerMove::RunThink` (`0x944110`, VPROF name) compares
  the next think tick with `m_nTickBase` (`+0xee8`), calls SetNextThink(-1), then calls
  `[vtable + 0xd0]` (slot 52), or `0x43bb80`'s body inline when the slot holds it.
- **Confidence:** observed. **Status:** verified.

### CBasePlayer::m_nTickBase, m_bGamePaused, m_CommandContext

- **Declared in:** `src/source_sdk/server/entities.h`.
- **Module:** `server.dll`. Offsets in the player.
- **Values (Windows):** `m_nTickBase` `0xed0` (send table); `m_bGamePaused` `0xed4`
  (ProcessUsercmds writes it at `0x101f9d5f`, and RunCommand zeroes the frame time while it is
  set, at `0x101fae9a`); `m_CommandContext` `0xc40`, a CUtlVector (elements `+0`, count `+0xc`).
  A context is `0x24` bytes: its commands' CUtlVector `m_Size` at `+0xc` (non-zero means it has
  commands), `numcmds` `+0x14`, `dropped_packets` `+0x1c`. PhysicsSimulate counts
  `numcmds + dropped` for each context with commands, and counts dropped only below 24.
- `m_nNextThinkTick` (the field SetNextThink writes), `m_lifeState` and `m_fFlags` are found by
  name ([entity_fields.md](entity_fields.md)).
- **How found:** PhysicsSimulate's context loop, and ProcessUsercmds' and RunCommand's field
  accesses.
- **Values (Linux):** `m_nTickBase` `0xee8`, from the send table registration at `0x93dd38`.
  `m_bGamePaused` `0xeec`, set by ProcessUsercmds (`0x93a080`, slot 453) at `0x93a17f` just
  before it calls PhysicsSimulate. `m_CommandContext` `0xc58`, count at `+0xc` (`0xc64`).
  A context is `0x24` bytes, with the same fields as on Windows. PhysicsSimulate's loop tests
  `+0xc`, adds `+0x14` and `+0x1c`, and counts dropped only up to 23.
- **Confidence:** observed. **Status:** verified.

### IVEngineServer::GetPlayerNetInfo, IsPaused, ServerPause

- **Declared in:** `src/source_sdk/engine/engine_server.h`.
- **Module:** `engine.dll`. The `CVEngineServer` vtable `0x10379904` (`VEngineServer022`).
- **Values:** 21 `GetPlayerNetInfo(int)` `0x10140900` (for a 1-based index up to maxclients, it
  returns the client's net channel, `client + 0xe0`); 81 `IsPaused` `0x101401b0`
  (`sv.m_State == 3`); 121 `ServerPause(bool pause, bool force)` `0x10140350`. With force, the
  last one sets `sv_pausable` for the call and calls `sv.SetPaused` (`0x10142f70`), which sends
  SVC_SetPause to the clients. It ends with `ret 8`.
- **Evidence (engine bundle):** slot 21 `ev_f96ce7c1…`, slot 81 `ev_f005bf5f…`, slot 121
  `ev_f7bf8452…`, ServerPause's assembly `ev_741ac9b1…`.
- **Values (Linux):** the same slots: `IVEngineServer` has no virtual destructor. In the
  `_ZTV14CVEngineServer` vtable, 21 is `0x5860c0` (client `+0xe0` for a 1-based index up to
  maxclients), 81 is `0x586120` (`sv.m_State == 3`), and 121 is `0x588790`, which reads
  `sv_pausable` and calls the server's SetPaused.
- **Confidence:** observed. **Status:** verified.

### INetChannelInfo::GetAvgLatency, GetMsgHandler, CBaseClient::m_nForceWaitForTick

- **Declared in:** `src/source_sdk/engine/net_channel.h`.
- **Module:** `engine.dll`. The `CNetChan` vtable `0x1038d95c`.
- **Values:** 10 `GetAvgLatency(int flow)` `0x101b73d0` (`fld [this + 0x564 + flow * 0x1e2c]`);
  50 `GetMsgHandler()` `0x101b70a0`, which returns `[this + 0x4210]`, the handler whose slot 4
  (PacketStart) the channel calls at `0x101bccc8`. On the server the handler is the
  `CGameClient` at `+4` in the full object. `CBaseClient::UpdateAcknowledgedFramecount`
  (`0x10066580`, "Client forced immediate full update.") keeps `m_nForceWaitForTick` at full
  `+0x208`, which is handler `+0x204`.
- **Evidence (engine bundle):** slot 10 `ev_902b470d…`, slot 50 `ev_430d9e9e…`,
  UpdateAcknowledgedFramecount's assembly `ev_9baa8b81…`.
- **Values (Linux):** in `_ZTV8CNetChan`, 10 is `0x4d9b70` (`fld [this + 0x560 + flow * 0x1e2c]`):
  `INetChannelInfo` has no destructor. 51 is `0x4d98a0` (`mov eax, [this + 0x420c]`), one past
  Windows. `INetChannel`'s two destructor slots come before it. `CBaseClient::UpdateAcknowledgedFramecount`
  (`0x359620`, "Client forced immediate full update.") keeps `m_nForceWaitForTick` at full
  `+0x208`, as on Windows. The handler is the subobject at `+4`: CGameClient's vtable group has
  the `-4` vtable, and its slot 3 is what CNetChan's shutdown calls on the handler
  (`0x4db65c`, `ConnectionClosing`). So it is handler `+0x204` again.
- **Confidence:** observed. **Status:** verified (static).
- **Risks:** a wrong force-wait offset would only mean no hold. The hold is also capped at 10 s.

### GetBaseLocalClient, and the acknowledged commands

- **Declared in:** `src/source_sdk/engine/client_state.h`: `sdk::GetBaseLocalClient`, `sdk::CClientState`.
- **Module:** `engine.dll`. `CL_PreprocessEntities` (`0x100928b0`) from its third
  `GetBaseLocalClient` call (`0x100928e7`).
- **Signature (Windows):** `E8 ? ? ? ? 8D B0 ? ? ? ? E8 ? ? ? ? 8B 36 2B B0 ? ? ? ? E8 ? ? ? ? 8B B8 ? ? ? ?`.
  The call at `+0` reaches `GetBaseLocalClient` (`0x1009eaf0`:
  `mov eax, [0x10433fcc]; add eax, 8; ret`). The operands are `command_ack` `0x4a0c` (`+7`),
  `last_command_ack` `0x4a04` (`+20`) and `m_nServerTick` `0xc4` (`+31`).
- **Matches:** 1 in build 23973718 (`0x100928e7`) and 1 in build 27196539 (`0x100926f2`).
- **Build 27196539 (#1634):** the function (`0x10092690`) has one more test at its start, and the
  compiler now loads the prediction through `edx` (`8B 15 ...; 8B 1A`) where it used `ecx`
  (`8B 0D ...; 8B 19`). The signature had those two register bytes fixed, so it matched nothing and
  the fix stayed off. The signature ends before them now, and install still compares the three
  operands with `sdk::CClientState`'s offsets. The operands are unchanged: `0x4a0c`, `0x4a04` and
  `0xc4`.
  `GetBaseLocalClient` is `0x1009e9b0`, the same three instructions. REA evidence:
  `research/rea/coop_spawn-1634-engine.evidence.json`, containing procedure `ev_5f976518396d…`,
  assembly `ev_5199b100a5e1…`, `GetBaseLocalClient` `ev_7c08bbc7fbff…`.
- **How found:** the function computes `commands_acknowledged = command_ack - last_command_ack`
  and `server_ticks_elapsed = m_nServerTick - last_server_tick`. It passes them, with
  `cl + 0x7c`, to slot 4 of the prediction (`[0x105001dc]`, through `[ebx + 0x10]`). The fix
  compares the operands with `sdk::CClientState`'s offsets and stays off when one differs.
- **Evidence (engine bundle):** containing procedure `ev_dab6cb22…`, assembly `ev_ab41190d…`.
- **Signature (Linux):** `E8 ? ? ? ? 8B 98 ? ? ? ? E8 ? ? ? ? 2B 98 ? ? ? ? E8 ? ? ? ? 8B B0 ? ? ? ? E8 ? ? ? ? 8B`,
  matched at `0x3b4e0a` in `CL_PreprocessEntities` (`0x3b4de0`). The call at `+0` reaches
  `GetBaseLocalClient` (`0x3c5780`: `mov eax, [0xa9bbf0]; add eax, 4; ret`). The operands are
  `command_ack` `0x49f0` (`+7`), `last_command_ack` `0x49e8` (`+18`) and `m_nServerTick` `0xb8`
  (`+29`). The function was found through the prediction global (`0xa8a8f4`, stored after
  `VClientPrediction001` is looked up): it passes the two differences, with `cl + 0x70`, to the
  prediction's `[vtable + 0x14]`, slot 5.
- **Matches:** 1 on each OS.
- **Confidence:** observed. **Status:** verified (static).

### IPrediction::PreEntityPacketReceived

- **Declared in:** `src/source_sdk/client/prediction.h`.
- **Module:** `client.dll`. `CPrediction` (`VClientPrediction001`), vtable `0x10781634`.
- **Slot:** 4 `PreEntityPacketReceived(int commands_acknowledged, int current_world_update_packet, int server_ticks_elapsed)`
  `0x10196cb0`, `ret 0xc`.
- **Evidence (client bundle):** slot `ev_0fde9225…`, assembly `ev_5ad34d24…`.
- **Slot (Linux):** 5, one past Windows (GCC's two destructor slots). In `_ZTV11CPrediction`,
  slot 5 is `0xd604c0` (VPROF "CPrediction::PreEntityPacketReceived"), cdecl with `this` and the
  three ints.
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

On build 27196539 (#1634) the same run showed both `cmd2 kill` drops landing 71 server ticks after
their respawn. A run of two copies over loopback (`scripts/coop_test.ps1`, the guest killing itself
twice) also showed the network parts except the hold: the host counted 2 respawns and 2 schedules
with a 71-tick drop, and orange's client took both schedules and corrected its prediction 62 times.

The hold was never seen in a game so far, and neither was the refused setting (#2456): both are read in
the code. `client.dll` (build 27196539) registers `cl_showpausedimage` with no flags at all
(`0x106f6f60`, plain disassembly, not REA), so not with the `FCVAR_SERVER_CAN_EXECUTE` such a line needs. To bring it about: two copies with `net_fakelag 150` on both, set on the host after
`map_loaded`, and a level change while the guest records a demo. The host's `console.log` has
"holding the game for orange's full update", and the guest's has no refused `cl_showpausedimage`.

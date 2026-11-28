# Coop: playing with a stock partner

Task 2.11 (#27). Feeds task 3.12 (coop) and the engine bridge (#8, [engine_events.md](engine_events.md)).
Format: [README](README.md).

> **Work in progress.** Sections still to be written are listed under "What's left" at the end.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | image base `0x10000000`; same file as in engine_events.md |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | same file as in engine_events.md |
| Windows | `portal2/bin/server.dll` | `deb9fc303fdf4b0b0edcf58c4e1b17fbf20276f047728180f7ba7c8bf510f6b6` | same file; "Portal 2 build 23973718" |

All were copied to `research/rea/bin/` and only the copies were opened.

Evidence bundles: `research/rea/coop_server_dll.evidence.json` (server.dll records) and
`research/rea/coop_engine_dll.evidence.json` (engine.dll records).
Evidence ids below are the first 12 hex digits of REA's `ev_...` ids.

Linux: REA on this Windows host can't open 32-bit ELF files (see [loader.md](loader.md)). Every
Linux claim below is **unverified on Linux, needs a Linux REA host**, unless it says otherwise.
The facts here are about the game's own netcode and data tables, which are built from the same
code on both OSes, so they are expected to hold there too; offsets are not.

Words used here:
- **host**: the player whose game runs the server (a listen server). Online, the host is player 1;
  in splitscreen both players are on the host's machine.
- **guest**: the other player in online coop. Its game runs only the client; the server runs on
  the host's machine.
- **stock**: the unmodified game (or the game with SAR).

---

## Windows: what crosses the network

### The player data table (`DT_Portal_Player`)

- **Module:** `server.dll`.
- **Function:** the send table builder for `CPortal_Player`, `0x1035a270`, RVA `0x35a270`. It
  lists every player field the server sends to clients and with which proxy.
- **Facts (observed):**
  - The base entity's `m_vecOrigin` is excluded and replaced by two sub-tables: `portallocaldata`
    (sent only to the player itself) and `portalnonlocaldata` (sent to everyone else).
  - `portalnonlocaldata` (`DT_PortalNonLocalPlayerExclusive`, builder `0x1035a030`) carries
    `m_vecOrigin` (no scaling, full float) and `m_vecViewOffset[0..2]`. So **every client gets the
    other player's position** whenever the server sends that player entity.
  - `m_angEyeAngles[0]` and `[1]` are in the main table (11 bits each), so the other player's view
    angles arrive too, at low precision.
  - `m_StatsThisLevel` (`+0x1640`, table `DT_PortalPlayerStatistics`) is in the main table but
    uses the same proxy as `m_PortalLocal` and `portallocaldata` (`0x101e7520`). That proxy
    (`0x102444c0`) builds a recipient mask of the player itself plus the other splitscreen players
    on the same connection. **Each player gets only its own statistics.**
  - The proxy of `portalnonlocaldata` (`0x101e7540` → `0x10244630`) is the inverse: everyone but
    the player (and its splitscreen siblings).
- **Evidence:** `procedure_pseudo_code` `ev_4257dc40962d` (`DT_Portal_Player`),
  `ev_faa5fe0b0d18` (`DT_PortalNonLocalPlayerExclusive`), `ev_6db4e092981c` and
  `ev_2128310a46a7` (local-only proxy), `ev_928a7ed2c096` and `ev_b112763de5be` (non-local proxy);
  strings `ev_6853f2161ddd`, `ev_d86dd0f85ebc`; xrefs `ev_a05abe1b7bc1`, `ev_1abc57650a46`.
- **Confidence:** observed (static). **Status:** verified (static, Windows); unverified on Linux,
  needs a Linux REA host.

### `DT_PortalPlayerStatistics` (the CM timer value on the network)

- **Module:** `server.dll`, builder `0x103d0300`, RVA `0x3d0300`.
- **Fields, offsets inside `m_StatsThisLevel` (player `+0x1640`):** `iNumPortalsPlaced` `+4`
  (player `+0x1644`), `iNumStepsTaken` `+8` (`+0x1648`), `fNumSecondsTaken` `+0xc` (`+0x164c`),
  `fDistanceTaken` `+0x10` (`+0x1650`). These are the same player offsets engine_events.md uses
  for the CM timer and the portal count.
- **Encoding:** `fNumSecondsTaken` is a float prop with 32 bits, which the engine sends unscaled:
  the guest receives the exact float the server holds.
- **When it changes:** the statistics update `0x1035e570` (engine_events.md) adds
  `curtime - last` each player think and calls the network var's state-changed hook before every
  write, so each change is sent.
- **Evidence:** `ev_d1bee6126c33` (table), `ev_7479f6ad1112` and `ev_3dcfc03314fb` (string and
  xrefs), `ev_733dd6096e52` (the update and its state-changed call).
- **Confidence:** observed (static). **Status:** verified (static, Windows); the value on a real
  guest is unverified (needs a live online coop session).

### Buttons are not networked

- **Module:** `server.dll`.
- **Facts:** the only reference to the string `m_nButtons` (`0x106164c8`) is a save/restore field
  description (`mov [desc], "m_nButtons"; mov [desc+4], 0xb28` at `0x101f44f0`), not a send prop.
  No other player button field (`m_afButtonPressed`, `m_afButtonLast`, ...) was seen in a send
  table builder. The other player's inputs travel client → server only (as user commands).
- **Evidence:** `search_strings` `ev_da8948285d63`, `xrefs` `ev_0d2b82141f12`, `read_bytes`
  `ev_2342fe9f135d`.
- **Confidence:** observed for `m_nButtons`; inferred for the other button fields (strings seen,
  their xrefs not each opened). **Status:** verified (static, Windows).

### The CM end: `ScoreboardTempUpdate` and `write_leaderboard`

- **Module:** `server.dll`.
- **Function:** the CM result writer `0x103d64a0`, RVA `0x3d64a0`, called from the level-end
  routine `0x103d69c0` (engine_events.md). For every connected player `1..maxClients`:
  - time = the **first** player's `fNumSecondsTaken * 100`, as an integer (centiseconds; the same
    value for everyone);
  - portals = that player's `iNumPortalsPlaced`, or a shared count from a global object when it
    exists (`+0x27c`; coop's shared portal count, inferred);
  - sends KeyValues `write_leaderboard` with `challenge_besttime_<map>` / `besttime` and
    `challenge_portals_<map>` / `portals` to that player (`0x10281400`, engine server interface
    `+0x21c`, the KeyValues-to-client call);
  - sends the user message `ScoreboardTempUpdate` (registered with size 8 at `0x10375550`) with two
    longs, portals then time, reliably to that player.
- **What this means for a guest:** a guest of a stock host is told the official CM time and portal
  count at the end of a coop CM run, by message, at the moment the server finishes the level.
- **Evidence:** `ev_477716b813d3` (writer), `ev_1fc9a6d82958` (KeyValues send),
  `ev_51ceea9d0022` (user message table), strings and xrefs `ev_6bc4864f8471`, `ev_413310464a65`.
- **Confidence:** observed (static). **Status:** server side verified (static, Windows). The
  client-side receipt is in "What's left".

### The coop CM flags (`challenge_mode_end_node`)

- **Module:** `server.dll`.
- **Function:** the end node's touch handler `0x103b0470` (engine_events.md). In multiplayer it
  sets `+0x4b1` when a team 2 player touches it and `+0x4b0` for team 3, then calls `0x103b0340`,
  and finishes the level only when both are set.
- **`0x103b0340`** writes the node's networked `m_nSkin` (`+0x37c`, a send prop: `push 0x37c;
  push "m_nSkin"` at `0x100c0300` and `0x10109b50`) through the network-state-changed path:
  `3` = no flag, `2` = only team 3's, `1` = only team 2's, `0` = both.
- **What this means for a guest:** each flag touch is visible on every client as a skin change
  of the end node entity, about one snapshot later. Which team touched follows from the value.
- **Evidence:** `ev_45486bcf8582` (touch), `ev_f9f20af99db2` (skin writer), `ev_c180c8ff2560`,
  `ev_8b67e754f5c0`, `ev_297ad699b3cb`, `ev_d5764358635d` (m_nSkin send props),
  `ev_152b7f227fd7` (class name string).
- **Confidence:** observed for the server logic; inferred that the client sees the node's skin
  (the node must be sent to the client, which holds for a visible model in view but wasn't
  checked). **Status:** unverified on a guest (needs a live online coop CM run).

### Client commands to a stock server are not silent

- **Module:** `server.dll`, the client command handler `0x10119a10`.
- **Fact:** a command the server game doesn't know ends in a console print back to the sender,
  `Unknown command: %s` (`0x1027f100( player, 2, ... )`, print level 2 = console).
- **Means:** `cmd p2sr_...` sent to a stock host isn't an error for the host, but it does print
  on the sender, so it's ruled out as the detection channel.
- **Evidence:** `ev_7afeae652a4f`, `ev_88eb64caf771`, `ev_ef34dbf38d23`.
- **Confidence:** observed. **Status:** verified (static, Windows).

---

## Windows: the engine's side of the connection

### Userinfo settings: what a server does with a key it doesn't know

- **Module:** `engine.dll`.
- **Facts (observed):**
  - `NET_SetConVar` (the message a client uses to send its userinfo settings, name
    `net_SetConVar`) reads a count byte and then that many name / value pairs of up to 260 bytes
    each (`ReadFromBuffer` `0x101d1e70`). Its `Process` (`0x10066cc0`) hands it to the receiving
    side's handler.
  - On the server, the connected client's handler (`CGameClient`, found from its RTTI: type
    descriptor `0x1043680c`, complete object locators `0x10422758` (offset 4, the `IClient` part)
    and `0x1042276c` (offset 8, the message-handler part), vtables `0x1037430c` and `0x103742c4`)
    handles it in `0x10066300` → `0x100662a0`. That function **stores every pair as given** in
    the client's settings key-values (`[this+0xa8]`, `SetString( name, value )`), with no check
    of the name and no message, and marks the settings as changed (`[this+0xac] = 1`). It stops
    storing once the client has sent 1000 pairs on that connection (`[this+0xa4]`, compared with
    `0x3e8`); later ones are dropped silently.
  - The engine's `IVEngineServer::GetClientConVarValue( client, name )` (`0x10140da0`) reads a
    stored value back through `IClient` slot 20 (`+0x50`, `GetUserSetting` `0x100649c0`). An
    unset name returns `""`; only if the server itself has no cvar of that name does it print
    `GetUserSetting: cvar '%s' unknown.`, and only as a developer message.
  - `cl_updaterate` is registered with flags `0x280` (`FCVAR_USERINFO | FCVAR_ARCHIVE`, the
    public SDK values) and default `"20"` (`push 0x280` at `0x103343c8`). So `0x200` is the
    userinfo flag here, and a client cvar with it is what goes out in `NET_SetConVar`.
- **Means:** a userinfo setting the stock game doesn't know is stored on a stock host and never
  read, with nothing shown on either side. A P2SR host can read it with `GetClientConVarValue`.
- **Evidence:** strings `ev_2a876c3a7642`; `ev_693ad20a24c5` (read), `ev_4cb2e74412c1`
  (process), `ev_b7da348b1e83`, `ev_aaf2eb254519`, `ev_310150ed7b85`, `ev_6da701447b8c`,
  `ev_e1372e21cdbc`, `ev_45e05439a02a`, `ev_2c6e7410faf1`, `ev_ef554789fa0e` (RTTI and vtables),
  `ev_f2b8e525d21d`, `ev_bbcd41ed6ce7`, `ev_f8b47e367848` (the store), `ev_0b595f4978f7`
  (`GetClientConVarValue`), `ev_1e979b666588` (`GetUserSetting`), `ev_375b9df280a4`,
  `ev_57e89fa1d0bd`, `ev_042f55750749` (`cl_updaterate`).
- **Confidence:** observed (static). That the client sends a new userinfo cvar at connect and on
  change follows from `cl_updaterate` working that way; inferred, not traced in the client state.
- **Status:** verified (static, Windows); not seen live (needs two machines).

### Server cvars sent to a client it doesn't know

- **Module:** `engine.dll`, the client state's `NET_SetConVar` handler `0x1006c2e0`.
- **Fact:** for each pair the server sends, the client looks the name up. An unknown name prints
  `SetConVar: No such cvar ( %s set to %s), skipping` to the console; a known one that isn't
  `FCVAR_REPLICATED` (`0x2000`) prints `Can't set server cvar ...`.
- **Means:** a P2SR host must never register an `FCVAR_REPLICATED` cvar of its own: the server
  would send it to a stock guest, which would print a line per value.
- **Evidence:** `ev_d197c57144e3`, xrefs `ev_d5e175788a3d`, `ev_41894a8c4fd1`.
- **Confidence:** observed. **Status:** verified (static, Windows).

### Commands a server sends to a client

- **Module:** `engine.dll`, the command dispatcher `0x10158fd0`.
- **Fact:** when a command comes from the server (a remote one, not the client's own listen
  server), a command without `FCVAR_SERVER_CAN_EXECUTE` (`0x10000000`) is refused with the
  warning `FCVAR_SERVER_CAN_EXECUTE prevented server running command: %s`; an unknown command
  prints `Unknown command "%s"`. A command that has the flag runs silently.
- **Means:** a P2SR host can talk to a P2SR guest with string commands to a guest command
  registered with `FCVAR_SERVER_CAN_EXECUTE`; it must only do so once it knows the guest runs
  P2SR, or a stock guest prints `Unknown command`.
- **Evidence:** `ev_cb39d8b5883b`, `ev_ce6c6362526e`, `ev_2e221b6ce059`, `ev_e0a92ec67598`.
- **Confidence:** observed. **Status:** verified (static, Windows).

### Version, protocol and content checks

- **Module:** `engine.dll`.
- **Facts (observed):**
  - The server compares the client's network protocol with its own (`0x10142420`, the value from
    the global read by `0x101f7690`) and rejects any difference with `This server is using a
    newer / older protocol ( %i ) than your client ( %i )`. Both players must run the same game
    build.
  - On connect the client checks the map's CRC against the server's (`CL_CheckCRCs`,
    `0x10095230`): a different map disconnects with `Your map [%s] differs from the server's`.
    The CRC of `bin\client.dll` on disk is compared too, but a mismatch is only a warning.
  - `sv_pure` and `sv_consistency` exist and are reported to the client (strings).
- **Means:** same game version, same map files, same content mounts. Our in-memory changes don't
  change any file, so they don't change any CRC.
- **Evidence:** `ev_d554adfaaaab` (strings), `ev_ef7d7ea7aa95`, `ev_9e43fa84928c`,
  `ev_b28deab1683b`, `ev_39b4e779d118` (protocol), `ev_ccde607b340d`, `ev_038fd54a7c4d`,
  `ev_afe2f2476142` (CRC checks).
- **Confidence:** observed. **Status:** verified (static, Windows).

---

## What's left (WIP)

- client.dll: `ScoreboardTempUpdate` handler on the guest; interpolation delay.
- The summary tables: what a guest and a host see, splitscreen vs online, which events can fire
  on a guest and with what delay; compatibility rules; recommended channel and timer sync.

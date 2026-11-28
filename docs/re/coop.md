# Coop: playing with a stock partner

Task 2.11 (#27). Feeds task 3.12 (coop) and the engine bridge (#8, [engine_events.md](engine_events.md)).
Format: [README](README.md).

The first half answers the issue's questions; every answer points at an evidence section in the
second half. Static facts were checked in REA (`client.dll` by a script, see below); nothing here was seen in a real two-player
session, which isn't possible on the analysis machine, and every claim that needs one says so.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | image base `0x10000000`; same file as in engine_events.md |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | same file as in engine_events.md |
| Windows | `portal2/bin/server.dll` | `deb9fc303fdf4b0b0edcf58c4e1b17fbf20276f047728180f7ba7c8bf510f6b6` | same file; "Portal 2 build 23973718" |

All were copied to `research/rea/bin/` and only the copies were opened.

Evidence bundles: `research/rea/coop_server_dll.evidence.json` (server.dll records) and
`research/rea/coop_engine_dll.evidence.json` (engine.dll records). REA's Ghidra analysis of
`client.dll` timed out again (`search_strings`, 330 s, as in #8), so the two `client.dll` facts
were checked by disassembling the copied file with a script (capstone); the output is in
`research/rea/coop_client_dll_script.txt`, and those facts say so.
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
- **snapshot delay**: the time from a server tick to the client applying it: the one-way network
  latency plus up to one snapshot interval, `1 / cl_updaterate` (default 20, so up to 50 ms;
  `sv_minupdaterate` and `sv_maxupdaterate` exist in `engine.dll` and presumably bound it; the
  clamp wasn't traced). Networked values are
  applied when the snapshot arrives; only drawn positions add interpolation on top.

---

## Answers

### What a guest of a stock host can see

| What | Can the guest see it? | How, and how late | Evidence |
|---|---|---|---|
| Entity inputs (`AcceptInput`) | **No.** Only their effects: entity fields that are networked, sounds, user messages. | n/a | inputs run only in `server.dll` (engine_events.md, `accept_input`) |
| Its own position and velocity | Yes | predicted locally, no delay | client prediction (inferred, standard Source) |
| The partner's position | **Yes**, full float, and view angles at 11 bits | snapshot delay, then interpolation if read from the drawn entity | [player data table](#the-player-data-table-dt_portal_player) |
| The partner's velocity | Not sent; derive it from successive positions | snapshot delay | [player data table](#the-player-data-table-dt_portal_player) |
| The partner's buttons and analog input | **No** | n/a | [buttons](#buttons-are-not-networked) |
| Its own CM statistics: seconds taken (exact float), portals placed, steps | **Yes**, its own only | snapshot delay; the value itself is exact, so the tick it refers to can be rebuilt (see below) | [statistics](#dt_portalplayerstatistics-the-cm-timer-value-on-the-network) |
| The partner's CM statistics | **No** (sent to the owner only) | n/a | [player data table](#the-player-data-table-dt_portal_player) |
| The official CM result at the end (time in centiseconds, portals) | **Yes**: `ScoreboardTempUpdate`, sent reliably to every player | one-way latency, at the server tick the level ends | [CM end](#the-cm-end-scoreboardtempupdate-and-write_leaderboard), [client handler](#client-scoreboardtempupdate-handler) |
| CM flags touched (coop) | **Yes, indirectly**: the end node's `m_nSkin` changes per team | snapshot delay | [coop flags](#the-coop-cm-flags-challenge_mode_end_node) |
| Level changes | Yes: the client's own level init and shutdown run on a guest too; map name from the client state | when the client loads | engine_events.md (`IBaseClientDLL` slots 6, 7; `GetLevelNameShort`) |

**Only the host's server knows:** every entity input and output, trigger touches, the server's
own tick and `curtime` (a guest sees the server tick only through snapshots), both players'
buttons, the partner's statistics, and the exact moment of a flag touch.

**Rebuilding exact ticks on a guest.** `fNumSecondsTaken` arrives as the exact float the server
holds. A guest that receives it in a snapshot for server tick `T` knows the count started at
`T - round( seconds / interval )`, so a late snapshot shifts when the guest *learns* a time, not
the time itself. The game's own count has the float drift that engine_events.md describes; the
official result is what `ScoreboardTempUpdate` reports.

**Whose time is official in coop.** The result writer takes the seconds of the **first** player
it finds (player 1, the host online) for everyone. A guest's own counter starts at its own spawn
and can differ, so a guest that times from its own statistics shows its own count, and the
official time arrives with `ScoreboardTempUpdate`.

### What the host sees about the guest, and splitscreen vs online

- **Online host:** the guest is a normal server player (edict 2), so everything engine_events.md
  reads for player 0 works for the guest too: position and velocity from the server entity,
  buttons and analog input from `m_LastCmd` (the last user command the server processed, so
  they lag by the guest's latency and arrive in command batches), and its statistics. The host
  also runs the server, so every server-only event works. Only what happens on the guest's
  screen (its prediction, its frame times) is unknown to the host.
- **Splitscreen:** both players are on one machine and one connection. The server is local, so
  both players are "host" players for every event. The local-only send tables go to the player
  *and its splitscreen siblings* (the proxy's recipient loop), so each slot's client entity
  also has the other slot's statistics. There's no second machine, so detection and sync don't
  apply: both players are on the same client.
- **Online guest:** as in the table above.

### Which events can fire on a guest of a stock host

| Event | On a guest | Source on the guest | Delay |
|---|---|---|---|
| `map_loaded`, `level_end` | yes | the client's level init / shutdown (as on the host) | none beyond the load itself |
| `level_start` | yes | same gates as on the host (in game, connected, loading screen gone) | none |
| `restart` | yes, as a level reload | same as the host (reload of the same map) | none |
| `player_spawn` | yes for the local player (respawn seen on the client entity); not for the partner | inferred, needs a guest run | snapshot delay |
| `cm_timer_start` | yes, from the local player's networked `fNumSecondsTaken` restarting from 0; the tick is rebuilt exactly | statistics | snapshot delay to learn it |
| `cm_timer_stop` (finished) | yes, from `ScoreboardTempUpdate`, with the official time | user message | one-way latency |
| `cm_timer_stop` (not finished) | yes, at `level_end` / `restart` | client level events | none |
| `cm_flags` | yes in coop, from the end node's `m_nSkin` (which team, not which tick exactly) | entity field | snapshot delay |
| `portal_placed` | the local player's: yes, from its networked `iNumPortalsPlaced` going up; the partner's: no | statistics | snapshot delay |
| `entity_input` | **no** | server only | n/a |
| `frame`, `demo_start`, `demo_stop`, `mode_changed` | yes, client side | unchanged | none |

So on a guest the triggers feature (#28) can use zones, load rules and flags, but not entity
input rules; `p2sr_status` says so (contracts.md, `Events::available`).

### Network compatibility rules

What the client must never do, so a stock partner keeps working:

1. **Same game build and protocol.** The server rejects any other network protocol
   ([version checks](#version-protocol-and-content-checks)). The client never reports a
   different version or patches the protocol number.
2. **No new or changed network messages.** No new message types, no changed user message sizes
   (`ScoreboardTempUpdate` is fixed at 8 bytes), no changed send tables. Our only traffic is a
   userinfo setting and, once both sides know each other, string commands to our own command.
3. **No `FCVAR_REPLICATED` cvars of our own.** A host would send them to a stock guest, which
   prints a line for each ([server cvars](#server-cvars-sent-to-a-client-it-doesnt-know)).
4. **No string commands to a partner that isn't known to run P2SR.** A stock guest prints
   `Unknown command`; a stock host answers a `cmd` it doesn't know with a console print
   ([client commands](#client-commands-to-a-stock-server-are-not-silent),
   [server commands](#commands-a-server-sends-to-a-client)).
5. **No server-side gameplay changes in Run mode** (plan section 1): the host's server is shared
   with the partner, so anything `practice_only` changes the partner's game too.
6. **Same files and mounts.** Maps are CRC-checked on connect and a different map disconnects;
   `sv_pure` and file consistency exist. The client only changes memory, never files, and must
   not add search paths or content in coop that a stock partner lacks.
7. **Stay under the userinfo budget.** A server stores at most 1000 userinfo pairs per
   connection and drops the rest silently ([userinfo](#userinfo-settings-what-a-server-does-with-a-key-it-doesnt-know)),
   so the userinfo setting is for detection, not for a stream of updates.

### The detection channel

**Recommended: one userinfo setting, answered by a command.**

1. The client registers `p2sr_coop` (name to be fixed in task 3.12) as a client cvar with
   `FCVAR_USERINFO` (`0x200`), set to the client's coop protocol version, for example `1`. The
   engine sends it to the server with the rest of the userinfo at connect and whenever it
   changes.
2. **A stock host** stores it in the guest's settings and never reads it: no message, no error,
   on either side ([userinfo](#userinfo-settings-what-a-server-does-with-a-key-it-doesnt-know)).
3. **A P2SR host** reads `GetClientConVarValue( guest, "p2sr_coop" )` when the guest connects
   (and after settings change). A non-empty value means the guest runs P2SR. The host registers
   the same cvar itself, so the lookup for a stock guest returns `""` without even a developer
   message.
4. The host answers through `IVEngineServer::ClientCommand( guest, "p2sr_coop_hello <version>" )`.
   The guest's `p2sr_coop_hello` command is registered with `FCVAR_SERVER_CAN_EXECUTE`, so it
   runs silently ([server commands](#commands-a-server-sends-to-a-client)). The host only sends
   it after step 3, so a stock guest never receives it.
5. From then on both sides know. A P2SR guest that never gets the hello is with a stock host and
   times locally. A P2SR host that never sees the setting is with a stock guest and sends nothing.

Ruled out:
- `cmd p2sr_...` from the guest to a stock host: the host's server prints `Unknown command` back
  to the guest ([client commands](#client-commands-to-a-stock-server-are-not-silent)).
- Chat messages: the stock partner sees them.
- New network messages or user messages: rule 2.
- `clc_CmdKeyValues` / `svc_CmdKeyValues`: they exist in this engine (`engine.dll` has the
  RTTI names `CLC_CmdKeyValues` and `SVC_CmdKeyValues` and the strings `Client::CmdKeyValues`,
  `Server::CmdKeyValues`), but what a stock `server.dll` does with an
  unknown key-values name wasn't traced; not needed, since the userinfo route is proven silent.
- Steam lobby or P2P data: outside the game's network and the plan's "everything is local" rule.

**Checking it in a game:** needs two machines and two Steam accounts. P2SR guest with a stock
host: the guest's console shows nothing new, and `p2sr_status` shows coop partner `stock`. P2SR
host with a stock guest: nothing new on either console with `developer 1`. Both P2SR: both
`p2sr_status` show partner `p2sr`. **Unverified: needs a live online coop session.**

### Timer and split sync (both players on P2SR)

- **The host is the authority.** It runs the server, so its CM timer, splits and trigger
  matches (including entity inputs) are exact. The guest's own view is a subset.
- **Host → guest:** string commands to the guest's `FCVAR_SERVER_CAN_EXECUTE` command, one per
  event: `p2sr_coop_sync start <tick>`, `split <index> <tick>`, `stop <tick> <finished>`, plus
  the run id (map and attempt) so a late command for an old attempt is dropped. Server ticks,
  never wall-clock time, so latency doesn't change a time. Commands go through the reliable
  stream and arrive in order. The host never sends per-frame updates: a handful of commands per
  attempt.
- **Guest → host:** none needed for timing. If a guest-only fact is ever needed (for example its
  PB for the partner comparison), send it once per change by updating a second userinfo
  setting, staying well under the 1000-pair budget, or by `cmd` once both sides know each other
  (the host's own server then handles it; adding that hook is engine/ work and needs an issue).
- **What the guest shows:** the host's times as soon as they arrive; until then its own local
  timer, then corrected to the host's tick when the command arrives (about one round trip).
- **The official time** is still `ScoreboardTempUpdate`, which both players get from the game
  itself; the synced time must match it to the centisecond, which task 3.12 can test.
- **With a stock partner:** no sync; each player times locally from what it can see, and a guest
  uses `ScoreboardTempUpdate` for the final time.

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
  client-side receipt is under [client.dll](#client-scoreboardtempupdate-handler).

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

## Windows: client.dll

REA timed out on `client.dll` (see the header), so these two facts come from a capstone
disassembly of the copied file (`research/rea/coop_client_dll_script.txt`): weaker evidence than
the REA records above, and worth re-checking in REA once it can load the module.

### Client `ScoreboardTempUpdate` handler

- **Module:** `client.dll`.
- **Registration:** the message is registered with size 8 at `0x102b5200` (the same name and
  size as the server's registration at `0x10375550`). A hook binding at `0x10701a50` registers
  handler `0x103522a0` for the name string at `0x107c6a6c` (`ScoreboardTempUpdate`).
- **Handler `0x103522a0`:** reads two 32-bit values in the order the server writes them:
  portals into `0x10945844` and time in centiseconds into `0x10945848`. It keeps the minimum of
  each as the best (`0x1094583c` portals, `0x10945840` time), and copies the map's short name
  (engine interface vtable `+0xd4`, `GetLevelNameShort` in engine_events.md) into `0x10a23c98`.
- **What it means for a guest:** a stock host's server sends this message to every player at the
  end of a CM run, so a guest receives the official time and portal count without any help
  from the host. A guest-side reader can take the values from these globals or, better, hook the
  handler in `engine/` (through an issue), since it runs once per message.
- **Signatures:** none are added by this note. A task that reads these globals adds the
  signature for each OS with its own `docs/re/` note.
- **Not traced:** how the client handles the `write_leaderboard` KeyValues. The name isn't a
  string in `client.dll` or `engine.dll`, so the lookup is by hashed or symbol name somewhere
  else. The guest doesn't need it: `ScoreboardTempUpdate` carries the same two numbers.

### Interpolation

`cl_interp`, `cl_interp_ratio` and `cl_interpolate` exist in `client.dll`. They delay only how
other entities are *drawn* (standard Source: by about `cl_interp_ratio / cl_updaterate`). A
feature that reads the partner's position from the drawn client entity sees it that much later
than the snapshot; reading networked values (statistics, `m_nSkin`) isn't affected. Not traced
in REA.

---

## Unverified, and how to check it

| Claim | Why it's unverified | Check |
|---|---|---|
| Everything that needs two players: the guest sees the partner's position, its own statistics, `ScoreboardTempUpdate`, the end node's `m_nSkin` | no real online coop session on the analysis machine | online coop, P2SR on the guest only: log the values per tick next to the host's server values |
| The end node is transmitted to clients (not server-only or culled) | its send table was found, its transmit rules weren't | as above: does the guest's client entity exist and change skin |
| Snapshot delay and interpolation numbers | from cvar defaults and standard Source behaviour, not traced | log server tick in the snapshot vs arrival time on the guest |
| The 1000-pair userinfo budget resets on a map change or reconnect | the counter's reset wasn't traced | change `p2sr_coop` more than 1000 times in one session, with `developer 1` |
| `client.dll` facts | script disassembly only, REA timed out | reopen in REA when the provider can load `client.dll` |
| The guest's own CM statistics restart on the guest's spawn | inferred from the server update code | in coop, compare both players' `fNumSecondsTaken` at the end |
| Silent detection end to end (no console line on either side) | needs two machines | the steps under "The detection channel" |
| Every Linux claim | no Linux REA host | redo each section on the Linux binaries (`server.so`, `engine.so`, `client.so`) |

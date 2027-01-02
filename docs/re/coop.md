# Coop: playing with a stock partner

Task 2.11 (#27). Feeds task 3.12 (coop) and the engine bridge (#8, [engine_events.md](engine_events.md)).
What the client now does with it as a guest and in the channel (#103) is under
[The client's coop code](#the-clients-coop-code-103).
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
| Windows | `bin/vstdlib.dll` | `4558d3644633d896b9cf31127bf6f3a5d66e985fdc90b966e86c24d89c2bad94` | same file as in console.md; used by [Coop level timing](#coop-level-timing-395) |
| Linux | `portal2/bin/linux32/client.so` | `9dd3792c3a12eeb9bfa6b6befe6340da20820287c9ac06189755515555fa8143` | used by [Coop level timing](#coop-level-timing-395) (#423) |
| Linux | `bin/linux32/libvstdlib.so` | `e75a31ddabdd225d21ef2f69ad1a79ac7bf470263a85c5162162462e1a247ccb` | used by [Coop level timing](#coop-level-timing-395) (#423) |

All were copied to `research/rea/bin/` and only the copies were opened.

Evidence bundles: `research/rea/coop_server_dll.evidence.json` (server.dll records) and
`research/rea/coop_engine_dll.evidence.json` (engine.dll records). REA's Ghidra analysis of
`client.dll` timed out again (`search_strings`, 330 s, as in #8), so the two `client.dll` facts
were checked by disassembling the copied file with a script (capstone); the output is in
`research/rea/coop_client_dll_script.txt`, and those facts say so.
Evidence ids below are the first 12 hex digits of REA's `ev_...` ids.

Linux: REA on this Windows host can't open 32-bit ELF files (see [loader.md](loader.md)), so the Linux
binaries were read in IDA: the client's own coop code ([below](#the-clients-coop-code-103), #165) and
the notes that give Linux addresses. A note without one wasn't read on Linux.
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
| Entity inputs (`AcceptInput`) | **No.** Only their effects: entity fields that are networked, sounds, user messages. | n/a | inputs run only in `server.dll` (engine_events.md, `CBaseEntity::AcceptInput`) |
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
| `coop_level_resume`, `coop_level_transition` | yes (#395): the server sends both commands to every player's client | the client's own commands and cvar ([Coop level timing](#coop-level-timing-395)) | one-way latency |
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
   `sv_pure` and file consistency exist. The client only changes memory, never files. Its own
   folder of workshop maps is a search path in coop only for a workshop map: both sides then have
   the same file at the same path, and the engine compares its checksum. The official coop maps
   keep it out ([coop workshop maps](#coop-workshop-maps-1909)).
7. **Stay under the userinfo budget.** A server stores at most 1000 userinfo pairs per
   connection and drops the rest silently ([userinfo](#userinfo-settings-what-a-server-does-with-a-key-it-doesnt-know)),
   so the userinfo setting is for detection, not for a stream of updates. A P2SR host starts the count over at each
   level ([the guest's settings](#the-guests-settings-after-many-loads-2449)); a stock host doesn't.

### The detection channel

**Recommended: one userinfo setting, answered by a command.**

1. The client sets `p2sr_coop` to its coop protocol version, `1`, with `setinfo`, which makes
   it an engine-owned cvar with `FCVAR_USERINFO` (`0x200`)
   ([setinfo](#the-detection-setting-setinfo-p2sr_coop-1)). The
   engine sends it to the server with the rest of the userinfo at connect and whenever it
   changes.
2. **A stock host** stores it in the guest's settings and never reads it: no message, no error,
   on either side ([userinfo](#userinfo-settings-what-a-server-does-with-a-key-it-doesnt-know)).
3. **A P2SR host** reads `GetClientConVarValue( guest, "p2sr_coop" )` when the guest connects
   (and after settings change). A protocol number means the guest runs P2SR. The host has
   the same setting itself, so the lookup for a stock guest returns `""` without even a
   developer message.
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
  A guest's bookmark load (#1040, coop protocol 4) uses the `cmd` route, with no new hook:
  [A guest's requests to its host](#a-guests-requests-to-its-host-p2sr_coop_ask-1040).
  A guest's savestates (#1626, coop protocol 5) go the same way: "Savestates over the link" below.
- **What the guest shows:** the host's times as soon as they arrive; until then its own local
  timer, then corrected to the host's tick when the command arrives (about one round trip).
- **The official time** is still `ScoreboardTempUpdate`, which both players get from the game
  itself; the synced time must match it to the centisecond, which task 3.12 can test.
- **With a stock partner:** no sync; each player times locally from what it can see, and a guest
  uses `ScoreboardTempUpdate` for the final time.

**Savestates over the link (#1626, `src/features/coop/coop_link_savestates.cpp`).** Only the host's game saves
and loads ([savestates_online.md](savestates_online.md)); both players need coop protocol 5.
- **The guest asks:** `cmd p2sr_coop_ask savestate <session>.<request> save|load <slot>`, within the same 10
  requests a second as its bookmarks.
- **The host answers:** `savestate_answer <id> <answer> [why]` on the sync channel. The answers are `taken`,
  `refused`, `run`, `off`, `busy`, `empty` and `failed`; why is one token, coded as a split's name is.
- **The host tells:** `savestate saved|loaded <slot>` after every save and load, its own too, and
  `savestate failed <slot> <why>` only for one the guest asked for.
- **What follows a load:** both links keep their half of the attempt with each slot at a save and put it back
  at a load, the attempt number included, so the lines after the load still fit. The guest's timer, splits and
  route line go back when the line arrives, about half a second before its world jumps.
- **The guest's own clock:** its challenge mode seconds jump with the host's, down or (after a restart) up.
  `CmTimerTracker` would take that for a new attempt, so for five seconds after the line it takes the first
  jump as the load's (`EngineBridge::expect_host_load`).
- **What goes back with the host's game:** the end flags touched so far, and the server's copy of the guest's
  settings (it is game memory; read in the code, not tried). An old restart or host swap request there would
  look new, so the host notes both again after a load (`Link::note_restart`, `HostSwap::savestate_loaded`).
- **One at a time:** a guest waits for what it asked for before it asks again. A save or load the host took is
  dropped when the host leaves Practice before it ran, and both players read why.

**As built (#104, `src/features/coop/coop_link.cpp`, `coop::Link`).** The host's CM timer
events become lines for `p2sr_coop_sync` (`EngineBridge::send_coop_sync`):
`start <session> <attempt> <tick> <pb>`, `split <session> <attempt> <index> <ticks> <pb at split>
<name>` and `stop <session> <attempt> <ticks> <finished> <splits>`. The run id is the host
link's session (new each time the host's client starts) plus an attempt number that counts the
host's attempts across maps, so it needs no map: a line for an older attempt, or for one whose
level already ended on the guest, is dropped. A split's time and the final time are the run's
ticks as the host's timer has them (the final one from `ScoreboardTempUpdate` through
`ticks_from_centiseconds`); the start is the server tick. The name is one token: bytes other
than letters, digits, `_`, `.` and `-` go as `%XX`, since the engine's command parser breaks on
spaces and `{}()':`. Every line fits `max_coop_line`.
- The guest applies the lines in order whatever order they arrive in: a split waits for the
  start, the stop for every split it counts, and a start that arrives while the guest still
  loads waits for its level. The host's start moves a local start that came first and replaces
  its local splits; from then on the guest's own split triggers don't split, and its own finish
  (its `ScoreboardTempUpdate`, which comes before the host's stop on the same reliable stream)
  is shown but held until the host's stop or the level's end (`Timer::follow_*`).
- **A second `start` with the same attempt number** moves the running attempt's start. The game's statistic
  counts from the first player on and is cleared at the coop start ("The run's start"), so in a hidden Doors
  run the host's timer started at tick 156 and again at 218. Without the second line the guest's running time
  was about a second ahead until the finish. An older guest ignores it.
- **A run of more than 64 splits** (coop protocol 6). A client before it keeps 64: it refuses a line that names
  a later split or counts more of them (v0.1.0-beta.11's `parse_sync_line`, tried with its own link and timers).
  A refused split is only a missing row, but without the level lines of a fullgame run the guest's time drifts,
  and without the stop its run never finishes. So the host leaves the later splits out for such a guest and says
  64 in the lines that count them (`Link::host_send`). The guest then has the right time and a finished run, with
  its first 64 splits. The other way nothing is held back: a guest sends no split numbers, and in the PB setting
  both versions drop the times past the splits they keep.
- The host sends nothing for an attempt until its guest is known; a guest known only mid-attempt
  gets the start with the next line while the attempt still runs, and an attempt whose start
  never went out stays the guest's own.
- **A full game run's time on the guest** stands as soon as the host's game begins to load. The guest's own level ends only
  once the host has loaded, 2 to 6 seconds later.
- **A guest who loses the host** has its run ended as a reset. It is finished when the run's last level led on already, as
  the host may leave before it could say so: a single course is over on the host while the guest still loads. Its time
  is then the one its own game saw the level end at, on a bad line some tenths of a second later than the host's.
- **After a level load** the host doesn't know its guest for a moment: its own client is off the server while it
  loads, and its next check finds the guest again. What a full game run has to tell waits until then, its end too,
  and goes out together in the usual order (#2450). The guest's last restart request is kept over the load, so one
  made in that moment is new. One that is still unanswered when the guest's own level ends is taken back: the host was
  loading already, as after a Restart by both, and would restart the new run. A guest that leaves during a level, a way through the menu or another Steam ID ends
  all of that.
- **The partner's PB:** the host's PB rides in its lines (`start` and each `split`). The
  guest's goes in a second userinfo setting, `p2sr_coop_pb` = `<map>,<pb>,<split 0>,...` (ticks,
  `-1` for none, as many splits as fit 200 characters), set with `setinfo` only once the partner
  is known to run P2SR and only when the map or the PB changes, so a session spends a few of the
  1000 settings at most. The host reads it with `GetClientConVarValue` at its start, splits and
  stop, and only once it has set the setting itself (the engine prints a developer line for a
  name the server has no cvar of). Both sides then have `partner_pb_ticks`,
  `partner_pb_split( index )` and `partner_delta( index )`; showing them is the HUD's.
- `p2sr_status` prints `coop link: ...` with the role, the attempt and the lines sent, taken and
  dropped. **Unverified: needs a live online coop session with both players on the client.**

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
- **Linux** (`server.so`, IDA): the same tables. The builder is `0x99abc0`, `portalnonlocaldata`'s
  own is `0x99a930`, and `m_StatsThisLevel` is at `+0x1658`. It and `portallocaldata` share the proxy
  `0x922630`, whose mask (`0xa83e90`) is the player and its splitscreen siblings;
  `portalnonlocaldata`'s is `0x922650`, whose mask (`0xa84040`) is everyone but them.
- **Confidence:** observed (static). **Status:** verified (static, Windows and Linux).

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
- **Only inside a match session without cheats (#843):** in the installed build the level end is
  `0x103d6e90`, which calls the writer (`0x103d6bc0` there) and then `leaderboard_open %i`
  (`0x103d69d0`, a console line to every player). It asks the match framework (`[0x1086b038]`,
  vtable `+0x30`) for the session:
  - **No session:** the writer is skipped, so there is no `write_leaderboard` and no
    `ScoreboardTempUpdate`. This is a map started from the console: `map`, `ss_map` after
    `disconnect`, or the client's Solo Co-op.
  - **Session settings have `game/sv_cheats`:** it broadcasts the user message
    `ChallengeModeCheatSession` instead, reliably to everyone, and skips the writer. The client's
    noclip and teleports turn `sv_cheats` on, and the game keeps the setting for the whole session;
    since #849 the client clears it on a clean restart ([The session's cheat
    mark](#the-sessions-cheat-mark-849)).

  `leaderboard_open` runs in every case.
- **Seen in game** (Solo Co-op in challenge mode on `mp_coop_doors`, both players moved onto the
  flags without cheats):
  - the game ended the level: `leaderboard_open`, and the exit door opened;
  - the client's hook saw user messages 1, 7, 13, 15, 16, 18, 19, 41 and 43, but never 60;
  - before #843 the timer stopped only at the level's end, with `finished=0`.
- **What the client does:** it finishes the coop CM timer from the flags:
  - the host, in the end node's touch call that puts the second player's flag in
    (`EngineBridge::Touch`);
  - a guest, when the node's skin shows both (`guest_flags`), with its own copy of the
    statistic.

  `ScoreboardTempUpdate` finishes only a timer still running. `tests/game/coop_cm_flags.cfg`
  checks it on the first load and after Practice → Run → restart.
- **Evidence:** IDA on the installed `server.dll`: `0x103d6e90` (level end, the session and
  `game/sv_cheats` checks, `ChallengeModeCheatSession` string `0x106730b0`), `0x103d6bc0`
  (writer, `ScoreboardTempUpdate` string `0x106730cc`), `0x103d69d0` (`leaderboard_open %i`
  `0x1068bfc8`).
- **Confidence:** observed. **Status:** no-session case verified in game (Windows); the cheat
  session case too since #849 ([The session's cheat mark](#the-sessions-cheat-mark-849)).

### The session's cheat mark (#849)

Who puts `game/sv_cheats` into the match session's settings, why it never goes, and how the client
clears it when a level starts clean. Binaries: the installed build at the time of #849, copied to
`research/rea/bin849/` (only the copies were opened):

| File | SHA-256 |
|---|---|
| `portal2/bin/matchmaking.dll` | `bc73b6e2987a746c3a7aa68d2ac80fc5e66246627b0cc0d1da931b3778752582` |
| `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` |
| `portal2/bin/server.dll` | `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` |

`matchmaking.dll` was read in REA (Ghidra 12.1.2), evidence bundle
`research/rea/coop_cheat_mark_849_matchmaking.evidence.json`. `engine.dll`, `server.dll` and the
`matchmaking.dll` functions Ghidra left outside a procedure were read with a capstone script
(`research/rea/pdis.py`, `vt.py`, `xref.py`); its listing is
`research/rea/coop_cheat_mark_849_script.txt`. Those facts say "(script)".

**Where the mark is written: `matchmaking.dll`, not `server.dll`.**
- `CMatchTitle` (RTTI `.?AVCMatchTitle@@`, vtable `0x1003f36c`) slot 13, `0x10001500`, runs every
  frame: the framework's `RunFrame` (`0x10010a70`) calls the session's slot 4 and then the title
  `[0x10064d00]` vtable `+0x34` (script).
- It takes the session (framework `+0x30`, slot 12) and its settings (session slot 1). When the
  settings have no `game/sv_cheats` (`FindKey`, `0x1001f090`, create 0), it reads the ConVar
  `sv_cheats_flagged` through a ConVarRef (`0x10064bc8`). If that is 0 it stops. Otherwise, while
  the engine client is connected (`[0x10060e64] + 0x5c`, vtable `+0x68`: `IVEngineClient` slot 26,
  `IsConnected`), it calls `SetInt( "game/sv_cheats", 1 )` (`0x1001f380`) **on the settings tree
  directly**, not through `UpdateSessionSettings` (script).
- Nothing removes the key: the string `game/sv_cheats` (`0x1003f4d4`) has three references,
  the two in `0x10001500` and the stats gate `0x10003110`, which refuses stat writes other than
  `GI.lesson.`, `CFG.` and `DLC.` while the key exists (REA `ev_9310a85313e2`; the stats gate is the
  one #399 names).
- Every game with a session does this for its own copy, a guest too: `sv_cheats_flagged` is
  replicated (below), so a guest's copy is marked as well. Only the host's copy matters, since only
  the host's server reads it.

**`sv_cheats_flagged`** (`engine.dll`, script):
- Registered at `0x103335a0`: the ConVar `0x1066c650`, default `"0"`, flags `0x2012`
  (`FCVAR_REPLICATED | FCVAR_HIDDEN | FCVAR_DEVELOPMENTONLY`). The string (`0x10377600`) has
  that one reference.
- Written only through its `IConVar` part `0x1066c668` (`SetValue( int )`, `0x10278cd0`):
  - `sv_cheats`' change callback `0x10132470` (registered with `sv_cheats` at `0x10333660`): on,
    it sets 1; off, it only reverts the `FCVAR_CHEAT` cvars ("FCVAR_CHEAT cvars reverted to
    defaults.") and **leaves it at 1**;
  - the client's connect code in `cl_main.cpp` (`0x1009a469`, `0x1009a635`) and `disconnect`'s
    handler (`0x1019a800`, registered at `0x10336980`) set 0.
- So once `sv_cheats` was on, the title marks the session again on every frame until the client
  disconnects, even after `sv_cheats 0`.

**What the level end reads** (`server.dll` `0x103d6e90`, the level end #843 found; script):
`FindKey( "game/sv_cheats", false )` on the session's settings (`0x104c3dc0`) and only the result
being null decides: a null key sends the result (`0x103d6bc0`), any key, whatever its value, sends
`ChallengeModeCheatSession` (string `0x106730b0`, reference `0x103d6f60`). So setting the key to 0
doesn't help; it has to go.

**How the client clears it** (`MatchLobby::on_level_start`, `match_lobby_cheat_mark.cpp`; which levels:
`cm::clears_cheat_mark`): at a `level_start` in a coop map this game hosts (`coop_role_t::host`), or
in single player challenge mode (#1643), when the client is in Run mode, the server's own `sv_cheats`
reads 0 and the session is marked:
1. `EngineBridge::clear_cheats_flagged`: `sv_cheats_flagged 0` through `IVEngineClient` slot 104
   (`ExecuteClientCmd`, run at once, so the title can't mark the session again in between). The
   bridge clears the ConVar's development-only and hidden flags at start so the console takes it,
   and puts them back in `remove( )`. On the host the server is active, so the replicated ConVar
   takes a client's console value; the server then sends 0 to its guest.
2. `MatchLobby::clear_cheat_mark`: `IMatchSession` slot 2, `UpdateSessionSettings`, with
   `delete { game { sv_cheats delete } }` (`MatchLobby::cheat_mark_delete`). Not on a session
   whose system data says `type client` (a guest).
   - The host session's slot 2 (`0x10014240`, vtable `0x1004530c`) needs state 2 or more (it
     warns "unavailable in state %d" otherwise), then applies the update to its settings with
     `0x1001f720( settings, update, 0 )` and hands it to its Steam lobby (`[this+0x1c]`,
     `0x1000b230`), so the guest's copy loses the key too (REA `ev_44807366f4f8`). The offline
     session's slot 2 (`0x100160b0`, vtable `0x100457c8`) applies it the same way without a lobby
     (REA `ev_924af516650d`).
   - `0x1001f720` takes the update's `update`, `delete` and `borrow` branches. Under `delete` it
     walks the subkeys into the matching subkeys of the settings and **removes and frees every
     value it names** there; the value's own text is ignored (REA `ev_2a77101925e3`). The tree the
     client builds is its own (`KeyValuesBuilder`); the call only reads it, as for the lobby's
     `update`.
   - The update is the same text on both OSes; the slot is the one #219 checked on Linux.

The client prints `[p2sr] sv_cheats is off at the level's start, so the session's cheat mark
is cleared`. If `sv_cheats` goes on again in that level, the engine sets `sv_cheats_flagged` and the
title marks the session again within a frame, so that level's end still sends
`ChallengeModeCheatSession`. A level that starts with `sv_cheats` still on (Practice, a Solo Co-op
run, or a host that typed it) keeps the mark. `p2sr_coop_lobby` and `p2sr_status` show `cheat mark
yes|no` for the current session.

**Single player (#1643):**
- The session is the offline one (`CMatchSessionOfflineCustom`) and the level end is the same code. The
  result is challenge mode's, so in any other single player level the client leaves the mark alone.
- `restart_level` keeps the session and so the mark: the Restart key, the finish panel's Restart and the
  game's own restart all come to a `level_start` that clears it. A chamber started from the browser or
  with Next chamber leaves the map first, so it gets a new session without a mark (`disconnect` sets
  `sv_cheats_flagged` to 0).
- At a single player `level_start` the server hasn't run its first tick, so
  `game_state_t::m_server_visible` is still false (seen in game). The condition is no coop role and no
  demo playing instead.
- **Stats:** while the key exists the stats gate above refuses the player's stat writes, in single player
  too. Once it's cleared the game writes them again from that level on, as for a coop host.
- If the mark is still there at a finish that counts, the finish panel says the game doesn't submit it
  (`finish_input_t::m_cheat_session`).

- **Signature (Windows / Linux):** none. A ConVar by name, `IVEngineClient` slot 104 and
  `IMatchSession` slot 2, all already in `src/source_sdk/`.
- **Seen in game** (Windows, 2026-12-08, `scripts/coop_test.ps1` with
  `tests/game/coop_cheat_mark_host.cfg` and `_guest.cfg`, two copies over loopback). The host
  makes the game's own session with `p2sr_coop_lobby open mp_coop_doors` and loads the map with
  `map`, which keeps it (`session host, lobby, mode coop_challenge`); the guest connects as in
  #782.
  - Practice (`sv_cheats` on): `cheat mark yes`, and it stayed after Run and `sv_cheats 0`.
  - Run, restart: the clear line, then `cheat mark no`. At the flags both games' leaderboard
    guards kept a `write_leaderboard` from the boards (the result arrived; test mode never
    submits), the guest's timer finished from `ScoreboardTempUpdate` (its own flag check didn't
    fire in that run), and `p2sr_debug_coop` read `portals 0 centiseconds 103` on both. No
    `ChallengeModeCheatSession`.
  - `sv_cheats 1` in Run, restart: no clear line, `cheat mark yes`, and at the flags both games
    got `ChallengeModeCheatSession` (`hide_cm_popup` kept the popup closed) and no new result.
- **Seen in game, single player** (Windows, 2026-12-22, `tests/game/cm_cheat_mark.ps1` on
  `sp_a1_intro3`; test mode never submits):
  - Practice, then Run: `cheat mark yes`. After the restart the clear line and `cheat mark no`, and at
    the finish the leaderboard guard kept one `write_leaderboard`, as in the attempt before Practice.
  - `sv_cheats 1` at the restart: no clear line, `cheat mark yes`, and the finish got
    `ChallengeModeCheatSession` and no result.
  - `restart_level` typed: cleared. A chamber started from inside a marked one: a new session, no mark,
    one result.
- **Linux** (#863): the same in every point, so the client needs no Linux change. Read in IDA
  9 on copies of the current Linux build's files (Steam build 27196539, from a Linux install):

  | File | SHA-256 |
  |---|---|
  | `portal2/bin/linux32/matchmaking.so` | `7d3ada29db7fc7e4493d42fae7281ba94ca3a7c27b4378fd06ce329a19b0b3a9` |
  | `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` |
  | `portal2/bin/linux32/server.so` | `ff9c09b4a49bbd6f4070e1aad97874a84315049384274341cff08ec95baaa15f` |

  - Title frame (`matchmaking.so`): `CMatchTitle` (typeinfo name `11CMatchTitle` `0x829cc`,
    vtable `0x82ac0`) slot 13 is `0x1fd90` (entry `0x82ae4`). It takes the framework's session
    (vtable `+0x30`) and its settings (session `+0x4`), stops when `FindKey( "game/sv_cheats",
    false )` (`0x2a0e0`) finds the key, reads `sv_cheats_flagged` through a function-static
    ConVarRef (`0xb93a8`, its value at the ConVar's `+0x30`), and while the engine client's slot 26
    (`+0x68`, `IsConnected`) is true calls `SetInt( "game/sv_cheats", 1 )` (`0x2a670`) on the
    settings directly. One difference with no effect: when the ConVarRef finds no ConVar it marks
    too, where Windows stops; the engine always registers it. `game/sv_cheats` (`0x82196`) has
    the same three references: two in `0x1fd90` and the stats gate `0x21e70` (`GI.lesson.`,
    `CFG.`, `DLC.`, "Stats and achievements are disabled").
  - `UpdateSessionSettings` (`matchmaking.so`): the host session (`23CMatchSessionOnlineHost`,
    vtable `0x87924`) slot 2 is `0x3fee0`: it warns "unavailable in state %d" below state 2
    (`+0x18`), applies the update with `0x2ca50( settings, update, 0 )` and hands it to its lobby
    (`+0x1c`, `0x56980`). The offline session (`26CMatchSessionOfflineCustom`, vtable `0x87044`)
    slot 2 is `0x3dbf0`, the same without a lobby. `0x2ca50` mode 0 takes `update`, `delete` and
    `borrow`; under `delete` (mode 2) it recurses into matching subkeys and unlinks and frees
    every value the update names, ignoring the update's own text.
  - `sv_cheats_flagged` (`engine.so`): registered in the static initialiser `0x264cc0` (string
    `0x7b4ea8`, its one reference) as the ConVar `0xc1e760`, default `"0"`, flags `0x2012`.
    Written only through `ConVar::SetValue( int )` `0x5b4ad0` with the ConVar itself: `sv_cheats`'
    change callback `0x55c060` (registered at `0x264f56`, "Allow cheats on server") sets 1 when
    on and otherwise only reverts the `FCVAR_CHEAT` cvars, leaving it at 1; `connect`
    (`0x3bd3b0`, `0x3bd4b4`), `connect_splitscreen` (`0x3bd090`, `0x3bd1c2`; both in
    `cl_main.cpp`) and `disconnect` (`0x489100`, registered at `0x25d315`) set 0.
  - Level end (`server.so` `0xa08100`): takes the session (`0x12dc480` vtable `+0x30`) and its
    settings, and only whether `FindKey( "game/sv_cheats", false )` (`0xb1e3a0`, string
    `0xdf8e4f`, its one reference) is null decides: a key sends `ChallengeModeCheatSession`
    (string `0xd1ec28`, reference `0xa0830d`); none sends the result (`0xa07e80`,
    `ScoreboardTempUpdate` `0xd1ec13`) and then `leaderboard_open %i`.
  - In game (WSL, 2026-12-23): `tests/game/cm_cheat_mark.ps1` passes all its checks. The two-copy
    run went as on Windows on the host: `cheat mark yes` after Practice, `no` after the restart, and
    with `sv_cheats 1` at the restart `yes` again and `ChallengeModeCheatSession` at the flags.
- **Confidence:** observed (static and in game, Windows and Linux).
- **Risks:** a game update that marks the session somewhere else as well, or reads another key,
  would make the level end keep sending `ChallengeModeCheatSession`; nothing is sent that the
  stock game wouldn't send, and the client's own timer finishes at the flags either way (#843).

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

### A guest's requests to its host: `p2sr_coop_ask` (#1040)

- **Module:** `engine.dll` (Windows, SHA-256 `a9c3aa41…713f`, the build #1035 rechecked), a copy
  opened in REA (Ghidra); nothing was written to the game folder.
- **The server's handling of a client's string command:** `0x101298f0` (the connected client's
  string command handler; it reads `sv_quota_stringcmdspersecond`). Per client it counts the
  commands in the current second and, past the quota, disconnects the client with
  `#GameUI_Disconnect_TooManyCommands`. Otherwise it looks the name up in the process's `ICvar`
  (`[0x106d463c]` vtable `+0x38`). A **ConCommand with flag `0x4` (`FCVAR_GAMEDLL`)** that isn't
  a cheat (`0x4000`) without `sv_cheats`, `0x40` or `0x2` is run by the engine itself: it sets
  the server's command client to this client's slot (`[0x10436bf4]` vtable `+0x2c`, with
  `[this+0x24]`) and dispatches the command (`0x10158880`, the command's vtable `+0x38`). Any
  other name goes to `server.dll`'s `ClientCommand`, which prints `Unknown command` back
  ([client commands](#client-commands-to-a-stock-server-are-not-silent)).
- **`sv_quota_stringcmdspersecond`:** registered at `0x10332c00` with default `"40"`
  (`0x1034b964`) and flags 0; help "How many string commands per second clients are allowed to
  submit, 0 to disallow all string commands". This is a rate, not a count per connection.
- **Means:** a command the P2SR host's own code registers with `FCVAR_GAMEDLL` is a channel from
  its guest to the host with no cap per connection. The client registers `p2sr_coop_ask` that way.
  The guest sends `cmd p2sr_coop_ask teleport <session>.<request> <x> <y> <z> <pitch> <yaw> <roll> <vx> <vy> <vz>` (`EngineBridge::send_coop_ask`), and only to a host
  whose hello said protocol 4 or later, so a stock host never gets it and never prints `Unknown
  command`. The host checks the request and answers on the sync channel (`teleport <id> <answer>`).
  The guest sends at most 10 requests a second (`max_asks_per_second`), well under the
  quota. The host's own console also reaches the command (the local console runs `FCVAR_GAMEDLL`
  commands with the host as command client, `0x10158f70`); it gets the same checks, so it can only
  do what the host's practice tools already can.
- **Evidence:** REA `ev_d531074f…` (`0x101298f0`), `ev_9c88ecf6…` (`0x10158880`),
  `ev_ae7a0ec4…` (`0x10158f70`, the console's executor and its `FCVAR_GAMEDLL` forwarding),
  `ev_24e3b7e9…`, `ev_bda6c3af…`, `ev_4db4b61a…`, `ev_2f504c48…`, `ev_6452da0f…` (the quota cvar).
- **Seen in game:** `tests/game/coop_guest_bookmarks_*.cfg` (Windows, two copies on one computer):
  602 loads of bookmark 1 in one connection, every one answered `bookmark 1 loaded`, about 8 a
  second; after two noclip flights (z 910 and 888) the guest was back at `-9760 -1216 64.03`; no
  `Unknown command` for the request and no `GetUserSetting` line on either side.
- **Confidence:** observed (static), verified in game. **Status:** Windows. Linux: not read; the
  client uses only the engine's own flag value and command by name.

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
    unset name returns `""`, and when the client's own settings key-values have no key of that
    name (the client never sent it) it also prints `GetUserSetting: cvar '%s' unknown.` through
    tier0, on every read. Rechecked for #1035 in the `a9c3aa41…` `engine.dll`: the function at
    `0x10064770` reads `[this+0xa4]`'s `GetString( name, "" )`; on `""` (and `[this+0xc]` clear)
    it looks the key up (`0x1027dc90`) and prints the line at `0x103517bc` when it is missing.
    Whether the host itself has a cvar of that name plays no part (REA `ev_f99b327601009b8f`).
    So a P2SR client sets every link setting to `"0"` before it connects (protocol 3), and a host
    reads them only from such a guest.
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
- **Inherited by what such a command runs (#844):** commands that a server-sent command runs
  from inside its own callback count as the server's too. When the host's mode line
  (`p2sr_coop_sync mode run`) switched a guest to Run inside the callback, the guest's
  `noclip 0` was refused with the warning above. That's why the guest applies the host's mode
  on its next frame. Seen in game (Windows, two copies, `tests/game/coop_host_mode_*.cfg`).

### A guest's noclip and the host's `sv_cheats` (#844)

- **Module:** `server.dll` (installed build). `noclip` is registered at `0x1055e650` with
  flags `0x4000` (`FCVAR_CHEAT`); its handler is `0x10118f90`, and noclip off is `0x10118e80`
  (it prints `noclip OFF` and `%s left NOCLIP mode`).
- **Fact:** the handler returns at once when `sv_cheats`' integer is 0, before it looks at
  the player. It is the only caller of noclip off (`0x10118e80` has two xrefs, both in the
  handler), so nothing on the server turns a player's noclip off when `sv_cheats` goes to 0.
  A guest's `noclip` reaches the host's server as a forwarded command, so it works only while
  the host has `sv_cheats` on, both ways.
- **Seen in game:** with the host switching back to Run (its `sv_cheats 0` first), a guest
  that noclipped kept flying: looking straight up, `+forward` still climbed from z 490 to 776.
- **Means:** a host whose P2SR guest follows its mode holds its `sv_cheats 0` for two seconds
  after leaving Practice (`cheats_hold_seconds`), and the guest sends `noclip 0` on its switch
  to Run. In the same test the guest then printed `noclip OFF` and `+forward` no longer
  climbed.
- **Evidence:** IDA on the installed `server.dll`: string `noclip` `0x105c77e8` (one xref,
  the registration), `noclip OFF` `0x105c7050` (one xref, `0x10118e80`), xrefs to
  `0x10118e80`.
- **Confidence:** observed. **Status:** verified in game (Windows, real online coop on one
  computer). Linux: no Linux-only value is used.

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

REA timed out on `client.dll` at the time (see the header), so the first two facts come from a capstone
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
- **Signatures:** none. #103 reads the message one step earlier, at `IBaseClientDLL`
  slot 36, without a signature ([DispatchUserMessage](#ibaseclientdll-slot-36-dispatchusermessage-and-the-bf_read-it-gets)).
- **Not traced:** how the client handles the `write_leaderboard` KeyValues. The name isn't a
  string in `client.dll` or `engine.dll`, so the lookup is by hashed or symbol name somewhere
  else. The guest doesn't need it: `ScoreboardTempUpdate` carries the same two numbers.

### Interpolation

`cl_interp`, `cl_interp_ratio` and `cl_interpolate` exist in `client.dll`. They delay only how
other entities are *drawn* (standard Source: by about `cl_interp_ratio / cl_updaterate`). A
feature that reads the partner's position from the drawn client entity sees it that much later
than the snapshot; reading networked values (statistics, `m_nSkin`) isn't affected. Not traced
in REA.

### `+remote_view`: the partner's view held by the client (#935)

- **Module:** `client.dll` (Windows, SHA-256 `643505815f0d…`).
- **Commands:** `+remote_view` (callback `0x101573c0`) and `-remote_view` (`0x10157370`),
  registered at `0x106f1f51` and `0x106f1f81` (`push callback; push name`). Each hands its first
  argument, or an empty string without one, to the key press routine `0x10155710` or the key
  release routine `0x101557a0` (the one [demo_playback.md](demo_playback.md) names) on the button
  at `0x109e68f0`. `+remote_view` first runs `toggle puzzlemaker_show` while the Puzzle Maker is
  up (a check through the interface at `0x1094dae8`, slot `+100`), and otherwise fires the
  `remote_view_activated` game event once after each `-remote_view` armed it (`0x1092e79c`).
- **The button:** one entry of 12 bytes per split-screen slot (the slot from
  `IVEngineClient::GetActiveSplitScreenPlayerSlot`, `+0x1fc`): two key places and a state. The
  press takes the key number from the argument with `atoi`, or -1 without one; a number already
  in a place is ignored, otherwise it takes the first free place and sets the down bits. The
  release with a number frees only the place holding that number, and the button goes up only
  once both places are free. A release without a number clears both places and the state.
- **What it means:** `+remote_view -1` holds the view in a place of its own. The player's key,
  whose bind sends its key number, takes and frees the other place, so the view stays open;
  `-remote_view -1` frees only the client's place and leaves the view open while the player's
  key is still down. The held-button release (`-remote_view` without a number: demo stop #334,
  Switch robot #401, savestate load #801)
  clears the client's place too, so the client holds it again afterwards.
- **In the user command:** `CInput::GetButtonBits` (`0x10155ac0`) sets `0x10000000` (bit 28)
  while the button is down (the read of `0x109e68f8` at `0x10156236`). The server's copy of the
  player's last command (`m_LastCmd`, the bridge's `m_buttons`) carries it, which is how
  `p2sr_status` and `tests/game/coop_remote_view.cfg` see the view held.
- **Signatures:** none; console commands only.
- **Evidence:** `search_strings` ev_d64ffe8e84f9 (the names), `xrefs` ev_8b7b7e4e0290 and
  ev_3850e7d5925a (the registrations), `read_bytes` ev_f02d77385bce (the pushes),
  `procedure_pseudo_code` ev_65d6a4648925 (`+`), ev_dc557d388c09 (`-`), ev_cb0aab4d8b3f (press),
  ev_9007c981c037 (release), `procedure_assembly` ev_fac844119093 (`GetButtonBits`).
- **Confidence:** observed statically, and in game: in Solo Co-op the bit is in the controlled
  robot's commands while the client holds it, stays through a restart and the player's own press
  and release, and goes once both the client and the player's key let go
  (`tests/game/coop_remote_view.cfg`, #935).

---

## The client's coop code (#103)

What `coop_bridge.cpp`, `coop_guest.cpp` and `coop_logic.cpp` in `src/engine/bridge` use, one note
per fact. The first three
`engine.dll` functions were read in REA (`procedure_assembly`, evidence ids below). REA was
shared with other agents during this task: an earlier `read_bytes` on `engine.dll` timed out
twice, and opening `client.dll` or `server.dll` would have switched another agent's active
target, so the `client.dll` and `server.dll` facts and the rest of `engine.dll` come from a
capstone disassembly of the copied files (same hashes as the table above). That listing is in
`research/rea/coop_guest_script.txt`; those facts say "(script)". Worth re-checking in REA once
it can load `client.dll` alone.

Linux (#165): every fact below was checked on `engine.so` (`3bdd4bf75ed7e03e`, first 16),
`client.so` (`9dd3792c3a12eeb9`) and `server.so` (`cf5326a759312565`) in IDA 9 (idalib); REA's
Ghidra provider reads only PE files on this host. Each note has a **Linux** line. Everything is
the same as on Windows except the model lookup's slot, which sits after a destructor pair: 3 on
Linux, 2 on Windows.

### The detection setting: `setinfo p2sr_coop 1`

- **Module:** `engine.dll` (Windows), `engine.so` (Linux).
- **Function:** the `setinfo` console command's handler, `0x1009a2e0`, RVA `0x9a2e0` (registered
  at `0x1032ee20`, help text "Adds a new user info value", flags `0x40000000`). It takes exactly
  two arguments. For a name nobody registered, it allocates a `ConVar` (`0x58` bytes) with
  flags `0x200` (`FCVAR_USERINFO`) and the help text "Custom user info value"
  (`0x1009a3d2`..`0x1009a408`), sets the value through the cvar's `IConVar` part
  (`+0x18`, slot 3), and, when the client is connected (signon state `+0x68 >= 2`), sends the
  pair to the server in a `NET_SetConVar` (`0x1009a41f`..`0x1009a44e`). A name that is a command
  or a cvar without `0x200` is refused with a console line.
- **Used by:** `EngineBridge::install_coop` runs `setinfo p2sr_coop 1` once per game when the
  setting isn't already `1`; the engine then sends it with the userinfo at every connect
  ([userinfo](#userinfo-settings-what-a-server-does-with-a-key-it-doesnt-know)). The setting is
  the engine's own `ConVar`, so the client never registers a userinfo or replicated cvar itself
  (rule 3). It is set at start-up, before any connection, so it costs one pair per connection
  (rule 7).
- **Signature (Windows / Linux):** none; it is a console command line.
- **Matches:** n/a.
- **How found:** the string "Adds a new user info value" to its `ConCommand` registration, then
  the handler pointer in it.
- **Evidence:** REA `procedure_assembly` `ev_799e0ba70e09` (the handler).
- **Linux:** `engine.so`'s handler `0x3bcac0` (the one user of "Custom user info value") takes
  exactly two arguments ("Syntax: setinfo <key> <value>"), allocates a `0x58`-byte `ConVar` with
  flags `0x200` for an unknown name, sets the value and, when the signon state is above 1,
  sends a `NET_SetConVar`. The same refusals for a command or a non-userinfo cvar.
- **Confidence:** observed (static). That a P2SR host then reads `1` is inferred from the
  `GetUserSetting` note above. **Status:** verified (static, Windows and Linux).
- **Risks:** if the command fails (a name clash with a mod's cvar), the host never sees the
  setting and takes the guest for stock: nothing is sent, nothing breaks.

### `VEngineServer022` slots 39 and 55 (`ClientCommand`, `GetClientConVarValue`)

- **Module:** `engine.dll`. Interface string `0x1037a478`, registered at `0x10333c60`; the
  factory `0x1013f0b0` returns the object `0x10438174`, vtable `0x10379904`.
- **Function:**
  - Slot 55, `0x10140da0`: `GetClientConVarValue( client, name )`, stdcall-style `ret 8`. The
    client number must be in `1..max clients`; it reads entry `client - 1` of the server's client
    list and calls that client's `GetUserSetting` (`+0x50`). So the number is 1-based, the
    player's entity index: the online guest is `2`.
  - Slot 39, `0x101409f0`: `ClientCommand( edict, format, ... )`, a varargs member (plain `ret`,
    caller cleans up, `this` on the stack). It formats into a 1 KiB buffer `0x1066ea68`, refuses
    an empty line ("ClientCommand, 0 length string supplied."), turns the edict into a client
    number (`0x101dc3c0`) and sends a `NET_StringCmd` (vtable `0x10351a9c`) on that client's
    reliable channel (client vtable `+0x74`).
- **Used by:** `EngineBridge::coop_game_frame` (the host reads its guest's `p2sr_coop` once
  every 60 server ticks and sends `p2sr_coop_hello 1` once per guest),
  `EngineBridge::send_coop_sync` and `EngineBridge::coop_partner_setting` (the coop link's
  `p2sr_coop_pb`, #104). The line always goes through `"%s"`. The calls are made only
  by a host whose guest's setting parsed as a protocol number (rule 4).
- **Signature (Windows):** none; interface slots (`sdk::IVEngineServer`). No destructor in the
  interface, so the slots are the same with GCC.
- **Linux:** the factory `0x584f00` returns the object whose vtable is `0x7bc81c`. Slot 39
  (`0x588690`) is the varargs `ClientCommand`: formats into a 1 KiB buffer, refuses an empty
  line ("ClientCommand, 0 length string supplied."), checks the client number and sends a
  `NET_StringCmd` on the client's channel. Slot 55 (`0x587460`) is `GetClientConVarValue`:
  1-based, `1..max clients`, the client's `GetUserSetting` (its vtable `+0x54`).
- **Matches:** n/a. **How found:** the interface string, its registration, the factory's object
  and its vtable.
- **Evidence:** REA `search_strings` `ev_51f8c143cd93`, `xrefs` `ev_fe397c952f1a`,
  `procedure_assembly` `ev_371a77d9b4af` (slot 55) and `ev_92cfdd955fa0` (slot 39); the vtable
  entries in the script listing.
- **Confidence:** observed (static). **Status:** verified (static, Windows); unverified in game
  (needs two machines).
- **Risks:** a wrong slot would call the wrong engine function on the host. The test
  `bridge_slots` pins them; if the interface is missing the host takes every guest for stock and
  says so in `p2sr_status`.

### `IBaseClientDLL` slot 36 (`DispatchUserMessage`) and the `bf_read` it gets

- **Module:** `engine.dll` (the caller) and `client.dll` (the callee).
- **Function:** the engine's user message handler `0x101e7510` (RVA `0x1e7510`) builds a
  `bf_read` named "UserMessage(read)" over a 512-byte stack buffer, copies the message's bits
  into it, starts it again on `(bits + 7) / 8` bytes (`0x10286aa0`), and calls
  `g_ClientDLL` (`[0x105001d8]`) vtable `+0x90`, slot 36, with the message type
  (`[msg + 0x10]`) and the `bf_read`. In `client.dll` slot 36 is `0x100d1ab0`, which forwards
  to the user message dispatcher (`0x1093688c` → `0x101c39a0`). `0x10286aa0` stores the data
  pointer at `+0x20` and the size in bytes at `+0x0c` (`sdk::bf_read::m_pData`,
  `sdk::bf_read::m_nDataBytes`).
- **Used by:** `EngineBridge::DispatchUserMessage` (a vtable hook): for `ScoreboardTempUpdate`
  with exactly 8 bytes it copies portals and centiseconds before calling the game, then
  finishes the coop CM timer (`on_scoreboard`). It never changes the message.
- **Signature (Windows):** none; interface slot. `sdk::ScoreboardTempUpdate` is 60: the client's
  user message registrations (`0x101c3e10`, 63 call sites from `0x102b4dcd`) register
  `ScoreboardTempUpdate` 61st (`0x102b5205`, name `0x107c6a6c`), in the same order as the
  server's `RegisterUserMessages` (`0x10375550`, 61st entry `0x10375990`, size 8). The type
  number is the registration index, so both sides agree on 60.
- **Signature (Linux):** the same slot and type number. `engine.so`'s handler `0x527ab0` builds
  the "UserMessage(read)" `bf_read` and calls `g_ClientDLL` vtable `+0x90` with the type at
  `msg + 0x10`; its setup (`0x5c6170`) stores the data pointer at `+0x20` and the byte count at
  `+0x0c`. `client.so`: `VClient016`'s vtable is `0x1219830` (stored by the object's
  constructor `0x93b8f0`); slot 36 (`0x937f90`) forwards to the dispatcher. The client's
  registrations (`0x891a30`, 63 entries) and the server's (`server.so`, around `0x5814c1`, the
  same 63 names in the same order, found by a byte scan for the `push` of each name) both have
  `ScoreboardTempUpdate` 61st, size 8: type 60 on both sides.
- **Matches:** n/a.
- **How found:** the "UserMessage(read)" string to the engine handler, its call through
  `g_ClientDLL`, then `VClient016`'s vtable `0x10768d74` in `client.dll`; the registration
  order by walking both registration functions.
- **Evidence:** REA `procedure_assembly` `ev_b253e386ac74` (engine handler); script listing for
  `client.dll` slot 36 and the registrations.
- **Confidence:** observed (static). **Status:** verified (static, Windows); the message on a
  real guest is unverified (needs two machines).
- **Risks:** a different message order in a game update would make type 60 another message;
  the hook then reads nothing (the size must be 8) or a wrong time. Re-check the order on each
  update. Without the hook, `cm_timer_stop` is reported unavailable on a guest.

### `IBaseClientDLL` slot 8 (`GetAllClasses`) and the receive tables

- **Module:** `client.dll`.
- **Function:** slot 8, `0x100d17a0`, returns the head of the client's `ClientClass` list
  (`mov eax, [0x109ae13c]`). The layouts the code reads:
  - `ClientClass`: network name `+0x08`, table `+0x0c`, next `+0x10`, class id `+0x14`;
  - `RecvTable`: props `+0x00`, count `+0x04`, name `+0x0c`;
  - `RecvProp` (`0x3c` bytes): name `+0x00`, type `+0x04`, nested table `+0x28`, offset `+0x2c`.
  These are the public SDK's `client_class.h` / `dt_recv.h` layouts; the `RecvProp` and
  `RecvTable` constructors (`0x1010c520`, `0x1010c4f0`) write the same offsets.
- **Used by:** the client's entity classes (`src/source_sdk/client/entities.cpp`,
  [entity_fields.md](entity_fields.md#the-clients-classes)) find, through `find_client_class` and
  `recv_prop_offset`: `CPortal_Player` `m_StatsThisLevel.fNumSecondsTaken` (client `0x23c8 + 0xc`),
  `m_StatsThisLevel.iNumPortalsPlaced` (`0x23c8 + 4`); `CBaseEntity` `m_iTeamNum`; `CBaseAnimating`
  `m_nSkin` and `m_nModelIndex`; `CProp_Portal` `m_ptOrigin` (`0x1014`), `m_bIsPortal2` (`0x1050`),
  `m_bActivated` (`0x34f0`) and `m_hFiredByPlayer` (`0x351c`). Offsets are read at run time, so
  nothing per OS is stored; a missing field turns off only the guest event that needs it, with
  the reason in `p2sr_status`.
- **Signature (Windows / Linux):** none; interface slot (no destructor: same on both).
- **How found:** `VClient016`'s vtable; `DT_PortalPlayerStatistics` set up at `0x103a1fc0`
  (props at `+4` and `+0xc`), `m_StatsThisLevel` as a data table prop at `0x10277b3e`, the
  portal fields at their `RecvProp` calls (`m_hFiredByPlayer` at `0x10285f01`).
- **Evidence:** script listing.
- **Linux:** slot 8 (`0x937280`) returns the class list head `0x1904b90`. `CBaseAnimating`'s
  `ClientClass` (`0x193eb94`, set up at `0x6dcb13`) stores the network name at `+0x08`, the table
  at `+0x0c` and the previous head at `+0x10`. `DT_BaseAnimating` (`0x979c80`) builds its props
  `0x3c` bytes apart, and the table constructor `0x910f80` stores props `+0x00`, count `+0x04`,
  name `+0x0c`; the int prop constructor `0x9110d0` stores the name `+0x00`, the type `+0x04` and
  the offset `+0x2c`, and clears the nested table at `+0x28`. The same layouts as on Windows.
- **Confidence:** observed (static, script; Linux in IDA). **Status:** verified (static, Windows
  and Linux); the values on a real guest unverified.
- **Risks:** the static asserts in `src/source_sdk/client/recv_tables.h` pin the layout; a game update that
  renames a field turns the event off rather than reading a wrong offset.

### `VClientEntityList003` slots 0, 3, 6 and `GetClientClass` (slot 2)

- **Module:** `client.dll`. `CClientEntityList` (RTTI type descriptor `0x1092a970`); the
  `IClientEntityList` vtable is `0x10769848`, at offset `0x20014` of the object.
- **Function:** slot 0 `GetClientNetworkable( index )` (`0x100ddf50`, reads the entry at
  `index * 8 + 0x28`); slot 3 `GetClientEntity( index )` (`0x100ddfb0`); slot 6
  `GetHighestEntityIndex` (`0x101aeb30`, `mov eax, [ecx + 0x24]`). Slot 2,
  `GetClientUnknownFromHandle`, shows the handle layout: the entity index is the low 16 bits
  (`and eax, 0xffff`) and the serial the high 16 (`shr edx, 0x10`), which is `handle_index`.
  On an entity's networkable, slot 2 is `GetClientClass`: `C_BaseAnimating`'s networkable
  vtable `0x10745414` slot 2 (`0x100599e0`) returns the `ClientClass` `0x1092379c`, named
  `CBaseAnimating`.
- **Used by:** the guest's `cm_timer_start` (its own player entity), `portal_placed` (a scan of
  `CProp_Portal` networkables, only on frames where the portal count went up) and `cm_flags`
  (the end node search, twice a second until it is found).
- **Signature (Windows / Linux):** none; interface slots, no destructor (same on both).
- **Linux:** `VClientEntityList003` returns `0x192abb4`, `0x20014` into the object `0x190aba0`,
  whose constructor (`0x94ab60`) stores the `IClientEntityList` vtable `0x1219c94` there. Slot 0
  (`0x94a2a0`) reads `index * 8 + 0x28`; slot 2 (`0x94b990`) splits a handle into the low 16
  bits (index) and the high 16 (serial); slot 3 (`0x94a2d0`) returns the entry's client entity;
  slot 6 (`0x94a290`) reads `+0x24`. `C_BaseAnimating`'s networkable vtable (offset `-8`,
  `0x121fa30`, typeinfo name `15C_BaseAnimating`) has `GetClientClass` at slot 2 (`0x977360`,
  `mov eax, 0x193eb94; ret`).
- **How found:** the interface string `VClientEntityList003` to its object, then the RTTI.
- **Evidence:** script listing.
- **Confidence:** observed (static, script). **Status:** verified (static, Windows).
- **Risks:** a wrong slot reads the wrong entity; the guest's events are checked by the human
  test in #103.

### `IVModelInfoClient::GetModelIndex` (`VModelInfoClient004`)

- **Declared in:** `src/source_sdk/engine/models.h`.
- **Module:** `engine.dll`.
- **Function:** the client model info: string `0x1038cc5c`, factory `0x101b5da0`, object
  `0x10441580`, vtable `0x1038caac`. Slot 0 is the destructor (`0x101b4fd0`), slot 1
  `GetModel` (`0x101b5920`), slot 2 `GetModelIndex( name )` (`0x101b5940`, → `0x100ab990`: the
  name is looked up in the client state's model precache string table, `+0x4f14`, through its
  `FindStringIndex`, `+0x30`; not found (`0xffff`) returns `-1`), slot 3 `GetModelName`.
- **Used by:** `EngineBridge::end_node_model` looks up
  `models/props/stopwatch_finish_line.mdl`, the model the end node precaches and sets
  (`server.dll` vtable `0x1067d804` slots 24 and 25, `0x103b08c0` and `0x103aff50`). The node
  networks as a plain `CBaseAnimating` (its `GetServerClass`, slot 9 `0x100bfeb0`, returns the
  `ServerClass` `0x107b9834` named `CBaseAnimating`), so the guest finds it by class and model
  index, then reads its `m_nSkin` ([coop flags](#the-coop-cm-flags-challenge_mode_end_node)).
- **Signature (Windows):** slot 2.
- **Signature (Linux):** slot 3 (#165). `engine.so` registers
  `VModelInfoClient004` at `0x261436` with the object whose vtable is `0x7a46a4`: slots 0 and 1
  are the destructor pair, 2 `GetModel`, 3 `GetModelIndex( name )` (`0x4bfb70`, → `0x38ff50`:
  the client state's model precache table at `+0x4ef8`, its `FindStringIndex` at vtable `+0x34`,
  and `0xffff` → `-1`), 4 `GetModelName` (`0x4bf340`, `"?"` for a null model).
- **Matches:** n/a.
- **How found:** the interface string to its factory and object, then the vtable; slot 2's
  call into the precache table.
- **Evidence:** script listing.
- **Confidence:** observed (static, script). **Status:** verified (static, Windows).
- **Risks:** a wrong slot returns a wrong index: no entity matches and `cm_flags` never fires on
  a guest; nothing else depends on it.

### The finish time: `ScoreboardTempUpdate` to ticks

- **Module:** `server.dll`, the CM result writer (part of `0x103d64a0`, at `0x103d6500`).
- **Function:** `movss xmm0, [esi + 0x164c]` (`fNumSecondsTaken`), `mulss` by `100.0`,
  `cvttss2si`: the centiseconds the message carries are the seconds times 100, **truncated**.
- **Used by:** `ticks_from_centiseconds( cs, interval ) = round( (cs + 0.5) / 100 / interval )` in
  `src/util/ticks.h`, shared with the boards (a board score is the same kind of centisecond time).
  With 60 ticks a second a whole tick count `t` gives `cs = floor( 5t / 3 )`, and the middle of
  the cent lands within 0.3 ticks of `t`, so it rounds back to `t`. When `5t / 3` is a whole
  number, the float sum can sit just under it and the server sends one cent less; that also
  lands within 0.3 ticks. The test `ticks_from_centiseconds` checks every tick count up to
  1,000,000 both ways. In coop (host, splitscreen and guest) the bridge finishes the timer with
  these ticks (`CmTimerTracker::finish_ticks`), so the client's final ticks are the official
  result's. Single player finishes at the flags or the level's exit (engine_events.md, "A run's two ends").
- **Signature:** none; the writer was found in #27 (above).
- **Evidence:** script listing; the writer's REA record `ev_477716b813d3` (above).
- **Confidence:** observed (static, script). **Status:** verified (static, Windows).
- **Risks:** the client's timer turns ticks back into centiseconds with rounding
  (`features/run`, `ticks_to_centiseconds`), while the game truncates; for about a third of
  tick counts the shown time is then one centisecond above the game's. That is the timer's
  display, on host and guest alike, and has its own issue.

### `sv_bonus_challenge` on a guest

- **Module:** `server.dll`, registration at `0x10565180`, flags `0x2012`
  (`FCVAR_REPLICATED | FCVAR_HIDDEN | FCVAR_DEVELOPMENTONLY`).
- **Used by:** the guest reads challenge mode from the same cvar as the host
  (`EngineBridge::challenge_mode`); as a replicated cvar, the host's value is sent to the guest.
- **Confidence:** seen on a guest: with two games on one computer the guest's challenge mode went on with the host's
  chamber and off again with the plain map (`tests/game/coop_hud_modes_guest.cfg`, Windows).

### A guest's own player (#428)

`game_state_t`'s players came only from the server's player entities (`sample_players`), so on
a guest, whose process runs no server, `m_player` and `m_partner` stayed unknown: the HUD's
speed read 0, its inputs stayed dark and zone and jump split rules never fired. On a guest
(`coop_role_t::guest` with no server tick seen) `CoopGuest::players`
(`coop_guest.cpp`) fills them from the client:

- **Fields** (`CoopGuest::find_fields`, receive tables of `CPortal_Player` as in the note on slot 8
  below, found by name at run time, so nothing per OS is stored): `portallocaldata.m_vecOrigin`
  (the local player's position), `portalnonlocaldata.m_vecOrigin` (the other player's),
  `m_vecVelocity[0]` and `m_fFlags`. In `client.dll` the string `m_vecVelocity[0]`
  (`0x1074c188`) has one reference, `0x1008f9e1`, a float receive prop at offset `0x108` with
  `[1]` and `[2]` after it at `0x10c` and `0x110`, one vector; `portallocaldata` (`0x107bb9c4`)
  is referenced once, at `0x102779fa`, as a data table prop (evidence `ev_b99b6cb2c2ab`,
  `ev_63a309eed370`, `ev_d3555ea94cd4`, `ev_bd83852347782`, `ev_938c99604e0a`,
  `ev_68edc547ea99`). In game (Windows, `tests/game/coop_guest_hud.cfg`) both origins resolve to
  offset `300` (`0x12c`, the entity's networked origin), velocity to `264` (`0x108`), flags to
  `248`, and slot 1's client values equal the server's for that player.
- **Which entity:** online the guest is entity 2 and the host entity 1; the local one is
  `GetLocalPlayer` (`VEngineClient015` slot 12), the other `3 - local`.
- **Angles:** `IVEngineClient::GetViewAngles`, slot 18 (engine_events.md).
- **Buttons:** not networked (see [Buttons are not networked](#buttons-are-not-networked)),
  so the bridge wraps the client's 18 button commands (`+attack`/`-attack`, `jump`, `duck`,
  `forward`, `back`, `use`, `moveleft`, `moveright`, `attack2`) with `CommandWrap`, the
  mechanism the coop level timing uses, and keeps their state in `ClientButtons`
  (`coop_logic.h`): a bound key runs `+name <key code>` down and `-name <key code>` up, two keys
  can hold one button, and a typed `-name` lets go of all. A press and release inside one frame
  (a scroll-wheel jump) is kept in `m_buttons_seen`. The slot is the engine's active
  splitscreen slot while the command runs (`cmd2 +forward` lands on slot 1, seen in game).
  Analog movement is derived from the held keys (-1, 0 or 1): a guest has no user command, so a
  controller's stick shows as 0.
- **Delays:** the positions are the networked origin, the snapshot the client last received
  (about one snapshot behind what the guest sees on screen); a zone split on a guest is that much
  later than the host's. The velocity is the client's predicted one. The partner's velocity and
  buttons never reach a guest, so `m_partner` has only a position.
- **Test hook:** `p2sr_debug_client_player <0|1>` (dev command) makes a host read that
  splitscreen slot this way instead of from the server, and prints the client's and the
  server's values; that is how the guest path is checked on one machine.
- **Confidence:** observed (static, Windows; field names and values in game, Windows
  splitscreen). **Linux:** the same receive table names and interface slots;
  `tests/game/coop_guest_hud.cfg` read the same position, velocity and keys as the server there
  (WSL, 2026-12-23).
  **Unverified:** a real two-machine guest (see the table at the end).

### What a guest leaves off

`entity_input` and `player_spawn` need the server; on a guest they stay unavailable and
`p2sr_status` says so (`coop guest ... are off as a guest`). `portal_placed` on a guest is the
local player's only, with `player 0` and the portal's networked place in the world; the partner's
are not visible.

**A portal on a panel (#1574).** The place is `m_ptOrigin`. `m_vecOrigin` is from the portal's
parent when it has one, the same as in demos (#1570, under "What a coop player carries, in its
demo"). Found by name in the client's receive table at run time (`0x1014` on Windows). Seen by a
real guest over loopback (`tests/game/coop_guest_panel_portal.ps1`), on Catapult Catch's
panel `fling_panel_1`:

| Portal | Server's event | Guest, `m_vecOrigin` | Guest, `m_ptOrigin` |
|---|---|---|---|
| on the panel | 1252.0 -64.2 -46.7 | -4.2 -0.0 1.7 | 1252.0 -64.2 -46.7 |
| on a wall | 656.2 704.0 320.0 | the same | the same |

The panel then moved 3 to 5 units with the portal on it: no event, and the next shot gave only
its own. An event needs the player's portal count to go up, which only a placement does.
**Confidence:** observed in game on Windows and Linux. On Linux both games reported the same
three places, the two above and then `656.2 677.6 320.0`. The panel moved from x 1252.03 to
1255.37 without another placement. The guest waits for Practice before running any debug
commands, since a command discards events that fired before it (#2075).

### Coop progress reset (#399)

What rules.portal2.sr's reset before an online coop run does, for the coop lobby's Reset
progress (`src/features/coop/progress_reset.*`). No signature, offset or slot is added:
the client only runs the game's own two commands by name. The rules name them
`mp_coop_mark_all_maps_incomplete` and `mp_coop_lock_all_taunts`; the game's real names have no
`coop_`: **`mp_mark_all_maps_incomplete`** and **`mp_lock_all_taunts`**.

Binaries: `server.dll` and `engine.dll` as in the table above; also `portal2/bin/matchmaking.dll`
SHA-256 `3173517b0fe3055b44ba5d1ca4ecd69ebec1f073bf918d3c615bac625c7a280e`. Copies in
`research/rea/bin399/`. REA (Ghidra) found the strings and their references; another session
switched the shared REA program between calls, so the code was read by disassembling the copies
with a script (capstone, `research/rea/coop_progress_reset-399_pdis.py`), whose output is
`research/rea/coop_progress_reset-399_script.txt`. Evidence bundle:
`research/rea/coop_progress_reset-399.evidence.json`.

**Where coop progress lives.** In each player's own game, as Steam stats of that player's
account: `matchmaking.dll`'s player object takes a `write_stats` key-values (`0x10007683`, the
name compared at `0x10007687`), writes each `MP.complete.<map>` (and taunt) key into the
player's title data (`0x10006820`, then `PlayerLocal::UpdatePlayerTitleData`) and stores the
title data through `STEAMUSERSTATS_INTERFACE_VERSION012` ("User stats written.", `0x1000cc8f`).
Nothing is in a file in the game folder or the client's data folder.

**`mp_mark_all_maps_incomplete`** (`server.dll`):
- Registered at `0x1056f8f0`: `ConCommand( name 0x1066d780, callback 0x103511b0, help 0x1066d79c
  "Marks all levels as incomplete in the save file.", flags 0, no completion )`. Flags 0: no
  `FCVAR_CHEAT`, so it needs no `sv_cheats` (the server game adds `FCVAR_GAMEDLL` to its own
  commands, as in the public SDK's `ConVar_Register( FCVAR_GAMEDLL )`).
- The callback does nothing unless `[0x10845108]` is set, then calls `0x103510a0( this, 0, -1 )`
  and prints "All Maps Locked!". `0x10845108` is the `CPortalMPGameRules` instance: its
  constructor stores `this` there (`0x10353474`) and its destructor clears it (`0x10353a65`,
  vtable `0x1066d2d4`, RTTI `.?AVCPortalMPGameRules@@`). So the command acts only while a coop
  map runs on this game's server.
- `0x103510a0` runs `0x10350bb0( branch, false )` for the six courses, then sends every player
  (`1 .. maxClients`, the `-1` team filter takes all) a `write_stats` key-values with
  `MP.complete.mp_coop_start` = 0 through the engine server's slot 135 (`+0x21c`,
  `ClientCommandKeyValues`).
- `0x10350bb0`, per course: for each map that either player has complete (two byte arrays in the
  game rules, one per player), a reliable `MPMapIncomplete` user message (course, map) and both
  bytes cleared; then each player gets a `write_stats` with `MP.complete.<map>` = 0 for every map
  of the course.
- `mp_mark_all_maps_complete` (`0x10351190`, "All Maps Unlocked!") is the same with 1;
  `mp_mark_course_complete` (`0x10351010`) does one course.

**`mp_lock_all_taunts`** (`server.dll`): registered at `0x1056f890` (callback `0x103500e0`, help
"Locks all available taunts and removes them from the gesture wheel.", flags 0). It sends the
reliable broadcast user message `MPAllTauntsLocked` to every client; each player's game locks its
own taunts. It doesn't check the game rules, but without a server there is nobody to send to.

**Answers for the reset:**
- **Who resets whom:** the host's server resets every player connected to it at once, its own
  player and the partner's game alike, whatever the partner runs: the new values reach the
  partner as user messages and `write_stats`, which its own game stores in its own Steam stats.
- **Cheat-flagged or server-only:** not cheat-flagged; server-only in effect, since both act
  through the running coop server.
- **A guest's own progress:** a guest can't reset it with the commands in its own game: its
  server isn't running, so `CPortalMPGameRules` doesn't exist there and the command returns at
  once. Whether the engine forwards a server-game command typed on a guest to the host (the
  dispatcher `engine.dll` `0x10158fd0` has an `FCVAR_GAMEDLL` branch at `0x1015912d`) wasn't
  settled statically; the client never relies on it. A guest is reset by its host's command, or
  alone by running a coop game of its own (splitscreen) and resetting there.
- **Is a session restart needed:** only for a start that names no map; the client's starts all name theirs (#1343,
  #2409: "Is a fresh session needed for Restart" below). The match session holds its own copy of the calibration
  progress, `game/mp_coop_start`, set from the player's title data when the session's settings
  are made (`matchmaking.dll` `0x100037fe`, the key `0x1003ffb0`), so a reset inside a session
  doesn't change where that session's campaign starts. The server's global states (the
  `glados_spoken_flags0..3` and `have_seen_dlc_tubes_reveal` dialogue flags SAR also clears,
  reference only) are untouched by the commands; the reset clears them itself since #1343 ("Coop
  dialogue flags" below). The rules' own steps, done by hand, go back to the main menu and invite the
  partner again, for a new session and a new server.
- **Cheats and stats:** the session refuses stat writes other than `GI.lesson.`, `CFG.` and
  `DLC.` keys once `game/sv_cheats` is set, or without a session ("Stats and achievements are
  disabled: cheats turned on in this app session", `matchmaking.dll` `0x10003110`, slot 15 of the
  vtable at `0x10040084`). `PlayerLocal::UpdatePlayerTitleData` (`0x1000f3c0`) asks it after its
  own console line and before it stores the value, so that line shows for a refused value too.

**As built.** The lobby's Reset progress runs the two commands once this game hosts a coop map
with its partner in it: with a partner in a campaign run's lobby, through the session's Start on
the run's first map; alone, in a splitscreen game of its own (`ss_map <first map>`); in a coop
map this game hosts already, at once. A partner on the client answers the coop link's
`reset_progress <session> <request>` line, which comes after the reset's messages on the same
ordered stream, by setting `p2sr_coop_reset` = `<session>.<request>`; the host reads it with
`GetClientConVarValue` (one setting per reset). The guest answers on its next frame (#2414): inside
the line, which runs as a command the server sent, the engine refuses `setinfo`, and until then no
real partner's answer ever left. A stock partner can't answer, so it shows as reset
by the host's game but unconfirmed; a client without the line's kind refuses it and never answers
the same way. A full game run with a partner in run mode doesn't take that path since #2409: once the map
runs for both (`coop_level_resume`), the lobby hands over to Restart's own reset, and the run begins in
that same level ("An online run starts with one load" below). In every other case the
client leaves to the menu, the lobby hosts the run again and invites the
partner again (found by name among the friends). The player's own progress isn't restored
afterwards: the reset is what the rules ask for, and the game keeps no copy to restore from.
- **Evidence:** REA `ev_d2d039a3cec7` (the command names in `server.dll`), `ev_09dad7d1d3a6`
  (the reference to the name at `0x1056f8fe`), `ev_0c8629387161` and `ev_627c31cf8cc3`
  (`matchmaking.dll`'s title data, `write_stats` and Steam stats strings); the rest from the
  script output named above.
- **Confidence:** observed (static) for the commands, their registration and what they send;
  inferred for the partner's game storing what it gets (the same `write_stats` path the host's
  own player takes, not traced on a guest). **Status:** verified (static, Windows); not seen in
  a game: running it resets the coop progress of the account the game runs on
  (`tests/game/coop_progress_reset.cfg` says so). Linux: no address is used, the commands are
  the same names, run there for the next section.

### Reading the progress, and why Restart waits (#1376)

**The bug.** Restart ran the two commands and `changelevel` in one frame. In a game on Linux
(splitscreen, session open, `developer 1`) no `MP.complete` value was then written as 0. With one
frame between them all 49 were, and the same with 2, 4 and 60 frames. The commands only queue
messages to the players, and the level change drops what wasn't sent. After the next level start
a splitscreen game writes 255 (complete) again, however long the wait was: `server.dll`
`CPortalMPGameRules` marks every map complete for splitscreen players when it starts them
(`0x103510a0( 1, -1 )`). An online game doesn't take that branch (static).

**Reading it back.** `MatchLobby::maps_complete` counts the `MP.complete.*` values of this game's
first local player, through the match framework (`MATCHFRAMEWORK_001`). Slots, found by the
classes' RTTI names in each file and read from the vtables; the same on both systems:

| Method | Slot | `matchmaking.dll` | `matchmaking.so` |
|---|---|---|---|
| `CMatchFramework::GetMatchTitle` | 11 | `0x100103b0` | `0x3bcd0` |
| `CMatchFramework::GetMatchSystem` | 14 | `0x100103e0` | `0x3bd00` |
| `CMatchSystem::GetPlayerManager` | 0 | `0x100140b0` | `0x5c630` |
| `PlayerManager::GetLocalPlayer( int )` | 1 | `0x10006560` | `0x4d940` |
| `PlayerLocal::GetPlayerTitleData( int block )` | 5 | `0x1000cd00` | `0x48fa0` |
| `CMatchTitle::DescribeTitleDataStorage( )` | 6 | `0x100055c0` | `0x24cd0` |

- Binaries: `matchmaking.dll` SHA-256
  `bc73b6e2987a746c3a7aa68d2ac80fc5e66246627b0cc0d1da931b3778752582`; `matchmaking.so` SHA-256
  `7d3ada29db7fc7e4493d42fae7281ba94ca3a7c27b4378fd06ce329a19b0b3a9`. No signature is added.
- The names are the ones the calls' use suggests; the game has no strings for them.
- The description is an array of 16-byte entries, ended by a null name: name, block (0 to 2), size
  in bits, offset. Size 9 is a single bit, whose offset is in bits: `matchmaking.dll` `0x100064e0`
  tests `block[ offset / 8 ] & ( 1 << offset % 8 )`. `write_stats` (`0x10007120`) looks its key up
  in this array and stores through `UpdatePlayerTitleData`, so the bits are the values it writes.
- `GetPlayerTitleData` returns the player's 1000-byte block, or null past block 2.
- **Confidence:** observed (static) for the slots and the layout, on both systems; seen in a game
  on Linux (`tests/game/coop_restart_reset.cfg`): 49 maps complete before, 49 values written as 0
  between Restart and the level change, 0 complete after a reset. **Not run in a game:** Windows,
  and a partner on another computer.

**As built.** `coop_lobby::ResetWait` is the one wait both paths take after `reset_progress`. It is
over when `maps_complete` is 0 and a partner on the client confirmed over the coop link. Without that
answer it takes at least 0.1 s, as with nothing to clear the count can't show that the messages went out.
The partner is asked a frame after the commands were queued, so its messages are on the way first, and it looks at
its own count for up to 2 s before it stays silent (#2450). Where
nothing can answer it is the lobby's old times: 1 s for a stock partner or values that can't be
read or don't change (a session that refuses stats), 12 s for a partner on the client. Restart
then starts the course; a level end before that drops the start.

### An online run starts with one load

Until now a start loaded the first map twice: once for both to be in it, and again after the reset. The second load
is only needed when something in the level already used the old progress, or when the run began.
- **What `mp_coop_start` reads:** nothing of it. Its entities call `EarnTaunt(1)`, `MapPostLoaded()`,
  `TransitionFromMap()` and `OrangeConnected()` in the shipped scripts, and none of the four reads a complete map or a
  `glados_spoken_flags` state. Those are read in the hub, at a level's end and by GLaDOS's lines on other maps.
- **When the run begins:** the map's `teleport_start` gets `Enable` about 2.2 s after P-body's spawn (two relays of 1 s
  each, then the intro movie, which the client ends at once). `coop_level_resume` comes about 2 ticks after the spawn.
- **Confidence:** observed (static) in the scripts and the map's entities. **Not run in a game** with two players.

**As built.** `Restart::reset_before_start` runs the normal reset at the resume. The run begins in that level when its
start rule is an input there, `maps_complete` is 0 and the partner confirmed, all before that input. Otherwise, with a
later answer, none, or a start as the level resumes (one course), the map loads again as before. The Restart key always
loads: by then the players have moved.

### What a reset leaves (#2409)

`matchmaking.dll` describes 53 `MP.complete.*` values, and `mp_mark_all_maps_incomplete` clears 49: the 48 maps of the six
courses and `mp_coop_start`. **`mp_coop_lobby_2`, `mp_coop_lobby_3`, `mp_coop_credits` and `mp_coop_community_hub` stay.**
The game sets them itself: `RealTransitionFromMap` in its `mp_coop_transition_list.nut` runs `MarkMapComplete( GetMapName( ) )`,
and `mp_coop_credits.bsp` calls it. Whoever has seen the coop credits keeps that value for good.

`maps_complete` counted all 53. Such a player never read as cleared: as a guest their client didn't confirm, and as a host
Restart refused to start the run. Now it leaves those four out.

- **Where** (`server.dll` `012cfbc85e21...`): `0x10351380` marks every map, the six courses through `0x10350e90` and then
  `mp_coop_start`; `0x103512b0` is `MarkMapComplete`, which marks one map by its name (`0x10351070`, `MP.complete.%s` at
  `0x1066c8c8`) whatever that is.
- **A partner who still loads isn't left out:** `engine.dll` (`a9c3aa414a06...`) `ClientCommandKeyValues` (`0x10140bf0`) sends
  to any connected client, and the client's side (`0x100698a0`) takes it without looking at how far its sign-on is.
- **Evidence:** REA `ev_be627327b90f` (`0x1000f3c0`), `ev_a8aab70e708f` (`0x10003110`), `ev_fdebe5387c69` (`0x10007120`); the
  rest by disassembling the same files, and from the game's scripts. **Confidence:** observed (static). **Not seen in a game:**
  an account with one of the four set.

### Whose progress a reset reaches (#2147)

A player's hub showed one robot's levels empty and the other's complete. The reset itself reaches both: with two games on
one computer (Windows, `tests/game/coop_reset_partner_host.cfg`) the host's `IsPlayerLevelComplete` went from true to false
for both players, and the guest's game got a `write_stats` with 0 for all of its maps. The cause was around it:

- **Alone it reaches only the host.** With nobody in the lobby it runs in a splitscreen game of its own. A partner who
  joined later kept their progress, and Start looked at the host's mark alone, so it said nothing. Now Start asks while either
  player isn't reset, and the partner's mark counts only for the partner who was there (by name).
- **A guest confirmed without looking.** It answered the link's line whether or not its game had taken the values. Without a
  match session, or with the session's cheat mark, the game refuses them ("Cheats and stats" above). Now it answers only when
  `maps_complete` is 0; otherwise the host says that it couldn't confirm the partner's reset.

A client that clears its own progress would go through the same refusal, so it would add nothing.
**Not seen in a game:** a guest that takes the values and confirms, as that resets a real account.

### Coop dialogue flags (#1343)

The moderators asked that both reset paths (the lobby's Reset progress and a coop run's Restart)
also clear the server's dialogue flags, as SAR does (reference only), and start a fresh session.

Binaries: `portal2/bin/server.dll` SHA-256
`012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` and
`portal2/bin/matchmaking.dll` SHA-256
`bc73b6e2987a746c3a7aa68d2ac80fc5e66246627b0cc0d1da931b3778752582` (the installed build of
2026-12-18), copies in `research/rea/bin/coop-reset-1343/`, opened in REA (Ghidra). Evidence
bundle: `research/rea/coop_full_reset_1343.evidence.json`.

**Where the flags live.** In the server's global states (the public SDK's `globalstate.h`), not
in the players' stats. The `CPortalMPGameRules` constructor (`0x103535e0`, the one that stores
`this` in `0x10845108`) runs, for each of `glados_spoken_flags0` .. `3`,
`have_seen_dlc_tubes_reveal` and four other states: if `GlobalEntity_GetIndex( name )` is
negative, `GlobalEntity_Add( name, map, 1 )` (`0x10188830`) and `GlobalEntity_SetCounter( index,
0 )`. A state that exists keeps its counter, and the game rules are made again at every level
load, so **a changelevel carries the flags over** (which is how GLaDOS remembers lines across a
course). The script function behind `SetHaveSeenDLCTubesReveal` (`0x1034eba0`) is
`GlobalEntity_SetCounter( GlobalEntity_GetIndex( "have_seen_dlc_tubes_reveal" ), 1 )` while the
game rules exist: both are counters, and 0 means never.

- **Module:** `server.dll` (Windows); `server.so` (Linux, #1356, below).
- **`GlobalEntity_GetIndex( const char* name )`**, cdecl, returns the index or -1: `0x10188350`.
  It looks the name up in the symbol table (`0x104cb1c0`, `this` `0x107fcaf4`), then walks the
  12-byte entries of the state list (`0x107fcb30`, count `0x107fcb3c`) from the end. Signature
  `55 8B EC 51 8B 45 08 50`, one match.
- **`GlobalEntity_SetCounter( int index, int counter )`**, cdecl: `0x10188280`. Stores the
  counter at `+8` of the entry when the index is in range and state updates aren't disabled
  (`0x107fcb2c`). Signature `55 8B EC 80 3D ? ? ? ? 00 75 1F 8B 45 08 85 C0 78 18 3B 05 ? ? ? ? 7D 10 8B 4D 0C 8B 15 ? ? ?
  ? 8D 04 40 89 4C 82 08`, one match.
- **How found:** the strings `glados_spoken_flags0` (`0x1066d2c4`) and
  `have_seen_dlc_tubes_reveal` (`0x1066b968`), their references in the game rules' constructor
  and the script function, and the calls there; each signature searched over the whole image.

**Linux (#1356).** `portal2/bin/linux32/server.so` SHA-256
`ff9c09b4a49bbd6f4070e1aad97874a84315049384274341cff08ec95baaa15f` (the installed build of
2026-12-18), and the older `cf5326a7…` of `server_fixes.md`'s table, read in IDA (Hex-Rays) on
the older one and byte-scanned over both. Same shapes as on Windows, GCC cdecl.
- **How found:** `have_seen_dlc_tubes_reveal` is referenced by a 0x29-byte function (`0x55c130`
  in the older build) that, when the game rules exist (`0x1223478`), pushes the name, calls
  GetIndex, then pushes 1 and the index and calls SetCounter: the Windows script function.
  `glados_spoken_flags0` is referenced by the game rules' constructor (`0x562330`) the same way.
- **`GlobalEntity_GetIndex`**: `0x815d90` (older) / `0x815e00` (installed). Looks the name up in
  the symbol table (`0x1298a0c`), returns -1 for an unknown name, then walks the 12-byte entries
  (`0x1298a48`, count `0x1298a54`) from the end. Signature `53 83 EC 18 8D 44 24 0E`,
  one match in each build.
- **`GlobalEntity_SetCounter`**: `0x815c80` (older) / `0x815cf0` (installed). Stores the counter
  at `+8` of the entry when the index is in range and updates aren't disabled (`0x1298a44`).
  An identical copy of its body sits `0x70` bytes before it, followed by the add-to-counter
  function (`31 C0` next); the one the script function calls is followed by a function that
  starts `8B 44 24 04 85 C0 78`, so the signature runs into its first byte: `80 3D ? ? ? ? 01 8B 44
  24 04 74 ? 85 C0 78 ? 3B 05 ? ? ? ? 7D ? 8B 15 ? ? ? ? 8D 04 40 8D 04 82 8B 54 24 08 89 50 08
  C3 8D 76 00 8B`, one match in each build. Both calls in the script function
  were checked to land on these two addresses in each build.

**Is a fresh session needed for Restart:** no. `matchmaking.dll` reads the session's
`game/mp_coop_start` in three places only (the key `0x1003ffb0`): `0x10003840` sets it from the
player's title data when the session's settings are made; `0x10003640` turns it into the
`Near/game:mp_coop_start` term of a quick match search; and `0x10002ec0`, when a coop session in
the `lobby` state starts on the map `default`, picks `mp_coop_start` (calibration not done) or
`mp_coop_lobby_3`. Nothing reads it during play. Restart starts the run by `changelevel
<first map>`, a named map, so the session's copy never matters there. The lobby starts its runs the same way (#2409).

**As built.** `coop_lobby::reset_progress` is the one reset both paths run on the host's server:
the two commands, then every one of the five states' counters set to 0 through
`EngineBridge::set_server_global` (host only, server running). The lobby clears them before it
leaves to the menu, Restart before its `changelevel`, which waits (#1376, above). Without the functions (Linux, or a new
build) progress still resets, `p2sr_status` says the global states weren't found, the lobby's
notice says the dialogue wasn't cleared and Restart prints it once.
- **Evidence:** REA `ev_fd413c8db82c` (the strings), `ev_9bab5739655a` and `ev_2dcf70c67732`
  (their references), `ev_53e0316b5899` (the constructor's assembly), `ev_2ba7c349bfe0` and
  `ev_35a4f55a7692` (the two functions), `ev_cdd5bd7f2fbe` (the reveal setter),
  `ev_293bc57d4227` and `ev_6b3a2c5f44e8` (one match each); `matchmaking.dll`: `ev_f90d2df0a2af`
  (the strings), `ev_805e655dc21c` (the key's references), `ev_73c1e8ebf256`, `ev_99afebb44701`
  and `ev_e590640dee90` (the three readers).
- **Confidence:** observed (static). **Status:** verified (static, Windows); Linux in #1356.

### Coop host swap (#431)

Can two players on the client swap who hosts so that the result is exactly a session the other
player created from the stock main menu? Yes: the swap is only the stock leave, create, invite, join
and start steps, in the order a stock player takes them, and the client adds no signature, offset,
slot or export for it (`src/features/coop/host_swap.*`).

Binaries: `client.dll` as in the table above, and `matchmaking.dll` as in #399 (SHA-256
`3173517b0fe3055b44ba5d1ca4ecd69ebec1f073bf918d3c615bac625c7a280e`). Copies in
`research/rea/bin431/`; only the copies were opened, in REA (Ghidra). Evidence bundles:
`research/rea/coop_host_swap_431_client.evidence.json` and
`research/rea/coop_host_swap_431_matchmaking.evidence.json`.

**The stock "play with a friend" create** (`client.dll` `0x1030e1f0`):
- The online branch builds the key-values text at `0x107dbf70` (referenced at `0x1030e35e`):
  `system { network LIVE access private } game { mode coop map default } options { action create }`.
- It sets `game/mode` to the mode it was given. For `coop_challenge` (and `coop_community`) it
  sets `game/map` to the chosen map; otherwise the map stays `default`, which the title code
  turns into the hub or the Calibration Course from the creating player's own progress
  ([coop_lobby.md](coop_lobby.md)). A ConVar the code reads at `0x10a184c4` can override the
  map; it is empty in a normal game and the client never sets it.
- It then calls `IMatchFramework` slot 15 (`+0x3c`, `CreateSession`), the same slot
  `MatchLobby::host` calls with the same text (`frontend/match_lobby.cpp`, `session_text`).
- Its callers are the main menu's and the coop screens' handlers (`0x1031e63f`, `0x10352827`,
  `0x10364da0`, `0x10371f13`, `0x10371f47`, `0x10374550`, `0x1037b889`, `0x10385c29`,
  `0x10385e55`). Quickmatch uses `access public` and `action quickmatch` instead; the swap never
  does.
- **Evidence:** `ev_e332bb27e705` (the function), `ev_8b2f036244d8` (the strings),
  `ev_50afbf64a23d` and `ev_01f48db36004` (references and callers).

**The stock Exit to menu** (`client.dll` `0x1033ec90`):
- The in-game menu's "ExitToMainMenu" (string `0x107ef6bc`, used at `0x1034083a`) asks
  `#L4D360UI_LeaveMultiplayerConf`; its yes callback `0x1033eee0` calls `0x1033ec90`.
- `0x1033ec90` logs "Exit Game", hides the game UI, and when framework slot 12 (`+0x30`,
  `GetMatchSession`) has a session calls framework slot 18 (`+0x48`, `CloseSession`); with no
  session it runs `disconnect`. Then it shows the game UI again.
- So the stock leave is `CloseSession`, which `MatchLobby::leave` calls.
- **Evidence:** `ev_799189fea2e2` (`0x1033ec90`), `ev_f8a748d95000` (the menu command),
  `ev_c3b18987c897` (the callback).

**What closing a session does** (`matchmaking.dll`):
- The guest's `CMatchSessionOnlineClient` destructor (`0x1001a340`) runs `disconnect` while in
  the game (state 3 or 4), destroys its Steam lobby and logs "Destroying
  CMatchSessionOnlineClient". The error path `0x10019510` (from `0x10019a30`) does the same.
- The host's `CMatchSessionOnlineHost` destructor (`0x100152e0`), in the game with
  `server/server` "listen", fires `server_pre_shutdown` and runs `disconnect`, which shuts the
  listen server down, then logs "Destroying CMatchSessionOnlineHost".
- The `disconnect` string (`0x10042ce8`) is referenced only from these session paths
  (`0x1000c293`, `0x100148b6`, `0x10015384`, `0x10015d4a`, `0x10016295`, `0x100165c0`,
  `0x1001952a`, `0x1001a38b`).
- **Evidence:** `ev_af6af366128a`, `ev_14138788657f`, `ev_2d869976ae45`, `ev_b1f89eb81298`.
- **In play neither player left its server (#800).** The cause was the engine's command
  buffer, not the session: the guest's `go` arrives as `p2sr_coop_sync swap_host ...`, a command
  the host's server sent, and the swap ran its leave from inside that command.
  - `engine.dll` wraps every command a server sends between two execution markers. The
    dispatcher `Cmd_ExecuteCommand` (`0x10158fd0`) hands a marker to `HandleExecutionMarker`
    (`0x10158c40`). Marker `a` raises a counter (`0x106745c8`) and `b` lowers it.
  - While the counter is above 0 in a game that isn't single player, the dispatcher refuses
    any command without `FCVAR_SERVER_CAN_EXECUTE` with the warning `FCVAR_SERVER_CAN_EXECUTE
    prevented server running command: %s`.
  - A `disconnect` the guest queues while handling the line runs before marker `b`, inside that
    window, so it was refused. That is the warning the maintainer saw. Because the guest never
    left, the host never got to its own leave either.
  - **Fix:** `HostSwap::receive` only stores a host line, and `HostSwap::frame` acts on it at the
    guest's next frame, outside any server command.
  - Both sides now leave their server and then their session (`HostSwap::leave`): `disconnect`
    first (`m_disconnect`), and `CloseSession` once the engine reports the player off the server,
    or after `off_server_seconds`. Closing the session first takes down its Steam connection
    before the disconnect can go out. That covers the guest in `start_hosting` and the former
    host in `start_joining`.
  - The host's own server doesn't make the host leave either: when a client drops,
    `CPortalMPGameRules` (`server.dll` `0x10350a70`, string `Client disconnected and we're left
    with no partner!`) sends the remaining player `disconnect "Partner disconnected"`, and that
    command is refused with the same warning. So the former host runs `disconnect` itself, and so does every
    other host who is left ("A partner who is gone", below).
  - Seen in a two-account run (Windows host, Linux guest in WSL, 2026-12-06): the guest left
    its server and session by itself, and its console showed no refused command. The host's
    server only dropped the guest when it timed out (`Dropped Ballbot from server (Ballbot
    timed out)`), so the host called the swap off after `leave_seconds`.
  - Two Windows machines show the same (maintainer, 2026-12-06): the guest leaves, the former
    host stays in its lobby until its player quits by hand. So the host no longer waits for its
    server to drop the guest: it leaves `handover_seconds` after `go` in any case
    (`HostSwap::step_handing_over`). If `go` never reached the guest, the host's server going
    down takes the guest out of the map; a guest still in `agreed` that loses its server waits
    for the former host's fallback invite (`HostSwap::follow_link`) instead of calling the swap
    off.
  - **Evidence:** the dispatcher and marker handler in the Ghidra decompile of `engine.dll`
    (`cmd.cpp` strings `Invalid execution marker code.` and `WARNING: INVALID EXECUTION
    MARKER.`); the warning is the one in "Commands a server sends to a client" above
    (`ev_cb39d8b5883b`).
  - **Confidence:** observed (static, Windows), and matches the maintainer's console output.
    **Status:** verified (static); the two-account swap test is in the PR.

**What the new host's session carries.** `0x10003750` finds this machine's player in the
session settings and sets its `game/mp_coop_start` from that player's own title data, so a
session the former guest creates carries the former guest's progress, as any session it creates
from the menu does. Nothing of the former session (its id, its settings, its server) carries
over: the new session is created from the same text the stock menu builds. **Evidence:**
`ev_1083d89ec97b`.

**The join** is the stock invite path already in [coop_lobby.md](coop_lobby.md): the new host
calls Steam's `InviteUserToLobby` for the former host, the former host's game gets a
`LobbyInvite_t` (callback 503) and joins with the stock `joinsession` text (`JoinInviteSession`,
`0x100103f0`). The invite goes only to the partner whose Steam ID came over the handshake.

**What the client does** (`coop::HostSwap`):
1. Both players run the client with coop protocol 2 (`engine/bridge/coop_logic.h`), the coop link and
   the coop lobby are on, and the session is the game's own online session in campaign or
   challenge mode. Otherwise the pause menu doesn't offer it.
2. Both players press Swap host in the pause menu (or `p2sr_coop_swap_host`, #783): the first
   press asks, the other player's press accepts, and a press nobody answers lapses after 60 s
   (the lapsing side sends `decline`, which stays in the protocol). The host's half
   is a link line `swap_host <request> <h|g> <step> <steam id>`; the guest's is its
   `p2sr_coop_swap` userinfo setting with the same words between dots, which the host reads four
   times a second. The host posts its own value first, since the engine reads a guest's value
   only for a name the host has.
3. The host's agreement is `go`: its fullgame run ends as a reset (`fullgame::Timer::reset_run`);
   a CM attempt ends with the level, as for any disconnect.
4. The guest closes its session (the stock Exit to menu), creates a session as the stock menu
   does, on the map and in the mode they were playing (challenge mode or campaign), and invites
   the former host.
5. The host, once its guest left the server or after 2 s, closes its own session (its listen
   server shuts down) and joins the session the invite names.
6. When the former host's game says that it is ready (`Portal2::ClientReadyToStart`), the new
   host runs the session's own `Start`, as the lobby's button does. The map loads for both, and
   the swap is over.
7. From `go` until the map's load both players see only the loading screen for that map (#2000,
   `LoadingScreen::hold`). Its bar goes up with the steps, and the load goes on from there. The
   main menu, the lobby and the swap's messages stay away meanwhile. It hides the swap for at most
   30 s and never a fallback: then the lobby opens as after any other session.
8. Fallbacks, so neither player ends up without a host: before `go` the swap just stops (a
   decline, no answer, the link dropping). If the new session can't be created, the former host
   hosts again (the same text) and invites the former guest back, which waits for that invite. If
   no invite comes within 60 s, the former host hosts again and invites the partner.
- **Confidence:** observed (static) for the stock paths; the client's sequence is unit-tested
  over a fake link and session (`tests/test_coop_swap.cpp`, "coop swap ..."). **Status:** verified
  (static, Windows). The start behind the loading screen (#2000) hasn't run between two Steam
  accounts yet. Linux: the
  swap uses only framework slots 12, 15, 16 and 18, whose Linux values were verified in #219, and
  Steam's flat API exports, so no Linux-only value is added.

## Coop level timing (#395)

The two coop timing points the main game's rules use (#392): a level's time starts when the
load video's fade ends and the players get their screens back, and stops when the level-end
video starts. `src/engine/bridge/coop_bridge.cpp` (`install_coop_level_timing`) wraps two client
commands and watches one client cvar; `CoopLevelTracker` in `coop_logic.h` keeps each event to
once per level. Both events fire only in a coop session out of challenge mode
(`EngineBridge::coop_level_timed`).

Binaries: the `client.dll`, `server.dll` and `vstdlib.dll` rows above, copied to
`research/rea/bin395/`. Evidence bundles: `research/rea/coop_level_timing_vstdlib.evidence.json`
and `research/rea/coop_level_timing_client.evidence.json`. REA was again shared with other
agents (results for their targets came back on this session), so a few `client.dll` and
`server.dll` facts were read with a capstone disassembly of the copied files; those say
"(script)".

Linux (#423): read with IDA (idalib) on `client.so` and `libvstdlib.so` copied out of a native
Linux install under WSL (the copies in [console.md](console.md)'s and the frontend notes'
tables), neither with names for these functions. Then `tests/game/coop_level_timing.cfg` ran on
a hidden Linux copy (virtual X display, `-ip 127.0.0.1`, 2026-12-01) and passed: one
`event coop_level_resume map=mp_coop_doors tick=184` after the load, and one
`event coop_level_transition map=mp_coop_doors tick=194` for the transition video command.

### `playvideo_end_level_transition` (client command): `coop_level_transition`

- **Module:** `client.dll`. Registered in a static initializer at `0x106f7841`: name string
  `0x1078e284`, callback `0x101d4b30`, flags `0x10000000` (`FCVAR_SERVER_CAN_EXECUTE`), help
  "Plays a video fullscreen without ability to skip (unless dev 1) and fades in".
- **Function:** plays the level-end video. Its callback returns at once with fewer than two
  arguments or while a transition video is already playing.
- **Sent by:** `server.dll`'s entity input `PlayLevelTransitionMovie` (handler `0x101967e0`,
  data description `0x10749af4`, script) formats `"%s %s %f"` with this command name and sends
  it to every player `1..maxclients` through `VEngineServer022` slot 39 (`ClientCommand`, see
  [above](#vengineserver022-slots-39-and-55-clientcommand-getclientconvarvalue)).
- **Used by:** `CommandWrap m_transition_video` → `EngineBridge::transition_video_command`, which
  dispatches `coop_level_transition` before calling the game's callback.
- **Not every one is a level's end (#827):** in online coop, `CPortal_Player::Spawn` also sends
  it, with `coop_bluebot_load` or `coop_orangebot_load`, to a player who spawns while the
  partner isn't there yet: the host's waiting video and the guest's joining video, on every map
  load (see [The coop loading videos](#the-coop-loading-videos-823)). Those come before the
  level resumes, so `CoopLevelTracker::transition` counts a transition only after the resume.
  Seen with `scripts/coop_test.ps1` and `tests/game/coop_loading_videos_host.cfg` / `_guest.cfg`
  (2026-12-07): before the fix the waiting video fired the event at tick 195 and the resume
  came at tick 814, so the level's real end reported nothing; after it, host and guest each
  logged the resume and then one transition at the level's end (ticks 3022 and 3023).
  Splitscreen gets no waiting video (`tests/game/coop_level_timing.cfg` passes unchanged).
- **Signature:** none; found by name through `ICvar::FindCommandBase` (`CommandWrap`).
- **How found:** string search for the name, its one xref is the registration.
- **Evidence:** `ev_a60fe03c` (xref), `ev_b5f1ee0a` (`read_bytes` of the registration).
- **Confidence:** observed. **Status:** verified in game on Windows:
  `tests/game/coop_level_timing.cfg` runs the command on `mp_coop_doors` in splitscreen and the
  log shows `event coop_level_transition map=mp_coop_doors tick=206`.
- **Linux:** `client.so` registers it in the static initializer `0x6f8a10` (name `0x142b148`,
  callback `0xd89950`, flags `0x10000000`), next to the other `playvideo*` commands. Verified in
  game (above).
- **Risks:** a rename turns the event off; `p2sr_status` says "coop: the game's
  playvideo_end_level_transition wasn't found; coop_level_transition is off".

### `stop_transition_videos_fadeout` (client command)

- **Module:** `client.dll`. Registered at `0x106f7931`: name `0x1078e4a0`, callback
  `0x101d37a0`, flags `0x10000000`, help "Fades out all transition videos playing to the
  screen".
- **Sent by:** `server.dll`, `CPortal_Player` (vtable `0x10670b2c`, slot 518, function
  `0x1035ad80`, script) sends `"stop_transition_videos_fadeout %f"` to that player's own client
  only. It arrives on every level load, including the first one loaded with `map` / `ss_map`
  (seen in the game run below).
- **Used by:** `CommandWrap m_transition_fadeout` → `transition_fadeout_command`: it arms the tracker
  (`CoopLevelTracker::fadeout`) and calls the game's callback.
- **It can come after the respawn it announces.** The server respawns the player 4 to 12 ticks after it. The command is
  resent when its packet is lost and the respawn comes with the next snapshot, so at 150 ms and 3% loss the respawn came
  first in 4 of 8 of the guest's loads, and the level never resumed there. The client's own player tells the two apart:
  `m_lifeState` is 2 at the fadeout while the respawn is still to come, and 0 once it is there, which resumes the level at
  once. Seen on host and guest in `tests/game/coop_run_start.ps1 -Lag 150 -Loss 3`.
- **Evidence:** `ev_b2dd3bc0` (xref), `ev_484ce74e` (registration bytes).
- **Confidence:** observed. **Status:** verified in game on Windows (the resume below needs it).
- **Linux:** registered in the same initializer `0x6f8a10` (name `0x142b308`, callback
  `0xd87090`, flags `0x10000000`). Verified in game (the resume fired).

### `ss_force_primary_fullscreen` (client cvar): `coop_level_resume`

- **Module:** `client.dll`. ConVar object `0x109f50e8`, registered at `0x106f73d0` (script):
  name `0x1078c178`, default `"0"`, flags 0, help "If enabled, all splitscreen users will only
  see the first user's screen full screen", own change callback `0x101cdd90`. Its vtables are
  `0x108a98b4` and, at `+0x18`, the `IConVar` one `0x108a9890`.
- **Function:** while the load video plays the screens are forced to the first player's;
  each spawn of the local player (`m_iSpawnInterpCounter` changed, inferred: `+0x22b1` against its copy at `+0x22b0`)
  `C_Portal_Player`'s function `0x1027db70` (from `portal\c_portal_player.cpp`) puts the local
  client's command line `ss_force_primary_fullscreen 0` (`0x107bc304`) through the engine
  client's `ClientCmd` (vtable `+0x1c`), or `... 1` (`0x107bc324`) on `mp_coop_credits` only.
  Its one caller is `0x1027f958` in `0x1027f8d0`, slot 5 of `C_Portal_Player`'s secondary
  vtable `0x107bcd84` (a data-update handler, inferred). So each client sets it itself, on a
  guest too.
- **Used by:** `EngineBridge::transition_variable_changed`, a global change callback; it matches the
  variable by its `IConVar` address (`ConVar::of`, 24 bytes into the ConVar from
  `ICvar::FindVar`) and fires `coop_level_resume` the first time it reads 0 after the
  fadeout in this level.
- **Why every set is seen:** `client.dll`'s `ConVar::InternalSetValue(const char*)`
  (`0x10632490`) doesn't return early on an unchanged value, and `ChangeStringValue`
  (`0x10632ac0`) calls the variable's own callbacks and then `g_pCVar` slot 21 every time
  (`ev_a0bf38eb`). The cvar's default is already 0, so a callback that waited for a change
  would miss it.
- **Evidence:** `ev_a2efbf7c` (string xref), `ev_a79a1765` (pseudocode of `0x1027db70`),
  `ev_a0bf38eb` (`ChangeStringValue` assembly), `ev_6107e7ff` (`0x1027d320`, the same function in build 27196539, called
  at `0x1027f108`; the compare before that call was read with capstone).
- **Confidence:** observed. **Status:** verified in game on Windows: the log shows both
  splitscreen players' `player_spawn` at tick 197 and then
  `event coop_level_resume map=mp_coop_doors tick=199`, once.
- **Linux:** the ConVar `0x198fec0`, registered at `0x6f8498` (name `0x142650b`, flags 0, own
  change callback `0xd7fca0`) through the constructor `0xdc4290`, which sets the vtable
  `0x143156c` and, at `+24`, the `IConVar` one `0x14315dc`: the same place `ConVar::of` uses. The string
  setter (vtable slot 19, `0xdc3420`) doesn't return early on an unchanged value and always calls
  slot 24 (`0xdc22d0`, the change step). That calls the variable's own callbacks with `this + 24`
  and then `g_pCVar` `+84` (slot 21) with the ConVar, the old string and the old float, every
  time. Verified in game (the resume above).
- **Risks:** missing cvar or fadeout command: the resume stays off and `p2sr_status` says
  "coop: the game's stop_transition_videos_fadeout or ss_force_primary_fullscreen wasn't
  found; coop_level_resume is off".

### `ICvar` slots 19 and 20 (`InstallGlobalChangeCallback`, `RemoveGlobalChangeCallback`)

- **Module:** `vstdlib.dll`, `CCvar`'s vtable `0x1002378c` (RTTI locator `0x1002b968`).
- **Function:** slot 19 (`0x10005db0`) appends the callback to a vector at `this+4`; slot 20
  (`0x10005760`) finds and removes it (helper `0x10003a20`); slot 21 (`0x100025d0`,
  `CallGlobalChangeCallbacks`) calls each one as cdecl with the variable's `IConVar` (ConVar
  `+0x18`), the old string and the old float (`add esp, 0xc` after the call).
- **Used by:** `sdk::ICvar::InstallGlobalChangeCallback` / `RemoveGlobalChangeCallback`
  (`src/source_sdk/vstdlib/cvar.h`), `change_callback_fn_t`, `ConVar::of` (24 bytes, `sizeof( ConCommandBase )`).
- **Evidence:** `ev_036d7fe5` (slot 19), `ev_6ec9b41f` (slot 20), `ev_682d4af7` (remove
  helper), `ev_58928c62` and `ev_12b2de5a` (slot 21 pseudocode and assembly), `ev_db1e75de`
  (vtable bytes).
- **Confidence:** observed. **Status:** verified in game on Windows (the resume fires, and the
  game quits cleanly after `remove_hooks`).
- **Linux:** the same slots (#423). `CCvar`'s vtable `_ZTV5CCvar` (`0x45768`, entries from
  `0x45770`):
  - slot 19 (`0x13130`) appends the callback to the vector at `this+4` (count at `this+16`);
  - slot 20 (`0x11b00`) finds it there and removes it;
  - slot 21 (`0x11950`) calls each one with the variable `+ 24` (0 for a null variable), the
    old string and the old float.

  Verified in game (the resume above).
- **Risks:** a reordered `ICvar`; all other cvar slots would move with it.

### What a guest sees, the first level, and restarts

- **Guest:** both commands are sent by the server to each client and run there because of
  `FCVAR_SERVER_CAN_EXECUTE`, and the guest's own `C_Portal_Player` sets the cvar, so both
  events are available on a guest of a stock host (not `server_only`). Inferred from the
  static facts; not seen on a real online guest (one human check is asked on #395).
- **Splitscreen:** the server sends the video command to both players' clients, which share
  one `client.dll`, so it can run twice; the tracker fires once per level.
- **First level:** the fadeout arrives on a fresh `ss_map` load too, so the first level starts
  like any other (game run above).
- **Restart / a level that ends without the video:** `level_end` (`LevelShutdown`) clears the
  tracker, so the reloaded level gets its own resume. A level left without the end video has no
  `coop_level_transition`; consumers (#396) treat `level_end` without one as the stop.

---

## The coop loading videos (#823)

The bink movies the stock game plays over a coop load: while the host waits for its partner, while
a guest joins, and at a level's end while the next map loads. The client's loading screen covers
the load, so `EngineBridge::transition_video_command` (the `playvideo_end_level_transition` wrap
from [Coop level timing](#coop-level-timing-395)) returns without calling the game's callback when
the video is one of the four in `coop_loading_videos` (`src/engine/bridge/coop_logic.h`) and logs
`[p2sr] coop: kept the loading video <name> off`. Any other video goes to the game as before.

- **Signature:** none. The command is the one already found by name through
  `ICvar::FindCommandBase`; nothing new is scanned, on either OS.
- **Where the videos come from** (read in the `p2decompiled` decompile of the shipped
  `server.dll` and `client.dll`, then checked in game):
  - `logic_playmovie`'s input `PlayLevelTransitionMovie` (`server.dll` `0x101967e0`, see above):
    every coop map's level end. The movie name comes from
    `scripts/vscripts/coop/mp_coop_movie_level_transition.nut`, which the map's
    `template_movie_level_transition` (a `point_template`) runs when it spawns the movie entity:
    `coop_bots_load`, `coop_bots_load_wave`, `coop_bluebot_load`, `coop_orangebot_load`, picked
    by branch and level. Some maps set `coop_bots_load` on the entity itself.
  - `CPortal_Player::Spawn` (`server.dll` `0x10364e20`) sends `coop_bluebot_load` or
    `coop_orangebot_load` to a player who spawns while the partner isn't there yet: the host's
    waiting video and the guest's joining video.
  - `CPortal_Player::ClientCommand` (`0x103667a0`), commands `pre_go_to_hub` and
    `pre_go_to_calibration`, sends
    `stopvideos` and then `coop_bots_load` / `coop_bots_load_wave` before the hub or calibration
    map loads.
- **The game's callback** (`client.dll` `playvideo_end_level_transition_f`, `0x101d4af0` in the
  decompile, the registered callback `0x101d4b30` jumps to it): returns while a transition
  video plays, otherwise builds `media/<name>.bik` and opens a looping transition video panel.
  Nothing else in it; in particular `ss_force_primary_fullscreen`, which
  `coop_level_resume` watches, is set by `C_Portal_Player` (above), not by the panel, so the
  level timing doesn't change when the panel never opens.
- **Status:** verified in game on Windows, 2026-12-07:
  - `tests/game/coop_loading_videos.cfg` (splitscreen host on `mp_coop_doors`): spawning the
    movie template logged `kept the loading video coop_bots_load off` for both players,
    `mp_coop_race_2` loaded behind the client's loading screen and `coop_level_resume` fired; an
    unknown video still reached the game (`Unable to play video: media/p2sr_no_such_video.bik`).
  - `scripts/coop_test.ps1` with `tests/game/coop_loading_videos_host.cfg` and `_guest.cfg` (two
    copies over loopback): the host kept `coop_bluebot_load` off while waiting and at the level's
    end, the guest kept `coop_orangebot_load` off while joining and `coop_bluebot_load` at the
    level's end, and both loaded `mp_coop_race_2` behind the client's loading screen.
- **Linux:** the same wrap and names; the `client.so` registration is in
  [Coop level timing](#coop-level-timing-395). In game (WSL, 2026-12-23),
  `tests/game/coop_loading_videos.cfg` kept `coop_bots_load` off both times and let the unknown video
  through.
- **Risks:** a new or renamed coop loading video plays again until it is added to the list.

## The AMC intro (#1474)

The cutscene (`media/coop_intro.bik`) that opens a coop campaign run on `mp_coop_start`. Runners
skip it with `stopvideos`; `EngineBridge::intro_video_command` (`src/engine/bridge/coop_bridge.cpp`) does
the same the moment it opens, live and in demo playback, and logs
`[p2sr] coop: stopped the intro video coop_intro`.

- **Signature:** none. Both commands are found by name through `ICvar::FindCommandBase`, on either
  OS: `playvideo_exitcommand_nointerrupt` is wrapped with `CommandWrap`, and `stopvideos` is
  called through its callback (`code_command`).
- **How the intro starts** (the map's entity lump, read with a BSP entity dump, and the shipped
  `scripts/vscripts/coop/mp_coop_start_connected.nut`):
  - a `logic_eventlistener` on `player_spawn_orange` runs `OrangeConnected()` on
    `script_dev_start`, which fires `@relay_start_both_connected` after 1 s, which fires
    `playmovie_connect_intro` (a `logic_playmovie`, `MovieFilename` `coop_intro`, `allowskip` 0)
    `PlayMovieForAllPlayers` after 1 more second. `OnPlaybackFinished` enables `teleport_start`,
    which puts both players in the level (the fullgame timer's coop start rule).
  - At `developer` 1 or more the script skips the intro (a test runs at `developer 0`).
  - The intro starts about 2 s after the second player spawns, so a `stopvideos` at coop spawn
    would come too early. That is why the community srconfigs run theirs on every coop spawn but
    this map's.
  - `coop_intro` is in no other map of the base game or its DLC folders.
- **Server** (`server.dll`, REA/Ghidra, SHA-256 `012cfbc8…266c84ad`): `PlayMovieForAllPlayers`
  (`0x10196960`) formats `"%s %s end_movie %s\n"` with `playvideo_exitcommand_nointerrupt` (or
  `playvideo_exitcommand` when `allowskip` is set), the movie name and the entity's name, and
  sends it to each player through `VEngineServer` slot 39 (`ClientCommand`, vtable `+0x9c`). `PlayMovie` (`0x101968e0`)
  sends the same line to the local client only. So the client runs
  `playvideo_exitcommand_nointerrupt coop_intro end_movie playmovie_connect_intro`, and a demo
  records it as one of its commands.
- **Client** (`client.dll`, REA/Ghidra, SHA-256 `64350581…7d8a8f`): `stopvideos` is registered
  with flags 0 (its static initializer at `0x106f7360` passes callback `0x101d3050`); the callback reads no arguments and stops
  every open video panel, whose exit command then tells the server, which fires
  `__MovieFinished`. Because its flags lack `FCVAR_SERVER_CAN_EXECUTE`, a `stopvideos` queued
  with `ClientCmd_Unrestricted` from inside the server's command is refused ("FCVAR_SERVER_CAN_EXECUTE
  prevented server running command: stopvideos", seen in game), so the wrap calls the callback
  directly after the game's own `playvideo_exitcommand_nointerrupt` callback returns.
- **Demo playback:** the recorded command reaches the same wrap only when the demo command block
  lets it through; by default (#719) it is blocked with every other demo command
  (`demo: blocked its command "playvideo_exitcommand_nointerrupt coop_intro ..."`), so the intro
  never plays back.
- **Status:** verified in game on Windows, 2026-12-19, with `tests/game/coop_amc_intro.cfg`
  (split screen host, `developer 0`): both live starts logged the stopped line in the tick of
  `PlayMovieForAllPlayers`, then `__MovieFinished` and `teleport_start` `Enable` 11 to 15 ticks
  later; playback with `demo_commands_block = off` logged the stopped line for the demo's two
  copies of the command, and with the default block logged the command as blocked. The game also
  prints `Unknown command: end_movie` after the stop (inferred: the panel's exit command run on the
  client); the server still gets the finish. Online coop wasn't run: a guest receives the same command from its host
  and runs the same wrap.
- **Linux:** the same names and the same wrap; nothing OS specific. In game (WSL, 2026-12-23),
  `tests/game/coop_amc_intro.cfg` stopped the intro at both starts and the map went on.
- **Risks:** a runner who wants to watch the intro can't; there is no setting for it.

## Connection quality (#612)

The HUD's **Coop connection** reads what the engine's own net channel measures. Nothing is sent for it.

- **Module:** `engine.dll`, `engine.so`. The slots are the same on both OSes, as none of these
  interfaces has a virtual destructor.

  | Call | Slot | Windows | Linux |
  |---|---|---|---|
  | `VEngineClient015` `GetNetChannelInfo( )`: the client's channel to the server | 74 | `0x1007aa30` | `0x38aba0` |
  | `VEngineServer022` `GetPlayerNetInfo( client )`: the server's channel to a client | 21 | `0x10140900` | `0x5860c0` |
  | `INetChannelInfo` `GetAvgLatency( flow )`, seconds | 10 | `0x101b73d0` | `0x4d9b70` |
  | `INetChannelInfo` `GetAvgLoss( flow )`, 0 to 1 | 11 | `0x101b73f0` | `0x4d9b90` |
  | `INetChannelInfo` `GetAvgChoke( flow )`, 0 to 1 | 12 | `0x101b73b0` | `0x4d9b50` |

- **How found:** both client calls return the channel at `+0x10` of the client state. The server call
  checks `1..max clients` and returns the client's channel (`+0xe0`). `CNetChan`'s vtable, from its type
  information, is `0x1038d95c` on Windows and `0x7a7a3c` on Linux; the three methods read one
  float each from the flow's block (`0x1e2c` bytes a flow).
- **Which flow:** as the game's own net graph does (`client.dll` `0x101d0280`): latency from the
  outgoing flow (0), loss and choke from the incoming one (1). A host reads its guest's choke from
  its own outgoing flow, as that is where the server holds updates back.
- **Used by:** `EngineBridge::coop_connection`, `read_coop_connection`.
- **Status:** verified static on both OSes. In a hidden split screen run on Windows
  (2026-12-03) both calls returned a channel, and it read ping, loss and choke 0, as a loopback
  does. Unverified between two machines. `p2sr_debug_coop` prints the numbers.

## Connection warning (#2152)

The two red lines at the top right, "WARNING:  Connection Problem" and "Auto-disconnect in %.1f seconds". The HUD's
top right corner moves down while they show.

- **Module:** `engine.dll`. No signature and no hook: one more slot of the net channel's vtable.

  | What | Windows |
  |---|---|
  | The client's send step, which writes the lines | `0x100988b0` |
  | `Con_NXPrintf`, a line at a row of the screen, for a time | `0x100c0ce0` |
  | The console panel's painting of those lines | `0x100bf930`, called by `0x100c0180` |
  | `INetChannelInfo` `IsTimingOut( )`, slot 7 | `0x101b7300` |

- **When:** at each packet the client sends, once it is fully connected, outside a demo, and while `IsTimingOut` of
  its own channel to the server is true. That compares the time of the last packet received (`+0xa4`) plus a fixed
  4 seconds with the engine's time, and is false for a channel whose timeout (`+0x420c`) is -1. Each write lasts one
  second, so the lines stay up to a second after packets arrive again.
- **Who sees it:** the side whose own client hears nothing from the server. A host's client is in the server's
  process and always hears it, so in a real game only the guest gets the warning. The host's channel to its guest isn't
  asked.
- **Where:** rows 2 and 3 of the lines `Con_NPrintf` writes: right-aligned 10 pixels from the edge, row `n` at
  `20 + n * ( tall + 1 )` pixels, `tall` being that of `DefaultFixedDropShadow`, the text in `DefaultSmallDropShadow`
  (Tahoma, 13 pixels). Neither font grows with the screen. In game a row is 18 pixels, so the lines end 88 below the top.
- **How found:** the two strings, their one reference each, and the vtable's slot 7 (`0x1c`) the function calls first.
  The vtable is `0x1038da6c`, as in [coop_spawn.md](coop_spawn.md). Confidence: high.
- **Used by:** `EngineBridge::connection_warning`, asked four times a second in an online coop session only.
- **Status:** Windows, REA (Ghidra 12.2, 2026-12-28) and two hidden games with `net_fakeloss 100`
  (`tests/game/coop_connection_warning_host.cfg`; its host reaches its own server through the sockets, which is the only
  reason it warns there too).
- **Linux:** unverified: needs the Linux binaries. The slot is inferred: `INetChannelInfo` has no destructor, and its
  slots 10 to 12 are the same on both. The game's scheme gives the Linux font 14 or 11 pixels, so the lines should end
  no lower. To confirm: slot 7 of `CNetChan`'s vtable (`0x7a7de8`) compares the last packet's time plus 4 seconds.

---

## Coop workshop maps (#1909)

**What makes a map coop.** When a map starts, `server.dll` sets the number of players
(`members/numSlots`) by the map's name: two for `mp_coop_...`, one for anything else, unless
`cm_is_current_community_map_coop` is 1. The game rules ask the same variable. So `ss_map
workshop/<number>/<file>` alone starts a coop map as a single player game (`mode SP`), and its
server turns the player away with `#Valve_Reject_Server_Full`.
- The stock client sets the variable from the map's Workshop tags before it starts one, and
  resets it, with `cm_current_community_map`, once no map runs. It is `FCVAR_HIDDEN` and
  `FCVAR_REPLICATED`, with one instance in each of the two modules.
- **What the client does:** `LoadingScreen::tell_coop_map` writes the numbers of it as a load of its
  own server starts, 1 for a workshop map known to be for two, and 0 with the next other map.
- **Where (Linux, Dec 2026):** `server.so` `0x8074a0` (the slots), `0x55b780` (the game rules),
  `0x3ac2a0` (the variable); `client.so` `0x8781e0`, `0xc3e700` and `0xc40290` (the reset).
- **How found:** the strings `mp_coop_`, `Adjusting game players` and the variable's name, and
  their references. Confidence: high.
- **Checked in game (Windows):** `tests/game/workshop_own_map.ps1`: such a map in the client's
  folder loads in split screen and restarts. `tests/game/coop_workshop_host.cfg`: a real guest is let in, and has 1 too.

**A guest gets the text.** `prepare_level` also sets the variable through the console, because the server sends its
guests the text of a replicated variable, which writing the numbers leaves at 0.

### The lobby of a coop workshop map (`coop_community`)

Checked in IDA on `matchmaking.so` and `client.so` (Dec 2026), and `client.dll` where given. Not seen with two accounts yet.

- **Private:** a session's Steam lobby type comes from `system/access` and `system/lock` alone (`matchmaking.so`
  `0x52f90`); `game/mode` plays no part. `access private` stays private, and only quick match, which the client never
  uses, makes a session findable.
- **Commands:** `run` is `all`, `host`, `clients` or `xuid` (`0x534d0`). A command that is received, or run here, comes
  back as the event `Command::<name>` (`0x41610`). Numbers may be text: the game reads them with `sscanf` and `strtod`.
- **What a stock host and its guest say** (`client.so` `0xbe0610`), and what `match_lobby_workshop.cpp` sends:
  1. the guest: `CommunityCoopPartnerHistoryInfo` for each map it played, then
     `CommunityCoopPartnerHistoryInfoComplete { run host }`. A guest with the client sends only the second;
  2. the host: `CommunityCoopStart { mode coop }` and `CommunityCoopStartDownloadingMap { PublishedFileID FileHandle
     PreviewFileHandle }`, with the numbers from the map's page;
  3. both: `Portal2::ClientWorkshopDownloadProgress { run all; clxuid; workshop_map_progress }`, from 0 to 1. It is kept in
     the player's part of the session (`matchmaking.so` `0x22780`), so the last map's 1 has to be set back to 0;
  4. the guest, once the lowest of the two is exactly 1: `Portal2::ClientReadyToStart { run host; clxuid; clflags }`.
     A stock host changes to the map on it, so the guest waits for the host's 1 too.
- **The file's name:** a stock guest saves the map under its name on Steam, with spaces as `_`. Under any other name it
  can't load the host's map: `LobbyWorkshop` compares them before the start and says so.

#### `C_CommunityCoopManager::Update`

- **Module:** `client.dll` (Windows), `client.so` (Linux)
- **Function:** goes through the steps above each frame. State (`+52`): 0 idle, 1 waits for the download, 2 for the votes,
  3 starts the level, 5 waits for the file's details, 6 sends the history. It downloads without a press, and waits for ever
  while `ugc_download_guard` holds the downloads.
- **Used by:** `src/frontend/community_coop_hold.cpp`: while the lobby is on, the function doesn't run and the state goes back
  to 0. The client's lobby does the steps itself.
- **Prototype:** `void( float frame_time )`, `__thiscall` on Windows
- **Signature (Windows):** `55 8B EC 51 56 8B F1 E8 ? ? ? ? 8B 80 ? ? ? ? 83 F8 03` (`0x103caee0`)
- **Signature (Linux):** `55 89 E5 57 56 53 83 EC 1C 8B 5D 08 E8 ? ? ? ? 8B 80 ? ? ? ? 83 E0 FD 83 F8 01` (`0xbe0380`)
- **How found:** the strings `[CCommunityCoop] Sending Client History` and `CCM_WAITING_FOR_FILE_INFO - Failed`.
- **Confidence:** high. **Risks:** a missing function takes the workshop maps out of the lobby, and Play starts them in split
  screen.

### The end of a coop workshop map

- **What the map does** (seen in split screen and with a real guest on the puzzle maker map `1767141050`): with both
  players at the exit, `coopman_exit_level` triggers `@relay_pti_level_end`, and `@vote` runs `callvote( )`. Once they are
  sucked in, `rl_start_exit_finished` starts the transition video (`playvideo_end_level_transition`, on both players: our
  `coop_level_transition`), and its `client_command` runs `cc_playnextcoopmap`, which this build of the game doesn't
  have ("Unknown command"). So without the match session's own manager nothing leads on.
- **Only the host sees it:** entity inputs run on the server. `WorkshopRun` finds the end there, and the host's client
  sends `p2sr_coop_sync workshop end <ticks> <reasons> <shown> <goes on>`: the attempt's time, what kept it from counting
  (bits of `run_mode::reason_t`), whether the panel opens, and whether there is still a picture to go on with. Both
  players store that time, each as their own PB, and each one's demo ends there.
- **The time** begins at `coop_level_resume`, when both players are in, and is the host's.
- **Next map:** `workshop has <number>` asks whether the guest has the map; it answers
  `cmd p2sr_coop_ask workshop has <number> <0 or 1>`. The host's Next map works only after a 1, and is a `changelevel`.
- **The guest acts in its next frame,** not inside the host's line: a command that runs there is refused
  ("FCVAR_SERVER_CAN_EXECUTE prevented server running command"), and so were its panel's pause and its answer.
- **A partner on the stock game** is sent neither. The rating window of its own game comes from
  `Command::ActivateRateMapUI` (read in `client.so` `0x00BE0610`, not tried: it needs two accounts).
- **Tests:** `tests/game/workshop_finish_coop.cfg` (split screen) and the pair `coop_workshop_end_host.cfg` and
  `coop_workshop_end_guest.cfg`: the same time and panel for both, Restart by the guest, the next map for both.

## Solo Co-op's robot switch (#401)

### `in_forceuser` (client cvar)

- **Module:** `client.dll` (Windows), `client.so` (Linux)
- **Function:** the ConVar that sends the keyboard and mouse to one splitscreen player
  ("Force user input to this split screen player."): 0 the first (blue), 1 the second (orange).
  srconfigs' `swapsplit` uses it the same way, after `-forward; -back; ...` so nothing stays held.
- **Registration:**
  - Windows: `0x106f2410` registers it: `push "Force user input..."; push 0x4002; push "0";
    push "in_forceuser"; mov ecx, 0x109e81d0; call` (the ConVar constructor).
  - Linux: the static initializer `0x6eb720` registers it at `0x6eba87`, with the arguments on
    the stack: the ConVar `0x196e9e0`, the name `0x12c4ec9`, the default `"0"`, the flags
    `0x4002` and the help text `0x12c5394`.
  - On both, flags `0x4002` are `FCVAR_CHEAT | FCVAR_DEVELOPMENTONLY`.
- **Used by:**
  - `src/engine/bridge/bridge_install.cpp` clears `FCVAR_DEVELOPMENTONLY`, so the console reaches the
    ConVar; `remove( )` restores it.
  - `src/features/coop/robot_switch.cpp` runs `in_forceuser <0|1>` through the console.
  - `EngineBridge::controlled_slot` reads it: the active splitscreen slot stays 0 between frames,
    whoever is controlled.
  - It stays a cheat: the console takes it only with `sv_cheats` on, so the key turns `sv_cheats`
    on (Solo Co-op's rules allow it, the maintainer's answer on #401), and the run badge doesn't
    count it during a Solo Co-op run (`RunMode::set_cheats_source`).
- **Held keys:** a robot without the controls ignores the keys it holds, but they stay down in its slot, through a
  level's load and a savestate's too, and it walks off once it gets the controls back. So the client lets go of them
  before a switch and before a level starts again (`RobotSwitch::level_restarts`); observed in hidden runs, Windows.
- **Signature:** n/a (a ConVar by name).
- **How found:** the name string's references in each module; the registration is the one in a
  static initializer, read with IDA (idalib) on the copies in this file's table and
  [coop_hud.md](coop_hud.md)'s.
- **Confidence:** `observed` (the flags and default); the effect is checked in game
  (`tests/game/solo_coop.cfg`).
- **Risks:** an update that changes the flags. A cheat flag the client doesn't expect only makes
  the console refuse the command, and the key says so.

### `cmd1` (engine command): the server's `script` while the second player has the controls (#1009)

- **Module:** `engine.dll` (Windows).
- **Function:** the `cmd1`..`cmd4` console commands (help text "sets userinfo string for split
  screen player in slot N", which undersells them). `cmd1` is registered in a static initializer
  at `0x10334827` (`push 0; push 0x40000000; push <help>; push 0x10167e40; push "cmd1"`), callback
  `0x10167e40`: with fewer than one split-screen slot it only prints `ignore: 0 '<text>'` as a
  developer message; otherwise it adds the rest of the line (`ArgS`) to slot 0's command buffer
  (`FUN_10158a40( 0, text, 0 )`).
- **Why:** with the controls on the second robot (`in_forceuser 1`, the partner playing blue),
  console lines run as split-screen player 2, and the server's `script` does nothing for them: no
  output, no error. The recorded partner's VScript lines (its outcomes' relays and fallbacks,
  portals moved with `NewLocation`, ping points) went nowhere whenever the partner played blue.
  `cmd1 script ...` runs them as player 1, the listen server's host, with either robot in control.
- **Used by:** every `script` line of `src/features/recorded_partner/` (`outcomes.cpp`,
  `replay.cpp`), and `tests/game/partner_full_runs.ps1`'s portal list.
- **Signature:** n/a (a command by name).
- **How found:** the strings `cmd1`..`cmd4` in `engine.dll` (copy of build 431), the help
  string's one reference (`ev_18ff5f03`), the bytes there (`ev_0c762f8f`) and the callback's
  pseudocode (`ev_10001782`), in REA.
- **Evidence in game:** Doors with the partner blue (`tests/game/partner_full_runs.ps1 -Maps
  mp_coop_doors -Sides blue -Debug`): before, neither the driven orange's `NewLocation` (no
  `entity_input ... class=prop_portal`) nor the end's `prop_portal` list printed anything, and the
  partner waited at 547 to the end; with `cmd1`, `entity_input target= class=prop_portal
  input=NewLocation parameter=-10242.619 -544.031 56.029 0.000 270.000 0.000` came, the list
  printed four `prop_portal`s and the run finished.
- **Confidence:** observed. **Status:** verified in game (Windows). Linux: `engine.so`
  registers `cmd1` to `cmd4` the same way (`0x259ee0`, IDA), and `cmd1`'s callback (`0x406110`)
  hands the rest of the line to slot 0.
- **Risks:** none known; a game without split-screen slots ignores the line, and the partner
  is only ever in a split-screen game.

## Real coop between two copies on one computer (#782)

How `scripts/coop_test.ps1` ([testing-coop.md](../testing-coop.md)) gets a guest copy into a host
copy's listen server over loopback. The client adds no signature, offset or slot for it: the test
scripts only set stock cvars. Module: `engine.dll` (SHA-256 `49ac3268…f6df`, the table above),
opened as a copy in IDA; nothing was written to the game folder.

**Why a plain `connect 127.0.0.1:<port>` gets no answer.**
- With `net_showudp_oob 1` the guest's console shows its connect going out
  (`UDP -> 127.0.0.1:27215: sz=23 OOB '0x71'`) and coming straight back to itself
  (`UDP <- loopback: sz=23 OOB '0x71'`); the host's console shows nothing. The engine hands a
  packet for a local address to its own loopback queue, so the guest's own server gets it.
- The cvar `net_usesocketsforloopback` (string at `0x1038f8f4`, help text: use the network
  sockets even for the listen server's own player) turns that off. With it at 1 on both copies
  the connect reaches the host's socket, the host answers the challenge, and the guest joins
  (`players : 2 humans` in `status` on both sides).
- **The host's connectionless packet handler** (`0x10147650`, in the three server vtables at
  `0x10376fa0`, `0x1037aad0`, `0x10386018`; its first act is the rate limiter `0x10130890`, "Traffic
  from %s was blocked for exceeding rate limits") drops packets other than type 0 only when the
  server isn't active (vtable `+0x54`, `0x100024c0`: `m_State >= 2`) or `singlestep` is on
  (`0x10194350`). A host in a map is active, so it isn't what blocked the connect; the packets
  just never reached it.
- `sv_allow_lobby_connect_only 0` on the host: a server started with `map` takes players only from
  a matchmaking lobby otherwise.
- **Identity:** both copies run on one Steam account. On an internet server the host turns the
  guest away (`RejectConnection: 127.0.0.1:27006 - STEAM validation rejected`); with `sv_lan 1`
  ("no heartbeat, no authentication") the guest joins unauthenticated (`status` shows it as
  `STEAM_1:0:0`, the server `insecure`).
- **Evidence:** the consoles of both copies with `net_showudp_oob 1` and `net_showudp 1`
  (#782's runs); IDA decompilation of `0x10147650`, `0x10130890`, `0x10194350` and the vtable
  slots. **Confidence:** observed (runtime, Windows). **Status:** verified on Windows; Linux not
  tried.

## A recorded partner's timing, pings and taunts (#848)

What [docs/recorded_partner.md](../recorded_partner.md) relies on. Nothing here is a signature,
offset or slot.

### A coop demo's commands are on the server's clock

- **Files:** coop board demos read out of the board archive (read only), with a script that walks
  the demo frames: the first net message of each packet (`NET_Tick`, type 4: 6 bits, then a 32-bit
  tick) and each `dem_usercmd`'s `tick_count` (docs/re/demo_playback.md, "A demo's user
  commands"). 27 demos: the three of one Catapults run and 24 at random over 13 coop chambers.
- **The host's demo:** a packet every tick, and every command's `tick_count` equals the last
  packet's `NET_Tick` (median and 10th to 90th percentile 0). The first packet's server tick is
  102 to 107.
- **The guest's demo:** a packet every 3 or 4 ticks; the commands' `tick_count` runs 0 to 5 ticks
  ahead of the last packet's `NET_Tick` (median 1 or 2). The first packet's server tick is 271 to
  373: the guest joins after the load.
- **Within a run (#852):** over the last 600 ticks of 30 more random coop demos, a command's
  `tick_count` less its demo tick stays within 2 ticks in 29 of them (20 in one). The demo's last
  packet's `NET_Tick` less its demo tick is 1 or 2 more than that.
- **So:** a recorded command can be placed on the run's server clock by its own `tick_count`,
  without the demo's own ticks, whose difference to the server's changes while the game waits
  for the start ("Switching sides" in demo_playback.md).
- **Used by:** `recorded_partner::to_run_clock` (#852): commands by their `tick_count`,
  positions by the `tick_count` of the command before their packet (`demo_moment_t::
  m_command_tick`); `run_start_tick` from the last packet's `NET_Tick`.
- **Confidence:** observed (files). **Status:** the demos above; in game on Windows,
  `tests/game/recorded_partner.cfg` on Doors (both robots) and Catapults.
- **Corrected (#912):** a guest's `tick_count` is the tick its client made the command for, not
  the tick the run's server ran it on: that is a round trip later. Next section.

### A guest's commands run a round trip late (#912)

- **Files:** the cached board demos of two coop runs, both players' demos of each (read only):
  Buttons (`mp_coop_race_2`) and Lasers (`mp_coop_laser_2`), and the lag measured on 20 more
  cached coop demos. A scratch reader dumped each command (`tick_count`, number, buttons, angles),
  each packet's `NET_Tick` and sequence numbers, and the entity fields of both players, their
  portals and the cubes.
- **The host's view of the guest:** in the host's demo, orange's `m_angEyeAngles` at server tick S
  equal orange's own command angles at `tick_count` S - 4 on Buttons (173 matches) and S - 5 or
  S - 6 on Lasers; blue's own match S - 1.
- **Jumps:** the first packet after a standing jump has an upward speed of 222.4 (or 217.4),
  10 less for each tick since it left the ground. That puts the takeoff of a guest's jump 3 ticks
  after its `tick_count` on Buttons and 4 to 6 on Lasers; a host's leaves on its own tick.
- **Portal shots:** a guest's press of attack or attack2 opens its portal 4 to 6 ticks after the
  press's `tick_count` in the host's demo; the host's opens 1 tick after. In `server.dll`
  (Windows, the build in the table above, read with REA), the portal gun's fire routine
  `0x104019d0` calls the portal's placement (`0x10391060`, `CProp_Portal::DelayedPlacementThink`
  by the portal's data description at `0x10390d40`) directly, so the portal opens on the tick the
  command runs: the delay is the command running late.
- **Positions:** the guest's own recorded positions, keyed by the command before each packet, match
  the server's positions of the guest in the host's demo on the same tick, give or take the
  guest's clock: it runs up to 4 ticks off the server's, 5 in a lag spike (84831 at 1012), so a
  position is on the server tick of its packet, less one. Over the 48 record pairs the host's demo
  has them 0.6 ticks around that, and 1.2 around the guest's own clock. So a guest moves in uneven
  steps on the server (175095: 2 of its ticks, then 4, every 3).
- **The shot's eye:** casting each orange shot of the Buttons run from the recorded position
  `tick_count` + 3 or 4 ticks later, with the press's own angles, lands on the portal the run
  opened (0 units off on the second room's floor); from the position at `tick_count` - 1, as the
  partner synced before, 10 to 88 units off.
- **The acknowledgement:** each packet frame carries two sequence numbers after its command infos;
  the second is the newest command number the server had when it sent the packet, and the
  command numbers are the `dem_usercmd` frames' own. Packet S acknowledging the command of
  `tick_count` T says T ran by S - 1: S - 1 - T is 0 in a host's demo, and on Buttons 3 or 4, on
  Lasers 4 to 6 in a guest's. The fewest per second of packets is a command that came in as
  soon as it could: 3 on Buttons and 4 on Lasers all through the run, the same as the jumps.
  A guest's client sends two commands to a packet, and the server runs both on one tick, so the
  first of the two runs one tick later still; a press's eye can be a tick off for that.
- **So:** a guest's command runs on the run's server at its `tick_count` plus the demo's lag, the
  median over the run of the fewest per second; 0 for a host's demo.
- **Used by:** `demos::command_lag` from `server_tick_t::m_acknowledged`
  (`read_server_ticks`), and `recorded_partner::to_run_clock`, which puts the commands that much
  later.
- **Confidence:** observed (files, both players' demos of two runs) and static (the placement).
  **Status:** Windows, in game on Buttons and Lasers (#912). Linux: the demo format is the same
  file on both; nothing OS specific.

### Pings, countdowns and taunts are client commands to the server

- **Module:** `client.dll` and `server.dll` (Windows, the files in the table above), read in the
  p2decompiled Ghidra output.
- **Client:** `CRadialMenu_SendCommand` (`0x103c4770`) builds the command for the radial menu's
  choice: a taunt as `taunt ...`, a ping or a countdown as
  `signify <name> <entity> <delay> <x> <y> <z> <nx> <ny> <nz>` (`V_snprintf` with
  `"signify %s %d %.2f ..."`), and hands it to `VEngineClient015` slot 7 (`ClientCmd`). Without a
  local command of that name the engine sends it to the server.
- **Server:** `CPortal_Player::ClientCommand` (`0x103667a0`) handles `taunt`, `taunt_auto` and
  `signify` (10 arguments). For a ping it fires the `portal_player_ping` game event (`userid`,
  `ping_x`, `ping_y`, `ping_z`) and adds the locator; a `CoopPingTool` command runs the map's
  `PingToolCommand` script.
- **In demos:** across 300 coop board demos at random, 13 hold `+mouse_menu` and 8
  `+mouse_menu_taunt` (the menu keys, as `dem_consolecmd`), and none holds a `signify` or `taunt`
  command. A command sent to the server isn't recorded. 32 hold `mp_earn_taunt`, a command the
  server runs on the client.
- **Traced since (#856):** what a ping and a taunt leave in a demo's packets, and how the second
  split-screen player sends one: the next section.
- **Confidence:** static for the commands, observed (files) for the demos. **Status:** Windows;
  Linux: not read beyond the strings, `+mouse_menu` and `+mouse_menu_taunt` in `client.so`, `signify`, `taunt_auto`,
  `PingToolCommand` and `mp_earn_taunt` in `server.so`.

### A partner's pings, countdowns and taunts in its demo, and sending them as player 2 (#856)

Windows, Portal 2 build of December 2026; nothing here is a signature, offset or slot the
client uses: it reads demo files and runs console commands.

| File | SHA-256 |
|---|---|
| `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` |
| `portal2/bin/server.dll` | `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` |
| `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` |

Copies were opened in REA (Ghidra); the bundle is `research/rea/pings856.evidence.json`
(gitignored). Checked on four demos: one recorded on this machine with pings and a taunt, and
three coop board demos, every packet read to its last bit.

**The packets' net messages (demo protocol 4, network protocol 2001).** A 6-bit type, then the
message. The client reads every type to skip the ones it doesn't use
(`src/features/demo_files/demo_messages.cpp`); the layouts are the engine's `ReadFromBuffer`s:

| Type | Message | Layout (bits) |
|---|---|---|
| 0, 1, 2 | NOP, Disconnect, File | -, string, 32 + string + 1 |
| 3 | SplitScreenUser | 1 |
| 4 | Tick | 32 server tick, 16, 16 |
| 5, 16 | StringCmd, Print | string |
| 6 | SetConVar | 8 count, then name and value strings |
| 7 | SignonState | 8, 32, 32, a 32-bit byte count and bytes, again |
| 8 | ServerInfo | 162, player slot 8, max players 8, tick interval float, os 8, 4 strings |
| 9 | SendTable | 1, 16 length, data |
| 10 | ClassInfo | 16 count, 1 create; without create, per class log2(count)+1 id and 2 strings |
| 11 | SetPause | 1 |
| 12 | CreateStringTable | string, 16 max, log2(max)+1 entries, 20 length, 1 fixed data size (then 12 + 4), 1, 1, data (`0x101cf6b0`); read since #1009 |
| 13 | UpdateStringTable | 5 id, 1 (then 16 changed, else 1), 20 length, data (`0x101cf160`); its entries below (#1009) |
| 14, 15 | VoiceInit, VoiceData | string + 8; 8, 8, 16 length, 2, data |
| 17 | Sounds | 1 reliable: then 8 length; else 8 count and 16 length; data |
| 18, 19, 20 | SetView, FixAngle, CrosshairAngle | 11; 1 + 48; 48 |
| 21 | BSPDecal | coord vector, 9, 1 (then 11 + 13), 1 |
| 22 | SplitScreen | 1, 1, 11 length, data |
| 23 | UserMessage | 8 type, 12 length, data |
| 24, 25 | EntityMessage, GameEvent | 11, 9, 11 length, data; 11 length, data |
| 26 | PacketEntities | 11 max, 1 delta (then 32), 1 baseline, 11 updated, 20 length, 1, data |
| 27, 28 | TempEntities, Prefetch | 8, 17 length, data; 13 |
| 29, 30 | Menu, GameEventList | 16, 16 byte length; 9, 20 length |
| 31, 32, 33 | GetCvarValue, CmdKeyValues, PaintmapData | 32 + string; 32 byte length; 32 bit length |

**The data tables frame** (`dem_datatables`, read at `0x1017fd70`, one table at `0x1017f4b0`):
while a bit is set, a table: a needs-decoder bit, its name, a 10-bit prop count; each prop a
5-bit type, its name, 19 bits of flags and an 8-bit priority, then a table name (a data table,
or the exclude flag `1 << 6`), 10 bits of elements (an array) or a low and a high float and 7
bits. Then a 16-bit class count and per class a 16-bit id, its name and its table's name.
A class's props are flattened as the engine does: excludes gathered first, a data table that
isn't collapsible built before its parent's other props, props inside an array skipped (the
array's element is the prop before it), then a stable sort by priority, each value of the set
{64 and every priority} in turn, a `CHANGES_OFTEN` (`1 << 18`) prop counting as 64.
`PacketEntities` then reads each entity: a variable index step, a leave bit (then a delete bit),
an enter bit (then log2(classes)+1 class bits and a 10-bit serial), and its changed props by
field index (a bit for the next one, else 3 bits, else 7 bits and more with the `0x60` mask; 4095
ends). `src/features/demo_files/demo_entities.cpp`; on the four demos every packet ends exactly.

**What the server does (`server.dll`).** `signify` sends the user message `AddLocator` and the
`portal_player_ping` game event, which isn't networked to clients, so it isn't in a demo. With
a delay of 0 or less the pinging player is left out of the message's recipients, and the player
gets the pointing condition for one second (`AddCond`, `0x103725b0`). `taunt` sets
`m_szTauntForce` and the taunting condition. Both conditions are bits of `m_nPlayerCond` in
`DT_Portal_Player`: 1 taunting, 2 pointing.

**`AddLocator` is user message 40**, by the order `server.dll` registers user messages
(Geiger 0 ... HudPingIndicator 38, OpenRadialMenu 39, AddLocator 40, MPMapCompleted 41). Its data:
the player (16 bits), the target's EHANDLE (32 bits, `0x1FFFFF` for none), the time it starts
(float: curtime + delay), a coord vector and a normal vector (the hit's position and normal),
the ping's name (string).

**What the recording player's demo holds, then:**
- a **countdown** or another ping with a delay: its `AddLocator`, with the player, the
  position, the normal and the delay (the time less the packet's `NET_Tick` × the tick interval);
- a **plain ping** (no delay): not its `AddLocator` (the pinger isn't a recipient), only the
  pointing bit rising on its player for a second. The client replays it as a `look` ping where
  the run's view at that tick points (below);
- a **taunt**: the taunting bit rising, with `m_szTauntForce`.

The recording player is the entity after `ServerInfo`'s player slot. `src/features/demos/
demo_signals.cpp` reads them. On the recorded demo it found the recording player's plain ping
at server tick 228 and its `laugh` taunt at 415, as played; the two `AddLocator`s in it (a ping
at 290 and a 3-second countdown at 352, their layout checked to the last bit) were player 2's
and are left out. The three board demos read clean with none.

**Console commands aren't in a demo.** `dem_consolecmd` frames hold only commands the client
knows (`cmd2` yes, `signify` and `taunt` no); the radial menu's custom data frame holds only the
cursor.

**Sending one as the second split-screen player.** `cmd<N> <command>` runs the command as
split-screen player N; `cmd2 signify ...` and `cmd2 taunt ...` from the client's console come
to the server as player 2 (seen in game: the client's own demo of the run holds the
`AddLocator`s of player 2 and the taunt on entity 2).

**A plain ping's point, by VScript.** The client can't trace a ray, so the server's `script`
(a server command, no flags, callback `0x1029a120`; a leading `"` is cut up to the next one)
traces three rays from the partner's eye (`TraceLine` gives the fraction) along the run's view
and a little beside and above it, takes the point and the normal (the cross product, turned to
face the eye) and sends `signify look -1 0 <point> <normal>`. Statements are split by `{}`
blocks, as `;` ends a console command. The way back: a server-sent `cmd2` is refused by the
client (`FCVAR_SERVER_CAN_EXECUTE prevented server running command: cmd2`, even from its own
listen server), and `SendToConsole` runs as player 1. A `point_clientcommand` fired with player
2 as activator sends `signify ...` to player 2's half of the client; the client doesn't know
`signify`, so it passes it on to the server as player 2's command. Seen in game: the run's own
demo held `AddLocator`s of player 2, player 1, player 2, player 1 for `cmd2 signify`,
`signify`, the `point_clientcommand` and `SendToConsole`, in that order.

- **Evidence:** `ev_564298ca0cc0` (`0x1017fd70`), `ev_f4dcc7b8111c` (`0x101cf6b0`),
  `ev_38f2c24376d9` (`0x101cf160`), `ev_2b9bf1a6e43d` and `ev_e6f5892dbbb3` (the messages'
  readers), `ev_8b9d03140e90` (`script`), `ev_1561d920bfc1` (user message names).
- **Confidence:** observed (files and in game). **Status:** Windows. On Linux the demo format and
  the commands are the same game code; not run there.

### The second player's name (#855)

Whether the coop scoreboard can show a recorded partner's runner. Binary: `bin/engine.dll`,
`a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` (the build in
[The session's cheat mark](#the-sessions-cheat-mark-849)), copied to `research/rea/bin/`. REA
(Ghidra 12.1.2), evidence bundle `research/rea/coop_partner_name_855.evidence.json`; the
listings around them were read with a capstone script (`research/rea/dis.py`), and those facts
say "(script)".

- **The setting:** the engine registers `name` ("Current user name", default `unnamed`) at
  `0x1032e1c0` with flags `0x10008680` (`ev_abca73fb0afa` for the bytes, the strings'
  references `ev_0860abd6bcf2`): `FCVAR_ARCHIVE | FCVAR_USERINFO | FCVAR_PRINTABLEONLY` and
  `0x8000`, the split-screen flag, plus `FCVAR_SERVER_CAN_EXECUTE`. With that flag the game makes a
  copy for each further split-screen player: `name2` (`help name2` lists it as `archive
  server_can_execute user ss_added`, observed in game). It is the second player's userinfo `name`.
- **The change callback:** `0x10068ae0` (`ev_da7605c3a783`) first tries a dynamic cast of the
  changed variable to `CSplitScreenAddedConVar` (the RTTI name at `0x10432898`,
  `ev_d752184f52a3`; script for the cast's arguments) and returns at once when it is one. Only
  `name` itself goes on to the Steam code (`0x100681d0`) and to writing its value into the
  registry as `HKCU\Software\Valve\Steam\LastGameNameUsed`. So a change of `name2` has neither;
  the registry value stayed the same after the game tests below.
- **What the game does with it (in game, Windows, Solo Co-op, `research/rea/exp/names.cfg` and
  `names2.cfg`, not shipped):**
  - The second player joins as `split`, whatever `name2` holds: `name2` set at the menu before
    `ss_map` left `status` listing `"split" BOT` for player 2.
  - A change of `name2` in the level renames it: `Player split changed name to <name>` in the
    chat, `status` lists it under the new name, and the coop scoreboard (`+showscores`) shows it on
    the orange side.
  - Setting the value it already has does nothing (no message, no rename); the name stays on a
    `changelevel`.
  - `name2` is archived: the game's config writer saves it into `cfg/config.cfg`, which Portal 2
    keeps in Steam Cloud (`[Cloud]: SUCCEESS saving cfg/config.cfg in remote storage` at
    shutdown), so a renamed `name2` left set would stay in the player's own config.
- **The first player can't be renamed the same way.** Its name is `name`, the player's Steam
  name; changing it runs the Steam code and writes the registry value above, and it is archived
  too. A blue partner (the player orange) therefore keeps the player's own name on the
  scoreboard; only an orange partner is renamed. Renaming the first player otherwise would mean
  writing the server's userinfo string table, which the server rewrites on its own updates: not
  done.
- **Used by:** `EngineBridge::name_second_player` (`src/engine/bridge/coop_bridge.cpp`), for the recorded
  partner (`src/features/recorded_partner/`). It finds `name2` by name, clears `FCVAR_ARCHIVE`
  (`0x80`) while the partner is named, so no config holds a runner's name (the config writer's hook puts the player's own
  in, docs/re/loads.md, "The config writer"; without the hook the line is missing), and runs
  `name2 "<runner>"` (`second_player_name_command`: no quotes, semicolons or control characters,
  31 bytes). It skips a name player 2 already has (`GetPlayerInfo( 2 )`'s name at 8, see
  engine_events.md), and when `name2` already holds it for a player that joined since, sets the
  saved value first so the game sees a change. The session's end, and the bridge's removal, put
  the saved value and flags back. The runner is the partner demo's header `client` (the name the
  runner's game had when it recorded), not the board's name.
- **Signature (Windows / Linux):** n/a: a ConVar by name, and `IVEngineClient` slot 8 (already
  noted in engine_events.md).
- **Checked in game (Windows):** `tests/game/recorded_partner_orange.ps1`'s second run
  (`tests/game/recorded_partner_name.cfg`): the WR's orange partner on Doors, `status` lists
  player 2 under the demo's runner, the scoreboard capture shows it, and after the session ends at
  the menu `name2` has its value from before.
- **Linux:** the same in `engine.so` (IDA): `name` is registered at `0x256b70` with the same flags, and
  its callback (`0x35f380`) returns at once for a split-screen cvar. The function that writes the
  registry value (`0x574f80`) is empty there. In the game, `name2` in split screen renames player 2 in
  `status` and leaves player 1 alone; the partner's own test wasn't run there. Nothing here is an offset.
- **Confidence:** observed (static for the flags and the callback; in game for the rename and the
  Cloud save).

### What a coop player carries, in its demo (#914)

What `demos::read_carried` (`src/features/demo_files/demo_carried.cpp`) reads, so the recorded partner
can put what it drops where the run's went. Nothing here is a signature or an offset in the game.

- **Files:** the WR's orange board demo of Lasers (`mp_coop_laser_2`, a guest's demo), read with
  a scratch dumper over `demos::DemoEntities` (every entity's changed props by name, each
  packet's `NET_Tick`).
- **What is held:** the player entity (`CPortal_Player`, entities 1 and 2) has `m_hAttachedObject`,
  an entity handle of 21 bits: the index in the low 11, the serial above; `0x1FFFFF` is none.
  It names the object in hand from the pickup's packet to the last one before the drop. Beside it
  `m_hUseEntity` and `m_bIsHoldingSomething` change with it, and `m_bUseVMGrab` /
  `m_bUsingVMGrabState` say which of the two carrying modes the server used. On Lasers the
  guest's cube was carried in the view model mode (1) and switched to the physics one (0) 15 and
  27 ticks before each drop; with it the cube's `m_CollisionGroup` went from 2 to 23, and to 24 at
  the drop.
- **Where it is:** a cube (`CPropWeightedCube`) sends its origin in cells: `m_cellbits` (5),
  `m_cellX`, `m_cellY`, `m_cellZ` (10-bit unsigned) and `m_vecOrigin` with the cell flag
  (`1 << 15` among the 19 prop flags): each part is 5 integer and 5 fraction bits, the offset in
  its cell. The world coordinate is `cell * 2^cellbits - 16384 + offset`. `m_angRotation` holds
  its angles, and `m_bAwake` goes to 0 when its physics object sleeps.
- **Baselines:** an entering entity sends only the props that differ from its class's instance
  baseline. On Lasers the cube entered with only `m_vecOrigin` (0, 0, 18.5); its cells (468, 512,
  494) came from the baseline. The baselines are in the demo's string tables frame (command 9,
  at tick 0): a byte of table count, then per table its name, a 16-bit string count, each string
  with a bit for data and then a 16-bit length and the bytes, and a bit for the client's strings
  (the same layout). `instancebaseline`'s strings are the server class indices in decimal; each
  one's data is a prop list as an entity update writes it. `DemoEntities::read_string_tables`
  keeps them and hands an entering entity its baseline's props first. A class whose first entity
  comes during the run (a dropper's cube) gets its baseline in a later `UpdateStringTable`
  message instead, read since #1009 (next item).
- **A string table's update (#1009):** engine.dll's `CNetworkStringTable::ParseUpdate`
  (`0x101d4f60` in the copy at `research/rea/bin431/engine.dll`, found from its message "CNetworkStringTable::ParseUpdate:
  NULL pEntry"; evidence `ev_8ee76c7f`) reads the `UpdateStringTable` data: one bit for keys from
  a dictionary, then per changed entry a bit for "the entry after the last" (else an index of
  log2(most entries) bits, 10 for `instancebaseline`'s 1024), a bit for a key, then a bit for "the
  start of an earlier key" (5 bits: which of this update's last 32 keys, 5 bits: how many
  letters) and the rest as a string, then a bit for data: a 14-bit byte count and the bytes. An
  entry without a key keeps its own, and it goes into the 32 keys all the same. The table is
  told by its place among the `CreateStringTable` messages of the sign-on (`instancebaseline`'s
  most entries come in its own). `DemoEntities::take_string_table` keeps an added or changed
  baseline; an update with dictionary keys is passed by (none seen for this table). Before it,
  the WR demos' dropper cubes had no places in hand: Buttons' (entity 1120), Flings' (1093) and
  Vertical Flings' ball (69). Their cells came only as they changed (Buttons' `m_cellX` at 1129,
  `m_cellY` 1149, `m_cellZ` 1174), and `m_cellbits` never. With it all three have their paths
  in hand and to their rest. **Confidence:** observed (the pseudocode, and the paths read from
  both demos of each run).
- **Coming back into view (#962):** an entity that left the recording player's view and comes
  back is sent as entering again, but its props are the ones that differ from the last state the
  client kept of it, not from the class baseline. Lasers' `@exit_door` (entity 258, blue's demo)
  entered at 709 with its name and sequence 1. It came back at 805 with no props of its own, so
  its class baseline's empty name and sequence 2 were stale. `DemoEntities::from_baseline()`
  marks the baseline's props while they are handed over. `demos::read_gate_changes` passes them
  over for an entity seen before, and then finds the door's opening at 1347. On a first entry the
  baseline still counts, and the props sent after it win: Laser Crusher's unnamed fizzlers at 640
  come with the class baseline's name `crusher_1_fizzler` and then an empty one.
  **Confidence:** observed (both demos of both runs agree on every change once this is done).
- **A portal on a panel (#1570):** an entity with a `moveparent` sends `m_vecOrigin`, its cells and
  `m_angRotation` from its parent, so a portal placed on a moving part read as a few units from the
  world's origin (Multifling's orange portal 1, entity 1200 at 1374: (-0.53, 0.02, 3.03)).
  `CProp_Portal` also sends its place and facing in the world, `m_ptOrigin` (-1661.03, 384.02,
  355.03) and `m_qAbsAngle`, on each placement; they don't follow the parent (2paints 1bridge's
  portal 381 left its panel at 1403, 1.26 lower than `m_ptOrigin`). `EntityPlaces` and
  `GateTracker` read those. In the 108 record demos `m_ptOrigin` is the cell-coded origin in every
  packet of a portal without a parent, apart from that one. **Confidence:** observed.
- **Other entities on a parent (#1573):** they send no world place, so `EntityPlaces`
  (`demo_entities.h`) puts it together: the origin turned by the parent's `m_angRotation` (the
  public SDK's `AngleMatrix`) plus the parent's origin, and so on up its own `moveparent`. It gives
  the two panel portals without an attachment (Multifling, Catch Grind) within 0.01 units of their
  `m_ptOrigin`. With `m_iParentAttachment` set the origin is from an attachment of the parent's
  model, whose place only the model's animation says: put together without it, the other two
  portals (2paints 1bridge, Crazy Box) are 24 and 82 units off and Fling Crushers' fizzlers about
  365 from their place in the map, so an entity on an attachment has no place.
  In the 108 record demos no door, mover, projector or sprayer that changes has a parent, and no
  robot; 6 of the 32 fizzlers that switch do (one count per demo). Rat Maze's `crusher_fizzler`
  (both demos) hangs on the mover `maze_movers` and is at (576, 832, 380) at 850, not (0, 192, -4);
  Fling Crushers' `crusher_7-trigger_hurt` and `crusher_7-trigger_hurt_left` (both demos) hang on
  attachments. Of the presses' entities, Infinifling Train's `claw_1` is the one that moved.
  **Confidence:** observed.
- **The gates in the world records (#962):** `demos::read_gate_changes` on both demos of each run,
  merged (`merge_changes`) and turned into gates (`gates_from`). Server ticks; every one is in
  both demos.

  | Run | Gate | Opens | Closes |
  |---|---|---|---|
  | Lasers (67590 blue, 67591 orange), run start 321 | `airlock_1-door1` (four panels) | 678 | 895 |
  | | `airlock_1-door2` | 943 | |
  | | `move_stairs1` | 1291 | 1318 (stopped) |
  | | `@exit_door` | 1347 | |
  | | blue portal 1 | 554, again 750 and 1141 | |
  | | blue portal 2 | 603, again 777 and 1175 | |
  | | orange portal 1 / 2 | 519, 1167 / 670, 1289 | |
  | Laser Crusher (156180 blue, 156179 orange), run start 384 (the host's timer) | `@exit_door` (two halves) | 885, 501 ticks into the run | |
  | | orange portal 1 / 2 | 640 / 876 | |

  All four portals in Lasers go at 1008 to 1024 (the fizzler before the stairs). The airlock's
  panels change 6 ticks apart in turn: the gate opens with the first one. Laser Crusher has no
  blue portal and no fizzler gate. Its exit door's opening is in both demos once a re-entering
  entity's stale class baseline is passed over (above).
- **The run's two drops on Lasers:** held to the packet at 638, the first one without it 641; the
  cube fell 10 units straight down from where it was let go, no further along the carry, and
  slept at 686 at (-1792.2, -190.3, -557.5). The second: held to 1121, dropped by 1124, asleep at
  1208 at (213.9, -154.2, -557.5).
- **The cells checked against the game:** ours in the same chamber, entity 104 is the same cube,
  found 9.4 and 4.7 units from the run's at the two drops, and the first drop's cube in our game
  first rests by the run's path once moved there (below).
- **Used by:** `demos::read_carried`, `recorded_partner::drops_from` (the path from the last
  packet in hand to the sleep, or 10 s at most, or the other player taking it), and
  `RecordedPartner::place`, which moves our entity through `EngineBridge::move_entity`
  (`CBaseEntity::Teleport`, [engine_events.md](engine_events.md#cbaseentityteleport-91)).
- **Confidence:** observed (one guest demo, both drops). **Status:** Windows, in game on Lasers.
  Linux: the demo format is the same file on both.

## The run's start (`CPortalMPGameRules::StartRun`)

What starts a coop chamber's run, and what a recorded partner's run needs it held for
([../recorded_partner.md](../recorded_partner.md), The timeline).

- **Declared in:** `src/source_sdk/server/game_rules.h`. The name is ours.
- **Module:** `server.dll` (sha256 `012cfbc8...`).
- **Function:** the coop game rules' start, `0x10351a20`, RVA `0x351a20`: thiscall on the rules, no
  arguments, returns nothing. Its only caller is the handler of the client's KeyValues commands
  (`0x10351c90`, the call at `0x10351dd7`): each player's `read_stats` sets a flag for its team
  (`+0x1c81`, `+0x1c82`), and with both set it calls this.
- **What it does:** clears every player's level statistics, so the challenge mode timer goes back to 0, and
  sets a think 1 s ahead (player vtable slot 518) that ends the video and lets the robots out of their
  spawn tubes. Until then the spawn code (`0x1035f1f0`) has that think 100 s ahead
  (`mp_wait_for_other_player_timeout`): nobody moves, so nothing of a run is lost while it is held.
- **Used by:** `EngineBridge::StartRun`. With a tick from `set_run_start` still ahead it keeps the rules
  and returns, and `on_game_frame` calls the original at that tick (`RunStartHold`). The timer isn't
  sampled before it: the statistic already counts from the first player on.
- **Why:** both players of Solo Co-op send `read_stats` right after the load, so its runs start at server
  tick 104 to 121. The 48 records' start at 239 to 600, when their guest had loaded. A map's own timers
  run from the load. In all 48 host demos the statistic counts from about tick 96 and drops to 0 at the
  run's start; on 8 of the maps (`mp_coop_catapult_1`, `wall_5`, `tbeam_catch_grind_1`, `tripleaxis`,
  `catapult_catch`, `2paints_1bridge`, `paint_conversion`, `paint_rat_maze`) something after the start came
  on the same server tick in the record and in our game, so 131 to 489 ticks late in our run.
- **Signature (Windows):** `55 8B EC 51 A1 ? ? ? ? 53 BB 01 00 00 00 89 4D`, one match.
  A hook moves 9 bytes: `push ebp / mov ebp, esp / push ecx / mov eax, [imm32]`.
- **Linux:** `server.so` (sha256 `ff9c09b4...`), `0x561b50`: the same function, cdecl with the rules on the
  stack. Found through the `read_stats` string (`0xd1b04b`) to the KeyValues handler `0x561c80`, which sets
  the team's flag (`+0x1c7d`, `+0x1c7e`) and, with both set, sends `MPMapCompletedData` (`0x560f70`) and calls
  this at `0x561f2f`, its only caller. For every player it sets a think (`0x45ed80`, player vtable `+0x840`)
  1 s ahead (`0x45eb50`), then clears every player's level statistics (`0xa07a90`).
- **Signature (Linux):** `55 57 56 53 83 EC 1C A1 ? ? ? ? 8B 48`, one
  match. A hook moves 7 bytes: the four pushes and `sub esp, 0x1c`.
- **The wait** goes by at ten ticks a frame, with the frame cap lifted, until 30 ticks before the start: `Rush` writes
  `host_framerate`'s value, which the engine heeds with `sv_cheats` on, as in Solo Co-op.
- **Confidence:** observed. **Status:** in game on both systems: Catapult Catch's run starts at server tick
  298 like the record's. Its cubes drop on the record's ticks (checked on Windows).

---

## The pause menu's Go to hub (#2156)

Read with REA on copies of `client.dll` (sha256 `64350581...`) and `server.dll` (sha256 `012cfbc8...`). The client
sends the game's own command `go_to_hub`: no signature, address or hook.

- **Where the game shows it:** the pause menu's layout is `ingamemainmenu_mp.res` in a multiplayer session that isn't
  community coop (`client.dll` `0x10341ab0`, mode from `0x102748d0`), and only that file has `BtnGoToHub`. So it is
  missing in single player and on Workshop maps. Nothing asks for the host: a guest has it too. It also shows in
  challenge mode, where the client leaves it out.
- **When it can act** (`0x10340bf0`, run as the menu opens): in a map with `mp_coop_lobby` in its name
  (`0x102a10e0`) the button is "Go to Calibration Course" instead. On `mp_coop_start` it is greyed until either player
  has finished a map (`0x102a1040`); the client looks at its own player's progress only.
- **What it does** (`0x1033ffc3`): it asks "#Portal2UI_GoToHubQ". OK (`0x1033e6b0`) opens a wait screen, sends
  `pre_go_to_hub` (`0x10357030`), and `go_to_hub` one second later (`0x1033e690`).
- **The server** (`server.dll`, the player's `ClientCommand` `0x10366a00`): `pre_go_to_hub` only sends both players
  `stopvideos` and `playvideo_end_level_transition coop_bots_load 1`. `go_to_hub` (`0x103670a6`) saves the session's
  statistics, closes the challenge mode screens and changes the level to `mp_coop_lobby_3`. Neither checks the player,
  the host, the map or `sv_cheats`.
- **Why the client doesn't send `pre_go_to_hub`:** its video is the one a finished level ends with, so the full game
  timer would take the level as finished, and a course left in its last level as done.
- **Evidence:** open function `ev_0554d44f66a9`, layout `ev_5faf5ed17225`, mode `ev_0c3dfc11ad23`, `pre_go_to_hub`
  `ev_5e1c013fffde` and `go_to_hub` `ev_cf2c600d838b` in the client, the server's handler `ev_7de2d426e6e2`.
- **Confidence:** observed. **Status:** in game on Windows: `go_to_hub` alone brings both players to the hub, sent by
  the guest and by the host (`tests/game/coop_go_to_hub_host.cfg`). **Linux:** inferred, since the game's files weren't
  at hand.

### The taunt that ends the game (#2413)

- **Seen:** when a level makes both robots taunt together, the host's game goes back to the main menu within half a
  second after the partner's accept. Three of a player's demos end there, twice as the host and once as the guest.
- **The sender** (`client.dll` `0x1027e380`, the local player's think in every frame): while the player's
  `m_nTeamTauntState` is 1 and a partner in range (`0x10276e70`) stands in a taunt of the same name (`m_szTauntForce`,
  `+0x2058`), it sends `taunt team_accept` (`0x107bb3a8`) through `IVEngineClient::ClientCmd` (slot 7), without any limit
  until the server's answer changes the state. In a forced taunt both robots play the same one, so both clients send.
- **The limit** (`engine.dll` `0x101298f0`): past `sv_quota_stringcmdspersecond` (40) in one second it calls `0x10166d30`
  with `#GameUI_Disconnect_TooManyCommands` and drops the client. That call broadcasts `OnEngineDisconnectReason` in the
  host's own process, on which `client.dll` (`0x1030db10`, `0x102ffb30`) runs `startupmenu`. So the host lands in the
  menu whichever of the two sent too much.
- **Why only online and at high frame rates:** the answer takes a round trip, which at some 1000 fps is more than 40
  frames even for the host's own player. In split screen on one machine it comes at once.
- **Used by:** `src/fixes/coop/taunt_accepts.cpp` (slot 7 of the engine's table), one accept every two ticks for each
  player.
- **How found:** the uses of the strings `taunt team_accept` and `sv_quota_stringcmdspersecond`, and of
  `OnEngineDisconnectReason` in `client.dll`.
- **Confidence:** the code is observed. That it is what ended these three games is inferred: a demo holds no command that
  goes to the server. **Status:** not seen in a game yet. **Linux:** inferred, `ClientCmd` is slot 7 there as well, as
  `GetPlayerInfo` is slot 8 on both.

### The guest's settings after many loads (#2449)

Read with REA in `engine.dll` (sha256 `a9c3aa41...`). The issue's finding was read again from the start, and holds.

- **The count:** `CBaseClient` counts the settings a player has sent in this connection at `+0xa4`, right before the
  settings themselves at `+0xa8`. What handles a player's `NET_SetConVar` (`0x10066020`, which calls `0x10065fc0`) stores
  nothing once the count is above 1000. Each pair adds 1, also one that only repeats a value.
- **It is at `+0xa4` of our `CGameClient` too**, seen in the game: with the client found through its connection, whose
  pointer is at `+0xe0`, the number there was 69, 106 and 140 in three levels one after the other. Code that gets the
  client's second vtable, as what starts a connection does, has it at `+0xa0`. The pointer after it has the settings:
  writing a 0 there would lose them all. (The first version of the fix had it at `+0xa0` and did nothing.)
- **Where it goes back to 0:** in the constructor (`0x10066aa0`), when a player connects (`0x1006648e`) and when a client
  is cleared (`0x10065bff`). Nothing else between `0x10064000` and `0x10068000` (`CBaseClient`) or `0x10128000` and
  `0x10150000` (`CGameClient` and the servers) writes to it.
- **A level change does none of these.** It puts each connected client back to signon state 2 (`0x101460f0`). Before that
  the server makes its clients inactive (`0x10143a70`), where only a fake client is cleared.
- **The guest sends everything again:** in state 2 its game puts all its userinfo cvars into one `NET_SetConVar`
  (`CClientState::SetSignonState`, `0x100adf90`, case 2). The issue counted about 27 of the game's and 6 of the client's,
  so the limit comes after about 30 levels. In the game it was 34 to 38 a level.
- **Means:** from then on a P2SR host never sees a new value of the guest's settings: its Restart, its PB, its answer to a
  progress reset. Nobody is told.
- **Used by:** `src/fixes/coop/guest_settings.cpp`, which sets the count to 0 at each level start of an online host.
- **Declared in:** `src/source_sdk/engine/game_client.h`, `CGameClient::received_settings`.
- **Signatures (Windows), both found once in this build and in the one before (`49ac3268...`):** the connection's start of
  the count with the settings' pointer after it, `C7 86 A0 00 00 00 00 00 00 00 E8 ...`, and the limit,
  `81 BE A4 00 00 00 E8 03 00 00 7F`. Without both the fix stays off.
- **Linux, in `engine.so` (sha256 `1825b391...`), all at the same offsets:** the count at `+0xa4`, the settings at `+0xa8`
  and the mark that they changed at `+0xac`.
  - **The limit:** `0x3583a0`, slot 41 of `CGameClient`'s first vtable (`0x7b3128`). It returns at once when the count is
    above 1000. Otherwise it stores each pair and adds 1. `0x3582f0` is the same for a caller that has the object plus 8.
  - **A new connection starts it at 0:** `CBaseClient::Connect` (`0x359170`, which passes its own name to a call) at
    `0x3591bd`, right before it makes the settings (`"userinfo"`). It keeps the connection at `+0xe0` of the same object, so
    the count is where `CGameClient::of` has it. `CGameClient`'s own (`0x54d3d0`, slot 12) calls it.
  - **The other two places:** the clear (`0x358f90`, at `0x358fe1`, only when there are settings) and the constructor
    (`0x35a44b`). Nothing else in `CBaseClient` (`0x355000` to `0x35b000`) sets it back, and nothing in `CGameClient`'s
    own functions (`0x54b7d0` to `0x54ea50`) does. That a level change does none of these was read on Windows only.
  - **Signatures (Linux), both found once:** the start, `C7 83 A4 00 00 00 00 00 00 00 C7 04 24 24 ...` at `0x3591bd`, and
    the limit, `81 BB A4 00 00 00 E8 03 00 00 7F ? 8B 45 1C` at `0x3583af`. Two more functions have the same comparison, so
    its last three bytes, the number of pairs in the message, tell it apart.
- **Evidence:** `ev_7c8a09da6e89` (the limit), `ev_8fe8ce2a0b27` (its caller), `ev_39f89c526906` (the connection),
  `ev_763d729557de` (the clear), `ev_66872981718f` (the level change), `ev_2ec523589f33` (the clients made inactive),
  `ev_48193d2a97ad` (the guest's state), `ev_f931f5e96687` and `ev_21837668062e` (the searches for writes).
  Linux: `ev_a5f53bee6278`, the code up to `0x4ea9e2` from REA's `objdump`, as its Windows host has no decompiler for ELF
  files. The callers, the vtable, the strings and the search in `CGameClient` are from the file's bytes.
- **Confidence:** observed. **Status:** verified in game on Windows: after 46 levels without it, the host didn't take the
  guest's Restart (`tests/game/coop_amc_route.ps1`). On Linux in three levels (`tests/game/coop_many_loads_host.cfg`): the
  count was 106 at the second and, set back, 34 at the third, as on Windows. More than 1000 weren't tried there.

### A partner who is gone

Read with REA in `engine.dll` (sha256 `a9c3aa41...`). A host stayed alone in the level: for 65 seconds its server waited
for the guest, and then the game's own way out was refused.

- **The way out:** the server sends the player who is left `disconnect "Partner disconnected"` (above, #800). It sent
  nothing when the guest had left while the level loaded, and the host stayed there all the same.
- **Why it is refused:** while a server's command runs (the counter `0x10674528`), the command dispatcher (`0x10158f70`)
  takes only commands with `FCVAR_SERVER_CAN_EXECUTE` (`0x10000000`), in every game that isn't single player
  (`0x101937d0`). It is so on the host itself as well. `ev_44aa87e5c0f4`, `ev_9ad2bbb3220c`.
- **Why it waits:** a guest who leaves says goodbye only in Steam's beta and internal universes (`disconnect`,
  `0x10069ef0`, asks `0x10199e50`), so the server only sees that nothing comes any more. `ev_1115cfbee943`.
- **How long:** `CGameClient`'s change of signon state (`0x10128d50`) gives the connection 300 seconds in state 2, where
  each level begins, and `sv_timeout` (65) in state 6. Nothing reads `sv_timeout` in between, so changing it later does
  nothing. `ev_c66c58ca9871`, `ev_7d0d909d02d3`.
- **`INetChannelInfo::SetTimeout`:** slot 32 of `CNetChan`'s vtable (`0x1038da6c`), `0x101b6a30`. It writes the seconds at
  `+0x420c`: at most 3600, never for 0 or less, and at least 4 unless its second argument says exactly. `IsTimedOut` is slot
  59 (`0x101b72b0`), and the server asks it every frame (`0x10143b10`, `%s timed out`). `ev_9889f2008ffb`,
  `ev_32d5a2717836`, `ev_be2191b54e3b`, `ev_0aa147b20b47`.
- **Linux:** slot 33. `INetChannel`'s destructor comes before it and takes two slots with GCC, so everything after
  it is one later there, as `GetMsgHandler` is (50 and 51), which runs on Linux (#2462). Read in `engine.so` (sha256
  `1825b391…`), in the file itself as REA on Windows doesn't analyse a 32-bit ELF: slot 33 of `CNetChan`'s vtable (`0x7a7de8`)
  is `0x4da2e0`, which has the same limits, 3600 and 4, and the same second argument. Not run there yet.
- **Used by:** `src/fixes/coop/lost_partner.cpp`. Once the guest left the match session it sets 4 seconds in every frame
  until the connection is gone, as a level that begins meanwhile would give it 300 again. One whose connection only broke
  off for a moment is still in the session and keeps its time. When the guest's connection is gone, it types the server's
  `disconnect "Partner disconnected"`.
- **Tried and left:** giving `disconnect` the flag. The level then ends while the server's command still runs, and what the
  game's menus type meanwhile is refused: `startupmenu`, `gameui_allowescapetoshow`, `unpause`.
- **Status:** seen in the game on Windows (`tests/game/coop_partner_back.ps1`).

### A map started from an online level (#2542)

`disconnect; ss_map <map>` from an online level ended in the main menu, with the reason `Server shutting down`. Read in
`engine.dll` (sha256 `a9c3aa41...`) and `matchmaking.dll` with `objdump`.

- **The last one in a frame counts.** `map` (`0x1019c7f0`) and `ss_map` (`0x1019c810`) are one function (`0x1019c530`),
  which only says what the host does next: a new game (`0x101a6b40`). `disconnect` (`0x1019a800`) says game shutdown in the
  same place (`0x101a6cf0`). So a `disconnect` that runs after `ss_map` in that frame takes its map away.
- **The session sends one.** An online host's session hears that the client left the server
  (`OnEngineClientSignonStateChange`, `0x100157ad`) and asks for its own end. Its destructor (`0x100152e0`) then types
  `disconnect`, whether or not the client still is in a map. That line comes after the `ss_map` that waited behind the first
  `disconnect`. A guest's session does the same (`0x1001a340`).
- **What the client does:** `MapStart::leave_for` (`src/features/run/map_start.cpp`) leaves an online level first, and
  loads the map on the second frame at the menu (`MenuStart`), as for a chamber started from inside one. Everywhere else
  `disconnect; map` stays one line.
- **Not explained:** two hidden copies have no session of the game's own (theirs is pretended), and failed in the same way,
  5 of 5 times. What shuts the new server down there wasn't traced. Waiting for the menu should cover it too.
- **Confidence:** the code is observed (Windows). **Status:** unit tested (`map start from an online level`). Not run in
  the game yet: `tests/game/coop_solo_from_online_host.cfg` checks it. The Linux files weren't read.

### The death of a robot that lives on (#2436)

Read with REA in `server.dll` (sha256 `012cfbc8...`) and `server.so` (sha256 `ff9c09b4...`, #2437). Addresses without a
file are the DLL's.

- **Seen:** a recorded partner that stands at the end door until it opens explodes there again and again. Nothing can
  hurt it while its run plays (`m_takedamage` is `DAMAGE_NO`), so it lives on.
- **The death plays first.** `CPortal_Player::OnTakeDamage` (`0x10360070`, slot 67 of the vtable `0x10670b3c`): in
  multiplayer, when the damage is at least the robot's health, it sets the robot's gibbed condition and calls slot 520
  (`0x1035b2e0`: the screen shakes, `CoopBot.Explode_Gib`, the parts fly). Only then it calls `CBasePlayer`'s
  (`0x101f0cc0`), which asks for god mode and `m_takedamage`.
- **What hits it at the door:** the player's touch (`0x1036a7f0`, slot 103). Where the robot's box is in the plane of a
  `CPropTestChamberDoor` that isn't open (its slot 237, `0x103eaf30`), each touch of a leaf deals 1000 crush damage. A
  player is held off by the leaf; the partner is placed where its run had it, and our door can open a few ticks later.
- **The hit** is a `CTakeDamageInfo`, with the public SDK's first members: three vectors, then the handles of the
  inflictor (`0x24`), the attacker (`0x28`) and the weapon, then the damage at `0x30`. The function compares that with
  the health at `0x210` of the player, the data map's `m_iHealth` ([entity_fields.md](entity_fields.md)).
- **Declared in:** `src/source_sdk/server/portal_player.h`, `CPortal_Player::OnTakeDamage` and `CTakeDamageInfo`. The
  class's table is in [coop_spawn.md](coop_spawn.md).
- **Used by:** `src/engine/bridge/unhurt_robots.cpp`: no hit reaches a robot that the client made unhurtable. That covers
  turrets too. For every other robot, and in single player, nothing changes. It counts the hits that would have killed
  such a robot, for the game tests ([recorded_partner.md](../recorded_partner.md#testing)).
- **How found:** the uses of `CoopBot.Explode_Gib`, then the callers of `TakeDamage` that pass 1000.
- **Evidence:** `ev_8fca0f41afc1` (OnTakeDamage), `ev_30ee6f5db5c0` (the touch), `ev_71873f2a5985` (the slot).
- **Confidence:** the code is observed; that it is the door's touch that was heard is inferred. **Status:** not seen in a
  game yet.

**Linux:** slot 68 of the vtable `0xde3b10`, `0x99cda0`. The file has one pointer to it, at `0xde3c20`, and no direct
call.

- **The same code:** it copies the hit, whose members are where Windows has them (inflictor `0x24`, attacker `0x28`,
  damage `0x30`). When the damage is at least the health (`0x218`, the data map's `m_iHealth`) in multiplayer, it sets
  condition 4 and calls `[vtable + 0x848]`. Then it calls `CBasePlayer`'s (`0x93a860`, slot 68 of that class's vtable
  `0xdcfe84`), which returns for a player with god mode.
- **The death's slot is 530** (`0x996180`, with `CoopBot.Explode_Gib` at `0xde0938`), ten later than on Windows. So a
  slot this far down can't be worked out from the other system's: read it.
- **Who calls it:** `CBaseEntity::TakeDamage` (`0x744e00`) through `[vtable + 0x110]` at `0x745060`; in the DLL
  `0x100e0530`, through `[vtable + 0x10c]` at `0x100e06da`. The unit test `unhurt_robots_slot` has both calls' bytes.
- **How found:** the vtable from its signature ([coop_spawn.md](coop_spawn.md)), its slot 68, and the one use of
  `CoopBot.Explode_Gib` in a slot that this function calls. REA has no provider for 32-bit ELF files on Windows, so each
  function was cut out at its own address and read with REA's `inspect_with_objdump`.
- **Evidence:** `ev_6f01b33d725a` (OnTakeDamage), `ev_97e884edaa28` (the death), `ev_22d4438d9cd5` (`CBasePlayer`'s),
  `ev_8fe327654d76` (TakeDamage), `ev_c2a02d603b31` (TakeDamage in the DLL).
- **Confidence:** observed. **Status:** verified in game on Linux: a partner that waited at Laser Crusher's shut end door got
  ten hits of 1000 (`cmd2 hurtme 1000`). Without the hook it exploded there (`CoopBot.Explode_Gib` in
  `sv_soundemitter_trace 0`) and lived on. With it, all ten were counted and nothing played, and the other robot still died
  of the same hit.

---

## Unverified, and how to check it

| Claim | Why it's unverified | Check |
|---|---|---|
| Everything that needs two players: the guest sees the partner's position, its own statistics, `ScoreboardTempUpdate`, the end node's `m_nSkin` | no real online coop session on the analysis machine | online coop, P2SR on the guest only: log the values per tick next to the host's server values |
| The end node is transmitted to clients (not server-only or culled) | its send table was found, its transmit rules weren't | as above: does the guest's client entity exist and change skin |
| Snapshot delay and interpolation numbers | from cvar defaults and standard Source behaviour, not traced | log server tick in the snapshot vs arrival time on the guest |
| `client.dll` facts | script disassembly only, REA timed out | reopen in REA when the provider can load `client.dll` |
| The guest's own CM statistics restart on the guest's spawn | inferred from the server update code | in coop, compare both players' `fNumSecondsTaken` at the end |
| Silent detection end to end (no console line on either side) | needs two machines | the steps under "The detection channel" |
| The guest's events and the scoreboard finish (#103): start tick, `portal_placed`, `cm_flags`, final time | no two-machine session; Steam wasn't running for the splitscreen test either | the human check in #103; `tests/game/coop_splitscreen.cfg` and `p2sr_debug_coop` for splitscreen |
| A guest's own player and HUD (#428): position, velocity, buttons from its button commands | no two-machine session; checked in splitscreen with `p2sr_debug_client_player 1` | online coop as the guest: walk, jump and run a chamber; the HUD's speed, inputs, timer and splits move, and `p2sr_debug_client_player` prints `known 1` |
| The progress reset in a game (#399): both players reset from one button, the stock campaign start then picks the Calibration Course | running it resets the account's real coop progress; needs an account that may lose it, and two machines for the partner | `tests/game/coop_progress_reset.cfg` on such an account; online, the human check on #399 |
| Both coop level timing events fire on a real online guest (#395) | no two-machine session; the static facts say the server sends both commands to every client | online coop, P2SR on the guest, `p2sr_debug_events 1`: one `coop_level_resume` after each load and one `coop_level_transition` at each level's end |
| ICvar slots 19 and 20 and the two commands on Linux (#395) | no Linux binaries on this host | `libvstdlib.so`'s `CCvar` vtable slots 19/20 and the command names in `client.so` |
| A host swap between two machines (#431): the new host hosts the listen server, owns the session and is Atlas; the former host joins it; a run starts from the new lobby as from a stock one | this host has one Steam account | the hand test in [testing-coop.md](../testing-coop.md#the-host-swap-by-hand), with two accounts on the client |
| The former host's game going to the menu by itself when its guest leaves (#431) | not traced; the swap closes the session itself either way | as above: watch the former host's console when the guest leaves |

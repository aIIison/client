# Instant savestates in online coop

Research #1227: can a host's instant savestate ([savestates.md](savestates.md)) work in online coop
when both players use the client? Read in the binaries, then tried with
two hidden copies on one computer ([testing-coop.md](../testing-coop.md)). Linux has the same design and
its own offsets ([Linux](#linux)).

## State

| Part | State |
|---|---|
| The connection and the single full update (#1624) | in the client: `src/engine/bridge/online_guest.{h,cpp}`, called from `EngineBridge::savestate_frame` |
| The string tables (section 3, #1625) | in the client: `src/engine/bridge/string_table_copy.{h,cpp}`, called from `EngineBridge::savestate_frame` and `OnlineGuest::loaded` |
| Players can use it (#1626) | in the client: `src/features/practice/practice_savestates.cpp` and `src/features/coop/coop_link_savestates.cpp`; the messages are in [coop.md](coop.md), "Savestates over the link" |

The guest needs no savestates of its own, no reconnect and no loading screen. Around a load the host

1. **waits until nothing reliable is on its way** to or from the guest (before a save too),
2. **keeps 24 bytes** of the server's channel to the guest: its sequence numbers and reliable state,
3. **copies the string tables** and adds the entries the load took away again (section 3),
4. **asks for the guest's full update itself, and ignores ticks from before the load** that the guest still
   confirms. Without this the guest is right again too, but later (section 4).

**Known limit:** in a coop fullgame run the host's clock holds still after a load, until its tick has caught up,
while the guest's goes back.

Everything is off, with a line in `p2sr_status`, unless every offset below was found in the engine's own
code. Steam's own transport is **not tested**.

## Binaries

| File | SHA-256 (first 16) | Used for |
|---|---|---|
| Windows `bin/engine.dll`, December 2026 build | `a9c3aa414a063df5` | addresses marked *installed*; the prototype ran on it |
| Windows `engine.dll`, an older build | not recorded | the p2decompiled project's Ghidra output; addresses marked *older* |
| Linux `bin/linux32/engine.so`, December 2026 build | `1825b391ab3ac1c9` | everything in [Linux](#linux) |

## 1. The connection

`CNetChan` (vtable `0x1038d95c` *older*) is game memory, so a load rewinds it while the guest's end
goes on:

| Offset | Field | After a plain load |
|---|---|---|
| `+0x8` | next outgoing sequence number | the guest drops every packet until the number passes the last one it saw |
| `+0xc` | last incoming | older than the guest's, so its packets are still taken |
| `+0x10` | last outgoing the guest confirmed | older |
| `+0x14`, `+0x18` | reliable state bits, out and in | can disagree with the guest's: a reliable message is sent for ever, or taken as already seen |
| `+0x1c` | packets held back | harmless |

- **The check:** `CNetChan::ProcessPacketHeader` compares the packet's number with `+0xc` and drops it
  unless it is greater ("out of order packet", "duplicate packet"): `0x101bb947` to `0x101bb952`
  *installed*, `0x101bb090` *older*.
- **Reliable data:** the waiting lists (`+0xc0` and `+0xd4`, counts at `+0xcc` and `+0xe0`), the
  reliable stream (bits at `+0x2c`), the eight sub-channels (`+0x348`, `0x1c` each, state at `+0x14`; 0
  is free) and the two receive buffers (`+0x1f0`, `+0x320`). They are heap lists that a load puts back,
  so keeping the numbers is only right when all of these are empty on both occasions.
  Offsets from `Setup` (`0x101b7940`), `SendSubChannelData` (`0x101ba4c0`) and `ReadSubChannelData`
  (`0x101b7bd0`), *older*; the prototype read them *installed* with sensible values.
- **How the host gets the channel:** `VEngineServer022` slot 21, `GetPlayerNetInfo( 2 )`
  ([coop.md](coop.md), "Connection quality").
- **How to keep it:** one more span in `KeptMemory` (`kept_memory.h`), as the frame clock is.
- **The network clock** (`net_time`) rewinds too. It moves on by the frame clock's difference, at most
  1 s a frame (`0x101c4300` *older*), and the channel's own times rewind with it, so nothing times out.
- **Steam's transport:** the connection itself lives in Steam's memory, outside a savestate, and the
  engine's list of sockets only changes when somebody joins or leaves. **Inferred**, not tested.

## 2. The guest's world

- **The server resends everything by itself.** `CBaseClient::UpdateAcknowledgedFramecount`
  (`0x100662a0` *installed*) takes a newer tick than the one it has. `SendSnapshot` then finds no frame for it
  ("can't find frame from tick %d", `0x100674db` to `0x10067513` *installed*), calls `OnRequestFullUpdate`
  (`0x10066230` *installed*) and sends a full snapshot as reliable data. Until the guest confirms that
  exact tick, other confirmations are ignored (`+0x208`), so late ones from before the load do no harm.
- **The guest takes it.** `CL_ProcessPacketEntities` ("Receiving uncompressed update from server",
  `0x10092e73` *installed*) marks every entity, and drops the ones the update doesn't have.
- **Its clock follows.** The `NET_Tick` handler sets the client's tick to the server's when they are too
  far apart, backwards too, and clears the drift samples (`0x10158070` *older*).
- **Prediction:** the number of confirmed commands comes from the channel, so with the channel kept it
  never goes back. The guest's own player state arrives with the full update.

## 3. The string tables

This is what broke the first prototype. The tables only grow, and guest and host mean the same thing by
an index. After a load the host's are shorter again; the next new entry gets an index the guest already
uses. `CNetworkStringTable::ParseUpdate` (`0x101d4f60` *older*) then changes only that entry's data, not
its name.

- **Seen in game:** the host saved, made a cube, loaded, and made a turret. Both classes' first
  appearance adds an `instancebaseline` entry, at the same index. The guest's game stopped with
  `GetDynamicBaseline: FindStringIndex(89-CNPC_Portal_FloorTurret) failed.`
- **It isn't rare:** any class, model, sound or particle that first appears after a save does it.
- **Cure:** just before the load, copy each table; just after it, add the entries past the restored count
  again, in order, with their data. In the prototype every entry got its old index back: up to 73 sounds,
  16 models, 4 particles, 2 effects, 2 class baselines and 1 material in one load.
- **Interfaces** (`engine.dll` *installed*; `VEngineServerStringTable001`):

  | Class | Vtable | Slots used |
  |---|---|---|
  | `CNetworkStringTableContainer` | `0x10390cf4` | 4 `GetTable( id )`, 5 `GetNumTables( )` |
  | `CNetworkStringTable` | `0x10390a1c` | 1 `GetTableName( )`, 3 `GetNumStrings( )`, 8 `AddString( server, name, size, data )`, 9 `GetString( index )`, 11 `GetStringUserData( index, &size )` |

  Found by type information; the argument bytes each slot pops match (16 for slot 8, 8 for slot 11).
  Slot 10 (`0x101d3910`) is `SetStringUserData( index, size, data )`.
- **What a guest is sent** (*installed*): `SendSnapshot` calls `WriteUpdateMessage` (`0x101d60c0`) with the
  highest of the client's ticks at `+0xe4`, `+0xe8` and `+0xec` (slot 27 of its second vtable, `0x10064f90`).
  A table writes the entries whose changed tick is newer than that (`0x101d4e30`), with the name only when
  the entry's created tick is newer too. A full update makes no difference to it.
- **So two more things are needed**, both read in the code and not seen going wrong in a game:
  - Data that changed after the save goes back in the load without being marked as changed. The client sets
    the old data and then the loaded data again, because a table marks an entry only when its data differs
    (`0x101d8ac0`).
  - The entries put back carry the loaded tick, which `+0xec` may equal. It is set one lower.
- **In the game:** `tests/game/coop_string_tables.ps1` makes things of five classes between 15 loads of two
  savestates, then compares what `dumpstringtables` prints in both games. All 3586 entries had the same
  number in both, 149 of them new since the save, and both games had the same 167 entities (each player's
  own view model left out, which only that player is sent).

## 4. One full update instead of two

Only a slow connection shows this. The guest was right again after every load without it, but the host
sent the full update twice, and the guest's world stood still until the second one. Two causes, both on the
host, both seen in its `developer 1` lines and the guest's console:

- **Changes from a tick the guest no longer has.** The load brings back the host's confirmed tick for the
  guest (`CBaseClient` `+0xe8`) and that tick's frame, so the next snapshot is a set of changes from it.
  The guest dropped that frame long ago: `Update delta not found.` It flushes the packet and asks again,
  one round trip later. On a fast connection the guest's next confirmation comes first and hides this.
- **The full update's own frame is freed.** Until the guest has the full update it goes on confirming its last
  tick, from before the load, which is newer than the host's. `CGameClient::UpdateAcknowledgedFramecount`
  (`0x10128c40` *installed*, slot 4 of the vtable at `0x10374534`) frees every frame older than the confirmed
  tick before the base class (`0x100662a0`) decides to ignore it. When the guest then confirms the full
  update, its frame is gone: `can't find frame from tick 5503`, and everything is sent again.

**Cure:** right after the load set the confirmed tick (`+0xe8`) and the tick a full update waits for
(`+0x208`) to -1. Then a hook on slot 4 drops the guest's confirmations until one names the full update's
own tick (`+0x208`) while nothing reliable is on its way (`ConfirmedTicks`). The second condition matters
because the load turns the ticks back: the guest may still confirm the same number from before the load.
The engine frees the parts of a reliable message before it handles the packet that confirms them, so the
channel is already empty when the right confirmation arrives. A tick of -1, the guest's own request for a
full update, always goes through.

A second load right after the first waits, by step 1, until the guest has the first one's full update.

## The offsets and their checks

All *installed*, each signature found once. In `CNetChan` (vtable `0x1038da6c`):

| Offsets | Seen in | Signature starts |
|---|---|---|
| counters `+0x8` to `+0x18` | where a connection sets them, `0x101bed16`: 1, 0, 0, 0, 0 | `C7 46 08 01 00 00 00 89 5E 0C` |
| `+0x8`, `+0x1c` | slot 46, `0x101b6f00`: counts a held-back packet | `B8 01 00 00 00 01 41 08` |
| stream `+0x2c`, waiting `+0xcc`, `+0xe0` | slot 60, `0x101b8990`: is reliable data pending | `83 79 2C 00 7F` |
| receive buffers `+0x1f0`, `0x130` apart | `0x101bcfe0` | `69 C0 30 01 00 00` |
| eight sub-channels `+0x348`, `0x1c` each, state `+0x14` | `SendSubChannelData`, `0x101ba7b6` | `8D 8F 48 03 00 00` |
| connect time `+0xa8`, a double | slot 3 `GetTimeConnected`, `0x101b7260` | `55 8B EC 51 DD 05` |

In the server's client object, which is the channel's message handler (slot 50) less 4:

| Offsets | Seen in | Signature starts |
|---|---|---|
| the string tables' confirmed tick `+0xec` | the highest of the three ticks, `0x10064f90` | `8B 81 EC 00 00 00 8B 91 E4` |
| channel `+0xe0`, confirmed tick `+0xe8`, full update's tick `+0x208` | `CBaseClient::UpdateAcknowledgedFramecount`, `0x100662a0` | `83 CB FF 3B FB 75` |
| the hooked function | `CGameClient::UpdateAcknowledgedFramecount`, `0x10128c40`, slot 4 of the vtable at `0x10374534` | `55 8B EC 51 56 57 8B 7D 08 8B F1 3B BE` |

The 4 is checked on the object itself: the handler less 4 must hold this channel at `+0xe0`, and slot 4 of
its vtable the function above.

## Linux

`engine.so`, read with IDA (REA's Windows build doesn't decompile ELF files). It does the same work as `engine.dll`, so only
the numbers differ. Each signature was found once.

| Offsets | Seen in | Signature starts |
|---|---|---|
| counters `+0x8` to `+0x1c`, sub-channels `+0x344` | `Setup` (`0x4dc640`) at `0x4dc718` | `C7 43 08 01 00 00 00 83 C4 10` |
| stream `+0x2c`, waiting `+0xc8`, `+0xdc` | is reliable data pending, `0x4da690` | `8B 4A 2C 85 C9 7E 08` |
| receive buffers `+0x1ec`, `0x130` apart | `0x4e1370` at `0x4e137f` | `69 C6 30 01 00 00` |
| eight sub-channels, `0x1c` each, state `+0x14` | `SendSubChannelData` (`0x4df3c0`) at `0x4df42d` | `8D 90 58 03 00 00` |
| connect time `+0xa8` | slot 3 `GetTimeConnected`, `0x4d9b60` | `F2 0F 10 05` |
| confirmed tick `+0xe8`, full update's tick `+0x208` | `CBaseClient::UpdateAcknowledgedFramecount` (`0x359550`) at `0x35957c` | `8B 93 08 02 00 00` |
| channel `+0xe0`, confirmed tick `+0xe8` | the same function at `0x359600` | `8B 83 E0 00 00 00 83 EC 0C` |
| the string tables' confirmed tick `+0xec` | the highest of the three ticks, `0x356f90` | `8B 54 24 04 8B 82 F0` |
| the hooked function | `CGameClient::UpdateAcknowledgedFramecount`, `0x54d870`, slot 51 of the vtable at `0x7b3128` | `56 53 83 EC 14 8B 5C 24 20` |

- **The lists and sub-channels sit 4 bytes earlier** than on Windows: `CNetChan`'s vtable is `0x7a7de8`, and what
  comes before `+0xa8` has the same offsets.
- **The client's object is one table on Linux.** `UpdateAcknowledgedFramecount` is in the first vtable, not in one of
  its own, so its slot is 51. The message handler is the object plus 4 here too: `CBaseServer::ConnectClient`
  (`0x36d540`) passes that to `NET_CreateNetChannel` (`0x4f21e0`).
- **String tables:** GCC gives a virtual destructor two slots, so every slot is one later than on Windows
  (`os::destructor_slots`): the container `0x7a6bb8`, the table `0x7a6b6c`.
- **In game** (WSL, software Vulkan, two hidden copies over loopback, 2026-12-23): the steps of
  `coop_savestates.ps1`, their waits in seconds instead of frames. 26 loads with 100 ms of lag and 26 with jitter
  and loss on top all worked, each sent the guest one full update, and the guest walked on until the host's
  script ended. In a game of its own, `cm_savestates.ps1` passed, and `splitscreen_savestates.cfg` put both players back.

## What the prototype of #1227 showed

`replay` is the channel kept and the tables added again; `full` has the single full update too.

Real online coop over loopback, hidden, `mp_coop_doors`, 60 fps, the guest walking and turning all the
time. The host saved once and loaded that savestate again and again.

| Run | Loads | Result |
|---|---|---|
| Plain load | 5 | The guest stays connected but stands still for good. Reliable data never drains, so later requests are turned away |
| Channel kept | 22 | One full update a load; the guest walks on |
| Channel kept, new entity classes after a load | 1, then the guest's game stopped | the string tables, above |
| Channel kept and tables added again, new classes after loads | 23 | Both sides pass, one full update a load |

- **The world went back:** the guest's `cl_showents` had the cube made after the save, and after the load
  the same 164 entities as before it.
- **Time:** the host's loads took 11 to 23 ms, except one of 474 ms (cause not looked into). The guest sees no
  loading screen.
- **Waiting for reliable data** took no frames in any run that kept the channel.
- **Not from savestates:** the guest's console printed `Bone access not allowed (entity 27:class
  C_NPC_Portal_FloorTurret)` when a turret was made after a load. A guest prints it for turrets made with no
  save or load at all, too (#1625: nine times in one run).

### A bad connection

`net_fakelag 50` in both copies is 100 ms there and back, over the same real sockets. **It acts on the
connection:** the guest's ping in `status` went from 41 to 140 ms, and with `net_fakeloss 3` and
`net_fakejitter 10` in both, `status` showed 4 to 16 % loss. A load every 1.5 s, the guest walking and turning all
the time, a new entity class every few loads; a trace wrote each game's view every frame.

| Connection | Mode | Loads | Connected | The guest's world is the loaded one after (median, worst) |
|---|---|---|---|---|
| no lag | replay | 20 | yes | 0.34 s, 0.44 s |
| 100 ms | replay | 30 | yes | 0.49 s, 0.51 s |
| 100 ms, jitter, loss | replay | 30 | yes | 0.51 s, 0.91 s |
| 100 ms | full | 28 | yes | 0.49 s, 0.53 s |
| 100 ms, jitter, loss | full | 28 | yes | 0.55 s, 0.85 s |

(In the two last runs the guest's script ended before the host's last two loads, which aren't counted.)

- **The guest keeps moving:** its own position never stood still for more than 50 ms, and it saw no
  loading screen.
- **What it sees:** the world from before the load for the time above, then one jump to the loaded state.
- **After the jump the world stands still for a moment.** Measured with a cube in the turning guest's hands,
  which moves all the time. From the load until the cube moved again:

  | Connection | replay | full |
  |---|---|---|
  | no lag | mostly no pause, once 0.7 s | no pause |
  | 100 ms | about 1.2 s | 0.5 to 0.65 s |
  | 100 ms, jitter, loss | not run | 0.55 to 0.8 s, once 1.3 s |

- **Why 0.34 s even without lag:** the full update of `mp_coop_doors` is 7.6 KB, 6.7 KB compressed, and goes
  out as 27 fragments (`net_showfragments 1`). `rate 100000` on the guest changed nothing. That
  the number of fragments a packet sets the time is **inferred**.
- **The slow load didn't come back:** in 217 loads the worst took 58 ms with everything around it, half of them under 20 ms. The 474 ms
  of the earlier run stays unexplained.

The open cases, each with 100 ms of lag, `full` (the first two in `replay` too, with the same result):

| Case | Result |
|---|---|
| The guest carries a cube over the save and three loads | It still holds it after each, at the saved place, and can put it down |
| The guest moved a portal after the save | Both portals are back at their saved places on the guest, entity and picture |
| The guest rides a funnel; loads while it rides, at its end, and once while it stands far away | It is back in the funnel each time and rides on. Its own view dips up to 14 units for about half a second |

## The client's own test (#1624)

`tests/game/coop_savestates.ps1`, two hidden copies over loopback, `net_fakelag 50` in both, `mp_coop_doors`,
one savestate loaded every 1.5 s while the guest walks in a circle:

| Connection | Loads | Full updates sent to the guest | Guest |
|---|---|---|---|
| 100 ms | 26, six of them in pairs 8 frames apart | 26 | connected, never stood still |
| 100 ms, jitter 10, loss 3 | 26, six of them in pairs 8 frames apart | 26 | connected, never stood still |

- The second load of a pair waited until the guest had the first one's full update.
- **The host's own client stays off the sockets.** In a real game it uses the engine's queue in memory, which a load
  takes back with the rest. With `net_usesocketsforloopback 1` before `map` it goes over a socket, with
  `net_fakelag` too, so its confirmations from before a load arrive after it: once it got a second full update
  (`can't find frame from tick 5189`), and later in that run, right after the second load of a pair, the host's client
  ended with `Host_Error: Update self-referencing, connection dropped.` Most likely one of them named a tick the new
  timeline had just reached; 480 more loads in quick pairs, half of them each way, didn't show it again. The host's
  scripts set the variable once the level is loaded.
- A load after the guest's game had ended was refused after two seconds, as it should be.

## The issue's other questions

- **Agreement:** the engine needs none; the guest can't tell a load from a lost connection catching up.
  A message on the coop link is still worth having, sent as the load starts, so the guest's game can put
  back its own timer and splits and say whose savestate was loaded. The guest asking for a save or load can use
  `p2sr_coop_ask`, as Guest bookmarks do. That message is reliable data, so step 2 covers it.
- **What can be reused:** `KeptMemory`, the savestate service's wait before an operation, the coop link
  with its host-permission row (Guest bookmarks), and the bridge's connection reading. The recorded partner
  has nothing that is needed here.
- **Legality:** unchanged. Practice only, on a start with instant savestates, for the host. The guest needs
  neither.

## What a feature has to refuse

- A savestate from before the guest joined or rejoined: the channel must be the same object with the same
  connect time (`+0xa8` *older*).
- A guest without the client, as the issue asks. The engine side doesn't need it.
- A load while reliable data doesn't drain in about two seconds.

## Not verified

- Steam's transport, and a guest on another computer.
- The guest's sounds across a load, and a cube or portal of the host's.

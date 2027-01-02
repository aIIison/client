# Coop lobby: the match session, KeyValues and Steam invites

Task #143. What the client's coop lobby (`src/frontend/match_lobby.*`, `src/engine/key_values.*`)
relies on in `matchmaking.dll`, `client.dll`, `vstdlib.dll` and `steam_api.dll`.
Background on coop sessions and partners: [coop.md](coop.md). Format: [README](README.md).

There are **no byte signatures** here. Everything is reached through a `CreateInterface` name,
a vtable slot, or a named export, so a game update that moves code doesn't break it; one that
reorders an interface would. Each fact below was checked statically on Windows. Nothing here
was seen in a real two-player session on the analysis machine: inviting and joining need a
second Steam account, and the friend test steps are in the PR.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/matchmaking.dll` | `3173517b0fe3055b44ba5d1ca4ecd69ebec1f073bf918d3c615bac625c7a280e` | image base `0x10000000`; RTTI present |
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | same file as in coop.md |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | same file as in coop.md |
| Windows | `bin/steam_api.dll` | `25a1975363e587f7c64eee7cf2fdcb02eb7511e178f1ae0b38783322a2bd6339` | export table only |

All were copied to `research/rea/bin/` and only the copies were opened.

Evidence bundles (gitignored): `research/rea/coop_lobby_matchmaking.evidence.json`,
`research/rea/coop_lobby_matchmaking_join.evidence.json` (a superset of the first) and
`research/rea/coop_lobby_client.evidence.json`. Evidence ids below are the first 12 hex digits
of REA's `ev_...` ids.

Linux (#219): checked in IDA 9 (idalib) on `portal2/bin/linux32/matchmaking.so`
(`7d3ada29db7fc7e4`, first 16), `bin/linux32/libvstdlib.so` (`e75a31ddabdd225d`) and
`bin/linux32/libsteam_api.so` (`43fc556d8255dd17`); REA's Ghidra provider reads only PE files
on this host. Every slot is the Windows one except the Steam callback's two `Run` overloads,
which GCC keeps in declaration order. Each section has a **Linux** line. In the game (WSL,
Xvfb, hidden and muted, through `p2sr`) `tests/game/coop_lobby.cfg` passes: connected with
Steam, hosts `mp_coop_doors` with a Steam lobby, moves it to `mp_coop_race_2`, refuses Start
without a partner, and leaves.

## How the lobby uses the game

- **Host:** `IMatchFramework::CreateSession` with the client's own tree
  `system { network LIVE access private } game { mode <mode> map <map> } options { action create }`,
  `<mode>` being `coop_challenge` for a challenge mode chamber and `coop` for a campaign run
  (#390, [the campaign session](#the-campaign-session-coop)). The game makes a
  `CMatchSessionOnlineHost` and a private Steam lobby.
- **Change the chamber or the mode:** `IMatchSession::UpdateSessionSettings` with
  `update { game { mode <mode> map <map> } }`.
- **Invite:** Steam's flat API: `ISteamMatchmaking::InviteUserToLobby( lobby, friend )`, the lobby
  id being the session's `xuidReserve`; or the overlay's invite dialog
  (`ISteamFriends::ActivateGameOverlayInviteDialog`).
- **Accept from our screen:** `IMatchFramework::MatchSession` with
  `system { network LIVE } options { action joinsession sessionid <id> }`, the tree the stock
  `JoinInviteSession` builds. Accepting from the Steam overlay stays the game's own path.
- **Readiness:** the guest's `Portal2::ClientReadyToStart` command reaches the host as the event
  `Command::Portal2::ClientReadyToStart`. The host's `CBaseModPanel` would start the map at once;
  the client sets `ui_lobby_noautostart 1` while it hosts, so the host starts with
  `IMatchSession::Command( "Start" )` from the lobby's Start button.
- **Leave:** `IMatchFramework::CloseSession`.
- **State:** `IMatchSession::GetSessionSystemData` (`type`, `state`, `xuidReserve`) and
  `GetSessionSettings` (`system/network`, `game/mode`, `game/map`, `members/numMachines`,
  `members/machine1/player0/name`), read in place without changing a node.
- **Events:** a sink subscribed through `IMatchEventsSubscription::Subscribe`.

Every tree the client passes is built in its own fixed storage (`KeyValuesBuilder`) and is only
handed to calls that read or copy it; see [Who owns the trees](#who-owns-the-trees).

---

### IMatchFramework (MATCHFRAMEWORK_001)

- **Declared in:** `src/source_sdk/matchmaking/match_framework.h`.
- **Module:** `matchmaking.dll` (Windows); `matchmaking.so` (Linux, #219)
- **Function:** the match framework, `IMatchFramework`, exported through `CreateInterface` as
  `MATCHFRAMEWORK_001`. Vtable `0x10043ac4`: slots 0 to 7 are `IAppSystem`, 8 `RunFrame`
  (`0x10010a70`), 10 `GetEventsSubscription` (returns the `CMatchEventsSubscription` object at
  `0x10065630`), 11 `GetMatchTitle`, 12 `GetMatchSession` (`0x10019430`, returns `this+8`),
  15 `CreateSession` (`0x100106e0`), 16 `MatchSession` (`0x10010770`), 17 `AcceptInvite`
  (`0x1001b470`, empty), 18 `CloseSession` (`0x10010830`).
- **Used by:** `src/frontend/match_lobby.cpp: MatchLobby::connect`, `host`, `join`, `leave`,
  `session` (#143); `FinishedCourses::write` asks slot 12
  ([coop_campaign.md](coop_campaign.md), "The finished courses of a running hub").
- **Signature (Windows):** n/a: interface name and slots.
- **Signature (Linux):** the same slots. `CMatchFramework`'s primary vtable is `0x864d4`
  (offset 0, typeinfo `0x864ac`): 10 (`0x3bcc0`) returns the events subscription object, 12
  (`0x3bef0`) returns `this+8`, 15 (`0x3bf00`) creates an offline or online session from
  `system/network` and closes the old one through slot 18, 16 (`0x3bfb0`) handles
  `joinsession` / `joininvitesession`, 18 (`0x3c090`) destroys the session and broadcasts
  `OnMatchSessionUpdate state closed`. No destructor pair: `IAppSystem` has no virtual
  destructor.
- **Matches:** n/a.
- **How found:** the string `MATCHFRAMEWORK_001` leads to the interface registration and the
  vtable. Each slot's body was decompiled: `CreateSession` reads `system/network` and makes
  `CMatchSessionOnlineHost` (`FUN_10015000`) for anything but `offline`; `MatchSession` reads
  `options/action` and for `joinsession` makes `CMatchSessionOnlineClient` (ctor `0x1001a1d0`);
  `CloseSession` deletes the current session. The framework's own event handler
  (`0x10010890`, secondary vtable `0x10043abc`) handles `OnSteamOverlayCall::LobbyJoin` and
  `mmF->CloseSession` with these same slots.
- **Evidence:** vtable bytes `ev_80ddec3d0554`, getter bytes `ev_e992237ac913`,
  `MatchSession` `ev_5db550f5dab5` / `ev_466d81234967`, `CreateSession` and the host
  session `ev_af202f11e45d`, framework events `ev_821cbdd34ad3`.
- **Confidence:** observed.
- **Status:** verified (Windows, static).
- **Risks:** a reordered `IMatchFramework` would call the wrong slot. The interface version
  string would change with it, so `create_interface` would return null and the row would
  turn unavailable with a reason in `p2sr_status`.

### IMatchEventsSubscription (Subscribe, Unsubscribe)

- **Module:** `matchmaking.dll`
- **Function:** `CMatchEventsSubscription`, vtable `0x100424a4`: 0 `Subscribe( sink )`
  (`0x10007f40`), 1 `Unsubscribe( sink )` (`0x10007da0`), 2 `BroadcastEvent( event )`
  (`0x10008040`). `BroadcastEvent` calls each sink's slot 0 (`OnEvent( KeyValues* )`) and then
  deletes the event, queueing it if a broadcast is already running. So a sink must not keep the
  event after `OnEvent` returns.
- **Used by:** `MatchLobby::connect` / `remove`, the sink `MatchLobby::OnEvent` (one-slot vtable).
- **Signature (Windows / Linux):** n/a. **Linux:** `CMatchEventsSubscription`'s vtable
  (`0x8c498`): slot 0 (`0x5e420`) adds a sink or counts it again, slot 1 (`0x5e130`) counts it
  down and removes it at 0; the framework broadcasts through slot 2 (`+8`).
- **Matches:** n/a.
- **How found:** `GetEventsSubscription`'s object `0x10065630` and its vtable; the three bodies decompiled.
- **Evidence:** `ev_6a8cdd2b1697`.
- **Confidence:** observed.
- **Status:** verified (Windows, static).
- **Risks:** the sink is removed in `MatchLobby::remove( )` only while `matchmaking.dll` is still
  loaded (at shutdown it may be gone).

### IMatchSession (GetSessionSystemData, GetSessionSettings, UpdateSessionSettings, Command)

- **Module:** `matchmaking.dll`
- **Function:** `IMatchSession`, the host session's vtable `0x1004530c` (client `0x10045cc0`,
  offline `0x100457c8`): 0 `GetSessionSystemData` (`0x10014180`: `type`, `state` `lobby` or
  `game`, `xuidHost`, `xuidReserve` = the Steam lobby id), 1 `GetSessionSettings` (`this+8`),
  2 `UpdateSessionSettings` (`0x10014240`: merges an `update` / `delete` tree once the session
  is created; the caller deletes the tree), 3 `Command` (`0x10015fe0`: a command with no `run`
  key, or `run local`, runs locally (`0x10015440`), where `Start` in the lobby state goes to
  `0x100144f0` and starts the game; otherwise it broadcasts `Command::<name>` from a copy).
- **Used by:** `MatchLobby::refresh`, `read_session`, `host` (change of map), `start`.
- **Signature (Windows / Linux):** n/a. **Linux:** `CMatchSessionOfflineCustom`'s vtable
  (`0x87044`): 0 `GetSessionSystemData` (`0x3e940`, null offline), 1 `GetSessionSettings`
  (`0x3dba0`, `this+8`), 2 `UpdateSessionSettings` (`0x3dbf0`, applies the update to the
  settings), 3 `Command` (`0x3e4e0`, `Start` and the broadcast `Command::%s`). No destructor
  pair at the top.
- **Matches:** n/a.
- **How found:** `GetMatchSession` returns the session; its vtables were found from the
  constructors that `CreateSession` and `MatchSession` call. Each slot decompiled.
- **Evidence:** `ev_af202f11e45d`, `ev_534530c5487b`, `ev_d5da3bef1ed5`.
- **Confidence:** observed for the host session; the client (guest) session's first four slots
  are the same interface (inferred from the shared `IMatchSession` base and its vtable layout).
- **Status:** verified (Windows, static).
- **Risks:** as for the framework.

### OnMatchSessionUpdate and the session errors

- **Module:** `matchmaking.dll`
- **Function:** the client session's event handler (`0x10019a30`) turns a system error into
  `OnMatchSessionUpdate { state error }`; `created` and `ready` come from `0x10019650`. The
  title settings code (`0x10002ec0`) sets `mode coop` / `coop_challenge` and puts the map
  `default` in the lobby on `mp_coop_lobby_3` / `mp_coop_start`; the title's event handler
  (`0x10001b00`) only updates settings when machines connect.
- **Used by:** `MatchLobby::on_event` (error closes the session after a frame and reports it;
  `OnPlayerMachinesConnected` / `Disconnected`, `OnPlayerUpdated` / `Removed` re-read the state).
- **Signature:** n/a (event names).
- **Matches:** n/a.
- **How found:** the strings `OnMatchSessionUpdate` and `error` in `matchmaking.dll`, their
  references.
- **Evidence:** `ev_7e602d1b6e0e`, `ev_39d13341b5bb`, `ev_80244059d5ce`, strings `ev_e6c66d2492bd`.
- **Confidence:** observed.
- **Status:** verified (Windows, static).
- **Risks:** an unknown state is ignored.

### OnEngineDisconnectReason: why the engine left a map (#1383)

- **Module:** `engine.dll` (Windows), copied to `research/rea/bin/partner-left-1383/` (SHA-256
  `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f`); `server.dll` alongside
  (`012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad`).
- **Function:** `0x10166d30` (the engine's "disconnect with a reason") formats the reason,
  prints it when asked, drops a leading `Disconnect: ` and posts the match event
  `OnEngineDisconnectReason { reason "<text>" }` through the match framework's events (framework
  slot 10, `GetEventsSubscription`, then its slot 2, the broadcast), the same subscription
  `MatchLobby` already listens to. Its callers include:
  - `CL_ReadPackets` (`0x10097520`, string `cl_main.cpp`): a guest whose server stops answering
    gets `Connection to server timed out.`; a server that closed the connection gets
    `Server shutting down`.
  - the server's disconnect message (`0x101e6df0`, `0x101e6ed0`): `Disconnect: %s.` with the
    server's text, so the event reads e.g. `Server shutting down.` (a host that quit).
  - the `disconnect` console command (`0x1019a800`): only with an argument, the argument
    itself; a plain `disconnect` (the pause menu's exit, `CloseSession`'s own) posts nothing.
  - the command limit of a player: `#GameUI_Disconnect_TooManyCommands`
    ([coop.md](coop.md), "The taunt that ends the game").
- **In the log:** `known_reasons` in `src/frontend/match_lobby.cpp` has these texts, and others that
  read as a reason among the strings of `engine.dll` (`ev_5361ae4b7feb`, `ev_b1a22957c99a`). Whether
  each of those others reaches the event isn't traced.
- **And the server:** `CPortalMPGameRules` (`server.dll`, string `disconnect "Partner
  disconnected"` at `0x1066c8e4`, referenced from `0x10350e55` and `0x1035b029`, the function at
  `0x10350a70` noted in [coop.md](coop.md) for #800) sends the remaining player that command when
  its partner drops, so the host's event reads `Partner disconnected`. The engine refuses that command from a server, so the
  client's `leave_without_partner` types it ([coop.md](coop.md), "A partner who is gone").
- **Used by:** `src/frontend/match_lobby.cpp: MatchLobby::on_event` and
  `MatchLobby::disconnect_reason` (prefix match without case), then
  `src/features/coop/partner_return.cpp: route_after_disconnect`.
- **Signature (Windows / Linux):** n/a: an event name and key on an interface already in use,
  no byte signature or slot.
- **Linux (#1388):** the same event, key and texts, so `MatchLobby::disconnect_reason` needs no
  change. Checked in the installed `engine.so` (SHA-256
  `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8`) and `server.so` (the
  listen server a player's game loads, `portal2/bin/linux32/server.so`, SHA-256
  `ff9c09b4a49bbd6f4070e1aad97874a84315049384274341cff08ec95baaa15f`; `server_srv.so` is the
  dedicated server only):
  - `0x4016c0` is the same function: it formats the reason, prints it when asked, skips a
    leading `Disconnect: ` and posts `OnEngineDisconnectReason { reason "<text>" }` (framework
    slot 10, then its slot 2). Its callers include `CL_ReadPackets` (`0x3b89e0`, profiled under
    the name `CL_ReadPackets`), which passes `Connection to server timed out.` (`0x3b8d86`) and
    `Server shutting down` (`0x3b8bc6`), and the server's disconnect message (`0x5249e0`,
    `Disconnect: %s.`).
  - A second copy, `0x401790`, posts the event with an empty reason; nothing references it
    (no code or data reference), and an empty reason reads as `other` anyway.
  - `server.so` has `disconnect "Partner disconnected"` at `0xd1be80`, referenced twice
    (`0x55cd36`, `0x995dd5`), like the two references in `server.dll`.
- **Matches:** one string each (`OnEngineDisconnectReason` in `engine.dll` at `0x10380230`, one
  reference; in `engine.so` at `0x79202d`, referenced from the two functions above).
- **How found:** the string in `engine.dll`, its one reference, its callers; the timeout and
  shutdown strings' references; the server's string and its references. Linux: the same steps
  in IDA (REA's Ghidra provider on Windows opens PE files only, so it can't load the ELF files).
- **Evidence:** `research/rea/partner-left-1383-engine.evidence.json` (`ev_0788aa06f7b3`,
  callers `ev_514d2e04080e`, `CL_ReadPackets` `ev_d40c954e6c89`, the command and server message
  `ev_44ef20002eb8`), `research/rea/partner-left-1383-server.evidence.json` (`ev_ccf97ede5e8e`,
  `ev_be99f4bf67c6`).
- **Linux (#2013).** In `tests/game/coop_partner_left.cfg` the server shutdown command left the
  lobby closed. The partner disconnect command reopened it with the player still hosting Doors.
  These were simulated reasons. A real partner leaving needs two accounts.
- **Confidence:** observed on Windows and Linux: in the code, and in game for the command path.
- **Risks:** a reason the game words differently is `other`: the main menu, as before. The
  `client.dll` handling of the event (the stock message box) wasn't analysed: Ghidra times out
  on that file (engine_events.md).

### The campaign session (coop)

- **Module:** `matchmaking.dll` (Windows, the same file as above, copied again for #390 to
  `research/rea/bin390/`; SHA-256 unchanged)
- **Function:** the title's settings update (`0x10002ec0`) reads `game/map` and `game/mode`.
  For `coop` and `coop_challenge` it only fills in a map when the session's map is `default`, the
  session is the current one and `game/state` is `lobby`: `mp_coop_lobby_3` for `coop_challenge`
  or when the session's `game/mp_coop_start` flag is set, `mp_coop_start` otherwise (for `sp` it
  fills in `sp_a1_intro1`). Every other map is left as it is. The strings it compares with are
  `coop` at `0x1003fe60` and `coop_challenge` at `0x1003fdcc` (bytes read). So a session created
  with `mode coop map mp_coop_start` keeps the Calibration Course, and the host's `Start`
  (`0x100144f0`: `update { system { lock starting } }`, then the game's start for both
  machines) loads it for both players as a campaign map, not a challenge mode chamber. A level
  load sets `sv_bonus_challenge` from the session's mode, which is why the client also switches a
  hosted `coop_challenge` session to `coop` before it changes level to a campaign run's first map
  (`fullgame_screen_client.cpp`), and `MapStart::start_map` still sets `sv_bonus_challenge 0` once the level
  started.
- **Used by:** `MatchLobby::host( map, lobby_mode_t::campaign )` and `MatchLobby::session_text`
  (`src/frontend/match_lobby.*`); the coop lobby's campaign run, opened from the Fullgame screen
  (`src/features/coop/`, `src/features/fullgame/`).
- **Signature (Windows / Linux):** n/a (a session setting, no new slot or byte signature; the
  slots are the ones above).
- **Matches:** n/a.
- **How found:** the string `mp_coop_start` in `matchmaking.dll` to `0x10002ec0`, decompiled;
  the two mode strings read with `read_bytes`; `Start`'s body (`0x100144f0`) decompiled.
- **Evidence:** `research/rea/coop_fullgame_start.evidence.json`: `0x10002ec0`
  `ev_23034c374ee2`, the mode strings `ev_8c3d228fb1ad`, `Start` `ev_f569c24ceb48`, strings
  `ev_47da9fd2a579`.
- **Confidence:** observed (the map rule); the `sv_bonus_challenge` part is the existing
  observation of #140 and #168 in `MapStart::start_map`.
- **Status:** verified (Windows, static). In game, `tests/game/coop_fullgame_start.cfg` checks the
  host side: the lobby hosts `mode coop` on `mp_coop_start`, and a splitscreen run started from
  the Fullgame screen loads it out of challenge mode with the fullgame timer running. Start with a
  real online partner needs a second Steam account (asked of the human on #390).
- **Risks:** a game update that rewrote named maps in the title code would load another map; the
  fullgame timer's start rule (on `mp_coop_start`) would then not fire, and the run shows as not
  started rather than wrong.

### Command::Portal2::ClientReadyToStart and ui_lobby_noautostart

- **Module:** `client.dll`
- **Function:** the guest's `CBaseModPanel` code (`0x102faa90`) runs the session command
  `Portal2::ClientReadyToStart` when it is ready to load. On the host, `CBaseModPanel`'s match
  event handler (`0x10302730`) receives it as `Command::Portal2::ClientReadyToStart` and starts
  the map, unless the ConVar `ui_lobby_noautostart` is nonzero (it then warns
  `ui_lobby_noautostart prevented map start!` and returns). The ConVar is registered at
  `0x10700d67` (`push 2; push "0"; push "ui_lobby_noautostart"; mov ecx, 0x10a16c58; call`),
  so its flags are `2`, `FCVAR_DEVELOPMENTONLY`; the check reads its parent's `m_nValue`.
- **Used by:** `MatchLobby::on_event` (the guest's readiness), `MatchLobby::hold_auto_start`
  (`ui_lobby_noautostart 1` while hosting, `0` otherwise, through the engine's command runner),
  and `src/engine/bridge/bridge_install.cpp` (clears the development-only flag so the command reaches it).
- **Signature:** n/a (event and ConVar names).
- **Matches:** the ConVar's name is pushed once in `client.dll`.
- **How found:** the string `Command::Portal2::ClientReadyToStart` to `0x10302730`; the string
  `Portal2::ClientReadyToStart` to `0x102faa90`. The ConVar's registration was found by
  scanning the copied `client.dll` with a script for a `push` of the name's address
  (`0x107dad28`); REA's Ghidra analysis of `client.dll` is slow (see coop.md), so this step
  wasn't done in REA.
- **Evidence:** `ev_69a91dfe9b4e` (host handler, the ConVar check), `ev_f7ebfbc400a9` (guest
  ready), `CBaseModPanel` strings `ev_90bf64c8d3aa`; the ConVar's flags by script (above).
- **Confidence:** observed.
- **Status:** verified (Windows, static). Holding the auto start and starting with `Start` still
  needs a two-player session to be seen.
- **Risks:** if the guest's readiness never arrives (a stock guest that doesn't send it), Start
  stays disabled and the lobby says the partner is getting ready. Leaving the lobby or the
  client shutting down puts the ConVar back to 0, so the stock flow works again.

### Who owns the trees

- **Module:** `matchmaking.dll`
- **Function:** `CreateSession` and `MatchSession` copy the settings they get (the session
  constructors call `KeyValues::MakeCopy`, `0x1001f440`); `UpdateSessionSettings` merges and
  leaves the tree to the caller; `Command` reads it, copying it only to broadcast. The stock
  `JoinInviteSession` (`0x100103f0`) builds its tree from the text at `0x10042e40`
  (` system { network LIVE } options { action joinsession } `), sets `options/sessionid` as a
  uint64, calls `MatchSession` and deletes the tree itself.
- **Used by:** `KeyValuesBuilder` (`src/engine/key_values.h`): the client's trees live in its own
  fixed storage and are never freed by the game.
- **Signature:** n/a.
- **Matches:** n/a.
- **How found:** the client and host session constructors, `JoinInviteSession` and the template
  string's bytes.
- **Evidence:** `ev_466d81234967`, `ev_78c3305bd503` (constructors and `MakeCopy`), `ev_ee62f7c64e4b`
  (`JoinInviteSession`), `ev_ccc12ba59fea` (the template's bytes).
- **Confidence:** observed.
- **Status:** verified (Windows, static).
- **Risks:** a game update that kept a pointer into the caller's tree would read freed storage
  after the call; the copies are seen in this build only.

### KeyValues layout and IKeyValuesSystem

- **Module:** `matchmaking.dll` (its own KeyValues code), `vstdlib.dll` (`KeyValuesSystem`)
- **Function:** a `KeyValues` node is `0x24` bytes: `+0` key (low 24 bits the case-insensitive
  symbol, high 8 bits the low byte of the case-sensitive one), `+4` string, `+8` wide string,
  `+0xC` int / float / pointer, `+0x10` type, `+0x11` has escapes, `+0x12` the case-sensitive
  symbol's upper 16 bits, `+0x14` peer, `+0x18` sub, `+0x1C` chain, `+0x20` expression. Types:
  0 none, 1 string, 2 int, 3 float, 4 pointer, 5 wide string, 7 uint64 (the string pointer
  points to the 8 bytes). Its symbol table is `IKeyValuesSystem` from vstdlib's export
  `KeyValuesSystem`: slot 3 `GetSymbolForString( name, create )`, slot 4
  `GetStringForSymbol( symbol )`, slot 9 `GetSymbolForStringCaseSensitive( &case_insensitive,
  name, create )`. `GetString` (`0x100202a0`) turns a number node into a string in place, which
  is why the client reads values itself (`key_text`, `key_integer`, `key_uint64`).
- **Used by:** `src/engine/key_values.*`; `MatchLobby::connect` (the export and the slots 3, 4 and 9 are declared in
  `src/source_sdk/vstdlib/key_values_system.h`, the same on Linux, #219: `KeyValuesSystem( )` returns
  `0x64680`, `CKeyValuesSystem`'s vtable `0x46550` has 0 `RegisterSizeofKeyValues`, 3
  `GetSymbolForString( name, create )` (`0x22a70`), 4 `GetStringForSymbol` (`0x22a30`) and 9
  `GetSymbolForStringCaseSensitive` (`0x22cb0`), no destructor; `matchmaking.so` allocates
  `KeyValues` as 36 bytes and its constructor (`0x280c0`) writes the case-sensitive symbol's
  upper 16 bits at `+18`, as `KeyValues` reads them).
- **Signature:** n/a (export and slots).
- **Matches:** n/a.
- **How found:** `matchmaking.dll` imports `KeyValuesSystem` from vstdlib; its `GetName`
  (`0x1001e710`) calls slot 4, `FindKey` (`0x1001ef10`) slot 3 and compares the low 24 bits,
  the constructor (`0x1001eea0`) slot 9 and splits the case-sensitive symbol as above; the
  destructor (`0x1001e670`) frees the string fields and children.
- **Evidence:** `ev_f166abf06f46`, `ev_ec97d44129de`, `ev_70ef66f23002`, `ev_9a2b06c747fa`.
- **Confidence:** observed. `tests/test_coop_lobby.cpp` checks the client's builder and readers
  against this layout with a fake symbol table.
- **Status:** verified (Windows, static). The slot 9 call shape is observed from the
  constructor only; the client's first call to it at runtime is the in-game test.
- **Risks:** the `static_assert` on 36 bytes catches a layout change at build time, not a
  game change; a changed layout would show as an empty lobby state, not a crash, because every
  read checks for null and the node's type.

### CCallbackBase, a Steam callback

- **Declared in:** `src/source_sdk/steam/steam_api.h`. The compiler puts its slots in the same order as Valve's did;
  a unit test checks that.
- **Module:** `matchmaking.dll` (the model), `steam_api.dll` (registration)
- **Function:** a Steam callback object is `CCallbackBase`: vtable pointer, `+4` flags (uint8),
  `+8` the callback id. matchmaking's
  `CCallbackManual< CMatchSteamInviteListener, GameLobbyJoinRequested_t >` (a `CCallback`; vtable `0x10043d1c`,
  named by RTTI) has slot 0 `Run( data, io_failure, call )` (`ret 0x10`, calls slot 1),
  slot 1 `Run( data )`, slot 2 `GetCallbackSizeBytes` (returns `0x10`). MSVC puts the two
  `Run` overloads in reverse declaration order. `LobbyInvite_t` is callback 503 (three 64-bit
  ids, 24 bytes), from the public Steamworks headers that ship in Source SDK 2013
  (`public/steam/isteammatchmaking.h`).
- **Used by:** `MatchLobby::connect_steam`: the lobby's own callback object with that vtable
  shape, registered with `SteamAPI_RegisterCallback( callback, 503 )` and removed with
  `SteamAPI_UnregisterCallback`. It lists a friend's invite in the lobby's Invites section; the
  stock `GameLobbyJoinRequested_t` listener still handles the overlay's accept.
- **Signature (Windows):** n/a (slots 0 / 1 / 2 as above).
- **Signature (Linux):** the two `Run`s are the other way round (#219). `matchmaking.so`'s
  `CCallbackManual< CMatchSteamInviteListener, GameLobbyJoinRequested_t >` vtable (`0x86920`):
  0 `Run( data )` (`0x3c350`, calls the listener's member function), 1 `Run( data,
  io_failure, call )` (`0x3c4c0`, calls slot 0's function), 2 `GetCallbackSizeBytes`
  (`0x3c380`, returns 16), then the two destructors (3, 4), which Steam doesn't call. The
  `CCallbackImpl< 16 >` vtable (`0x86904`) has the same order with slot 0 pure.
- **Matches:** n/a.
- **How found:** REA's string search finds the listener's RTTI type name; from its type
  descriptor to the complete object locator and the vtable that follows it, then the three
  slots' bodies were disassembled. That last walk was done with a script on the copied file,
  not in REA.
- **Evidence:** strings `ev_78634c53bebc`, `ev_c90f34a1efbb`; the vtable and bodies by script.
- **Confidence:** observed for matchmaking's own object; that Steam calls the client's object
  the same way is inferred (same compiler, same `CCallbackBase`).
- **Status:** unverified at runtime: needs a real invite from a second account.
- **Risks:** a wrong slot would run the size function as `Run` or the other way round. The
  invite list is only an extra; the overlay's accept doesn't depend on it.

### Steam flat API exports

- **Declared in:** `src/source_sdk/steam/steam_api.h`.
- **Module:** `steam_api.dll` (Windows); `libsteam_api.so` (Linux, #219: every name above is
  a defined dynamic symbol, `nm -D --defined-only`, once each)
- **Function:** `SteamAPI_SteamFriends_v017`, `SteamAPI_SteamMatchmaking_v009`,
  `SteamAPI_SteamUtils_v010`, `SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog`,
  `_GetFriendCount`, `_GetFriendByIndex`, `_GetFriendPersonaName`, `_GetFriendPersonaState`,
  `_GetFriendGamePlayed`, `_RequestUserInformation`, `_GetSmallFriendAvatar`, `_GetMediumFriendAvatar`,
  `SteamAPI_ISteamUtils_GetImageSize`, `_GetImageRGBA`, `SteamAPI_ISteamMatchmaking_InviteUserToLobby`,
  `SteamAPI_ISteamUtils_IsOverlayEnabled`, `SteamAPI_RegisterCallback`,
  `SteamAPI_UnregisterCallback`; all `cdecl`.
- **Used by:** `MatchLobby` (friends list, invites, overlay, and `MatchLobby::avatar`, the Steam
  pictures of the invite list and of the boards' runners, #1091).
  `RequestUserInformation( id, false )` runs before `GetSmallFriendAvatar` so a user who isn't
  a friend gets a picture too (it is a no-op for a friend). `GetMediumFriendAvatar` is the main
  menu's player card (seen in the Windows export table; the Linux file wasn't checked for it). These are flat-API exports, so no
  vtable slot is involved and nothing differs per OS.
- **Signature:** n/a (exports by name).
- **Matches:** each name is in the export table once (1059 exports).
- **How found:** the copied file's PE export table, read with a script.
- **Evidence:** script output (no REA record; the export table is not code).
- **Confidence:** observed.
- **Status:** verified (Windows, static).
- **Risks:** a missing export leaves that action off (friends list empty, overlay button says
  so); the lobby still hosts and joins through matchmaking.

### client.dll LeaveLobby

- **Module:** `client.dll`
- **Function:** the stock lobby's `LeaveLobby` command (`0x1032dd20`, from the command handler
  `0x10365d90`) asks for confirmation in an online session. The client doesn't call it; it is
  why Leave closes the session through `CloseSession` directly.
- **Used by:** n/a (why the client's Leave doesn't go through the stock UI).
- **Evidence:** `ev_25fdb2fea000`, `ev_94200ed7c078`; the overlay join path in `client.dll`
  (`0x1034a3c0`, `Connecting to lobby`, `OnSteamOverlayCall::LobbyJoin`) `ev_8ac2c81a3a87`.
- **Confidence:** observed.
- **Status:** verified (Windows, static).
- **Risks:** none for the client.

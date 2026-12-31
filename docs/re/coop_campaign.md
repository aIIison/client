# The coop campaign's engine needs

What the recorded partner ([recorded_partner.md](../recorded_partner.md)) needs from the game for a coop campaign
run (#1419): whether the game holds a player, what a level change and a restart need of both robots, and a robot faded out
and in on this client alone.

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/server.dll` | `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` | read, and checked in game |
| Linux | `portal2/bin/linux32/server.so` | `ff9c09b4a49bbd6f4070e1aad97874a84315049384274341cff08ec95baaa15f` | read, and checked in game |
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | read, and checked in game |
| Linux | `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` | read, and checked in game |
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` | read with REA, checked in game |
| Linux | `portal2/bin/linux32/client.so` | `4fac338d52f587c0582eae527e6f1ecb000dbed19d160e75209b60bf3e603d76` | read with IDA, and run with the fade |

No evidence bundle was kept for either system: the addresses given for each fact are where to read it again.

## What holds a player

`EngineBridge::player_held( player )` tells whether the game holds a robot, from two fields of the server's player
entity: `FL_FROZEN` (`0x20`) in `m_fFlags`, or a `m_hViewEntity` whose entity is still there. A handle whose entity is
gone holds nobody. It reads both because `CBasePlayer::Spawn` clears the flags and not the view. `p2sr_debug_drive`
without arguments prints it for both robots. Without either field it is always false, with a `p2sr_status` line, and it is
false for a coop guest, who has no server.

| What the level does | Held | What tells it otherwise |
|---|---|---|
| A disassembler exit (below) | both, until its camera ends | the exit's manager before it, the change after it |
| The rides between the hub and the Art Therapy wing (`mp_coop_lobby_3`) | one robot at a time | |
| The credits (`mp_coop_credits`) | both | |
| A movie | no: it only sends the clients a command | `coop_level_transition` for a level's last one |
| `mp_coop_start`'s intro | no: the robots stand in a waiting room | `teleport_start`'s `m_bDisabled` is 1 until it ends |
| The end of courses 1 to 4: teambts, fan, wall_5, tbeam_end | no: the game blows both robots up | `m_lifeState` isn't 0, as after any death |
| Seven paint levels, Vault Entrance, 2paints_1bridge | no | the exit's manager, `coop_level_transition` |
| `mp_coop_paint_crazy_box` | no | `coop_level_transition` alone: it has no exit manager |

**Cameras.** `point_viewcontrol_multiplayer` freezes each player of its team (`target_team` 2 orange, 3 blue, -1 both) and
becomes their view; Disable undoes both. `point_viewcontrol` freezes only with spawnflag 4, which the credits' camera has.
Spawnflag 1 ends a camera by itself when its move does, spawnflag 2 sets the field of view. These cameras of the coop maps
are never enabled: `camera_ghostAnim` and `camera_bridge_door` in the hubs, `vault-camera_ghostAnim`, and the one in
2paints_1bridge.

**A disassembler exit's hold ends before the level does.** `mp_coop_start`, the ordinary levels of courses 1 to 4, seven
Art Therapy levels (bridge_catch, catapult_catch, laser_tbeam, paint_conversion, paint_rat_maze, separation_1,
tripleaxis) and the hub's ways out to a course use `blue-cam_botview` and `orange-cam_botview` (spawnflags 3):

1. `rl_start_exit`, and 0.65 s later the disassembler's own relay.
2. 0.1 s later the cameras go on, and 0.2 s after the relay `teleport_dis` moves the robots away.
3. The robot's animation ends, its camera goes off and the player is free again.
4. 1.25 s later comes the movie, and 2 s after the camera `TransitionFromMap( )`. On the hub's tracks 1, 2, 3, 4 and 6 it
   is 1 s and 1.5 s.

So whoever stops for a hold in an exit has to stay stopped until the level changed. The credits do the same: `EndCredits( )`
disables every camera at 9 s, the movie runs from 6.5 s and the way to the hub starts at 10 s. In local split screen
`camera_O` already goes off at 1 s.

**The rides** use `blue_hub_to_dlc_cam`, `orange_hub_to_dlc_cam`, `blue_dlc_to_hub_cam` and `orange_dlc_to_hub_cam`
(spawnflags 1); the end of the ride model's animation disables the camera.

**The intro.** `coop_intro` plays its movie, and its `OnPlaybackFinished`, one client's `end_movie`, enables the two
`trigger_teleport` named `teleport_start`, which bring the robots from (-11168 -4384) and (-11008 -4384) into the level.
With `developer` 1 or more the map skips the movie.

**The robots blown up.** `@relay_explode_bots_transition` runs `CoopGladosBlowUpBots( )` at once: it damages every living
player and sets a byte of the game rules that stops a respawn. The fade comes at 1 s, the movie at 2.4 s and
`TransitionFromMap( )` at 4 s. 2paints_1bridge (`@malfunction_end_rl`) fades at 2 s, plays the movie at 4 s and changes at
4.25 s.

### `m_fFlags` and `m_hViewEntity`

- **Declared in:** `src/source_sdk/server/entities.h`, `CBaseEntity` and `CBasePlayer`, found by name in the player's data
  map ([entity_fields.md](entity_fields.md)).
- **Module:** `server.dll`, `server.so`
- **Function:** the player's flags and the camera it looks through.

  | Field | Type | Windows | Linux |
  |---|---|---|---|
  | `m_fFlags` | integer | `0xcc` | `0xd4` |
  | `m_hViewEntity` | entity handle, -1 for none | `0xf00` | `0xf18` |

- **Used by:** `EngineBridge::player_held`.
- **Signature:** none, looked up by name. The offsets are what the lookup gives today.
- **What it leads to:** what writes them:

  | Function | Windows | Linux |
  |---|---|---|
  | `CBasePlayer::EnableControl`: `FL_FROZEN` off or on | `0x101e77a0` | `0x9313b0` |
  | `CBasePlayer::SetViewEntity` | `0x101f43a0` | `0x936340` |
  | `CBaseEntity::AddFlag` | `0x100f7af0` | `0x45aa40` |
  | `CBasePlayer::Spawn`: clears `m_fFlags` | not looked up | `0x93c530` |
  | `CTriggerCameraMultiplayer`: adds a player | `0x102785d0` | `0xaddff0` |
  | `CTriggerCameraMultiplayer::Enable` | `0x10278760` | `0xade370` |
  | `CTriggerCameraMultiplayer`: Disable, or one player's release | `0x10275320` | `0xad9d10` |
  | `CTriggerCamera::Enable` | `0x1027a6d0` | `0xad87e0` |
  | `PlayMovieForAllPlayers`: a client command alone | `0x10196960` | `0x88c710` |
  | `PlayLevelTransitionMovie`: the same | `0x10196ab0` | `0x88c8a0` |
  | `CoopGladosBlowUpBots`; its byte in the game rules is `+0x252` on Windows | `0x1034ea30` | not looked up |

- **Matches:** n/a, no signature.
- **How found:** the names in the data map: Windows its initialiser at `0x101f6f44`, Linux the entry at `0x11dbca4`. Then
  the code of the functions above and the entity lumps of the coop maps. The Windows starts of the two `Enable`
  functions come from a function list, their code wasn't read.
- **Confidence:** observed. **Status:** verified in both binaries, never read in a game.
- **Risks:** `FL_FROZEN` has other users: the end of a multiplayer game (Linux `0x55ba60`) freezes everybody, and
  `trigger_changelevel` does, which no coop map has. Not useful: `m_bShouldDrawPlayerWhileUsingViewEntity` (`0xf04`,
  `0xf1c`), `m_afPhysicsFlags` (`0xb9c`, `0xbb4`), and `FL_ATCONTROLS` (`0x40`): of the three places that set it on Linux
  one is `game_ui`'s and one `point_viewproxy`'s, which no coop map has, and the third wasn't identified.

## How a level counts both robots

No coop map has a `trigger_changelevel` or `point_changelevel`. A robot counts by touching a `trigger_playerteam` of its
team. The trigger asks whether it is a player and on which team, never whether it is alive, a bot or a split-screen
player; nobody votes. A `logic_coop_manager` keeps the two answers in `m_bPlayerStateA` and `m_bPlayerStateB` and fires
`OnChangeToAllTrue` once both are 1.

| Exit | Manager | A | B |
|---|---|---|---|
| Lifts | `coopman_exit_level`, in some levels behind a prefix | orange | blue |
| Hub, tracks 1, 2, 3, 4 and 6 (lifts) | `trackN-coopman_exit_level` | orange | blue |
| Hub, track 5 | `track5-man_fall` | blue | orange |
| Seven paint levels | `coop_man_start_transition` | blue | orange |
| Vault Entrance, by taunts | `vault-coopman_taunt` | orange | blue |

**Names with a prefix.** On laser_crusher and on every Art Therapy level but crazy_box, which has no such exit, the
exit's entities have the name of a map instance in front, whose number depends on the map: the manager is
`InstanceAuto45-coopman_exit_level` on separation_1 and `InstanceAuto8-coopman_exit_level` on laser_crusher. The lifts'
triggers, the cameras and the timer have the same one. So an entity of an exit is found by how its name ends.
`p2sr_debug_entity_field` compares whole names and needs the prefix.

**Lifts.** `blue-trigger_exit_lift` or `orange-trigger_exit_lift` closes that lift's doors, and the closed doors set the
robot's state. Leaving the lift before both are in takes it back. A robot in the other colour's
`trigger_disable_exit_lift` (104 by 104 units) turns that lift off, so a partner has to stay out of it. With both states 1
the two triggers are removed, and nothing the robots do matters any more. `timer_try_exit` then tries
`relay_exit_succeed` every second; GLaDOS may hold it, for 20 s at most. Then `rl_start_exit` runs the disassembler
(above). On Doors the lifts are at (-10904 -818 -60) for orange and (-10904 -1102 -60) for blue.

**The seven paint levels** are paint_come_along, paint_redirect, paint_bridge, paint_walljumps, paint_speed_fling,
paint_red_racer and paint_speed_catch. `blue_trigger_close` and `orange_trigger_close` set the states themselves, the
other way round than a lift. GLaDOS may hold the end as above. Then the floors open and the robots fall: 1.6 s later the
movie starts, and 0.25 s after it the level changes. A partner still placed at that point hangs in the air. On
paint_redirect the triggers hold (1968 80 0) for orange and (1960 688 0) for blue.

**Vault Entrance** (`mp_coop_paint_longjump_intro`) wants a taunt from each robot at the vault's camera; standing there
isn't enough. 2 s later `vault-movie_outro` plays, and only when a client's `end_movie` says it ended does the transition
movie start, with `TransitionToCredits( )` 1.5 s later.

**`mp_coop_paint_crazy_box`** has no exit manager: a scene of GLaDOS ends it. `movie_outro` (`dlc1_endmovie`) plays, and
as in Vault Entrance the end waits for a client's `end_movie`: then the transition movie starts at once, and
`TransitionFromMap( )` runs 1.5 s later.

**The hub** (`mp_coop_lobby_3`): with both states 1 a track's `trackN-rl_start_exit` starts the disassembler at once, as
GLaDOS holds nothing there. The movie and `TransitionToLevelFromHub( N )` come 1 s and 1.5 s after the camera went off, not
after the states (above). **Track 5** has no lifts: two `track5-team_fall` triggers, at (3264 3104 58) for orange and
(3552 3104 58) for blue, open the doors over a pit. Only once a player falls into a `trigger_once` at (3408 3104 -7970)
do the movie and the change come, 1 s and 1.5 s later, so players kept in place by teleports could stop it.
`track5-coopman_exit_level` exists, but nothing was found that sets it.

**The change** is the server's own: `TransitionFromMap( )` ends the level in `portal_stats_controller`, and
`RealTransitionFromMap( )` has `@command` run `changelevel <next>` 1.3 s later, or `go_to_hub` 1 s later after a course's
last level and `mp_coop_start`. `PlayLevelTransitionMovie` sends each player slot `playvideo_end_level_transition`, which
`coop_level_transition` comes from. With a player in challenge mode (the player's `+0xbb0` on Windows, `+0xbc8` on Linux,
above 0) it sends nothing outside the lobbies, `mp_coop_start` and the credits.

**The next level** starts once both slots answered `read_stats`, or at the first answer when
`mp_dev_wait_for_other_player` is 0 or on `mp_coop_community_hub`. Without an answer the game disconnects with "Partner
disconnected": after 100 s (`mp_wait_for_other_player_timeout`), or about 10 s when it finds fewer than two connections.

### `CTriggerPlayerTeam` and `CLogicCoopManager`

- **Declared in:** nothing; `EngineBridge::server_entity_field` reads the fields by name.
- **Module:** `server.dll`, `server.so`
- **Function:** the classes behind `trigger_playerteam` and `logic_coop_manager`.

  | Field | Windows | Linux |
  |---|---|---|
  | `CTriggerPlayerTeam::m_nTargetTeam` | `0x488` | `0x4a0` |
  | `CTriggerPlayerTeam::m_bTriggerOnce` | `0x48c` | `0x4a4` |
  | orange's start and end touch outputs | `0x490`, `0x4a8` | `0x4a8`, `0x4c0` |
  | blue's start and end touch outputs | `0x4c0`, `0x4d8` | `0x4d8`, `0x4f0` |
  | `CLogicCoopManager::m_bPlayerStateA`, `m_bPlayerStateB` | `0x3c0`, `0x3c1` | `0x3d8`, `0x3d9` |
  | `m_OnChangeToAllTrue`, `m_OnChangeToAnyTrue` | `0x35c`, `0x374` | `0x374`, `0x38c` |
  | game rules: blue's and orange's `read_stats` answer | `+0x1c81`, `+0x1c82` | `+0x1c7d`, `+0x1c7e` |

- **Used by:** nothing in the client: the manager is a logic entity without an edict, so `p2sr_debug_entity_field` doesn't
  find it.
- **Signature:** none.
- **What it leads to:**

  | Function | Windows | Linux |
  |---|---|---|
  | `CTriggerPlayerTeam::StartTouch` | `0x103f6d20` | `0xa3b2c0` |
  | `CTriggerPlayerTeam::EndTouch` | `0x103f6db0` | `0xa3b210` |
  | the manager's compare, which fires the outputs | `0x10197c30` | not located |
  | `read_stats`' handler | `0x10351c90` | `0x561c80` |
  | the start it calls (`StartRun`, [coop.md](coop.md)) | `0x10351a20` | `0x561b50` |
  | the wait for the other player | `0x1035afa0` | `0x995d50` |
  | the check for a player that isn't connecting | `0x1035b090`, set at `0x1035f1f0` | not looked up |

- **Matches:** n/a, no signature.
- **How found:** the data maps, the functions' code, the maps' entity lumps and `mp_coop_transition_list.nut`.
- **Confidence:** observed. **Status:** verified in both binaries, never read in a game.
- **Risks:** a manager found by the name `coopman_exit_level` alone misses the levels with a prefix and the seven paint
  levels, and A isn't always orange.

## The hub's restart

`mp_restart_level` and `restart_level` are no console commands but strings the server's
`CPortal_Player::ClientCommand` compares. Neither asks which player sends it, whether it is the host, for cheats or for the
map; only the pause menu hides Restart in the hub. Both make the running server load the same map again. That path has no
new game, no `connect_splitscreen` and no disconnect, so the session and the split-screen player should stay. One
restart is taken for each load.

The client sends **`mp_restart_level`** (`restart::level_command`), which first saves both players' statistics.
`restart_level` also puts `sv_bonus_challenge` back to its default, which ends challenge mode, and writes research data.

**What a restart can skip.** `mp_coop_lobby.nut`'s `OpenHUBAreas( )` shows a course's reveal once and then sets the
course's bit in the global state `glados_spoken_flags2` (course n is bit n-1, so course 5 is bit 4). A level change should
keep global states; that wasn't traced. The next time the hub opens the quick way: `counter_return_to_hub` instead of
`counter_choose_course`. The bit is set only once both robots fell through the `trigger_run_script` under the hub's spawns
(3872 to 3968, 3296 to 3552, z 584 to 592), through `coop_man_enter_hub` and `relay_enter_hub`. A restart before that skips
nothing.

**How a restart skips Rat Maze's taunt.** At every start the level makes both robots taunt together: once both have left
their tubes (server tick 445), `EarnTaunt(3)` runs `mp_earn_taunt rps`, and each player's game answers with
`taunt_auto rps`, whether the taunt is new or not. The server (`0x10366450`) ignores that for a robot that is in a taunt
already, and without it the team taunt never comes about. A taunt of one's own in the tube would do, but the global states
`no_taunting_blue` and `no_taunting_orange` refuse it: the exit of the level before turns them on, and Rat Maze turns them
off only when the robots touch the floor under the tubes (tick 468, 1.5 to 1.6 seconds after
`ss_force_primary_fullscreen`). They outlive a level change, so after a restart from then on they are off in the tubes
too, and one robot that taunts before it lands gets both past it. `taunt_auto` itself doesn't look at them.

- **How found:** the level's entity lump, the server's code, and seven starts in one evening's demos (2026-12-31). In the
  one with a taunt at tick 411 the player moved again 1.3 seconds after the forced one; in the two others that went on
  long enough, after 4.9 seconds.
- **Confidence:** the code and the ticks are observed. That a taunt in the tube is refused without the restart is inferred.

**A local split-screen hub takes the "all finished" way.** When a level starts with a split-screen player, the
game rules mark every map as finished. The highest active course is then 7, and from 6 on `OpenHUBAreas( )` sets
`counter_return_to_hub` to 6. So the game alone plays no reveal in Solo Co-op: seen in game, the counter got 6 at the first
start of the hub and after each restart. In a hub whose finished courses the client set (next part) the reveal plays, and
a restart should skip it as in an online hub.

## The finished courses of a running hub

`EngineBridge::set_finished_courses( count )` makes Solo Co-op's hub open as if only courses 1 to `count` (0 to 4) were
finished, so that it reveals course `count + 1`; 0 is the hub after the Calibration Course. `FinishedCourses::off` (-1) ends
that. The client changes the running game's list alone, right after `StartRun` marked every map and before the hub's script
reads it. It calls no function of the game but the one that tells of a match session, and sends nothing. When a match
session opens later, it puts the game's own marking back ("A session that opens later").

**The list.** One byte for each map in the game rules, `[2 players][6 courses][16 maps]`, blue first, course 1 at index 0. The
maps per course are 6, 8, 8, 9, 8 and 9; course 6 is Art Therapy. `mp_coop_start` isn't in it. The game sends the clients a
message of each change, so their own copy keeps every map finished. The rules are made again at every level load, which
clears the list.

**The order at a level's start.** Each client's `read_stats` answer fills its player's row. After both, the same call runs
`StartRun`, which in split screen marks everything and lets the robots go 1 s later. `OpenHUBAreas( )` runs once both fell
through the hub's trigger: tick 274 or 275 on Windows, with `player_spawn` at 201 or 202. `coop_man_set_course` gets both
robots at the floor (353 or 354) and triggers the `relay_glados_...` relays 1.25 s later, at 429. Not measured on Linux.

**What the hub makes of it.** `GetHighestActiveBranch` goes through courses 1 to 5. A course each of whose maps one or the
other player has makes the next one the highest, one with some of them itself, and with all five it is 7. So the list for
`count` courses gives `count + 1`. `OpenHUBAreas( )` sets `counter_choose_course` to it and then the course's bit in
`glados_spoken_flags2`, or `counter_return_to_hub` where the bit is set. The client leaves the bits alone.

| Highest course | Reveal (`logic_relay`) | A taunt it asks for |
|---|---|---|
| 1 | `relay_reveal_teambuilding` | none |
| 2 | `relay_reveal_fling` | `EarnTaunt(4)`, `laugh`, from `relay_glados_fling` |
| 3 | `relay_reveal_bridge` | `EarnTaunt(6)`, `teamtease`, from `relay_glados_bridge` |
| 4 | `relay_reveal_tbeam` | none |
| 5 | `relay_reveal_paint` | none |

`case_open_course` enables the reveal's relay and GLaDOS's, 10 ticks after `OpenHUBAreas( )`. GLaDOS's scene triggers
`relay_reveal_paint`. The other four wait for a robot: an unnamed `trigger_once` (hammerid 1674236), a thin wall across the
hub at x 4224 to 4232, sends `Trigger` to all of them at once, and only the enabled one runs. The robots land at x 3928. An
input to a disabled relay shows in `p2sr_debug_events` too, so only what the relay does tells that it ran.

**What acts on the list.** The game never copies it into the saved `MP.complete.*` values: every `write_stats` takes its value
from the function's argument. But `OpenHUBAreas( )` reads it and

- asks for a course's achievement for each player who has the whole course (`ACH.TEAM_BUILDING`, `ACH.MASS_AND_VELOCITY`,
  `ACH.HUG_NAME`, `ACH.EXCURSION_FUNNELS`), and with all five for `ACH.NEW_BLOOD` and `AV_SHIRT1`;
- gives the taunt `teamtease` from course 3 on when a player lacks course 2's last map, and `laugh` from course 2 on when a
  player lacks course 1's last map.

So the client leaves another map out for each player, blue the first and orange the second of every finished course. The hub
sees the course finished while neither player has it alone, and asks for no achievement. Both have each course's last map, so
that taunt rule gives none. The two taunts of the reveals of courses 2 and 3 are asked for all the same.

**Only without a match session.** Matchmaking asks one gate before it writes a player's statistic, award or taunt
(`matchmaking.dll` `0x10003110`, `matchmaking.so` `0x21e70`). It takes `IMatchFramework::GetMatchSession`, slot 12, and
without a session, or with the session's cheat mark, it lets only `GI.lesson.`, `CFG.` and `DLC.` values through. The console
says "Stats and achievements are disabled: cheats turned on in this app session" in both cases. The function returns the
framework's session pointer itself (`0x10019430`, Linux `0x3bef0`), so null is the sure sign. The client asks for it in the
call that writes the list and writes only on null; without the match framework the setter refuses to go on.
`MatchLobby::state( )` isn't enough: it is kept from the last event and shows online coop sessions alone.
`MatchLobby::any_session( )` asks the framework as well; `p2sr_coop_lobby` prints it, and `p2sr_expect_state match_session
0` ends a test script on it.

**A session that opens later.** The write is at about tick 130, `OpenHUBAreas( )` at 274, and the taunts of courses 2 and 3 are
asked for at 429, so the list matters for 5 s and more, and an instant savestate can bring that time back later. The client
itself can open a session in the hub: `MatchLobby::join` (an invite) and `MatchLobby::host` (the coop lobby) don't ask what
is running (a full run's session puts `LobbyGate` before them, below), and a new session has no cheat mark until `sv_cheats`
changes again. So once a list was written, the client asks
for a session before each server frame, before the script runs. On one it puts the game's own marking back where the list is
still exactly one of ours, and with every map finished `EarnTaunt` asks for nothing. The same happens when the client's hooks
come out. The rules are found through the server's own pointer, as each level has new ones.

Two things stay as they are. A taunt the script asked for in the last frame or two before the session opened may still be
on its way to the client, and can't be called back. And a session that opens before `OpenHUBAreas( )` finds the hub as the
game leaves it, which then asks for all six awards, as it does without the client.

**What stops a wrong write.** The client writes only on its own server, in split screen, on `mp_coop_lobby_3`, without a match
session, and only when all 192 bytes are exactly what the game's marking leaves. Otherwise the list stays, and in the hub
the console says why. Never use `mp_mark_all_maps_*`, `mp_mark_course_complete`, `erase_mp_progress` or the functions below
for this: they send `write_stats`, some of them zeros.

**The game's own writes.** At every split-screen level start, `StartRun` calls `SetAllMapsComplete`. That marks the list, tells
the clients with an `MPMapCompleted` message for each map, and sends each player `write_stats` commands with `MP.complete` = 1
for all 48 maps and `mp_coop_start`. Without a match session matchmaking refuses to save them. With one it would save them all:
a new session has no cheat mark, and it can open in a Solo Co-op level (an invite, the Steam overlay) or be left over from
before.

So the client keeps those commands back (`UnsavedMarks`, `src/engine/bridge/unsaved_marks.*`), session or not:

- They all go through `IVEngineServer::ClientCommandKeyValues`, slot 135 (engine.dll `0x10140bf0`, engine.so `0x588a80`). The
  engine owns the command: it puts it into a message whose destructor frees it (`0x101cb640`; `0x27c470`). A command that is kept
  back is freed the same way, through `IKeyValuesSystem` slot 2. Its values are numbers, without text of their own.
- Only while `StartRun` runs, and only a `write_stats` whose values are all `MP.complete.*`. One with others too, which
  the game doesn't send, goes through whole with a line in the console. The console commands, the progress reset and
  a map that the players really finish go through as before.
- The list and the messages stay as they are, as the hub needs both. The client's copy (`+0x19b5`, filled from the title data
  and then only by those messages, client.so `0x877b90`) is what the hub's level screens show (`0xd57840`, `0xd5a2b0`), and
  `coop_lobby_select_level` goes no further than the first map that isn't in it (`0x8782b0`). Without the messages, a player who
  hasn't finished coop would find those levels locked in Solo Co-op.

If the slot can't be hooked, everything stays as in the stock game, `p2sr_status` says so, and
`EngineBridge::marks_unsaved( )` is false.

### Do the marks outlive the map?

No, so nothing has to be put back before a lobby opens. It is enough that the map is left first.

| Where | Windows | Linux | What ends or refills it |
|---|---|---|---|
| the server's list, in `CPortalMPGameRules` | `+0x1bc1` | `+0x1bbd` | freed with the map: `CWorld`'s destructor deletes the rules (`0x1029e440`; `0xb0fbe0`), and theirs clears the server's pointer (`0x10353c10`; `0x55c6c0`). The next level makes new ones with an empty list |
| the client's copy, in its own rules | `+0x19b5` | `+0x19b5` | filled from the title data at a level's start and by the server's messages, and only read, by the hub's level screens: neither client has the text `write_stats` |
| the account's values in memory, matchmaking's title data | `PlayerLocal+176` | `+172` | lives as long as the game. Only Steam's answer (`0x1000eee0`) and `UpdatePlayerTitleData` (`0x1000f3c0`; `0x4bfc0`) write it |

- **The way to Steam.** `write_stats` from the server, over the player's own connection, to matchmaking's
  `Client::CmdKeyValues` (`0x10007120`; `0x4e730`), which calls `UpdatePlayerTitleData`. That asks the gate above first
  (`0x1000f582`; `0x4c09c`), before it changes the title data, marks it as changed or calls `SetStat`. So a refused write
  isn't kept for later. `write_awards` (`0x1000e6c0`) asks the same gate.
- **Who sends `MP.complete`.** The three functions that mark a map, a course or every map (table below), and the erase
  command in the player's `ClientCommand` (`0x103671f7`; `0x9a2dc1`). Each sends its arguments, never the list. Without a
  console command only two do: `StartRun` for every map, and a map's script for one (`0x103512b0`, registered for scripts).
- **Leaving a map.** The server's `LevelShutdown` (`0x1016fd00`; `0x8021f0`) clears the entity list, the world with it.
  Checked in a hidden Solo Co-op game on Windows: with `disconnect` the server's pointer to its rules went from an address
  to null. On Linux only read in the code.

**A full run's session** (`partner_session/`) relies on this:

- `LobbyGate` (`src/features/coop/`) lets `MatchLobby::host` and `join` through only when no level of the session is held.
  Otherwise the session ends, `disconnect` runs, and they go on at the main menu. After 20 s they are given up.
- What `StartRun` marks is never sent (`UnsavedMarks`, "The game's own writes"). Without that a session doesn't start.
- A match session that opens by itself (the overlay), or is there as a level starts, ends the full run with the next frame
  and leaves the map. Else a level finished with the partner would be saved.

`p2sr_debug_finished_courses <-1|0-4>` calls the setter (Practice mode alone), and `p2sr_coop_lobby saved` prints the saved
coop maps and taunts of this player without writing them. `tests/test_finished_courses.cpp` checks the lists with copies of
the game's readers, `tests/game/coop_campaign_courses.ps1` the hub and the saved values in the game.

### `CPortalMPGameRules::IsPlayerLevelComplete`

- **Declared in:** `src/source_sdk/server/game_rules.h`
- **Module:** `server.dll`, `server.so`
- **Function:** the script function that says whether a player has finished a course's map; `0x1034e8b0`, Linux `0x55b720`.
- **Used by:** `EngineBridge::set_finished_courses`, for the list's place. The client never calls it.
- **Signature:** Windows `55 8B EC 8B 0D [2: ? ? ? ?] 85 C9 75 04 32 C0 5D C3 8B 45 08 8B 55 0C 8D 04 40 8D 04 42 C1 E0 04 03 C1
  8B 4D 10 8A 84 08 [1: ? ? ? ?] 5D C3`; Linux `A1 [2: ? ? ? ?] 8B 54 24 04 85 C0 74 23 8D 0C 52 8B 54 24 08 8D 14 4A C1 E2 04 01 D0 8B
  54 24 0C 0F B6 84 02 [1: ? ? ? ?] C3`.
- **What it leads to:** `[1: ]` is the list's offset in the game rules: `0x1bc1`, Linux `0x1bbd`. Orange's row is 96 bytes
  further. `[2: ]` is the server's pointer to its game rules (`0x10845108` on Windows), null without a level. What reads and
  writes the list:

  | Function or field | Windows | Linux |
  |---|---|---|
  | marks every map (`SetAllMapsComplete`) | `0x10351380` | `0x561a10` |
  | marks one course | `0x10350e90` | `0x561770` |
  | marks one map | `0x10351070` | `0x562060` |
  | `GetHighestActiveBranch`'s body | `0x10350140` | `0x561160` |
  | whether either player has a course | `0x10350200` | `0x55c240` |
  | whether one player has a course | `0x10350250` | `0x55b690` |
  | the constructor's clearing of the list | `0x10353bc6` | `0x562756` |
  | maps per course, `int[6]` | `+0x1a84` | `+0x1a80` |

- **Matches:** one in each file.
- **How found:** the script registration of its name, then its code.
- **Confidence:** observed. **Status:** verified in both binaries, the write not yet seen in a game.
- **Risks:** its code holds the list's sizes, so another layout stops the signature from matching and the setter from
  going on. The lift's choice of the next level looks for the last map one or the other finished, so the maps left out at a
  course's start don't change it. Not known: whether `glados_spoken_flags2` outlives `restart_level`; if not, the reveal
  plays again.

### The restart's functions

- **Declared in:** nothing, the client sends the console line.
- **Module:** `server.dll`, `server.so`, `engine.dll`, `engine.so`
- **Function:**

  | Function | Windows | Linux |
  |---|---|---|
  | `CPortal_Player::ClientCommand` | `0x10366a00` | `0x9a2200` |
  | its `restart_level` | `0x10367158` | `0x9a2986`, body `0x9a2e7c` |
  | its `mp_restart_level` | `0x103670ea` | `0x9a2946` |
  | `sv_bonus_challenge`, the object `restart_level` resets | `0x108026b8`, by its place in the code | `0x12a6040`, registered in `0x3c4f40` |
  | `CVEngineServer::ChangeLevel` (engine) | `0x1013fec0` | `0x587710` |
  | `Host_Changelevel` (engine) | `0x10196490` | `0x4854a0` |
  | `CBaseServer::ReconnectClients` (engine) | `0x101460f0` | `0x36f0b0`, called from `0x5618a0` |
  | `CBaseClient::Disconnect` (engine): "leaving splitscreen" | `0x10065d20` | `0x3580d0` |
  | the split-screen removal queue (engine), the same text | `0x10145ab0` | `0x3692b0` |
  | `GetGladosSpokenFlags`, `AddGladosSpokenFlags` | `0x1034e920`, `0x1034e980` | not looked up |
  | a global state's counter | `0x101883e0` | not looked up |
  | `StartPlayerTransitionThinks`, which marks the maps | `0x10351a20` | `0x561b50` |
  | `SetAllMapsComplete` | `0x10351380` | `0x561a10` |
  | the finished maps of each player, in the game rules | `+0x1bc1`, `+0x1c21` | `+0x1bbd`, `+0x1c1d` |
  | `GetHighestActiveBranch` | `0x10350140` | `0x561160` |

- **Used by:** `src/features/run/restart.cpp` sends `mp_restart_level`.
- **Signature:** none.
- **What it leads to:** nothing further.
- **Matches:** n/a, no signature.
- **How found:** the command strings, "leaving splitscreen" and the spoken flags' name to their functions; the script
  and the hub's entity lump.
- **Confidence:** observed; the "all finished" way seen in game. **Status:** verified in both binaries where an address is
  given. In game `mp_restart_level` and `restart_level` in the hub (`tests/game/coop_campaign_hub_restart.cfg`), and
  `mp_restart_level` on Doors in split screen (`tests/game/coop_guest_restart.cfg`).
- **Risks:** a second restart during the load does nothing.

## How a player's model is faded

Every client entity has an **alpha property** (`CClientAlphaProperty`): the client's own record of the alpha, render
mode and render effect it draws the entity with. It isn't networked, and only the client's drawing reads it.
`PlayerFade` (`src/engine/bridge/player_fade.cpp`) sets that on the entities that draw a player: its model, the portal
gun it holds, that gun's clone and what it wears, a hat for example. Each gets render mode 2 (see-through, as the
ghost's) and its own alpha times the fade. `m_clrRender`, `m_nRenderMode` and `m_nRenderFX` are read and never written,
so the server, its packets, a demo and this client's commands are as without the fade.

**The alpha alone doesn't fade a robot evenly.** In render mode 2 the shader multiplies it by the alpha channel of the
model's texture. On the robots and their hats that is where the surface shines (`$phong`), not how solid it is: 4 to 12
of 255 on average for the bodies in every skin, 23 to 191 for the hats, and none at all on the portal gun, which is why
that one faded well. So a body was almost gone one frame into a fade. The alpha and the mode now only bring the model
into the see-through pass. `FadedModels` (`src/engine/world/faded_models.cpp`) then has the render thread copy the
picture, draws the model solid (`IVRenderView::SetBlend( 1 )`), and has the copy laid over it by as much as the model is
faded (`src/platform/scene_backdrop.cpp`). That is even for any material. When the picture can't be copied the
fade goes off for good, with both players whole and a `p2sr_status` line. A model drawn between the refusal and the next
frame is faded by its alpha.

This takes two methods of the model's `IClientRenderable`, in a copy of its class's table that only a faded entity
points at. Both have to be `client.dll`'s (`client.so`'s) own functions. That is known only once an entity is there, so
it is checked when a player first fades: if another plugin or a game update changed them, the fade goes off the same way
in that frame, before anything is drawn. The game's own table stays as it is, and an entity gets it back with its alpha.
While nobody is faded none of this runs and the copy of the picture is freed.

**A shadow can't be half there.** The one on the floor comes from a light's depth map (an `env_projectedtexture`), whose
pass knows no alpha: it asks for the model with `STUDIO_SHADOWDEPTHTEXTURE`. A model of which less than half is shown
isn't drawn there, so the shadow goes and comes halfway through.

Player 0 (blue) is client entity 1 and player 1 (orange) entity 2, in Solo Co-op, for a coop host and for a guest. In a
single-player map entity 2 is something else, so an entity is read and faded only when its client class is
`CPortal_Player`, and a gun only when it is `CWeaponPortalgun`. When either class, the client's entity list, a field
below, the gun's clone, what a player wears or the game's model drawing isn't found, the whole fade is off, with a
`p2sr_status` line.

The fade is set each frame on whichever entities are there. A gun the player lets go of is given back, and so is
everything when the fade in ends or the hooks are removed: the property then gets the entity's own effect, mode and alpha,
as the game's own setters leave it.

**A fade ends with its level.** The client's `LevelShutdown` ([engine_events.md](engine_events.md)) gives everything back
before the game's own runs, at a coop level change and a restart that loads the level too, and outside a level none
starts. So none reaches a single-player map or a demo. An instant restart loads no level and has no `LevelShutdown`:
`EngineBridge::savestate_frame` ends the fade itself, with the attempt and before the load. What wants a player faded in
the next level asks again once `map_loaded` came, or `restart` after an instant one.

**A savestate holds the alpha properties too**, as part of the client's heap ([savestates.md](savestates.md)), and the
fade's own state isn't in it. So after each load `PlayerFade::savestate_loaded` gives both players, the guns they hold
and the clones back once, and a fade that is on sets them again in the same frame. Without that, a gun saved while its
player was gone would stay unseen: nothing of the game was found that sets a clone's render mode back. It does nothing
until a player was faded for the first time.

### `C_BaseEntity::GetClientAlphaProperty`

- **Declared in:** `src/source_sdk/client/entities.h`: slot 9 on Windows, 10 on Linux.
- **Module:** `client.dll` (Windows), `client.so` (Linux)
- **Function:** returns the entity's alpha property. Windows `0x1006d1f0` (RVA `0x6d1f0`), the pointer at `+0x48c`.
  Linux `0x993690`, the pointer at `+0x478`.
- **Used by:** `player_fade.cpp` (#1419) and the ghost ([ghost.md](ghost.md)).
- **Signature:** none, a slot.
- **What it leads to:** the property below.
- **Matches:** n/a, no signature.
- **How found:** Windows: the slot known from the ghost, then its code. The colour proxy, SetRenderMode, SetRenderFX and
  the entity's reset all call through `+0x48c`. Linux: slot 10 of the vtables of `C_WeaponPortalgun`
  (`_ZTV17C_WeaponPortalgun`, `0x12d8720`) and `C_CombatWeaponClone` (`_ZTV19C_CombatWeaponClone`, `0x1229b3c`).
- **Confidence:** observed. **Status:** Windows verified in game; Linux verified in the binary.
- **Risks:** a game update that moves the slot breaks the ghost and the fade together.

### `IClientAlphaProperty` slots 1 and 2

- **Declared in:** `src/source_sdk/client/alpha_property.h`.
- **Module:** `client.dll`, `client.so`
- **Function:** `CClientAlphaProperty`'s vtable: Windows `0x10768818`, Linux `_ZTV20CClientAlphaProperty` at `0x1219b8c`
  (slot 0 at `0x1219b94`).

  | Slot | Function | Windows | Linux |
  |---|---|---|---|
  | 1 | SetAlphaModulation( alpha ): stores the byte at `+0xe` | `0x100dd470` | `0x9499f0` |
  | 2 | SetRenderFX( effect, mode, start, duration ): packs the effect (5 bits) and the mode (4 bits) into the word at `+0xa` | `0x100dd4e0` | `0x949a40` |

  Slot 2 keeps the effect's start and duration when the effect is the same and the start is `FLT_MAX`. The fade passes
  the entity's own effect and `FLT_MAX`, as the game's SetRenderMode does, so an effect never starts again. Both only
  store into the property.
- **Used by:** `player_fade.cpp` (#1419), `src/engine/world/player_model.cpp`.
- **Signature:** none, slots.
- **What it leads to:** `ComputeRenderAlpha` (Windows `0x100dda40`, Linux `0x94a110` with its helper `0x949cd0`), which
  is what the entity is drawn with: 255 in render mode 0 whatever the alpha byte is, 0 in modes 6 and 10, the alpha byte
  in the others. So the alpha alone shows nothing on a model in mode 0. On Windows the leaf system (`0x100e2e30`,
  `0x100e5de0`) drops an entity whose alpha is 0 and draws one below 255 in the see-through pass.
- **Matches:** n/a, no signature.
- **How found:** the class's RTTI name to its vtable on both, then each slot's code.
- **Confidence:** observed. **Status:** Windows verified in game; Linux verified in the binary.
- **Risks:** as above.

### `m_clrRender`, `m_nRenderMode` and `m_nRenderFX`

- **Declared in:** `src/source_sdk/client/entities.h`, `C_BaseEntity`, found by name in the client's own tables
  ([entity_fields.md](entity_fields.md)).
- **Module:** `client.dll`, `client.so`
- **Function:** the receive table of `DT_BaseEntity`, built at `0x10075bd0` on Windows and `0x996490` on Linux.
- **Used by:** `player_fade.cpp` (#1419), which only reads them.
- **Signature:** none, looked up by name.
- **What it leads to:**

  | Field | Windows | Linux |
  |---|---|---|
  | `m_clrRender` (alpha is the fourth byte) | `+0x6c` | `+0x58` |
  | `m_nRenderFX` (one byte) | `+0x352` | `+0x33e` |
  | `m_nRenderMode` (one byte) | `+0x353` | `+0x33f` |

- **Matches:** n/a, no signature.
- **How found:** the field names to the table.
- **Confidence:** observed. **Status:** Windows verified in game; Linux verified in the binary.
- **Risks:** when one isn't found the whole fade is off, with a `p2sr_status` line.

What else writes the alpha property:

- The proxy of `m_clrRender` (Windows `0x10075b80`, Linux `0x994c30`) calls slot 1 only when the alpha it received
  differs from the field's.
- SetRenderMode (Windows `0x10070220`, Linux `0x99cf20`) and SetRenderFX (`0x10070270`, `0x99cf70`) write the field and
  then the property. The entity's reset (`0x100770b0`, `0x999500`) makes a new property.
- **Seen in game on Windows, its code not found:** inside the client's own `FrameStageNotify( FRAME_RENDER_START )` a
  player's effect and mode on the property go back to the entity's own each frame. The alpha byte stays. So
  `EngineBridge::FrameStageNotify` sets the fade **after** the game's own has returned for that stage: nothing is drawn
  before it. Linux does the same in the same place, whether or not its client sets the mode back.

### `C_BaseCombatWeapon::clone_freed`

- **Declared in:** `src/source_sdk/client/entities.h`, `C_BaseCombatWeapon`.
- **Module:** `client.dll`, `client.so`
- **Function:** where a weapon frees its clone, in the function at Windows `0x1006bad0` and Linux `0x992780`. The gun
  in a robot's hands isn't drawn by the weapon but by a `C_CombatWeaponClone`, an entity of this client alone: with only
  the weapon faded, the gun stayed. The weapon's data-changed handler (Windows `0x1006c0f0`, Linux `0x9927c0`) makes the
  clone. The clone's update (Windows `0x10097f70`, Linux `0x9ce5c0`) copies the weapon's alpha byte each frame and never
  the render mode, so the clone needs a mode of its own.
- **Used by:** `C_BaseCombatWeapon::find_clone` for `player_fade.cpp` (#1419).
- **Signature (Windows):** `8B 86 [1: ? ? ? ?] 85 C0 74 0A 8D`, at `0x1006bad3`.
- **Signature (Linux):** `83 [1: ? ? ? ?] 85 C0 74 0C 8B 10 83 EC 0C 50 FF 52 2C`, at `0x992789`.
- **What it leads to:** mark 1 is the clone's offset in the weapon, 4 bytes: `0xe4c` on Windows and `0xe34` on Linux. Mark 1
  is 2 bytes into the Windows signature and 1 byte into the Linux one. The pointer there is null without a clone.
- **Matches:** one on each OS (`scripts/check_signatures.py`).
- **How found:** Windows: a listing of every client entity with its RTTI name showed the clone (vtable `0x1074ddd4`), and
  what makes it (`0x10097dd0`) showed where it is kept. Linux: `_ZTV19C_CombatWeaponClone` to the constructor
  (`0x9ce550`, which keeps the weapon at `+0xda0`) and its caller, which stores the clone at `+0xe34`. The clone's
  destructor (`0x9ce3e0`) sets that to 0 through `0x9925f0`.
- **Confidence:** observed. **Status:** the offset is verified in game on both.
- **Risks:** when it isn't found the whole fade is off, with a `p2sr_status` line. The clone is read only from an entity
  whose client class is the portal gun's.

### `C_BasePlayer::wearables_checked`

- **Declared in:** `src/source_sdk/client/entities.h`, `C_BasePlayer`.
- **Module:** `client.dll`, `client.so`
- **Function:** where the player's update goes through what it wears. Each hat or flag is a `C_EconWearable`, an entity of
  this client alone, and the player keeps their handles in a `CUtlVector`, four at most.
- **Used by:** `C_BasePlayer::find_wearables` for `player_fade.cpp` (#1419).
- **Signature (Windows):** `48 89 7D F4 89 45 EC 0F 88 ? ? ? ? 8B 8B [1: ? ? ? ?] 8D 04 81`, at `0x1027bca5`.
- **Signature (Linux):** `8B 83 [1: ? ? ? ?] 8B 0D ? ? ? ? 8B 04 B0 83 F8 FF 74 E7`, at `0xbac709`.
- **What it leads to:** mark 1 is the list's offset in the player, 4 bytes: `0x12e8` on Windows and `0x12cc` on Linux. Its
  count is 12 bytes further.
- **Matches:** one on each OS (`scripts/check_signatures.py`).
- **How found:** Linux: the function (`0xbac590`) that makes the `C_EconWearable`s (`CEconWearable`) and the loop in it
  over the list. Windows: the same loop in the same function.
- **Confidence:** observed. **Status:** the reads run in game on Windows, where the list was empty; Linux verified in the
  binary.
- **Risks:** when it isn't found the whole fade is off, with a `p2sr_status` line. A list longer than 8 is left alone.

### How a faded model is drawn

- **Declared in:** `src/source_sdk/client/renderable.h`, `src/source_sdk/client/entity_list.h`,
  `src/source_sdk/engine/render_view.h`.
- **Module:** `client.dll`, `client.so`, `engine.dll`, `engine.so`
- **Function:** the see-through pass (`DrawTranslucentRenderables`) puts a model in a batch when its
  `GetClientModelRenderable` returns something. Otherwise it sets the blend from the model's alpha and calls its
  `DrawModel( flags, instance )`. A faded model returns null, so it gets there.

  | Slot | Function | Windows | Linux |
  |---|---|---|---|
  | `IClientRenderable` 9 | DrawModel: player, gun's clone, wearable | `0x1027a620`, `0x10098230`, `0x101f9950` | `0xba8cb0`, `0x9cea20`, `0x7b38b0` |
  | `IClientRenderable` 44 | GetClientModelRenderable: the same three | `0x1027a5e0`, `0x100981e0`, `0x103e18a0` | `0xba8c00`, `0x9ce960`, `0x7b2c60` |
  | `VEngineRenderView013` 4 | SetBlend( blend ) | `0x10127480` | `0x59df80` |
  | `VEngineRenderView013` 5 | GetBlend( ) | `0x101274f0` | `0x59dff0` |
  | `VClientEntityList003` 4 | GetClientEntityFromHandle( handle ), the handle by value on Windows and by its address on Linux | `0x100ddc30` | `0x94a3f0` |

  The renderable's tables are at Windows `0x107bbdf4`, `0x1074dd1c` and `0x107978d4`, and Linux `0x12d4e1c`,
  `0x1229fc0` and `0x11f6d1c`; every entity has its renderable at `+4`. `STUDIO_RENDER` is `1` and
  `STUDIO_SHADOWDEPTHTEXTURE` `0x40000000` in `flags`.
- **Used by:** `faded_models.cpp` and `player_fade.cpp` (#1419).
- **Signature:** none, slots.
- **What it leads to:** nothing further.
- **Matches:** n/a, no signature.
- **How found:** the classes' RTTI names to their tables on both, then each slot's code; the interfaces by their names.
- **Confidence:** observed. **Status:** Windows verified in game; Linux verified in the binary.
- **Risks:** a game update that moves a slot breaks the fade, and the first two the ghost's model as well.

### The player's client class

- **Declared in:** `src/source_sdk/client/entities.h`, `C_Portal_Player::client_class`, found by the name `CPortal_Player`
  in the client's own list ([entity_fields.md](entity_fields.md)).
- **Module:** `client.dll`, `client.so`
- **Function:** what a player entity's `GetClientClass` returns, slot 2 of its `IClientNetworkable`
  ([coop.md](coop.md)). On Windows the class is `0x1093f3c4` and the function `0x10276880`.
- **Used by:** `CoopGuest::player_entity`, so everything that reads a player's client entity: a guest's HUD and events, the
  custom quickhud, the ghost's model and the fade.
- **Signature:** none, looked up by name.
- **What it leads to:** nothing further.
- **Matches:** n/a, no signature.
- **How found:** Windows: the name to the `ClientClass`, then the one function that returns it. It is in one table alone,
  that of `C_Portal_Player` at `+8` (RTTI), as the portal gun's is in its class's. Linux: not read; the name is there and
  the slot is the one the portal gun is told by.
- **Confidence:** observed. **Status:** verified in the Windows binary and in game on both, where only a player is faded.
- **Risks:** without the class no player's client entity is read, as none of its fields would be known either.

## Checked in game

Both systems, 2026-12-26, hidden, Solo Co-op (Linux in WSL without a graphics card; paint_redirect on Windows alone):

- `tests/game/coop_campaign_held.ps1`: a ride camera holds the robot it is for and lets it go; Calibration's intro holds
  nobody, its exit both until the movie.
- `tests/game/coop_campaign_exit.cfg` and `coop_campaign_exit_paint.cfg`: with orange alone in the exit of Doors and of
  paint_redirect the level stayed over 30 s, and with blue there too the next level started with both.
- `tests/game/coop_campaign_hub_restart.cfg`: `mp_restart_level` and `restart_level`, each from either robot, load the hub
  again and keep the session and orange. The hub opened the "all finished" way each time.
- `tests/game/coop_campaign_placed.cfg`: a robot **placed** each tick (`EngineBridge::place_player`), as the recorded partner
  is, counts in an exit. Out of the Calibration Course into the hub, and out of the hub into Doors, each level started with
  both. Whoever places a robot has to stop at the level change: placing goes on in the next level at the old spot.
- `tests/game/coop_campaign_courses.ps1`: with 1, 2 and 4 courses set (Windows 2 and 4) the hub reveals Course 2, 3 and 5,
  and `restart_level` then opens it the quick way. The 53 `MP.complete.*` and 16 taunts of both accounts are the same
  before, in and after the hub and in a new launch, and Steam's own statistics file is too. One account has no coop map
  finished and neither of the two taunts the reveals ask for, but it has the five course achievements. So for those the log
  counts: with the setter off the hub asks for them 12 times in the two starts, with it on never.
- In a build for that alone, which takes tick 200 for the start of a match session, the hub got the game's own marking back
  at that tick and opened the "all finished" way.

**The fade.** Windows, the same day, in Solo Co-op on Doors: `tests/game/coop_campaign_fade.ps1` while a demo records, and
`tests/game/coop_campaign_fade_loads.cfg`.

- Both robots fade out and in a frame at a time over 0.3 s (18 or 19 frames), each with its gun and the gun's clone.
- In a recording at 60 frames a second the body and the gun change by at most an eighth of themselves in a frame, both
  ways, and the shadow on the floor goes and comes with them. The test measures that. A hat's model faded the same way,
  with its shadow, as a prop taken for worn in a build for that alone: the hidden game's robots wear nothing.
- On every frame the render fields the client received for the robots and their guns, and the server's own for the
  robots, stay the same. The demo carries the same fields when it is played back, and shows nothing faded, though both
  robots were faded out when the level before it ended.
- An instant restart ends a fade. A savestate made while orange was gone brings it back whole, gun and all.
- Nothing under the game's install changed.
- The glitter of a hat from the player's inventory stays while the robot is gone: a particle effect is none of the entities
  above.

Linux, in WSL without a graphics card, the same two tests: whole robots and guns turn see-through and come back in the
recording, nothing sent or recorded changes, and the restart and the savestate end it as on Windows. Two checks of the
picture can't pass there. It draws 5 to 7 frames a second, so a fade is two to four of them. And the game keeps
`r_flashlightdepthtexture` at 0 there, also when set to 1, so no robot has a shadow: that the shadow goes and comes with
the fade was seen on Windows alone, and its slots for Linux are from the binary.

Still open: whether a guest's client gets `FL_FROZEN` for both robots, whether a camera removed while it is on leaves its
players frozen, and how the robots look dead at a course's end.

# The coop campaign's engine needs

What the recorded partner ([recorded_partner.md](../recorded_partner.md)) needs from the game for a coop campaign
run (#1419): whether the game holds a player, and what a level change and a restart need of both robots.

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/server.dll` | `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` | read, and checked in game |
| Linux | `portal2/bin/linux32/server.so` | `ff9c09b4a49bbd6f4070e1aad97874a84315049384274341cff08ec95baaa15f` | read, and checked in game |
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | read, and checked in game |
| Linux | `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` | read, and checked in game |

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

**A local split-screen hub takes the "all finished" way.** When a level starts with a split-screen player, the
game rules mark every map as finished. The highest active course is then 7, and from 6 on `OpenHUBAreas( )` sets
`counter_return_to_hub` to 6. So no reveal plays in Solo Co-op and there is nothing to skip: seen in game, the counter
got 6 at the first start of the hub and after each restart.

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
  | `SetAllMapsComplete` | `0x10351380` | not looked up |
  | the finished maps of each player, in the game rules | `+0x1bc1`, `+0x1c21` | `+0x1bbd`, `+0x1c1d` |
  | `GetHighestActiveBranch` | not looked up | `0x561160` |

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

Still open: whether a guest's client gets `FL_FROZEN` for both robots, whether a camera removed while it is on leaves its
players frozen, and how the robots look dead at a course's end.

# Practice savestates on the game's own saves, in challenge mode

Research spike #1196: can Practice savestates use the game's own `save` and `load` (as the file
fallback does today), work in challenge mode with the CM timer running, and need no launch-time
hook and no allocator change (#1019)? Static analysis only; no game was run. Related:
[savestates.md](savestates.md) (instant savestates, #619), [savestates_in_place.md](savestates_in_place.md)
(#1194), [practice.md](practice.md) (the file fallback and its redirect, #208),
[engine_events.md](engine_events.md) (the CM timer's statistic), [loads.md](loads.md) (load times).

## Verdict

**Partly confirmed by the prototype run (see "Prototype result"): the save, the load, the player
surviving and `sv_cheats` hold; the game's own CM statistics don't survive the load and need one
more write.** The static verdict was: **feasible, on both OSes in design, verified statically on
Windows only.** No new hook, no byte
patch and no allocator change is needed. Two values are written in game memory around a Practice
save and after its load, the same kind of write the client already does for the threading
cvars, teleports and `sv_bonus_challenge`:

| What blocks CM today | Why (evidence below) | What unblocks it |
|---|---|---|
| The save is refused | `CSaveRestore::SaveGameSlot` refuses a named save while `map_wants_save_disable` isn't 0; in CM the `portal_stats_controller`'s `OnLevelStart` input sets it to 1 | Write the cvar's value to 0 just before the save, and back right after |
| The player dies on load | `CPortal_Player::OnRestore` kills the player with `FLT_MAX` damage when the restored `m_iBonusChallenge` isn't 0, and sets `sv_cheats 1`. In CM a death reloads the whole map | Save the player with `m_iBonusChallenge` 0 (written just before the save, put back right after), and write it back to its CM value once the load is done |

Everything else CM keeps (seconds taken, portals, steps) is in the player's save data and comes
back with the load. The client keeps its own state (timer, splits, trigger progress, the CM
timer tracker) next to each savestate, as the instant savestates already do.

What it can't do:
- **It is slow:** a load of a save reloads the level. About 1.1 s stock and about 0.6 s with
  the load rows on ([loads.md](loads.md), savestates.md's table). No same-map fast path exists in
  the PC engine (question 5).
- **Online coop and split screen are out:** the engine refuses to save a game with more than one
  player slot (question 4).
- **Not restored:** client-side state (sounds already playing, particles, the viewmodel's
  animation, prediction), and anything the engine doesn't serialise (question 4).
- **Unverified:** the one timing question (question 2, "Open question") needs a prototype run.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | The current install. [practice.md](practice.md) and [savestates.md](savestates.md) were written against `49ac3268…`; their addresses differ from this build's (e.g. `SaveGameSlot` was `0x101a37d0`, is now `0x101a3a20`) |
| Windows | `portal2/bin/server.dll` | `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` | |
| Linux | `portal2/bin/linux32/server.so` | `ff9c09b4a49bbd6f…` | read in IDA for the kill on load only |

REA (Ghidra 12.2) opened copies in `research/rea/bin/1196/`; the game folder was only read.
Evidence bundle: `research/rea/1196-engine-save-savestates.json` (gitignored; also kept outside
the worktree). Evidence IDs below are the first 12 hex digits. Addresses are at the preferred
image base `0x10000000`.

## 1. The save block

### `SaveGameSlot` and its checks

- **Module:** `engine.dll`.
- **Function:** `CSaveRestore::SaveGameSlot( name, comment, onlyThisLevel, setMostRecent, … )`,
  `0x101a3a20` (RVA `0x1a3a20`), found from its VProf scope "SaveGameSlot" (`0x1038a7b0`) and the
  string "*** REJECTING: %s, due to map_wants_save_disable." (`0x1038a758`, one xref at
  `0x101a3ca1`). In order, it:
  1. returns 0 silently when the cvar at `[0x1068de24]` isn't 0. That ConVar is `save_disable`
     (registered at `0x10337240` with flags 0, default `"0"`);
  2. refuses a save named `quick` when an interface's slot `+0x150` says so (the console/no-quicksave
     case; not ours);
  3. sorts the name: `quick`, `autosave`, `community_autosave` and `autosavedangerous` are the game's
     own kinds; **any other name** (`p2sr_savestate_N`) is refused with the warning above while
     the ConVar at `[0x1068dfb4]` isn't 0. That ConVar is `map_wants_save_disable`, registered
     at `0x10337270` with **flags `0x4000`** (`FCVAR_CHEAT` in the public SDK 2013 `iconvar.h`)
     and default `"0"`;
  4. then saves: the entities' state is written synchronously inside this call
     (`SaveGameState`, `vtable +0x38`); only the file write goes to the async job.
- **The `save` command** (`0x101a3560`, its usage "save <savename> [wait]: save a game") checks
  the name and calls `0x101a3240`, which calls `CSaveRestore` slot 13 (`+0x34`, SaveGameSlot)
  directly. So the save happens when the console runs the `save` line, within that one command.
- **Before that, `IsValidSave`** (`0x101a0f50`) refuses "Can't save multiplayer games." when
  more than one player slot exists and the ConVar at `[0x1068e064]` (`save_multiplayer_override`,
  by its string) is 0; and refuses a dead player.
- **Evidence:** strings `ev_f8055256f42d`; `SaveGameSlot` `ev_8e01e4caf43e`; the two ConVar
  registrations `ev_ad40dd8642c7` and `ev_ebfb8412d07e`; the command `ev_263d6d430825`,
  `ev_83fda3b6f80c`; `IsValidSave` `ev_95d4ec4b2456`.
- **Confidence:** observed (static, Windows).

### Who sets `map_wants_save_disable`

- **Module:** `server.dll`. Three places reference the name (`0x105ebd4c`):
  - `0x103d6dc0` **sets it to 1** unless the game rules' slot 57 (`+0xe4`, `0x1034a410`) returns
    true. That slot returns `player->m_iBonusChallenge < 1`, i.e. "not in challenge mode". So it is
    set **only in challenge mode**. `0x103d6dc0` is reached from `0x103d6fc0`, the input function
    of `OnLevelStart`: the data description at `0x10798448` lists `OnLevelStart` → `0x103d6fc0` and
    `OnLevelEnd` → `0x103d7060`. engine_events.md saw `class=portal_stats_controller
    input=OnLevelStart parameter=5` once per level. In CM the same function also tells
    `@transition_script` `TransitionReady()` and reads the CM leaderboard (`0x103d6aa0`:
    `read_leaderboard`, `challenge_besttime_%s`, `challenge_portals_%s`).
  - `0x101722e0` (`CServerGameDLL::LevelInit` by its shape: `logic_autosave`, `hostfile`, load type
    in `gpGlobals+0x48`) **sets it to 0** on a level transition (load type 2).
  - `0x101703a0` (the match session's game settings: `sv_bonus_challenge` from `game/mode`
    `challenge` / `coop_challenge`, `members/numSlots`) **sets it to 0** before a session map starts.
- **The engine** also sets it back to 0 at `0x101e6fb0` (a server/level teardown: it then resets
  the sound, the string tables and the save state).
- So in CM it is 1 from `OnLevelStart` on, and nothing sets it to 0 during the level.
- **Evidence:** `ev_1bbc984b92e7` (`0x103d6dc0`), `ev_d4fa4c6fe2e7` (`0x103d6fc0`), the data
  description bytes `ev_713cf4e12f4c` and its names `ev_47289036e3b2`, the game rules slot
  `ev_f9f8d8ad162f` (vtable `0x1066a49c` from its locator `ev_cc3fb228275a`, slot bytes
  `ev_d5e156962491`), `LevelInit` `ev_49ca11509774`, the session settings `ev_5c3a37501e6f`, the
  leaderboard read `ev_8189904b3b1a`, the engine reset `ev_c8d89e909249`.
- **Confidence:** observed for the code. That the data description belongs to
  `portal_stats_controller` is inferred: it sits between `CPortalStatsController`'s and
  `CPortal_UI_Controller`'s type information, and matches the input seen in the game.

### The smallest change

**Write `map_wants_save_disable`'s value to 0 just before the savestate's `save` runs, and put
the old value back right after**, in the same console line (see "Design"). It's a write of the
ConVar's integer and float by value, as `SavestateService::force_threading` does for the
threading cvars: no `SetValue`, no callback, no `sv_cheats` needed, no code byte touched. Nothing
reads the cvar between the two writes except `SaveGameSlot` itself.

Rejected alternatives:
- **A byte patch of the check in `SaveGameSlot`:** a code patch, more to defend, and no gain.
- **Saving as `quick` or `autosave`** (they pass the check): they go through the game's own
  save-history ageing (`Queue AgeSaveList`, `save_history_count`) and land as `quick.sav` /
  `autosave.sav` in the game's own save folder, which the redirect deliberately leaves alone.

## 2. The kill on load

### `CPortal_Player::OnRestore`

- **Module:** `server.dll`.
- **Function:** `0x1035c8d0` (RVA `0x35c8d0`), `CPortal_Player`'s vtable slot 48 (vtable
  `0x10670b3c` from its complete object locator `0x106fb7c0`; the slot is at `0x10670bfc`). It
  first calls `0x101f8b20`, whose body matches `CBasePlayer::OnRestore` in the public SDK 2013
  (re-attaching the active weapon, the default FOV from the game rules, the `body_pitch` pose
  parameter, the transition branch). Then:
  - on a transition (load type 2) it clears `+0x1370`;
  - **if `player+0xbb0` isn't 0** it calls `0x100f7b50( 0x4000 )`, builds a damage info with the
    player as attacker and damage `0x7f7fffff` (`FLT_MAX`), applies it (`0x100e0530`), and sets
    `sv_cheats` to 1 (`[0x107bef58]`: the same ConVar the `noclip` handler `0x10118f90` checks
    before allowing noclip).
- **`player+0xbb0` is `m_iBonusChallenge`:** `CBasePlayer`'s send table (`0x101ea1b0`) registers
  `m_iBonusChallenge` at `0xbb0` and `m_iBonusProgress` at `0xbac`, and it is in the player's data
  description (the builder `0x101f47d0` references the name), so it is saved and restored.
- **What follows the kill:** in CM a player's death doesn't load the last save; `0x1035f7b0`
  (the player's death/respawn path) checks the game rules are `CPortalGameRules` and
  `m_iBonusChallenge >= 1`, then calls the engine's `ChangeLevel( current map )`: a full restart.
- **So "loading a CM save kills the player" is this check**, and its result is a map restart with
  `sv_cheats` on.
- **Evidence:** `ev_ac3eec48d9fe` (`OnRestore`), `ev_10f0a54c5299` and `ev_4bc8b2db2549` (its
  vtable slot), `ev_d5f17a35de17` (`CBasePlayer::OnRestore`), `ev_8d098dc56201` (the send table),
  `ev_e666c72ae3ec` (`sv_cheats` by the noclip check), `ev_fe92d3d16c25` (death in CM), the
  `0xbb0` reader search `ev_9c149b47645d`.
- **Confidence:** observed (static, Windows). That slot 48 is `OnRestore` is inferred from the
  base call and the load-type check.
- **Linux:** the same code (IDA). `OnRestore` is `0x9960f0`: the base call (`0x93d7e0`), `+0x1388`
  cleared on a transition, and with `+0xbc8` not 0 the same damage of `FLT_MAX` and the ConVar set
  to 1. `+0xbc8` is `m_iBonusChallenge` in the send table (`0x933630`). The death path (`0x99e880`)
  checks it is above 0 and changes to the current map.

### How it's avoided, Practice only

`OnRestore` reads the field from the save. So the save must hold 0: the client writes
`m_iBonusChallenge` to 0 just before the savestate's `save` runs and writes the CM value back
right after, in the same console line, so no server tick runs with 0 (see "Design"). After the
load, the restored player has 0 (no kill, no `sv_cheats`), and the client writes the CM value back
(the field, with the entity's network-changed flag, as the game's own setter does at `0x10391e80`
for a similar field), and `sv_bonus_challenge`, as the bridge already does for a CM map in
Practice (#833).

### Open question: the write after the load

The field must be back to the CM value **before the first server tick after the load**. Between
the restore and the bridge's `map_loaded`, does any tick run? Static reading says no: a load
restores the entities inside the level's start, and loads.md measured `map_loaded` to the first
controlled frame at ~12 ms with no tick logged in between. But it isn't proven. If a tick did run
with 0:
- `portal_stats_controller`'s think (`0x103d6780`) would take the non-CM branch, which only acts
  once `OnLevelEnd` armed `+0x35c` (it is `-1` otherwise), so a mid-level savestate is safe;
- the player's statistics would keep counting (`UpdateSecondsTaken` doesn't check the field).

The prototype checks it with one hidden run.

## 3. CM state across a save and load

| State | Where it lives | Restored? |
|---|---|---|
| Seconds taken, portals placed, steps | `CPortal_Player::m_StatsThisLevel` (`+0x1640`: portals `+0x1644`, steps `+0x1648`, seconds `+0x164c`) and `m_fTimeLastNumSecondsUpdate` | **No, in practice** (the prototype run): they are 0 when the level is back, before the first tick. Static reading said yes (`ev_cb5ba39615a2`, `ev_99b9ac93fe6a`); see "Prototype result" for the reset and the fix |
| `m_iBonusChallenge` (CM on the player) | player `+0xbb0`, saved | Saved as 0 by design; the client writes the CM value back |
| `sv_bonus_challenge` | engine cvar, not in the save | No; a level load resets it to 0 (engine_events.md). The bridge sets it again after the load (#833's path) |
| `map_wants_save_disable` | engine cvar, not in the save | The level's `OnLevelStart` already ran before the save and doesn't run again; the engine's reset may leave it at 0. Harmless: the client writes it before every save anyway |
| The CM end node and the stats controller | entities with data descriptions (`CChallengeModeEndNode`, `CPortalStatsController`) | Yes, as entities of the saved level (inferred; their data descriptions weren't read in full) |
| The leaderboard state | Matchmaking and the client, not the server's save | Not part of it. Practice runs with `sv_cheats` on, and a CM finish with `sv_cheats` on fires `ChallengeModeCheatSession` (`0x103d6e90`, `ev_6d6c28063c9c`) instead of writing the leaderboard. Practice never submits |
| Our CM timer (`CmTimerTracker`), the fullgame timer and splits, the split triggers' progress | the client | No: kept by the client next to each slot, as the instant path already does (`savestate_trackers_t`, `Timer::save_state`, `Matcher::save_progress`), and put back after the load |

The client's CM timer reads the seconds taken (engine_events.md), so after the load it shows the
saved time without anything else; only the tracker's own state (started, last tick) is put back
so the reload doesn't look like a restart or a finish.

## 4. Completeness

The save system writes every entity's data description plus the blocks registered with the save
set. This `server.dll` registers blocks for entities, physics (`CPhysSaveRestoreBlockHandler`),
the event queue (pending outputs), AI, VScript, templates, commentary and **paint**
(`CPaintSaveRestoreBlockHandler`), by their type names (`ev_4c9affa6c811`).

| Thing | Restored? | Notes |
|---|---|---|
| Position, angles, velocity | Yes | `CBaseEntity`'s saved fields (public SDK) |
| View punch | Inferred yes | `CPlayerLocalData`'s punch angle is a saved field in the public SDK 2013; not read in this binary |
| Held object | Yes | `CPortal_Player` saves `m_hGrabbedEntity`, `m_bIsHoldingSomething`, `m_hHeldObjectPortal`, the grab controller and the use-key timers |
| Portal gun and portals | Yes | the gun and each `prop_portal` are entities; the player's `m_PortalLocal` is saved |
| Physics props | Yes, in general | VPhysics objects come back through the physics block. Sleep state and contacts are rebuilt by the physics engine, not copied, so a prop resting on another can settle differently (inferred from the block's design) |
| Paint | Yes | paint save block |
| Pending map logic (outputs with delays) | Yes | event queue block |
| Looping sounds | Yes | sound patches resume (`CSoundPatch::ResumeSound`) |
| One-shot sounds already playing, DSP, soundscape fades | **No** | client and engine sound state; a load stops sounds and the level start plays ambient ones again |
| Particles, decals in flight, the viewmodel's animation, prediction | **No** | client side |
| Held buttons | **No** | reset by the load; the bridge's release of held keys (#801) still applies |
| Coop partner | **No** | the engine refuses to save with more than one player slot (`IsValidSave`). Online coop and split screen keep needing instant savestates, or get none |
| The exact tick | **No** | a load's first tick depends on the save (loads.md); the server's time is restored |
| Cvars (`host_timescale`, `sv_cheats`, …) | **No** | the practice tools own them; they aren't in a save |

## 5. Speed

- **The load always reloads the level.** `CSaveRestore::LoadGame` (`0x101a5990`, "Loading game
  from %s...") checks the file and calls the engine's new-game path `0x10196920( map,
  loadGame = 1, … )` every time; there's no branch for "the same map is running"
  (`ev_05d29ac7e4ec`). The reload of the same map is cheaper because models and materials stay
  cached, not because it is skipped.
- **Save to memory is console only:** `save_in_memory` exists but the engine prints
  "save_in_memory is compatible with only the Xbox 360!" (`0x10391f54`). Not usable.
- **`restore` with transitions** is the level-change path (`.HL?` files and the landmark); it still
  loads the level.
- **What helps:** the existing load rows (loads.md: `load_screen_delays` and the rest) take a
  same-map save load from about 1.09 s to about 0.6 s; savestates.md measured 603 ms (1511 ms the
  first time) in `sp_a1_intro3`. Those rows are performance fixes with their own legality status;
  they aren't savestate hooks.
- **Expected:** about 0.6 s per load with the load rows on, about 1.1 s without, with the loading
  screen shown. A save costs one synchronous serialisation (not measured; small next to a load)
  and an async file write.

## 6. Legality

| Piece | Installed / done | Removed / undone | Run mode |
|---|---|---|---|
| `map_wants_save_disable` to 0 | by value, inside the savestate's console line, just before `save` | the old value is written back in the same line, right after | never: the savestate commands refuse outside Practice (`practice_only`), so the write never happens |
| `m_iBonusChallenge` to 0 | the same, around `save` | the same line writes the CM value back | never |
| `m_iBonusChallenge` and `sv_bonus_challenge` after a load | once the load finished, in Practice | n/a: it puts back the game's own CM state | never |
| The savestate file redirect (#208) | at the first frame, in every mode | at shutdown | **already present today in every session**, since the run saves (#393) use it too. It renames files, doesn't change game logic, and isn't one of #1019's launch-time savestate hooks. Nothing new here |
| Client-side copies of the timer, splits, triggers, CM tracker | client memory | — | not game state |

**Why a Run session is untouched:** nothing is installed at launch, nothing is patched, and the
allocator is never touched. The only game-memory writes happen inside a Practice savestate command
and put back the game's own values within the same console line (or restore the CM state after a
Practice load). A session that switches to Run after using them has the same code and the same
hooks as one that never did; the next Run starts from a level load (the run mode's own reset),
which rebuilds every entity. This matches #1019's requirement 3: "Practice keeps savestates
without the hooks, using the game's save files".

## Design sketch

1. **Save** (Practice, CM or not; refuse in coop and split screen as `IsValidSave` would): the
   client queues one console line,
   `p2sr_savestate_prepare; save p2sr_savestate_N; p2sr_savestate_finish`.
   The console runs the three back to back in one command buffer pass, so no server tick runs
   between them. `prepare` remembers and zeroes `map_wants_save_disable` (by value) and, in CM,
   the local player's `m_iBonusChallenge`; `save` saves synchronously; `finish` writes both back
   and stores the client's copy for slot N (map, timer and split state, trigger progress, the CM
   timer tracker). The two helper commands are development-only (no help text for players) and
   refuse outside Practice.
2. **Load:** `load p2sr_savestate_N` as today. When the bridge sees the level loaded (before the
   first tick, see the open question), in CM it writes `m_iBonusChallenge` back to its CM value
   (from `sv_bonus_challenge`'s session value, which the bridge already tracks) and sets
   `sv_bonus_challenge` again; then it puts back the client's copy for slot N.
3. **New engine facts** for `docs/re` and the signature files: `m_iBonusChallenge`'s offset per OS
   (Windows `0xbb0`, Linux `0xbc8`, both read from the send table), and the two ConVars by
   name through the existing `ConsoleCommandRegistry`. No signature scan, no hook.
4. **Fail closed:** if the field's offset isn't found, CM savestates stay off with the reason in
   `p2sr_status`; non-CM file savestates keep working.

## Recommendation

1. Build a small prototype on Windows (not merged): the three-command save and the post-load
   write, then one hidden run of `tests/game/cm_savestates.ps1`'s CM map with
   `P2SR_TEST_UNELEVATED=1`: save, move, load; check the player is alive, `sv_cheats`'s value,
   the CM timer goes on from the saved time, and no tick ran between the load's restore and the
   write.
2. If it holds, make it #1019's Practice path for CM, with the Linux offsets read once the Linux
   binaries are available.
3. Keep instant savestates as the per-launch option #1019 describes for split screen and for
   speed; file savestates are the default in every launch.

## Prototype result

One hidden run on Windows (`scripts/game_test.ps1`, `P2SR_TEST_UNELEVATED=1`,
`-p2sr_file_savestates`, so no instant-savestate hook was installed), Run mode, CM
`sp_a1_intro3`. The prototype is on the branch `1196-prototype` (not merged): a test command
`p2sr_proto_cmsave prepare|finish|arm|print` in `src/engine/bridge/debug_commands.cpp`, the post-load
write in `LevelInitPostEntity`, one log line per server tick after the load, and the script
`tests/game/cm_savestates_engine_proto.cfg`. The save was the design's one console line,
`p2sr_proto_cmsave prepare; save p2sr_savestate_1; p2sr_proto_cmsave finish`; the load was
`load p2sr_savestate_1`, with `m_iBonusChallenge` written back (and the edict marked changed) in
the client's `LevelInitPostEntity`. Save, teleport away, wait 4 s, load; then a second save and
load from the restored state.

| Check | Result |
|---|---|
| The save in CM | **Holds.** No "REJECTING"; the game wrote the three save blocks within the line, and `map_wants_save_disable` and `m_iBonusChallenge` read 1 again right after it |
| The player after the load | **Holds.** Health 100, no kill, no death reload: one `Host_NewGame` per load and nothing more. The player is back at the saved place and the server's tick at the saved one (376 after a save at 372; 594 after one at 590) |
| `sv_cheats` | **Holds.** 0 throughout, both loads |
| A tick between the restore and the write-back | **None.** `m_iBonusChallenge` was 0 at `LevelInitPostEntity`, written to 1 there, and the first simulated `GameFrame` after the load already read 1, both loads. So the open question (section 2) is answered: the bridge's level-loaded point is early enough |
| `sv_bonus_challenge` after the load | **Holds.** 1, set again by the bridge's existing per-level write (#833) |
| `map_wants_save_disable` after the load | **Not the CM value.** 0, not 1: the load prints "FCVAR_CHEAT cvars reverted to defaults" and `OnLevelStart` doesn't run again. Saves are no longer blocked for the rest of that level. Fix: write 1 back with `m_iBonusChallenge` |
| The game's CM seconds, portals, steps | **Fails.** `fNumSecondsTaken` was 5.10 at the save and **0.000** at `LevelInitPostEntity`, before any tick; it then counts on from 0 (3.57 s after 200 frames). Our CM timer follows it (HUD 0.26 s after the load) and fires a new `cm_timer_start`. Portals and steps were 0 at the save, so the run can't tell whether they are reset too; the reset below clears all four |
| Repeat load | **Same results** as the first load (alive, no restart, no tick before the write, `sv_cheats` 0, seconds back to 0) |
| Load time | `load` to `LevelInitPostEntity`: **867 ms** the first time, **629 ms** the second (stock load rows, the test's 60 fps cap); the first simulated tick followed 23 ms and 82 ms later |

### Why the statistics are 0

- **Module:** `server.dll` (`012cfbc8…`).
- `0x1035e8d0` clears `m_StatsThisLevel` (portals `+0x1644`, steps `+0x1648`, seconds `+0x164c`,
  `+0x1650`, each through the network-var change call) and, in CM, the player's CM display value
  (`0x101f0c60( 0 )` when `+0xbb0` isn't 0): the game's "reset this level's statistics". Its one
  direct caller `0x103d6550` runs it for every player; that one is called from `0x10351a20`, which
  also schedules a think 1 s on and calls `0x103d70b0( 5.0 )`. `0x10351a20` is called from
  `0x10351c90`, a matchmaking event handler, when a `read_stats` reply arrives.
- The console shows "session was expecting server reload..." at each load: the match session
  treats the load as a new level and reads the stats again, so the reset runs inside the load.
  That this path is the one that ran is **inferred** (the reset's only static caller chain, and
  the timing: before the first tick); no breakpoint was set.
- The search for writers of `+0x164c` found only the reset, `UpdateSecondsTaken` (`0x1035e7e0`)
  and readers.
- **Evidence:** `ev_d950e98aa6b6` (the `+0x164c` writers), `ev_0eb8027948a5` (the reset),
  `ev_24fa1879ef39` (its caller), `ev_270b719f9d57`, `ev_c6b9cf4079df` (the `read_stats`
  handler). Bundle `research/rea/1196-prototype-stats-reset.json` (gitignored).
- **Confidence:** observed (the run, the code); the causal chain inferred.

### What the design needs

The design holds with three more writes at the same point as `m_iBonusChallenge`, so still no
hook:
1. keep `m_StatsThisLevel`'s portals, steps and seconds (and `+0x1650`) with the slot at save
   time, and write them back in `LevelInitPostEntity` after the load, through the same
   change-marked write; set `m_fTimeLastNumSecondsUpdate` (`+0x1654`) to the restored server time
   so `UpdateSecondsTaken` doesn't add the load's time;
2. write `map_wants_save_disable` back to 1 in CM;
3. put the client's CM timer tracker back as section 3 says, so the load isn't seen as a new
   start.

This needs a second prototype run before it becomes #1019's Practice path; the run above doesn't
prove the stats write-back (the reset may run again later, e.g. if the `read_stats` reply comes
after the first tick on a slower computer).

### Round 2: the statistics written back, in Practice

The prototype (same branch) now also keeps `m_StatsThisLevel` (`+0x1644` to `+0x1650`) and the
old `map_wants_save_disable` at the save, and writes both back with `m_iBonusChallenge` in
`LevelInitPostEntity`. One hidden run in **Practice** (`p2sr_mode practice`, then a restart),
otherwise as in round 1: walk, save, teleport away, wait 4 s, load; then walk, save, move, load
again. Ticks were logged for 5 s after each load to catch a later reset.

| Check | Result |
|---|---|
| CM seconds and steps on the first tick | **Hold.** Save 1: 5.267 s, 1 step; the first tick after the load read 5.267 and 1. Save 2: 14.367 s, 3 steps; the first tick read 14.367 and 3. Both count on (6.333 one second later, 19.433 five seconds later), and no reset came later |
| CM portals | **Not exercised.** The run's shots placed no portal (0 at both saves), so the write-back of 0 proves nothing. It goes through the same copy as steps and seconds |
| Our CM timer | **Continues.** The first tick after each load fires `cm_timer_start` at tick 69, the attempt's original start, so the HUD went on from the save (5.36 at the save, 5.38 right after the load). The level's end before the load still fires a `cm_timer_stop`, so the Timer ends the attempt and starts it again: in this prototype splits and the attempt aren't kept. The real path keeps them with `Timer::save_state` / `restore_state`, as the instant savestates do (section 3) |
| `map_wants_save_disable` | **Holds.** 1 again from the write-back on |
| The player | **Holds.** Health 100 and back at the saved place after both loads; one `Host_NewGame` per load, no death reload |
| `sv_cheats` | **1 throughout**, set by Practice itself when the mode starts, so this run can't show that `OnRestore` left it alone; round 1 (Run mode) showed it stays 0 |
| A tick before the write-back | None, both loads |
| Load time | `load` to `LevelInitPostEntity`: 727 ms and 620 ms; the first tick 19 ms and 45 ms later |

**Result:** with these writes the design holds for Practice savestates in challenge mode:
everything the game keeps for CM is back on the first tick after the load, and no hook is
needed. Left for the real path: the Timer and splits through the existing snapshots, portals
checked once in its own game test, and the Linux offsets.


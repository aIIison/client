# Testing real online coop on one computer

Splitscreen (`ss_map`) runs both players in one game, so it never exercises what only shows
between two games: the coop link, a guest's view of the server, the coop lobby's partner state,
the host swap. `scripts/coop_test.ps1` runs real online coop instead: two copies of Portal 2 on
this computer, a host with a listen server and a guest that connects to it, each hidden, muted and
unfocused like `scripts/game_test.ps1`, each with its own profile, user data and `-p2sr_test`
script.

```powershell
pwsh scripts/coop_test.ps1 -HostScript tests/game/coop_real_host.cfg -GuestScript tests/game/coop_real_guest.cfg
```

| Exit code | Meaning |
|---|---|
| 0 | both scripts passed |
| 1 | a script failed, gave no result within `-TimeoutSeconds` (default 600), or the host wasn't ready within `-ReadySeconds` (default 240) |
| 2 | the run couldn't start: no build, no game found, another Portal 2 still running after 15 minutes |

Steam must be signed in; the script starts it minimised when it isn't running, as `game_test.ps1`
does. On Linux each copy gets a headless display of its own, and needs no switch to run beside the
other: nothing in the Linux launcher stops a second one. Both copies are the run's own, so the
script waits for any other Portal 2 to close first, like `game_test.ps1`.

## How a run goes

1. The host starts with `-port 27215` (`-Port` changes it) and runs its script: it loads a coop map
   with `map`, then says it is ready with `echo p2sr_coop_host_ready`.
2. When that line is in the host's log, the guest starts and runs its script, which connects with
   `connect 127.0.0.1:27215`. `-GuestAfter <text>` names another line of the host's log to wait for.
3. Both scripts check what they need (`p2sr_expect_state coop_role host|guest`,
   `p2sr_expect_state partner 1`, anything else from [testing.md](testing.md)) and end with
   `p2sr_pass`. PASS when both pass; one side failing ends the run.
4. Both games are stopped and their profiles and user data deleted (`-KeepData` keeps the user
   data folders, with each game's `console.log`, and prints where they are).

`tests/game/coop_real_host.cfg` and `coop_real_guest.cfg` are the basic check: the guest joins,
the host sees its partner's player and the guest sees the host's. `p2sr_status` in each log shows
the coop link from both sides (`coop  host, partner p2sr (protocol 2)` and `coop  guest, partner
p2sr (protocol 2)`).

Options: `-Build`, `-Game` as for `game_test.ps1`; `-HostArguments` and `-GuestArguments` add
switches to one side; `-HostSettings` and `-GuestSettings` give it lines of `settings.ini`, such as
`'fullgame_category = coop_amc'` or `'game_options.fps_max = 300'` (60 unless one names it); `-HostInstantSavestates` starts the host's game with instant savestates;
`-Attempts <n>` (default 3) is how many times a run starts over when a game
crashes before its script ends (see below).

## A whole run

`tests/game/coop_amc_route.ps1` plays an online All Main Courses run with the two copies, from `mp_coop_start` to the end
of the last level, and compares the host's run with the guest's in every level: category, state, splits and time. At the
end both have to be finished with the same time, the host has to hear the guest's Restart, and both players' demos have
to be of one run, one for each level. A level that only one of them reached fails by its name. In the first course the guest
starts `mp_coop_race_2` again with Reload level and the host `mp_coop_laser_2`; the run has to go on for both.

```powershell
powershell -File tests/game/coop_amc_route.ps1                                                    # the whole run
powershell -File tests/game/coop_amc_route.ps1 -Part c1                                           # one course
powershell -File tests/game/coop_amc_route.ps1 -From mp_coop_laser_2 -To mp_coop_laser_crusher    # some of its levels
```

- **The levels end the game's own way,** 3 seconds after they start: the host fires what the lifts, the taunts or the
  robots' explosion fire. So each takes 17 seconds, most of them the game's exit and load, and the whole run about 15 minutes.
- **It never counts and saves nothing.** `ent_fire` needs `sv_cheats`, and both scripts end before a level's end when the
  game has a match session, without which it saves no progress.
- **Trouble in every level but the first:** `-Cut <s>` (the line is dead for both), `-HostHitch <s>` (the host's game stands
  still) and `-SlowLoad <s>` (the guest loads that much longer). `-HostLeaves <s>` has the host leave that long after the finish.
- **`-Lag <ms>` and `-Loss <percent>`** make a bad connection (below), and `-Settings` gives both more lines of `settings.ini`. Rat Maze's forced
  taunt (#2413) needs both: `-From mp_coop_rat_maze -To mp_coop_rat_maze -Lag 50 -Settings 'game_options.fps_max = 999'`, and
  `'pace_taunt_accepts = 0'` to see it without the fix.

## When the partner is lost

`tests/game/coop_partner_back.ps1` loses the guest in the middle of a run and has it come back. The guest leaves in a level,
with `-InLoad` while the next one loads, or with `-Cut 40` the line between the two is dead for that long. The host's game has
to go to the coop lobby by itself within some seconds, *Go on* has to bring both back into the level, and both have to have the
same run there and in the next level, with its demos in one folder.

## How a run starts

`tests/game/coop_run_start.ps1` plays the start of an online All Main Courses run: the host resets alone in the coop
lobby, the partner joins, the reset is asked for again and runs for both, and then the host, the guest and both at once
restart the run from its third level. The last Restart is the host's while the guest still loads that level, and waits for
it. Both players' resets have to be known within 3 seconds otherwise, the guest has to be told, nobody may leave the
session, each Restart has to start the run once, and the demo of each start has to say that both were reset. It takes
about 3 minutes.

- **The lobby's session is pretended.** Two copies on one Steam account have none, so `p2sr_test_lobby pair <folder>`
  (test mode only, `src/features/coop/test_session.h`) has both tell each other in a folder how far they are, and the
  guest joins over loopback.
- **So are the finished levels.** Both start with every level finished, the credits and the hubs among them, which no reset
  clears. They follow what the game says it stores, so the script turns the console's filter off.
- **The resets are the game's own.** They would clear what the Steam account has saved, so the script stops before the first
  one when the account has a finished coop level (`p2sr_expect_state saved_maps 0`), and the saved values have to be the
  same afterwards.
- **`sv_lan` stays the same from the first server on.** The game's server crashes when its next one runs in the other mode.

## A bad connection

`coop_test.ps1`, `coop_amc_route.ps1` and `coop_run_start.ps1` take `-Lag <ms>` and `-Loss <percent>`, and two people on
the internet are about `-Lag 150 -Loss 3`. Every packet of the two games then goes through `scripts/lib/bad_line.cs`, which
brings it that much later, each way, and loses that many. The games don't know of it: `net_fakelag` and `net_fakeloss` need
`sv_cheats`, and Restart asks about both.

## What makes it work

Everything stays on loopback: both games start with `-ip 127.0.0.1`, as every test game does, so
Windows Firewall never asks and nothing is reachable from outside.

- **`net_usesocketsforloopback 1` on both sides.** Without it the engine treats any packet for
  127.0.0.1 as its own: the guest's `connect 127.0.0.1:27215` goes into its own process's loopback
  queue and is answered by nobody (the guest's console shows `UDP <- loopback: ... OOB '0x71'`
  right after it sends it), and the connect gives up after 10 tries. With it on, the packets go
  through the sockets to the other copy. The host's own client uses them too when it is on before
  `map`, which no real game does: a host's script that loads savestates with lag sets it after
  `map_loaded` ([savestates_online.md](re/savestates_online.md), "The client's own test").
- **`sv_allow_lobby_connect_only 0` on the host.** A server started from the console takes players
  only from a matchmaking lobby unless this is off.
- **`sv_lan 1` on the host.** The guest is the same Steam account as the host, and Steam's
  validation turns it away on an internet server (`RejectConnection: 127.0.0.1:27006 - STEAM
  validation rejected` on the host). A LAN server skips that, so no second Steam account is needed
  for a plain connect: the guest joins unauthenticated (`STEAM_1:0:0` in `status`, the server says
  `insecure`).
- **Each profile starts with the game's sound cache** (`maps/soundcache/_master.cache`, copied by
  `scripts/lib/game_launcher.cs`). Without it every fresh profile rebuilds the cache (8627 files)
  before its script starts, and with two copies doing it at once the guest could miss the host's
  wait.
- **Each profile has the coop items' list too** (`scripts/items/items_game.txt`, from `portal2_dlc1`). The
  game reads it only from its own folder, which is the profile in a test. Without it, an item the player
  wears has no class (`client.dll` `0x1027bec1`), and the game ends with exit code 100 when a coop level
  starts after Steam has sent the player's items. A slow start, such as one with instant savestates, made
  that happen nearly every time.

`tests/game/coop_hung_load_host.cfg` and `coop_hung_load_guest.cfg` check a load that hangs (#2146): with
`net_usesocketsforloopback 0` the host never answers, so the guest's loading screen stays until the guest leaves.

`tests/game/coop_savestates.ps1` uses all of this for a host's savestates (#1624): it runs its two scripts
through `coop_test.ps1` and checks both consoles. `tests/game/coop_string_tables.ps1` (#1625) does the same and
compares the string tables and entities both games print. `tests/game/coop_savestates_guest_asks.ps1` (#1626)
has both players save and load, and compares the timers and splits both games print after each load.

## What it can't test

- **The host swap** ([wiki](https://github.com/aIIison/client/wiki/Coop#swapping-who-hosts)). It runs only in the game's own
  online session (a Steam lobby made by the coop lobby or **Play with a friend**), and it ends with
  the new host inviting the other player through Steam. Two copies signed in to one Steam account
  have no such session between them, and an account can't invite itself, so `p2sr_status` says
  `coop host swap: idle; not offered: the coop session isn't the game's own online session`. A real
  swap needs two Steam accounts that are friends: two computers, or this computer plus a second
  account signed in to the Linux Steam in WSL (that copy would be the guest). The swap's handshake
  and session steps are unit-tested over a fake link and session (`tests/test_coop_swap.cpp`). The steps by
  hand are below.
- **Anything else that goes through Steam matchmaking**: lobby invites, the coop lobby's partner
  card, quickmatch.

Two people have to try a run's start by hand now and then. It clears the saved coop progress of both, so both have to agree
first. With the same build on both sides:

1. The host picks Cooperative: All Main Courses, invites the other player, and presses Start with the reset.
2. Both do the high five at the end of the Calibration Course. The first hub's signs are empty for both.
3. In Rat Maze, the taunt at the start works.
4. The host restarts the run, then the guest does.

## Known flake: the NVIDIA Vulkan driver crashes a copy

On this computer (RTX 5090, driver 596.49, DXVK native 1.9.1), now and then one of the two copies
crashes in `nvoglv32.dll` at offset `0x00ba2b8f` (access violation) while the other copy starts its
renderer. It's always the same offset, in either copy, and the Windows Application log has the
event (`Application Error`, faulting module `nvoglv32.dll`). The fault is inside the driver; what in
the two copies sets it off isn't known. The script treats a game that ends without its script's result as a crash
and starts the whole run over, up to `-Attempts` times, saying so. A test that still fails on a
crash after the last attempt reports `the host's game ended before its script did`.

## The host swap by hand

With two computers, both on the client, each with its own Steam account, and the accounts friends:

1. Host a coop chamber from the coop lobby, invite the other player and start it.
2. As the host, press Esc and pick **Swap host**. It turns into **Cancel host swap**. Pick that: the press is taken
   back on both sides.
3. Press **Swap host** again. The other player gets a message, and their pause menu says that you pressed it. Wait a
   minute: the swap lapses, and the chamber goes on with its host.
4. Press **Swap host** on both sides. Both of you see the loading screen for this chamber at once, and nothing else
   until it runs again: no menu, no lobby, no message, and nobody presses Start.
5. The other player hosts now: they are Atlas, and the pause menu's **Swap host** says so.
6. Do it again with the guest pressing first, with both pressing at about the same time, with a key bound to
   `p2sr_coop_swap_host`, and once in a campaign session from the Fullgame screen.

# Recorded partner for a full coop run (AMC): the plan

How the partner plays in challenge mode is in [recorded_partner.md](recorded_partner.md). This file holds what a
whole Cooperative: All Main Courses run needs on top of it, and what speedrun.com's boards give. The work is tracked in
[#2016](https://github.com/aIIison/client/issues/2016).

## Goal

A runner plays a whole AMC run alone, from the Calibration Course through the hub and courses 1 to 5. The other robot
is a recorded partner that feels like a real one: it plays its half at a run's pace, waits where it needs the player,
keeps what the player still needs, and recovers when something goes wrong. The player can start at any level.

- **It always adapts to the player.** Exact is for challenge mode only.
- **It plays each level's best segment** out of the board's top runs, as there is no perfect AMC run yet.
- **It is for practice only.** A try with it is never saved as a run.

## What matters to runners

### How an AMC run goes

- **The route** ([W2], [R1]): `mp_coop_start` (Calibration), then the hub (`mp_coop_lobby_3`),
  then each course from the hub, back to the hub after each one:
  - Course 1: doors, race_2, laser_2, rat_maze, laser_crusher, teambts.
  - Course 2: fling_3, infinifling_train, come_along, fling_1, catapult_1, multifling_1,
    fling_crushers, fan.
  - Course 3: wall_intro, wall_2, catapult_wall_intro, wall_block, catapult_2, turret_walls,
    turret_ball, wall_5.
  - Course 4: tbeam_redirect, tbeam_drill, tbeam_catch_grind_1, tbeam_laser_1, tbeam_polarity,
    tbeam_polarity2, tbeam_polarity3, tbeam_maze, tbeam_end.
  - Course 5: paint_come_along, paint_redirect, paint_bridge, paint_walljumps,
    paint_speed_fling, paint_red_racer, paint_speed_catch, paint_longjump_intro.

  That is 40 levels plus five hub visits, about 45 level loads. Course 6 (Art Therapy) isn't
  part of it; using it or its buttons needs a session reset [W1], [R2].
- **Timing** ([R1], [R3]):
  - The run starts in `mp_coop_start` when the players are sent to the droppers
    (`teleport_start.Enable`).
  - It ends in `mp_coop_paint_longjump_intro` on `vault-movie_outro.PlayMovieForAllPlayers`.
  - Each level is timed from the first `ss_force_primary_fullscreen` to
    `playvideo_end_level_transition`. Coop is timed per level "so network conditions don't affect
    the run" [R3].
  - Loads don't count. The client's fullgame timer already has this category (`coop_amc`) and
    Solo Co-op (`solo`), in `src/features/fullgame/fullgame_categories.h`.
- **Where the robots meet:**
  - A level ends only when both robots are at its exit. Whoever is first waits there.
  - The airlocks between a level's rooms work the same way: their doors are team doors.
  - The entity class behind this (a both-teams trigger) is from memory, not from a page that
    loaded.
- **Cutscenes and the hub:**
  - The opening and closing movies play for both players [C1].
  - GLaDOS's lines and the hub's course sequences are scripted on the world's clock, the same
    for both.
  - The Hub 5 cutscene may be skipped with `restart_level` at 73 ticks or later in the hub [W1],
    [W3].
- **Tricks that need the partner:**
  - The only coop tricks the wiki lists are the Hub 5 skip and Faith Plate Abuse, where the
    partner blocks a fling so the runner goes straight up. Faith Plate Abuse is used in
    Multifling, Fling Crushers and Advanced Polarity [W3].
  - Most of the partner's part is ordinary coop work:
    - portals the other robot places for a fling;
    - buttons held while the other goes through;
    - cube and ball hand-offs, such as Bridge Testing's ball [recorded_partner.md](recorded_partner.md);
    - presses that must come together, such as Fling Crushers' first door, which needs both
      presses within 2 s (#1000);
    - a countdown ping before a timed move.
- **Solo-able and coupled stretches:**
  - Walking, gel and long movement stretches are close to independent. So are the hub's walks
    between courses.
  - Portal set-ups, held buttons and hand-offs are tightly coupled.
  - No page gives a count. A rough estimate is that about half the maps have at least one
    tightly coupled moment.
- **Rules that touch practice** ([R2], [W1], [W4]):
  - Coop runs record demos; for AMC, both partners submit their demos for the top 50.
  - TAS tools, teleports and `net_fake*` are banned.
  - SAR's `ghost_sync` must not be used for lineups or pause abuse.
  - A recorded partner is a practice tool only.

### How runners practise coop alone today

- **The Solo Co-op category** ([S], [R2], [W5]): one runner plays both robots in split screen
  and swaps which one they control with `in_forceuser` (`sv_cheats 1`), one robot at a time.
  The client already supports it: `p2sr_switch_robot`, Solo Co-op sessions, and its fullgame
  category.
- **Single chambers:** runners use `changelevel` inside a coop session, since `map` starts a new
  session. This comes from a search snippet of a speedrun.com forum thread; the thread itself
  didn't load.
- **SAR's ghosts** ([C2] to [C5]), read as a reference only:
  - A ghost is a drawn position replay. It doesn't touch the world.
  - `ghost_sync` pauses at a map change until every ghost is on the same map, then counts down
    3 s [C3]: the robots meet at the level's start only.
  - A demo ghost takes slot 0 of a demo only [C4].
- **SAR's TAS player** ([C6]): `sar_tas_play_single` drives one split-screen slot from a script
  while the person plays the other. That is the nearest thing to a recorded partner. It plays
  open-loop by tick: when the person is early or late, the scripted robot goes on regardless.

So today nothing a runner uses waits for them where the game makes the robots meet, and nothing
covers a full run.

## Playing with it

### A session

1. **Starting it:** Full game, Cooperative: All Main Courses, **Practise with a recorded partner**. The player picks
   their robot and where to start. The first time, the client downloads the demos.
2. **Where it starts:** the Calibration Course, a course's first level or any level in a course. Never in the middle of
   the hub: its visits belong to a run from the Calibration Course.
3. **Level changes** are the game's own. The next level's partner has been read by then and stands at its spawn.
4. **The hub** is played only in a run from the Calibration Course. Each visit has its own segment. The Hub 5 skip
   (`restart_level`) loads the hub once more, and that load has its own segment too.
   - It plays as in a real run, with each course's reveal. Solo Co-op marks every course as finished when a level starts
     (`docs/re/coop_campaign.md`), so after that the client tells the running game which courses the run has finished.
   - Only the running game changes. The player's saved coop progress isn't written.
5. **Cutscenes:** while the game holds a player, the partner isn't placed. It picks its run up when the cutscene ends.
6. **Trying again:** Restart level, savestates and the pause menu's chamber list, all with the partner.
7. **The end:** a start at a course or a level ends at that course's last exit, one at the Calibration Course with the
   run. The panel shows the levels' times against the segments', and what the partner waited for.

### Recoveries

In challenge mode a try that goes wrong is reset, so a partner that fell stays down there. In a full run it goes on:

| What went wrong | What the partner does |
|---|---|
| It fell, or missed its landing | goes back to the last place from which it can try again, and tries again |
| The player missed what it had already done (its portal is gone) | comes back to where it did that, and does it again |
| The player died | finishes the step it is in and waits; comes back when the player needs something done again |
| A cube or ball was lost | takes the next one from the dropper |
| It landed where a player would have died | comes back, as below. Turrets and lasers still don't hurt it |
| The player is only late | waits, as in challenge mode. It never goes back for that |
| The player takes another route | waits, and says in the chat what it needs |

- **One mechanism.** Its clock goes back to an earlier tick of its run: the last one on the ground before the thing it
  has to do again. The game around it isn't turned back, so what is already so (a portal that is still there, a door
  that is open) isn't done a second time.
- **The way back** is on foot, over ground its own run or the other robot's run used. With no way back, or one that
  takes too long, it fades out and in at that place. It never pops, also when the player is looking.
- **It never gets stuck for good.** When nothing helps, it says what is missing, and Restart level gets both going.
- **General rules only**, nothing per level.

## The segments

- **A segment** is both robots' demos of one level, or one hub visit, from the same run. A level always starts at its
  spawn, so segments of different runs fit together.
- **Where they come from** is the top ten on speedrun.com's AMC board. Only runs with both robots' demos in
  a format the client opens count. Challenge mode routes differ and stop at the flags.
- **Timing** uses the host's first fullscreen reset after the fade and the transition command, or the outro
  in Vault Entrance. The last demo's timer supplies Calibration and the time up to each restart. All loads
  together must match the board within 0.1 seconds before the tool compares levels.
- **Restarts** cost time even when the partner plays only the last load. An earlier load may cover the opening
  drop (up to two seconds) with no death, press, pickup, portal placement or trip. A restart after play rules
  out that level. The Hub 5 skip keeps both loads together from one run.
- **Rat Maze** starts in the same droppers on both loads in all six pairs checked. Over the first 90 ticks
  players sometimes turn or move differently as they land. Neither recording showed a door animation change.
  The partner can start with the last pair. The player decides when to restart.
- **Choosing a pair** starts with the fewest deaths across both robots during the timed level, then the
  fastest time. Some routes rely on respawning. The tool shows each robot's deaths and flags a pair with
  more deaths when it beats the pick by over a second. If a pair fails in game, try the next one.
- **As few runs as possible:** each run takes 35 to 75 MB to download (85 to 160 MB unpacked), so an extra run
  has to save at least a second.
- **What ships** is a list: level, hub visit, run, file names, time, runners. The demos are never in the repository.
  Each client downloads them from the runners' own links, keeps the ones the list uses and deletes the rest of those
  downloads.
- **Credit:** the screen names the runners of the level that is picked, and speedrun.com.
- **A new record** changes the list with a client release: the tool that picks the segments is run again.

**What the board had on 2026-12-26**, from downloading its first 16 runs:
- Every run's demos could still be downloaded, and 15 of the 16 had both robots' for all 41 maps. The tenth had one
  robot only. Places 5, 7 and 8 have a `.rar` or a `.7z`, which the client doesn't open.
- A run has 47 to 49 demos a robot: 40 levels, and 6 loads of the hub because of the Hub 5 skip.
- The six paired runs in the top ten (places 1, 2, 3, 4, 6 and 9) total 90009, 90800, 90992, 91956, 93135
  and 93511 ticks respectively. The largest difference from the board is 0.017 seconds.

## The work

| Issue | What | Who | Needs |
|---|---|---|---|
| [#1424](https://github.com/aIIison/client/issues/1424) | the set of segments: download, reading ahead | betsruner | nothing |
| [#2017](https://github.com/aIIison/client/issues/2017) | the tool that picks each level's best segment | betsruner | nothing |
| [#1430](https://github.com/aIIison/client/issues/1430) | the screen | PortalRex | the headers of #1424 and #1427 |
| [#2018](https://github.com/aIIison/client/issues/2018) | recoveries | PortalRex | nothing; #1419 for the fade |
| [#1419](https://github.com/aIIison/client/issues/1419) | the engine: cutscenes, level changes, the hub's progress, the fade | PortalRex | nothing |
| [#1427](https://github.com/aIIison/client/issues/1427) | the session | PortalRex | #1424, #1419, #2018 |
| [#2019](https://github.com/aIIison/client/issues/2019) | the whole run in hidden games | the maintainer | all of the above |

PRs go to `main`. Nothing shows in the client until the screen lands, which is after the session works.

## The boards from speedrun.com

The Full game screen's Board tab, built with #1420, #1421, #1422 and #1426.

### What speedrun.com gives (read on 2026-12-19)

- **The API** ([A1], [A2]): REST v1 at `https://www.speedrun.com/api/v1`, read-only and
  anonymous, no key. Portal 2 is game `om1mw4d2` (abbreviation `portal_2`).
- **The fullgame categories** the client already has (`fullgame_categories.h`) map to:

  | Client category | speedrun.com category | Variable = value |
  |---|---|---|
  | `sp` Single Player: No SLA | Single Player `jzd33ndn` | `9l7x7xzn` = `z196dyy1` (No SLA, the default) |
  | `sp_sla` Single Player: SLA | Single Player `jzd33ndn` | `9l7x7xzn` = `p12r4mdl` |
  | `coop_amc` Cooperative: All Main Courses | Cooperative Game `l9kv40kg` | `38dj54e8` = `mln3x8nq` (the default) |
  | `coop_any` Cooperative: Any% | Cooperative Game `l9kv40kg` | `38dj54e8` = `81074vpl` |
  | `coop_all` Cooperative: All Courses | Cooperative Game `l9kv40kg` | `38dj54e8` = `4lxwjer1` |
  | `solo` Solo Co-op | Solo Co-op `prkl4wdn` (miscellaneous) | none; filter `e8mqoden` Dual Control |

  Single Player also has a filter variable `r8rooe08` (Quicksaves). Chapters and courses are
  level boards and stay out of this part.
- **A board:** `/leaderboards/om1mw4d2/category/<cat>?var-<var>=<value>&embed=players`.
  `/runs?game=…&category=…&status=verified` mixes the coop subcategories, so the board endpoint
  is the one to use.
- **A run:** `id`, `weblink`, `times.primary_t` (seconds), `date`, `players` (a coop run is one
  run with both runners: a user with an id, or a guest by name), `videos.links[].uri`, and
  `comment`, free text. `splits` was empty on all 40 runs read. Which runner played which robot is
  written only in the comment ("Blue demos: … Orange demos: …"), so the client reads it from the
  demos themselves.
- **Demos are external links, never attached files.** Neither API v1 nor the site's own v2
  (`GetRun`) has a file or attachment field; the demo links are written into the run's
  `comment`. The rules allow only Google Drive and MediaFire for demos, zipped for MediaFire, and
  ask both partners of an AMC run in the top 50 for theirs [R2], [R4].
- **What could be downloaded** (the top 20 of AMC and of Single Player No SLA, checked by
  fetching each link's first bytes without a login):
  - AMC: 8 runs link every demo as one file (7 Google Drive, 1 Dropbox); 5 link one partner's
    as a file and the other's as a Drive folder; 7 link Drive folders only. None had no link.
  - Single Player: 10 files, 10 Drive folders, none missing.
  - Archives are mostly `.zip`, some `.rar` and `.7z`; folders hold loose `.dem` files named the
    way `sar_autorecord` names them, sometimes in `blue` and `orange` subfolders, often with VPKs
    beside them.
  - Google Drive: `drive.google.com/uc?export=download&id=<id>` redirects to
    `drive.usercontent.google.com/download?id=<id>&export=download`. Files over about 25 MB get
    a virus-scan warning page instead; adding `&confirm=t` returns the file. A public folder's
    files can be listed through `drive.google.com/embeddedfolderview?id=<id>` with no login, but
    that page is not an API and may change.
  - Dropbox: `?dl=1` returns the file.
- **Rate limit and terms** ([A3], [A1]): 100 requests a minute per IP; over it, HTTP 420. Clients
  should send a descriptive `User-Agent`, use `embed` and pages of up to 200. Answers carry
  `cache-control: public, max-age=300`. The data is licensed CC BY-NC 4.0, so the client names
  speedrun.com and the runners wherever it shows a board or a run. speedrun.com's own terms page
  couldn't be read by a tool; see "Its limits".

### How the client uses it

- **One speedrun.com client** on a worker thread, like `Leaderboard`: four requests right after each
  other, then one a second (under the limit), a `User-Agent` naming the client and its version, answers cached
  in the user data folder (`cache/speedrun/`) for at least the 5 minutes the API asks, and never a
  request from the game thread or per frame. Offline, it shows the last cached board with a quiet
  note, as the challenge mode boards do.
- **Run demos:** from a run's comment, the client finds links to Google Drive files and
  folders, Dropbox and MediaFire, downloads them into `run_demos/<run id>/` in the user data
  folder, opens `.zip` archives with the zip reader the update check already has (moved to
  `util/`), keeps only `.dem` files, and sorts them by map and order from the demos themselves
  and by robot from the demo's own player. It never runs or opens anything else, never writes
  outside that folder, and caps the size of a download. A run whose demos are in a `.rar` or
  `.7z`, behind an unknown host, or missing, says so on its row ("Demos in a .rar: extract them
  and import the folder") and points to the fallbacks: an imported folder or your own demos.
- **Watch** plays the run's demos in order, one after another, and comes back to
  the board at the end, as the challenge mode board's watch does for one demo.
- **The Board tab:** on the Full game screen, for the selected fullgame category, the
  challenge mode board's rows: place, runners (coop pairs in their robots' colours), time in the
  shared format, date, and a quiet mark for the demos (downloadable, link only, none) and the
  video. A row's action is Watch.

### Its limits

- **speedrun.com's terms of use** couldn't be read by a tool, as the page renders in a browser only. The API's own
  documentation allows anonymous reads within the rate limit.
- **`.rar` and `.7z` archives** aren't opened: the client has no reader for them, and unrar's licence doesn't go with
  the GPL.
- **Google Drive folders** are listed through a page that isn't an API, and may change.

## Sources

- [S] speedrun.com categories, API: https://www.speedrun.com/api/v1/games/portal_2/categories.
  The rules page and the forum threads "Best way to practice Coop" and "How to set up Solo
  Co-op" refused automated reads.
- [A1] https://github.com/speedruncomorg/api (README: read-only, anonymous; CC BY-NC 4.0)
- [A2] https://www.speedrun.com/api/v1/games/om1mw4d2,
  `/games/om1mw4d2/categories`, `/categories/<id>/variables`, `/leaderboards/om1mw4d2/category/<id>`,
  `/runs/<id>`, and the v2 `GetRun`
- [A3] https://raw.githubusercontent.com/speedruncomorg/api/master/throttling.md
- [R1] https://raw.githubusercontent.com/p2sr/rules/main/content/index/06_games/00_portal-2.md
- [R2] https://rules.portal2.sr/ and
  https://raw.githubusercontent.com/p2sr/rules/main/content/index/06_games/00_portal-2.cats
- [R3] https://raw.githubusercontent.com/p2sr/rules/main/content/index/04_timing.md
- [R4] https://github.com/p2sr/rules/blob/main/content/index/05_proof-standards.md
- [W1] https://wiki.portal2.sr/Coop_Run
- [W2] https://wiki.portal2.sr/List_of_Co-op_maps
- [W3] https://wiki.portal2.sr/List_of_Tricks
- [W4] https://wiki.portal2.sr/SAR
- [W5] https://wiki.portal2.sr/Solo_Co-op
- [C1] SAR, `src/Features/Speedrun/CategoriesPreset.cpp` (reference only)
- [C2] SAR, `docs/cvars.md`
- [C3] SAR, `src/Features/Demo/NetworkGhostPlayer.cpp`
- [C4] SAR, `src/Features/Demo/DemoParser.cpp`
- [C5] SAR, `src/Features/Demo/DemoGhostPlayer.cpp`
- [C6] SAR, `src/Features/Tas/TasPlayer.cpp`

SAR is at https://github.com/p2sr/SourceAutoRecord. It was read as a description of behaviour;
no code was taken.

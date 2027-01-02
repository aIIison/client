# speedrun.com's boards and demos

What the Full game screen's Board tab reads, and how (`src/features/fullgame/`).

## What speedrun.com gives (read on 2026-12-19)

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

## How the client uses it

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

## Its limits

- **speedrun.com's terms of use** couldn't be read by a tool, as the page renders in a browser only. The API's own
  documentation allows anonymous reads within the rate limit.
- **`.rar` and `.7z` archives** aren't opened: the client has no reader for them, and unrar's licence doesn't go with
  the GPL.
- **Google Drive folders** are listed through a page that isn't an API, and may change.

## Sources

- [A1] https://github.com/speedruncomorg/api (README: read-only, anonymous; CC BY-NC 4.0)
- [A2] https://www.speedrun.com/api/v1/games/om1mw4d2,
  `/games/om1mw4d2/categories`, `/categories/<id>/variables`, `/leaderboards/om1mw4d2/category/<id>`,
  `/runs/<id>`, and the v2 `GetRun`
- [A3] https://raw.githubusercontent.com/speedruncomorg/api/master/throttling.md
- [R2] https://rules.portal2.sr/ and
  https://raw.githubusercontent.com/p2sr/rules/main/content/index/06_games/00_portal-2.cats
- [R4] https://github.com/p2sr/rules/blob/main/content/index/05_proof-standards.md

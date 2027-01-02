# Decisions log

Everything the maintainers and contributors have told their agents about the project is recorded
here, so every person and every agent works from the same rules. If this log and older wording
elsewhere disagree, the log wins until the other doc is updated.

This file holds new entries in full, then a one-line index of every decision still in force,
grouped by area. [decisions-archive.md](decisions-archive.md) holds the older entries in full.
Every agent reads this file; when your issue touches an area, open the archived entries behind
its lines before you start.

**Adding an entry** (any human, any agent, in the same PR as the work it affects):
- put it under "New entries", in full and newest first: a `###` heading with the date
  (YYYY-MM-DD), who decided it (maintainer, or the contributor's GitHub handle) and a title,
- **Decision:** a short, neutral summary in your own words. Never paste the person's message
  or quote their wording,
- **Means:** what it changes, and which docs or issues were updated to match.

Don't delete entries. If a decision is reversed, add a new entry that says so. From time to time
a cleanup moves the new entries, unchanged, to the top of the archive, adds an index line for
each one still in force, and rewrites or drops the lines of the decisions it replaced.

---

## New entries

### 2027-01-02 · maintainer · Docs that nobody needs any more go
**Decision:** the repository keeps only docs that describe the client as it is. A plan or a study is deleted once its
work is done.
**Means:** five finished plans and two studies of savestates that weren't built are gone. What of them still describes
the code is in [viewsnaps.md](viewsnaps.md), [practice.md](practice.md), [speedrun_com.md](speedrun_com.md) and
[re/savestates.md](re/savestates.md). The entries of 2026 moved to the archive, each with its title in the index, so that
an agent reads less than a fifth of what it did before every task.

### 2027-01-02 · maintainer · The release branch is one commit on top of main
**Decision:** `release-1.0.0` no longer merges `main` again and again. What only belongs to 1.0.0 is a single commit that
always stands on the newest `main`.
**Means:** the changelog's lines are on `main` now, under **Unreleased**, and each PR that a player would notice adds its
own. A test build's number after `rc.` is that commit's count, so it fell once.
[releasing.md](releasing.md#what-waits-for-a-release), `CHANGELOG.md`, `AGENTS.md`.

### 2027-01-02 · maintainer · Open Linux issues are done by anyone again
**Decision:** open Linux issues don't wait for betsruner; the maintainer's agents take them too.
**Means:** it replaces the part of 2026-12-29 that left them to betsruner. CI's Linux build and tests still have to pass, and
a look on a real Linux computer is still betsruner's, in [#2247](https://github.com/aIIison/client/issues/2247).

### 2027-01-02 · maintainer · The crosshair's settings are all in sight, and its preview stands at the right over the game
**Decision:** no setting of the crosshair is folded away: how large it is and whether it scales with the resolution belong beside
the others. The size is called just *Size*. The preview moves to the right of the rows, over real pictures of the game, and the
crosshair in it looks as it does in the game.
**Means:** [#2512](https://github.com/aIIison/client/issues/2512): the *Crosshair* section has no *Advanced* row; other sections
keep theirs. The preview is one large picture of a bright room with the crosshair in its middle, as in the game, and beside it a
small one of a metal wall and one of a dark place (`screens/settings/crosshair_preview.rml`, `theme/crosshair/`). They are only
there to look at: a click does nothing. The crosshair and the portal indicator are as large as the game draws them, a pixel for
each of the window's, also with *Scale with resolution* on. What is switched off is gone from the pictures too. The preview
stands beside every list that shows one of the crosshair's or the portal indicator's rows, so beside Favourites too once one is
there, and for the whole page, so that it doesn't come and go while scrolling. It isn't beside a search's results. That part is
the agent's choice.

### 2027-01-02 · maintainer · Builds get faster wherever the code needn't change for it
**Decision:** builds take too long, in CI and on a contributor's PC. Whatever makes them faster without touching the client's
code is done.
**Means:** a merge builds main once in CI, without the tests, so that the next PRs start from its compiler cache
(docs/releasing.md, "CI builds and the compiler cache"). CI runs for nothing else that can't tell anything new.

### 2027-01-01 · maintainer · Features call the game's real functions, and only the unit tests have a fake game
**Decision:** a class calls the functions it needs directly. The tables of pointers that were handed to it so that a test
could fill them go, and the unit tests swap in one fake game for all of them.
**Means:** [#2496](https://github.com/aIIison/client/issues/2496) has the plan and changes the folders over one
by one. Its first step splits the bridge off the client's library (`p2sr_game_lib`), adds `tests/fake_game/` with `FakeGame`
and `TestClient`, and changes `DemoFromMap` as the example. New code is written this way from now on
([style.md](style.md), "What adds itself" and "Tests"). It replaces the `sources_t` rule there.

### 2027-01-01 · maintainer · Code that only tests use lives in tests/
**Decision:** nothing in `src/` is there only for a test, neither a function nor a whole file. It belongs in `tests/`.
**Means:** [#2496](https://github.com/aIIison/client/issues/2496) lists what is there today and moves it with
each folder. What the client itself calls stays, also when a test was the reason to write it as a function of its own.

### 2027-01-01 · maintainer · The in-game test mode is never in a release
**Decision:** the code behind `-p2sr_test` is built in only with a build option, and a build for players never has it.
**Means:** the second step of [#2496](https://github.com/aIIison/client/issues/2496) adds the option and says
how a test still covers what players get. Until then every build has the test mode, as before.

### 2027-01-01 · maintainer · The crosshair and portal indicator are on, in the game's own look, and off hides them
**Decision:** both switches are on from the start, and the first entry of each *Style* list, the default, is the game's own
look, which the game draws itself. Switched off, nothing shows, neither the game's nor the client's. Only the settings that do
something with the chosen style show, for a shape, a picture and the game's look alike.
**Means:** [#2497](https://github.com/aIIison/client/issues/2497): the rows are `crosshair` and `portal_indicator`, in place of `custom_crosshair` and `custom_quickhud`, so a demo from
before keeps its meaning. A setup from before is taken over once (`crosshair_migration.h`, version 3): off becomes the game's
look, on keeps its style, and the style Hidden, which is gone, becomes off. A layout row can say when it is of use
(`layout_row_t::m_used`). This replaces the first half of *Hidden portal indicator needs Custom portal indicator on* (2026-12-20). The agent's
choices: the style is called *Portal 2*; *Scale with resolution* and *Scaling* show while either of the two uses them; the
size of the game's crosshair no longer sizes the game's brackets beside a crosshair with sizes of its own.

### 2027-01-01 · maintainer · About opens the folder with the player's files
**Decision:** the folder button under About shows the folder that holds the settings and the player's other files, not the one
the client is installed in.
**Means:** `about_rows.cpp`: the row is *Your files* and opens the user data folder.

### 2027-01-01 · maintainer · A run with a reconnect is marked, for now
**Decision:** until the rules say otherwise, an online full game run that lost its connection and went on is marked and is no
personal best, for both players.
**Means:** [#2480](https://github.com/aIIison/client/issues/2480), [#2482](https://github.com/aIIison/client/issues/2482): such a run is stored with a *Reconnect* badge, apart from personal bests, golds and
comparisons, as a practice run is. A run is marked when one of its maps loads after the menu. The host tells its guest, so one
that started its game again has the mark too. The lobby says so beside *Go on*. This answers what
[#2455](https://github.com/aIIison/client/issues/2455) left open.

### 2027-01-01 · maintainer · A portal shot can't crash Finale 3 after a loaded save
**Decision:** the crash is to be fixed, also where it is the stock game's own.
**Means:** [#2483](https://github.com/aIIison/client/issues/2483): `keep_funnel_beams` has the server send a funnel's beam after a loaded save as it does on a fresh map. It
changes only what is sent, so it is allowed in runs. It is on and has no Settings row, which is the agent's choice.

### 2027-01-01 · maintainer · After a lost connection an online run can go on in its level
**Decision:** part of building every open issue; the details are the agent's. When the partner is lost in the middle of a run,
the host can invite them back and go on in the level they were in.
**Means:** [#2455](https://github.com/aIIison/client/issues/2455): the lobby that comes back hosts that level with *Go on* chosen, and Start loads it without a progress
reset. *Start over* takes the run's first map and asks for the reset as before. The run keeps its time and splits. What was
played of the level before the drop counts, and the level counts again from its resume. The lobby and the loads count only
with *Load removal* off.

### 2027-01-01 · maintainer · Reload level restarts only the level in a coop run
**Decision:** in a coop full game run either player can restart just the level they are in, and the run goes on.
**Means:** [#2454](https://github.com/aIIison/client/issues/2454): the key sends the game's own `mp_restart_level`. The level counts as one more visit, so the time before the
restart stays in the run. Restart still starts the whole run again. The key's row is under Run on Keys & mouse. An old
`restart_level` key still becomes Restart, and the player is told of both. This replaces "Reload level leaves a full game run
alone" (2026-12-24, #1850) for coop; single player keeps it.

### 2027-01-01 · maintainer · Players wait only for what isn't ready yet
**Decision:** every wait outside coop is as short as it can be too. Where one is needed, the code says why.
**Means:** [#2471](https://github.com/aIIison/client/issues/2471): on Windows the start asks for the newest release before it starts the film; on Linux it asks once the film
plays. Two runs of a partner set download at once. speedrun.com gets up to four requests at once, then one a second. The
Workshop page asks for its pictures at once when it opens and after 0.15 s of rest while scrolling. The numbers are the agent's
choice.

### 2027-01-01 · maintainer · Online runs by two people come first, and every open issue gets built
**Decision:** real online All Main Courses runs matter most, the recorded partner comes after them. The open issues from the
research are all to be built, and whatever a player waits for should be as fast as it can be.
**Means:** [#2448](https://github.com/aIIison/client/issues/2448) to [#2459](https://github.com/aIIison/client/issues/2459), and [#2471](https://github.com/aIIison/client/issues/2471) for waits outside coop. What a run
with a reconnect counts for is still open ([#2455](https://github.com/aIIison/client/issues/2455)), so no rule gets looser there.

### 2027-01-01 · maintainer · An online full game run starts with one load
**Decision:** the start of an online All Main Courses run is as fast as it can be without getting less safe.
**Means:** [#2466](https://github.com/aIIison/client/pull/2466): the progress reset runs while both players are in the run's first
map. When both games confirm it before the map starts the run, the run begins in that level, else the map loads a second
time as before. Single courses, a stock partner and a silent one also load again. The reset is never skipped, even when
both are clear already, as the run's record has to show it. This replaces the second load in "The coop reset before a run
keeps the session" of 2026-12-31.

### 2027-01-01 · maintainer · The viewsnap card says that a viewsnap is available
**Decision:** the card shows in full game and All Main Courses runs too, where no load arms a snap.
**Means:** [#2469](https://github.com/aIIison/client/issues/2469): while nothing is armed and the map has a route, the card says so, with the route's
name and the key of Arm next snap, or that it has no key. It goes once the route's last snap was armed, until the next load.
A demo is offered none. The agent's choice: the note about the missing key stays as well, instead of fading after about ten
seconds as in "No viewsnap arms until Arm next snap has a key" of 2026-12-25.

### 2027-01-01 · maintainer · The coop lobby's friend list follows Steam by itself
**Decision:** nobody has to press Refresh to see who is there.
**Means:** [#2445](https://github.com/aIIison/client/issues/2445): the open lobby asks Steam every 2.5 seconds, and the Refresh button and its key are
gone. A friend keeps their row while the lobby is open, so nothing jumps under the mouse or the keys.

### 2027-01-01 · maintainer · A coop guest keeps its finish and what it played before a drop
**Decision:** part of building every open issue; the details are the agent's.
**Means:** [#2452](https://github.com/aIIison/client/issues/2452): after the host's finish the guest's timer stays in the host's category until the next
map or the menu, so its final time stays on the screen. A guest that comes back to the same run keeps its chambers and the
marks against it. One that missed a map the host played meanwhile doesn't get the run stored, in a single course or Any%
run too.

### 2027-01-01 · maintainer · Full runs' demos are counted apart from single attempts
**Decision:** part of building every open issue; the details are the agent's.
**Means:** [#2453](https://github.com/aIIison/client/issues/2453): *Demos to keep* applies to attempts and to runs, each on its own: with 100, the newest
100 of both stay. A run is kept or deleted whole, PBs always stay, and 0 keeps all. Before, a run counted as one attempt, so
about a hundred resets deleted an unfinished one. It takes more room: 100 coop runs are at least some 2.5 GB, by an estimate.

### 2027-01-01 · maintainer · The log says why the engine left a map
**Decision:** part of building every open issue; the details are the agent's.
**Means:** [#2453](https://github.com/aIIison/client/issues/2453): `p2sr.log` gets one line with the reason, the coop role and the map. Only the game's
own texts from a list are logged, never names, IDs, addresses or what a player typed.

### 2027-01-01 · maintainer · An online host keeps hearing its guest, and a hold is announced by time
**Decision:** part of building every open issue; the details are the agent's.
**Means:** [#2449](https://github.com/aIIison/client/issues/2449): at each level start the host sets the server's count of its guest's settings back to 0
(`keep_guest_settings`, allowed in runs, no row in Settings), as the server drops every one after about 1000. On Linux too, with
[#2462](https://github.com/aIIison/client/issues/2462). [#2456](https://github.com/aIIison/client/issues/2456): with a high ping the host tells its guest 0.1 seconds before it
holds the game, at every frame rate, and the guest hides the pause picture on its next frame.

### 2027-01-01 · maintainer · The console hides known messages, as SAR's does
**Decision:** the client's console filters its output the way SAR's console filter does, with srconfigs' list as the default.
**Means:** [#2446](https://github.com/aIIison/client/issues/2446): rules block or allow a text, and the first one that fits
decides. srconfigs' rules for Portal 2 are built in and on by default. *Settings > General > Console* has a switch for them
and opens a text file for the player's own, which come first and may be SAR's own lines. A hidden line never gets into the
console, so it doesn't come back; the game's own console and log file keep it. The console's own Filter box stays, for
searching what is left. Its text is no longer a setting, since the rules do the lasting part: the row in Settings is gone
and the box starts empty. This replaces the entry of 2026-12-08 about the filter's text.

### 2027-01-01 · maintainer · The console counts repeats and folds long messages
**Decision:** in the client's console a message that comes again raises a count instead of adding a line, and a long
message can be folded.
**Means:** [#2443](https://github.com/aIIison/client/issues/2443): a line that is the same as the one before it shows once
with how often it came. A message is all that one print wrote, and the indented lines after it, as the game dumps its
settings line by line. Over four lines it starts folded, and a click opens or folds any that has more than one. The button
always shows, for an open message too, and stands on the message's first line however long that is. The filter finds folded
lines, and copying takes the count and the folded lines along.

### 2027-01-01 · maintainer · The partner waits where the two push each other along
**Decision:** the Adaptive partner waits for the player wherever the two need each other's bodies, a wallstrafe off one
another on the way to an end door included.
**Means:** [#2434](https://github.com/aIIison/client/issues/2434): a new tie, **beside** (docs/recorded_partner.md, "Ties").
This replaces the last sentence of "The partner's plan covers hits and timed jumps" of 2026-12-21, by which the prewalk
needed no rule.

### 2027-01-01 · maintainer · Select chamber in Practice starts a takeover too
**Decision:** the Practice screen over a paused map offers Take over as it does in the main menu.
**Means:** [#2428](https://github.com/aIIison/client/issues/2428): the chamber shown has a run of its own, so a takeover in play
and its point stay as they are until another chamber starts. With a partner online there is none. This replaces what "In
Practice, Select chamber is the Practice screen" of 2026-12-31 and "With a recorded partner, Select chamber is the Practice
screen" of 2026-12-29 say about takeovers. docs/practice.md.

### 2027-01-01 · maintainer · Practice doesn't list Tube Ride and Long Fall
**Decision:** both go from the Practice screen, as the coop hubs did.
**Means:** #2426: its list and its search leave out `sp_a2_bts6` and `sp_a3_00`. Everything else still knows them.

### 2027-01-01 · maintainer · The unit tests run on CI, not on the PC
**Decision:** a build on the maintainer's PC no longer runs the unit tests, because CI runs them anyway.
**Means:** AGENTS.md, step 5: a change to the code is built locally without the tests and gets one CI run, small changes
too. Before, a small change had its tests run locally and was merged without CI. Docs and comments still need neither. A
test that is being written or fixed is run alone, by its name.

### 2027-01-01 · maintainer · A takeover's point is picked on a timeline, and its lead-in is 1 second
**Decision:** any moment of the run can be the point, not only the ones where something happens. Of four mockups the
maintainer chose the timeline in the Practice screen's panel, without the map of the run's way. The lead-in is 1 second by
default instead of 2.
**Means:** #2424: the point is a time in the run (`takeover_point`, in seconds) that belongs to the map it was picked on.
The list of points is gone; its events are the timeline's marks. "Your point" is the time 0: the run plays until the Take
over key. docs/practice.md has the details.

### 2027-01-01 · maintainer · Practice doesn't list the coop hubs
**Decision:** both coop hubs go from the Practice screen.
**Means:** #2422: its list and its search leave out `mp_coop_lobby_2` and `mp_coop_lobby_3`. Fullgame runs, demos and the
HUD's map search still know them.

### 2027-01-01 · maintainer · A takeover's lead-in is called Lead-in everywhere
**Decision:** the Practice screen names it as the Session settings do, instead of describing it.
**Means:** #2422: the row under "Take over at" in Practice is "Lead-in".

### 2027-01-01 · maintainer · Practice has Challenge mode's search
**Decision:** the Practice screen gets the search that the Challenge mode browser has.
**Means:** #2420: the same field in the header, with Ctrl+F. It looks through the chapters on offer, so over a paused map
only through the session's own kind. It starts empty each time, as the screen opens at the chamber played last.

## Index of decisions in force

One line per decision or group of related decisions, linked to the newest full entry behind it;
dates in "(also …)" are older archived entries the line also sums up. A reversed or
replaced decision appears only in its current form.

A line that ends in a bare date, as in [12-31], is its entry's title: search the archive for it.

### Project and process
- P2SR Client (`aIIison/client`): a lean Portal 2 speedrun client, CM first, fullgame supported, SAR-like features written anew; loaded before the engine by our boot binary, professional look; Portal 2 only. [11-27](decisions-archive.md#2026-11-27--maintainer--the-goal) (also 11-27)
- Windows and Linux, as fast as possible, Vulkan only, p2boost may be copied, RE through REA; plan-driven multi-agent process in p2boost's code style. [11-27](decisions-archive.md#2026-11-27--maintainer--windows-and-linux-performance-vulkan-rea) (also 11-27)
- The game install is never modified (the game rewriting its own `steam_appid.txt` is fine). [11-27](decisions-archive.md#2026-11-27--maintainer--the-client-never-modifies-game-files) (also 11-28)
- Replace the stock front end, never patch it; every menu is the client's own; check your approach against the plan and this log. [11-29](decisions-archive.md#2026-11-29--maintainer--every-menu-is-ours-the-stock-menus-are-never-needed) (also 11-28)
- Players never need the console; keyboard and mouse only, no gamepad support anywhere. [12-08](decisions-archive.md#2026-12-08--maintainer--keyboard-and-mouse-only-no-controller-support) (also 11-30)
- Mods over a versioned C API; `sdk/` is MIT with a GPL section 7 permission for API-only mods. [11-28](decisions-archive.md#2026-11-28--maintainer--mod-licensing-approved) (also 11-27)
- Leaderboards and watching board runs live in the client (preview.portal2.sr). [11-27](decisions-archive.md#2026-11-27--maintainer--leaderboards-and-watching-runs-inside-the-client)
- Coop works with stock-game partners (everything added is local); fullgame and coop fullgame get CM's care, from research into real runs. [12-01](decisions-archive.md#2026-12-01--maintainer--fullgame-and-coop-fullgame-get-the-same-care-as-challenge-mode) (also 11-27)
- The player guide is the wiki: UI names, pictures of the real client, no command but `p2sr_status`. [12-07](decisions-archive.md#2026-12-07--maintainer--the-player-guide-moves-to-the-wiki) (also 12-02)
- Work autonomously and report testable progress; stop only for critical decisions; pick tasks, start Steam and open and ready PRs yourself. [11-30](decisions-archive.md#2026-11-30--maintainer--agents-may-start-steam-keep-working-without-waiting) (also 11-27, 11-28)
- Push early to a draft PR and build on others' open work. [11-28](decisions-archive.md#2026-11-28--maintainer--push-work-early-work-as-a-team)
- Record every human instruction here as a neutral summary, never a quote. [11-27](decisions-archive.md#2026-11-27--maintainer--summaries-not-quotes) (also 11-27)
- Clean, direct code: reuse and share helpers, remove the obsolete, regular code-health passes. [11-28](decisions-archive.md#2026-11-28--maintainer--keep-the-code-clean-check-it-regularly) (also 11-28)
- Least time possible: unit tests plus one hidden game run per check, no repeated benchmarks. [12-01](decisions-archive.md#2026-12-01--maintainer--spend-as-little-time-as-possible-test-just-enough)
- CI runs only on non-draft code PRs, `v*` tags and by hand; PRs merge on green Windows and Linux CI. [12-01](decisions-archive.md#2026-12-01--maintainer--ci-is-the-merge-gate-again) (also 11-27)
- Parallel builds (`/MP`, `--parallel`), no precompiled headers. [11-30](decisions-archive.md#2026-11-30--maintainer--faster-builds-a-live-progress-view-in-the-readme)
- PortalRex's RE may cite IDA instead of REA. [12-02](decisions-archive.md#2026-12-02--maintainer--ida-evidence-accepted-for-portalrexs-reverse-engineering)
- A Linux port is done once it installs, its values are noted and a hidden software-Vulkan run shows it active. [12-03](decisions-archive.md#2026-12-03--maintainer--no-in-game-check-on-a-linux-gpu)
- Before calling a problem stock, time it with no client loaded at all. [12-08](decisions-archive.md#2026-12-08--maintainer--the-portal-hitch-on-future-starters-panel-gets-fixed-whoever-causes-it)
- Every UX review finding gets fixed. [12-08](decisions-archive.md#2026-12-08--maintainer--every-finding-of-the-ux-review-gets-fixed)
- ui_sandbox samples look like real runs (public WRs and runners, plausible PBs); no README progress section. [12-09](decisions-archive.md#2026-12-09--maintainer--sample-data-looks-like-real-runs-a-fresh-main-menu-picture) (also 12-09)
- The showcase lives in private `aIIison/client-showcase`; its game footage is real, driven by test-mode tools. [12-02](decisions-archive.md#2026-12-02--maintainer--showcase-in-game-footage-scripted-pointer-capture-that-doesnt-throttle) (also 12-02)
- The repository moves to the p2sr organization. [12-31]
- Open issues wait with nobody assigned. [12-28]
- The guide's pictures show the client itself. [12-28]
- The agent goes ahead without asking. [12-25]
- The wiki only says what the screen can't. [12-24]
- What the client does on Windows it does on Linux too. [12-24]
- The README names only what is new for runners. [12-24]
- Worktrees live inside the repository. [12-16]
- A short decisions index, an archive on demand, short reports. [12-11]

### Testing in the game
- Tests run hidden, muted, unfocused, never take input; scripts start Steam and wait for sign-in. [11-30](decisions-archive.md#2026-11-30--maintainer--the-test-scripts-make-sure-steam-is-up) (also 11-27)
- Test copies bind to loopback, never transfer files with a server, keep LiveSplit off and skip the unfocused sleep. [12-06](decisions-archive.md#2026-12-06--portalrex--test-copies-never-transfer-files-with-a-server) (also 11-30, 12-06, 12-02)
- Test content may be read from game files into the test's own data folder; never touch the maintainer's data. [12-03](decisions-archive.md#2026-12-03--maintainer--test-content-may-come-from-the-games-files-never-into-the-game-folder)
- Coop is tested with two hidden copies (`coop_test.ps1`). [12-05](decisions-archive.md#2026-12-05--maintainer--coop-is-tested-as-real-online-coop-not-only-splitscreen)
- `p2sr_test_drive` (test mode only) drives a player from a demo as steadily and exactly as the runner. [12-09](decisions-archive.md#2026-12-09--maintainer--test-mode-can-drive-a-player-from-a-demo-showcase) (also 12-09)
- Benchmarks never run hidden. [12-30]
- Benchmarks run at full speed, and the client is never slower than the game. [12-29]
- No CI, builds or tests that can't tell anything new. [12-24]
- Small changes get small checks; no wait after a restart in coop. [12-24]
- Tests, scripts and agents remove what they leave on the disk. [12-23]
- The Linux raw mouse work is measured by a script. [12-22]
- Game tests run sped up, and several at once. [12-21]
- Automated tests never interrupt the user. [12-18]
- Game tests write settings.ini and state.ini. [12-18]

### Code, engine and contracts
- Game objects use SDK names through typed fields; virtual calls through the `Virtual`s of its class in `src/source_sdk/`. [12-04](decisions-archive.md#2026-12-04--maintainer--game-objects-use-the-sdks-names) (also 12-04, 12-01)
- `client.cpp` keeps install order and rows, each area's wiring has its own file; undoing a patch never writes into an unloaded module. [12-01](decisions-archive.md#2026-12-01--maintainer--the-clients-wiring-is-split-by-area-and-binds-members-in-one-line) (also 12-01)
- Screen events run on the game thread through one shared queue. [12-02](decisions-archive.md#2026-12-02--maintainer--every-screen-event-runs-on-the-game-thread)
- Approved contract changes: 64 listeners per event, `client_shutdown`, coop level timing, `crouch_fly`, `m_run_minimum`. [12-02](decisions-archive.md#2026-12-02--maintainer--each-event-takes-up-to-64-listeners-contract-539-approved) (also 11-30, 12-01, 12-03)
- Approved: no setting profiles (config v2), config overrides, `choice` settings, store board PBs, PB history, `reset_segments`, `import_board`. [12-01](decisions-archive.md#2026-12-01--maintainer--settings-are-the-same-in-every-game-mode) (also 11-29, 11-30, 12-02, 12-03)
- Approved: `Ui` HUD anchors and sizes, `set_hud_element_style`, `remove_screen`, mod stylesheets; mod API 1.1 timer events. [12-02](decisions-archive.md#2026-12-02--maintainer--the-ui-styles-any-hud-element-contract-512-approved) (also 11-29, 11-30, 12-05)
- stb_image may be vendored for PNG pictures. [12-06](decisions-archive.md#2026-12-06--maintainer--a-png-decoder-library-may-be-vendored)
- A slower refactor is announced. [12-29]
- A refactor may change a contract. [12-29]
- Everything that describes the game is declared in the SDK. [12-29]
- Short names for the SDK's declarations. [12-29]
- An event has room for 128 listeners. [12-29]
- A game class says that it has a virtual destructor. [12-29]
- Features, HUD elements and screens are one file each and add themselves. [12-29]
- All of the code follows the written rules. [12-26]
- Hooks don't make room for other plugins. [12-26]
- A precompiled header where no compiler cache is. [12-26]
- No write watch for savestates on Linux. [12-24]
- Compiler words with MSVC's names, and one way to use inline. [12-24]
- No line length limit. [12-24]
- No extra CI run on main after a header change. [12-24]
- Instruction bytes have names. [12-24]
- Plain second values, and no comparing of a function's code. [12-24]
- Everything of the game's is in `src/source_sdk`, with the shortest signatures. [12-24]
- A script checks the signatures after a game update. [12-24]
- A hook keeps the game's name for its function. [12-24]
- The game's functions, signatures and hooks are written in one place, everywhere. [12-24]
- The style rules a script can judge are checked by one. [12-23]
- What describes Valve's code goes to `src/source_sdk`. [12-24]
- Everything in `src` may be rewritten, shared constants exist once. [12-23]
- Engine types keep Valve's names, generic maths types keep ours. [12-23]
- Code reads almost like English, everywhere and from now on. [12-23]
- The clean-up's layout, line limit and changes to `client.h`. [12-23]
- The code is for people as well as agents. [12-22]
- Bugs get root-cause fixes, not workarounds. [12-19]
- Faster CI: a compiler cache, Ninja on Windows, RmlUi unity builds. [12-14]

### Release, install and update
- Releases are drafts from `v*` tags; the release key is the `P2SR_DEMO_SIGNING_KEY` secret. [12-01](decisions-archive.md#2026-12-01--maintainer--release-packages-come-from-a-version-tag-as-a-draft) (also 12-10)
- The client updates itself from signed releases, pre-releases included for now; the check sends nothing about the player. [12-11](decisions-archive.md#2026-12-11--maintainer--the-client-updates-itself-pre-releases-included-until-the-first-full-release) (also 12-02)
- Own shortcuts start the client; Steam's entry is untouched; players never add `-vulkan`. [12-02](decisions-archive.md#2026-12-02--maintainer--the-client-starts-from-its-own-shortcut-not-portal-2s-launch-option)
- Dev builds report `0.0.0-dev.<count>+<hash>`; desktop icons on a dark tile, menu logo bare. [12-07](decisions-archive.md#2026-12-07--maintainer--dev-builds-say-which-commit-they-are) (also 12-02, 12-01)
- The Vault and Container Ride saves ship, pinned by hash; no custom saves. [12-01](decisions-archive.md#2026-12-01--maintainer--the-approved-run-saves-ship-with-the-client)
- The game always draws through the client's DXVK, loaded from the client folder, pinned and fetched by script; no switch. [12-29](decisions-archive.md#2026-12-29--maintainer--the-client-always-draws-through-its-own-dxvk) (also [12-01](decisions-archive.md#2026-12-01--maintainer--p2boosts-dxvk-is-an-option-loaded-from-the-client-folder))
- 1.0.0 is on hold. [12-31]
- A start that fails says why on the screen, on Linux too. [12-29]
- A pin of the running game is a pin of the client. [12-29]
- An update goes in while the startup film plays. [12-28]
- A setup on Windows, one step on Linux. [12-26]
- No new release until the maintainer asks for one. [12-25]
- The update check's files live in cache/. [12-18]
- The update check runs at every start. [12-14]
- A development build can go back to a real build from the menu. [12-11]
- Every release comes with a short changelog. [12-11]

### Run mode and legality
- Run mode allows exactly what the speedrun rules allow; each feature has a measured verdict, and a fix that would be practice-only is removed. [12-03](decisions-archive.md#2026-12-03--maintainer--every-feature-is-checked-against-the-speedrun-rules-with-measurements) (also 12-01)
- All performance rows, the client's DXVK, no weapon sway, Prevent EHM, no gun shadow, Render scale and Intensity are allowed; modpacks too since 2026-12-19, the loader only, each pack still checked. [12-08](decisions-archive.md#2026-12-08--maintainer--render-scale-and-intensity-count-as-verified) (also 12-03, 12-04, 12-05)
- The client as a whole isn't approved for submissions; unapproved fixes never stop a run counting. [12-03](decisions-archive.md#2026-12-03--maintainer--the-performance-fixes-are-allowed-in-runs) (also 12-01)
- Only attempts legal throughout count and get saved or submitted; test runs never do. [12-01](decisions-archive.md#2026-12-01--maintainer--a-finished-chamber-ends-like-the-stock-game-and-only-legal-runs-count)
- The badge reads cheats, timescale and plugins; the client starts in Run mode; cheats at any point keep the run not legal. [12-08](decisions-archive.md#2026-12-08--maintainer--a-run-that-had-cheats-on-stays-not-legal) (also 11-28)
- Test mode, development commands and settings outside the rules' command list make a run not legal. [12-10](decisions-archive.md#2026-12-10--maintainer--the-run-badge-checks-the-whole-command-list) (also 12-10)
- Other server plugins are blocked; a native mod is first-party only by hash. [12-09](decisions-archive.md#2026-12-09--maintainer--other-server-plugins-are-kept-out-not-only-detected) (also 12-10)
- The pre-run check opens by itself before a start that could count. [12-09](decisions-archive.md#2026-12-09--maintainer--the-pre-run-check-comes-up-by-itself-before-a-run-that-could-count)
- In Run mode HUD readouts show at most 2 decimals. [12-03](decisions-archive.md#2026-12-03--maintainer--hud-readouts-show-at-most-2-decimals-in-run-mode)
- In coop the host's Run or Practice mode applies to both. [12-07](decisions-archive.md#2026-12-07--maintainer--in-coop-the-hosts-run--practice-mode-is-both-players)
- Fixes that only correct the game have no Settings row, except the Steam logon fix and the frame time uncap ([12-11](decisions-archive.md#2026-12-11--maintainer--the-speedrun-moderators-settings-requests-are-done)); the coop stats popup needs no verification. [12-01](decisions-archive.md#2026-12-01--maintainer--settings-switch-categories-in-place-number-fields-take-typing-placement-stays-in-the-hud-editor) (also 12-03)
- What doesn't count shows as not legal. [12-31]
- Submitting runs goes to board.portal2.sr. [12-31]
- Players can link their boards account; submitting runs waits for the verifiers. [12-29]
- The run badge remembers Practice until the run is over. [12-24]
- An unapproved content mod marks the run unverified. [12-23]
- Nothing a development command left on outlives the switch to Run. [12-23]
- Debug commands show no live gameplay in Run mode. [12-23]
- A clean single player restart clears the game's cheat mark too. [12-22]
- The pre-run check doesn't stop a start for what the start clears. [12-22]
- The crosshair stays fixed for a whole Run mode attempt. [12-18]
- Challenge mode keeps the game's own cheat checks for map-set cvars. [12-16]
- Funnel into portals can be switched off in challenge mode runs. [12-16]
- The pre-run check sets the best value. [12-14]
- Dialogue mute is allowed in runs. [12-14]
- A development build's run badge is never legal. [12-11]

### Performance and loading
- Performance fixes stay on by default. [12-02](decisions-archive.md#2026-12-02--maintainer--performance-fixes-and-newer-dxvk-stay-on-by-default)
- Loads run uncapped; no frame time floor above 1000 fps; "Don't sleep when unfocused" row. [12-01](decisions-archive.md#2026-12-01--maintainer--loads-run-uncapped) (also 12-02)
- The client's own loading screen, on the game's one device. [12-01](decisions-archive.md#2026-12-01--maintainer--the-loading-screen-doesnt-wait-for-the-game-thread) (also 11-30)
- Lean mounts are dropped. [12-01](decisions-archive.md#2026-12-01--maintainer--lean-mounts-are-dropped)
- Searching, Settings category switches and first page visits never stall a frame. [12-08](decisions-archive.md#2026-12-08--maintainer--searching-never-freezes-the-menu) (also 12-09)
- Slow frames are only fixed in ways a run may use. [12-30]
- Slow frames while playing come first, and Reflex and Anti-Lag 2 have to be done properly. [12-30]
- The client always draws through its own DXVK. [12-29]
- A rush is as fast as the computer allows, and leaves no sound behind. [12-26]
- Loads on Linux don't wait for sleeping threads. [12-24]
- The game is silent while the client rushes it. [12-24]
- The raw mouse thread asks Windows whether the game is in front. [12-19]
- A carried frame waits for 1 ms of new time. [12-18]
- Game time must follow wall time; find what made the timescale test lose ticks. [12-16]
- NVIDIA Reflex and AMD Anti-Lag 2 switch live. [12-15]
- The Vulkan layer works in a game run as administrator. [12-15]
- Render queue depth offers 1 to 2. [12-15]
- The mouse thread stays on by default. [12-15]
- Reflex and Anti-Lag 2 as Video settings; defaults only for clear wins. [12-15]
- Reflex and Anti-Lag 2 through a client Vulkan layer, under Low latency. [12-15]
- Low latency mode is a setting; compare the paths end to end. [12-15]
- Grouped Performance page, every row on, proven rows allowed. [12-15]
- Lowest latency, every vendor path, on by default when measured. [12-15]
- Every display mode gets the lowest delay; settings proven by measurement. [12-15]
- High polling rate mice shouldn't cost frame rate. [12-14]

### UI
- One consistent look through shared formats, and nothing pops. [12-01](decisions-archive.md#2026-12-01--maintainer--the-shared-display-formats-and-capitalisation) (also 12-01)
- Screens fade; Settings switches crossfade; readable screens; the pause menu blurs the game. [11-30](decisions-archive.md#2026-11-30--maintainer--readable-uncrowded-screens-the-pause-menu-blurs-the-game) (also 11-30, 12-03)
- Blurred chamber pictures behind chamber screens; choice settings use dropdowns. [11-30](decisions-archive.md#2026-11-30--maintainer--chamber-pictures-on-the-practice-demos-and-fullgame-screens) (also 11-30)
- Menus play the game's stock UI sounds. [12-03](decisions-archive.md#2026-12-03--maintainer--the-clients-menus-get-sounds)
- Toasts fit their text, keep clear of footers, three at most. [12-09](decisions-archive.md#2026-12-09--maintainer--toasts-fit-their-text-and-keep-clear-of-footers) (also 12-08)
- Row popups stay on screen. [12-08](decisions-archive.md#2026-12-08--maintainer--row-popups-stay-on-screen-number-keys-get-the-toggle-rows-hold-modes)
- In-world drawing as polished as the menus; hidden parts dimmed and dashed. [12-01](decisions-archive.md#2026-12-01--maintainer--what-a-wall-hides-is-drawn-dimmed-and-dashed) (also 12-01)
- The cursor shows in every client menu; small primary buttons use the accent fill. [11-30](decisions-archive.md#2026-11-30--maintainer--board-pbs-coop-through-a-partner-no-stock-cm-popup-a-visible-cursor) (also 12-02)
- Feedback list: Settings crossfades, Ctrl+F search everywhere, typed and two-value numbers, practice saves no golds, golds baseline from board PB splits, Practice turns `sv_cheats` on, coop demos switch robots, trigger editor fixes. [12-03](decisions-archive.md#2026-12-03--maintainer--ui-trigger-editor-split-and-practice-feedback)
- A load has no menu sound. [12-31]
- The menu pictures keep their texture and their text. [12-31]
- Menu pictures are upscaled, and nothing is overbrightened. [12-31]
- The startup film is sharp on every screen. [12-31]
- The Full game screen's pictures change by themselves and fit the category. [12-31]
- Boxes and lines have smooth edges in a tilt. [12-31]
- Tilted text is as sharp as the rest. [12-31]
- No cursor over the startup film, and no loading cursor left in the menu. [12-31]
- The startup film asks about instant savestates. [12-29]
- A runner checklist at the first start. [12-29]
- A chapter's start is chosen on its page. [12-28]
- Sharp backgrounds with contrast, and a map's picture only where it belongs. [12-28]
- The main menu rotates through the game's own pictures. [12-27]
- The client's new look. [12-27]
- A restart's film says what it changes, and the film follows the master volume. [12-27]
- The startup film holds the start up less. [12-27]
- The startup film can't be turned off. [12-27]
- A startup film covers the game's start. [12-27]
- Select chamber never leaves the map. [12-26]
- A greyed entry of the pause menu says why. [12-25]
- The player's name opens their page on the boards. [12-24]
- A profile box in the top bar, and small changes to the lists. [12-24]
- The player card keeps Legends and shows #1 as a number. [12-24]
- A player card on the main menu, and ranks in the website's colours. [12-24]
- The Practice screen's keys are in the bar at the bottom. [12-24]
- Nothing in the menus or on the HUD changes size or place at once. [12-24]
- The finish panel lists only the played mode's chapters. [12-22]
- Full game screen like challenge mode; Play always means Run mode. [12-20]
- Panels' settings rows match the Settings pages. [12-19]
- Menus remember the player's choices. [12-17]
- One Your runs page in the chamber panel. [12-17]
- One continuous loading screen from boot to play. [12-16]
- Â· maintainer Â· Board scrolling must not hitch: rows recycled, tips shared. [12-12]
- A friend badge on the picture, not a tinted row. [12-12]
- Steam profile pictures on every board row. [12-12]
- Open layout for the challenge mode finish screen. [12-12]
- Screens fill the width again; a larger Settings nav; one-line coop board rows. [12-12]
- The menus grow fully with the height; fixed-width side panels. [12-12]
- Interface scale from 1080p, big primary navigation, quiet board rows. [12-12]
- The CM finish screen: level select, run summary and boards in one window. [12-12]
- Menu rows, focus on rounded surfaces and short lists. [12-12]
- The UI is a desktop app: one set of theme tokens, desktop density. [12-12]

### Settings, binds and console
- Settings hold player choices only and are the same in every mode; remembered values are hidden settings; frame cap 30 to 999. [12-01](decisions-archive.md#2026-12-01--maintainer--settings-hold-player-choices-only-options-the-game-forgets-are-kept) (also 12-01)
- Balanced pages, each one scrolling list with a scroll spy, game options pages included; switches sit with their settings. [12-08](decisions-archive.md#2026-12-08--maintainer--settings-pages-are-balanced-scroll-lists-row-buttons-become-icons) (also 12-08, 12-01)
- Every gameplay key is a game bind set on Controls, any key, several per action; number keys get toggle and hold modes. [12-08](decisions-archive.md#2026-12-08--maintainer--binds-is-part-of-the-controls-page) (also 12-01, 11-30, 12-08)
- Full keyboard use; Key & conditions opens by right click or Shift+Enter; rows take conditions, binds and search. [12-09](decisions-archive.md#2026-12-09--maintainer--key--conditions-opens-on-right-click-no-button) (also 12-08, 12-03)
- Number fields take typing; HUD placement only in the editor; controls never jump; mods by manifest name. [12-01](decisions-archive.md#2026-12-01--maintainer--settings-switch-categories-in-place-number-fields-take-typing-placement-stays-in-the-hud-editor)
- Both fields of view held across restarts (portal gun FOV with no switch); portal visibility and save screenshot rows off; Render scale, Brightness, Intensity rows. [12-01](decisions-archive.md#2026-12-01--maintainer--the-client-remembers-both-fields-of-view-across-restarts) (also 11-30, 12-02)
- Our own console replaces the game's: a top bar, selectable, paste, completion, arrows walk suggestions; in a level it pauses like the stock console ([12-11](decisions-archive.md#2026-12-11--maintainer--the-clients-console-pauses-like-the-stock-console-always)). [12-01](decisions-archive.md#2026-12-01--maintainer--our-own-console-replaces-the-games) (also 12-01, 12-08)
- `developer 1` always on, no penetration boxes; console rows in Settings, top left lines 0. [12-08](decisions-archive.md#2026-12-08--maintainer--the-console-developer-always-on-no-penetration-error-boxes-its-display-settings-in-settings) (also 12-08)
- The client's chat is the only chat, with no switch ([12-11](decisions-archive.md#2026-12-11--maintainer--the-clients-chat-is-the-only-chat-with-no-switch)); it draws its own feed and box, without key hints or the client's and mods' own lines. [12-10](decisions-archive.md#2026-12-10--maintainer--the-client-draws-its-own-chat) (also 12-10)
- A key held since before a load stays held. [12-31]
- A clicked row takes the wheel and the arrow keys. [12-31]
- The SAR import brings the aliases a key runs, or all of them. [12-31]
- A few settings move to where a player looks for them. [12-29]
- Favourites in Settings, and its menu at the mouse. [12-26]
- A held letter or Tab acts once. [12-25]
- A held key acts once. [12-25]
- Session settings say what a row does. [12-24]
- A first start only gives Restart a key. [12-24]
- The console completes values, variables and custom actions. [12-24]
- The console completes a whole bind, and the client's commands are short. [12-23]
- One clear way to change a key on the key map. [12-23]
- Settings only holds what isn't set better elsewhere. [12-23]
- Two game actions on one press stay possible, and the key map says so. [12-23]
- Keys are changed on a picture of the keyboard and the mouse. [12-23]
- A slider's steps suit its setting. [12-23]
- Settings are laid out by what a player does. [12-23]
- Settings survive a crash, the game's own included. [12-23]
- A restart is as fast as it can be, and a normal end saves every setting. [12-23]
- Small settings changes, a takeover plays the WR, coop restarts begin with the run. [12-24]
- The console prints help text in full. [12-22]
- Fullbright in Session settings, default brightness 0.05. [12-20]
- One colour picker for every colour row. [12-19]
- A key held into a screen does nothing there until pressed again. [12-19]
- The Client owns saving the settings. [12-18]
- The old key settings leave the files. [12-18]
- Custom actions live in custom_actions.json. [12-18]
- Values by place live beside the setting. [12-18]
- Settings files get a clean, readable format. [12-18]
- Values by place replace Only in and Load rules. [12-16]
- One list of every bound key on Controls. [12-16]
- Slow walk is a held key, and works in challenge mode. [12-16]
- The SAR import's review stays quick with a big setup. [12-16]
- The SAR import matches every SAR setting the client has, but no HUD or crosshair. [12-16]
- The SAR import reads only autoexec.cfg unless the player picks more. [12-16]
- The imports are offered once and live in one Settings section. [12-16]
- Import a player's SAR setup. [12-16]
- Mode switch confirmations are a setting; Session settings switches at once. [12-16]
- The console's height is set by dragging its bottom edge. [12-16]
- Display mode switches work both ways without a restart. [12-16]
- Session settings: everything changed while playing, by context. [12-16]
- A click beside the Session settings panel closes it and still acts. [12-16]
- Display modes named by what they do. [12-15]
- Number controls step in sizes that suit the value. [12-15]
- Tools that act when used get rows that do what their bind does. [12-12]
- Dialogue mute is a native Settings row. [12-11]
- Run options in the Session settings panel. [12-12]
- In-play tools move to a Session settings panel. [12-12]
- Slow walk, fullbright and funnel into portals are Settings rows. [12-12]
- The game's pages show the client's rows; the portal gun rows go to Video. [12-12]
- Temporary key remaps are a custom action step, done at runtime. [12-12]
- The client's console pauses and unpauses exactly as the stock one. [12-11]
- Settings reads from the game's own settings to the client's. [12-11]
- Players build custom actions instead of writing scripts. [12-11]
- The client's console chatter goes behind one Settings row. [12-11]
- No coop setting spam; less console output from the client. [12-11]

### HUD and crosshair
- Elements stay at their anchor at any size; one layout per mode, picked automatically. [12-01](decisions-archive.md#2026-12-01--maintainer--a-hud-layout-per-mode-picked-automatically) (also 11-30)
- Every element customizable (size, opacity, options); a picker adds elements; edit all layouts; the info bar keeps out of the way. [12-02](decisions-archive.md#2026-12-02--maintainer--every-hud-element-is-customizable-in-the-hud-editor) (also 12-03, 12-07, 12-01)
- Inputs, speed, Attempt, readouts and the performance overlay start off; Inputs shows the game's own inputs. [12-06](decisions-archive.md#2026-12-06--maintainer--a-lighter-default-hud) (also 12-02, 11-29, 12-06)
- Attempt element shows session and reset stats, no restart hint; the HUD works for the coop guest. [12-01](decisions-archive.md#2026-12-01--maintainer--the-hud-works-for-the-coop-guest) (also 11-28, 12-02)
- The stock CM timer is off by default; the stock CM stats and cheated-run popups never show. [12-02](decisions-archive.md#2026-12-02--maintainer--the-stock-challenge-mode-timer-gets-a-setting-off-by-default) (also 11-30, 12-02)
- Crosshair and indicator show only when the game's crosshair would; indicator off switch; colour tints pictures; size steps. [12-10](decisions-archive.md#2026-12-10--maintainer--the-crosshair-hides-by-the-games-own-rules) (also 12-09, 12-06)
- A hidden playback bar leaves nothing behind; the HUD it lifts tweens back. [12-09](decisions-archive.md#2026-12-09--maintainer--a-hidden-playback-bar-leaves-nothing-behind)
- HUD panels have the same space at both sides. [12-31]
- HUD numbers tween their room at once, and a long name keeps its place. [12-31]
- The HUD's input delay counts from the press. [12-31]
- The Inputs element shows the use key. [12-26]
- The HUD editor asks before it throws changes away. [12-24]
- HUD options that every readout has are under Look, and the whole HUD has a scale. [12-24]
- The performance overlay shows rates above 999. [12-24]
- HUD readouts go to a float's full precision outside runs. [12-22]
- Hidden portal indicator needs Custom portal indicator on. [12-20]
- Crosshair sizes: one size in pixels and one Scale with resolution toggle. [12-20]
- Crosshair sizes take fractions of a pixel. [12-19]
- Everything the crosshair feature draws is per view. [12-19]
- Position HUD: origin or eye, origin by default. [12-19]
- In split screen each robot's view shows its own portal indicator. [12-19]
- HUD layouts move to hud_layouts.json. [12-18]
- The HUD status chip keeps the run badge's state colors. [12-16]
- HUD editor: the options panel always fits. [12-16]
- HUD editor: Add element doesn't take over the editor. [12-16]
- Latency on the Performance HUD, from the trace's own source. [12-16]
- No HUD element keeps room for a part it doesn't show. [12-15]
- Coop HUD splits keep the solo width and only show deltas as deltas. [12-14]
- A HUD element keeps no room for a part an option hides. [12-11]

### Timer, splits, ghost and triggers
- Pick the comparison (PB, golds, WR, other players' board runs); new maps start clean; works on every chamber. [12-01](decisions-archive.md#2026-12-01--maintainer--board-run-and-wr-comparisons-work-on-every-chamber) (also 11-30, 12-01)
- Your PB is the faster of board and local; first start imports board data; the boards know the player from the menu. [12-01](decisions-archive.md#2026-12-01--maintainer--your-pb-is-the-faster-of-your-board-run-and-the-local-pb) (also 12-01, 12-02)
- Golds include the finish segment; a coop split pair is one checkpoint; board-run splits and sum of best exact. [12-09](decisions-archive.md#2026-12-09--maintainer--a-board-runs-splits-a-watched-demos-end-and-the-sum-of-best-are-exact) (also 12-04)
- Demo positions are the feet; a board run's zone splits and ghost follow the run's own clock. [12-09](decisions-archive.md#2026-12-09--maintainer--a-board-runs-ghost-runs-on-the-runs-own-clock) (also 12-01)
- A fullgame run's time is its demos' time; fullgame demos and categories, SLA only experimental. [12-01](decisions-archive.md#2026-12-01--maintainer--a-fullgame-runs-time-is-its-demos-time) (also 11-28)
- The finish panel pauses the game, its demo ends at the finish; fullgame Restart restarts the run. [12-01](decisions-archive.md#2026-12-01--maintainer--the-run-finished-panel-pauses-the-game-and-its-demo-ends-at-the-finish) (also 12-02)
- The ghost races the compared run as an untextured player model in the trail's blue, moving every frame; in coop only the played robot's. [12-07](decisions-archive.md#2026-12-07--maintainer--the-ghost-model-matches-its-trail-and-moves-smoothly) (also 12-07, 12-03, 12-01)
- Built-in mtriggers with an editor; the whole split set shows from load; zones start hidden; map triggers too. [12-01](decisions-archive.md#2026-12-01--maintainer--trigger-displays-show-the-whole-set-from-the-maps-load) (also 11-27, 12-06)
- An import from the boards goes on where it stopped. [12-31]
- The import from the boards shows how far it is. [12-31]
- The ghost moves right with every player model. [12-29]
- A chamber races PB, WR or golds, and boards link demos only. [12-27]
- The Full game board loads whole, and the game's own timer sits under HUD. [12-25]
- A full game run that skipped a map never counts. [12-25]
- A full game run counts only its own maps. [12-25]
- A run keeps up to 256 splits. [12-25]
- A full game run keeps its marks through chambers. [12-25]
- The boards aren't asked for the same thing twice in a row. [12-25]
- Reload level leaves a full game run alone. [12-24]
- The run picked with Compare is kept between starts. [12-24]
- No row switches a timer off. [12-24]
- Restart when behind your PB. [12-24]
- The Full game board scrolls through the whole speedrun.com board. [12-20]
- Brush boxes from the map are turned by the entity's angles. [12-19]
- A reset counts once, when the timer ends the attempt. [12-18]
- The LiveSplit import brings everything a splits file holds. [12-16]
- Import fullgame splits from a LiveSplit file. [12-16]
- The finish screen's Splits tab picks its own comparison. [12-16]
- No Gold or Time save columns on any splits list. [12-16]
- The coop ghost shows where the compared run really was. [12-14]
- Practice mode shows and saves no golds. [12-12]
- Every board scrolls the whole board, pictures paced. [12-12]
- Coop splits compare each player, shown as colour-only pills. [12-12]
- Paused time counts on sp_a1_wakeup only. [12-11]

### Practice and recorded partner
- Practice can start maps in CM; Restart restarts any level; coop maps start Solo Co-op; sessions return to Practice. [12-07](decisions-archive.md#2026-12-07--maintainer--practice-can-start-maps-in-challenge-mode) (also 12-07, 12-05, 12-10)
- Savestates are in memory with file fallback, practice only, also in split screen; a loop between split zones. [12-01](decisions-archive.md#2026-12-01--maintainer--savestates-redirect-by-file-name-lean-mounts-wait) (also 12-05, 12-01)
- The partner plays like a real player from board runs' inputs, as accurately as local runs, aiming as its runner. [12-08](decisions-archive.md#2026-12-08--maintainer--the-recorded-partner-replays-board-runs-as-well-as-local-ones) (also 12-08, 12-06, 12-09)
- It reproduces its run's effects, drops and portals on every map through one mechanism. [12-10](decisions-archive.md#2026-12-10--maintainer--the-recorded-partner-reproduces-its-runs-effects-on-every-map) (also 12-09, 12-10)
- The partner has a body and plays like a real player: the two can block each other and use each other's portals, by general rules, nothing per map. [12-21](decisions-archive.md#2026-12-21--maintainer--the-recorded-partner-plays-like-a-real-player)
- It trusts the player: the measure is the record's pace, a wait ends as soon as what it waits for is there, and none is added for a player who is behind. [12-22](decisions-archive.md#2026-12-22--maintainer--the-partner-trusts-the-player-like-a-challenge-mode-partner-does) (also 12-20)
- One scan of the run finds what each robot uses of the other's; the partner keeps it, times itself to it or waits until the player is ready. [12-21](decisions-archive.md#2026-12-21--maintainer--one-relation-scan-instead-of-a-hold-per-mechanic) (also 12-21)
- It plays only the record's route; on another it stands and says what it needs. [12-22](decisions-archive.md#2026-12-22--maintainer--the-partner-only-has-to-play-the-records-route)
- In challenge mode it stays down after a fall until a run start, a restart or a savestate load; it takes no damage, and no second try is built. [12-22](decisions-archive.md#2026-12-22--maintainer--a-partner-that-fell-stays-down) (also 12-22)
- No meeting points, no catch up, no savestates at them; a stuck partner isn't moved on. The chat and the Splits tab show its waits, in Practice mode. [12-22](decisions-archive.md#2026-12-22--maintainer--meeting-points-are-removed) (also 12-21, 12-19)
- Partner timing is Adaptive (default) or Exact, by those names everywhere (saved as `adaptive`, `strict`); Exact never waits. [12-21](decisions-archive.md#2026-12-21--maintainer--partner-timing-reads-adaptive--exact-setting-rows-grow-to-fit) (also 12-20)
- A player's portal counts for the partner when its opening overlaps the run's portal, on the same surface. [12-19](decisions-archive.md#2026-12-19--maintainer--a-runners-portal-counts-for-the-partners-wait-anywhere-over-the-runs)
- Every coop chamber's record pair has to finish with either robot as the partner; stalls are fixed at their cause, never per map or with faked game events. [12-20](decisions-archive.md#2026-12-20--maintainer--recorded-partner-finishes-every-coop-chamber-on-both-sides) (also 12-20)
- It is tested against more than its own recording: players driven by other people's runs, in the game. The simulator is dropped (#1564, 2026-12-22). [12-21](decisions-archive.md#2026-12-21--maintainer--a-better-way-to-test-the-partner-than-its-own-recording)
- In Exact it is placed on its run every tick, as p2-practice does, with the game's own movement on; without the placement there is no partner. [12-14](decisions-archive.md#2026-12-14--maintainer--the-recorded-partner-plays-like-p2-practice-with-nothing-left-of-the-old-drive) (also 12-14, 12-12)
- A whole AMC run with it is being built: adaptive only, with recoveries, on the best segments of the board's top runs (2026-12-26, above); starts at the Calibration Course, a course or a level. [12-19](decisions-archive.md#2026-12-19--maintainer--full-run-practice-starts-at-a-course-or-a-level-never-in-the-hub) (also 12-19)
- Practice and pause stay with the session they belong to. [12-31]
- Out of challenge mode the Practice screen's partner plays the full game route. [12-31]
- In Practice, Select chamber is the Practice screen. [12-31]
- The recorded partner gets through the whole co-op run. [12-29]
- Button sticks are possible in split screen practice. [12-29]
- With a recorded partner, Select chamber is the Practice screen. [12-29]
- No recoveries in challenge mode, and none tested on its routes. [12-27]
- The hub plays as in a real run when practising AMC. [12-26]
- Karaoke subtitles for practice. [12-26]
- A whole AMC run with the recorded partner. [12-26]
- The recorded partner always plays the WR, for now. [12-26]
- In coop an instant restart begins where the robots drop. [12-25]
- The first restart in Practice is instant too. [12-25]
- Takeover, instant savestates and restarts have one place each; no segment loops. [12-24]
- A takeover is set up before the level starts. [12-23]
- Practice is set up on the Practice screen only. [12-23]
- Takeover: exact, smooth, and pickups are points too. [12-23]
- Instant restarts, takeover and the route line. [12-23]
- Savestates come to online coop. [12-22]
- The map goes as in the recorded partner's run. [12-22]
- The recorded partner goes through the player's portals where they are. [12-22]
- Exact is the recording, tick for tick. [12-22]
- Practice out of challenge mode is the plain chamber, without a recorded partner. [12-22]
- The recorded partner makes its last shot for a late player. [12-22]
- The recorded partner says its waits and falls in the chat. [12-22]
- The recorded partner always pings and taunts. [12-22]
- You play in Session settings takes effect in the running chamber. [12-22]
- A savestate or bookmark load keeps the keys held now. [12-19]
- Instant savestates are for one game, never a setting. [12-16]
- Instant savestates only by choice, with one-click restarts; no savestates on save files. [12-15]

### Demos
- Demos carry the client's data in the moderators' Plugin Demo Data format, every file signed by the client. A player's `record` file is signed in place (the one write into the game folder). [12-11](decisions-archive.md#2026-12-11--maintainer--demos-follow-the-moderators-plugin-demo-data-format) (also 12-10, 12-02)
- A demo's setup-changing commands are blocked; SP demos start tick-aligned; CM demos show the CM timer, nothing saved. [12-02](decisions-archive.md#2026-12-02--maintainer--demos-cant-change-the-players-setup-as-they-play) (also 12-02)
- Leaving a demo leaves no button held and menus usable; rewinding keeps the bar; names have no dot. [12-01](decisions-archive.md#2026-12-01--maintainer--rewinding-keeps-the-playback-bar-watch-demo-has-to-really-work) (also 12-01)
- Downloaded demos are in cache/demos. [12-31]
- What a demo has of the player's commands. [12-29]
- A full game run's demos tell how the run really ended. [12-26]
- The first demo identifies the starting save. [12-25]
- A row on the Demos screen always leads to its demo. [12-25]
- Moving through a fullgame run's demos while they play. [12-20]
- Playback: lists end on any exit; the bar reaches the end. [12-20]
- The fullgame timer shows a fullgame run's demos as they play. [12-19]
- Fullgame demo playback: run order, leaving, no CM for fullgame runs. [12-19]
- Leaving a demo asks first, and the demo pauses meanwhile. [12-19]
- A run's demos are recorded through its loads. [12-18]
- Dropped demo messages at a level change are flagged. [12-18]
- A save start's save goes into the demo. [12-18]
- Pause records say what the fullgame timer counted. [12-18]
- A key's Action commands count through aliases (#1360). [12-18]
- Demos record the values by place the client sets by itself (#1339). [12-18]
- A library the client can't hash stays in the demo, marked. [12-18]
- A Run mode demo records which key ran which Action commands (#1342). [12-18]
- Every watched demo gets its splits, not only the client's own. [12-14]
- Coop board run splits from demos use the run's own clock. [12-14]
- Demo jumps land only on ticks that play in step. [12-14]
- A watched demo compares its splits like a live run. [12-14]
- A player's own `record` demo is signed where the engine wrote it. [12-11]
- Demos follow the moderators' Plugin Demo Data format. [12-11]

### Coop
- Invites accept from a card, list with profile pictures; a real, legal host swap both agree to. [12-02](decisions-archive.md#2026-12-02--maintainer--swapping-the-coop-host-is-a-real-legal-host-swap) (also 12-07, 12-01)
- Split screen shows only your robot (`ss_pipsplit 2`); a setting keeps the partner's view open. [12-05](decisions-archive.md#2026-12-05--maintainer--split-screen-shows-only-the-controlled-robot) (also 12-06, 12-09)
- Coop runs reset progress from the lobby; pause menu chamber change keeps the session, with the CM sidebar. [12-01](decisions-archive.md#2026-12-01--maintainer--coop-runs-reset-progress-from-the-lobby-the-games-own-way) (also 12-01, 12-02)
- Spawn fix always on; score panel, SAR chat lines and coop loading videos hidden. [12-03](decisions-archive.md#2026-12-03--maintainer--coop-spawn-fix-always-on-with-no-pause-screen) (also 12-01, 12-07)
- A coop guest's bookmarks load through its P2SR host, Practice on both sides; the host can refuse them. [12-11](decisions-archive.md#2026-12-11--maintainer--a-coop-guests-bookmarks-are-built-now-through-the-host)
- CM flags work in coop and a coop run finishes at them; either player can restart. [12-07](decisions-archive.md#2026-12-07--maintainer--a-coop-run-finishes-at-the-flags) (also 12-07, 12-10)
- The coop reset before a run keeps the session. [12-31]
- The reset before a coop run may write each player's saved progress. [12-28]
- A host swap is one loading screen. [12-26]
- Restart in online coop without a coop category. [12-24]
- The client skips the AMC intro with stopvideos, in Run mode too. [12-19]
- The load delay is a coop session setting, never saved. [12-19]
- A load delay like SAR's, for Bridge Testing runs. [12-19]
- A coop partner leaving returns the player to the coop lobby. [12-18]
- Coop invites only from friends, only for Portal 2. [12-18]
- Swap host shows greyed with its reason instead of vanishing. [12-18]
- Coop resets clear the dialogue flags too. [12-18]
- The chat filter also hides older SAR versions' sync messages. [12-14]
- The client's chat is the only chat, with no switch. [12-11]
- A coop guest's bookmarks are built now, through the host. [12-11]
- A player Steam reports as not logged on is dropped. [12-11]

### Modpacks, mods and fixes
- Hot-reloadable modpacks from user data, as VPKs at the head of the list; a loose VPK counts. [12-01](decisions-archive.md#2026-12-01--maintainer--modpacks-start-now-practice-only) (also 11-30, 12-07)
- Modpacks: any in Practice; in Run mode only approved ones (by content) or ones of listed textures only, and one still mounted makes the run not legal ([12-18](decisions-archive.md#2026-12-18--maintainer--run-mode-allows-listed-custom-textures-without-modpack-approval)); never change collision. [12-02](decisions-archive.md#2026-12-02--maintainer--modpacks-mark-a-run-only-while-one-is-loaded) (also 12-01, 12-02)
- Switching a modpack off is safe; a change in a map restarts the level; mod changes restart only if safe, else quit. [12-02](decisions-archive.md#2026-12-02--maintainer--a-modpack-change-applied-in-a-map-restarts-the-level) (also 12-02, 12-08)
- Workshop maps: only what the player picks is downloaded, into the client's own folder; the game's own sync stays paused. [12-25](decisions-archive.md#2026-12-25--maintainer--workshop-maps-and-rti-come-to-the-client) (also 12-01)
- Portal gun options; the disappearing gun fix is always on. [12-02](decisions-archive.md#2026-12-02--maintainer--the-portal-guns-view-model-options-come-over-from-sourceautorecord)
- Heavy entities sent when hosting coop; Steam logon kept, except a player not logged on ([12-11](decisions-archive.md#2026-12-11--maintainer--a-player-steam-reports-as-not-logged-on-is-dropped)); slot serials practice only. [12-02](decisions-archive.md#2026-12-02--maintainer--heavy-entities-are-always-sent-when-hosting-coop-as-blue) (also 12-02)
- The community's verified modpacks are approved. [12-31]
- The mod SDK's package is named after the mod API. [12-26]
- Modpacks count as approved in Run mode. [12-19]
- Modpack hashes are BLAKE3, without a format change. [12-19]
- Run mode allows listed custom textures without modpack approval. [12-18]
- Mod settings live with the mods; plain actions on Mods and Modpacks are icons. [12-14]

### Viewsnaps
- A player's own viewsnap routes are never lost to an edit. [12-25]
- No viewsnap arms until Arm next snap has a key. [12-25]
- Practice has the viewsnaps of the chamber's mode. [12-25]
- The SAR import brings over viewsnap_enable_on_load. [12-24]
- The set and route lists show what is in use and whose it is. [12-23]
- The viewsnap recorder follows the two decimal limit. [12-23]
- Viewsnaps: what a client may do with the mouse. [12-18]
- Viewsnaps: arming at a challenge mode load is a row, on by default. [12-18]
- Viewsnaps: a restart or reset puts the mouse back in every mode. [12-18]
- Viewsnaps: the per-axis auto divider stays on by default. [12-18]
- Viewsnaps put back the exact sensitivity and land the same way every time. [12-18]
- Angle decay rows, viewsnaps and the snap hint on by default. [12-18]
- In challenge mode a snap is fully active from the first input. [12-18]
- Viewsnap base sets update online like the trigger base sets. [12-18]
- Viewsnap route lists and the snap hint card. [12-18]
- Viewsnap axis lock, no per-snap divider, route choices from data (#1326). [12-18]
- Viewsnap route editor opens from Practice tools; own Viewsnaps page in Settings (#1325). [12-18]
- Viewsnap routes are per-map sets like trigger sets (#1315). [12-18]
- Viewsnaps work like srconfigs: no landing detection (#1314). [12-18]
- Viewsnap hint progress and Session rows (#1309). [12-18]
- Viewsnap routes stored like trigger sets; mini-snaps (#1306). [12-18]
- Viewsnap route editor: route choice, Try snap, recorded snap shown (#1310). [12-18]
- Viewsnap route editor is an in-game panel, in Run mode too (#1300). [12-17]
- Viewsnap options live in Session settings (#1303). [12-17]
- Auto count divider: per axis, only while armed (#1296). [12-17]
- Viewsnaps feature details (#1286). [12-17]

### Workshop maps
- Workshop maps' backgrounds are as sharp as their pictures allow. [12-31]
- Coop workshop maps. [12-26]
- The Workshop page's card tells what a map is. [12-26]
- Workshop maps show their picture behind the page and the load, and can be deleted. [12-26]
- A workshop map's demo has its attempt's time. [12-26]
- Workshop maps download into the client's own folder. [12-25]
- What the end of a workshop map does. [12-25]
- Workshop maps and RTI come to the client. [12-25]
- Each demo of a workshop map counts as one. [12-25]

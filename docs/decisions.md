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
screen" of 2026-12-29 say about takeovers. docs/practice-takeover-plan.md.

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
over key. docs/practice-takeover-plan.md, section 2, has the details.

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

### 2026-12-31 · maintainer · 1.0.0 is on hold
**Decision:** 1.0.0 doesn't come out on New Year. It has no new date, and waits for the maintainer's word.
**Means:** nothing of it was built, tagged or scheduled. The release branch and its draft PR stay as they are and keep
taking what lands on `main`. This replaces the date in "1.0.0 comes out at 0:00 UTC on New Year" below; its way of
publishing stays.
[#2350](https://github.com/aIIison/client/pull/2350).

### 2026-12-31 · maintainer · A release candidate goes out before 1.0.0
**Decision:** testers get everything of 1.0.0 at once, but nothing in it says that the client is approved for runs.
**Means:** `v1.0.0-rc.1` is `main` with a changelog section of its own, so its README and pre-run check still wait for the
approval, and it submits no runs. The tagged commit isn't merged: the section of 1.0.0 has the same changes.
[releasing.md](releasing.md).

### 2026-12-31 · maintainer · 1.0.0 submits runs, also unverified ones
**Decision:** submitting runs to the boards is part of 1.0.0. A run is kept back only when it surely isn't legal, with
`sv_cheats` for example. One that is only unverified, such as with a modpack nobody approved yet, goes to the boards.
**Means:** `submitting_approved` is `true`; it stays off until the player turns it on. A run that counts is submitted, the
same rule as for the game's own upload, and its demo says what was on. Development builds submit nothing. The maintainer
submitted a real run to board.portal2.sr with 1.0.0-rc.1317 the same day, and it worked.
[board_submit.md](board_submit.md).

### 2026-12-31 · maintainer · Linux and the shadow fix's stamp hold nothing back
**Decision:** the checks on Linux are done (#2247), and `vgui_shadow_skip` may stay "active" in the stamps of every map.
**Means:** neither is an open point for 1.0.0 any more. The approved modpacks come as a list from the maintainer.
[verification.md](verification.md).

### 2026-12-31 · maintainer · The first full release is 1.0.0, planned for New Year's Day
**Decision:** the next release isn't another beta but the first full one, 1.0.0. It is planned for 2027-01-01, once the
client is verified for runs, and goes out when the maintainer says so.
**Approved for runs:** by the boards' moderators, betsruner being the main one, as the maintainer said on 2026-12-31. No
conditions were named.
**Means:** the README and the docs no longer call the client a beta or unapproved. *Test versions too* is off by default,
so players move from the betas to full releases, and the Linux one-step install takes the newest full release.
Submitting runs to the boards is in it (the entry above).
[releasing.md](releasing.md), [verification.md](verification.md), [board_submit.md](board_submit.md).

### 2026-12-31 · maintainer · The coop reset before a run keeps the session
**Decision:** the maintainer's coop run ended in the menu on every start, as the lobby's progress reset left the session and
invited the partner again. That mustn't happen.
**Means:** #2409: once both players are in the run's first map, the lobby resets their progress the way Restart does, and the
run starts again in the same session. Alone, or in practice, the lobby still comes back. This replaces the fresh session that
the lobby's reset had until now. A map that the game's own reset never clears doesn't count as progress.

### 2026-12-31 · maintainer · The repository moves to the p2sr organization
**Decision:** the repository is to move from the maintainer's account to the `p2sr` organization, once they have access.
**Means:** #2406: clients take signed updates from `p2sr/client` as well, from 1.0.0 on, so the move breaks nobody's updates.
The addresses in the code and the docs change after the move. [releasing.md](releasing.md), "Moving the repository".

### 2026-12-31 · maintainer · The community's verified modpacks are approved
**Decision:** the maintainer sent the moderators' list of verified modpacks, 52 packs by checksum, for 1.0.0.
**Means:** #2404: the checksums are SAR's, a CRC-32 over the whole VPK, and are compiled into the client beside its own
list by BLAKE3. A modpack made only of listed VPKs counts as approved: no warning, no unverified badge. One with a
collision file still isn't loaded in Run mode. A new pack on the moderators' list needs a new client.
[re/modpacks.md](re/modpacks.md), [verification.md](verification.md).

### 2026-12-31 · maintainer · A key held since before a load stays held
**Decision:** a movement key that is down as a load begins is still down as the level starts, as in the stock game: routes
of some maps need it. A mouse move under the loading screen turns nothing.
**Means:** what the client drops at a level's start is the mouse's movement only, up to the level's first picture (#2402).

### 2026-12-31 · maintainer · A load has no menu sound
**Decision:** a restart, and any other load, opens and closes its loading screen silently, also when a key started it.
**Means:** issue 2400: `UiBackend::show_screen` and `hide_screen` ask for no sound for a screen that covers a load.

### 2026-12-31 · maintainer · An import from the boards goes on where it stopped
**Decision:** quitting the game, or boards that can't be reached, doesn't throw away an import that isn't finished: the next
start goes on with it, also with one the player started from Settings.
**Means:** `leaderboards.import_begun` holds whose import it is and when it began, until it is whole. The splits that came
in since then aren't asked for again, for 7 days at most. Scores and changelogs are, so no new run is missed. Nothing is
written to the store before everything is in, as before (#2393).

### 2026-12-31 · maintainer · What doesn't count shows as not legal
**Decision:** runs with a native mod that isn't the client's own, or with another server plugin, still don't count, and
the badge says so: not legal instead of unverified.
**Means:** the same for game settings the client can't read. "Unverified" is left for what counts: a content mod or a
modpack that isn't approved, and a pending fix (#2395).

### 2026-12-31 · maintainer · Downloaded demos are in cache/demos
**Decision:** the demos the client downloads from the boards belong with its other caches.
**Means:** `<user data>/cache/demos` instead of `<user data>/demo_cache`. The next start moves what the old folder has and removes
it when it is empty (`move_old_cache`). Going back to an older client downloads the demos again.
[#2388](https://github.com/aIIison/client/issues/2388).

### 2026-12-31 · maintainer · The import from the boards shows how far it is
**Decision:** while the player's times come in from the boards, every menu shows a small progress, and the game never does.
**Means:** `Ui::progress( text, share )`: a tab at the top edge, in the margin that every screen and the HUD leave free. The toasts'
corner has a screen's key hints or details, which an import of minutes would cover. The toast at the start of the import is
gone, the one with its result stays. [#2387](https://github.com/aIIison/client/issues/2387).

### 2026-12-31 · maintainer · HUD panels have the same space at both sides
**Decision:** a HUD panel has as much space right of what it shows as left of it.
**Means:** a number's room is the width of its text in the HUD's font (`hud::text_width`, in em), no longer a digit's width for
each character: a point, a minus or a space is narrower. A unit test compares it with the font. The units (ms, %, u/s) end where
the panel does. [#2385](https://github.com/aIIison/client/issues/2385).

### 2026-12-31 · maintainer · A clicked row takes the wheel and the arrow keys
**Decision:** a slider steps with the mouse wheel and the arrow keys, in the same steps as the number rows, finer where the
value is small. Both only work on a row that was clicked, so scrolling through a page changes no setting by accident.
**Means:** a click takes the row, and its slider turns blue. Then the wheel (slider rows) and Left and Right (slider and − + rows)
step it. The mouse on another row lets go of it. A row the mouse is only on does nothing: the wheel scrolls the page. Without a
mouse nothing changes: Up and Down pick a row, Left and Right step it. After such a click Left and Right step the number until
something is typed into it; then they move the text cursor. The volumes step in 1% up to 10% and in 5% above.
[#2382](https://github.com/aIIison/client/issues/2382).

### 2026-12-31 · maintainer · HUD numbers tween their room at once, and a long name keeps its place
**Decision:** when a HUD number gets shorter or longer, everything around it moves in the same moment, tweened. A long name the
timer compares against is cut before the place after it: "MilkyFrenchT… (WR)".
**Means:** the wait of 2 seconds before a shorter number gave its room back is gone, which replaces that part of the entry
"No HUD element keeps room for a part it doesn't show". A number that flickers between 99 and 100 moves a little each time.
Each number sends its width and the room it still lacks or has too much (`<name>_width`, `<name>_lead`, `HudElementBase::number`),
as RmlUi tweens only what a class changes. [#2381](https://github.com/aIIison/client/issues/2381).

### 2026-12-31 · maintainer · The SAR import brings the aliases a key runs, or all of them
**Decision:** the player chooses whether only aliases bound to a key come over, or every alias. The review may not lag.
**Means:** "Aliases: Bound to a key / All" beside the search; the first is what it did before. An alias without a key becomes
a custom action without one, and one that can't come over is under Skipped with its reason. The review is one list, of which
only the rows in view are in the document. Its rows are equally tall, so a long text is cut there and stands in full under
the list. [#2376](https://github.com/aIIison/client/issues/2376).

### 2026-12-31 · maintainer · Practice and pause stay with the session they belong to
**Decision:** Practice pressed in Full game ends when the player goes back out: the client is in Run mode again. Select
chamber lists only the chambers of the game being played, single player or coop. Settings opened from the pause menu shows
the paused game behind it, not a menu picture.
**Means:** `RunMode::practise_until_menu` turns Practice on for one start, and leaves Practice alone that was on already.
The Practice and Workshop pickers follow the session's kind, and offer both only from the main menu.
[#2375](https://github.com/aIIison/client/issues/2375).

### 2026-12-31 · maintainer · 1.0.0 comes out at 0:00 UTC on New Year
**Decision:** 1.0.0 is published on 2027-01-01 at 0:00 UTC, built and tried before. The maintainer says when it is built, as
small fixes still come in, and tests a build made from the release branch until then, not one of `main`.
**Means:** the *Publish* workflow waits for the moment and publishes the tried draft
([releasing.md](releasing.md), "Publishing at a set time"). It runs only after the maintainer's yes to that draft.
[#2379](https://github.com/aIIison/client/issues/2379).

### 2026-12-31 · maintainer · The menu pictures keep their texture and their text
**Decision:** the first upscaled pictures looked too smooth and garbled the text in them, so a better upscaler makes them.
**Means:** `scripts/menu_pictures.py` uses Kandinsky ImageSR 2.0 Flash instead of Real-ESRGAN, and gives it all 1024 lines
the game has instead of 576. The game's file has the words on one monitor too small for any upscaler, so
`scripts/lib/sign_text.py` sets them again; its last word, "elevators", is the likeliest reading, not a known one.
[#2373](https://github.com/aIIison/client/issues/2373).

### 2026-12-31 · maintainer · Workshop maps' backgrounds are as sharp as their pictures allow
**Decision:** the picture behind the Workshop page and a workshop map's load may not look low in quality: it comes in a
better size where there is one, and is blurred where there isn't.
**Means:** the background has its own copy of the picture, up to 1920 pixels wide instead of 512. Maps from the game's own
editor only have 555 x 312, so a picture under 1600 pixels is softened, more the smaller it is. A small one saved beside a
downloaded map is replaced when the map is marked. One condition in the vendored stb_image is changed: it refused some of
the JPEGs that Steam sends. [map.md](map.md), [#2348](https://github.com/aIIison/client/issues/2348).

### 2026-12-31 · maintainer · Menu pictures are upscaled, and nothing is overbrightened
**Decision:** the game's own pictures behind the menus are upscaled with AI, as they looked bad on a large screen, and ship
as files instead of being read from the game. They aren't in the repository but beside the startup film. The adjustment of
brightness and colour, which made some pictures too bright, is redone the way colour grading is done, for these and for the
challenge mode chambers.
**Means:** [#2349](https://github.com/aIIison/client/issues/2349). `scripts/menu_pictures.py` makes the 11 pictures and
`scripts/lib/menu_pictures.ps1` adds them to packages and installs. Both sets share one grade (`scripts/lib/picture_grade.py`): a
dark picture stays dark, highlights keep their detail, and only muted colours get richer. The client no longer changes a
picture while it runs. This replaces how the entries of 2026-12-27 and 2026-12-28 got theirs. Back in the main menu, the
next picture fades in as soon as it is read.

### 2026-12-31 · maintainer · The startup film is sharp on every screen
**Decision:** the startup film doesn't look blurry on a screen larger than its own 1920 x 1080.
**Means:** the player draws it at its window's real size with a sharp filter (`sharp_luma` in `src/splash/splash.hlsl`, and
the same for Linux in `painter_linux.cpp`), where Windows stretched the finished picture before. The film's files stay as they
are, and at 1920 x 1080 every pixel is the same as before. [#2346](https://github.com/aIIison/client/issues/2346).

### 2026-12-31 · maintainer · The Full game screen's pictures change by themselves and fit the category
**Decision:** the picture behind the Full game screen fades to the next one on its own, not when another category is
selected. Single player categories show only single player pictures, coop ones only coop pictures.
**Means:** the main menu goes on through its pictures behind the screen, which now asks it for one of the two kinds
(`GamePictures::show_only`) and shows the same one. The setting "Moving background" is gone: the pictures always change
and drift.
[#2344](https://github.com/aIIison/client/issues/2344).

### 2026-12-31 · maintainer · Boxes and lines have smooth edges in a tilt
**Decision:** the boxes around keys, and every other line and box in the menus' tilted columns, have no steps or breaks.
**Means:** the renderer gives a border the edge it already gave a plain box, which fades over one pixel (`soft_shape` in
`src/ui/render/render_d3d9.cpp`). On whole pixels it looks as before. [#2343](https://github.com/aIIison/client/issues/2343).

### 2026-12-31 · maintainer · Tilted text is as sharp as the rest
**Decision:** text in the menus' tilted columns isn't blurry any more.
**Means:** whatever is drawn under a transform goes through a sharper filter of its own (`ps_tilted` in
`src/ui/shaders/ui.hlsl`), text and icons alike, so a new tilted column needs nothing for it. What stands straight is drawn
pixel for pixel, as before. [#2341](https://github.com/aIIison/client/issues/2341).

### 2026-12-31 · maintainer · Submitting runs goes to board.portal2.sr
**Decision:** an account is linked with board.portal2.sr's key, and runs go there once the client is approved. Boards, times
and demos are still read from preview.portal2.sr.
**Means:** `BoardSubmit::base_url` no longer follows the address the boards are read from. A key of preview.portal2.sr doesn't
count any more, so such an account has to be linked again. No run is submitted before the approval, as before.
[board_submit.md](board_submit.md), [#2338](https://github.com/aIIison/client/issues/2338).

### 2026-12-31 · maintainer · No cursor over the startup film, and no loading cursor left in the menu
**Decision:** the cursor stays hidden while the startup film plays, and the menu never keeps Windows' loading cursor.
**Means:** [#2337](https://github.com/aIIison/client/issues/2337): the film hides the cursor it shares with the game, and the
game's window gives Windows the game's own cursor whenever it is asked. [re/frontend.md](re/frontend.md), "Windows' own
loading cursor".

### 2026-12-31 · maintainer · Out of challenge mode the Practice screen's partner plays the full game route
**Decision:** a coop chamber started from the Practice screen without challenge mode gets the recorded partner of the All
Main Courses run instead of none. Select chamber opens the Practice screen in a full run with a recorded partner, too.
**Means:** [#2335](https://github.com/aIIison/client/issues/2335): the start is a full run's session from that chamber, so it
goes on to the end of the course, and its demos are downloaded on a press. It is the default as in challenge mode, once the
demos are here. The entry below no longer leaves the menu's own list to an AMC run.
[recorded_partner.md](recorded_partner.md), "A full run".

### 2026-12-31 · maintainer · In Practice, Select chamber is the Practice screen
**Decision:** the pause menu's Select chamber opens the Practice screen over the paused map in every practice session, not
only in one with a recorded partner. Nobody has to leave for the main menu to get there.
**Means:** [#2333](https://github.com/aIIison/client/issues/2333): single player chambers start from there too, also out of a
coop session played alone. The menu's own list stays in Run mode, with a partner online and in a whole AMC run, and a
workshop map keeps the Workshop page. A takeover still starts from the main menu only. This widens "With a recorded partner,
Select chamber is the Practice screen" of 2026-12-29 and replaces what "Select chamber never leaves the map" of 2026-12-26 says
about Practice. [recorded_partner.md](recorded_partner.md).

### 2026-12-31 · maintainer · The HUD's input delay counts from the press
**Decision:** the number has to show what the FPS cap and the latency settings do to the delay a player feels.
**Means:** [#2333](https://github.com/aIIison/client/issues/2333): it now includes the wait until the game next reads the
input, on average half a frame, which the cap decides. [re/latency.md](re/latency.md), [verification.md](verification.md).

### 2026-12-30 · betsruner · Work through the Linux queue
**Decision:** check every open Linux issue on the real machine and submit fixes for review.
**Means:** verify the benchmark display in #2227 before comparing the modes in #2234, report
the save and restore timings in #2233, finish the Workshop review in #2236 and track the
remaining game checks in #2247.

### 2026-12-30 · maintainer · Slow frames are only fixed in ways a run may use
**Decision:** the work on the 1% low goes on with what #2297 left, but only with changes that can be legal in a run. What can't be
is left out.
**Means:** a change may alter when and how the client and the renderer do their own work. It may not alter what the game
simulates, sends or writes into a demo, nor show the player's own view later than the game does. #2308 (a split's layouts) and
#2231 (which frames redraw the partner's view and the shadows) stay within that.

### 2026-12-30 · maintainer · Slow frames while playing come first, and Reflex and Anti-Lag 2 have to be done properly
**Decision:** the average frame rate is good enough; the next thing to improve is the slowest frames, the 1% and 0.1% lows. Those
in the middle of real play count for more than a hitch right after a load. A fix may not change what the game does in a run.
Reflex and Anti-Lag 2 are to be as good as the vendors make them possible, not only switched on.
**Means:** slow frames are found with a profile of a real run, driven on a live server (`p2sr_test_drive`), not with the player
standing still. #2297 and `docs/performance.md`, "Hitches in a run"; the latency modes are #2296 and #2298. Reflex and Anti-Lag 2
now run together with the client's own pacing, which no longer steps aside for them (it replaces that part of the entries of
2026-12-15): alone, the driver's wait was no faster in any case measured, and did nothing with vsync. The client
now sets one DXVK option at start, `dxvk.trackPipelineLifetime = False`; those for latency stay unset (#1167).

### 2026-12-30 · maintainer · Benchmarks never run hidden
**Decision:** whatever measures performance shows the game in front, even where hiding it seems to cost nothing. Only tests whose
result doesn't depend on performance run hidden.
**Means:** `-FullSpeed` now also brings the game to the front (`scripts/game_test.ps1`), so `bench.ps1`, `latency_bench.ps1` and
every run that measures frames do. `latency_bench.ps1 -SameDesktop` is gone, as every mode runs in one game in front. AGENTS.md
("Testing in the game") and `docs/benchmarking.md` say so. Linux stays on its hidden display. It replaces what the entry of
2026-12-29 says about hidden runs.

### 2026-12-29 · maintainer · The startup film asks about instant savestates
**Decision:** where the startup film can play, the question about instant savestates is a part of it, not a dialog before it. The
lights go on, the film stands still before the floor breaks, and the answers lie over the floor in the look of the main menu's
buttons. There is no scene that waits: with the answer the same film goes on.
**Means:** `src/splash/question.cpp`, `docs/map.md`, "The startup film". Without the film the dialog asks as before.

### 2026-12-29 · maintainer · Benchmarks run at full speed, and the client is never slower than the game
**Decision:** a benchmark measures the game at the best it can do. It stays hidden only because, and as long as, that costs no
performance; when it does, the benchmark runs in front, even if that interrupts whoever is at the computer. The client should
be as fast as it can be and free of hitches, and nowhere slower than the game without it.
**Means:** test games keep their lowered priority, benchmarks don't have it any more (`-FullSpeed`: 572 fps instead of 365 in
split screen, as much as in front). `AGENTS.md`, "Testing in the game" and "Performance"; `docs/benchmarking.md`. A place where
the client is slower than the stock game is a bug.

### 2026-12-29 · maintainer · A slower refactor is announced
**Decision:** performance stays very important. Whoever is asked for a refactor that would make the client measurably slower
says so, from what they know and predict; no benchmark is needed for that.
**Means:** `AGENTS.md`, "Performance".

### 2026-12-29 · maintainer · Checks of the game on Linux go to betsruner for now
**Decision:** betsruner checks the game on Linux on a real computer. A merge waits for CI's Linux build and tests, not for a
game run there.
**Means:** the list is in [#2247](https://github.com/aIIison/client/issues/2247). A change that needs a look on Linux adds a
line there.

### 2026-12-29 · maintainer · A refactor may change a contract
**Decision:** a shared header is no reason to leave a refactor half done. When the behaviour stays the same, the header
changes with it. Only a change in what it promises needs approval first.
**Means:** `AGENTS.md` ("Contracts"), [contracts.md](contracts.md) and [plan.md](plan.md) say so. The mod API
(`sdk/p2sr_mod.h`) stays append-only, as mods that others built depend on its layout. What issue 2206 left in place only
because of `core/client.h` goes too.

### 2026-12-29 · maintainer · Everything that describes the game is declared in the SDK
**Decision:** signatures, offsets into the game's code and the types of its functions stand only in `src/source_sdk/`. The
code outside calls the game's functions by their names there and keeps no pointers to them.
**Means:** [#2242](https://github.com/aIIison/client/issues/2242). One class template calls every kind of declared function,
and the exported ones can be called directly too. The offsets into `CMaterialSystem::EndFrame` are declarations now, so
the byte in front of each is no longer compared either.
`scripts/check_style.py` finds what stands elsewhere; docs/style.md, "The game's functions in one place", has the rule and
its one exception, a struct that a test fills.

### 2026-12-29 · maintainer · Short names for the SDK's declarations
**Decision:** the types that declare the game's functions have one short name each instead of a template in a template,
and a class that owns something is in PascalCase everywhere.
**Means:** `Method`, `Function`, `ExportedMethod`, `Export`, `WinApi`, `VMT` (was `MethodTable`), `FunctionHook` and
`WinApiHook`; a class's name for its VMT is written once, for both compilers; `X.mark( n )` instead of
`X.signature( ).mark( n )`. `com_ptr` is `ComPtr`, and four more classes got such names. docs/style.md, "The game's
functions in one place", has the list.

### 2026-12-29 · maintainer · What a demo has of the player's commands
**Decision:** a demo writes a console command's arguments only when the command matters for gameplay, and any other by its name
alone. Chat, sign-ins, passwords and what the game itself keeps out of demos are never written, and no raw typed text is.
What was done before a recording belongs to its level: it begins as that level begins to load, has a limit, and is dropped
with the next one. A result says no more than the client saw: asked, applied, blocked or unknown.
**Means:** issue 2203. The list is in `src/features/demos/recorded_commands.cpp`, and `docs/verification.md`, *Commands and
input*, says how to read it.

### 2026-12-29 · betsruner · Measure Linux performance on the Radeon
**Decision:** finish the real-GPU checks in [#2170](https://github.com/aIIison/client/issues/2170)
and submit the measurements for review.
**Means:** [performance.md](performance.md#linux-on-a-radeon-rx-7600) records the Linux machine,
the scenes and the frame times. The issue tracks the checks that need different hardware or a
visible desktop and links to the performance problems found.

### 2026-12-29 · maintainer · An event has room for 128 listeners
**Decision:** `Events::max_listeners` in the frozen `core/events.h` goes from 64 to 128.
**Means:** issue 2222. Fixes, HUD elements and screens each listen for themselves now, and the frame event was full.

### 2026-12-29 · maintainer · A game class says that it has a virtual destructor
**Decision:** a class in `src/source_sdk/` whose functions sit one slot later on Linux only because of its virtual
destructor says so once, in a line right before them that reads like C++. Their Linux slots are then not written out.
The functions themselves stay `Virtual< type, slot > Name;`: forms with the name first were looked at and not taken.
**Means:** `using VirtualDtor::Virtual;` (`interface.h`), in 18 classes. `docs/style.md`, "The game's functions in one
place", shows it.

### 2026-12-29 · maintainer · The recorded partner gets through the whole co-op run
**Decision:** a player has to be able to finish the full co-op run with a recorded partner, as either robot, also after
they come late, fall or die in a level. Work on it goes on until every level does.
**Means:** [#2195](https://github.com/aIIison/client/issues/2195). `tests/game/amc_full_run.ps1` plays all 40 levels from
both sides, on time, late, and with a death at any part of the run. What it finds is fixed at its cause, with no rule for
a single level and no time limit that hides it.

### 2026-12-29 · maintainer · Features, HUD elements and screens are one file each and add themselves
**Decision:** adding a feature must be as straightforward as possible. A feature adds itself, carries its own name, texts,
limits and run rule, and says what it needs, from which the client works out the order. The central feature table goes.
HUD elements work the same way, and so does everything else that needs a row of install lines today.
**Means:** issue 2206, after 2198. It starts with a trial of one of each kind that the maintainer looks at. It reverses "not a
self-registering global" in `docs/style.md` and the frozen `core/feature_table.h`; both change with that work, not before.

### 2026-12-29 · maintainer · The moderators' approval requirements are worked on now
**Decision:** the seven issues in which the moderators say what a demo has to show before the client can be approved are
started, by the maintainer's agent.
**Means:** issues 2198 to 2204. The delivery of the demo data (2198) goes first, since the rest builds on it. What each
demo carries stays documented in `docs/verification.md`. Submitting runs stays off until the client is approved.

### 2026-12-29 · maintainer · beta.19 goes out without the partner fixes still in progress
**Decision:** the next pre-release is cut from what is on `main`. It doesn't wait for the rest of the recorded partner's
recoveries.
**Means:** [#2195](https://github.com/aIIison/client/issues/2195) goes into the release after. The changelog says that the
partner can still get stuck after the player falls or dies.

### 2026-12-29 · maintainer · A few settings move to where a player looks for them
**Decision:** after an audit of the whole menu, the maintainer picked these moves: the angle decay rows to Viewsnaps, the
update of the community routes beside the other viewsnap rows, one section for all performance fixes, the startup film's
volume to Audio, the two disk limits together on General, and the Switch robot key to the coop keys. The frame rate rows
in Game fixes and the portal gun's shadows stay where they were.
**Means:** issue 2190, in `settings_layout.cpp` and the key rows' groups. It changes the page list of "Settings are laid
out by what a player does" (2026-12-23) in these points only. Everything saved goes by a setting's name and stays.

### 2026-12-29 · maintainer · A runner checklist at the first start
**Decision:** a runner who comes from SAR gets a short checklist at the first start that they click through: their times
on the boards, the SAR setup, LiveSplit's splits, auto-submit to the boards, their speedrun.com name and the HUD. Every
line can be skipped.
**Means:** it replaces the card of 2026-12-16 ("The imports are offered once and live in one Settings section"); the
imports' rows in Settings stay. It opens over the main menu once its parts are there, only once, and never by itself in
a scripted test; who was shown the card isn't asked again. *Settings > Import* opens it again. A line gets a tick by
itself when it is done, and the SAR line shows only when a setup is found. The auto-submit line links the account and
turns the row for submitting on, so it is all set up for the day the boards approve the client; until then nothing is
sent, as with the entry below (`src/features/menus/runner_checklist.h`, `src/features/menus/checklist_lines.cpp`).
[#2186](https://github.com/aIIison/client/issues/2186).

### 2026-12-29 · maintainer · Players can link their boards account; submitting runs waits for the verifiers
**Decision:** the client links the player's account on the boards, as easily as it can and without copying a key by hand,
and everything around submitting runs is built and in the client. Until the boards' verifiers approve the client, it
submits no run under any circumstances.
**Means:** Settings, Demos & boards has "Submitting runs". Linking takes SourceAutoRecord's key with one press, or the
file the boards' Download button saves, or a copied key. The row for submitting shows, stays off and says what it waits
for. `submitting_approved` (`src/features/board_submit/submit_rules.h`) is the one switch, and while it is off nothing
is sent or queued, whatever a settings file says; the code that sends has a lock of its own. Coop runs stay out, because
no public source says how the boards pair the two players' halves. [board_submit.md](board_submit.md),
[#937](https://github.com/aIIison/client/issues/937).

### 2026-12-29 · maintainer · A start that fails says why on the screen, on Linux too
**Decision:** a player who starts the client from the desktop sees why the game can't start, on both systems.
**Means:** on Linux `p2sr` shows its reason in one dialog, zenity's or kdialog's, as well as in the log and the terminal.
A Portal 2 that Steam has only for Proton gets a reason of its own, with what to change in Steam
(`src/boot/main_linux.cpp`, `scripts/test_boot.sh`). [#2013](https://github.com/aIIison/client/issues/2013).

### 2026-12-29 · maintainer · Button sticks are possible in split screen practice
**Decision:** a button stick is a trick of orange's in online coop, and split screen practice gets it too, so it can be
practised alone. It is always on there, has no switch, and never works in Run mode.
**Means:** a hop of the player's own orange on a floor button that lasts one tick gives the button its press and its
release in the same tick, with or without a recorded partner on blue. Not for blue, who is the host online, nor when
the other robot or an object is on the button, nor for a robot that a recorded run plays. A restart or a loaded
savestate starts afresh. The `button_stick` row is practice only and shows in `p2sr_status` alone.
[re/coop_presses.md](re/coop_presses.md#button-sticks), [#2167](https://github.com/aIIison/client/issues/2167).

### 2026-12-29 · maintainer · With a recorded partner, Select chamber is the Practice screen
**Decision:** in a practice session with a recorded partner, the pause menu's Select chamber opens the Practice screen
over the paused map instead of the menu's own list, so the partner, You play and Partner timing can be chosen for the
next chamber too.
**Means:** it opens on the chamber being played, with the session's choices set. They count once a chamber starts:
Escape leads back to the pause menu, and neither the partner in play nor a setting has changed. Single player chambers
and a takeover start only from the main menu, and say so there. This narrows "Select chamber never leaves the map" of
2026-12-26 for these sessions alone. Every other session keeps its list or the Workshop page, and so does a whole AMC
run with the partner, which goes from level to level by itself. [recorded_partner.md](recorded_partner.md),
[#2166](https://github.com/aIIison/client/issues/2166).

### 2026-12-29 · maintainer · A pin of the running game is a pin of the client
**Decision:** a pin that the player makes on the taskbar while in game starts the client as its shortcut does, with the
startup film and the update check. Pins made before that work as well, without pinning again. Portal 2's own pins stay as
they are.
**Means:** [#2168](https://github.com/aIIison/client/issues/2168). The game's window says that it is the client's: on Windows
with an app ID, `P2SR.Client`, which the client's shortcuts have too, on Linux with a window class, `p2sr-client`, which is
its menu entry's name. All of them change together (`src/os/taskbar_*.cpp`, `scripts/setup.iss`, `scripts/install.ps1`,
`scripts/install.sh`). The safe mode's shortcut has no such ID, so a pin made in safe mode starts the client normally. At
its start the client gives an older pin of its own the ID: only one that starts this very client without arguments.

### 2026-12-29 · maintainer · The ghost moves right with every player model
**Decision:** the ghost has to move like a player also with a modpack's player model, and has to look airborne while it
is in the air.
**Means:** it finds its animations by what the game plays them for, not by the names in Valve's models, and a ghost read
from a demo has the jumps and crouches of the run in it. A model without any of a player's animations gives the plain
figure instead of a pose with its arms out. [re/ghost.md](re/ghost.md), [#2171](https://github.com/aIIison/client/issues/2171).

### 2026-12-29 · maintainer · The client always draws through its own DXVK
**Decision:** the switch for the newer DXVK goes. Every player gets the one that comes with the client, and code that is
there only for the game's older one goes too.
**Means:** the *Newer DXVK* row, its feature and its setting are gone; a saved setting is dropped without a word, also
one that was off. The game's own file stays untouched and is used only when the client's can't be loaded, which
`p2sr_status` reports. Test games and benchmarks draw through the client's as well. On Windows the client no longer keeps
the graphics device alive when the game quits, which only the old version needed. This replaces the option of 2026-12-01.
[performance.md](performance.md#the-clients-dxvk), [#2173](https://github.com/aIIison/client/issues/2173).

### 2026-12-28 · maintainer · The reset before a coop run may write each player's saved progress
**Decision:** what makes sure that both players start an online full game run with their progress reset may write a
player's saved coop progress on Steam, for example by each player's own client. A run never starts without a word while one
player still has old progress.
**Means:** this loosens the rule of 2026-12-26 ("The hub plays as in a real run when practising AMC") that the client never
changes saved coop progress, for this reset alone: practice still never touches it. The fix needed no new way to write it.
Start in the coop lobby asks when a player isn't reset, a reset counts only for the partner who was there, and a partner's
client confirms only once its own game shows no finished map. Tests on a real account still never write it.
[re/coop.md](re/coop.md), [#2147](https://github.com/aIIison/client/issues/2147).

### 2026-12-28 · maintainer · Open issues wait with nobody assigned
**Decision:** for now, no open issue is held for anyone. Whoever wants one takes it.
**Means:** new issues are filed `agent-ready` without an assignee, and the older ones lost theirs. An issue gets its
assignee and `in-progress` only when somebody starts on it.

### 2026-12-28 · maintainer · A chapter's start is chosen on its page
**Decision:** what a chapter run starts with belongs to the chapter on the Full game screen, not to Settings: betsrighter
for chapters 2 to 9, and the CFG (the crouch fly glitch) for chapter 9.
**Means:** both rows left Settings, whose search still finds them and opens the Full game screen. They keep their setting
names and stay on by default, so nothing changes for a player who chose before.
[#2145](https://github.com/aIIison/client/issues/2145).

### 2026-12-28 · maintainer · beta.17 goes out before anyone has seen it on a Linux desktop
**Decision:** the pre-release with the new look and the startup film doesn't wait for the look on a real Linux desktop, nor
for the maintainer's own walk through the new screens. It is still a beta.
**Means:** [#2137](https://github.com/aIIison/client/issues/2137) stays open for Linux, and what it finds goes into the
release after. The changelog asks Linux players to report how it looks.

### 2026-12-28 · maintainer · An update goes in while the startup film plays
**Decision:** an update that came out since the last start is downloaded and installed while the startup film plays, and the
player gets the new version in that same start. A line of text on the film says so, in the look of the one about instant
savestates.
**Means:** issue 2134. Every start waits for GitHub's answer first, a second at most. A download that takes over 30 seconds
goes on during the game and is installed at the next start, as before. So does an update that brings another film.
[releasing.md](releasing.md) has the details.

### 2026-12-28 · maintainer · The guide's pictures show the client itself
**Decision:** the pictures of the wiki and the README are taken in the real client, with the maintainer's own account, and
always of the newest screens. This replaces the rule that they come only from `ui_sandbox`.
**Means:** a hidden game takes them. Friends and files on a player's computer are never shown, so the coop lobby and the
import have made-up ones. The run badge looks as it does in a release, not in a test. AGENTS.md has the rule. All ten
pictures of the wiki and the README's are new.

### 2026-12-28 · maintainer · Sharp backgrounds with contrast, and a map's picture only where it belongs
**Decision:** the game's own pictures behind the menus aren't blurred any more, and the chambers' only a little, so they
don't look pixelated on a large screen, and as a lens does it: lights become small bright discs. A chamber's picture shows
only where a player picks a map and while that map loads; every other screen shows one of the game's own pictures. The
chambers' pictures come from the P2SR wiki now, whose operators agree, as the boards' were too small to look good. Both kinds
get much more contrast and colour, without blowing out what is bright.
**Means:** issue 2125. The pause menu stands over the paused game itself: the HUD fades out behind it, and the stock game's
logo doesn't show there. The game's pictures are 11 now, and the client changes their contrast and colour as it reads them.
The chambers' pictures are 1920x1080 and lightly compressed, as stronger compression showed as speckle: 24 MB in all, before
1 MB. The client frees one as soon as it no longer shows.

### 2026-12-28 · maintainer · The review of the new look is done in full
**Decision:** everything the review of the new screens found is changed, with one exception: the main menu keeps leaving out
whether demos and split triggers are on and the last chamber's attempts.
**Means:** issue 2125. Popups share one order for their buttons and one colour, the screens share one word for each thing
([design.md](design.md), "What holds everywhere"), and the full game timer is laid out like the chamber timer. Bright parts of a
background picture are dimmed in the picture itself. The best and the median time are shown once.

### 2026-12-27 · maintainer · The main menu rotates through the game's own pictures
**Decision:** the background of the main menu changes between several sharp pictures of the game instead of the blurred
chambers. Pictures recorded for the client itself may replace them at the very end.
**Means:** issue 2125. The client reads the game's own menu and loading pictures from the player's installed game
while it runs, so none of them is in this repository (`features/menus/game_pictures.h`). Without them the menu stays dark.

### 2026-12-27 · maintainer · A chamber races PB, WR or golds, and boards link demos only
**Decision:** the chamber panel and the finish screen choose between the PB, the WR and the golds with three buttons instead of
a list. A run picked on the board can still be raced. The switch that records every attempt is no longer on the chamber
panel. Boards have no video buttons any more, only demo buttons.
**Means:** issue 2125. Record every attempt stays in Settings under Demos, and leaves Session settings too. A board row's
Compare and demo buttons are always in view, not only while the row is pointed at. On every board the demo's button comes
first, then Compare, then the time, with the same gaps. The boards' video ids aren't read any more.

### 2026-12-27 · maintainer · The client's new look
**Decision:** every screen gets one new look: one condensed typeface, an open background with text at its edges, a slight tilt
on the menus, a white bar for what is selected and one blue for the main action. The HUD and its editor get the same clean-up
without any tilt. Screens show only what runners need, but nothing a player can do goes away. The dark behind text lets the
picture show through. Board ranks keep the boards'
colours, and the chamber selection always shows the chamber's board.
**Means:** issue 2125. The main menu no longer lists recent PBs or the session. The coop lobby's friends have a button that says
Invite instead of an icon. [design.md](design.md) and the drawings in `mockups/` say what every screen shows. It is merged only
when the maintainer says so.

### 2026-12-27 · betsruner · Continue the Linux checks on current main
**Decision:** bring the checkout up to date and work through outstanding Linux issues.
**Means:** resume the game checks in #2013. The Linux build also exposed a ghost diagnostic that lost its
reason under a long temporary path (#2127).

### 2026-12-27 · maintainer · A restart's film says what it changes, and the film follows the master volume
**Decision:** when a restart switches instant savestates, a line of text over the film says that it enables them for
practice or disables them for runs. It breathes and stays unobtrusive. The film's sound is scaled by the game's master
volume.
**Means:** [#2107](https://github.com/aIIison/client/issues/2107). The client draws the text, so the film stays as it is.
The screen that a restart shows where the film can't play has the same words. The film keeps its own volume in Settings,
which is now on top of the game's.

### 2026-12-27 · maintainer · The startup film holds the start up less
**Decision:** the film's pictures are final. The time it adds to a start is to get shorter without new ones, one step at a
time: first by showing the first picture sooner.
**Means:** [#2107](https://github.com/aIIison/client/issues/2107). Its player opens the film's files while it makes the
graphics device. Whether the film also starts later on a fast computer isn't decided.

### 2026-12-27 · maintainer · The startup film can't be turned off
**Decision:** no setting or other way for players to have the client start without its film.
**Means:** the switch in Settings is gone; the volume stays, down to silent. Only test runs (`-p2sr_test`) start without
the film. This replaces the switch of "A startup film covers the game's start" below.

### 2026-12-27 · maintainer · No recoveries in challenge mode, and none tested on its routes
**Decision:** the recorded partner's recoveries are for full runs alone. Challenge mode plays other, riskier routes, and a
try that fails there is simply reset, so the partner doesn't have to save one.
**Means:** recoveries stay off in challenge mode. How the partner copes with a late player or a death in a full run is
judged on that run's own routes ([#2019](https://github.com/aIIison/client/issues/2019)), not on the challenge mode
records. [#2113](https://github.com/aIIison/client/issues/2113), which listed challenge mode games that fail with a late
player, is closed. The waits that challenge mode has today stay.

### 2026-12-27 · maintainer · A startup film covers the game's start
**Decision:** a film plays when the client starts and when a restart switches instant savestates, never on a level's own
loading screen. It has no loading bar, lasts as long as the game needs and ends inside the real menu or map, whose parts
then appear one after the other. It can't be skipped; instead it leaves early enough that it costs hardly any time. It has
to stay smooth however busy the loading game is. What it was made from isn't published, only the finished film. Linux gets
it too, from the contributors who look after Linux.
**Means:** [#2107](https://github.com/aIIison/client/issues/2107) and, for Linux,
[#2108](https://github.com/aIIison/client/issues/2108). The film is a program of its own (`src/splash/`,
[map.md](map.md#the-startup-film)) with a switch and a volume in Settings. Its files are fetched from a release with a
pinned checksum, like the run saves. Where it can't play, the boot screen and the restart's cover stay as they are.

### 2026-12-26 · betsruner · Recheck the rules audit on current main
**Decision:** fix reproducible problems that remain on the latest version and submit the changes for review.
**Means:** #2095 ties demo alignment to the recording requested at level start and checks the setup at timing
boundaries. It refines #1958 for Cooperative Any% transitions and checks the required chambers across hub visits.
The verification notes describe the limits of those checks. This does not decide leaderboard approval.

### 2026-12-26 · maintainer · beta.16 goes out before the last Linux checks
**Decision:** the pre-release with the Linux fixes doesn't wait for the checks that are still open.
**Means:** every Linux bug found so far is fixed in it. [#2013](https://github.com/aIIison/client/issues/2013) stays open
for the rest, and what it finds goes into the release after. This replaces "The next pre-release waits for the Linux
issues" below.

### 2026-12-26 · maintainer · The hub plays as in a real run when practising AMC
**Decision:** in an AMC practice session with the recorded partner the hub goes as in a real coop run: it reveals each
course in turn, and the Hub 5 skip works.
**Means:** Solo Co-op marks every course as finished when a level starts, so its hub shows no reveal. After that the
session tells the running game which courses the run has finished so far. It changes only the running game, never the
player's saved coop progress. This replaces the part of 2026-12-19 that ruled out setting coop progress; a session still
doesn't start in the hub. `docs/recorded-partner-plan.md`, [#1419](https://github.com/aIIison/client/issues/1419) (the
engine part) and [#1427](https://github.com/aIIison/client/issues/1427) (the session).

### 2026-12-26 · maintainer · The next pre-release waits for the Linux issues
**Decision:** the next pre-release is made once every Linux issue is fixed.
**Means:** the open ones are [#2013](https://github.com/aIIison/client/issues/2013) and
[#1996](https://github.com/aIIison/client/issues/1996), and whatever #2013 still finds counts too. They come before more
work on the recorded partner. A point of #2013 that can't be tried on anyone's system doesn't hold the release up, once
the issue says what it needs. The maintainer still gives the word for the release itself.

### 2026-12-26 · maintainer · Karaoke subtitles for practice
**Decision:** a HUD element shows what the characters say and fills it word by word, inside a word too, so a runner can
do a dialogue cue without sound. It is for practice only until the verifiers say otherwise. Its text is on the left with
both edges straight, in the speaker's colour and without a name. While it is on, nothing of the game's own subtitles
shows, its sound descriptions included.
**Means:** [#2014](https://github.com/aIIison/client/issues/2014). The client ships only the times of the words
(`src/ui/screens/hud/subtitle_times.txt`, made by `tools/subtitle_times/`); the texts come from the player's game. Only
the English lines have times. Any other line shows as a plain subtitle.

### 2026-12-26 · betsruner · Check Linux coverage across the client
**Decision:** exercise every feature that can be checked on Linux and record gaps that need another setup.
**Means:** cover the menus, gameplay and test tools on a hidden display, including the hardware Vulkan path
where available. Check the assertions against what the client reports in test mode (#2052).

### 2026-12-26 · betsruner · Follow the Linux audit into the game
**Decision:** exercise the client in Portal 2 and fix problems the game checks uncover.
**Means:** use the hidden game runner with Steam signed in. The server plugin check now uses the Linux test profile
and a temporary probe (#2042).

### 2026-12-26 · betsruner · Verify the Linux audit findings against main
**Decision:** reproduce the reported problems on the current main branch before submitting fixes for review.
**Means:** the fixes include regression checks where possible. The first, #2022, keeps the build's warning checks on
with Clang 21.

### 2026-12-26 · maintainer · A whole AMC run with the recorded partner
**Decision:** the recorded partner plays whole Cooperative: All Main Courses runs. There it always adapts to the player,
without the Exact choice, and it behaves like a real coop partner: it recovers from its own mistakes and from the
player's. As no AMC run is perfect, it plays each level's best segment out of about the first 10 runs of speedrun.com's
board, never challenge mode demos, whose routes differ. PortalRex and betsruner build it.
**Means:** [#2016](https://github.com/aIIison/client/issues/2016), planned in `docs/recorded-partner-plan.md`. It replaces
"No full coop run (AMC) with the recorded partner for now" (2026-12-21). For AMC it also replaces "A partner that fell
stays down" and "no second try" (2026-12-22), which stay as they are in challenge mode. The work goes to `main`, not to a
branch of its own.

### 2026-12-26 · maintainer · All of the code follows the written rules
**Decision:** every folder is checked against docs/style.md, and what breaks it is fixed. A value of the engine's, such as
a signon state, is declared in `src/source_sdk/` with Valve's name and used from there.
**Means:** [#2006](https://github.com/aIIison/client/issues/2006): `scripts/check_style.py` finds more of the rules; the
intro of `docs/style.md` lists them. Counts have thousands separators everywhere ("3 / 1,200"), and a share that isn't
nothing or everything never reads 0% or 100%. The client's screen brightness command is `p2sr_intensity` like its other
commands; `r_intensity` still works in configs and binds.

### 2026-12-26 · maintainer · Favourites in Settings, and its menu at the mouse
**Decision:** a setting's right-click menu adds it to the favourites or removes it. The favourites have a page of their
own, first in Settings' navigation: one plain list without headings, in the order they were added. The menu opens where
the mouse is and never covers the setting it belongs to. Settings' searches look through descriptions too.
**Means:** [#2004](https://github.com/aIIison/client/issues/2004): each favourite keeps its place on its own page, where
the search and links lead. The page is there while it is empty, and says how to fill it. By keyboard the menu opens at
the row's right end. The search on the keyboard picture, the one for a custom action's step and the one for rows of
Session settings now read descriptions as well; the others did already.

### 2026-12-26 · maintainer · Select chamber never leaves the map
**Decision:** the pause menu's Select chamber works everywhere as it does in challenge mode: the next map is picked over
the paused one. It no longer leaves for the Practice screen or the Workshop page, as it did since 2026-12-10.
**Means:** [#2002](https://github.com/aIIison/client/issues/2002): in Practice the menu has its own
chamber list, and a workshop map gets the Workshop page over the pause menu. The pick loads in the same session and mode.
A map for two needs a coop session: alone it still starts from the main menu, where the partner is picked. The panels at a
map's end still go back to the Practice screen and the Workshop page.

### 2026-12-26 · maintainer · A host swap is one loading screen
**Decision:** once both players press Swap host, the same map loads again in the same mode, with the hosts swapped.
Neither player sees the steps in between, only the loading screen, and nobody has to press Start.
**Means:** issue 2000. A campaign session starts on its map again too, instead of the hub. If a step fails or the swap
takes longer than 30 s, the loading screen goes and the coop lobby shows where things stand, as before
([re/coop.md](re/coop.md), "Coop host swap").

### 2026-12-26 · maintainer · The Inputs element shows the use key
**Decision:** the HUD's Inputs element shows use beside the other keys, with a switch of its own.
**Means:** [#1990](https://github.com/aIIison/client/issues/1990): an E right of W, on by default, also in layouts and
share codes from before. The element keeps its size where the movement keys are shown.

### 2026-12-26 · maintainer · The recorded partner always plays the WR, for now
**Decision:** the recorded partner plays the world record on every chamber, whatever the splits compare against. A
player took their partner for the record's, but it played their own PB, which does the chamber another way.
**Means:** Compare on a board row and "Compare against" change only the splits, the ghost and the route line. The
Practice screen shows the record as the run the partner plays. The wiki's Practice mode page changes with the release
that has it.

### 2026-12-26 · maintainer · A rush is as fast as the computer allows, and leaves no sound behind
**Decision:** whatever the client rushes goes by without the player's frame cap, and none of the sped-up sounds are
heard, neither when it begins nor after it.
**Means:** every rush runs 10 ticks a frame (`host_framerate`) instead of a higher `host_timescale`, which also raised
the pitch. "Uncapped frame rate during loads" lifts the cap for it too. Sounds that started in a rush are stopped at its
end, apart from looping ones, long ones and voice lines ([re/dialogue_mute.md](re/dialogue_mute.md), "What the mute
does").

### 2026-12-26 · maintainer · Hooks don't make room for other plugins
**Decision:** the client hooks the game first and doesn't let other plugins load, so its hooks no longer go on top of
somebody else's.
**Means:** a method table's entry has to lead to the game's own function, or the hook stays out and its feature is off
with the reason in `p2sr_status`. `install_on_top` stays for the two entries that two hooks of ours share
([style.md](style.md), "The game's functions in one place").

### 2026-12-26 · maintainer · The mod SDK's package is named after the mod API
**Decision:** a release's SDK package carries the mod API's version instead of the client's, as that is what a mod is
built against.
**Means:** `scripts/package.ps1` reads it from `sdk/p2sr_mod.h`; from the first release after 0.1.0-beta.14 on.

### 2026-12-26 · maintainer · A setup on Windows, one step on Linux
**Decision:** players install the client without extracting an archive: with a setup made with Inno Setup on Windows, and
with one command, or one double-clicked file, on Linux. Neither is signed for now. The zip and the tarball stay, for the
client's own updates and for installing by hand. A release's notes begin with how to install it, as short as possible,
and the changelog follows.
**Means:** issue 1986: `scripts/setup.iss`, `scripts/get.sh` and `Install-P2SR-Client.desktop`
([releasing.md](releasing.md), "What a package holds"). AppImage, Flatpak, MSI and distribution packages were left out,
as they don't fit a client that updates itself.

### 2026-12-26 · maintainer's agent, on the maintainer's behalf · Coop workshop maps
**Decision:** the client plays coop workshop maps, alone in split screen and with a partner. The lobby hosts one as the
game's own `coop_community` session and sends only what a stock host sends, so a stock partner's game gets the map by
itself. The lobby stays private, by invite only. A partner with the client gets the map with one press, and nothing is
downloaded before it. If the partner leaves, cancels or Steam doesn't deliver, both lobbies say so. The time, PB and
demos follow the rules of a single player workshop map, in a category of their own.
**Means:** issue 1909, in four changes: the map's path and Solo Co-op, the Workshop page, the lobby, the end. With the
last one, "Coop maps have neither a time nor a panel" (2026-12-25) ends. The client's folder of maps stays a search path
in coop for a workshop map only ([re/coop.md](re/coop.md), rule 6). Restart in a coop workshop map restarts the level,
whatever Full game category is picked.

### 2026-12-26 · maintainer · A full game run's demos tell how the run really ended
**Decision:** a level's end no longer ends a full game or chapter run in its demos' data. The run's finish or reset is
there once, as the live timer has it, and only a finished run has a result: in its last demo, with the timer's splits and
nothing after the last one. Challenge Mode attempts end as before. A second change adds the splits so far to each further
demo and one ID per run, shared by both coop partners.
**Means:** issue 1974, two changes. A run that ends during a load goes on recording until the next level's file opens, so the
end has a demo to be in. Demos recorded before keep the wrong reset: nothing repairs them.
The host sends its run's ID on a coop line of its own (`fullgame_id`) that older clients ignore; a guest of an older host
gets an ID of its own.

### 2026-12-26 · maintainer · The Workshop page's card tells what a map is
**Decision:** the marked map's card shows more than its name: the author's description, the facts Steam has about the map,
and what players wrote under it. The player's own thumbs down is orange, so it can't be taken for the blue thumbs up.
**Means:** rating, votes, subscribers and the last update stand beside the PB and the size; the description and the ten
newest comments scroll under the buttons. Steam is asked once the player rests on a map, and nothing about the player is
sent. Strangers' texts show as plain text, and their links are never opened. The comments come from an address Valve
doesn't document ([re/steam_ugc.md](re/steam_ugc.md)), so they may be missing without anything else suffering.
`os/http.h` gained `http_post` for them, as approved in issue 939.

### 2026-12-26 · maintainer · Workshop maps show their picture behind the page and the load, and can be deleted
**Decision:** the Workshop page has the marked map's own picture behind it,
and a workshop map's loading screen shows it too, with the author's name under the map's instead of its file. A map
without a picture gets one of the game's. Maps can be deleted from the page, with the same second step as a demo; Delete takes
the place of Download once a map is on this PC.
**Means:** light parts of a picture are dimmed, so text over an all white one still reads. The client saves the picture of
a map it downloads beside it. Only the client's own downloads are deleted, with their picture; PBs, demos and names stay.
For a map in the Portal 2 folder, which the client never changes, the second step opens the folder instead.

### 2026-12-26 · maintainer's agent, on the maintainer's behalf · A precompiled header where no compiler cache is
**Decision:** a build without a compiler launcher, as on a contributor's PC, precompiles 19 headers of the standard library
for the core library and the tests. CI stays as it is, with ccache and without them. No unity build of our own code.
**Means:** issue 1971. With four jobs a whole build took 3:50 instead of 5:33 on Windows, and 2:57 instead of 3:38 in
WSL. It replaces "no precompiled headers" of 2026-11-30, measured when the project was much smaller. A missing standard
`#include` fails only in CI, so after a merge with `[skip ci]` the nightly run finds it. None of our own headers go in:
each change to one would rebuild everything.

### 2026-12-26 · maintainer's agent, on the maintainer's behalf · A workshop map's demo has its attempt's time
**Decision:** a finished workshop map's demo gets the attempt's time, and the PB mark when it is the PB. A death loads the
map's last save and starts a new demo, so the last one may show only the end of the attempt: its row and its file's name
say so. The demos before it are resets, and the clean-up may take them, also those of a PB's attempt.
**Means:** issue 1967. The name holds `_last-part`, which a rename in the client keeps. Showing an attempt's demos as a
group, like a full game run's, can come later if players ask for it.

### 2026-12-25 · betsruner · The first demo identifies the starting save
**Decision:** for a fullgame run started from the Vault or Container Ride save, verifiers need the
`0x2C` run save record in the first demo. Repeating it in later demos of the same run is optional.
**Means:** #1972 updates docs/verification.md and supersedes the part of the 2026-12-18 entry for
#1344 that calls for a copy in every file. The record's fields stay the same.

### 2026-12-25 · maintainer · In coop an instant restart begins where the robots drop
**Decision:** the savestate a restart in Solo Co-op loads is made where both robots respawn, after the run's timer has
started, not at the timer's start. Nobody waits in the tube any more.
**Means:** it replaces that part of "Small settings changes, a takeover plays the WR, coop restarts begin with the run"
(2026-12-24). The timer reads 1.2 s when the attempt begins, as it does there in every run. The section "As built" of
docs/practice-takeover-plan.md has the details.

### 2026-12-25 · maintainer · No new release until the maintainer asks for one
**Decision:** no release is published for now, pre-releases included, until the maintainer asks for the next one.
0.1.0-beta.13 was public for a few minutes and is a draft again.
**Means:** it replaces the part about releases in "The agent goes ahead without asking" of the same day. The rest of that
entry stays, and so do the checks before a release.

### 2026-12-25 · maintainer · The Full game board loads whole, and the game's own timer sits under HUD
**Decision:** the Board tab's head says how many runs speedrun.com has, not how many are loaded, and the credit under the
list goes, as the head names speedrun.com already. The switch for the game's own challenge mode timer is on Settings >
HUD & crosshair.
**Means:** the board is asked for once, with every run: the longest, Single Player with 1,377 runs, is 357 KB and took
0.5 s. This replaces the pages of "The Full game board scrolls through the whole speedrun.com board" (2026-12-20). The
Challenge mode page of the settings had only that one row and is gone.

### 2026-12-25 · maintainer's agent, on the maintainer's behalf · Workshop maps download into the client's own folder
**Decision:** a map the player picks on the Workshop page is downloaded through Steam into `<user data>/workshop/`, never
into the Portal 2 folder. The maps there may take 5 GB at first, which a setting changes: the ones not played for longest
go first, never the one being played. In a coop session the game doesn't see the folder. A zip is refused.
**Means:** issue 1905. The game's own background sync stays paused (`ugc_download_guard`), and its help text says so.
The client never deletes a map in the game's folder, nor Steam's own copy of a download.

### 2026-12-25 · maintainer · The agent goes ahead without asking
**Decision:** the maintainer's agent doesn't ask before each step any more. It publishes a pre-release when what is on
`main` is worth one, and runs tests that need the maintainer's Steam account, such as a real download, on its own.
**Means:** a release still needs its changelog, a green Release build and one start of the package in a hidden game
before it is published. What a test downloads is deleted afterwards.

### 2026-12-25 · maintainer's agent, on the maintainer's behalf · A row on the Demos screen always leads to its demo
**Decision:** a demo gets its row once its file is in the demos folder, under the name the file really has. A demo that
can't be moved there yet waits, and has no row until then. Only the maps of a full game run go into its folder: a map
in challenge mode, a workshop map and one of the other game mode have a demo of their own while a run is left open. A PB
whose demo is gone has none: no older demo stands in for it.
**Means:** issue 1919. `DemoFolder` (`src/features/demos/demo_folder.*`) names, moves and finds the files; `Demos` says
what they are.
- A name that is taken gets a number behind its stamp: `..._9-41_2.dem`, or a run's folder `..._reset_2`, which keeps the
  number when it gets its time.
- A finished run's files move one by one into the folder with its time. What can't be moved stays in the `_reset` folder,
  has its row there, and is tried again at the next start. All that is between a run folder's start and number says only
  how the run ended, so files in both folders are one attempt.
- A recording that can't be moved waits in `recording/`, with its name in a note beside it (`<file>.name`). It is tried
  again with the next recording, when the client closes and at each start. The player gets a notice.
- At its start the client gives a run's files without rows their rows, and an attempt's when it isn't older than the
  index. A recording that ended is never deleted from `recording/`: one without a note, after a crash, becomes a reset
  attempt. Only one that was cut off, or is filed as a copy already, goes.
- Older clients read these names and rows. They count a run whose files are in two folders as two, and 0.1.0-beta.11 shows
  a reset demo with a number as 0.00.
- A renamed demo keeps to printable ASCII without `"` and `;`, the names the game plays on both systems.

### 2026-12-25 · maintainer · The first restart in Practice is instant too
**Decision:** with instant savestates, every load of a level in Practice keeps the level's start, as early as it can, so
a restart is instant from the very first one on. The screen shows the start at once, whatever is still made behind it.
**Means:** issues 1954 and 1953. It replaces a part of "Instant restarts, takeover and the route line" (2026-12-23): the
first restart loaded the level. A second savestate, where the player lands before they can go, is made from the first
once it is known when that is. docs/practice-takeover-plan.md, section 1, has the rules, and what a load now costs.

### 2026-12-25 · maintainer's agent, on the maintainer's behalf · A full game run that skipped a map never counts
**Decision:** a run that came to one of its maps without the one before it, by a save or the console, goes on and finishes
as shown, but it is never stored: no PB, no gold and no attempt. It says "skipped a map". Going back to an earlier map is
no skip, nor is going on from there up to the map after the furthest one. The mark stays when the player goes back for the
map left out.
**Means:** issue 1958. `skips_to` and `furthest_map` in `fullgame_categories.*` are the rule. In coop the levels of a course
keep their order. The hub is no skip, and a full run may go on from there to any level; a run of one course may not leave
out a level by the hub. A guest checks the maps it sees itself.

### 2026-12-25 · maintainer's agent, on the maintainer's behalf · What the end of a workshop map does
**Decision:** a finished workshop map shows a panel over the paused map: the time, the PB, Restart, Next map, Back and
*Keep playing*. The last one is left out when the map's picture is black or fading. The time covers every try since the
map was started, deaths included, and such a time can be a PB. An attempt that began from a save shows its time but isn't
kept. An end counts only once the player has been more than 256 units away from where the level began, because some maps
have a button for the rating there. Coop maps have neither a time nor a panel, also when somebody plays one alone.
**Means:** issue 1904. What the client takes as an end is in [re/frontend.md](re/frontend.md), "The end of a workshop
map". Each version of a map has a PB of its own (its number and file name are the key), and Recent PBs leaves these PBs
out until the client has a page for workshop maps. Restart, and Reload level with it, work in every workshop map played
alone, whatever Full game category is picked.

### 2026-12-25 · maintainer's agent, on the maintainer's behalf · A full game run counts only its own maps
**Decision:** a run that is open waits while the player is on a map that isn't one of its own: a map in challenge mode, a
demo, a workshop map or a map of the other game mode. Nothing there starts, splits or ends it, and no time counts until
one of its own maps loads. A chapter or course that ends with a map ends only when that map leads on to the next one: the
next map in play order, or for a course the hub after the level's transition. Leaving to the menu or loading another map
doesn't finish it, and the run's first map again is a reset.
**Means:** issue 1948. `run_map` and `leads_to` in `fullgame_categories.*` are the two rules, and a coop host sends its
guest nothing about a map that isn't the run's. With SLA the menu counts until such a map loads, then only from the
run's next map on. What marks a run (cheats, a setting outside the rules, Practice) still marks one that waits, as "A
full game run keeps its marks through chambers" and the run badge have it.

### 2026-12-25 · maintainer's agent, on the maintainer's behalf · A player's own viewsnap routes are never lost to an edit
**Decision:** the client changes a player's own viewsnap file only while it is as the client left it. One that can't be
read stays as it is under every edit, and only an import that says so replaces it; one that changed meanwhile is read in
first. A pick whose route is gone waits for a reset to bring that route back, and never goes to another route made,
renamed or imported under its name. The Viewsnaps page marks the route that arms where the player is, and no other route
of that map. A snap that a load armed is for that level only, and a demo's load arms none. The routes of a workshop map
go by its file name, so a new version of the map keeps them; one named like a chamber doesn't get the chamber's.
**Means:** issue 1918. It makes "Viewsnap route lists and the snap hint card" (2026-12-18, #1368) more exact: on a map
that isn't loaded, every route that arms in one way or another it is played is marked as in use. The format of the route
files and of the picks stays as it is. docs/viewsnaps-plan.md has the rules.

### 2026-12-25 · maintainer's agent, on the maintainer's behalf · A held letter or Tab acts once
**Decision:** the letters and Tab act once per press on every screen, as Enter, Space, Del and Esc do ("A held key acts
once", below). A held Ctrl+Z undoes one step, since no screen can redo. While a text is edited, letters and Tab repeat as
before. A key that is worth holding on a screen goes on there: F in the playback controls, which steps frame by frame,
and Tab where it moves the place.
**Means:** issue 1936. The page of such a screen names the key, `<body held-key="f">`. Until now a held letter switched
things back and forth, and a held Tab in the pause menu answered its own question and left the run for Practice.

### 2026-12-25 · maintainer · A run keeps up to 256 splits
**Decision:** a run keeps up to 256 splits, not 64. A category with a split for each finished map, such as RTI, needs
them: its 2-hour record is 79 maps, and there is a 4-hour one.
**Means:** issue 1907, the approved change of `max_store_splits` in `data/store.h`. Older clients get along with it. A
coop guest before coop protocol 6 follows a longer run with its first 64 splits and the right time
([re/coop.md](re/coop.md), "A run of more than 64 splits"). v0.1.0-beta.11 opens a `history.db` with longer runs, shows
their first 64 splits, and leaves the rest as it is. When a run has more splits than fit one message of its demo (2048
bytes), its result there is the time alone.

### 2026-12-25 · maintainer · No viewsnap arms until Arm next snap has a key
**Decision:** a challenge mode load arms a route's first snap only for a player who has a key for *Arm next snap*.
Without one their mouse stays as it is, and the screen says that the snap wasn't armed because the key is missing.
**Means:** issue 1853, from question 6 of issue 1847. It replaces a part of "Viewsnaps: arming at a challenge mode load
is a row, on by default" and of "Angle decay rows, viewsnaps and the snap hint on by default" (both 2026-12-18): the row
stays on by default, but does nothing without the key. A custom action that runs *Arm next snap* counts as its key,
*Reset mouse* alone doesn't. The key itself always works, and past the last snap it gives the mouse back. Two choices are
the maintainer's agent's own: the card with the reason fades after about ten seconds and shows once per chamber, and Try
snap in the route editor needs the key too.

### 2026-12-25 · maintainer's agent, on the maintainer's behalf · Practice has the viewsnaps of the chamber's mode
**Decision:** for the viewsnap routes, and only for them, Practice counts as the mode the chamber was loaded in. With
its Challenge mode switch on a chamber has its challenge mode routes, and a load arms the first snap; with it off it has
the full game's.
**Means:** issue 1853, from question 12 of issue 1847. `viewsnaps::route_conditions` does it. The places of settings rows
and custom actions keep Practice as a mode of its own.

### 2026-12-25 · maintainer's agent, on the maintainer's behalf · A full game run keeps its marks through chambers
**Decision:** whatever marks a full game run on its badge (cheats, the timescale, a setting outside the rules, a
development command, Practice) stays there until the run is over, also when chambers are played in between. A chamber's
attempt starts without it.
**Means:** issue 1886. It extends "The run badge remembers Practice until the run is over" (2026-12-24) to every reason:
`RunMode` keeps one `run_history_t` for each timer, and each timer asks for the reasons of its own run. What counts and
what is stored stays as it was. A run that is going also ends only once the start of a new one worked, and no longer when
Play is pressed, so Cancel in the pre-run check keeps it.

### 2026-12-25 · maintainer · Workshop maps and RTI come to the client
**Decision:** the client supports workshop maps, so nobody has to go back to the stock game to play them: a page to find,
download and play them, and an end that leads on. RTI, the Randomized Testing Initiative, becomes a Full game category.
PortalRex builds it, on both OSes. The run history may hold up to 256 splits instead of 64, as an RTI run has one per map.
**Means:** issue 1910 lists the tasks in order. It replaces "Workshop maps don't download while the client runs"
(2026-12-01) in part: the game's own background sync stays paused, because it crashes on big maps, but a map the player
picks is downloaded into the client's own folder. The plan no longer rules out a workshop UI. RTI and its use of
PortalRunner's map server wait until its moderators have answered the maintainer.

### 2026-12-25 · maintainer's agent, on the maintainer's behalf · Each demo of a workshop map counts as one
**Decision:** the demo clean-up counts a workshop map's demos one by one, as on the official chambers: the newest stay,
and PBs always.
**Means:** the answer to issue 1885, built with issue 1903. No release has ever saved a demo of a workshop map, so there
are no older ones that this could delete.

### 2026-12-25 · maintainer's agent, on the maintainer's behalf · A greyed entry of the pause menu says why
**Decision:** an entry of the pause menu that can't act takes the focus like the others, from the keys and the mouse, and
the bottom line says why it can't act. Pressing it only says so once more.
**Means:** issue 1858, from question 10 of issue 1847. Until now nobody could read the reason that "Swap host shows greyed
with its reason instead of vanishing" (2026-12-18, #1379) asked for. The menu greys such an entry with a class of its own
(`.greyed` in `pause.rml`); the theme's `.disabled` still takes no pointer and no focus on every other screen. When the
mode changes in the open menu, the focus stays on a Restart that can't act any more and no longer goes to Resume.

### 2026-12-25 · maintainer's agent, on the maintainer's behalf · A held key acts once
**Decision:** Enter, keypad Enter, Space, Del and Esc act once per press on every screen, however long they are held.
Space and Del go on while they edit a text: in a text field, the console and the chat. All other keys repeat as before.
**Means:** issue 1875. `StaleKeys` tells a repeat from a new press, and `reaches_screens` in `src/ui/ui_backend_input.cpp`
keeps those repeats from the screens. The game gets the same keys as before. Until now a held Del on the Demos screen
answered its own questions and deleted one demo after the other.

### 2026-12-25 · maintainer's agent, on the maintainer's behalf · The boards aren't asked for the same thing twice in a row
**Decision:** the client asks the boards for the same thing again only a few seconds after the last try, whoever asks and
however that try ended. A button that asks, such as a retry, still works at once. A mistake in the client then can't
flood a server that isn't ours.
**Means:** issue 1867. The limit is in the one place that talks to the boards (`Leaderboard::ask_again_after`, 5 seconds):
a request that comes too early waits there. A feature with a button that asks the boards for something calls
`Leaderboard::forget_tries` first.

### 2026-12-24 · maintainer · The wiki only says what the screen can't
**Decision:** the player guide shrinks to nine short pages. A page leaves out what a player sees on the screen, and keeps
what surprises, needs a decision or has an order. It has at most 600 words and two pictures; the whole wiki at most
4,500 words. A PR changes the wiki only for something the screen can't say, or when a page is wrong.
**Means:** issue 1826. The pages for settings, controls, menus, the HUD, custom actions, the timer, full game runs, demos
and challenge mode are gone; older entries that name them are history. AGENTS.md and the PR template have the rule. The
details for verifiers are in docs/verification.md.

### 2026-12-24 · maintainer · What the client does on Windows it does on Linux too
**Decision:** what the client does on Windows it does on Linux too, and PortalRex does the Linux side. It doesn't apply
where Linux has no such problem (`xinput_throttle`, `no_minor_angle_decay`). "No in-game check on a Linux GPU"
(2026-12-03) stays.
**Means:** issue 1844: a restart on Linux has its cover window, too ([re/boot.md](re/boot.md), "Restarts"). It was the
one feature that had no Linux side at all.

### 2026-12-24 · maintainer's agent, on the maintainer's behalf · Restart in online coop without a coop category
**Decision:** when an online coop host presses Restart and their Full game category isn't a coop one, the level restarts
for both players, as the game's own Restart does, and the session goes on.
**Means:** issue 1850, from question 1 of issue 1847. `restart::plan_reset` gives `mp_restart_level` there; before, the
single player run started and the session ended. A coop category still starts its run again for both.

### 2026-12-24 · maintainer's agent, on the maintainer's behalf · The run badge remembers Practice until the run is over
**Decision:** a run or attempt that Practice was on in stays "Run · not legal" after the switch back to Run mode, until
it is over. It only shows: what counts, and what is stored as a practice run, stays as it was.
**Means:** issue 1850, from question 2 of issue 1847. It changes one line of "A run that had cheats on stays not legal"
(2026-12-08, #911): the memory still clears when the mode switches, but a run that is going then keeps this one mark,
"Practice was on during this run", with a line in the pre-run check. It isn't one of `run_mode::counting_reasons`, so a
run that had Practice on only between its maps is still stored as a practice run. A full game run left open keeps its
mark through challenge mode attempts: in their maps the badge is about the attempt, anywhere else about the run.

### 2026-12-24 · maintainer's agent, on the maintainer's behalf · Reload level leaves a full game run alone
**Decision:** in a full game or chapter run the Reload level key does nothing but say on the screen where it works: in
challenge mode and in Practice. Restart is what starts a run again.
**Means:** issue 1850, from question 3 of issue 1847. The key's text says where it works.

### 2026-12-24 · maintainer's agent, on the maintainer's behalf · The HUD editor asks before it throws changes away
**Decision:** Esc and Cancel in the HUD editor ask once, and only when something really differs from what was saved, as in
the trigger editor. What was undone, or put back in its place, is no change. Done and Enter never ask.
**Means:** issue 1852, from question 11 of issue 1847. Undo keeps a step for every kind of change: a drag, a resize, arrow
presses in a row, one option's presses in a row, an element shown or hidden, and an import with the layout's name.
Settings names the player's own crosshair pictures and portal indicator folders that aren't listed, with the reason.

### 2026-12-24 · maintainer's agent, on the maintainer's behalf · Session settings say what a row does
**Decision:** one line at the panel's bottom, above the key hints, says what a row does: the one that the keys or the
mouse went to last. It has a place of its own also when there is nothing to say, so moving through the rows shifts
nothing. What it says next comes with a fade.
**Means:** issue 1857, from question 8 of issue 1847. The rows stay one line each. A sentence on the panel has at most
90 characters (`SessionPanel::max_sentence`), what fits at 1280x720, and a unit test fails for a longer one. Compare
against, Ghost, Route line, Partner timing and Guest savestates have new sentences.

### 2026-12-24 · maintainer's agent, on the maintainer's behalf · The run picked with Compare is kept between starts
**Decision:** a run picked with *Compare* on a chamber's board is still the picked one after the client starts again, one
run for each chamber.
**Means:** issue 1856, from question 5 of issue 1847. `state.ini` keeps the picks (`leaderboards.compared`), a line for
each chamber: which boards the run was on, its demo id and its changelog id. The client looks the run up on the chamber's
board as it is now, on the old boards as on the new ones. While the run isn't there, the WR stands in, within a session
too, and the ghost's label says "WR". The pick stays, so the run is compared again once the board has it. A run without
an id of its own can't be looked up: it is compared until the client closes.

### 2026-12-24 · maintainer's agent, on the maintainer's behalf · Loads on Linux don't wait for sleeping threads
**Decision:** a fix that wakes the game's worker threads when a load pauses them is on by default and allowed in runs.
Windows has no such wait, and no tick changes. If the ticks of a load ever differ with it, it goes off again.
**Means:** issue 1859, the row `wake_workers` in *Faster loads*. The proof is in [verification.md](verification.md), the
numbers are in [performance.md](performance.md#loads).

### 2026-12-24 · maintainer's agent, on the maintainer's behalf · No write watch for savestates on Linux
**Decision:** a savestate's load on Linux goes on copying the whole arena back. Copying only what was written would save
about 20 to 40 ms, only in a load of the last savestate and only from Linux 6.7 on, and needs a second way to copy.
**Means:** closes issue 1843. Its numbers, and what would change this, are in
[re/savestates.md](re/savestates.md#linux). Most of the wait there was for the sleeping threads above.

### 2026-12-24 · maintainer's agent, on the maintainer's behalf · No row switches a timer off
**Decision:** the rows *Challenge mode > Timer* and *Full game > Autosplitter* go. While one was off, nothing was saved,
and a challenge mode time didn't go to the boards. Whoever doesn't want to see a timer hides it in the HUD editor.
**Means:** issue 1848, from question 4 of issue 1847; it closes issue 1849. `settings::always_on` names the two features:
no row, command, custom action or older settings file switches them off, and `p2sr_feature cm_timer 0` says why. A player
who had one off has it on again.

### 2026-12-24 · maintainer's agent, on the maintainer's behalf · The SAR import brings over viewsnap_enable_on_load
**Decision:** a setup that sets srconfigs' `viewsnap_enable_on_load` itself sets *Arm when the map loads*, which is a
row again since #1396.
**Means:** issue 1848. It replaces the import part of "Viewsnaps work like srconfigs" (2026-12-18, #1314), which skipped
the value with a reason.

### 2026-12-24 · maintainer's agent, on the maintainer's behalf · Restart when behind your PB
**Decision:** the row is called "Restart when behind your PB", in Session settings and on the chamber's page. Its margin,
in Session settings, is called "Seconds behind your PB".
**Means:** issue 1848, from question 7 of issue 1847. The settings keep their names, and the search still finds the old
labels.

### 2026-12-24 · maintainer · Compiler words with MSVC's names, and one way to use inline
**Decision:** the compiler words in the code have MSVC's names. What MSVC has itself (`__thiscall`, `__stdcall`,
`__fastcall`, `_ReturnAddress`) is written as it is, and only the Linux build defines it. What it doesn't have (`__edx`,
`__noinline`, `__register_thunk`) is a macro of ours. Nothing is force-inlined, and `inline` is never there for speed.
**Means:** issue 1831, an approved change of the contract `os/abi.h` ([contracts.md](contracts.md)). It replaces the
`P2SR_` macros for calling conventions and attributes. The rules are in [style.md](style.md), "Errors and types" and
"Cross-platform". `scripts/check_style.py` reports a forced inline, an `inline` that `constexpr` makes needless and a
header's `constexpr` constant without `inline`.

### 2026-12-24 · maintainer · No line length limit
**Decision:** a line of code may be as long as it needs. Line breaks go where they help the reader, and the declarations
of the game's functions and hooks are wide: type and name on one line, the Windows signature above the Linux one.
**Means:** issue 1823, replaces the 120 columns that came with the clean-up's layout. clang-format has `ColumnLimit: 0`
for all code, `sdk/` included, and `scripts/format.ps1 -Check` no longer measures lines. "Line breaks" in
[style.md](style.md) is the rule.

### 2026-12-24 · maintainer · A first start only gives Restart a key
**Decision:** a player's first start with the client binds nothing for the trigger editor and its zone key, so F7
keeps the game's Quick load. Restart takes the place of `restart_level` on every key that has it. If no key has Restart
after that, R gets it, but only while R is empty or still has the game's default, `swap_ss_input`. This replaces
what "The old key settings leave the files" (2026-12-18) says about a first start binding R, F7 and F8.
**Means:** [#1830](https://github.com/aIIison/client/issues/1830): it happens once, behind the same mark
(`game_options.old_keys_moved`), so a `restart_level` bound later stays the game's. `restart_level 1` and
`mp_restart_level` are other commands and stay. A key that an old `config.ini` names still becomes a bind, and players
who already have the three binds keep them. `docs/triggers.md` is updated; the wiki follows with issue 1826.

### 2026-12-24 · maintainer · No extra CI run on main after a header change
**Decision:** a merge that changes a header no longer starts a Build run on main. The nightly run refreshes the
compiler cache.
**Means:** reverses "Refresh main's compiler cache after header merges" (2026-12-16). docs/releasing.md and the comment
in build.yml say so.

### 2026-12-24 · maintainer · No CI, builds or tests that can't tell anything new
**Decision:** agents run CI, builds, tests and game runs only when they could find a problem with the change at hand.
**Means:** AGENTS.md, step 5, has a table of what each kind of change needs. CI is for hooks, signatures, gameplay,
build files, code for the other OS and new features; everything else merges with `[skip ci]` after the local checks.
Widens "Small changes get small checks" of the same day.

### 2026-12-24 · maintainer · Instruction bytes have names
**Decision:** the x86 instructions the client writes or looks for are an enum, and code uses its names instead of
plain hex values.
**Means:** `src/util/memory/opcodes.h` holds them, with the ModRM and SIB bytes that follow; docs/style.md, "Hooks and
memory", has the rule. Signatures and copies of the game's code in tests stay as bytes.

### 2026-12-24 · maintainer · The README names only what is new for runners
**Decision:** the README keeps its outline, with new text. It lists what the client adds for a runner, worded to make
people curious, those on SourceAutoRecord too. What the stock game or SourceAutoRecord already does stays out, and it
doesn't compare the two. Performance is "over 2x", without frame rates. Its pictures come from `ui_sandbox`, never from
the showcase's footage. The wiki gets much shorter too: a page doesn't explain what its screen already says.
**Means:** README and `docs/images/main-menu.png` are new. It went live after 0.1.0-beta.12, as beta 11 lacks some
of what it names. The wiki is issue 1826.

### 2026-12-24 · maintainer · Plain second values, and no comparing of a function's code
**Decision:** in a declaration of the game's, the second value is always Linux's, without a word around it. A value that
holds on both systems is written once. And once a slot, a signature or a call has led to a function, the client no longer
compares that function's code to be sure that it is the right one.
**Means:** issues 1822 and 1828. `on_linux( )`, `slot_address_t::starts_with`, `IMatRenderContext::CallQueueKnown`,
`Signature::fits` and `Module::matches` are gone; docs/style.md, "The game's functions in one place", has the form. After
a game update the slots and offsets are compared with the notes, as for every other class. An address that is read at a
fixed place of a function's code has to lie in the right module; the launcher's is still read out of the first
instruction of `GetMouseDelta`. What is still compared: the few signatures whose bytes show an offset, the byte in front
of each value that is read at a fixed place in `CMaterialSystem::EndFrame` or `UpdateProjectedTexture`, the name of the
cvar whose write `hold_fov` skips, how many arguments a function takes before the savestates hook it, and the bytes that
a patch is about to replace.

### 2026-12-24 · maintainer · Everything of the game's is in `src/source_sdk`, with the shortest signatures
**Decision:** what was still outside moves to `src/source_sdk/` too: containers, ConVars, KeyValues, Direct3D's methods,
Vulkan's types and the places in the middle of a function that a patch changes. An offset stands in the function that
uses it, not in a constant of its own. Flags, enums and constants have the SDK's names. Every signature is as short as it
can be.
**Means:** overrides what issues 1780 and 1795 left beside its use. A signature has the fewest bytes, five or more, that
fit in one place; the few whose bytes also verify an offset stay whole. `scripts/shorten_signatures.py` cuts them. The
Linux ones follow in an issue of their own.

### 2026-12-24 · maintainer · The player's name opens their page on the boards
**Decision:** a click on the player's picture and name, on the main menu's card or in the top bar's profile box, opens
their profile on the boards' website in the browser.
**Means:** `PlayerCard::open_profile`; the address follows `leaderboards.base_url`. Wiki: The menus.

### 2026-12-24 · maintainer · A profile box in the top bar, and small changes to the lists
**Decision:** every screen with a top bar except the main menu shows a box with the player's picture, name and role; the
player card opens under it on hover. The main menu stays as it was. On all boards the triangle watches a run in the
game (tooltip "Watch in-game") and the screen icon opens its video. The speedrun.com board has no button to the run's
page, and marks the player's own runs like the challenge mode board does. Sorting the demos keeps the list's place:
the selection stays on its row.
**Means:** the card has its own data model (`src/features/menus/player_card.h`), shared through
`src/ui/theme/profile_box.rml`. The selection no longer follows a demo through a sort. Wiki: The menus, Challenge
mode, Fullgame, Settings.

### 2026-12-24 · maintainer · The player card keeps Legends and shows #1 as a number
**Decision:** on the main menu's player card a first place by points (overall, single player, coop) is the number, not
the trophy, which stays for first places on a board of runs. A player who once reached the Legends role keeps it there
when their points drop, as on the boards' website.
**Means:** issue 1813, refines 1811. The card asks the boards for the player's peak points too. The points themselves
keep the colour of the role they give now.

### 2026-12-24 · maintainer · A player card on the main menu, and ranks in the website's colours
**Decision:** the main menu has a card beside Continue with the player's challenge mode points and places (overall,
single player, coop) and their fullgame times and places from speedrun.com. Points have the colour of the role they
earn on the boards. Every board place the client shows has the boards website's colour for it, without extra
saturation, and first place is a trophy instead of a number.
**Means:** issue 1811. speedrun.com doesn't know Steam accounts, so the player gives their name there once, in
Settings > Demos & boards > Boards. Places go through `<rank-label>` (`src/ui/elements/rank_label.h`), the colours are
in `src/ui/rank_colour.cpp` and the roles in `src/features/boards/roles.cpp`.

### 2026-12-24 · maintainer · A script checks the signatures after a game update
**Decision:** after a Portal 2 update a development script finds which signatures broke in the game's files, without
starting the game, and suggests where the code is now. It never changes the source, and the client never repairs a
signature while it runs.
**Means:** issue 1778. `scripts/check_signatures.py`, with what to do in `docs/re/README.md`, "After a game update".
`docs/re/signatures.json` holds the last good build and is only written by the script.

### 2026-12-24 · maintainer · The console completes values, variables and custom actions
**Decision:** after a variable the client's console lists its value now and its default. The game's commands that take
a variable list the variables, and `+p2sr_action` lists the player's custom actions by number with their names beside
them. A list the game has of its own wins.
**Means:** issue 1777. The game completes `exec` itself, so the client adds nothing there, and `p2sr_segment` is gone
with the segment loops (#1788). Completion is in `src/features/console/console_completion.*`.

### 2026-12-24 · maintainer · The Practice screen's keys are in the bar at the bottom
**Decision:** a row on the Practice screen doesn't name its key beside its label; the bar at the bottom names all of
them, as on the other screens. A key shows there only while it does something, and Enter stays on its button.
**Means:** `practice.rml`.

### 2026-12-24 · maintainer · The game is silent while the client rushes it
**Decision:** what the client itself runs faster has no sound: an instant restart's wait for the level's start, a
takeover on the way to its point and a demo's skips. A speed the player picked keeps its sound. It has no Settings row.
**Means:** issue 1782: `engine/bridge/rush` knows why the game is rushed, `engine/assets/mixer_mute` (was
`mixgroup_mute`) silences it beside `dialogue_mute`. The client's menu sounds are still heard.

### 2026-12-24 · maintainer · A hook keeps the game's name for its function
**Decision:** the callback of a hook, and the `Hook` object, are named as the SDK names the function (`IsInPVS`), not
with an `on_` name of our own. A function whose SDK name isn't known gets a descriptive name in our style.
**Means:** part of issue 1795, the trial's three features included; docs/style.md, Names.

### 2026-12-24 · maintainer · HUD options that every readout has are under Look, and the whole HUD has a scale
**Decision:** Title, Labels and Layout are in the HUD editor's Look group, with Size, Opacity and Background. Settings'
HUD page has HUD scale (50 to 200 percent), which multiplies each element's own size. An element stays at its place, so
at a large scale neighbours can overlap.
**Means:** issue 1799. Nothing that moves may stay out of place however fast a player clicks: a length that is put back
or set by hand moves with `LengthMotion` (docs/style.md, Motion), and `scripts/check_jumps.py` looks for leftovers too.

### 2026-12-24 · maintainer · The game's functions, signatures and hooks are written in one place, everywhere
**Decision:** after the trial (issue 1780), the whole codebase describes the game's code this way, frozen contracts
included: each function, signature, slot and field once, with its class, in `src/source_sdk/`, and one kind of hook.
`sdk/p2sr_mod.h` stays as it is, since mods are built against it.
**Means:** issue 1795, one PR for each area (#1801 to #1805 and its last one). The per-OS signature files,
`engine/interfaces/` and `game::profile_t` are gone. Direct3D's slots and the bytes a patch looks for in the middle of a
function stay beside their use. `AGENTS.md`, `docs/style.md`, `docs/map.md`, `docs/contracts.md` and the notes in
`docs/re/` say so.

### 2026-12-24 · maintainer · Nothing in the menus or on the HUD changes size or place at once
**Decision:** what appears, goes or changes its size opens, closes or glides in 0.2 s: rows under a switch, notes,
tags, cards, HUD panels. The numbers on the HUD still change at once, and so do search results and long boards while
they scroll. A HUD element with nothing to show shows an example in the HUD editor.
**Means:** issue 1793. `.swap`, `.glide` and `<page-turn>` do it (docs/style.md, Motion), and
`scripts/check_jumps.py` finds what jumps.

### 2026-12-24 · maintainer · A trial of the game's functions and hooks written in one place
**Decision:** three features try a shorter way to write engine functions, signatures, slots and hooks: each is declared
once, with the values of both systems in the declaration. What describes Valve's code goes to `src/source_sdk/`, a
folder per game module. The maintainer looks at the result before anything else follows or the trial is merged.
**Means:** issue 1780. For `heavy_entities`, `key_releases` and `steam_logon` the values are no longer in the per-OS
signature files, an exception to AGENTS.md. `docs/style.md`, `docs/map.md` and the notes in `docs/re/` are updated.

### 2026-12-24 · maintainer · The performance overlay shows rates above 999
**Decision:** FPS, 1% low and min / max show the measured rate, however high. They no longer stop at 999 (#1206).
**Means:** only the numbers shown: the frame cap the client offers and the rules for runs stay at 30 to 999.

### 2026-12-24 · maintainer · Small changes get small checks; no wait after a restart in coop
**Decision:** a small change (a row, a text, a condition) gets one local build with the unit tests. No hidden game runs
and no CI run. Session settings don't show Wait after a restart in coop, where it has no effect.
**Means:** such a PR has `[skip ci]` in its last commit's message and merges without waiting; the nightly build on
main still covers both OSes. Anything with a hook, a signature, OS code or gameplay keeps the full checks.

### 2026-12-24 · maintainer · Takeover, instant savestates and restarts have one place each; no segment loops
**Decision:** a takeover is set up on the Practice screen only. Session settings show its point and lead-in while it is
on, under Savestates and restarts, where Wait after a restart is otherwise; nothing there starts it. Instant
savestates have no row in the menus: Restart with instant savestates, at the top right, turns them on, and the start
after a game with them still asks whether to keep them (#1218). The segment loops are removed, since they didn't work well. A retry plays
the lead-in exactly as long as chosen, also 0.
**Means:** issues 1787 and 1788. `feature_t::segment_loops`, `p2sr_loop`, `p2sr_retry`, `p2sr_segment`, their three keys,
rows and settings are gone.

### 2026-12-23 · maintainer · The console completes a whole bind, and the client's commands are short
**Decision:** the client's console completes every part of a bind: the key with what it does now, the command, that
command's own words, and the next command after a `;`. The commands a player binds get short names, and noclip is the
game's own command. The old names keep working but aren't offered.
**Means:** issue 1771. New: `p2sr_save`, `p2sr_load`, `p2sr_mark`, `p2sr_goto`, `p2sr_timescale`,
`p2sr_snap`, `p2sr_toggle` and `+p2sr_hold`. Without a number the first four use the slot in use. Binds of
the old names move at the first level start, and stored custom actions are read by the new ones. Leaving Practice ends
noclip however it was turned on, and Run mode refuses the game's command, also where a Solo Co-op run has cheats on. A new command lists its words once, with `add_word_command`, for its help and its
completion.

### 2026-12-23 · maintainer · One clear way to change a key on the key map
**Decision:** the key map keeps its look and gets a simpler way to change keys. A change shows at once and Undo takes it
back. With a key picked, a click on an action puts it there instead of what the key did; an action's own key box asks
for a key, which is pressed or clicked on the picture. Each action on a key has an x, and Add another lets a key do two
things. The place's tab decides where a change counts. What is rarely needed (toggle or hold, a robot, maps, runs too,
swap) is under More. The search narrows the list and dims the other keys, and the picture stays.
**Means:** #1768. The game runs a bind only in its next frame, so nothing reads its binds back right after an edit: the
page's own copy is what counts until it opens again. `src/features/game_options/key_map_*`, `key_editor.*`.

### 2026-12-23 · maintainer · The set and route lists show what is in use and whose it is
**Decision:** the Split triggers and Viewsnaps pages show again, on the present layout, what the new Settings layout
(#1738) had taken out: tags for whose a set or route is, for the route in use and for the loaded map, the map's file
name, what the player's own replaces, and how many are theirs and how many the community's.
**Means:** issue 1770. The Viewsnaps page lists Your routes and Community routes under their own headings, as Split
triggers does with sets, and the loaded map comes first in its list. `docs/triggers.md` and the wiki are updated.

### 2026-12-23 · maintainer · An unapproved content mod marks the run unverified
**Decision:** a content mod whose files aren't on the client's approved list, or were changed, or can't be read, makes
the run unverified. It is neither blocked nor unloaded, in Run mode or on the switch from Practice. The approved list
sits beside the native mods' hashes, and the client's own content mods are on it from the start.
**Means:** issue 1758. Content mods are no longer always fine. The files are hashed once, as the mod loads, and the UI
draws those bytes. Demos record the loaded content mods, their hashes, and what they show on the HUD and where. As for
an unapproved modpack, the run still counts. `docs/modding.md` and `docs/verification.md` are updated.

### 2026-12-23 · maintainer · Settings only holds what isn't set better elsewhere
**Decision:** a row that belongs to the map or the session leaves Settings when the Practice screen, a chamber's page,
the Full game screen or Session settings has it. Prevent EHM is on by default, allowed in runs, and only in Session
settings. Instant restarts are no option: in Practice they are always on, and only the time before the start is set.
**Means:** issue 1769. Settings has no Practice page; compare against, ghost, restart when behind and its margin, the
full game category and its single player start, funnel into portals and the EHM rows are gone from it too. Its search
still finds them all, and opens or names the place. A row that only Session settings has is saved, unless it is a
tool that acts at once. This replaces the 2026-12-22 layout's Practice page.

### 2026-12-23 · maintainer · The viewsnap recorder follows the two decimal limit
**Decision:** in Run mode, what the recorder says about the view after the first press has at most two decimals, like
the HUD's angles. Practice shows them in full, and the snap keeps the full angles in both (#1760).
**Means:** `Viewsnaps::recorded_from_text` makes the text for the notification and the panel.

### 2026-12-23 · maintainer · Nothing a development command left on outlives the switch to Run
**Decision:** a moderator (betsruner) found that frame pacing forced in Practice went on under a legal badge, and the
maintainer approved the fix: a switch to Run ends every development override, in one place.
**Means:** issue 1764. `RunPart::end_development` ends the debug drawing, a debug drive, the client player's view, the
debug logs, `p2sr_coop_spawn_test` and `p2sr_pacing_test`, for a guest that follows its host's switch too. The attempt
going on at the switch is still marked not legal, and the forced pacing now counts there; the next one starts clean. A
new override goes into that function and `RunPart::development_on`. `docs/testing.md` and `docs/verification.md` are
updated.

### 2026-12-23 · maintainer · Debug commands show no live gameplay in Run mode
**Decision:** a moderator (betsruner) asked for it and the maintainer approved it: in Run mode no debug command shows
what the game or the player is doing, and the UI's test command can't act on a screen in a player's game.
**Means:** issue 1761. It narrows the entry of 2026-12-10 on the Run badge, which let every command that only prints
keep working: those that print live gameplay are refused like the ones that change something, and a switch to Run ends
their logs. A test launch, never legal, may still print there. `p2sr_ui_probe` only reports outside test launches.
`docs/testing.md` and `docs/verification.md` are updated.

### 2026-12-23 · maintainer · A takeover is set up before the level starts
**Decision:** the Practice screen sets a takeover up in the main menu, for single player and Solo Co-op: whether to
take over, the run, the point and the lead-in. Start opens the level straight into it. The run is the player's PB, the
WR or the one picked with Compare on the chamber's board, the same choice as the splits' comparison.
**Means:** issue 1745, `src/features/practice/takeover_card.*`. The run loader reads a chamber's points without its
level, and what the splits compare against is one answer for every map (`RunPart::run_to_play`): the recorded partner
plays that run too, instead of always the Board tab's or the WR. In coop a PB without both robots' demos leaves the WR.
`docs/recorded_partner.md` and `docs/practice-takeover-plan.md` are updated.

### 2026-12-23 · maintainer · Practice is set up on the Practice screen only
**Decision:** how a chamber is practiced is chosen in one place, the Practice screen. The boards have no button that
starts practice with a run's player, and Practice in the challenge mode browser opens the Practice screen at the
chamber instead of starting it. There a coop chamber starts with the recorded partner unless the player chose
otherwise, so Challenge mode is on by default too.
**Means:** issue 1747. To play with another run's player: Compare on its row, then Practice. From the browser the
Challenge mode switch goes on, and Back returns to the browser at that chamber. Without a demo of the partner (none,
a failed download, the boards offline or off) Start plays alone, and with a partner online it starts for both.
`docs/recorded_partner.md` is updated.

### 2026-12-23 · maintainer · Two game actions on one press stay possible, and the key map says so
**Decision:** a key may still be set up to run two of the game's actions, as a stock bind can. The key map warns in one
plain line whenever one press would.
**Means:** issue 1707. `KeyMap::several_actions` counts with the rules' own list (`run/rules.h`); Practice has no such
line. The demo still records and flags such a press (`docs/verification.md`).

### 2026-12-23 · maintainer · Keys are changed on a picture of the keyboard and the mouse
**Decision:** a player sees what every key and mouse button does on a picture, and changes it there, for everywhere or
for one place (single player, coop, challenge mode, full game, practice), as many players' SAR configs do. In its
place such a job takes the place of the key's usual one unless it is set to run too. All of it works by mouse and by
keyboard alone, and Undo covers every change.
**Means:** issue 1707. Settings > Keys & mouse > Key map is the picture, with the rows of before behind List. A job for
everywhere stays the game's own bind; one for a place is a custom action with "Only in" that has the key itself, so
there is one system and nothing is written into the game's config for a place. `src/features/game_options/key_*`,
`custom_actions/place_keys.*`, `docs/re/key_codes.md`, `docs/map.md`, `docs/verification.md` (`0x30`).

### 2026-12-23 · maintainer · A slider's steps suit its setting
**Decision:** every slider moves in steps chosen for what it changes, never in a general one.
**Means:** #1744. The steps are in `settings/row_steps.cpp`, in the units the row shows; a unit test fails for a slider
without any. A range whose useful part is small, such as the practice timescale, gets a list of values, which the slider
shows evenly far apart. Any other value can still be typed.

### 2026-12-23 · maintainer · Settings are laid out by what a player does
**Decision:** a row is on the page where a player looks for it, not where the code has it, and there is no page of
essentials. Rarely needed rows are folded under Advanced at the end of their section. A slider is only for a value
where a rough one is fine, and always has a number field; an exact count is a number field with − and +. The pause
menu's Session settings use the same order, names and controls. The export of split triggers for SAR goes, the
import stays.
**Means:** issue 1706. `settings_layout.cpp` is the one list of the pages (Video, Audio, Keys & mouse, HUD & crosshair;
Challenge mode, Full game, Coop, Practice, Viewsnaps, Split triggers, Demos & boards; Performance, Mods & modpacks,
Import, General), `session_rows.h` the panel's, and a test checks that every row is on exactly one page. The names
in the settings files stay, and the search finds the old labels. `docs/map.md` ("A setting"), `docs/triggers.md`,
`docs/performance.md`, `docs/plan.md` and the theme's README are updated.

### 2026-12-23 · maintainer · Takeover: exact, smooth, and pickups are points too
**Decision:** a player picks a run and a point in it, one the client found (portals, doors, pickups and so on) or a
moment of their own. The run plays up to there in the player's view with a countdown, then the player has the run's
position, aim, speed and portals. It has to feel exact and smooth.
**Means:** `src/features/takeover/` plays the compared run, single player first. What the player picks up is a point
beside those in `docs/practice-takeover-plan.md`, section 2.

### 2026-12-23 · maintainer · Settings survive a crash, the game's own included
**Decision:** a player never loses settings with this client, neither the client's nor the game's (binds, video,
mouse, crosshair), whether the game quits or crashes. The game's config is written by the game's own writer, which
stays the game's business; the client itself still touches no file in the Portal 2 folder.
**Means:** the client has the game write its `config.cfg` when a bind or an archived option changed: in the main
menu, a pause or Settings once the change has settled, as they close, and as a level ends, never during play. A
value the client holds only for a while (a viewsnap, a custom action that is on, the second player's name) goes in
as the player's own, which one place knows (`src/features/settings/held_values.h`): whoever holds a value first or
last, the player's comes back, and a value the player changes while it is held stays. Options and keys stay as they
are now through an instant savestate's load, as held keys do (#1402). A settings line that doesn't fit is kept, and
a file that can't be read is never written over.
`docs/plan.md` ("The game's own writes in normal play"), `docs/re/loads.md`, `docs/re/savestates.md`.

### 2026-12-23 · maintainer · A restart is as fast as it can be, and a normal end saves every setting
**Decision:** "Restart with instant savestates" takes as little time as possible, and what a player changed
is saved when the game ends normally: Quit, the console's quit, the window's close button or a restart.
**Means:** closing the client's screens no longer takes seconds (an RmlUi patch), and the client stops and
saves right after the game's main returns, before the process ends. A crash or a killed process can still lose
the last changes. `docs/map.md`, "When the game ends", is new, `docs/re/boot.md` has the times, and
`tests/game/game_restart.ps1` checks both.

### 2026-12-23 · maintainer · The style rules a script can judge are checked by one
**Decision:** the readable style stays without further clean-up passes, so whatever a script can judge without
false alarms fails the check and CI. The rest is left to the author and the reviewer.
**Means:** `scripts/format.ps1 -Check` also runs `scripts/check_style.py`; the intro of `docs/style.md` lists what it
finds and the limits. The folders still being rewritten (issues 1670 and 1671) are its one list of exceptions, which
goes when they land. `scripts/lint.py` shows clang's warnings on Windows.

### 2026-12-24 · maintainer · What describes Valve's code goes to `src/source_sdk`
**Decision:** the game's classes, slots, fields and signatures get one folder of their own, `src/source_sdk/`, with a
folder per game module and a file per class. The other folders keep what the client does and declare no game types.
Only bytes patched in the middle of a function stay beside their patch.
**Means:** the trial in issue 1780 makes the files its three features need. The rest of `engine/interfaces/` and the
signature files follow only if the maintainer agrees to the trial.

### 2026-12-24 · maintainer · Small settings changes, a takeover plays the WR, coop restarts begin with the run
**Decision:** your own crosshair's sizes step by half a pixel. Video's Picture settings are part of Display. The time
before the start, now called "Wait after a restart", and the takeover's lead-in go down to 0, in tenths below a
second; the Practice screen shows one or the other, in the same place. A takeover always plays the world record and
its splits compare with it, for now without a choice. The SAR import turns every bind that restarts the level into
Restart, and does the same for other binds the client has a command for. In coop an instant restart begins where the
game's timer starts for the second time, with the run, shortly before both robots drop.
**Means:** the Compare against choice stays where a chamber's page and Session settings have it, and doesn't change
during a takeover. The wait doesn't apply in coop or in a takeover. This replaces the wait before the coop drop in
"Instant restarts, takeover and the route line".

### 2026-12-23 · maintainer · Instant restarts, takeover and the route line
**Decision:** three features known from p2-practice are built, in a refined form, after the code clean-up. With instant
savestates on, a restart loads a savestate of the level's very start, which the player can't overwrite; it is on by
default. A player can take over a run from an automatic point or any moment, after a countdown. A line in the world shows
the run's path, without other marks. The line is practice only. Restart in the pause menu stays a real restart. During
a takeover the restart key goes back to the takeover's point. An instant restart skips a part of the wait before the
coop drop or the elevator door and keeps the rest, so it isn't abrupt and a door prewalk can be set up.
**Means:** `docs/practice-takeover-plan.md` has the design and the eight issues. p2-practice stays a reference for
behaviour only, as before.

### 2026-12-23 · maintainer · Everything in `src` may be rewritten, shared constants exist once
**Decision:** all of `src`, code taken from p2boost and the contract headers included, may be rewritten in the
readable style as long as it works the same. Constants such as pi are defined once and shared.
**Means:** p2boost's code no longer stays close to its original (`AGENTS.md`). `util/maths.h` and `docs/style.md`,
"Shared constants", are new. Contract changes are listed in issue 1674.

### 2026-12-23 · maintainer · Engine types keep Valve's names, generic maths types keep ours
**Decision:** a type that is the engine's own (`ConVar`, `KeyValues`, `RecvProp`, `CUtlVector`) has the public
Source SDK's name, with its method and field names. A generic type that isn't made for the engine, such as
`vec3_t`, `vector_t` or `view_matrix_t`, keeps our name and style. Agents find names that break this themselves.
**Means:** #1642 renames the types that broke it. `docs/style.md`, "Naming", has the rule.

### 2026-12-23 · maintainer · Code reads almost like English, everywhere and from now on
**Decision:** the code is spaced out and easy on the eyes: small steps with a blank line and a short comment
each, early returns, named functions, and lambdas only for one short statement. The whole codebase is
brought to this style, and it is the default for anything new. Code comes out well the first time, so no
separate clean-up passes are planned after this one; agents find unreadable code themselves.
**Means:** #1642 covers every folder. `docs/style.md`, "Readable code", holds the rules and an example, and
`AGENTS.md`, "Written well the first time", replaces the scheduled code health checks.

### 2026-12-23 · maintainer · Tests, scripts and agents remove what they leave on the disk
**Decision:** Test runs, scripts and agents clean up after themselves, so that the disk doesn't fill.
**Means:** #1663: a passed game test leaves nothing without `-KeepData`, later runs remove what ended
runs left, and `AGENTS.md`, "Testing in the game", says the same for agents' outputs.

### 2026-12-23 · maintainer · The clean-up's layout, line limit and changes to `client.h`
**Decision:** the clean-up starts now and runs while no other work is open; the parked #943 and #1645 are
the exceptions. The proposed folder layout is approved, and so is a line limit of 120 columns. `client.h` is
a frozen contract, but may gain one accessor for each part `Client` is split into and a few helpers.
**Means:** #1642. [map.md](map.md) shows the layout. `features/` is grouped by topic and `fixes/` by kind; no
contract header moves, and nothing published in `client.h` changes. #1645's files are neither moved nor
reformatted, and #943 is brought up to date afterwards.

### 2026-12-22 · maintainer · The code is for people as well as agents
**Decision:** a person who didn't write the code must be able to read it and work on it. It is cleaned up in
five steps: a map of the code, the folders, the style, `Client` split into parts, and shared setup where it
saves more than it adds. Behaviour stays as it is.
**Means:** #1642. p2boost is where the code style comes from, but `docs/style.md` no longer follows it exactly
where that makes the code harder to read. Issue numbers leave the code comments; git keeps them. The style
guide and the formatter change in the clean-up's style step.

### 2026-12-22 · maintainer · HUD readouts go to a float's full precision outside runs
**Decision:** Position, Angles and Velocity keep their Run mode maximum of 2 decimals, but the setting
itself goes as high as a float can meaningfully show, for routing outside runs.
**Means:** #1631: the Decimals row goes up to 9 (2 stays the default). It replaces only the "Practice
keeps up to 3" part of the [2026-12-03 entry](decisions-archive.md#2026-12-03--maintainer--hud-readouts-show-at-most-2-decimals-in-run-mode);
`docs/verification.md` and the wiki's HUD page say so.

### 2026-12-22 · maintainer · Savestates come to online coop
**Decision:** the research on savestates in online coop (#1227) showed they work, and they are to be built.
**Means:** Practice only, for a host whose guest has the client too, on Windows first. Three parts, one after
the other: #1624 (the guest stays connected through a load), #1625 (the string tables) and #1626 (the
players' side). Practice refuses them until the last part is in. That a real connection over Steam is
untested doesn't hold up a merge.

### 2026-12-22 · maintainer · A clean single player restart clears the game's cheat mark too
**Decision:** in single player challenge mode, a level that starts in Run mode with `sv_cheats` off is a
clean run for the game as well, so its result is sent after an earlier Practice in the same session.
**Means:** #1643 extends what a coop host's client does since the maintainer's request in #849 (it came out
of #843, [12-07](decisions-archive.md#2026-12-07--maintainer--a-coop-run-finishes-at-the-flags)) to single
player challenge mode, under the same conditions. A level that starts with cheats on keeps the mark, and the
client's own checks on what counts, is saved or may be submitted don't change. If the mark can't be cleared,
the finish panel says the game doesn't submit the run. [re/coop.md](re/coop.md), "The session's cheat mark".

### 2026-12-22 · maintainer · The console prints help text in full
**Decision:** the description that `help`, a variable typed without a value and `find` print is shown whole, not cut.
**Means:** #1630: the game's own format stops after 80 characters; the client changes it in memory, always, with
no Settings row ([re/console.md](re/console.md), "Help text in full").

### 2026-12-22 · maintainer · The Linux raw mouse work is measured by a script
**Decision:** nobody should need a fast mouse, or have to try anything by hand, for the raw mouse work on Linux.
It is measured automatically, in a way that also works under WSL.
**Means:** #1165 sends made-up motion to the hidden game and times the game thread per report, not the frame
rate. That number decides whether the thread is ported or the issue closed as not needed. #1289 (the
viewsnaps' divider and angle decay fixes on Linux) no longer waits for it.

### 2026-12-22 · maintainer · The map goes as in the recorded partner's run
**Decision:** the maps on which the recorded partner still had small faults are fixed before beta.11. What
a dropper lets fall is partly chance and often decides a route, so it should come as it did in the run.
**Means:** a cube or ball that falls in our game takes the run's way at the run's time, and a run with a
recorded partner starts at the run's own server tick, so that the map's timers are as far as then
([recorded_partner.md](recorded_partner.md), The timeline and Outcomes). A restart takes that much
longer; the wait goes by at ten times the speed and isn't part of the run.

### 2026-12-22 · maintainer · The recorded partner goes through the player's portals where they are
**Decision:** a portal of the player's that stands on the run's surface but not at the run's place
is still good for the partner, as it would be for a person. It walks there beside its path and back, and waits
only when it can't.
**Means:** the "Beside its path" rule of [recorded_partner.md](recorded_partner.md) (#1605). Portals within
the reach they had before, and Exact timing, are unchanged.

### 2026-12-22 · maintainer · Exact is the recording, tick for tick
**Decision:** the Exact timing has to be a true replica of the run's demo. Adaptive is liked as it is and
stays; only a fault it shares with Exact is fixed in both.
**Means:** a guest's shots, uses and jumps go on the ticks the two demos show they were made on, not on an
estimate of the network's delay, and a portal its shot missed or a floor button it didn't press is done
one tick after the run's, not 6 to 7
([recorded_partner.md](recorded_partner.md), Outcomes). Both timings play the same commands, so both get
it; Adaptive's waits and body rules are untouched. Exact no longer holds a shot for a player who is
going into the portal it moves.

### 2026-12-22 · maintainer · Practice out of challenge mode is the plain chamber, without a recorded partner
**Decision:** the Practice screen's Challenge mode switch has to do what it says: off starts the chamber
as in the story. For now there is no recorded partner outside challenge mode.
**Means:** with the switch off a coop chamber starts alone, whatever start was chosen before; that choice
is kept and holds again once the switch is on. Practice's HUD hides the challenge mode timer and the
attempts on a map out of challenge mode, where they stood at zero. In such a chamber the Session
settings' Recorded partner row is locked and says why, and a partner's session ends when a level loads
out of challenge mode. This narrows the 2026-12-07 "Practice can start maps in challenge mode".
[recorded_partner.md](recorded_partner.md) (The session) says so.

### 2026-12-22 · maintainer · The finish panel lists only the played mode's chapters
**Decision:** after a single player chamber the run-finished panel's chapter list has the single player
chapters only, after a coop chamber the coop courses only. A course is labelled by its number alone.
**Means:** the list, Page Up and Page Down stay within the mode. The chamber browser still has both.

### 2026-12-22 · maintainer · The recorded partner makes its last shot for a late player
**Decision:** a player who is a little late mustn't make the recorded partner miss a shot or fall. It
adapts as a real partner would.
**Means:** two rules of [recorded_partner.md](recorded_partner.md). A partner at rest in a funnel can
wait there like on the ground, so it waits next to its shot and not a jump before it. Its own portal is
in place for its own next step through it, whether its shot waited for the player or went wide.

### 2026-12-22 · maintainer · The recorded partner says its waits and falls in the chat
**Decision:** what the recorded partner waits for and why it fell are chat lines from the partner, like
a player's, under its runner's name for either robot. There is no HUD element for it.
**Means:** the Recorded partner HUD element is gone; a saved layout that names it loads as before. The
lines are local and come once a wait. The Splits tab still lists the waits with their times.
[recorded_partner.md](recorded_partner.md) (What the player sees) says so.

### 2026-12-22 · maintainer · The recorded partner always pings and taunts
**Decision:** Partner pings and taunts is no longer an option: the recorded partner always pings,
counts down and taunts where its runner did.
**Means:** the setting and its rows are gone, and a value left in an old settings file is dropped as
it loads. [recorded_partner.md](recorded_partner.md) says so.

### 2026-12-22 · maintainer · You play in Session settings takes effect in the running chamber
**Decision:** changing You play (Blue or Orange) while a recorded partner is on has to switch the
roles in the chamber being played, not only in the next one started.
**Means:** the change starts the chamber again with the player as the other robot and the partner
replaying the other side. Changed back before that, or with no partner on, nothing starts.
[recorded_partner.md](recorded_partner.md) (The session) says so.

### 2026-12-22 · maintainer · The pre-run check doesn't stop a start for what the start clears
**Decision:** a restart after switching from Practice to Run was held because cheats had been on, a mark
that goes away with that very restart. The check must not stop a start for a problem the start itself clears.
**Means:** #1639: "Cheats were on", "Game speed was changed", "... changed in this run" and "Development
command used" no longer hold a start that begins a new attempt or run. They still do when it goes on with the
same run (the Full game screen's Continue while a run is going), when the command's effect is still on, and
for a coop guest whose host can't clear the session's cheat mark. Cheats that are on still hold every start.
The badge, the finish panel and what counts are unchanged, and the check opened by hand lists every line. It
narrows the [2026-12-09 entry](decisions-archive.md#2026-12-09--maintainer--the-pre-run-check-comes-up-by-itself-before-a-run-that-could-count);
the wiki's What-counts-as-a-legal-run page says so.

### 2026-12-21 · maintainer · Game tests run sped up, and several at once
**Decision:** hidden game tests shouldn't run at the game's own speed one after another when their
result doesn't depend on it.
**Means:** `game_test.ps1 -Fast` plays one server tick a frame as fast as the computer draws, and
fast runs start beside each other; `partner_full_runs.ps1` uses both (`-Jobs`, six games). Runs at
the game's own speed, benchmarks and anything while the user plays still wait for the computer to be
free. Written in [testing.md](testing.md).

### 2026-12-20 · maintainer · The Full game board scrolls through the whole speedrun.com board
**Decision:** the Full game screen's Board tab no longer stops at the first 100 runs. When the
player scrolls near the end of the list, the next page of the board loads in the background and is
added under the runs already shown, page by page until the board ends. Only one page is asked at a
time and none twice; a quiet row under the runs says a page is loading, fading in and out, and turns
into a Retry when the page fails; once the board ends there is no extra row. Rows already shown keep
their places. The pages stay in memory as long as the board did before. The challenge mode boards
are not from speedrun.com and are unchanged.
**Means:** #1510. speedrun.com's leaderboard endpoint ignores offset and max and has no
pagination links, so a page is the board asked again 100 places deeper (`top`) and only the runs
past the last place held are added; each depth is cached on its own. The Board tab binds its rows
through the shared row window like the challenge mode board, and the row window binds again when a
list grows under a still view.

### 2026-12-20 · maintainer · Fullbright in Session settings, default brightness 0.05
**Decision:** Fullbright and its brightness also show in the pause menu's Session settings, in the Run section, as the same
setting as in Settings (shared rows, saved as before, no copy; the brightness shows only while Fullbright is on). Its run
status and rules don't change. The default brightness is 0.05 instead of 0.1; a value a player saved stays.
**Means:** #1493. Two shared rows in `session_rows.h`, `fullbright_default` in `cvar_rows.h`, the tests that named 0.1,
the wiki's Session settings page. Replaces the default named in the 2026-12-12 slow walk and fullbright entry.

### 2026-12-20 · maintainer · Hidden portal indicator needs Custom portal indicator on
**Decision:** the portal indicator style Hidden counts only while the Custom portal indicator
row is on. With the row off the game's own brackets show, whatever the style says. The
crosshair preview in Settings follows the Scaling setting like the in-game crosshair: nearest
pixel with Point, smooth with Smooth.
**Means:** crosshair.h `hiding_brackets` no longer looks at the style; the "hidden/shown" detail
line reports the effective state; tests and `tests/game/quickhud_hidden_start.cfg` updated.

### 2026-12-20 · maintainer · Moving through a fullgame run's demos while they play
**Decision:** while a fullgame run's demos play from the boards, single player or coop, the
playback bar offers Previous and Next demo, each with a key and a bind in the key binds settings,
and a map selector: the run's maps in order, each with the split the fullgame timer shows for it,
every demo of a map that has several listed under it in recorded order, the playing one marked, and
any of them playable with a click. Navigation uses the run's one demo list and the timer's one split
calculation. Picking a demo is a separate intent: it is neither leaving (the list goes on) nor the
demo's own end (nothing chains). The timer at the picked demo's start shows the run's time up to it.
**Means:** #1486 adds `DemoWatch::jump`, a replay of the watched run's splits to any demo in
`fullgame::Timer`, the selector in the playback screen and the binds `p2sr_playback previous|next`.

### 2026-12-20 · maintainer · Full game screen like challenge mode; Play always means Run mode
**Decision:** the Full game screen shows a category the way the challenge mode screen shows a
chamber: one card with the category's numbers, its attempt stats and its board behind tabs, and no
separate Category tab, Board tab or Stats button. The fullgame timer HUD always shows the selected
category's sum of best, never one left over from another category. Every Play button that sits
beside a Practice button starts in Run mode, whatever mode the player was in, through the client's
one mode switch (its coop check and the run badge); Practice still starts in practice mode, and
Continue keeps the player's mode.
**Means:** #1485 (PR #1488): the Full game card reuses the chamber panel's layout and style sheet,
its stats sit on Your runs and the S key is gone; the timer reloads its comparison when the
category changes and the HUD reads the sum of best again; the challenge mode and Full game screens'
Play call one shared Run-mode switch in the client, while a session's next chamber, the finish
panel's Play, the pause menu's Load chamber and the coop lobby's Start keep the session's mode.
Wiki pages Fullgame and Challenge-mode updated.

### 2026-12-20 · maintainer · Crosshair sizes: one size in pixels and one Scale with resolution toggle
**Decision:** the crosshair's size settings should read as plain pixel numbers plus a single switch.
The thickness moves in half-pixel steps, from 0.5. The size mode choice becomes one toggle, Scale
with resolution: off, every size is exact screen pixels; on, every size is in 1080p pixels and
scales with the window's height. The Window height row is replaced by a size: how many pixels
across the game's crosshair and a crosshair picture are drawn, by default the stock crosshair's
own extent so nothing changes until a player sets it. The custom shapes keep their own arm length,
gap and thickness, which follow the same toggle. The portal indicator's hidden choice is just
called Hidden. Saved setups keep their look.
**Means:** #1484: the feature row `crosshair_scale` (a window height) is replaced by
`crosshair_pixels` (pixels across, default 21: the stock dots sit 10 pixels each way of the centre
pixel; 0 leaves the game's crosshair alone), so demos recorded before keep meaning a window height.
The thickness and size mode settings get new names (`crosshair_line_thickness`,
`crosshair_resolution_scale`) because the Config drops a saved value out of a setting's range, and
0.25 must snap to 0.5 rather than reset. The old names are folded in once
(`crosshair_migration.h`, settings version 2, values by place included): the size mode's Scale with
resolution, or a window height, turns the toggle on; a window height H becomes round(21 × 1080 / H),
the same look in 1080p pixels (the task's "× H / 1080" read as the same look, which is the
inverse); a crosshair picture's width, scaled as it was drawn, becomes the size; 0 keeps the stock
size; the thickness snaps to the nearest half pixel. A picture is drawn that many pixels across
(its width; the height in proportion). The wiki's Crosshair page lists the new rows.

### 2026-12-20 · maintainer · Playback: lists end on any exit; the bar reaches the end
**Decision:** a run's demo list goes on only when a demo played to its own end; every way a player
can leave (the playback controls, the pause menu's exit, console disconnect or stopdemo, a map,
quitting) ends the whole list, and a list must never skip ahead on one. The playback bar fills to
its end when a demo plays to its end, coop demos included.
**Means:** #1480 (PR #1481) tells the demo's own end from the engine's dem_stop case
(docs/re/demo_playback.md, "A demo's own end") and ends a coop demo's length at its final pause;
the Linux call site is #1483.

### 2026-12-19 · maintainer · The fullgame timer shows a fullgame run's demos as they play
**Decision:** while a fullgame run's demos play from the Full game board, the HUD shows the
existing fullgame timer element, not a second one: the run's time so far, carried across the demos
already played (each by its length) plus the demo player's own tick in the one that plays, and a
split on each map change against the player's PB and golds for the category. The run ends where
the live timer's end rule fires, judged from the demos, with the final split and time held there.
Nothing of it is stored or sent as a timer event. A challenge mode demo keeps the CM timer; a lone demo that is neither shows
no run timer.
**Means:** #1478. The reference is the time the board lists for the run, which is the speedrun
timer's own count: SAR writes it into a run's last demo when the timer stops, one segment per
demo, and it holds what the demos alone don't (a Vault save's 18980 ticks from its start input,
the Tube Ride's and Long Fall's fixed times, the timed pause on sp_a1_wakeup, coop's paused ticks
left out). A run whose last demo has that count is timed by it, demo by demo, and ends on the
board's time (the verifiers' retime, a few ticks off the count): the SP WR and the AMC WR end on
54:53.23 and 25:00.15 as the board does. Each demo's length is #1480's (sign-on left out, a coop
demo up to its final pause). A run without the count falls back to the demos' lengths: loads add
nothing (the coop level events don't fire in a demo), and the end is where the live timer's end rule fires, judged from the
demos; demo rule judging reads a portal detector's box (the moon shot) and the movie command a
demo keeps (coop's outros). Its start is a new game's 0, as SP's three start inputs come from
scripts and a logic_case no demo shows.

### 2026-12-19 · maintainer · The client skips the AMC intro with stopvideos, in Run mode too
**Decision:** the maintainer asked the client to skip the intro cutscene that opens a coop
campaign run on the Calibration Course (`mp_coop_start`) by running the game's own `stopvideos`
as soon as the intro starts, in live coop (split screen and online, either role) and in demo
playback. It stays allowed in Run mode: every runner already does exactly this by hand, so the
client only saves the key press. No other video, map or single player changes.
**Means:** #1474. The engine bridge wraps the client's `playvideo_exitcommand_nointerrupt`, the
command the map's `logic_playmovie` sends each player, and calls `stopvideos` right after the
game opens `coop_intro` (docs/re/coop.md, "The AMC intro"). No setting or row: it is always on.
Demo playback blocks the intro's command with all other demo commands by default (#719), so it
doesn't play there at all; with the block off or on a list, it is stopped the same way.

### 2026-12-19 · maintainer · Fullgame demo playback: run order, leaving, no CM for fullgame runs
**Decision:** a fullgame run's demos (SP and coop, played from the Full game board) play in the
order the run recorded them, hub visits included, read from the demos' names and, where the names
don't say, their headers; never from download or folder order. Leaving playback (any exit path)
ends the whole list and leaves the player where they left; only a demo that played to its end
starts the next. A run that wasn't recorded in challenge mode gets no challenge mode timer or
behaviour in playback: whether it is one comes from what the demo or run records, not from its
map alone. Such a run should show the fullgame timer instead.
**Means:** #1475 (PR #1477) fixes the order, the seek bar, the list's end and the CM detection;
the fullgame timer HUD during playback doesn't exist yet and is #1478.

### 2026-12-19 · maintainer · Modpacks count as approved in Run mode
**Decision:** the maintainer asked to implement the speedrun moderators' approval of the modpacks
feature as it works now. The loader is allowed in Run mode, with every current restriction kept:
a pack counts as allowed only if its manifest matches an approved pack or all its assets are on
the texture allowlist, and demos keep recording the mounted packs. No individual pack is approved by this.
The maintainer then changed the consequence for a pack that isn't allowed (it isn't approved and
changes files outside the texture allowlist): it stays mounted and is used in Run mode, and the
run is unverified, not not legal. It can still be finished and submits, shown as unverified with
the modpacks reason, and the demo records every mounted pack with its hash. Such a pack's row
on the Modpacks page, in every mode, gets a warning-colored line under it saying it isn't
approved for runs and that runs using it may be banned (it still loads, so not the error red).
The maintainer also decided that a pack with any `.phy` (collision) file is refused in Run mode
only, approved or not: it isn't mounted there, so it isn't in the demo's pack list and doesn't
touch the badge; in Practice it loads normally. They chose Run mode only over refusing it in
every mode. The check is a `.phy` suffix test on the files the scan already lists.
**Means:** #1455: the `modpacks` row is `allowed` (settings, status, demo feature record), the
special cases that kept it out of the pending count in the badge and the pre-run check are
gone; a disallowed pack no longer makes the badge not legal or stops attempts counting (the
reason leaves `counting_reasons`, `run_mounts` is gone, the badge reads "Run · unverified
modpack"); tests, `tests/game/modpacks_run_mode.cfg`, `docs/verification.md` and
`docs/re/modpacks.md` updated. Page text in the Modpacks screen updated. Wiki: Mods-and-modpacks, What-counts-as-a-legal-run. Replaces the pending
status from 2026-12-12 (#1110) for the row only.

### 2026-12-19 · maintainer · The raw mouse thread asks Windows whether the game is in front
**Decision:** the maintainer reported that after an alt-tab back in the view didn't turn. The raw
mouse thread now decides whether a batch of mouse movement reaches the game by
asking Windows for the foreground window at that moment, never from a copy kept by its foreground
hook. The hook only tells it when to recheck whether Windows' legacy mouse messages stay off.
**Means:** #1471: after an alt-tab back in, the view turns again; the copy could stay "not in
front" and every report was dropped while the game held the mouse.

### 2026-12-19 · maintainer · The load delay is a coop session setting, never saved
**Decision:** the Load delay row belongs with the coop session's own settings, not the
Performance page, and it acts only in coop (online and Solo Co-op), never in single player.
Its value lasts for the session only: it starts at 0, and nothing writes it to settings.ini or
the user data, so it has no values by place either.
**Means:** #1468, replacing part of the #1460 entry below. The row is a stand-in row in the
Session settings panel's Coop section (`session_rows.h`): 0 at every game start, back to 0 when
the client joins or leaves a coop session (its coop role changes to or from none: disconnect,
Exit to menu, the partner's return to the lobby), kept through level changes and restarts
within one, and the start clears a value or places an older file saved. The maintainer asked for
this over the first version's reset at single player loads only. No values by place or
binds for it. Choice the agent made: the SAR import skips `sar_load_delay` with a note that says
where to set it, rather than setting it for the current session. Run status stays `allowed`.

### 2026-12-19 · maintainer · Bugs get root-cause fixes, not workarounds
**Decision:** when something is broken, the fix goes where the fault starts. A timeout, a special
case for one map or chamber, or forcing a feature on to hide the symptom is not a fix.
**Means:** applies to every bug from now on, by people and agents alike. #1458 follows it: the
partner's endless wait on Flings is fixed in the map reader every meeting box comes from, not in
the partner's clock.

### 2026-12-19 · maintainer · Brush boxes from the map are turned by the entity's angles
**Decision:** the agent on #1458 found that the map reader took a brush entity's box from its
model without the entity's `angles`, so a trigger in a quarter-turned instance had its x and y
swapped. The reader now turns the box the way the game turns the brush, and every shipped
meetings file was made again from the maps with it, whatever changed in them.
**Means:** `demos::parse_map_io` turns brush models by `angles` (docs/re/demo_entity_rules.md);
`scripts/meetings_base.ps1` rewrote the 48 coop chambers' meetings files: 11 airlocks (Flings'
`airlock_2` among them), 27 start boxes and every exit lift (most by 2 to 4 units, Turret Ninja's
and Wall Repulsion's by 36) moved. The boards' demo split rules on trigger boxes read the same
boxes, so they are judged on the right ones too.

### 2026-12-19 · maintainer · A load delay like SAR's, for Bridge Testing runs
**Decision:** the client gets SourceAutoRecord's `sar_load_delay`: a wait in milliseconds at the
end of every load, which coop runners use in runs to set where Bridge Testing's ball cycle is
when they start. SAR is the reference for what it does; none of its code is used.
**Means:** #1460. The `load_delay` feature row (appended; 0 to 5000 ms, default 0) is a Load
delay row in Settings > Performance > Loading, and the SAR import sets it from `sar_load_delay`.
Run status `allowed`: p2sr/rules' `commands.csv` lists `sar_load_delay` as Functional with any
value. The wait runs in the client's `map_loaded` listener, which REA shows sits inside the
engine's end of the load (`CClientState::SetSignonState` state 6), so no new hook or signature
was added; values by place apply first, so a delay for one map works. The row is unavailable
when the bridge has no `map_loaded`. 5000 ms is the agent's cap, under the 5 s after which
Windows marks a window as not responding.

### 2026-12-19 · maintainer · Modpack hashes are BLAKE3, without a format change
**Decision:** modpack file and manifest hashes switch from SHA-256 to BLAKE3 (#1454) with no
backward compatibility, since the client is still in pre-release. Choice the agent made: the demo
stamp's `format_version` stays 1 and records `0x29`/`0x2A` keep their layout, so a beta demo's
SHA-256 manifest digest simply reads as a BLAKE3 one that matches no current manifest.
**Means:** manifests, approved list entries, the scan cache and the demo records carry BLAKE3;
`docs/verification.md` and `docs/re/modpacks.md` say so.

### 2026-12-19 · maintainer · One colour picker for every colour row
**Decision:** Every colour setting is picked the same way, through one shared theme component: a
swatch on the row opens a popover with a saturation and value square, a hue strip and, where the
colour has an opacity, an alpha strip, plus the hex field and R, G, B (and A) number fields, all
kept in step live. Typing a colour by hex stays possible and text that isn't a colour is refused
without a fuss. A few preset swatches sit under the fields. Stored values keep their format, so no
setting needs migrating.
**Means:** #1416: `util/colour.h` (hex, RGB and HSV conversions), `ui/elements/colour_picker.h` and the
`p2sr-colour-picker` template, which `settings_row.rml` uses for every text setting whose default
is a hex colour, so rows added later pick it up with nothing to do. A `#RRGGBB` colour that has
an alpha all the same says so through `SettingsModel::set_colour_alpha`: in two more digits,
written only while it isn't solid (the crosshair's three colours, #1415), or in a whole-number
setting of its own. `crosshair::parse_colour` reads through `util/colour.h`, so the short `#RGB`
works there too. The theme README notes that only the two-colour gradients draw with our renderer.
The wiki's Settings page describes the picker.

### 2026-12-19 · maintainer · Crosshair sizes take fractions of a pixel
**Decision:** Every size the custom crosshair and the portal indicator draw (arm length, gap,
thickness, outline, and the indicator's lengths) is a decimal, so a player can set a thickness of
0.5 or an arm of 2.5. Fractions are drawn smoothly, the part of a pixel covered giving that much of
the colour, not snapped to whole pixels. Saved whole numbers keep their exact look.
**Means:** #1415: the size rows are decimals stepping by 0.5 (length, gap) and 0.25 (thickness,
outline); WorldDraw's screen rects cover pixels in part (`cover_spans`), and the Settings preview
does the same. A saved integer reads as the same decimal, so no value needs migrating.

### 2026-12-19 · maintainer · One compact Crosshair section, with a size mode and a scaling filter
**Decision:** The crosshair and portal indicator settings were too many and scattered. They become
one compact section in four groups (Shape, Size, Colour, Portal indicator) with the live preview
on its heading, and rows that only qualified another row are folded into it: the centre dot and
the picture into the crosshair style, the opacity into the colour, hiding the indicator and its
picture set into the indicator's style. Two new choices: a size mode, Pixels (exact pixels, the
default, so every saved setup looks the same) or Scale with resolution (pixels on a window as
high as crosshair_scale's row, 1080 while it is 0); and a scaling filter, Smooth (the current
look, the default) or Point (whole pixels for the shapes, nearest pixel for pictures and picture
sets). No disclosure is needed: the set is small enough to show in full. Colours stay the shared
colour row, with no custom colour inputs, so the shared colour picker applies to them.
**Means:** #1415: the old settings are kept hidden and folded into the new ones once at start
(`hud/crosshair_migration.h`, values by place included, a player who had crosshair_scale set
moving to Scale with resolution, as that row scaled the custom crosshair before, its scaled sizes
now smooth where they were rounded, which Point keeps); the Run mode lock
(#1394) still covers the whole section; demos record the new setting names; settings_layout's row
groups give the section its subheadings. The wiki's Settings page lists the new rows.

### 2026-12-19 · maintainer · Everything the crosshair feature draws is per view
**Decision:** In split screen (Solo Co-op) every part of the custom crosshair is per view: the
crosshair, the portal indicator's shapes, the crosshair picture and the indicator's picture sets.
Each view draws its own, centred in that view and from that view's own robot. Both views share one
settings set (the client has no per-player settings). Single player and online coop look exactly
as before, and the per-frame path stays free of allocation and locks, with no extra cost outside
split screen.
**Means:** #1412 follow-up to #1399: the pictures get a row set per view on the screen, placed
from that view's centre (`EngineBridge::split_view_centre`, recorded where each view is projected);
the crosshair's shapes are kept to each slot's view; whether the game draws the crosshair is each
slot's own HUD answer (`EngineBridge::crosshair_drawn( slot, … )`). Sizes stay crosshair_scale's
window height in both views, the same pixels as the stock crosshair, whose HUD is sized per view
but draws at fixed pixels. docs/re/crosshair.md, docs/re/world_overlay.md and the wiki's Settings
page say so; this replaces the #1399 entry's note that picture sets show the controlled robot's gun.

### 2026-12-19 · maintainer · Panels' settings rows match the Settings pages
**Decision:** A floating panel that lists settings (the HUD layout editor's element options) uses
the same row metrics as the Settings pages instead of its own denser ones, and the shared toggle
must draw with smooth edges at every interface scale.
**Means:** #1404 added the theme's option row (`.panel-option`, `.panel-option-label`, `.panel-option-heading`,
`.panel-option-number`: rows of at least 44dp with a faint line under each, 14dp labels, 16dp from label
to control, 20dp over a group's heading), moved the stepper into the theme, widened the editor's
options panel to 384dp so a three-way choice fits beside its label, and drew the toggle from
tinted soft-edged pictures (`theme/shapes/`) instead of a rounded background. `theme/README.md`
lists them.

### 2026-12-19 · maintainer · A savestate or bookmark load keeps the keys held now
**Decision:** When a savestate or a bookmark is loaded, the keys the player holds at that moment
stay held, so movement carries on from the loaded state. Whatever was held when it was saved is
not brought back. Practice only, like both tools; Run mode is unchanged.
**Means:** #1402. A savestate load keeps the input system's held-button bits, the engine's key
table flags and the client's kbutton_t as they were before the load (`engine/bridge/held_input.cpp`,
docs/re/savestates.md "Held keys"); where they aren't found (Linux until #1408) it lets go of
every key as #801 did. A bookmark stores no key state, so held keys already carried through its
teleport; the game test now checks both.

### 2026-12-19 · maintainer · Position HUD: origin or eye, origin by default
**Decision:** The Position HUD element can show either the player's origin (their feet) or their
eye position; the origin stays the default.
**Means:** #1405 gives the element a "Point" choice (Origin (feet) / Eye), stored per HUD layout
like its other options. The eye is the origin plus the player's view offset, read through
`EngineBridge::player_view_offset` only while the element shows and points at the eye, for the
same player the HUD shows (docs/re/view_offset.md). The wiki's HUD page lists the row.

### 2026-12-19 · maintainer · In split screen each robot's view shows its own portal indicator
**Decision:** In Solo Co-op, and any split screen, each robot's view draws the portal indicator
from that robot's own portal gun, not from the robot the keyboard controls. The maintainer asked
for it on #1399 and left the details to the agent.
**Means:** #1399: the indicator's shapes are built per split-screen slot and kept to that slot's
view (`WorldDraw::set_slot`, from the engine's active slot while a view draws); the crosshair is
the same in both. Picture sets, drawn once in the screen's centre, show the controlled robot's
gun, as before. docs/re/world_overlay.md and docs/re/crosshair.md, and the wiki's Settings page,
say so.

### 2026-12-19 · maintainer · Leaving a demo asks first, and the demo pauses meanwhile
**Decision:** Escape during demo playback no longer stops the demo at once: it asks whether to
leave, through a confirmation in the client's own look, so a stray press doesn't lose the place
in the demo. Cancelling goes on exactly where playback was, so the demo holds still while the
question is open; the maintainer left that choice to the agent, which picked pausing.
**Means:** #1401: Escape and the playback bar's Stop open "Leave the demo?" over the demo (it
fades in and out and dims the demo; it shows even with the bar or the whole demo UI hidden).
Leave (Enter or a click) stops the demo; Keep watching (Escape or a click) closes it and plays
on from the same tick, or stays paused if the player had paused. A demo the question paused is
unpaused as it stops, so the next one doesn't start paused. Other playback keys wait for the
answer. `p2sr_playback stop` still stops at once for scripts; `p2sr_playback esc|enter` press
those keys. Keyboard and mouse only, as for every screen (no controller support). The wiki's
demo page says so.

### 2026-12-19 · maintainer · A key held into a screen does nothing there until pressed again
**Decision:** A screen's key actions act only on a press that began while that screen showed. A
key already down when a screen opens (W held from a chamber's end into the CM finish screen, whose
W watches the demo; Enter that opens the next screen) is ignored by it until let go. This is done
once, in the shared UI input layer, for every screen. The game's own key state is untouched: a
+forward held through the escape menu, its Restart and the load still drives the player from the
first frame.
**Means:** #1400 adds `src/ui/stale_keys.h`: `UiBackend::push_input` notes every key, every
screen opening marks the keys held then as stale, and while a screen is open a stale key's
repeats and the text they type are dropped (they never reached the game while a screen was open
anyway); a release or a lost focus clears it. `p2sr_test_key` gains `down` and `up`, and the
`ui_sandbox` timeline's `key` step takes them too, for `tests/game/held_keys_restart.cfg` and the
sandbox check.

### 2026-12-18 · maintainer · Viewsnaps: what a client may do with the mouse
**Decision:** Anything the client does to raw mouse counts must behave exactly like a change of
the mouse's DPI, where a different DPI on X and on Y counts too, since some mice offer it.
Everything else a feature does to the mouse must be something the stock game and a cfg could do.
**Means:** #1396 measured viewsnaps against this (docs/viewsnaps-audit.md) and reworked them: the
count divider is a coarser sensor per axis (whole raw counts a game count, bins with the hand in
the middle of one at arming, so the same hand movement gives the same counts however the reads
split it); nothing takes counts away any more (the zero-count lock is gone); pitch uses 0.022,
which the game holds `m_pitch` to without `sv_cheats`; pitch held is sensitivity 0.0001;
mini-snaps follow srconfigs' algorithm with its size; `m_rawinput` is saved and put back like
the other values instead of being forced on; the small angle decay patch checks the player SAR
checks. docs/viewsnaps-plan.md and docs/verification.md say so.

### 2026-12-18 · maintainer · Viewsnaps: arming at a challenge mode load is a row, on by default
**Decision:** Arming the first snap at a challenge mode load stays, at the map load itself as
#1382 made it, but the player can switch it off.
**Means:** #1396 adds Arm at a challenge mode load to Settings › Viewsnaps (and the Session
rows), on by default. Off, no load arms anything and the player arms with the bind.

### 2026-12-18 · maintainer · Viewsnaps: a restart or reset puts the mouse back in every mode
**Decision:** The restore at a restart or a timer reset (#1358) stays as it is, in every mode.
**Means:** No change in #1396.

### 2026-12-18 · maintainer · Viewsnaps: the per-axis auto divider stays on by default
**Decision:** The Auto count divider, a divider of its own on each axis, stays and stays on by
default: a mouse with its own X and Y DPI does the same.
**Means:** No change in #1396 beyond holding it to the DPI rule above.

### 2026-12-18 · maintainer · Viewsnaps put back the exact sensitivity and land the same way every time
**Decision:** A snap must hand back the player's sensitivity exactly as they had it (0.76 stays
0.76, never a float printed with 9 digits), on every path that disarms. And a snap of a given
angle needs a fixed physical mouse distance at the player's sensitivity, as in srconfigs'
model: the same hand movement must give the same angle however the mouse's counts arrive.
**Means:** #1396: the saved values are the cvars' own text, set back verbatim (Reset mouse, a
restart or reset run, the CM restart, quitting, a crash while armed). The count divider counts
from the hand's position since it was set (see "what a client may do with the mouse" above)
instead of carrying a remainder per read. Detecting a landed snap stays out.
docs/viewsnaps-plan.md says so.

### 2026-12-18 · maintainer · Angle decay rows, viewsnaps and the snap hint on by default
**Decision:** The minor and small angle decay rows are allowed in runs, as SAR's patches are, and
their help must not say otherwise. The angle decay rows, Viewsnaps and Show the snap hint are all
on by default. A player who never changed them gets them on; a player who turned one off keeps
it off. This replaces the hint's default in "Snap hint off by default; a reset puts the mouse
back" (#1358).
**Means:** #1396: `no_minor_angle_decay`, `no_small_angle_decay` and `viewsnaps` default to 1 in
the feature table (all still `allowed`) and `viewsnap_hint` to 1; the angle decay help drops "Not
yet approved for runs". The settings files keep only values that differ from the default, so an
"off" chosen before this change, which was the default then, was never written and can't be told
apart from untouched: those rows come on too, and turning one off from now on is kept. With
Viewsnaps on, a challenge mode load arms a route's first snap (Crazy Box's included) for every
player who hasn't turned Viewsnaps or Arm at a challenge mode load off.
tests/game/angle_decay.cfg turns both rows off for its baseline. docs/viewsnaps-plan.md and the
wiki's Viewsnaps and Settings pages say so.

### 2026-12-18 · maintainer · A carried frame waits for 1 ms of new time
**Decision:** The speedrun moderators found that at `fps_max 999` in Run mode, with the frame
limiter on and frametime_uncap off, game time ran about a quarter of a second a minute ahead:
the limiter let time carried from the last frame start the next one before 1 ms of new time
had passed, and the engine counts any shorter frame as 1 ms. The maintainer asked for the
limiter to wait for the missing time before it accepts the frame, not to round the frame time
up (that keeps the error), and for the limiter and frametime_uncap to stay separate settings.
**Means:** #1377: while a frame carries time into the next, the fps_max check holds that frame
until the engine's minimum (1 ms, or the interval above 1000 fps) of new time has passed, with
either uncap setting, after an fps_max change and with the limiter just switched off. Where
the check's hook isn't available nothing is carried. `tests/game/timescale_999.cfg` measures
it; docs/performance.md says so.

### 2026-12-18 · maintainer · A coop partner leaving returns the player to the coop lobby
**Decision:** In online coop, when the partner leaves or the connection to them is lost, the
player goes back to the client's coop lobby instead of the main menu, with the host's lobby still
hosting so they can invite someone again. A player who chose to leave, and a guest whose host
quit, still go to the main menu. If the client can't tell why the map ended, it keeps the old
behaviour and `p2sr_status` says why. The move from the game to the lobby fades like any screen.
**Means:** #1383: `frontend/match_lobby` reads the engine's `OnEngineDisconnectReason` match
event (docs/re/coop_lobby.md), `features/coop/partner_return` decides where the player goes
(unit tested), and the coop lobby screen opens over the main menu, leaving any session the game
kept and hosting the same chamber or run again. The wiki's Coop page says so.

### 2026-12-18 · maintainer · The crosshair stays fixed for a whole Run mode attempt
**Decision:** The speedrun moderators found that a By place value could still change the
crosshair between the maps of one full-game attempt, because #1012's lock ended at every level
end. The maintainer asked for the crosshair and portal indicator settings to stay as they were
for the whole Run mode attempt, map changes included: no By place value comes in and none is
taken back, and players can change them again once the attempt is over.
**Means:** #1375: while the Run mode timer runs, a level end keeps the Crosshair section locked
(note "Locked for the Run mode attempt: change it once the attempt ends") and its rows keep the
place they had (`FeatureSettings::hold_section_places`), so the next map's values by place don't
apply and the demos record what is held. The timer's reset or finish lets go at the menu at once,
or at the next map change when it ends in a map (#1012's map lock still holds there). Outside an
attempt and in Practice mode nothing changed. Wiki: Settings.

### 2026-12-18 · maintainer · A run's demos are recorded through its loads
**Decision:** For approval of fullgame and chapter runs (moderator feedback, #1380), a run's
recording must go on through every ordinary load in single player and coop, as with
SourceAutoRecord's `sar_autorecord 1`: one numbered file per map is fine, but no tick between two
maps may go unrecorded. The client relies on the engine's own recorder for this, which already
goes on through a level change, instead of stopping at the level's end and asking for a new
recording once the next map has loaded.
**Means:** #1380: `Demos` no longer stops a run's recording at `level_end` or a reload; it files
each map's file into the run's folder when the engine closes it at the next level's sign-on
(`DemoRecorder::set_closed_listener`, after the stamps queued its signature). Only the run's
finish or reset, a disconnect, or the game's own stop ends the chain; challenge mode attempts
still stop at their level's end. The engine writes a negative tick count into the header of a
file a level change closed, so tick counts come from the last packet
(`tests/game/fullgame_demos.ps1`). docs/re/engine_events.md, "The recorder's files".

### 2026-12-18 · maintainer · A reset counts once, when the timer ends the attempt
**Decision:** Each real reset counts exactly once in single player, coop (host and guest) and
Solo Co-op. A reset is the end of an unfinished challenge mode attempt: a restart, a death's
reload in single player, or leaving the chamber. A coop robot's death and respawn, a level
transition after a finish and the duplicate game events a coop guest sees (its own and the
host's) are not resets.
**Means:** #1384: the session attempt stats (attempt HUD, CM browser) count from the timer's
own `timer_finish` / `timer_reset`, the one place an attempt ends, instead of re-deriving the
end from the raw `cm_timer_*`, `restart` and `level_end` events. The game's CM count going
back to zero within a level (seen in Solo Co-op a few ticks into every load) is the same
attempt counted again, not a reset: the bridge sends a `cm_timer_start` without a stop and the
timer re-bases the attempt. A player's reset always reloads the level, where the attempt still
stops. `p2sr_status` prints the session counts; `tests/game/coop_reset_count.cfg` checks Solo
Co-op.

### 2026-12-18 · maintainer · Coop invites only from friends, only for Portal 2
**Decision:** Players saw coop invite cards from strangers. The client must list an invite only
when it is a Portal 2 invite to a Steam lobby from someone on the player's friends list; Steam
hands the game every lobby invite, other games' too (for example CS2 invites sent by bots).
Anything else is dropped without telling the player, noted only as a console detail line.
**Means:** #1385: `MatchLobby` checks the `LobbyInvite_t` game ID (app 620), that the lobby ID
is a lobby's, and the sender's Steam friend relationship before an invite card can show.
Unit tests cover another game's invite, a stranger's and a friend's.

### 2026-12-18 · maintainer · Swap host shows greyed with its reason instead of vanishing
**Decision:** Players reported the pause menu's Swap host missing. The maintainer asked for every
player who should see it to see it. Nothing in the swap's conditions changed since #819; the
entry was hidden outright whenever any of a dozen conditions failed (the partner's client not
known yet, the partner still loading, the Coop link row off, a session outside the game's own
lobby, an older partner client), so a player couldn't tell it existed or why it was gone.
**Means:** #1379: in online coop the entry now always shows, greyed with an **Unavailable** tag
and its reason as the note while it can't act; it stays hidden only outside online coop, in
splitscreen and with a stock partner, where a swap never can be. The host's partner detection
counts only the reads that didn't say P2SR since the last that did toward #1035's cap, so a
P2SR guest whose setting fails to read once is read again instead of staying stock for the
level. The wiki's Coop page says so.

### 2026-12-18 · maintainer · Automated tests never interrupt the user
**Decision:** Test games, benchmarks and `ui_sandbox` captures must never show a window on the
user's desktop, take the focus, or read or move their mouse or keyboard, so the user can keep
working while agents test. This is a hard rule, enforced by the tools rather than left to care,
and the client itself never reads or acts on input while its window isn't in the foreground,
in tests or in normal play.
**Means:** #1387: on Windows every test game now runs on a desktop of its own that is never
switched to (it was an opt-in `-OwnDesktop`); `-SameDesktop` keeps the old hidden, focus-blocked
start for exclusive fullscreen and unfocused-game checks, and that start fails closed when the
focus block can't be applied. The launcher ends any test game that shows a window on the user's
desktop or takes their foreground, and the run fails with the reason. The raw mouse thread drops
reports while the game isn't in front. A hidden `ui_sandbox` window is a frameless, off-screen
tool window that can't be activated. AGENTS.md (Testing in the game) and docs/testing.md say so.

### 2026-12-18 · maintainer · In challenge mode a snap is fully active from the first input
**Decision:** When a challenge mode load arms its first viewsnap, the snap (its count divider and
its mouse values) is in place before the game uses any mouse input on the new map. No counts,
including those made during the load, reach the view undivided. Run mode and fail-closed rules
stay as they are, and the client still never detects a landed snap.
**Means:** #1378: viewsnaps arm at `map_loaded` (the client's level init) instead of the level
start, the bridge refreshes the challenge mode flag before that event, and the restart told at
the level start that follows leaves the snap armed. `p2sr_status` says at which raw mouse read
the divider was set; `tests/game/viewsnaps_first_input.ps1` checks it. docs/viewsnaps-plan.md
updated.

### 2026-12-18 · maintainer · Viewsnap base sets update online like the trigger base sets
**Decision:** The viewsnap base routes get the same handling as the trigger base sets: they are
installed into user data and, once a day unless the player turns it off, replaced by a newer
srconfigs commit converted by the client's own importer. Only the converted routes are kept,
never srconfigs itself, and the player's own routes are never touched. The online update code
is shared by both features rather than copied.
**Means:** #1369: `util/upstream.h` holds the GitHub latest-commit request, download, daily
interval, `update.json`, `upstream.json`, worker and folder swap, used by `triggers` (behaviour
unchanged) and the new `viewsnaps_base`. The client reads `<user data>/viewsnaps/base/`; the
shipped base set gains `upstream.json`; Settings › Viewsnaps gains **Update the community
viewsnap routes** (`viewsnaps_base_updates`, on by default). docs/viewsnaps-plan.md,
docs/triggers.md, THIRD_PARTY_NOTICES.md and the wiki's Viewsnaps page say so.

### 2026-12-18 · maintainer · Viewsnap route lists and the snap hint card
**Decision:** After testing viewsnaps, the maintainer asked for four fixes: the In use marker on
the Viewsnaps page has to mark the route a map really arms (and Use must pick the route pressed,
not another of the same name); a route listed under its map shows only its own name, such as its
variant; a map shows one display name, never that name joined with another; and the snap hint
sits by default in the bottom left corner, the same distance from the edges as the run status
chip, as a card like the attempt element's (title row for the snap, then a row per instruction),
fading and still costing nothing while unchanged, and still off by default.
**Means:** #1368: `used_pick` and `route_label` (routes.h), Use picks by the route's place in
its file, the page and Session settings label routes by `route_label` and maps by
`settings::map_label`; the HUD margins moved to `hud.h` and the hint card is
ui/screens/hud/viewsnap.rml. Wiki: Viewsnaps.

### 2026-12-18 · maintainer · Dropped demo messages at a level change are flagged
**Decision:** The maintainer approved the moderators' optional round 3 recommendation: when the
client's 32-message wait across a level change overflows, the next demo file records that it
did, how many messages were dropped and between which maps, as soon as it takes data. The
verifier decides what it means for the run.
**Means:** #1345: client message `0x2D` dropped; `demo_validator` prints the transition and
count with a note that the event history there may be incomplete, and `--report` /
`p2sr_demo_verify` show it. docs/verification.md.

### 2026-12-18 · maintainer · A save start's save goes into the demo
**Decision:** The maintainer approved the moderators' optional round 3 recommendation: a fullgame
run started from the Vault or Container Ride save records which start it was, the ticks it gives
the run and the BLAKE3 of the save file the client loads, so moderators can compare it with the
approved save.
**Means:** #1344: client message `0x2C` run save, at the run's start and at the start of each
later file of the run; the save is hashed on the demo stamps' worker when a map loads (and read
from that cache at the start); `demo_validator` prints a "run save" line and `--report` /
`p2sr_demo_verify` show it. docs/verification.md.

### 2026-12-18 · maintainer · Pause records say what the fullgame timer counted
**Decision:** The maintainer approved the moderators' round 3 request: each pause in the signed
demo data says whether the fullgame timer counted it and how many ticks it added, by the timer's
own count, beside how long the pause lasted, so the records add up to the run's total.
**Means:** #1341: `0x08` pause gets a trailing u32 of counted ticks (the change in the timer's
`wakeup_paused_ticks` across the pause; a reader still takes the old layout) and its timed byte
is set from it; `p2sr_demo_verify` sums them. docs/verification.md.

### 2026-12-18 · maintainer · A key's Action commands count through aliases (#1360)

- **Decision:** the maintainer approved #1360: a Run mode demo's key record counts the Action
  commands a bound alias runs, read from the game's alias list. Chosen here: aliases inside
  aliases are followed 8 deep (the game has no limit; a self-calling alias would never end), names
  match ignoring case, and where the list isn't found (Linux until #1365) the record stays as
  before and `p2sr_status` says why.
- **Means:** `src/engine/aliases.cpp`, `EngineBridge::alias_value`, `p2sr_debug_alias`,
  docs/re/console.md "Aliases".

### 2026-12-18 · maintainer · Demos record the values by place the client sets by itself (#1339)

- **Decision:** at the speedrun moderators' request, which the maintainer approved, every demo
  file lists the values by place holding at its start, set before the recording included, and
  each one the client starts or takes back by itself, with the setting, its value, the place and
  what made it; the verifier report names them apart from the player's own changes. The
  moderators' optional limits on what may change automatically aren't built here.
- **Means:** #1339: client message `0x31` (docs/verification.md), `FeatureSettings::set_context`
  returns the rows whose value by place changed and `acting( )` their value, `Client::place_stamp`,
  `DemoStamps::place_changed` and `stamps_sources_t::m_places`.

### 2026-12-18 · maintainer · A library the client can't hash stays in the demo, marked
**Decision:** The maintainer approved the speedrun moderators' round 3 request: a library the
client can't hash is still listed in the signed demo data by its file, with its hash marked
unavailable and the reason, and the validator reports the library check as incomplete with each
such file, apart from the signature. That alone doesn't fail a demo; the verifier decides.
**Means:** #1340: a zero BLAKE3 in a record or summary entry means unavailable, and a new
`0x2B` client message (format version 1, as other added types) gives its reason;
`stamp::missing_hashes`, `demo_validator`, `p2sr_demo_verify` and the Demos screen's Plugins
row ("N without a hash") show it. docs/verification.md.

### 2026-12-18 · maintainer · A Run mode demo records which key ran which Action commands (#1342)

- **Decision:** at the speedrun moderators' request, which the maintainer approved, a Run mode
  demo records every key press and release whose bind ran an Action command, at its tick, with
  the key and the commands, counting what the game really sends (a `+` bind's release runs its
  other commands again) and the client's own extra releases. The verifier report flags each one
  that ran more than one; a flag is for the verifier and doesn't fail the format. The Action
  commands are the command list's Action rows plus the other movement and view buttons the rules'
  definition covers (`+jump`, `+moveup`, `+speed`, `+walk`); Remote View, zoom and the gesture
  menu's press aren't. No warning in Settings yet; an alias's commands count since #1360.
- **Means:** #1342: client message `0x30` (docs/verification.md), `run_mode::action_commands`,
  `game_options::key_commands`, `KeyReleases` passes presses too, `stamp::input_flags` in
  `p2sr_demo_verify` and `demo_validator`.

### 2026-12-18 · maintainer · Coop resets clear the dialogue flags too

- **Decision:** the maintainer approved working on the speedrun moderators' request (#1343) that
  a coop run's progress reset be complete in both places it happens, the lobby's Reset progress
  and a coop run's Restart, including GLaDOS's dialogue flags and the DLC reveal, and left the
  details to the agent.
- **Means:** both paths run one reset on the host's server: the two game commands, then the five
  server global states set to 0 through a new engine call (`EngineBridge::set_server_global`,
  Windows signatures in `docs/re/coop.md`, "Coop dialogue flags"; Linux in #1356). Restart
  keeps its session: the research shows the session's calibration copy only picks the map a
  menu start loads, and Restart names its map; the lobby keeps its fresh session. Wiki: Coop.

### 2026-12-18 · maintainer · Snap hint off by default; a reset puts the mouse back

**Replaced in part:** the hint's default is on again since "Angle decay rows, viewsnaps and the
snap hint on by default" (#1396); the reset part still holds.

- **Decision:** the "Show the snap hint" row is off by default; a player who changed it keeps
  their value. When the player restarts the map or the run is reset (the level restart, auto
  restart, the CM restart, loading the run's start), an armed snap is disarmed and the player's
  own sensitivity, `m_yaw`, `m_customaccel` and count divider come back right away, as Reset
  mouse does.
- **Means:** `viewsnap_hint` defaults to 0; viewsnaps listen to the `restart` and `timer_reset`
  events (no new hook). A challenge mode restart still arms its first snap at the level start
  that follows.

### 2026-12-18 · maintainer · Viewsnaps and the settings files rework merge to main

- **Decision:** both feature branches go to main, `viewsnaps` first, then `settings-format`,
  each after a full Windows and Linux CI run.
- **Means:** viewsnaps follow the Client's saving (its own `save()` calls are gone) and keep
  `viewsnaps.saved`, `viewsnaps.picks`, the old `viewsnaps.routes` and the retired route choice
  values in `state.ini` (settings plan task 6). The `viewsnaps` and `settings-format` branches
  are deleted after the merges.

### 2026-12-18 · maintainer · The Client owns saving the settings

- **Decision:** features no longer save the settings themselves; a change only marks the
  settings as changed and the Client writes them at fixed points. Lines a settings file couldn't
  read are reported, not just skipped. A mod's old value by place survives until the mod is back,
  and the game-test scripts keep no list of state values.
- **Means:** plan task 5 (#1351): the Client calls `Config::save` from a once-a-second frame
  tick (only when something changed), at each map load, before it quits the game and at shutdown;
  the ~40 feature calls are gone. A screen closing is covered by the tick instead of its own save
  point. `Config` gains `skipped_count` / `skipped` (appended, `docs/contracts.md`); each skipped
  line (file, line, why, the `.bad-` copy) goes to the log and `p2sr_status`. `settings.by_place`
  and `settings.only_in` stay registered as state, so a mod row's leftover waits across starts;
  empty, they're in no file. `Write-TestSettings` writes every line to `settings.ini` and lets
  the client move state values to `state.ini` itself.

### 2026-12-18 · maintainer · HUD layouts move to hud_layouts.json

- **Decision:** the per-mode HUD layouts and their names are kept in their own JSON file in the
  user data folder instead of in the settings, holding only what differs from the defaults (plan
  task 4c, #1330).
- **Means:** `<user data>/hud_layouts.json` (version 1) lists per mode its name and the elements
  that differ from their defaults, with only the fields that differ. It is written by the HUD
  editor's Done and Cancel and when older values move in. At the first start without the file,
  `hud.<mode>.<element>`, `hud_name.<mode>`, `hud_inputs_hold` and the single-layout
  `hud_<id>_*` values move into it once and go back to their defaults; after that none of them
  is registered, so they leave the settings files. `docs/plan.md` section 2 lists the file.

### 2026-12-18 · maintainer · Game tests write settings.ini and state.ini

- **Decision:** the hidden game-test setup writes a run's settings in the current format
  (`settings.ini` version 3, state-marked values in `state.ini`) instead of `config.ini`, and
  replaces what a reused test folder held, so the run's settings always take effect.
- **Means:** #1333: `scripts/lib/test_settings.ps1` (`Write-TestSettings`), used by
  `Initialize-TestConfig` and the `tests/game` scripts; a `config.ini` newer than
  `settings.ini` is still taken once and then deleted.

### 2026-12-18 · maintainer · The old key settings leave the files

- **Decision:** the 13 old `*_key` settings are read only for their one move to game binds;
  afterwards they are reset to their defaults and later starts no longer register them.
- **Means:** plan task 4d (#1331): a state value `game_options.old_keys_moved` in `state.ini`
  records that the move is done (a first start still binds R, F7 and F8 as before); the old
  values never reach `settings.ini` or `state.ini`.

### 2026-12-18 · maintainer · The update check's files live in cache/

- **Decision:** `update_check.json` and `update_releases.json` are a cache and move from the
  user data folder's root into `<user data>/cache/`. Files found in the old place are moved
  there once, at the next check; a stale copy left in the root later is deleted.
- **Means:** plan task 4e (#1332); `docs/plan.md` section 2 and `docs/releasing.md` name the
  new place.

### 2026-12-18 · maintainer · Custom actions live in custom_actions.json

- **Decision:** the player's custom actions are kept in `<user data>/custom_actions.json`
  (version 1, pretty-printed) instead of the hidden `custom_actions.list` setting. A list the
  setting still holds moves to the file once, on install, and the setting is reset.
- **Means:** plan task 4b (#1329); `docs/plan.md` section 2 lists the file.

### 2026-12-18 · maintainer · Values by place live beside the setting

- **Decision:** a Settings row's values by place are stored as the setting's own variants and
  written as `name @ <place> = value` lines under it, instead of one packed text setting.
- **Means:** `settings.by_place` and `settings.only_in` from an older file move once into the
  rows' variants as the rows are added, then are no longer registered (#1328); `Config`
  listeners hear about a changed list of values by place.

### 2026-12-18 · maintainer · The settings file plan is approved, contract change included

- **Decision:** the settings file plan is accepted as written and building starts, including
  the `core/config.h` additions it lists (a store mark per setting, values by place, the file
  order hook).
- **Means:** issues for plan tasks 1, 2a, 2b and 3 are opened against the `settings-format`
  branch (#1318 is the contract change); feature PRs into `settings-format` merge on passing
  local Windows checks, and CI runs on the final `settings-format` to `main` PR.

### 2026-12-18 · maintainer · Settings files get a clean, readable format

- **Decision:** the way settings are saved is to be reworked so the files a player might open
  are tidy and easy to read; it is planned first, on its own branch, before any code changes.
- **Means:** `docs/settings-format-plan.md` on the `settings-format` branch: `settings.ini`
  grouped by Settings page with only changed values and a comment per line, a separate
  `state.ini` for what menus remember, JSON files for custom actions and HUD layouts, a one-time
  automatic migration from `config.ini` with a backup, and the task breakdown. No issues are
  opened until the maintainer agrees with the plan.

### 2026-12-18 · maintainer · Viewsnap axis lock, no per-snap divider, route choices from data (#1326)

- **Decision:** mini-snaps need srconfigs' one-axis lock (only one axis turns while armed), and
  the snap model is reworked around it: a step is a snap or a mini-snap (srconfigs' turn and set
  sensitivity steps stay as shown-only kinds) plus an axis lock (both, yaw only, pitch only)
  that either kind takes. A snap can no longer carry its own count divider; snaps always use the
  Auto count divider or the Count divider row. The hard-coded Crazy Box and Secret Panel route
  settings and their fixed choice lists go: which route a map arms comes only from the route
  data, through the per-map picks.
- **Means:** `snap_kind_t` is snap, turn, fixed, mini with `axis_lock_t`; route files move to
  version 3 (older player files rewritten once: pitch_only and yaw_only become a locked snap, the
  step divider is dropped); the converter locks an axis a srconfigs snap doesn't turn and the base
  set is regenerated; the HUD hint names the locked axis; the editor's snap row gets a lock
  segmented choice and loses its Divider field. The route rows' choice ids are the pick keys, the
  SAR import maps `viewsnap_crazy_box` and `viewsnap_secret_panel` onto those rows, and values the
  old settings kept move into `viewsnaps.picks` once. With no pick, the first route in a map's
  file arms (Secret Panel: pancake, as srconfigs' own default).

### 2026-12-18 · maintainer · Viewsnap route editor opens from Practice tools; own Viewsnaps page in Settings (#1325)

- **Decision:** the viewsnap route editor is offered the way the trigger editor is: an Edit
  viewsnaps button on a Session settings heading in Practice, and a bind on Controls. The other
  entry points from #1300 go (the button on the Run heading and the one next to Edit triggers in
  Practice). Viewsnaps get a Settings page of their own, laid out like the Triggers page: the
  viewsnap rows first (Viewsnaps on, Auto count divider, Count divider, Show the snap hint), then
  every map's routes in two sub-sections, the player's own and the base routes. Use picks the
  route a map arms (the same per-map picks the editor writes); Edit opens the editor on the map
  loaded now; Revert to base deletes only the player's file, after a second press. The
  per-map route choice rows leave Settings and stay on Session settings for the map loaded.
  Count divider sits right under Auto count divider and shows only while that is off, in
  Settings as in Session settings.
- **Means:** `viewsnaps::ViewsnapsPage` (`screens/viewsnaps/page.rml`) joins Settings' navigation
  and search; a "Viewsnaps" layout page replaces the Viewsnaps section under Timer & splits;
  `Viewsnaps` gained `pick_map` and `reset_to_base( map )` for the page. Settings rows under a
  switch (`m_follows`) now hide with it on the list pages too (Auto-restart margin as well).
  The Practice screen's Edit viewsnaps button and its start-then-open plumbing are gone. The
  wiki's Viewsnaps, Settings and Practice-mode pages match.

### 2026-12-18 · maintainer · Viewsnap routes are per-map sets like trigger sets (#1315)

- **Decision:** the viewsnap route editor works on the map loaded now only, with no list of other
  maps' routes. A map's routes follow the trigger editor's model: the base file is used until the
  player has their own file for the map, which then replaces it entirely; editing makes the
  player's own copy (no separate Copy to edit), Reset to base deletes their file, and Share
  exports and imports a map's routes. Picking which route a map arms is not editing, so that
  choice leaves the panel and lives on Settings, reading the same per-map store. The panel's
  layout must keep every element inside its box.
- **Means:** `Viewsnaps` keeps base and player sets per map (`map_set`, `save_set`,
  `reset_to_base`, `origin`), route files move to version 2 with a one-time fold-in of the base
  routes for older player files, the panel lost its route choice and Copy to edit and gained
  Reset to base and Share (`share::kind_t::viewsnap_routes`). docs/viewsnaps-plan.md and the
  wiki's Viewsnaps page match.

### 2026-12-18 · maintainer · Viewsnaps work like srconfigs: no landing detection (#1314)

- **Decision:** viewsnaps must work exactly like srconfigs, so the client never detects that a snap
  landed: that would be an aim assist. There is no "Snap 1 landed" message, no automatic arming of
  the next snap and no per-axis bar toward the snap (it would reveal the distance to the target).
  Arming sets the sensitivity, m_yaw and dividers; the player moves and presses Arm next snap,
  Previous snap or Reset mouse themselves. The hint keeps its static text only: the snap, its
  direction, a mini-snap's "keep moving" and the mouse smoothing or zoom line. Nothing runs per
  frame while a snap is armed. This replaces the landing, auto-advance and progress-bar part of the
  #1309 entry below.
- **Means:** `viewsnaps.cpp`, `viewsnap_hud.*`, `hud/viewsnap.rml` (the bars, landing line, frame
  listener and `snap_progress.h` removed), `CountDivider`'s given counts removed, `client_run.cpp`.
  The wiki's Viewsnaps page and `docs/viewsnaps-plan.md` say so.
- **Also decided (maintainer, same day):** the "Arm the first snap at a load" row is gone: with
  Viewsnaps on, a challenge mode load always arms the route's first snap (the rules allow
  automatic changes at a load there) and no other load arms anything; the old setting is dropped
  and the SAR import maps `viewsnap_enable_on_load` to nothing, with a skip reason. The viewsnap
  rows (Viewsnaps, Auto count divider, Count divider, Show the snap hint) are on the main
  Settings screen's Timer & splits page as well as Session settings: the same settings, never
  copies. The viewsnap binds live on Controls only, so their Session rows and the raised row
  button limit are removed. Choosing a map's route is a setting: one choice row per map with
  more than one route (route names as the choices), in Settings and, for the map loaded only,
  in Session settings; it reads and writes the per-map pick store. srconfigs' Crazy Box and
  Secret Panel choices stay as hidden defaults that SAR import sets.
- **Means (rows):** `viewsnaps.cpp` (`add_route_rows`, `set_pick`), `session_rows.*` (shared
  viewsnap rows, `route_rows_name`, `hidden_row`, `session_where_t::m_map`), `settings_model.cpp`,
  `settings_layout.cpp`, `sar_tables.h`, `sar_plan.cpp`.

### 2026-12-18 · maintainer · Viewsnap hint progress and Session rows (#1309)

- **Decision:** Auto count divider is on by default, and the fixed Count divider row shows only
  while it is off. (The bind rows this entry added to Session settings were dropped by #1314:
  the binds are on Controls only.) Turning
  Viewsnaps on with raw input off turns raw input on and says so in a toast, instead of arming
  refusing later. Mouse smoothing and zoom are named in one short line on the HUD hint, not in
  toasts. The hint reads "Snap 1 of 2 · 1 up 1 right".
- **Means:** `viewsnaps.cpp` (rows, raw input, notes),
  `viewsnap_hud.*`, `hud/viewsnap.rml`, `session_rows.h` (`m_off` for a row
  shown while its switch is off). The wiki's Viewsnaps
  and Settings pages say so.

### 2026-12-18 · maintainer · Viewsnap routes stored like trigger sets; mini-snaps (#1306)

- **Decision:** viewsnap routes use the trigger sets' storage: a shipped base set of
  `<map>.viewsnaps.json` files and the player's own per-map files in user data, which are also
  how a route is shared. srconfigs isn't shipped for this: its routes were converted once into
  our format with credit (it is Unlicense), and a converter stays so the base set can be
  regenerated. A mini-snap kind joins the snap kinds, like srconfigs' minisnap: at most
  sensitivity 20 per count with the hand at the player's own speed, so they keep moving while
  it brings them to the angle for the next snap. Routes should just work out of the box,
  saved routes migrate silently, and the mini-snap hint says plainly what to do.
- **Means:** `third_party/srconfigs/` and the install and package steps for it are gone; the
  base set ships as `viewsnaps/base/`. Routes in the config move into
  `<user data>/viewsnaps/user/` at the next start. The SAR import may still read a player's own
  srconfigs. docs/viewsnaps-plan.md, THIRD_PARTY_NOTICES.md and the wiki's Viewsnaps page say so.
- **Also decided:** pull requests into the `viewsnaps` branch merge once the local Windows build,
  tests and format check pass, without waiting for CI; CI runs once on the final `viewsnaps` to
  `main` pull request.

### 2026-12-18 · maintainer · Viewsnap route editor: route choice, Try snap, recorded snap shown (#1310)

- **Decision:** on a map with several routes, the route editor panel shows them as a segmented
  choice, like the trigger editor's, and remembers the pick per map. The Crazy Box and Secret
  Panel route rows leave Session settings. Each snap has Try snap, which arms it at once to test
  it. A snap that Record snap adds is marked and scrolled into view, and the toast names its
  route. A map with no route shows one line with New route and Record snap, nothing else. The
  editor stays mouse-driven like the trigger editor, with no extra keyboard paths.
- **Means:** the picks are kept in the hidden `viewsnaps.picks` setting. srconfigs' choice
  settings stay hidden, as the default until a pick (the SAR import still sets them).
  `session_rows.h` loses the two rows. The wiki's Viewsnaps page says so.

### 2026-12-17 · maintainer · Viewsnap route editor is an in-game panel, in Run mode too (#1300)

- **Decision:** the viewsnap route editor is an in-game panel laid out like the trigger
  editor's, not a Settings page. Viewsnaps are a Run mode feature, so the panel and Record snap
  from this view work in Run mode as well as Practice: they only read the view and change no
  gameplay. A part that would change gameplay stays practice only.
- **Means:** the Settings page from #1298 is gone. The panel opens from Edit viewsnaps on
  Session settings' Run heading (by the viewsnap rows), Edit viewsnaps next to Edit triggers in
  Practice, and a Route editor bind
  on Controls (`p2sr_viewsnap edit`). Record's Run mode refusal is gone. The wiki's Viewsnaps page
  says so.

### 2026-12-17 · maintainer · Viewsnap options live in Session settings (#1303)

- **Decision:** the viewsnap rows (Viewsnaps on, Arm at load, Count divider, Auto count divider,
  Show the snap hint and the two route choices) sit in the Run section of the Session settings
  panel, saved like its other kept rows, and are no longer a section of the Practice page in
  Settings. Their keys stay on Controls. Viewsnaps are not a practice thing: the feature row goes
  from `pending_approval` to `allowed` (replacing the earlier pending_approval line), while arming
  automatically at a map load stays limited by the rules to challenge mode in Run mode. The angle
  decay rows (`no_minor_angle_decay`, `no_small_angle_decay`, SAR's minor and small patches, listed as allowed Functional commands on rules.portal2.sr) also go from `pending_approval` to `allowed`; the major patch stays unbuilt. The viewsnap HUD hint's default place is the bottom left of the
  screen, above the Inputs element's place; a player who moved it keeps their place.
- **Means:** `session_rows.h` lists the rows; the layout drops the Settings section; the feature
  table and preflight tests follow. The wiki's Settings and Viewsnaps pages say so.

### 2026-12-17 · maintainer · Auto count divider: per axis, only while armed (#1296)

- **Decision:** the Auto count divider no longer keeps a standing divider with a raised
  sensitivity. Ordinary mouse look is never divided and keeps the player's own sensitivity and
  `m_yaw`. Only while a snap is armed does it pick the divider, separately for x and y, so the
  snap fires after the same hand movement the player's own settings need to turn that angle
  (counts = angle / (own sensitivity × `m_yaw` or `m_pitch`), rounded, at least 1; an axis with no
  change stays 1:1). With the row off, the fixed Count divider works as before.
- **Means:** replaces the auto divider part of the "Viewsnaps on their own branch" entry below.
  The raw mouse read's divider takes a value per axis; the sensitivity compensation and its saved
  state are gone. `docs/viewsnaps-plan.md`, `docs/verification.md` and the wiki's Viewsnaps and
  Settings pages say so.

### 2026-12-17 · maintainer · Viewsnaps feature details (#1286)

- **Decision:** arming a viewsnap refuses, with the reason, when raw input is off, instead of
  switching it on; mouse filtering and zoom only get a warning. A map load arms the first snap in
  Run mode only in challenge mode. The viewsnaps row is `allowed` (#1303). A development command,
  `p2sr_viewsnap`, lets a hidden game test check the divider.
- **Means:** `m_rawinput` is no longer one of the values arming saves and sets (the plan's step 1
  listed it); the Controls page's Raw input row is where a player turns it on.

### 2026-12-17 · maintainer · Viewsnaps on their own branch, with an auto count divider

- **Decision:** viewsnaps (see `docs/viewsnaps-plan.md`) are built now, on a `viewsnaps` feature
  branch that all their PRs target; it merges into main only after the maintainer has tested it.
  A new Settings row, "Auto count divider", lets the client pick the count divider and scale the
  player's sensitivity-to-angle so mouse look feels the same per physical count as their own
  settings. It applies when the player turns it on or changes sensitivity, never at a map load,
  and turning it off restores their values; snaps use that divider without changing it. Defaults
  for the open questions: srconfigs' routes ship built in (vendored, Unlicense); the divider
  lands for Windows now, separately from Linux port #1165; arming only warns about `m_filter`
  and zoom and never forces them; the Linux part is filed `os:linux` and left to the Linux port
  owners.
- **Means:** issues V1-V8 target `viewsnaps`; the plan and the verifier questions (including
  whether a standing divider with compensated sensitivity equals `sar_dpi_scale` plus scaled
  sens) are updated.

### 2026-12-18 · maintainer · Run mode allows listed custom textures without modpack approval
**Decision:** The maintainer approved the speedrun moderators' follow-up to #1013 and #1110. In
Run mode a modpack loads when it is on the approved list (by file paths and hashes) or when every
file it supplies, loose or inside any of its VPKs, is a `.vtf` at an exact path on the rules'
allowed texture list (rules.portal2.sr/textures). One unlisted texture or any other file type
means the whole pack needs approval. Practice stays unrestricted. Switching to Run mode takes out
every other pack and reloads the level; while one is still mounted the run is not legal, the
attempt doesn't count and isn't submitted to the community CM boards. Demos keep recording the
mounted packs and their manifest hashes.
**Means:** #1338: the list is vendored as data in `allowed_textures.cpp` with its source page and
rules commit; `pack_info_t::m_unlisted` names a pack's first other file, `mount_t::m_run_allowed`
replaces `m_approved` and `m_physics`, and `run_mounts` keeps only allowed packs. The modpacks
reason is now not legal and counts (badge "Run · not legal", pre-run check "Modpack not allowed
in runs"); `setup_run_status` no longer takes the modpack. Replaces "Unapproved modpacks load in
Run mode as pending approval" (2026-12-12); a `.phy` still needs approval, as any non-texture
file. The rules' 50 MB cap and blocking the Steam leaderboard upload (optional in the issue) are
left out. `docs/re/modpacks.md`, `docs/verification.md` updated. Wiki: Mods-and-modpacks,
What-counts-as-a-legal-run.

### 2026-12-17 · maintainer · Menus remember the player's choices

- **Decision:** the menus keep what the player last picked between visits and restarts, so they
  open where the player left them.
- **Means:** the chamber panel reopens on the tab last shown (Your runs or Board), in the CM
  browser and the pause menu alike; the CM browser reopens on the chamber it last showed, played
  or not (Continue still offers the last one played); the Practice screen reopens on the map it
  last showed and keeps its start choice (alone or with a recorded partner) along with the
  Challenge mode switch and robot it already kept. Each is a hidden `client` setting saved when
  it changes or the screen closes, never per frame. New menus follow the same rule.

### 2026-12-17 · maintainer · One Your runs page in the chamber panel

- **Decision:** the chamber panel's Your runs, PB history and Stats tabs had room to spare each,
  so they become one Your runs page: the PB head, the last finished attempts, the attempt stats
  and the PB history, one under the other, and the panel body scrolls when they don't fit.
  Board stays its own tab.
- **Means:** `cm::panel_tab_t` is runs and board; keys 1 and 2 pick them (B still toggles the
  board), so the footer's "Panel tabs" hint goes. Applies to the CM browser and the pause menu's
  Select chamber.

### 2026-12-16 · maintainer · Values by place replace Only in and Load rules

- **Decision:** a Settings row's "Only in" and the Load rules page become one thing. Each row
  keeps its own value plus an ordered list of exceptions, each a place and the row's value
  there. A place is the "Only in" kinds (who plays, which colour, which kind of game), a set of
  maps, or both. An exception holds while the player is in its place, and the row is back at its
  own value once they leave; nothing is set once at a load. Old "Only in" settings carry over
  (the row's own value goes off, and the old value becomes an exception there); Load rules,
  never released, are dropped. Run mode still applies after the exceptions, the #1059 rule for
  rows that change gameplay still holds, and values change only when the place does, never per
  frame. Where several exceptions hold, one that names maps wins over one that doesn't, then the
  first in the list; no place holds at the menu. The editor unfolds under its row, pushing the rows below
  down, and shows the whole list: the row's own value ("Everywhere else"), each exception on a
  line with its value, Move up, Move down and Remove, then Add a place. The kinds read "Full
  game", as the Full game screen writes it.
- **Means:** #1269. `settings/row_places.*` (the model, its text in `settings.by_place`),
  `settings/place_editor.*` and `theme/place_editor.rml` (the editor, from a row's
  Key & conditions menu: By place, then Add a place; `ui/elements/place_slot.*` makes its room under the
  row), a tag on the row ("CM: 60 · +2"), and a "Changed by place" filter in the Settings bar.
  The game options the client keeps in a setting of its own (the FPS cap, the fields of view,
  `game_options/remembered_cvar.h`) change by place too: the Video page's row shows the tag and
  opens the editor, and the client sets the option while a place holds. `src/features/load_rules/`, its page, its
  sidebar entry, `p2sr_load_rule` and `p2sr_only_in` are gone; `p2sr_by_place` is the
  development command (`tests/game/by_place.ps1`). The SAR import turns `sar_on_load` rules for
  maps or places into exceptions (`import/place_change.h`), shown in the review as the tag
  shows them; a fullgame category becomes its place (amc, ac and solocoop are Coop and Full
  game). Only a rule for something with no such row (another game option, a game command) is
  skipped, with a reason.

### 2026-12-16 — maintainer — One list of every bound key on Controls

- **Decision:** a key's job can still be set up in three places (the game's binds on Controls, a
  Settings row's Key & conditions, and Custom actions), but players see every bound key in one
  place: a Your keys list on Settings > Controls with one entry per key, its jobs in plain words
  and where each was set up (a Settings row by its section). Keys are listed letters and digits
  first, then named keys, then the mouse and wheel. Only a key doing several things on one press
  is flagged as a conflict; a custom action's intended remap is plain secondary text. Each entry
  can get another key (all its jobs move), be cleared, or open the first row or custom action
  behind it. The list replaces the Controls page's Setting binds and
  Custom actions sub-sections rather than joining them; the Custom actions page stays where
  actions are made and edited. The list is built only when binds or actions change.
- **Means:** #1270. `game_options/key_overview.*`, Your keys in `GameOptionsModel` and
  `GameOptionsScreen::go_to`, `CustomActions::set_remap_key`,
  `CustomActionsPage::show_action`, `SettingsScreen::reveal_setting`. A Settings row's bind or a
  custom action waiting for its key shows at the top of the list until it gets one. The wiki's
  Controls and Custom actions pages describe the list.

### 2026-12-16 — maintainer — Challenge mode keeps the game's own cheat checks for map-set cvars

- **Decision:** the client does not unlock `r_flashlightbrightness` (or similar cvars) so that
  maps can set them at a challenge mode start. The game refuses them as it does without the
  client, even though SAR lets that one through.
- **Means:** only cvars a client feature sets are unlocked (the movement speeds for Slow walk,
  #1268).

### 2026-12-16 · maintainer · Slow walk is a held key, and works in challenge mode

- **Decision:** Slow walk is no longer a switch in Settings but a key the player holds to walk
  slowly, set on Controls' Movement like the game's own keys, with its speed row kept below it.
  The client takes the cheat flag off the movement speed cvars (`cl_forwardspeed`,
  `cl_backspeed`, `cl_sidespeed`) as SAR does, so slow walk works in challenge mode. Of SAR's
  other unlocks the client takes only what one of its features uses or players clearly need, and
  nothing that changes gameplay beyond what runs allow.
- **Means:** #1268. A key bound to the old switch or to its hold moves to the new key row once;
  a switch left on is turned off. The SAR import brings srconfigs' `+slowwalk` and
  `slowwalk_toggle` over as that key (the toggle as a held key) with the speed. The PR lists
  each SAR unlock and why it was or wasn't taken.

### 2026-12-16 — maintainer — Refresh main's compiler cache after header merges

- **Decision:** main's CI compiler cache is no longer refreshed only overnight. After a merge
  that changes a header under `src/`, a Build run on main is started right away, so later PRs
  that day reuse the cache instead of compiling everything again.
- **Means:** docs/releasing.md ("CI builds and the compiler cache") and the comment in
  build.yml say so; the maintainer's merge routine starts the run.

### 2026-12-16 — maintainer — Worktrees live inside the repository

- **Decision:** agents and maintainers no longer create a worktree per issue as a new folder
  next to the repository on the drive. Every worktree goes in `.claude/worktrees/<n>` inside
  the checkout, which git already ignores.
- **Means:** AGENTS.md, docs/plan.md and docs/benchmarking.md give the new path.

### 2026-12-16 · maintainer · The LiveSplit import brings everything a splits file holds

- **Decision:** the LiveSplit import goes beyond the PB, golds, finished runs and attempt count:
  every attempt with its start, its result and its splits up to where it ended becomes one of the
  client's attempts, grouped into sessions, so reset statistics, attempt graphs and history work
  from the first day. The picker takes several files, each matched to its own category (chapter
  and course categories and the chapter setups too) and shown on its own page, and the client can
  find the files in LiveSplit's own recent list from a LiveSplit folder the player shows once
  (only read). A big history imports on a worker with progress. The maintainer approved
  extending the frozen `store.h` addition append-only for imported attempts, with Undo and
  re-import.
- **Means:** #1255. `Store::import_attempts` and `imported_attempt_t` (schema 5: a `source` on
  attempts and sessions); `os::pick_files`; the review's pages, its History line and the
  Find LiveSplit's files button. Imported attempts are left out when they start within 10 s of
  one the client recorded. A break of over an hour between attempts starts a new session.
  LiveSplit's other comparisons and best chapters from fullgame runs aren't imported: the client
  compares with the PB and golds only and has no place for another comparison, so the review
  names them as not imported.

### 2026-12-16 · maintainer · The SAR import's review stays quick with a big setup

- **Decision:** the SAR import's review is made for large setups with many files, binds and
  settings: one search over every section with the matches marked and counted, sections that
  fold and remember it for the session (Skipped starts folded), the cfg files in a tree by which
  file runs which, each change naming its file and line with the cfg line on hover, a switch on
  each bind, setting, custom action, trigger set and load rule so single lines can be left out,
  and the keyboard (arrows, Space, Ctrl+F, Esc).
- **Means:** #1254. `import/sar_import_screen.*` and `ui/screens/sar_import/`; the per-line
  choices are `chosen_plan` in `sar_apply.*`, applied before Apply so Undo restores exactly what
  went in. A key whose custom action is left out goes with it.

### 2026-12-16 · maintainer · The SAR import matches every SAR setting the client has, but no HUD or crosshair

- **Decision:** the SAR setup import goes through SAR's whole list of settings and commands and
  brings over each one that has a client row doing the same thing, with its value where the
  value matters (a field of view, a choice), not only on and off. A setting with no real
  equivalent stays skipped, and the skip tells the player where the client sets it. A wrong
  match is worse than a skip. Reviewing #1256, the maintainer decided the import brings over no
  HUD and no crosshair settings at all: players set those up in the client themselves.
- **Means:** #1252. `import/sar_tables.h` maps to Settings rows and game options, with the
  value kinds `positive_number` and `choice`. SAR's HUD cvars and every crosshair and portal
  indicator cvar (`sar_crosshair*`, `sar_quickhud*`, `cl_crosshair*`, `cl_quickhud*`) are skips:
  the HUD ones name the HUD editor's element, the crosshair ones point to HUD & crosshair >
  Crosshair. SAR's cvars without the `sar_` prefix still count as SAR's, so they show as skipped
  instead of being kept as game cvars.

### 2026-12-16 · maintainer · The SAR import reads only autoexec.cfg unless the player picks more

- **Decision:** in the SAR setup import, only `autoexec.cfg` (with the files it runs) starts
  chosen. Other cfg files that use SAR, srconfigs listed on its own and the like are listed but
  start off; the player switches on the ones they want. The first-start offer still counts every
  file found when deciding whether there is a SAR setup to offer.
- **Means:** `sar_import::find_cfg_files` marks only the autoexec chain chosen.

### 2026-12-16 · maintainer · The imports are offered once and live in one Settings section

- **Decision:** as part of the approved import plan, both imports are easy to find. On the
  first start, as soon as the main menu shows (not waiting for the board import), it shows a card once with Import SAR
  setup (only when the SAR import's own discovery finds a setup in the cfg folder that wasn't
  imported yet), Import LiveSplit splits and Not now; a config flag remembers it was shown. Both
  imports sit in one Import section under Settings > General, SAR first, laid out the same way:
  one row each with Import… and an Undo shown only while there is an import, a note with the
  import's date in the player's local time, and help texts in one pattern ("Bring over your …").
  The player guide gets a "Moving from SAR" page.
- **Means:** #1246. `MenuScreen::offer_imports` shows the card (`menu.import_offered` remembers
  it); the client's first-start hook in `client_run.cpp` waits for the menu, the Steam ID and the
  board import, then asks the SAR import's discovery and plan. `Client::install_imports` adds
  both rows; `row_tool_t::m_second_shown` shows a row's second button only while it applies; the
  LiveSplit import remembers its date in `livesplit_import.imported_at`; the separate Undo import
  row is gone; `display::format_local_date` gives local dates.

### 2026-12-16 · maintainer · Load rules

- **Decision:** players can have a setting change on its own when certain maps or kinds of game
  load, from a Load rules list in Settings with no console needed. A rule names its maps (picked
  from the official map list, or any map), a place (single player, coop, challenge mode,
  fullgame, practice) and a fullgame category, and one Settings row or game option with its value.
  The rules act at each load from the top down, so a later rule wins, and a setting no rule fits
  any more goes back to its value from before. The run rules still hold: a Practice mode only
  setting can't get a rule in Run mode and its rule acts only in Practice mode, and rows that
  change movement change at a load only in Practice mode and challenge mode. The SAR setup
  import turns its per-map `sar_on_load` rules into load rules, and its Undo removes them.
- **Means:** #1245 adds `src/features/load_rules/` (the rules, their page), the Settings page
  "Load rules" after Custom actions in the navigation, `p2sr_load_rule` for development and the
  game test (`tests/game/load_rules.ps1`), and the import's hand-over in `import/sar_apply`
  (the undo snapshot keeps the rules it added). What a rule holds is kept in the config, so a
  crash on a rule's map puts the value back at the next start. Nothing runs per frame.

### 2026-12-16 · maintainer · Import a player's SAR setup

- **Decision:** players coming from SourceAutoRecord can bring their setup over in one step:
  the client reads their cfg files (autoexec and what it runs, other SAR files, srconfigs),
  shows every change it would make, and applies it only when they confirm. Binds become the
  client's own (setting toggles, hold and switch binds, custom actions), SAR settings become
  rows, and split triggers become trigger sets. Anything without a client equivalent is listed
  with a reason, and map-specific rules are handed to Load rules (#1245) without being applied.
  The import can be undone. The game's cfg folder is only read, never written.
  When a cfg binds imported keys again (autoexec's files at every start, or a file run by hand),
  the client binds them back at runtime instead of asking the player to edit the file.
- **Means:** #1243 adds `src/features/import/`, the review screen (the exec chain listed
  under the file that runs it, Add file through the OS picker), a Settings > General > Import
  section with an "Import SAR setup" row and an "Undo import" row shown after an import,
  Settings tool rows with text buttons, hidden while idle and with a note (`row_tool_t::m_labels`,
  `m_shown`, `m_note`, on the button-only rows #1244 added), the kept binds in the import's snapshot, and `sar_import/load_rule.h` as the
  hand-over to Load rules.

### 2026-12-16 · maintainer · Import fullgame splits from a LiveSplit file

- **Decision:** runners coming from LiveSplit can bring their fullgame and chapter history: a
  Settings row picks a `.lss` file through the system's file dialog, a review screen shows how its
  segments match the client's splits (category and every segment can be changed) and warns when
  the file's start offset differs from the client's start, and Import merges PB splits, golds,
  finished runs as PB history and attempt counts. The maintainer approved one append-only
  addition to the frozen `store.h` for it.
- **Means:** #1244 (with the file picker in `src/os/file_picker.h` from #1247). Imported data
  keeps its own tables, so the player's own times are never rewritten: the faster PB and gold
  win when read, a new import of the same category replaces the old one, and Undo the import
  removes every LiveSplit import. Game Time is used when the file has it, Real Time otherwise.
  Individual level categories aren't imported.

### 2026-12-16 · maintainer · Remove the loading screen repaint rate row

- **Decision:** the `load_progress_fps` row ("Loading screen repaint rate") is removed from the
  feature table, Settings and `p2sr_status`. It never showed a gain in the load bench (#1180 had
  already set its default to 0), and capping repaints works against a smoothly moving loading
  bar. The maintainer approved this one change to the frozen feature table in chat.
- **Means:** #1240 removes the row, `src/fixes/load_progress.*`, the load hooks' progress
  filter, its tests and its sections in docs/performance.md, docs/re/loads.md and
  docs/verification.md; an old saved `feature_load_progress_fps` value is kept in the file but no
  longer read. The same issue makes the loading and boot screens' bar move on between the
  engine's stages (`src/features/loading/progress_bar.h`).

### 2026-12-16 · maintainer · One continuous loading screen from boot to play

- **Decision:** the client shows one continuous loading screen: from the game's first rendered
  frame at boot until the menu or resumed map is ready, across a seamless restart (with a cover
  window over the process swap), and over every load in play, one bar per load. It is purely
  visual: load timing, the timer and load removal don't change, and nothing in it pops. A
  restart lands exactly where the player was (same menu screen, same map in single player and
  split screen, position and velocity when switching into instant savestates); a resume that
  fails falls back to today's behaviour and says why.
- **Means:** #1226. The boot screen follows the engine's own start-up stages
  (docs/re/boot.md) and shares the Loading screen setting; the game's startup picture is
  swapped at runtime only, the install is never touched.
- **Branch:** built on a separate `continuous-loading` branch and kept out of main until the
  maintainer had tried it by hand; after that test (2026-12-16) it goes into main.

### 2026-12-16 · maintainer · Game time must follow wall time; find what made the timescale test lose ticks

- **Decision:** game time may never drift from wall time, so the timescale test's lost ticks in
  hidden runs had to be traced to either the client or the test environment and fixed where the
  cause is.
- **Means:** #1234. The cause was the environment: the test game runs below normal priority, and
  other work on the machine starved it for seconds a frame; the engine's stock 100 ms frame time
  ceiling dropped that time. `tests/game/timescale.ps1` now keeps every frame's line through each
  stretch, leaves the time frames spent over the ceiling out of the wall time and shows it as
  "stalled s" (docs/verification.md). Players' games are unaffected.

### 2026-12-16 · maintainer · Mode switch confirmations are a setting; Session settings switches at once

- **Decision:** the question before a switch between Run and Practice becomes a Settings row,
  on by default; turned off, the switch happens at once. Questions that guard something lost for
  good stay whatever it says. Session settings' Switch to Practice never asks, and the panel stays
  open, laying itself out again in place.
- **Means:** #1219. **Confirm mode switches** (Settings > General > Interface,
  `confirm_mode_switch`) covers the pause menu's "Leave the run for Practice?", the only mode
  switch that asks. Kept: the pause menu's Restart, Exit to menu and Quit while a run's timer goes
  (they end the run), the main menu's and the Mods page's Quit (they close the game), Delete on
  demos, custom actions and trigger sets, the trigger editor's unsaved changes, and coop's Reset
  progress (gone for good). The panel's switch keeps the Run section in place and fades the
  practice sections in. The wiki page Settings names the row.

### 2026-12-16 · maintainer · Instant savestates are for one game, never a setting

- **Decision:** instant savestates stop being a setting. Practice mode's Restart with instant
  savestates turns them on for the game it starts and nothing more; no preference is kept. When a
  game had them, the next launch through `p2sr` asks before the game starts whether to start with
  them or for runs, with Start for runs as the default (Enter, Escape and closing the dialog), and
  the answer holds for that launch only. A launch after a game without them asks nothing. Run
  mode's not-legal reason for them is unchanged.
- **Means:** #1218. The Instant savestates row and setting are gone (Settings, Practice and
  Session settings), and an old config file's line is dropped at the next save. The game with them
  leaves a mark in the user data folder; the boot step reads it and asks through a native Task
  dialog (`src/os/dialog.h`), on Linux through zenity or kdialog (#1699). Hidden test runs answer
  through `P2SR_INSTANT_ANSWER`. The wiki pages Settings and Practice mode were updated.

### 2026-12-16 · maintainer · The console's height is set by dragging its bottom edge

- **Decision:** the client's console can be made taller or shorter by dragging its bottom edge,
  within limits that follow the Interface scale (room for the input line and a few output lines
  at least, the screen less a small margin at most). The height is kept between sessions, and a
  double click on the edge puts the default back.
- **Means:** #1228. The edge's drag sets the existing Console height setting, whose range widens
  to 5 to 100 percent while the shown height keeps the dp limits. Screens' mouse events can carry
  the screen's height and dp ratio (`screen-size`, ui/screen_input.h) for drags that size
  something.

### 2026-12-16 · maintainer · The HUD status chip keeps the run badge's state colors

- **Decision:** the HUD's Status chips element shows the run badge's level colors (legal,
  unverified, not legal, practice), taken from the same level class every menu badge uses, not
  a second mapping. The state rules are shared between the badge and the chip. A demo's chip
  shows practice's colors.
- **Means:** #1229. `.run-state` in components.rcss carries the level rules; `Hud::set_badge`
  takes the badge's level.

### 2026-12-16 · maintainer · HUD editor: the options panel always fits

- **Decision:** the HUD editor's options panel fits on screen for every element, at every
  Interface scale and resolution down to 1280×720. It is wide enough for each row's label beside
  its control, and a row that still doesn't fit puts the control under the label; nothing is cut
  off at the panel's edge. A panel taller than the screen allows scrolls its options inside it,
  with the theme's scrollbar, and an option pressed or typed in scrolls into view whole, as the
  settings rows do. Long option lists may be split under small headings, which the element
  declares with its options.
- **Means:** #1221. Options take an optional group heading (`option_t::m_group`), shown in place
  of "Content"; Performance lists Frame rate, Latency, Graphs and Display. The panel is 360dp
  wide, keeps clear of the bar's strip at the top and the bottom, and a new selection scrolls it
  back to its top. The wiki page "The HUD and the HUD editor" shows the new panel.

### 2026-12-16 · maintainer · Display mode switches work both ways without a restart

- **Decision:** switching between exclusive fullscreen and borderless in game must keep the
  keyboard, Alt+F4 and the cursor working, in both directions, without restarting the game. A
  feature that depends on the game's window follows a window change by attaching again, rather
  than turning itself off.
- **Means:** #1220. The UI's input subclass steps out of the game window's handler chain around
  every device `Reset` and goes back first after it, so DXVK's own fullscreen hook comes and goes
  cleanly (docs/re/renderer.md).

### 2026-12-16 · maintainer · HUD editor: Add element doesn't take over the editor

- **Decision:** with the Add element window open, the elements on the HUD stay selectable and
  editable (frames, handle, keys and the options panel); the window and the options panel share
  the screen rather than one hiding the other. The window gets the theme's Close button with its
  Esc key cap, and Escape closes it before anything else in the editor.
- **Means:** #1213. The options panel no longer hides while the picker is open and moves past it
  when both would be on the left. The picker's search takes the keys only while it has the focus
  (tracked from its focus and blur, as the other search fields do), instead of the open picker
  swallowing every key.

### 2026-12-16 · maintainer · The finish screen's Splits tab picks its own comparison

- **Decision:** the CM finish screen's Splits tab shows each split against a comparison chosen on
  the tab, with the same Compare against entries as the timer's (Personal best, Best segments,
  World record, Board run). It starts at the player's `timer_compare` and a pick there is for that
  view only, never saved. A split the comparison has no time for shows the timer's dash. A
  highlighted row's fill keeps the theme's inner padding, on every list with a row fill.
- **Means:** #1211. The Splits rows are the theme's `.table-row`s (padding, hover and selected
  fills shared with the lists beside them), with Time, Compare and Delta columns and a footer gap
  named after the comparison; a pick fades the columns in again. `Timer::comparison_splits`
  builds any comparison without picking it; a board run it needs downloads in the boards' own
  view slot, so it never replaces or cancels the run the timer is waiting for. The HUD editor's
  element picker rows keep the same inset. The wiki page "Challenge mode" names the control.

### 2026-12-16 · maintainer · No Gold or Time save columns on any splits list

- **Decision:** split lists show Split, Time and, where there is a comparison, Compare and Delta.
  The Gold and Time save (Save) columns are gone everywhere: the CM finish screen's Splits tab,
  the Timer HUD element and the Fullgame timer HUD element. Golds stay visible another way: the
  Best segments comparison puts the gold pace in Compare, a gold split's delta keeps the gold
  color and highlight, and the finish footer still counts new golds next to the sum of best.
- **Means:** #1211. The Timer and Fullgame timer elements lose their "Possible time save" option.
  Layouts store options by id, so a saved layout that had it on or off still loads; its word is
  skipped and every other option keeps its value. The golds, the sum of best and the Best
  segments comparison are unchanged; `timer::time_save`, which only those columns used, is
  deleted and its tests check the golds directly. Wiki pages "The HUD and the HUD editor", "Timer, splits,
  comparisons and the ghost" and "Challenge mode" updated.

### 2026-12-16 · maintainer · Session settings: everything changed while playing, by context

- **Decision:** the Session settings panel follows the layout the maintainer approved on #1212:
  Run, Practice tools, Savestates & bookmarks, Segment loops, Recorded partner, Coop, Trigger
  tools and EHM, each shown only where it applies. In Run mode the practice sections are hidden
  (not greyed) and one line says where they are, with Switch to Practice. The fullgame Category
  and Split per chapter rows stay in Settings, and EHM stays last in the panel. The loop split
  pickers, the recorded partner's four options and Guest bookmarks live only in the panel; Compare
  against, Ghost, Restart behind PB pace with its margin, Auto demos and Always show partner's view
  appear in both places as one setting.
- **Means:** #1212. `settings/session_rows.h` lists the panel's sections and rows with when each
  shows; Settings drops the panel-only rows. Each section whose tools reset at game restart says
  so itself; the panel header no longer does.

### 2026-12-16 · maintainer · Funnel into portals can be switched off in challenge mode runs

- **Decision:** Funnel into portals moves to the panel's Run section. A challenge mode run may
  switch it off; a fullgame run keeps it on and locked, as before; Practice mode is unchanged.
- **Means:** #1212. The row's lock, the run badge, the pre-run check and the demo's signed
  feature line follow the new rule (the stamp records "allowed" for it in a challenge mode run).
  The wiki page "What counts as a legal run" and `docs/verification.md` say so.

### 2026-12-16 · maintainer · A click beside the Session settings panel closes it and still acts

- **Decision:** clicking outside the Session settings panel closes it, like Esc or Back. The panel
  never blocks the pause menu: a click on a pause menu entry acts on that entry and closes the
  panel in the same click. A drag that starts in the panel, or a click in its open dropdown,
  doesn't count.
- **Means:** #1212. No click catcher sits behind the panel: its document passes the pointer to the
  screen under it (`pass-under` on its body, `UiBackend::route_pointer`), and the pause menu tells
  the panel about each click after the clicked entry has acted.

### 2026-12-16 · maintainer · Latency on the Performance HUD, from the trace's own source

- **Decision:** the Performance element can show the input delay (to the screen where the
  client's Vulkan layer sees the frame shown, to the present otherwise, with an optional 1% high),
  the render time (from NVIDIA's latency timings while Reflex runs, hidden elsewhere) and an input
  delay graph. Each is off by default, and nothing is timed unless one shows. The numbers come
  from the same measurements as `p2sr_trace` and `p2sr_latency_timings`, not a second
  implementation.
- **Means:** #1207. `FrameMetrics` gains a live mode beside the trace (`set_live`,
  `take_latencies`), and the Vulkan layer hands the HUD the same "GPU end" it summarizes
  (`set_live_timings`, `take_render_times`). The present-wait thread now ends once no trace or
  live reader is left. An element may declare 16 options instead of 12. The 1% high is the 99th
  percentile, nearest rank, like the trace's p99. The wiki page "The HUD and the HUD editor" lists
  the new options.

### 2026-12-15 · maintainer · No HUD element keeps room for a part it doesn't show

- **Decision:** every HUD element, Performance included, is only as large as what it shows, with
  each option on or off: no fixed width, reserved room or gap stays behind for a part that is
  hidden or empty. A number is as wide as its text; it widens at once when the text grows and
  narrows only after a shorter text has held for about 2 s, tweening either way, so a flickering
  digit doesn't shake the panel. A compound number (min / max) is sized as one.
- **Means:** #1206: a group of axes with every axis off is hidden with them; each value's width
  comes from the HUD (`fit_t` in `features/hud/hud_readouts.h`, bound as `<value>_width`, used by
  `.fit` in `hud_element.rcss`), replacing the fixed 88dp, the one-line 96dp axis room and the
  performance values' 40dp; widths are worked out only when a shown text changes; the overlay's
  rates read 999 at most, as fps_max allows; the reset segments wrap at 200dp instead of always
  taking it; Space is only as wide as the three keys above it while they show; the recording chip
  drops its margin without the run chip. A test (`hud every part gives space back`) lays out every
  built-in element with its options on and off, each alone and all at once, in each layout, and
  fails on any room left around what shows or a value without its own width.

### 2026-12-15 · maintainer · NVIDIA Reflex and AMD Anti-Lag 2 switch live

- **Decision:** the Video page's NVIDIA Reflex and AMD Anti-Lag 2 rows take effect at once, with
  no game restart, the way most games offer them. To allow that, the vendor's extension and
  latency-capable swapchains are always enabled where the GPU supports them; the maintainer
  accepts their idle cost without measuring it first, since most games keep them enabled too.
- **Means:** #1205. The client's Vulkan layer enables `VK_NV_low_latency2` (with present ids and
  latency swapchains) or `VK_AMD_anti_lag` on every device that has them; the rows switch only
  the per-frame mode, the markers and the driver's sleep run only while a row is on, and Low
  latency's pacing steps aside and comes back live. The rows' help drops "Applies at the next
  start". This replaces the "a change applies at the next start" part of #1180's entry.
  `docs/re/latency.md`, `docs/performance.md` and the wiki's Settings page were updated.

### 2026-12-15 · maintainer · Fix the stop after the first instant savestate load

**Decision:** The maintainer asked for the cause and a fix of #1202: on main the game stopped
right after the first instant savestate load.

**Means:** The cause was the Windows build's move to Ninja (#1157): without the Visual Studio
generator's `/Oy-`, the client's frames lost EBP and the savestates' stack walks failed. Every
first-party MSVC target now compiles with `/Oy-` (`CMakeLists.txt`). Details are in
`docs/re/savestates.md` under "Frame pointers".

### 2026-12-15 · maintainer · The Vulkan layer works in a game run as administrator

- **Decision:** a player whose Steam (and so the game) runs as administrator gets the client's
  Vulkan layer too, without any system-wide change: no HKLM registry entries, no files outside the
  client's folders, nothing in the game folder.
- **Means:** in such a game the layer goes straight under the bundled DXVK through its
  `GetProcAddress` import instead of the loader's variables (#1201, `docs/re/latency.md`, "Under
  DXVK in a game run as administrator"). Game tests run elevated by default again;
  `P2SR_TEST_UNELEVATED=1` stays for the normal user's path.

### 2026-12-15 · maintainer · Instant savestates only by choice, with one-click restarts; no savestates on save files

**Decision:** The maintainer chose to keep the instant savestates and make them opt-in at launch,
with one-click restarts, over building Practice savestates on the game's own save and load
(#1196), because that path can't cover coop or split screen. The savestates kept in the game's
save files go away entirely: they offer nothing the game's own saves don't. A game started
without instant savestates has no savestates at all; its savestate controls and keys stay and
say that they need Instant savestates, and offer the restart that brings them.

**Means:** #1019. Settings, Practice gains **Instant savestates**, off by default, applied at
the next start; a default start installs none of their hooks and `p2sr_status` reads tier0's
allocator table to show it. A start with them adds the run mode reason `instant_savestates`
(badge "Run · not legal", a pre-run check line, the signed demo data, no board upload).
**Restart for runs** and **Restart with instant savestates** write a resume file in the user
data folder and start the game again where the player was (coop and split screen land on the
main menu and say so). The savestates on the game's save files, their redirect, the
`-p2sr_file_savestates` switch, `tests/game/savestates.ps1` and their docs are removed; the save
redirect keeps only the run saves. `docs/re/savestates.md`, `docs/re/practice.md` and
`docs/testing.md` were updated.

### 2026-12-15 · maintainer · Prototype the CM savestates on the game's own saves

**Decision:** The maintainer asked for a throwaway Windows prototype and one hidden game run to
prove or disprove #1196's design before it becomes the Practice savestate path.

**Means:** `docs/re/savestates_engine_saves.md` gained "Prototype result". The save, the player
surviving the load and `sv_cheats` hold, and no tick runs before the write-back; the game resets
its CM statistics during the load, so the design adds their write-back and a second prototype
run. The prototype stays on the unmerged branch `1196-prototype`.

### 2026-12-15 · maintainer · Study Practice savestates on the game's own saves, in challenge mode

**Decision:** The maintainer asked for a static study of whether Practice savestates can use the
game's own save and load, work in challenge mode with the CM timer running, and need no
launch-time hook or allocator change. A slower load than the instant savestates is acceptable if
the result is correct.

**Means:** #1196 wrote `docs/re/savestates_engine_saves.md`. It is feasible without a hook: the
client zeroes `map_wants_save_disable` and the player's `m_iBonusChallenge` around the save and
writes the CM value back after the load. Loads take about 0.6 s with the load rows on. A Windows
prototype with one hidden run checks it before it becomes #1019's Practice path.

### 2026-12-15 · maintainer · Find out whether instant savestates can work without the allocator hook

**Decision:** The maintainer asked for a static study of whether instant savestates could copy
the game's memory in place, under the stock allocator, with nothing installed until the player
first uses them in Practice. If they could, #1019's restart would not be needed.

**Means:** #1194 wrote `docs/re/savestates_in_place.md`. On Linux it can't work. On Windows it
could, with limits: every load copies everything, some loads are refused, and the guards are
installed at the first save. #1019 stays as written. A throwaway Windows prototype decides
whether the in-place path is worth building.

### 2026-12-15 · maintainer · Render queue depth offers 1 to 2

**Decision:** The maintainer asked for the Render queue depth row to offer only 1 and 2, since 0
did the same as 1 (the game's own depth).

**Means:** `settings::row_minimum` gives that row a minimum of 1 without a feature table field.
Anything that writes 0 (the switch for every performance row, `p2sr_feature`, the pre-run check)
stores 1, a saved 0 loads as the default 1, and at 1 the row counts as off for the performance
switch and `p2sr_performance`.

### 2026-12-15 · maintainer · Bring every player doc and picture up to date

**Decision:** The maintainer asked for the player docs to match the client as it is on main after
the performance work: every wiki page checked against the code, every picture whose screen changed
taken again from `ui_sandbox`, the README's feature list and main menu picture, and a CHANGELOG
section for everything merged since 0.1.0-beta.3.

**Means:** (#1189) the wiki's Settings (Performance and Video rewritten), What counts as a legal
run, Troubleshooting, Fullgame, The menus and Home pages and their pictures; README and
`docs/images/main-menu.png`; CHANGELOG's Unreleased section. `ui_sandbox --available` shows every
feature row as installed, for pictures of the player guide, and the sandbox's sample settings
follow the client's (comparisons, console defaults, update check, no pull-back rows).

### 2026-12-15 · maintainer · The mouse thread stays on by default

**Decided:** Mouse on its own thread (`raw_mouse_thread`) stays on by default. It costs nothing,
gives the game the same input on any mouse, and removes the frame rate drop of 4000/8000 Hz mice,
so it counts as a clear win even though a 1000 Hz mouse sees no gain.

**Means:** (#1180) the defaults audit keeps the row on; only no-gain rows with a cost go off.

### 2026-12-15 · maintainer · Reflex and Anti-Lag 2 as Video settings; defaults only for clear wins
**Decision:** The maintainer asked that the vendor low-latency paths become their own settings on
the Video page, shown the way games show them and only on a GPU that has them (NVIDIA Reflex: Off,
On, On + Boost; AMD Anti-Lag 2: Off, On), replacing the Low latency mode choice. The client's
pacing stays the Performance page's Low latency row and steps aside while a vendor path is on,
since stacking two waits before the frame only adds delay. Both vendor rows default to Off unless
measured as a clear win. Every Performance and Video default was to be checked again against the
measurements already taken: a row is on by default only when it is a clear win and the best choice
for every user, which replaces the earlier "every row on". Low latency itself stays on by default,
by the maintainer's own call.
**Means:** (#1180) `video_reflex` and `video_anti_lag` (`core/latency_rows.h`) in Video > Display;
a choice setting that offers nothing has no row. Boost is no longer always on: it follows the
Reflex row (`VulkanLayer::set_boost`). The vendor path runs with Low latency on or off; the layer
loads at the start when either row is on, so a change applies at the next start, as the rows' help
says. Defaults turned off: `no_focus_sleep` (it costs power in the background, not a win for
everyone) and `load_progress_fps` 4 → 0 (no difference above the noise in the load bench);
`raw_mouse_thread` stays on (entry above). The audit table is in
the PR and `docs/performance.md`. `low_latency_mode` and its "Low latency mode" row are gone; a
saved value of it is ignored.

### 2026-12-15 · maintainer · Time each frame to the display, then decide the latency options on it
**Decision:** The maintainer asked for a per-frame display time through the client's Vulkan
layer, added to the trace and the bench, and for `d3d9.maxFrameLatency = 1`, `dxvk.latencySleep`
and Low latency on or off to be decided again on input to display, one run per case; a winning
DXVK option would be set at start through `DXVK_CONFIG` with a player's own value winning. A
borderless window should follow `mat_vsync` through the same layer if that works without a device
Reset. The layer may load by default only if it measures free.
**Means:** (#1176, #1175) input to display in `p2sr_trace`, its summary and
`latency_bench.ps1` (`-DxvkConfig`, `-NoLayer`); the layer loads in every game (no cost measured;
`P2SR_NO_VULKAN_LAYER=1` leaves it out); a window presents in FIFO while `mat_vsync` is on and
`p2sr_status` names the mode. Results and choices in `docs/performance.md`; proof in
`docs/verification.md`; mechanics in `docs/re/latency.md`. Under the same day's rule that a
setting is on by default only when it clearly wins in every case, neither DXVK option is set and
Low latency stays on by default: it wins clearly uncapped and with vsync, and is even at a 240 cap. The maintainer chose to keep it on (2026-12-15).

### 2026-12-15 · maintainer · Find out why loading_present logs one load of four
**Decision:** The maintainer asked for the failing `loading_present` game test (#1186) to be
traced to either a loading-screen regression or a stale test, and fixed at its cause. It was the
test: it turned the detail lines on with a key hold, which is let go at the first level end.
**Means:** `tests/game/loading_present.cfg` turns the detail lines on with
`p2sr_setting_toggle` instead. No client code changes.

### 2026-12-15 · maintainer · Try the latest DXVK; adopt it only on a clear win
**Decision:** The maintainer asked whether the bundled DXVK (3.0.2) should move to the latest
release (3.2.1), and set the rule for it: change the bundled version only if the newer one is a
clear win, or equal with no regressions, in every measured case.
**Means:** (#1182) measured with the latency bench, one run per case: 3.2.1 lost at the 240 cap,
borderless uncapped and with fullscreen vsync (half the 1% low), so the bundled DXVK stays 3.0.2
(`scripts/lib/dxvk.ps1` unchanged). The numbers are in `docs/performance.md`.

### 2026-12-15 · maintainer · The latency work goes into main once it's legal and good
**Decision:** The maintainer allowed the perf-latency work to be merged into main once it's proven legal and good. This replaces the earlier rule that it waits for full testing on its own branch.
**Means:** #1184 merges perf-latency into main. The follow-ups (#1176, #1180, #1182) target main.
A related rule from the same day: a setting is on by default only when it's a clear win and the best choice for every user. Mixed results stay off.

### 2026-12-15 · maintainer · Reflex and Anti-Lag 2 through a client Vulkan layer, under Low latency
**Decision:** The maintainer asked that the vendor low-latency paths reach the game through a
Vulkan layer of the client's own, loaded from the client's files at start and never from the game
folder, with no new settings row: the existing Low latency row picks the best path for the GPU,
and where the layer, the extension or the driver is missing the client's own pacing runs and
`p2sr_status` says why.
**Means:** (#1177, on the `perf-latency` branch) the core is the layer
(`VK_LAYER_P2SR_low_latency`, manifest in the user data folder, added through the loader's
environment whenever Low latency is on at the start).

### 2026-12-15 · maintainer · Low latency mode is a setting; compare the paths end to end
**Decision:** The maintainer asked that the vendor path be a player's choice on the Low latency
row, listing only the paths the GPU has, with the better-measured path as the default, and that
the comparison use NVIDIA's own per-frame timings (frame start or input to the GPU finishing)
rather than fps or input to present, at the 999 cap, at 240 and with fullscreen vsync, one run
each.
**Means:** (#1177) a "Low latency mode" setting (`low_latency_mode`: Client pacing, NVIDIA Reflex,
AMD Anti-Lag 2) next to the Low latency row, offering Client pacing plus the vendor path the game's
device has. On NVIDIA's timings Reflex won only at the 240 cap (0.25 ms) and lost uncapped and
with vsync (`docs/performance.md`), so Client pacing is the default on every GPU; Anti-Lag 2 is
offered on AMD, unmeasured. The row stays allowed with its proof in `docs/verification.md`.
The layer loads only when a vendor's mode is chosen at the start, so the default loads nothing of
it; the measured cost of the layer and its markers was nil. `p2sr_latency_timings` and
`p2sr_latency_mode` (development) collect the driver's timings and switch the mode. Borderless following
`mat_vsync` (#1175) stays a follow-up.

### 2026-12-15 · maintainer · Grouped Performance page, every row on, proven rows allowed
**Decision:** The maintainer asked that neighbouring performance fixes be merged into a few groups
so the page has fewer separate switches, that every setting start on, and that each row the
client has shown leaves game time and gameplay unchanged be marked allowed, with its proof in
`docs/verification.md`.
**Means:** (#1169, on the `perf-latency` branch) Settings > Performance has the sections Frame rate
& latency, Rendering, Input and Loading, then Fixes. *Faster rendering* stands for the six
rendering fixes (`shadow_cache`, `multicore`, `flashlight_flush`, `occlusion_skip`,
`vgui_shadow_skip`, `shadow_depth_reuse`) and *Faster loads* for `load_screen_delays` and
`load_uncap`; their rows keep their own settings and `p2sr_feature` switches but show only through
the group's row. `raw_mouse_thread` is on by default and allowed (proof in `docs/verification.md`),
which replaces the 2026-12-14 entry's wait for the verifiers; `no_focus_sleep` is on by default,
which replaces the 2026-12-02 default of off. Every other row on the page was already on and
allowed (Newer DXVK since 2026-12-04); modpacks, on their own page, were approved on 2026-12-19 (#1455).

### 2026-12-15 · maintainer · Lowest latency, every vendor path, on by default when measured
**Decision:** The maintainer asked for the highest frame rate and the lowest input delay the
client can reach, with NVIDIA Reflex, AMD Anti-Lag 2 and Intel XeLL used where they can be and the
client's own method as the fallback on any GPU. New settings start on unless measurements show a
loss, related fixes share a row instead of each getting one, and a change shown not to touch game
time or gameplay is marked allowed, with its proof in `docs/verification.md`.
**Means:** (#1168, on the `perf-latency` branch) the frame limiter waits for the next frame on a
high-resolution timer and a short spin instead of the engine's sleeps and spin, inside the
existing "Steadier frame limiter" row; a new "Low latency" row (Performance) starts frames just in
time when they would queue behind the GPU or the display and raises the game's and the
renderer's thread priority. Both are allowed with the proof in `docs/verification.md`. The vendor
paths (Reflex, Anti-Lag 2) need a client Vulkan layer and come under the same row in #1177;
Linux's fields are #1171.
`docs/re/latency.md` updated.

### 2026-12-15 · maintainer · Every display mode gets the lowest delay; settings proven by measurement
**Decision:** The maintainer asked that fullscreen and borderless present with the lowest delay
and steady pacing, that DXVK get low-latency settings at start, and that the cause of the slow
fullscreen numbers be found. New settings are on by default, related ones are grouped instead of
adding many rows, and a change proven not to touch game time is marked allowed with its proof in
`docs/verification.md`.
**Means:** (#1167, on the `perf-latency` branch) the slow fullscreen was the test copy presenting
a smaller back buffer into a screen-sized swapchain; at the same size fullscreen matches
borderless, and `scripts/latency_bench.ps1` now measures both at the screen's size (and has
`-SameDesktop`). `p2sr_status` shows the present path the game asked for. No row was added: the
measured DXVK options (`d3d9.maxFrameLatency = 1`, `dxvk.latencySleep`, `dxvk.tearFree`), a
moved shader cache and `-refresh` gave no measurable gain or made the lows worse
(`docs/performance.md`, "Investigated and rejected"). Borderless following `mat_vsync` (#1175) and a
present-to-display measurement (#1176) are follow-up issues.

### 2026-12-14 · maintainer · High polling rate mice shouldn't cost frame rate
**Decision:** The maintainer asked that a 4000 to 8000 Hz mouse stop lowering the frame rate on
Windows, by reading the mouse's raw input on a client thread instead of the game thread, with the
game getting exactly the same mouse movement on the same frames and menus, clicks and the cursor
working as before. The row waits for the verifiers.
**Means:** (#1162, on the `perf-latency` branch) the `raw_mouse_thread` row (off by default,
`pending_approval`, Settings > Performance) starts a thread that owns the mouse's raw input, reads
it in batches and hands the sums to the input system's raw mouse getter at each of its reads;
while the game holds the mouse it turns Windows' legacy mouse messages off and posts the button and
wheel ones itself. `docs/re/raw_mouse.md` added. Linux is #1165.

### 2026-12-14 · maintainer · Latency work starts by measuring it
**Decision:** The maintainer asked that the latency and frame pacing work (#1158) begin with a
tool that measures it, so every later change shows numbers from before and after: input to
present, frame pacing and the lows, and the present path each display mode gets. The tool only
observes; it never changes game timing.
**Means:** (#1161, on the `perf-latency` branch) `p2sr_trace` times each frame's input read,
render end and Present and counts its mouse messages, and prints a summary when it stops;
`scripts/latency_bench.ps1` runs a short hidden scene per display mode and writes the summary and
DXVK's present mode. PresentMon (Windows) and MangoHud (Linux) are documented, not shipped.
`docs/benchmarking.md`, `docs/performance.md` and `docs/re/latency.md` updated.

### 2026-12-15 · maintainer · Display modes named by what they do
**Decision:** The maintainer asked that the display modes be named so the two full-screen ones are told apart. #1170 measured them as equally fast under DXVK.
**Means:** Game options > Display mode offers Exclusive fullscreen (the display switches to the game's resolution and refresh rate), Windowed, and Borderless fullscreen (keeps the desktop's resolution and alt-tabs at once). The stored values are unchanged.

### 2026-12-15 · maintainer · Number controls step in sizes that suit the value
**Decision:** The maintainer wants the - and + buttons, and Up and Down in a number field, to move
a number by a step that fits its size wherever a number can be stepped: small steps for small
values, large ones for large values, with increments chosen to make sense for each setting.
**Means:** (#1172) `ui/elements/number_steps.h` has one path, `step_number`, that every number control
uses: Settings, Game options, the HUD editor and custom actions' steps. A row's policy is scaled
(the value's decade: 0.1s below 1, 1s up to 10, 10s up to 100; going down from a power of ten
takes the smaller decade's step), fixed, or a list. A row with no policy of its own is scaled, but
never by more than the step that crosses its range in 30 presses. `settings/row_steps.h` names the
rows that step differently: frame rates (fps_max, the performance rows' rates) walk common caps,
fields of view go in 1s, volumes and render scale in 5%, sensitivity in 0.01s below 1, the demo
cache in powers of two, and the crosshair's window heights, arm length, gap and opacity their own
way. Shift (ten steps) and Alt (a tenth) work on top of the scaled step. Typing a value still
takes any value in range.

### 2026-12-14 · maintainer · The pre-run check sets the best value
**Decision:** The maintainer asked that a pre-run check fix button set the best value for a run, not the nearest edge of the allowed range. For example, fps_max at 0 was offered 30.
**Means:** a range rule can name a best value (`rule_t::m_best`): fps_max 999; cl_forwardspeed, cl_backspeed and cl_sidespeed 175; cl_mouselook 1; cl_showpos, developer and mat_fullbright 0. Rules without one (cl_fov, the player's choice) keep the nearest allowed value. Settings whose value is fixed by the rules still get the game's own value.

### 2026-12-14 · maintainer · Latency and frame pacing work lives on its own branch
**Decision:** The maintainer wants the lowest input delay and the smoothest frames the client can get. Vendor-specific methods (NVIDIA Reflex, AMD Anti-Lag, Intel XeLL) are wanted alongside a method that works on any GPU.
**Means:**
- The work is tracked in #1158 and goes to the `perf-latency` branch. Its PRs target that branch, and it merges into `main` only after full in-game testing on both OSes and the maintainer's approval.
- None of it may change game timing: the timescale, the tick rate or timing, game time vs real time, physics, or ticks per frame.

### 2026-12-14 · maintainer · Faster CI: a compiler cache, Ninja on Windows, RmlUi unity builds
**Decision:** The maintainer asked for PR CI to take about two minutes instead of about six: a
compiler cache on both jobs, Ninja on Windows and unity builds for the slow vendored libraries,
without a cache ever making a build wrong.
**Means:** (#1156) the `vs2022-x86` preset builds with Ninja and VS 2022's x86 MSVC, locally and in
CI alike (`scripts/build.ps1` sets up the developer environment); the Build workflow keeps a ccache
cache keyed on the OS, compiler version and CMake files, refreshed on main by a daily scheduled
run; releases build without it; RmlUi compiles in unity batches. `docs/releasing.md` ("CI builds
and the compiler cache") says how it works and how to clear it; `CONTRIBUTING.md`,
`docs/style.md` and `docs/plan.md` updated.

### 2026-12-14 · maintainer · The update check runs at every start
**Decision:** The maintainer asked that the client check for a newer release every time it
starts, instead of at most once a day.
**Means:** the once-a-day interval is gone; each start asks GitHub for the releases (a download
still installs at the following start). To stay well inside GitHub's 60 unauthenticated requests
an hour per network, the list is asked for with the last answer's ETag, and a rate-limit answer
(403 or 429) is explained to the player. `docs/releasing.md` updated.

### 2026-12-14 · maintainer · Mod settings live with the mods; plain actions on Mods and Modpacks are icons
**Decision:** The maintainer asked for simpler, icon-based actions on the Mods and Modpacks pages,
and for a mod's settings to sit with the mod instead of on a Settings page of their own. There is
no Mod settings page any more: the Mods page opens a mod's settings in place of its list, from the
mod in the navigation, a settings button beside the mod's switch (only on a mod that has settings)
or Shift+Enter, and Back, Esc or the navigation return to the list. The search still finds those
rows and opens the mod's settings at them. Modpacks' Reload is an icon button.
**Means:** #1150. The `mod_settings` layout page is gone; a mod's rows are the `mods` layout page,
which the Mods page shows one mod at a time through Settings' page rows
(`SettingsScreen::show_page_rows` with the mod's id). A new `reload` theme icon; the settings
button uses `sliders`. The mod API and the settings model are unchanged. Wiki: Mods-and-modpacks,
Settings, Troubleshooting.

### 2026-12-14 · maintainer · Every watched demo gets its splits, not only the client's own
**Decision:** The maintainer reported that split comparisons still don't work when watching
demos the client didn't record (board WRs, older demos). A board run's demo takes its splits from
the run's segments on the boards; any other demo without the client's split stamps has its entity
rules judged from the entity data the demo records, giving the splits it can when the later ones
stay right, and saying why when it can't.
**Means:** #1146. Part 1: `WatchedRun` uses the board's segments after the client's stamps and
before the position replay; `Boards` asks for the watched run's segments before its demo
(`Boards::watched_run`). Part 2: the position replay reads the map's outputs from its BSP file
(`demo_files/map_io.h`) and judges entity and portal rules from the demo's positions, button presses
and portals (`boards/demo_rules.h`); a rule no data judges leaves its split out, a set whose start
or pauses can't be judged gives none, and p2sr_status says which rules weren't judged.

### 2026-12-14 · maintainer · The chat filter also hides older SAR versions' sync messages
**Decision:** The maintainer asked for the chat filter to hide the split (mtrigger) messages that
older SourceAutoRecord versions sent through chat in their own format, as it already does for the
current one, without ever hiding a player's normal line.
**Means:** #1145: `sar_chat_line` also hides the two older plain formats (`!SAR:<type>:<payload>`
and `!SAR:<b|o>:<type>:<payload>`), counted as `sar_sync`. docs/re/coop_hud.md names the SAR
versions that used them.

### 2026-12-14 · maintainer · Coop board run splits from demos use the run's own clock
**Decision:** After the coop ghost fix, the maintainer filed the follow-up: a coop board run's
splits worked out from its demo were placed the same wrong way, so comparisons against such runs
were early. They must use the same timing as the ghost, from one shared helper, not a copy.
**Means:** #1141: the coop placement moved from the ghost into `demos::read_run_positions`
(`demos::coop_run_start`, `demos::coop_positions`), which detects a coop demo by its recorded
robot; the ghost and `boards::replay_demo` both read through it. `docs/re/ghost.md` says so;
`tests/game/board_coop_demo_splits.cfg` checks the pace against the Buttons WR from its demo.

### 2026-12-14 · maintainer · Demo jumps land only on ticks that play in step
**Decision:** In a demo that plays its ticks in pairs (single player with alternate ticks), every
jump the playback controls make (skip forward or back, the seek bar, a seek to a tick, back to the
start, the frame step) goes only to a tick that plays on the right tick of the pair, rounded in the
jump's direction and kept inside the demo, and the shown position is that tick. Demos without
pairs are unchanged.
**Means:** #1130: the playback controls' jumps are absolute `demo_gototick`s to
`demos::aligned_tick`, and each holds `sv_alternateticks 0` until the demo runs on an aligned tick
(`DemoStart::jump`), since the target alone doesn't decide where a jump lands. The frame step moves
one pair. The start fix (#646) still watches each seek. `docs/re/demo_playback.md`, "Jumps that land aligned". Wiki:
Demos-and-the-demo-viewer.

### 2026-12-14 · maintainer · A watched demo compares its splits like a live run
**Decision:** Watching a demo has to show the splits against the comparison picked in Compare
against (PB, WR, best segments or a board run), the same as a live attempt, coop per-player
pills included, and stay right through skips and seeks.
**Means:** #1128: a watched demo's splits are the ones the client wrote into it while recording
(its Plugin Demo Data timer entries, `demos::recorded_splits`), so they no longer depend on the
chamber's split set being replayable from positions, which only a set of zones is. A demo the
client didn't record still has its splits replayed as before.

### 2026-12-14 · maintainer · The coop ghost shows where the compared run really was
**Decision:** The maintainer reported that in coop CM runs the ghost ran far ahead of where the
compared run actually was, while the single player ghost looked right. In coop the ghost must line
up with the compared run from its start, so a run identical to it keeps the ghost on the player,
and each player's ghost must follow that player's own run.
**Means:** #1132: a coop board run's demo is placed on the run's own clock, its positions at the
ticks of the player's commands from the tick the run's timer started (`ghost::coop_run_start`,
`ghost::coop_demo_samples`), instead of counting the run's time back from the demo's end, which
started the ghost 15 to 40 ticks into the run. A demo of the other robot never races.
`docs/re/ghost.md` ("Where a coop run sits in its demo") has the evidence; `p2sr_status` says how
far the ghost is from the player (`tests/game/ghost_coop.cfg`).

### 2026-12-14 · maintainer · Coop HUD splits keep the solo width and only show deltas as deltas
**Decision:** From a coop run's screenshot the maintainer asked that the HUD split table stay as
wide as in solo with both players' pills and long names, that rows the comparison never reached
(no time for either player) be hidden unless this attempt reaches them, and that the delta
column only ever hold a delta: a row's delta is when both players reached the split minus the
comparison's time for both, a split not reached yet shows the comparison's time as a target
under Time and nothing under Delta, and each pill shows only that player's own delta.
**Means:** #1127: the pills move to a compact line under the split's name in the HUD and the
finish screen's Splits tab (`.split-pills`, `.split-time.target` in `components.rcss`); the
400dp coop floor goes, and the partner column hides while pills show. A pill without a delta
(not reached, or no comparison split) shows a dash instead of a time; this applies to solo
rows' Time/Delta columns too, so every screen reads the same. Wiki: Coop,
Timer,-splits,-comparisons-and-the-ghost.

### 2026-12-14 · maintainer · Dialogue mute is allowed in runs
**Decision:** The maintainer allowed dialogue mute in runs. It only silences the voice lines,
which keep playing at volume 0, so scenes, captions and timing don't change.
**Means:** #1131: `dialogue_mute` goes from `pending_approval` to `allowed` in the feature table,
so it no longer marks a run pending approval; `docs/verification.md` updated.

### 2026-12-12 · maintainer · Practice mode shows and saves no golds
**Decision:** The maintainer asked that golds (best segments) stay out of Practice mode:
savestates, noclip, timescale, teleports and the recorded partner make a practice segment
meaningless. A practice attempt shows no gold styling, gold values, new-gold count, time save or
sum of best, and saves no gold; Run mode is unchanged and saved golds stay.
**Means:** #1111: `Timer::shows_golds` decides by the mode an attempt starts in (the mode now
before any attempt); `measure` gives a practice attempt's splits no gold and no new gold,
`chamber_sum_of_best` is no_time, the HUD's time save for splits not reached yet is a dash, and
the CM finish screen hides the Gold and Time save columns and the sum of best and says "<n>
splits". Time saves are hidden by the same rule, since they come from the golds. Saving was
already practice-proof: an attempt in practice never counts (#656). The fullgame timer is left
as it is (out of this issue's scope). Wiki: Timer,-splits,-comparisons-and-the-ghost,
Challenge-mode.

### 2026-12-12 · maintainer · Unapproved modpacks load in Run mode as pending approval
**Decision:** The maintainer relaxed the moderators' modpack rule from 2026-12-11. In Run mode a
modpack that isn't on the approved list now loads and marks the run pending approval, the status
other features the verifiers haven't approved yet have, instead of being taken out and making
the run not legal. A modpack that changes collision (holds a `.phy`) still stays out of Run mode
unless approved, since collision changes gameplay; Practice mode loads every modpack, those with
collision files too.
**Means:** #1110: the scan marks a pack's first `.phy` (`m_physics_file`) instead of refusing
it, `run_mounts` leaves out only unapproved packs that change collision, the badge ("Run ·
modpack not approved"), `p2sr_status` and the pre-run check ("Modpack pending approval", only
shows) treat the rest as pending approval and `counting_reasons` lets the attempt count. Replaces
"Only approved modpacks load in Run mode" (2026-12-11) and the 2026-12-02 rule that a modpack
with a `.phy` never mounts. `docs/re/modpacks.md` and `docs/verification.md` updated. Wiki:
Mods-and-modpacks, What-counts-as-a-legal-run.

### 2026-12-12 · maintainer · Tools that act when used get rows that do what their bind does
**Decision:** The maintainer clarified #1089: the tools that act only when used (noclip,
timescale, segment loops, the recorded partner, savestates, bookmarks, custom EHM, the trigger
editor) keep a menu control, so a player can use them with nothing bound. Each control shows the
tool's live state and runs the same action as its bind; no "feature enabled" setting comes back.
Separately, everything that only works in Practice is greyed out outside Practice, in Session
settings and in Settings: dimmed, inert, value kept, with one note per section or panel and a
Switch to Practice button.
**Means:** #1102: `SettingsModel::set_row_tool` gives a row a tool's state and action (a toggle)
or icon buttons beside it (Save and Load on the slot rows, Set on the EHM serial). The tool
toggles' settings (`tool_*`) are only the rows' places and are never read. A setting that belongs
to a `practice_only` feature without being its row is listed in `FeatureSettings`'
`owned_settings` and locks in Run mode with its feature; each Settings section holding some gets
the note and Switch to Practice on its heading.

### 2026-12-12 · maintainer · Every board scrolls the whole board, pictures paced
**Decision:** Every board list scrolls through all the runs the client has cached, through the
same row window the finish screen uses; no screen keeps a top ten plus the player's neighbours.
Every runner's picture loads as rows come near the view, without ever hitching the game: Steam
asks, picture copies and texture uploads are spread over frames with a small fixed budget, the
picture cache has a hard cap and frees pictures far from the view first, and nothing runs per
frame while idle.
**Means:** #1097: the chamber panel's Board tab (browser and pause menu) binds a window of the
board through `ui/elements/row_window.*` with My PB and WR jumps; board actions take a place on the board
instead of a panel row; `ui/render/avatar_cache.*` loads at most `loads_per_tick` pictures a frame and
keeps up to `capacity`.

### 2026-12-12 Â· maintainer Â· Board scrolling must not hitch: rows recycled, tips shared
**Decision:** A frame that moves the board's window may not hitch the game. During a fast scroll
through 500 runs no frame should cost much more than idle (about 2 ms over it at p95, under about
8 ms at worst) on any board view. Rows are recycled rather than rebuilt, the window slides a few
rows a frame, and icon button tips become one shared element per document instead of a hidden
tip in every button; that is an implementation change, their look stays the same.
**Means:** #1097: `ui/elements/row_window.*` slides the window `row_window_step` rows a frame and binds each
place in a fixed slot (`row_window_slot`), so only rows coming into view change; rows sit absolutely
placed in a box as tall as the board. Vendored RmlUi gains layout boundaries
(`third_party/rmlui/P2SR_PATCHES.md`), so a rebound row lays out alone. `<icon-button tip="...">`
(`ui/elements/icon_button.*`) replaces the per-button `.icon-tip` markup on every screen.

### 2026-12-11 · maintainer · Dialogue mute is a native Settings row
**Decision:** Muting the voice lines (GLaDOS, Wheatley, the announcer, Cave Johnson, the cores and
the potato) is a row in Settings, done inside the engine's mixer rather than through
`snd_setmixer` and `snd_disable_mixer_duck` commands wherever that's possible. It changes only
what is heard: scenes, captions and their timing stay as they are, and switching it off mid-line
brings back the rest of the line. It counts as `allowed` only if it does exactly what the
approved console route does; otherwise it is `pending_approval`.
**Means:** #1060: the `dialogue_mute` row (Audio page, Volume section), `engine/assets/mixgroup_mute`
(the voice channels painted at volume 0 and left out of ducking) and
[re/dialogue_mute.md](re/dialogue_mute.md). It doesn't equal the console route (which leaves the lines
faintly audible at 1% and turns off all ducking, including the tractor beam, gel and music
layers), so it is `pending_approval` and listed for the verifiers in [verification.md](verification.md). The
wiki's Audio page names it.

### 2026-12-12 · maintainer · Coop splits compare each player, shown as colour-only pills
**Decision:** In coop, each split row compares every player against the same player's split in
the comparison (PB, WR, best segments or a chosen board run). The row's time and delta are for
when both have reached it. Each player's delta sits in a small pill after the split's name, told
apart by colour alone: a blue pill for Blue and an orange one for Orange, never a letter, always
blue first. The pills are tinted, their delta keeps its sign and stays legible. A split only one
player has shows that player's pill only. Before a player reaches a split, their pill shows the
comparison's time dimmed, or a dash.
**Means:** #1101: `timer::build_player_comparison` and `timer::row_players`, a player's own
segment from the last checkpoint both passed (`player_segment_start`, golds included), the
`.player-pill` theme component, the HUD's split rows and the finish screen's Splits tab. The
wiki's Timer and Coop pages say so.

### 2026-12-12 · maintainer · A friend badge on the picture, not a tinted row
**Decision:** A Steam friend on a board is marked by a small badge on the corner of their
picture (about 40% of its size, with a tooltip "Steam friend"), per player on coop rows, not by
tinting the row. Every runner's picture loads, friend or not.
**Means:** #1091 follow-up: the finish screen's friend row tint is removed, `board.rcss` has the
badge, and non-friends on the finish screen get their pictures (their Steam id was not read).

### 2026-12-12 · maintainer · Steam profile pictures on every board row
**Decision:** Every board row, single player included (the chamber panel's Board tab, the finish
screen's Top and Around me, anywhere a runner's name appears on a board), shows the runner's
Steam profile picture instead of a coloured square, once it loads. Until then, and for a runner
with no Steam picture, the neutral square stays. A picture fades in and is freed when its screen
closes.
**Means:** #1091 moves the coop lobby's avatar cache to `ui/render/avatar_cache.*` so the lobby and the
boards share it, asks Steam for a stranger's information before reading their picture, and adds
the picture to solo and coop rows in `board.rcss`, the chamber panel and the finish screen.

### 2026-12-12 · betsruner · Open layout for the challenge mode finish screen

**Decision:** Keep the completed run visible while players compare friends' times and
choose a chamber. Use one open layout with a shared header and action row.

**Means:** The chamber list stays beside the Leaderboard and Splits tabs. Selecting a
chamber updates the board and Play action. The header and Splits stay on the completed
run. The chapter title aligns with the chamber numbers and the chevron with the PB
times. The table shows gaps beside each time and omits the repeated comparison below it.

**Decision:** Use one scrollable leaderboard with fixed column headings. Highlight
friends, allow filtering to friends and provide jumps to the PB and world record.

**Means:** Settings under Leaderboards offers Around my PB, World record and Friends
only as starting views. The default centres the PB and falls back to the top when the
player has no PB. Using the controls on the results screen leaves the preference intact.

### 2026-12-12 · maintainer · Screens fill the width again; a larger Settings nav; one-line coop board rows
**Decision:** The width caps of the entry below went too far and left empty space. The scale and
the fixed side panels stay, but the lists, the Settings page and the Fullgame card take the width
beside them again; gaps are closed by column widths, not caps. Only the ultrawide app frame stays
capped. The Settings navigation was too small and now uses the body-l size on taller rows in a
wider column. A coop board run is one row, as on the boards website: both players side by side,
each with an avatar, a name in their robot's colour and their own Watch, then the date and the
time at the right. Practice with this partner becomes the target icon among the row's icon
buttons. The coop lobby fills the width and lists friends as compact one-line rows with an
Invite icon button.
**Means:** #1087 drops the list, Settings, Fullgame and coop caps, enlarges the Settings nav
(280dp, 16dp items on 40dp rows), widens the detail panel to 680dp so a coop run's names fit, rewrites the board rows in `board.rcss` for the chamber panel
and the CM finish screen, and adds the run's date to the board rows.

### 2026-12-12 · maintainer · One design pass over every screen, led by UX
**Decision:** The menus are reworked in one consistent pass instead of piecemeal fixes: one
system of scale, type, rows, buttons, tables, panels, cards, icon buttons, empty states and the
screen frame, applied to every screen, judged by what the player comes to each screen to do, how
fast the primary action is reached by keyboard and mouse, and what they need at a glance. Every
screen has to look right at every common resolution (720p to 4K, 16:10 and ultrawide), and a
screen that shows the same thing as another shares its component.
**Means:** #1087 writes the rules and a per-screen rationale in `src/ui/theme/README.md` (Layout
and UX rules), adds the shared `board.rcss` and the `.icon-slot` icon buttons, makes the pause
menu's Select chamber the CM browser's table and panel, and caps every screen at 2048dp on an
ultrawide.

### 2026-12-12 · maintainer · The menus grow fully with the height; fixed-width side panels
**Decision:** At 1440p the menus from the 1080p-based scale felt too small, and the CM browser's
detail panel took about half the screen with its table and board rows spread apart. The scale
now grows with the height above 1080p (1440p 1.33, 2160p 2; unchanged below, and the HUD keeps
its own), replacing the half-rate growth of the entry below. Side panels get a fixed width
instead of taking the rest of the screen, lists and settings pages are capped, and a table's
name column takes the spare room so numbers stay together. The board's icon buttons are
identical squares on one line. The main menu and pause menu are one composed block rather than
items at opposite edges.
**Means:** #1087 changes `ui_scale.h`, `browser.rcss` (600dp detail panel, list up to 1080dp),
the main menu, pause, Fullgame, coop lobby and Settings layouts, and the board rows.

### 2026-12-12 · maintainer · Run options in the Session settings panel
**Decision:** The run options a chamber panel offers (Ghost, Auto-restart, Record demo and Compare
against) should be changeable mid-session from the pause menu's Session settings, as a Run section
at the panel's top. They share the chamber panel's settings: one setting shown in two places,
never a copy, and they stay in the chamber screens. They are run preferences, so they are saved.
**Means:** #1088 adds shortcut rows to `session_rows.h`: kept rows that stay in the Settings list
(their one home, with the same label) and also show in the panel's Run section. The PB ghost row
becomes kept and moves back to Settings under Challenge mode; the panel's Ghost section is gone.
A kept row is the config's own, so a choice (Compare against) works on the panel. The wiki's
Settings page describes the Run section.

### 2026-12-12 · maintainer · No on/off row for tools that only act when used
**Decision:** A feature that does nothing until the player invokes it (a bind, a key or a button)
gets no on/off switch in Settings or on the Session settings panel; switching it off would only
make its own bind refuse. It is always enabled at its feature table default. In Run mode a
practice_only one is simply unavailable and its bind or button says so with the practice tools'
Run-mode message. Rows whose switch changes something on its own (an overlay, a fix, an
always-running behaviour, a performance fix) keep their switch.
**Means:** #1088 removes the rows for savestates, bookmarks (teleports), noclip, timescale,
segment loops, custom EHM, the trigger editor and the recorded partner. Their tuning rows (slots,
practice timescale, loop splits, the recorded partner's options) stay. Old saved `feature_<name>`
keys for them are kept in the file but no longer read; `p2sr_status` and `p2sr_feature` still list
the features. `docs/triggers.md` and the wiki pages that named the rows were updated.

### 2026-12-12 · maintainer · Interface scale from 1080p, big primary navigation, quiet board rows
**Decision:** The UI's scale is based on a 1080-pixel-high screen (1 px per dp) instead of 900.
Above it the UI grows at half the height's rate (1440p about 1.17, 2160p 1.5); below it it shrinks
with the height but not under 0.8, and layouts make room instead of text getting smaller. Players
can override it with an Interface scale setting under General (Auto, or 80% to 150%). One shared
helper sets it for the menus, the screens and the HUD editor's own panels and toolbar. The in-game
HUD and the HUD editor's frames over it keep the old height / 900 scale, so the layouts and sizes
players tuned never change. Primary navigation (the main menu's destinations, the pause menu's entries) is the one
place that stays big and confident (about 21dp labels on 54dp rows with 24dp icons); Quit and Exit
stay small links, and panels and tables keep the denser sizes (16 to 20dp panel padding, 20dp card
titles, 40dp hero times, compact toggles). Board rows in the detail panel show their actions
(Compare, Watch, Video) as small ghost icon buttons at the row's right, as on the finish screen's
board, each with a tooltip, the compared run's in the accent, and the keys in the footer.
**Means:** #1076 adds `src/ui/ui_scale.h` (`ui_scale_for`, `ui_dp_ratio`, `ui_hud_dp_ratio`), a
separate RmlUi context for the HUD elements (every data model is in both), the theme's
`.icon-button.ghost`, and the `interface_scale` setting on Settings > General > Interface.

### 2026-12-12 · maintainer · In-play tools move to a Session settings panel
**Decision:** The tools a player uses while playing (funnel into portals, noclip, timescale,
savestates, bookmarks, EHM, the trigger view and editor, the PB ghost) leave the main Settings
menu for a Session settings panel opened from the pause menu. Their values last until the game
restarts; only the rows the panel marks as saved keep their value. The pause menu's Edit
triggers entry goes away, and the trigger editor opens from the panel.
**Means:** #1079 adds the panel, a `SessionRows` table that holds the session values as config
overrides and puts the rows back to their defaults at start-up, and a "Saved" tag on the rows
that persist. Binds, conditions and Run mode behave as before. The coop spawn fix stays an
always-on fix with no row (decision of 2026-12-03) until the maintainer says otherwise.

### 2026-12-12 · maintainer · The CM finish screen: level select, run summary and boards in one window
**Decision:** The challenge mode finish screen does three jobs at once: choosing the next
chamber, summing up the run and comparing with the boards. It is one opaque window with a shared
header, three columns split by dividers (level select, run summary, board) and an action bar
as its footer: Restart (the default, so Enter-mashing restarts), Next, Watch my demo and Main
menu. The board has Top and Around me, where Around me places this run at its rank among its
neighbours; a Friends tab appears only once friends data exists. Everything works from the
keyboard. At 1280 px wide and below the board is a tab beside the run summary and the level
select shows names and PBs only. Coop uses the same screen with the coop chapters and boards.
**Means:** #1078 rebuilds `src/features/challenge_mode/cm_finish_screen` and `src/ui/screens/cm_finish`,
reusing the browser's chapter tabs, chamber table, board cache and board demo playback. Main menu
replaces Chamber list, so the finish screen no longer opens the session's chamber list.

### 2026-12-12 · maintainer · Menu rows, focus on rounded surfaces and short lists
**Decision:** Menu-style rows show one line, the label. A row's state is a short muted tag at
its right, and what a row does goes in the footer for the focused row. Rounded surfaces (cards,
panels, the Continue card) show focus as their own border in the accent, following their radius;
only square list rows use the left line. HUD panels, chips and the HUD editor's frame use the
menus' radius tokens, with outlines concentric to what they surround. Short lists that can't fill
the screen get taller rows and larger type and hug their columns, with the detail panel taking
the freed width; long lists such as Demos keep the dense rows. Table headers share their
column's alignment.
**Means:** #1076 adds `.menu-tag`, `.focus-area` / `.card.focused` and `.table.roomy` to the
theme, and the browsers' `.list` / `.detail` split in `browser.rcss`.

### 2026-12-12 · maintainer · The UI is a desktop app: one set of theme tokens, desktop density
**Decision:** The menus target a desktop player at 1920×1080 and above, not a tablet: compact
rows and buttons, less empty padding and a layout that uses a wide screen, with a clear
hierarchy. Every screen takes its sizes, radii, borders, type and selection style from the
theme's tokens instead of its own values; a missing token is added to the theme once. Lower
resolutions (1280×720, 1024×768) still fit and stay readable through the dp scale, without a
separate layout.
**Means:** #1076 adds the shared screen frame (`.screen-header`, `.screen-body`,
`.screen-footer`) and desktop sizes to `src/ui/theme` (40dp buttons, 36dp controls, 40dp rows,
a 3dp selection line, a 20 / 24 / 18dp title scale) and moves the main menu, pause menu, loading
screen, mode browsers, demos, coop lobby, Settings and the detail panels onto them.
`src/ui/theme/README.md` lists the tokens. Motion and behavior are unchanged.

### 2026-12-11 · betsruner · Extend the menu refresh across the client
**Decision:** After reviewing the second pass locally, the contributor approved including it
in the existing menu pull request while it is open.
**Means:** #1076 extends the main and pause menu design to the mode browsers, Settings pages,
editors and dialogs. Keep their controls, shortcuts and behavior intact.

### 2026-12-11 · betsruner · Simplify the menus and coordinate game tests
**Decision:** The contributor wants the menus to feel more specific to speedrunning and less
cluttered. Coordinate any Portal 2 launch for this work with the renderer overseer so the game
doesn't run alongside a capture.
**Means:** #1075 gives the main menu shorter entries and groups the last chamber, recent times
and session totals together. Menu and chamber rows share a selection mark. Check these changes
in the standalone UI sandbox, which leaves the game's capture queue free.

### 2026-12-12 · maintainer · Slow walk, fullbright and funnel into portals are Settings rows
**Decision:** three things players get from srconfigs become rows. Slow walk is a toggle with a
Slow walk speed number below it (0 to 175, default 84; 175 is the game's normal speed, so it can
only go slower), on Controls at the end of the game's Movement section. Fullbright is a toggle with a brightness number (0 to
1, default 0.1), on Video at the end of the game's Quality section. Funnel into portals (the game's own help into a portal)
is a toggle on Controls after them, in Movement, on by default. A row changes the game's value only while it differs from
the default, puts the player's own value back when it goes off and when the game quits, so the
game's config.cfg never keeps it, and acts again after the game's config and at every level
start. The speed and brightness rows only act while their toggle is on. Switching the funnel off
is banned in fullgame, coop and challenge mode runs, so it is practice only for now; allowing it in
runs of the categories that permit it is a separate decision by the verifiers. In a run, a
condition may not change a row that affects gameplay (slow walk, funnel) by itself at a map load:
the rules allow automatic changes of functional commands only in challenge mode before the attempt
starts. A key press is fine.
**Means:** #1059. `game_options/cvar_rows.*` sets and restores the cvars; the funnel is the feature
`funnel_into_portals` (`practice_only`, a table entry, no contract change). `FeatureSettings`
keeps the conditions of slow walk and its speed where they were in a run
(`gameplay_conditions_free`: Practice mode and challenge mode only), and the client's Movement and Quality
sections join the game's sections of the same name on those pages, after the game's rows: a client section
may join any game section of its page, not only the page's last (`GameOptionsModel::client_slots`; the
game page shows its own rows in two parts around the client's, `option_row.rml`). Wiki pages updated: Controls and Settings (Video).

### 2026-12-12 · maintainer · The game's pages show the client's rows; the portal gun rows go to Video
**Decision:** a client row belongs on the page a player would look for it on, and that includes
the game's own pages. Video, Audio and Controls can show client rows after the game's options,
with everything a row does on a client page: its menu with Only in and Bind, value binds, the
search and the keyboard focus. Both kinds of page use the same row model and the same row markup;
the row menu is not copied. The portal gun rows (No weapon sway, No shadows on the portal gun) move
from HUD & crosshair to Video, into a Portal gun section that the game's Portal gun field of view
leads. Video's Field of view section goes away: Field of view moves into Display.
**Means:** #1064. A layout page marks a game page (`layout_page_t::m_game`). `SettingsScreen`
keeps a second `SettingsModel` for the client rows of the game page that is showing
(`show_page_rows`). `screens/settings/settings_row.rml` holds the one row template that both
`settings.rml` and `game_options.rml` use. Setting names stay the same, so saved values,
conditions and binds still load. On a game page, client sections come after the game's own
sections; a client section with the same name as the page's last own section joins it under one
heading, the game's rows first (`GameOptionsModel::joined`). The wiki's Settings page lists Portal gun under Video.

### 2026-12-12 · maintainer · Temporary key remaps are a custom action step, done at runtime
**Decision:** a key that should do something else for a while is a custom action step, "Key does…"
(a key and a game action), never a rewrite of the game's binds. While the action is on, the client's
key hook takes that key's press and release before the game reads them and runs the game action in
their place; ending the action (a release, the next toggle press, an edit, a delete) lets go of
a remapped key still held. Nothing is written to binds or `config.cfg`, so a crash, an alt-tab or a
quit can't leave a key remapped. A remap is non-functional (`bind` is allowed in the rules), so it
works in runs, and each remapped press still does one action. Several steps are fine in one action,
and they are not the action's one game action.
**Means:** #1072: `KeyRemaps` (`features/custom_actions/key_remaps.h`), the step kind `key_remap`,
the editor's "Key does…" (a key capture, then the game actions), a filter on `KeyReleases`' input
hook (`engine/bridge/key_releases.h`), the wiki's Custom-actions page; unit tests (`custom actions key remap`).

### 2026-12-11 · maintainer · The client's console pauses and unpauses exactly as the stock one
**Decision:** The client's console pause must be the stock console's pause tick for tick: when the
pause lands, what runs while paused and the first tick after it, for every way of opening and
closing. Fullgame tricks such as Betsrighter on sp_a1_wakeup depend on it.
**Means:** #1062: `toggleconsole` closes the client's console through the stock path (hooked
`IsConsoleVisible` and `HideConsole`), the client's own close calls `HideGameUI` at once, and
`tests/game/console_pause_parity.ps1` compares both consoles per frame. `docs/re/console.md`.

### 2026-12-11 · maintainer · Paused time counts on sp_a1_wakeup only
**Decision:** In a fullgame single player run, time spent paused on sp_a1_wakeup is part of the
run's time, as the rules count it; a pause on any other map adds nothing. Verifiers need to see
those paused ticks.
**Means:** #1062: the fullgame timer adds Wakeup's paused frame time and reports it in
`p2sr_status` and the log; `docs/verification.md` lists the case.

### 2026-12-11 · maintainer · A HUD element keeps no room for a part an option hides
**Decision:** when an option hides a label, a row, a column or another part of a HUD element, the
element's natural size, and so the smallest size the editor allows, shrinks to what is still shown.
Changing the option still tweens the element to its new size.
**Means:** #1066: the readouts (angles, velocity, position, jump stats, coop connection and the
performance overlay) drop their values' reserved width and the line layout's room for a label when
"Axis labels" is off; the speed panel is 320dp wide only with its meter; the timer's width floor
applies only while the pace or the splits show. A test checks it (`hud hidden parts free space`).

### 2026-12-11 · maintainer · The client's chat is the only chat, with no switch
**Decision:** the client's chat feed and chat box always replace the game's; there is no
Client chat row and no way back to the game's own chat. Where the client can't hook the game's
chat (a signature missing) or the HUD is off, the game's chat stays and `p2sr_status` says why,
as before. A saved settings file that still has the old value loads without complaint and the
value is ignored.
**Means:** the General > Chat section and its row are gone, with the on/off code behind it; the
`chat_takeover` feature table entry stays. Wiki pages updated to match (#1068).

### 2026-12-11 · maintainer · Settings reads from the game's own settings to the client's
**Decision:** Settings is regrouped so the basic game settings come first (Video, Audio,
Controls), then the client's own pages in the order a runner reaches for them, then the mods,
General and About, and each row sits on the page a player would look in. A page added later takes
its place by adding its id to one order list.
**Means:** the navigation, search results and the Page Up / Page Down turns follow `nav_order`
in `features/settings/settings_layout.h`: Video, Audio, Controls, HUD & crosshair, Timer & splits,
Demos & boards, Practice, Triggers, Custom actions (#1061), Performance, Mods, Modpacks, Mod
settings, General, About. Prevent EHM moves to the EHM section on Practice. Rows keep their
setting names, saved values, binds and conditions (#1058). The wiki's Settings page lists the
order.

### 2026-12-11 · maintainer · Players build custom actions instead of writing scripts
**Decision:** rather than a scripting language like SAR's config+, a player makes their own
actions on a Settings page out of the client's base actions (Settings rows, game options and one
game action) and binds them on the Controls page like any other key. Each step obeys its row's
range, Run mode, practice_only and conditions as if set by hand; an action has at most one game
action, because the rules allow one action command per key press; an action runs only on a key
press. For this issue the design went into the PR for the coordinator's review instead of waiting
for approval on the issue first.
**Means:** #1061: `features/custom_actions/` (the model, apply and restore for Each press, Toggle
and While held, storage in the hidden `custom_actions.list` setting, the `+p2sr_action <id>` bind,
which names a stable id so a rename keeps the keys), the Settings page Custom actions, and a
Custom actions sub-section on Controls. The wiki has a Custom-actions page, linked from Settings.

### 2026-12-11 · maintainer · A development build can go back to a real build from the menu
**Decision:** a player running a development build may pick, from the menu, to install the newest
published release, or the newest pre-release when pre-releases are included. A development build
still never checks for updates or installs one on its own.
**Means:** Settings > General > Updates shows an "Install <version>" button on a development build
(with the update check on), which asks once, then downloads and verifies the package like any
update (release key only). The staged update is marked as the player's choice, and the boot
installs it at the next start only because of that mark (#1054). The wiki's Settings page says so.

### 2026-12-11 · maintainer · A development build's run badge is never legal
**Decision:** a development build signs its demos with the development key, which verifiers don't
accept, so a run on one can't be legal. Its run badge never says legal; practice mode and release
builds stay as they are.
**Means:** #1055: `reason_t::development_build` (set once at start from `update_check::dev_build`
on the client's own version) makes the badge "Run · not legal". Like test mode it only shows: it
doesn't stop attempts saving or hold a run start. The pre-run check lists it, and the wiki's
What-counts-as-a-legal-run page names it.

### 2026-12-11 · maintainer · Every release comes with a short changelog
**Decision:** each new release should tell players what changed, in a simple list. The maintainer
also had 0.1.0-beta.2 published straight away instead of stopping at the draft.
**Means:** `CHANGELOG.md` gets a section per version (New, Changed, Fixed; player-visible changes
only), written from the merged PRs before tagging. The release workflow opens the notes with it
and fails a tag that has none. docs/releasing.md, "Cutting a release", step 3.

### 2026-12-11 · maintainer · A coop guest's bookmarks are built now, through the host
**Decision:** The maintainer asked for #1040, filed earlier as "for later", to be built now: a
coop guest's bookmarks work through its host. Its rules stand: Practice mode on both sides, a
host on a P2SR client new enough to take the request (an older or stock host leaves the guest's
bookmarks unavailable with the reason shown), a host Settings row that refuses its guest's
loads, and no console spam (link settings read only from a guest that set them, detail lines
behind Console > Show client details).
In review the maintainer also ruled out any limit on how many bookmarks a guest can load in one
connection, so the request can't spend the per-connection userinfo budget.
**Means:** #1040: coop protocol 4 adds the guest's requests, a command the host's server runs
(`p2sr_coop_ask`, docs/re/coop.md), and the host's `teleport` answer line; Settings > Practice
tools > Guest bookmarks on the host; the wiki's Practice, Coop and Settings pages.

### 2026-12-11 · maintainer · The client's console chatter goes behind one Settings row
**Decision:** The client keeps printing what a player needs: errors, a feature that failed or
switched off and why, the answers to commands the player ran, `p2sr_status` and other `p2sr_*`
command output. Everything else (status lines, per-event traces, debug detail) prints only
while one Settings row, Console > Show client details, is on; it is off by default, and a line
it holds back costs a flag check and no formatting. The gate is one shared helper, not a check
repeated at each line.
**Means:** #1036: `console_detail` and `console_detail_line` in `engine/console.h`, the
`console_details` setting added by the core, game tests that read such lines hold the row on
(`+p2sr_setting_on console_details`); docs/style.md (Console) and docs/testing.md say so.

### 2026-12-11 · maintainer · A player's own `record` demo is signed where the engine wrote it
**Decision:** The maintainer allows one narrow exception to the rule that the game install is
never modified: the client may finish a demo file the engine itself just wrote, by appending its
signature, even when the player's `record` put it in the game folder. Nothing else in the game
folder is ever written, replaced or deleted. The client's PLUGIN_DATA name stays "P2SR".
**Means:** #1018: the signing of `record` files in place stays; AGENTS.md ("Never modify the
game install") and plan section 2 name the exception.

### 2026-12-11 · maintainer · Demos follow the moderators' Plugin Demo Data format
**Decision:** The client's demo data moves to the speedrun moderators' Plugin Demo Data format,
with the client as the one writer and signer that format gives SourceAutoRecord: it writes the
loaded-plugin record and the single signature block, and native mods write their own data
through it. The maintainer approved an append to the mod API for this (1.2).
**Means:** #1018: SAR's older layout and the CRC/stamp-field seal are gone; every demo file the
game records is signed when it closes. `sdk/p2sr_mod.h` 1.2 (docs/contracts.md,
docs/modding.md), the layout in docs/verification.md, the validator in `tools/demo_validator`.

### 2026-12-11 · maintainer · The client's console pauses like the stock console, always
**Decision:** At the speedrun moderators' request, which the maintainer approved, opening the
client's console in a level pauses the game exactly as the stock console does, with the same
pause and timing, not an Esc-style pause. Fullgame runners need it for tricks such as Betsrighter.
The maintainer wants it as the only behaviour, with no Settings option.
**Means:** #1016: the console's opening runs the stock console's own GameUI activation (from the
console key's own bind in a running level), no menu shows over it, and closing the console
resumes. No Settings row. `docs/re/console.md` and the wiki's The-menus page say so.

### 2026-12-11 · maintainer · A player Steam reports as not logged on is dropped
**Decision:** At the speedrun moderators' request, which the maintainer approved, the Steam logon
fix no longer keeps a player Steam reports as not logged on. The moderators can't approve anything
that might help a copy of the game without a valid Steam logon. It still keeps a player through
the server's Steam connection failing and through Steam answering too late.
**Means:** #1015: `keep_steam_logon` ignores deny reasons 11, 12 and 13 only, on the host and the
guest; reason 3 drops as in the game. `docs/re/server_fixes.md` and the wiki's Settings and
What-counts-as-a-legal-run pages say so.

### 2026-12-11 · maintainer · The crosshair settings lock while a map is loaded
**Decision:** The speedrun moderators asked that the crosshair can't change during a run. The
maintainer chose a wider rule than Run mode only: in every mode the crosshair and portal
indicator settings are locked while a map is loaded and are changed only from the main menu. The
Settings rows show as locked with a note saying so, a bind or command that would change one is
refused with one console line, the pictures folder isn't read again in a map, and what was in
force when the map loaded stays until it unloads.
**Means:** #1012: `FeatureSettings::lock_section` locks the Crosshair section from map load to
level end; `p2sr_feature`, the setting binds and the hold binds are refused with the note; the
crosshair lists its folder only at the menu. Game tests that change the crosshair in a map turn
the lock off with the test-only `p2sr_test_crosshair_lock 0`. Wiki: Settings.

### 2026-12-11 · maintainer · Only approved modpacks load in Run mode
*Replaced on 2026-12-12 by "Unapproved modpacks load in Run mode as pending approval" (#1110).*
**Decision:** The maintainer approved working on the speedrun moderators' modpack request: any
modpack keeps loading in Practice mode, but Run mode loads only modpacks the moderators
approved, identified by the exact content of their files. Switching to Run mode takes the
others out; whatever is mounted is checked anyway, and an unapproved one makes the run not
legal and keeps the attempt from counting.
**Means:** #1013: an approved list of modpack manifests compiled into the client (empty for
now), Run mode unmounting and refusing the rest, the badge, the pre-run check and
`counting_reasons` treating a mounted unapproved modpack as not legal; this replaces the earlier
rule that modpacks only mark a run as not verified while loaded. Recording modpacks in demos
waits for #1018. `docs/re/modpacks.md` and `docs/verification.md` updated.

### 2026-12-11 · maintainer · The speedrun moderators' Settings requests are done
**Decision:** The maintainer approved working on the speedrun moderators' feedback issues. Their
first asks the client to let players switch off the Steam logon fix and the frame time uncap, to
allow the partner view rate in Run mode only at 0 or from 30 up, and to make one frame in
flight the render queue's default until more tests are in; it also suggests clearer wording
for the frame limiter.
**Means:** #1011: `keep_steam_logon` and `frametime_uncap` get rows under Fixes (still on by
default), replacing the earlier rule that fixes which only correct the game have no row for
these two; `partner_view_fps` gets a Run mode minimum of 30 and `frame_queue_depth` defaults
to 1 (both approved feature-table changes, `docs/contracts.md` updated); the frame limiter's
description says it never adds catch-up frames.

### 2026-12-11 · maintainer · No coop setting spam; less console output from the client
**Decision:** The maintainer saw a coop host's console fill with thousands of the engine's
"unknown user setting" lines and wants that fixed. More broadly, the client should print less to
the console, or put its output behind a toggle.
**Means:** #1035: from coop protocol 3 every client sets each link setting to its "none" value
before it connects, and a host reads them only from such a guest. #1036 tracks reducing the
client's own console output or making it switchable.

### 2026-12-11 · maintainer · A short decisions index, an archive on demand, short reports
**Decision:** The maintainer wants agents to use fewer tokens without doing worse work. The
decisions log had grown too large for every agent to read in full before each task, so it is
split: a short index of the decisions still in force, which every agent reads, and an archive of
the full entries, opened only when a task touches their area. Agents also end their work with a
short report rather than a long one.
**Means:** #1033: every earlier entry moved unchanged to `docs/decisions-archive.md`; this file
keeps new entries in full and one index line per decision in force. AGENTS.md ("Read first" and
"Write down what your human says") points at the index and says when to open the archive.

---

## Index of decisions in force

One line per decision or group of related decisions, linked to the newest full entry behind it;
dates in "(also …)" are older archived entries the line also sums up. A reversed or
replaced decision appears only in its current form.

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

### Testing in the game
- Tests run hidden, muted, unfocused, never take input; scripts start Steam and wait for sign-in. [11-30](decisions-archive.md#2026-11-30--maintainer--the-test-scripts-make-sure-steam-is-up) (also 11-27)
- Test copies bind to loopback, never transfer files with a server, keep LiveSplit off and skip the unfocused sleep. [12-06](decisions-archive.md#2026-12-06--portalrex--test-copies-never-transfer-files-with-a-server) (also 11-30, 12-06, 12-02)
- Test content may be read from game files into the test's own data folder; never touch the maintainer's data. [12-03](decisions-archive.md#2026-12-03--maintainer--test-content-may-come-from-the-games-files-never-into-the-game-folder)
- Coop is tested with two hidden copies (`coop_test.ps1`). [12-05](decisions-archive.md#2026-12-05--maintainer--coop-is-tested-as-real-online-coop-not-only-splitscreen)
- `p2sr_test_drive` (test mode only) drives a player from a demo as steadily and exactly as the runner. [12-09](decisions-archive.md#2026-12-09--maintainer--test-mode-can-drive-a-player-from-a-demo-showcase) (also 12-09)

### Code, engine and contracts
- Game objects use SDK names through typed fields; virtual calls through the `Virtual`s of its class in `src/source_sdk/`. [12-04](decisions-archive.md#2026-12-04--maintainer--game-objects-use-the-sdks-names) (also 12-04, 12-01)
- `client.cpp` keeps install order and rows, each area's wiring has its own file; undoing a patch never writes into an unloaded module. [12-01](decisions-archive.md#2026-12-01--maintainer--the-clients-wiring-is-split-by-area-and-binds-members-in-one-line) (also 12-01)
- Screen events run on the game thread through one shared queue. [12-02](decisions-archive.md#2026-12-02--maintainer--every-screen-event-runs-on-the-game-thread)
- Approved contract changes: 64 listeners per event, `client_shutdown`, coop level timing, `crouch_fly`, `m_run_minimum`. [12-02](decisions-archive.md#2026-12-02--maintainer--each-event-takes-up-to-64-listeners-contract-539-approved) (also 11-30, 12-01, 12-03)
- Approved: no setting profiles (config v2), config overrides, `choice` settings, store board PBs, PB history, `reset_segments`, `import_board`. [12-01](decisions-archive.md#2026-12-01--maintainer--settings-are-the-same-in-every-game-mode) (also 11-29, 11-30, 12-02, 12-03)
- Approved: `Ui` HUD anchors and sizes, `set_hud_element_style`, `remove_screen`, mod stylesheets; mod API 1.1 timer events. [12-02](decisions-archive.md#2026-12-02--maintainer--the-ui-styles-any-hud-element-contract-512-approved) (also 11-29, 11-30, 12-05)
- stb_image may be vendored for PNG pictures. [12-06](decisions-archive.md#2026-12-06--maintainer--a-png-decoder-library-may-be-vendored)

### Release, install and update
- Releases are drafts from `v*` tags; the release key is the `P2SR_DEMO_SIGNING_KEY` secret. [12-01](decisions-archive.md#2026-12-01--maintainer--release-packages-come-from-a-version-tag-as-a-draft) (also 12-10)
- The client updates itself from signed releases, pre-releases only for a player who turns them on; the check sends nothing about the player. [12-11](decisions-archive.md#2026-12-11--maintainer--the-client-updates-itself-pre-releases-included-until-the-first-full-release) (also 12-02)
- Own shortcuts start the client; Steam's entry is untouched; players never add `-vulkan`. [12-02](decisions-archive.md#2026-12-02--maintainer--the-client-starts-from-its-own-shortcut-not-portal-2s-launch-option)
- Dev builds report `0.0.0-dev.<count>+<hash>`; desktop icons on a dark tile, menu logo bare. [12-07](decisions-archive.md#2026-12-07--maintainer--dev-builds-say-which-commit-they-are) (also 12-02, 12-01)
- The Vault and Container Ride saves ship, pinned by hash; no custom saves. [12-01](decisions-archive.md#2026-12-01--maintainer--the-approved-run-saves-ship-with-the-client)
- The game always draws through the client's DXVK, loaded from the client folder, pinned and fetched by script; no switch. [12-29](#2026-12-29--maintainer--the-client-always-draws-through-its-own-dxvk) (also [12-01](decisions-archive.md#2026-12-01--maintainer--p2boosts-dxvk-is-an-option-loaded-from-the-client-folder))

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
- Fixes that only correct the game have no Settings row, except the Steam logon fix and the frame time uncap ([12-11](#2026-12-11--maintainer--the-speedrun-moderators-settings-requests-are-done)); the coop stats popup needs no verification. [12-01](decisions-archive.md#2026-12-01--maintainer--settings-switch-categories-in-place-number-fields-take-typing-placement-stays-in-the-hud-editor) (also 12-03)

### Performance and loading
- Performance fixes stay on by default. [12-02](decisions-archive.md#2026-12-02--maintainer--performance-fixes-and-newer-dxvk-stay-on-by-default)
- Loads run uncapped; no frame time floor above 1000 fps; "Don't sleep when unfocused" row. [12-01](decisions-archive.md#2026-12-01--maintainer--loads-run-uncapped) (also 12-02)
- The client's own loading screen, on the game's one device. [12-01](decisions-archive.md#2026-12-01--maintainer--the-loading-screen-doesnt-wait-for-the-game-thread) (also 11-30)
- Lean mounts are dropped. [12-01](decisions-archive.md#2026-12-01--maintainer--lean-mounts-are-dropped)
- Searching, Settings category switches and first page visits never stall a frame. [12-08](decisions-archive.md#2026-12-08--maintainer--searching-never-freezes-the-menu) (also 12-09)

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

### Settings, binds and console
- Settings hold player choices only and are the same in every mode; remembered values are hidden settings; frame cap 30 to 999. [12-01](decisions-archive.md#2026-12-01--maintainer--settings-hold-player-choices-only-options-the-game-forgets-are-kept) (also 12-01)
- Balanced pages, each one scrolling list with a scroll spy, game options pages included; switches sit with their settings. [12-08](decisions-archive.md#2026-12-08--maintainer--settings-pages-are-balanced-scroll-lists-row-buttons-become-icons) (also 12-08, 12-01)
- Every gameplay key is a game bind set on Controls, any key, several per action; number keys get toggle and hold modes. [12-08](decisions-archive.md#2026-12-08--maintainer--binds-is-part-of-the-controls-page) (also 12-01, 11-30, 12-08)
- Full keyboard use; Key & conditions opens by right click or Shift+Enter; rows take conditions, binds and search. [12-09](decisions-archive.md#2026-12-09--maintainer--key--conditions-opens-on-right-click-no-button) (also 12-08, 12-03)
- Number fields take typing; HUD placement only in the editor; controls never jump; mods by manifest name. [12-01](decisions-archive.md#2026-12-01--maintainer--settings-switch-categories-in-place-number-fields-take-typing-placement-stays-in-the-hud-editor)
- Both fields of view held across restarts (portal gun FOV with no switch); portal visibility and save screenshot rows off; Render scale, Brightness, Intensity rows. [12-01](decisions-archive.md#2026-12-01--maintainer--the-client-remembers-both-fields-of-view-across-restarts) (also 11-30, 12-02)
- Our own console replaces the game's: a top bar, selectable, paste, completion, arrows walk suggestions; in a level it pauses like the stock console ([12-11](#2026-12-11--maintainer--the-clients-console-pauses-like-the-stock-console-always)). [12-01](decisions-archive.md#2026-12-01--maintainer--our-own-console-replaces-the-games) (also 12-01, 12-08)
- `developer 1` always on, no penetration boxes; console rows in Settings, top left lines 0. [12-08](decisions-archive.md#2026-12-08--maintainer--the-console-developer-always-on-no-penetration-error-boxes-its-display-settings-in-settings) (also 12-08)
- The client's chat is the only chat, with no switch ([12-11](#2026-12-11--maintainer--the-clients-chat-is-the-only-chat-with-no-switch)); it draws its own feed and box, without key hints or the client's and mods' own lines. [12-10](decisions-archive.md#2026-12-10--maintainer--the-client-draws-its-own-chat) (also 12-10)

### HUD and crosshair
- Elements stay at their anchor at any size; one layout per mode, picked automatically. [12-01](decisions-archive.md#2026-12-01--maintainer--a-hud-layout-per-mode-picked-automatically) (also 11-30)
- Every element customizable (size, opacity, options); a picker adds elements; edit all layouts; the info bar keeps out of the way. [12-02](decisions-archive.md#2026-12-02--maintainer--every-hud-element-is-customizable-in-the-hud-editor) (also 12-03, 12-07, 12-01)
- Inputs, speed, Attempt, readouts and the performance overlay start off; Inputs shows the game's own inputs. [12-06](decisions-archive.md#2026-12-06--maintainer--a-lighter-default-hud) (also 12-02, 11-29, 12-06)
- Attempt element shows session and reset stats, no restart hint; the HUD works for the coop guest. [12-01](decisions-archive.md#2026-12-01--maintainer--the-hud-works-for-the-coop-guest) (also 11-28, 12-02)
- The stock CM timer is off by default; the stock CM stats and cheated-run popups never show. [12-02](decisions-archive.md#2026-12-02--maintainer--the-stock-challenge-mode-timer-gets-a-setting-off-by-default) (also 11-30, 12-02)
- Crosshair and indicator show only when the game's crosshair would; indicator off switch; colour tints pictures; size steps. [12-10](decisions-archive.md#2026-12-10--maintainer--the-crosshair-hides-by-the-games-own-rules) (also 12-09, 12-06)
- A hidden playback bar leaves nothing behind; the HUD it lifts tweens back. [12-09](decisions-archive.md#2026-12-09--maintainer--a-hidden-playback-bar-leaves-nothing-behind)

### Timer, splits, ghost and triggers
- Pick the comparison (PB, golds, WR, other players' board runs); new maps start clean; works on every chamber. [12-01](decisions-archive.md#2026-12-01--maintainer--board-run-and-wr-comparisons-work-on-every-chamber) (also 11-30, 12-01)
- Your PB is the faster of board and local; first start imports board data; the boards know the player from the menu. [12-01](decisions-archive.md#2026-12-01--maintainer--your-pb-is-the-faster-of-your-board-run-and-the-local-pb) (also 12-01, 12-02)
- Golds include the finish segment; a coop split pair is one checkpoint; board-run splits and sum of best exact. [12-09](decisions-archive.md#2026-12-09--maintainer--a-board-runs-splits-a-watched-demos-end-and-the-sum-of-best-are-exact) (also 12-04)
- Demo positions are the feet; a board run's zone splits and ghost follow the run's own clock. [12-09](decisions-archive.md#2026-12-09--maintainer--a-board-runs-ghost-runs-on-the-runs-own-clock) (also 12-01)
- A fullgame run's time is its demos' time; fullgame demos and categories, SLA only experimental. [12-01](decisions-archive.md#2026-12-01--maintainer--a-fullgame-runs-time-is-its-demos-time) (also 11-28)
- The finish panel pauses the game, its demo ends at the finish; fullgame Restart restarts the run. [12-01](decisions-archive.md#2026-12-01--maintainer--the-run-finished-panel-pauses-the-game-and-its-demo-ends-at-the-finish) (also 12-02)
- The ghost races the compared run as an untextured player model in the trail's blue, moving every frame; in coop only the played robot's. [12-07](decisions-archive.md#2026-12-07--maintainer--the-ghost-model-matches-its-trail-and-moves-smoothly) (also 12-07, 12-03, 12-01)
- Built-in mtriggers with an editor; the whole split set shows from load; zones start hidden; map triggers too. [12-01](decisions-archive.md#2026-12-01--maintainer--trigger-displays-show-the-whole-set-from-the-maps-load) (also 11-27, 12-06)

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

### Demos
- Demos carry the client's data in the moderators' Plugin Demo Data format, every file signed by the client. A player's `record` file is signed in place (the one write into the game folder). [12-11](#2026-12-11--maintainer--demos-follow-the-moderators-plugin-demo-data-format) (also 12-10, 12-02)
- A demo's setup-changing commands are blocked; SP demos start tick-aligned; CM demos show the CM timer, nothing saved. [12-02](decisions-archive.md#2026-12-02--maintainer--demos-cant-change-the-players-setup-as-they-play) (also 12-02)
- Leaving a demo leaves no button held and menus usable; rewinding keeps the bar; names have no dot. [12-01](decisions-archive.md#2026-12-01--maintainer--rewinding-keeps-the-playback-bar-watch-demo-has-to-really-work) (also 12-01)

### Coop
- Invites accept from a card, list with profile pictures; a real, legal host swap both agree to. [12-02](decisions-archive.md#2026-12-02--maintainer--swapping-the-coop-host-is-a-real-legal-host-swap) (also 12-07, 12-01)
- Split screen shows only your robot (`ss_pipsplit 2`); a setting keeps the partner's view open. [12-05](decisions-archive.md#2026-12-05--maintainer--split-screen-shows-only-the-controlled-robot) (also 12-06, 12-09)
- Coop runs reset progress from the lobby; pause menu chamber change keeps the session, with the CM sidebar. [12-01](decisions-archive.md#2026-12-01--maintainer--coop-runs-reset-progress-from-the-lobby-the-games-own-way) (also 12-01, 12-02)
- Spawn fix always on; score panel, SAR chat lines and coop loading videos hidden. [12-03](decisions-archive.md#2026-12-03--maintainer--coop-spawn-fix-always-on-with-no-pause-screen) (also 12-01, 12-07)
- A coop guest's bookmarks load through its P2SR host, Practice on both sides; the host can refuse them. [12-11](#2026-12-11--maintainer--a-coop-guests-bookmarks-are-built-now-through-the-host)
- CM flags work in coop and a coop run finishes at them; either player can restart. [12-07](decisions-archive.md#2026-12-07--maintainer--a-coop-run-finishes-at-the-flags) (also 12-07, 12-10)

### Modpacks, mods and fixes
- Hot-reloadable modpacks from user data, as VPKs at the head of the list; a loose VPK counts. [12-01](decisions-archive.md#2026-12-01--maintainer--modpacks-start-now-practice-only) (also 11-30, 12-07)
- Modpacks: any in Practice; in Run mode only approved ones (by content) or ones of listed textures only, and one still mounted makes the run not legal ([12-18](#2026-12-18--maintainer--run-mode-allows-listed-custom-textures-without-modpack-approval)); never change collision. [12-02](decisions-archive.md#2026-12-02--maintainer--modpacks-mark-a-run-only-while-one-is-loaded) (also 12-01, 12-02)
- Switching a modpack off is safe; a change in a map restarts the level; mod changes restart only if safe, else quit. [12-02](decisions-archive.md#2026-12-02--maintainer--a-modpack-change-applied-in-a-map-restarts-the-level) (also 12-02, 12-08)
- Workshop maps: only what the player picks is downloaded, into the client's own folder; the game's own sync stays paused. [12-25](#2026-12-25--maintainer--workshop-maps-and-rti-come-to-the-client) (also 12-01)
- Portal gun options; the disappearing gun fix is always on. [12-02](decisions-archive.md#2026-12-02--maintainer--the-portal-guns-view-model-options-come-over-from-sourceautorecord)
- Heavy entities sent when hosting coop; Steam logon kept, except a player not logged on ([12-11](#2026-12-11--maintainer--a-player-steam-reports-as-not-logged-on-is-dropped)); slot serials practice only. [12-02](decisions-archive.md#2026-12-02--maintainer--heavy-entities-are-always-sent-when-hosting-coop-as-blue) (also 12-02)

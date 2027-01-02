# Decisions archive

Every full decisions-log entry up to 2026-12-31, unchanged and newest first. Agents read the short index in [decisions.md](decisions.md)
first and open an entry here when their issue touches its area. New entries go into `decisions.md`
in full; a later cleanup moves them here, to the top, and leaves a one-line index entry behind.
Don't edit or delete entries here; a reversed decision gets a new entry in `decisions.md`.

The `partner-body-plan.md` some entries name was deleted once it was built (#1555); its last
version is in commit a8130fb7. So were five more once their work was done: `viewsnaps-plan.md` and
`viewsnaps-audit.md` (now [viewsnaps.md](viewsnaps.md)), `practice-takeover-plan.md` (now
[practice.md](practice.md)), `settings-format-plan.md` and `recorded-partner-plan.md` (now
[recorded_partner.md](recorded_partner.md) and [speedrun_com.md](speedrun_com.md)). Their last versions are in
commit adc212864.

---

### 2026-12-31 · maintainer · 1.0.0 is on hold
**Decision:** 1.0.0 doesn't come out on New Year. It has no new date, and waits for the maintainer's word.
**Means:** nothing of it was built, tagged or scheduled. The release branch and its draft PR stay as they are and keep
taking what lands on `main`. This replaces the date in "1.0.0 comes out at 0:00 UTC on New Year" below; its way of
publishing stays.
[#2350](https://github.com/aIIison/client/pull/2350).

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
keeps up to 3" part of the [2026-12-03 entry](#2026-12-03--maintainer--hud-readouts-show-at-most-2-decimals-in-run-mode);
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
of #843, [12-07](#2026-12-07--maintainer--a-coop-run-finishes-at-the-flags)) to single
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
narrows the [2026-12-09 entry](#2026-12-09--maintainer--the-pre-run-check-comes-up-by-itself-before-a-run-that-could-count);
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

### 2026-12-22 · maintainer · The partner trusts the player like a challenge mode partner does
**Decision:** in challenge mode both players mostly push along a way they know and trust the other to
be there; only a few places adapt to the other. A run that fails because the player was late or played
badly is no fault of the partner's.
**Means:** the measure of the partner is the record's pace, on every chamber and both sides. A wait
ends at once when what it waits for is there, and in doubt the partner goes. No waits are added for a
player who is behind; other players' runs that fail for that aren't bugs. Changes #1554, #1557 and
#1560. Written in `partner-body-plan.md`, Rule 5.

### 2026-12-22 · maintainer · A partner that fell stays down
**Decision:** the recorded partner isn't brought back after a fall: in challenge mode the player resets
then anyway.
**Means:** released from its track, the partner falls like a player and stays where it comes to rest; the
HUD says what was missing. A run start, a restart or a savestate load puts it back. The way back to its
takeoff isn't built. A bump in the air that is over a few ticks later isn't a fall: it takes the same jump
up again. Replaces the return to its takeoff that "No second tries for the partner, and it can't be
killed" kept. Written in `partner-body-plan.md`, Rule 4 and PB4.

### 2026-12-22 · maintainer · No second tries for the partner, and it can't be killed
**Decision:** the partner doesn't have to help a player who missed something try it again, at least for
now: in challenge mode the player resets. It could matter for all main courses later. Nor is work
needed on the partner dying: a death can be random (turrets), so it should be immune.
**Means:** the plan's "A second go" and everything for a dead partner go. The partner takes no damage
while it plays; a death its recording has is played as recorded. After a broken jump it still comes
back to its takeoff, but nothing is built to make the next try better: what counts is that it doesn't
fall on the first. Changes #1552, #1557, #1560 and #1564. Written in
`partner-body-plan.md`, Rules 4 and 5 and PB4.

### 2026-12-22 · maintainer · The partner only has to play the record's route
**Decision:** a player on a completely different route than the partner's recording doesn't have to be
supported.
**Means:** the partner has to adapt to when and how the player does the record's route, not to another
way through the chamber: there it stands and says what it needs. In the final sweep (#1555) another
run on the record's route has to finish; one on a different route is listed as a split and not fixed.
Written in `partner-body-plan.md`, PB7.

### 2026-12-22 · maintainer · Meeting points are removed
**Decision:** the recorded partner's meeting points were flawed and can go, now that the partner
waits for what its body and the runner need.
**Means:** Catch up, the meetings files with their importer, and the meeting rows on the HUD and in
the Splits tab are deleted in #1553; the partner's waits stay on screen. A stuck partner is no longer
moved on: it says what it needs. The times at the meeting points aren't missed there either: the
splits on the map's triggers show them. Replaces the part of "No automatic savestates at meeting points"
that kept them. Written in `partner-body-plan.md`, "What stays of the links"
and PB5.

### 2026-12-21 · maintainer · A better way to test the partner than its own recording
**Decision:** the maintainer asked for a better test than driving the player along the record the
partner itself comes from.
**Means:** `partner-body-plan.md`, "How it is tested": a simulator that plays
each record pair against itself without the game with random delays (PB10, #1564), and game runs where
the player is driven by other people's slower runs and has a body too (PB11, #1565). PB7's sweep uses both.

### 2026-12-21 · maintainer · Build the new partner; the relation scan comes first
**Decision:** go ahead with building the plan, in whatever order gives the best outcome, fast and
with parallel agents. The scan that finds the relations needs no game, so it is built first and
run over every chamber's record pair: a hole in the rule shows before anything is built on it.
**Means:** `partner-body-plan.md`: new PB0 (#1562, the scan and its report); PB8
(#1557) and PB9 (#1560) now only play its ties. PB0, PB1 and PB2 start together.

### 2026-12-21 · maintainer · One relation scan instead of a hold per mechanic
**Decision:** more tricks the partner has to get right were named: a ball passed by grab or by
throw (Team Retrieval), the partner's portal catching the falling player (Vertical Flings), and
the partner timing a crouch and its last shot off the player (Funnel Catch). The maintainer's
view: these should not each get a rule. One thing should check every relation: what the player
touched, where that thing comes from, and then the partner keeps it until the touch, or acts as
many ticks after as in the run.
**Means:** `partner-body-plan.md`, Rule 5 is now "relations" and replaces
the earlier Rule 5 (a touch is a use) and Rule 6 (the cue): one scan finds the partner's things,
the player's touches of them, and from each touch a keep, sync or ready tie. The hold links go.
PB8 (#1557) is rewritten to touches and keep; new PB9 (#1560) is sync and ready; PB7 follows PB9.

### 2026-12-21 · maintainer · No full coop run (AMC) with the recorded partner for now
**Decision:** the recorded partner's known limits (it knows one route, can't improvise or re-time)
are accepted for challenge mode, where the same mistakes would end the run anyway. A full
Cooperative: All Main Courses run with a recorded partner is not plausible for now and is not
worked on.
**Means:** #1419, #1423, #1424, #1427 and #1430 are closed as not planned (#1443 and #1446 were
closed with the old plan). `recorded-partner-plan.md` says so at its top. The recorded partner's
work is PB1 to PB8 in `partner-body-plan.md`, for challenge mode chambers.
Replaces "left open, on hold" in "The recorded partner plays like a real player" below.

### 2026-12-21 · maintainer · The partner's plan covers hits and timed jumps
**Decision:** asked whether the new plan covers three tricks: the partner blocking the player on
Multifling's catapult, the prewalk with wallstrafes at an end door, and the partner moving its
portal on Cooperative Bridges only after the player has hit their head on its bridge. It didn't
cover the first fully or the third at all, and the maintainer agreed to add two general rules.
**Means:** `partner-body-plan.md`, Rule 5 (a touch is a use: a hit of the
player against the partner's bridge or body builds the same hold as standing on it, and frees it
live) and Rule 6 (the cue: where the partner jumped to meet the player in the air, it jumps when
our player is in the air where the run's was). New task PB8 (#1557), before PB7. The end door's prewalk
needs no rule: the partner stands at the tick its door opened and leaves at its recorded speed.

### 2026-12-21 · maintainer · The recorded partner plays like a real player
**Decision:** the recorded partner as built is rejected. Playing with it has to feel like playing
with a real player, with real cause and effect in both directions: the player and the partner
collide, each can be blocked by a bridge that comes out of the other's portal, each goes through
the other's portals. No workarounds and nothing per map. For now only a plan is wanted: complete,
and so direct that an implementing agent has nothing left to decide. The old plan's issues are
closed and new ones opened.
**Means:** `partner-body-plan.md`: the partner takes each step of its
recording only if our game's world lets a body take it (the way is free, the floor, portal,
funnel and gel are there), stands on the ground otherwise, checks a whole jump before it leaves
the ground, and is let go to the game's physics when a jump it is in breaks. Holds and the
partner's timed acts stay as links; the wait links, the joins as stops and `clear_of` go. Tasks
PB1 to PB7 (#1548 to #1555). It replaces "Partner timing adapts to real dependencies" and the entries built on it
for how the partner plays; Adaptive and Exact stay as the two choices, Exact unchanged.
`recorded-partner-plan.md` is marked superseded for those parts. Closed as the old plan's:
#1417, #1443, #1446, #1496, #1497, #1498, #1499, #1503, #1515, #1516, #1522. Left open, on hold
and untouched by this plan: #1419, #1423, #1424, #1427, #1430 (the full run session) and #1518.

### 2026-12-21 · maintainer · No automatic savestates at meeting points
**Decision:** the client takes no savestate by itself when a recorded partner's meeting point is
met, so Retry from meeting point and Loop between meeting points are taken out, pause menu entry
and binds included. Meeting points themselves stay for the HUD's sync, the run-finished splits
and the partner's clock. Reverses "Retry from a meeting point: challenge mode first"
(2026-12-19).
**Means:** `practice::meeting_slot`, `Practice::meeting_met`, the `retry_meeting` and
`loop_meetings` actions, `RecordedPartner`'s `m_met` source and the pause entry are deleted;
`savestates::slot_limit` is back to 9. A key still bound to a removed action only prints that
the action doesn't exist. `docs/recorded_partner.md`, the plan's RP8 and the wiki updated.

### 2026-12-21 · maintainer · Partner timing reads Adaptive / Exact; setting rows grow to fit
**Decision:** the two Partner timing choices are called Adaptive and Exact wherever a player sees
them, with a one-line description, and the saved values stay `adaptive` and `strict`. A setting
row whose description wraps grows to fit it instead of overlapping the row below; the fix sits in
the shared theme, not in per-row nudges.
**Means:** `.setting` in `src/ui/theme/components.rcss` has a minimum height instead of a fixed
one; the Practice screen, the Settings row, `docs/recorded_partner.md`, code comments and the
wiki's Practice-mode, Settings and Coop pages use the new names.

### 2026-12-20 · maintainer · Door waits commit; Catapult Catch's start isn't held
**Decision:** a door wait the recorded partner left the ground for before the door opened is
committed by the existing rule for portal, carrier and moving-part waits; no new rule. The run's
start is never held to match the record's map time: first check whether our harness starts
earlier than a real run, and otherwise rely on the world-brought object wait. Bridge Testing's
4-tick late door is the game's own and stays.
**Means:** #1541's second PR; plan "Committed, too" names doors, and "The exact drive after AT9"
records the start-time evidence.

### 2026-12-20 · maintainer · Exact-drive failures after AT9 are fixed at their cause
**Decision:** the chambers the exact drive (a player who plays the record and never waits) left
unfinished, Turret Walls and Catapult Catch, are fixed at their cause; for Turret Walls, first
find out whether a robot dies and whether the run can still finish after a respawn, and if not,
that is the bug. The short stands at doors are explained: a constant offset in how doors are read
or timed is fixed, the game's own variance is shown with evidence. The test's false "stood for
good" is fixed. Root causes only, no per-map cases, no timeouts, no faked events; where a case
proves the plan wrong, the plan is corrected. Separate fixes go in separate PRs, merged by the
maintainer as they come.
**Means:** #1541. A killed partner (or driven player) stands from its death until it respawns;
carrier waits are watched from `p`; the plan's "The exact drive after AT9" records the findings,
and the claim that the track's start matches the world's clock is corrected.

### 2026-12-20 · maintainer · The partner goes on once the player has used its part
**Decision:** after playing a fling chamber against the recorded partner with Adapts to you, the
maintainer found the partner stopping next to them right after they had come through its
portals. What they expect: the partner plays its own run and waits only where the game needs
both robots, or for something only the player can provide; a player who did their part never
sees it stop for them. They questioned whether the approach as a whole holds up and asked for
the cause, a judgement of the design against a real player rather than the test drive, and a
revised plan if one is needed, preferring rules deleted over rules added. The review only plans;
other agents implement.
**Means:** the plan has the review ("Review after hand play (2026-12-20)"). The base of the
design stays. Its holds change (a hold's block tick is before the partner's own ending act, it is
free when the runner's use is over, and committed holds and their notice go), the slow-down
before a block tick goes, and the tests get a player who plays the record exactly, one who is
late and one who isn't placed on the record's path. Tasks AT7 (#1534), AT8 (#1535) and AT9
(#1536). Keeping holds at all is the review's proposal: the plan names deleting them as the one
choice left to the maintainer.

### 2026-12-20 · maintainer · Turret Ninja with orange as the partner (#1529)
**Decision:** the recorded partner has to finish Turret Ninja on both sides, fixed at the cause:
no per-map case and no game event faked for the partner (never kill a turret for it). The cause
was found by logging both the run and the demo tick by tick first. A turret that kills a robot
on its run (Turret Walls) is only reported here unless it has the same cause.
**Changes:** the partner's clock keeps a laser's think phase before a strike on what the run held
(plan, "The partner's clock", step 4); `server_entity_field` reads tick fields.

### 2026-12-20 · maintainer · Catapult Catch and Cooperative Bridges
**Decision:** fix the remaining Catapult Catch (both sides) and Cooperative Bridges (blue as the
partner) stalls at their cause. The test drive plays like a runner on the record's route. The
proposed rule "a hold the other robot was placed past counts as used" is checked against that
before it is adopted.
**Means:** #1524 found both causes upstream of the proposed rule, so the rule isn't added. A held
object is no longer moved each tick: that turned Catapult Catch's cube into the fizzler, and it
revises "objects the partner holds sit exactly where the recording had them each tick" in the
entry below. A portal whose shot the demo lost is placed on its tick (Cooperative Bridges' orange
at 792), so blue goes through the real pair and the drive sees it. `docs/recorded_partner.md`.

### 2026-12-20 · maintainer · Recorded partner finishes every coop chamber on both sides
**Decision:** the recorded partner has to finish every coop challenge mode chamber's world
record pair with either robot as the partner, under Adapts to you. Each stall is fixed where it
starts (the link, its live check, the drive or the plan), never per map and never by faking a
game event; a drive fix counts only when a real runner on the record's route gives the partner
the same thing. Objects the partner holds sit exactly where the recording had them each tick.
Gel waits stay off for now (#1521).
**Means:** `docs/recorded-partner-plan.md` is corrected wherever a chamber proves it wrong; the
sweep over all 48 pairs, both sides, is the check.

### 2026-12-20 · maintainer · Partner timing keeps two choices; gel and bumps adapt too
**Decision:** two corrections to the entry below. First, Partner timing stays as a row with two
choices: the adaptive mode as the default, and a second one that doesn't adapt at all (the
partner's run on its own clock: no waits, no links, nothing held for the runner). The choices
are named so a player understands them without the docs. Second, the rule "wherever the
partner's move depends on the runner, it adapts" has no exceptions by mechanic: gel and bumps
in the air are covered unless real demos show they never decide a move. Rules the first plan
hadn't checked against real data are checked, and what was checked is written into the plan.
**Means:** `docs/recorded-partner-plan.md`: the choices are **Adapts to you** (`adaptive`,
default) and **Exact playback** (today's Strict, value `strict` kept, renamed in every text; a
saved `meetings` reads as `adaptive`). Contact (kind 9) now covers touches in the air and reads
the demos' ground entity; carriers (kind 10) have a wait and a hold and read the projected
entities' source portal; projectors and sprayers the runner switches are gates; a press group
of any size replaces the two-button rule (Buttons' four timer buttons); gel is kind 11
(#1503, AT6). The demos show gel does decide moves, so it is covered; its bounce rule and the
engine's gel query are the parts not validated yet and stay off until AT6 proves them. The
field types of #1495 were confirmed with REA in the Windows server. Issues #1495 to #1499,
#1417 and #1430 updated. Replaces, in the entry below, "Strict … and the Partner timing row go"
and "gel and bumps in the air are not waited for".

### 2026-12-20 · maintainer · Partner timing adapts to real dependencies
**Decision:** the recorded partner's timing is wrong at the root: it waits at places the map
defines, whether or not its next move needs the runner, which deadlocks Laser Crusher and leaves
it waiting on Flings after the runner has shot. Wherever the partner's move depends on the
runner it must adapt, from one coherent rule and not from fixes added case by case. The design
has to be final: no per-map lists or tolerances, nothing "for now", and exact enough that
implementing it leaves no design choice open. All recorded partner work goes on the
`recorded-partner` branch, and its PRs merge without waiting for CI. The open partner issues
the rework replaces are closed or rewritten, never deleted. Choices the planning agent made,
following the maintainer's wish for one mode that works: Strict, Meeting points as a mode and
the Partner timing row go; a general time warp is left out, with only a slow-down into a wait
and a skip of the recording's own loitering; gel and bumps in the air are not waited for,
since no demo records the first and a run times the second.
**Means:** `docs/recorded-partner-plan.md`, "The design: adaptive timing": links read from both
robots' recording (who used what of whom), each with a block tick after the partner's last own
action, checked against the game's state (the runner's portals in either colour, a gate's own
field, the object, the runner's place), holds for what the runner still needs from the partner,
and meeting points kept as joins, retry points and splits. Issues #1495 to #1499 (AT1 to AT5);
#1446, #1430, #1424, #1427, #1443 and #1417 rewritten to match. Replaces "Strict is the default
Partner timing" and the waiting parts of "Strict partner timing replaces Wait for me and Skip
ahead to me" (2026-12-19); the `serves` rule of #1464 stays, now for either portal of the pair.

### 2026-12-19 · maintainer · A runner's portal counts for the partner's wait anywhere over the run's
**Decision:** the agent on #1464 found that the partner's wait for the runner's portal (D1) only
ended for a portal within 48 units of the recording's exact spot, so a player's own shot on the
same wall (60 units along it on Flings) left the partner waiting for good. A runner's portal now
ends the wait when it is on the recording's portal's surface and its opening overlaps the
recording's: the partner is put on its own path, so what it needs is the runner's portal there,
not at the recording's exact spot. A portal the runner placed first and then moved a portal's
width or more along the same wall (Lasers' blue portal 2) still doesn't count.
**Means:** `recorded_partner::serves` decides it for placed and `NewLocation` portals alike, for
every chamber's D1 waits. `docs/recorded_partner.md` and `docs/recorded-partner-plan.md` (D1)
updated.

### 2026-12-19 · maintainer · Strict is the default Partner timing, for now
**Decision:** the recorded partner's Partner timing starts on Strict, where the partner plays
its run on its own time; Meeting points stays available as the other choice. This holds for now
and can be revisited.
**Means:** `recorded_partner_timing` defaults to `strict` (`timing_setting_info`); the unit test,
`docs/recorded_partner.md`, `docs/recorded-partner-plan.md`, the feature table text, the
Meeting points game test notes and the wiki's Practice-mode and Settings pages say so. Replaces
"Meeting points, the default" in the 2026-12-19 entries below.

### 2026-12-19 · maintainer · Retry from a meeting point: challenge mode first
**Decision:** RP8 is done for coop challenge mode chambers only for now; its AMC campaign parts
wait. Choices the agent made: the level's start counts as the first meeting point, so its
savestate is taken when the partner's level starts and a retry never restarts the level; the
exit takes none, since nothing is left to retry there; Strict takes them too; the savestate goes
to a tenth engine slot of its own, so the player's nine are never overwritten; the button is a
pause menu entry shown only in Practice mode with a recorded partner, and the loop is its own
bind, Loop between meeting points, beside the other loops.
**Means:** #1428 adds `practice::meeting_slot`, `Practice::meeting_met`, the `retry_meeting` and
`loop_meetings` actions and binds, `RecordedPartner`'s `m_met` source and the pause menu's Retry
from meeting point; `savestates::slot_limit` is 10.

### 2026-12-19 · maintainer · Partner sync feedback: challenge mode first
**Decision:** RP9's sync feedback is done for coop challenge mode chambers only for now: the HUD
element and the run-finished panel. Its fullgame and AMC parts (the fullgame HUD, per-level waits
over a full run) wait. Choices the agent made: the feedback is one practice-only HUD element,
"Recorded partner", at the top centre; meeting points are named by kind ("Airlock", "Airlock 2",
"Exit"), not by the map's logic names; the partner's waits sit as pills under the meeting point
that followed them on the Splits tab, at most three a row.
**Means:** #1429 replaces RP5's countdown, wait and catch up toasts with
`hud/partner_sync_hud` and adds the Splits tab's meeting point rows; the countdown runs to the
catch up while a dependency holds the partner. The fullgame parts moved to #1443.

### 2026-12-19 · maintainer · No effect at the partner's feet when it catches up
**Decision:** Asked whether a catch up should show a marker at the partner's feet, the maintainer
left it to the agents; the choice is none: the partner only fades out and back in.
**Means:** #1425's catch up uses the fade alone. Settled alongside it: the meeting points ship
with the client in `<core>/meetings/base`, without a fade source there is no catch up (fail
closed), and when the partner stood at a meeting point first it stands on for the run's gap to the
runner's arrival, so later dependencies line up.

### 2026-12-19 · maintainer · Recorded partner: challenge mode first, a client-only fade, no CI wait on its branch
**Decision:** The recorded partner's challenge mode pieces come before the AMC campaign ones. Of
the coop campaign engine needs (#1419), the partner fade (E5) is done first: a smooth fade of a
player's model that leaves what the game sends and what demos record unchanged, or, if no such
fade exists, a report on the issue instead. The held player (E2) and the coop level change (E4)
wait for the AMC work. A PR into a feature branch such as `recorded-partner` may merge once its
local build, tests and format check pass, without waiting for CI.
**Means:** #1419 stays open after the fade's PR for E2 and E4; the fade is
`EngineBridge::set_player_fade` (docs/re/coop_campaign.md). PRs into `recorded-partner` merge on
a passing local build; main still merges on passing CI.
The fade and its note went again with Catch up, its only use (#1553).

### 2026-12-19 · maintainer · The recorded partner work goes on its own branch
**Decision:** The recorded partner plan's work (both parts) is built on a feature branch,
`recorded-partner`, made from main, and merges to main only after the maintainer has tried it,
the way viewsnaps were done.
**Means:** every issue of `docs/recorded-partner-plan.md` targets `recorded-partner`; its PRs
merge there on passing CI, and one PR takes the branch to main once the maintainer has tested it.

### 2026-12-19 · maintainer · Full run practice starts at a course or a level, never in the hub
**Decision:** A practice session with a recorded partner starts at the run's start
(Calibration), at any course's start, or at any level in a course. It never starts in the
middle of the hub, so the client never has to set coop progress and the game install stays as
it is.
**Means:** the plan's "Starting points": a course or level start is a Solo Co-op session on that
level and ends at the course's last exit; the hub plays only in a run from Calibration. The
engine need for setting coop progress (E3) is dropped. Issues #1427, #1430.

### 2026-12-19 · maintainer · AMC partner sets come from speedrun.com, with in-game fullgame boards
**Decision:** For All Main Courses, the partner's demos are downloaded by the client from
speedrun.com runs. To pick them, the Full game screen gets fullgame boards like the challenge
mode boards, for the single player and coop fullgame categories: the player browses a board's
runs, then practises with a coop run as the partner set or watches any run. Challenge mode keeps
one board run per chamber, as today. When a run's demos can't be downloaded, an imported folder
or the player's own Solo Co-op demos are the fallback. Downloaded demos live in the user data
folder, never in the game folder.
**Means:** part 2 of `docs/recorded-partner-plan.md` (fullgame boards from speedrun.com, with
what the API offers: demos are links in a run's comment, mostly Google Drive, never attached
files), issues #1420 to #1426; partner sets build from a downloaded run, an imported folder or
your own demos (#1424, #1430).

### 2026-12-19 · maintainer · The recorded partner catches up by itself, only at meeting points
**Decision:** Catching the partner up is automatic, with no bind or button. It happens only at a
meeting point, and the partner fades out and in rather than popping.
**Means:** the plan's "Catch up": when the runner is in the next meeting point and the partner
waits for something the runner skipped, the partner moves to its arrival there with a fade. The
fade becomes a required engine need (E5, #1419); the catch up is part of #1425.

### 2026-12-19 · maintainer · Strict partner timing replaces Wait for me and Skip ahead to me
**Decision:** The Wait for me and Skip ahead to me options are removed. The partner meets the
runner at the meeting points by default, and a Strict choice makes it ignore the runner and play
its recording on its own time, for timing drills.
**Means:** a Partner timing row (Meeting points or Strict) replaces the two rows on the Practice
screen and the Settings page; #1425 removes the old settings with the waiting and skipping code.
The 2026-12-12 decision that kept both rows off by default no longer applies once #1425 merges.

### 2026-12-19 · maintainer · A plan for practising a whole coop run with a recorded partner
**Decision:** The maintainer finds the recorded partner's waiting and skipping still poor, and
the real aim is practising a full All Main Courses run alone against a recorded partner. The
waiting and skipping design is to be redone from research into how coop runs actually sync and
what runners need, not patched piece by piece. A written plan comes first, and no implementation
issues are opened until the maintainer has reviewed it.
**Means:** `docs/recorded-partner-plan.md` (meeting points from the maps, a partner clock that
lines up again at each one, partner sets for a full run, tasks RP1 to RP11, open questions).
`docs/recorded_partner_adaptive.md` and the Wait for me and Skip ahead to me rows stay until the
plan is approved and RP5 replaces them.

### 2026-12-14 · maintainer · The partner's crouch and firing as close to p2-practice as our client gets
**Decision:** The maintainer asked for the last two differences from p2-practice to be closed:
the crouched eye height while placed, and firing portals, pickups and buttons the way p2-practice
does, unless that turns out to be a bad idea. Both came out differently from the request. The
crouch is right once the game's own movement for the partner stays on: turning it off (which
only ever lasted until the level's start respawned the players) also left the partner a tick
behind its run and kept it from touching the finish. Firing stays the run's own shots and uses
plus the outcomes, which land almost everything already. p2-practice's direct firing exists
because its robots get no commands.
**Means:** #1139: replaces the 2026-12-12 entry's "the game's own movement for it is off while it
plays". The movement switch and its engine field are removed. docs/recorded_partner.md, "The
game's movement stays on (#1139)".

### 2026-12-14 · maintainer · The recorded partner plays like p2-practice, with nothing left of the old drive
**Decision:** After trying the placed partner, the maintainer found it still differed from
PortalRex's p2-practice and carried many functions it no longer needs. The partner is to match
p2-practice's playback wherever our client can, with p2-practice used as a reference only, and
everything the per-tick placement made obsolete goes: steering, pull-backs, hard syncs, the
fallback for builds without placement, and the settings and help text that served them. Without
the engine's placement the feature stays off and says why in `p2sr_status` (fail closed). Wait
for me and Skip ahead to me stay, off by default, as long as they work on the placed path.
**Means:** #1129: replaces the 2026-12-12 entry's steering fallback. The rows "Recorded partner
pull-back" (`recorded_partner_reach`) and "Show partner pull-backs" (`recorded_partner_cue`) are
gone. The path between a guest's moments is a curve through them with their velocities, each side
of a portal goes on with its own velocity, a take-off gets the rise it makes, the partner gives
way to the other player every tick, and the test drive is placed too. docs/recorded_partner.md,
"1:1 with p2-practice (#1129)"; wiki: Practice-mode, Settings.

### 2026-12-12 · maintainer · The recorded partner is placed on its run every tick
The maintainer chose to have the partner's default playback work like the p2-practice plugin's,
with the engine pieces it needs added through their own issues, over fixing the input replay
within the feature. Each server tick the partner is put where its run had it, with the run's
velocity, and the game's own movement for it is off while it plays (#1118, #1120). Its recorded
commands still run, for its view, shots and uses. Steering and pull-backs remain only as the
fallback for a build where the placement functions aren't found. Wait for me and Skip ahead to
me stay opt-in. See docs/recorded_partner.md, "Placed on its run every tick (#1108)".

### 2026-12-12 · maintainer · Recorded partner waits and skips are off by default
**Decision:** Wait for me and Skip ahead to me are too unreliable to be on for every player, so
both start off until they work well. The default partner playback should instead follow how
PortalRex's p2-practice plays a run back, learned from its behaviour, not copied.
**Means:** both settings default to off (`recorded_partner.cpp`); players can still switch them on.
The playback rework is #1108, which is left for others to pick up.

### 2026-12-11 · maintainer · The client updates itself, pre-releases included until the first full release
**Decision:** The client should download a newer release by itself and install it, instead of
only saying that one is out. Pre-releases count as updates by default for now, since there is no
full release yet; that default may change once there is. Both are settings the player can turn
off. The maintainer approved working on this without interruption.
**Means:** #1028: the update check reads the list of releases; Settings > General > Updates gains
"Include pre-releases" and "Install updates automatically" (both on). The release workflow signs
`SHA256SUMS.txt` with the release key (`SHA256SUMS.txt.sig`, a `p2sr-update-v1` message); the
client downloads only a signed release's package from its GitHub assets, checks it and stages it
in `<client>/update/`, and the boot binary swaps it in at the next start with rollback
(`boot/boot_update.h`). v0.1.0-beta.1, which has no signature, is only announced. No `os/http.h`
change was needed: `http_get` already streams the body to a sink and follows redirects.
docs/releasing.md, "How players get a release"; the wiki's Settings page.

### 2026-12-11 · maintainer · The recorded partner gets fixed until it works perfectly
**Decision:** The maintainer approved working through every partner problem that is left, without
stopping to ask in between, until the partner plays all ten WR-demo coop maps through cleanly
with the partner on either robot. Fixes go to the replay's causes, not to single maps, unless a
map needs something its demos don't hold.
**Means:** #1009: `tests/game/partner_full_runs.ps1` plays the twenty runs; the results table and
each fix are in docs/recorded_partner.md, "Full runs on the ten maps (#1009)".

### 2026-12-10 · maintainer · The recorded partner's portals land where the run's did
**Decision:** Every portal the partner's run placed should end up where the run had it. Where the
partner's own shot still lands elsewhere, or not at all, the client puts the partner's portal of
that pair at the run's place and facing through the game itself, and counts it as done for the
partner rather than missed.
**Means:** #1007: `Replay::place_portal` in `src/features/recorded_partner/outcomes.cpp` uses
the portal's `NewLocation` input (docs/re/portal_placement.md); the demo reader keeps each
portal's facing (`demos::gate_t::m_angles`); docs/recorded_partner.md, "The run's portals".

### 2026-12-10 · maintainer · The recorded partner reproduces its run's effects on every map
**Decision:** Playback should reproduce what the run did to the world exactly, on any coop map,
through one general mechanism rather than map-by-map workarounds. Every button the partner's
run pressed, every object it picked up or dropped and every portal it placed is read from the
demos; when the player's game doesn't get the same effect within a few ticks of the run's
moment, the client applies it to that entity directly. Inputs and positions are replayed as
before, with the effects on top.
**Means:** reverses the Fling Crushers part of the #1000 entry below: the per-map `input` and
`window` gates and `mp_coop_fling_crushers.gates.json` are gone, as is the pull-back carry
(`Replay::carry`), replaced by the held sync; `src/features/recorded_partner/outcomes.cpp`,
`src/features/demo_files/demo_presses.h`; docs/recorded_partner.md, "The run's outcomes" (#1004).

### 2026-12-10 · agent (#1000) · A partner's hold gives up after a minute; Fling Crushers waits for the player's button
**Decision:** The issue asked for a safety net under the partner's waits. A wait whose gate never
opens in the player's game now ends 60 s past the run's own wait there, with a log line naming
the gate, and the partner goes on with its run. On Fling Crushers the partner waits before its
first wall button until the player has pressed theirs, at most a second before, because the start
door needs both presses within 2 s.
**Means:** `hold_give_up` in `src/features/recorded_partner/replay.h`; `input` and `window` in the
per-map gate lists, used by `mp_coop_fling_crushers.gates.json`; docs/recorded_partner.md (#1000).

### 2026-12-10 · maintainer · The crosshair hides by the game's own rules
**Decision:** The custom crosshair and portal indicator show only when the game would show its
own crosshair: not while an object is held, nor wherever the game's own check hides it. The
portal indicator also follows the player's `hud_quickinfo`, which the client reads but never
changes. "Hide the portal indicator" hides the game's brackets from the moment the game starts.
**Means:** #1001: `features/hud` reads `hud_quickinfo` through a source, and
`fixes/visuals/crosshair_scale` hands a saved setting to the HUD when the fixes install;
docs/re/crosshair.md lists the game's rules.

### 2026-12-10 · maintainer · The chat box keeps the lines in place, without key hints
**Decision:** The chat box's row of key hints added nothing, and opening the box shouldn't push the
chat lines up: they stay where the feed shows them and the box's line opens under them.
**Means:** `src/ui/screens/chat/chat.rml` drops the hints; its lines end where the feed's do and
the box's line sits just below.

### 2026-12-10 · maintainer · The client draws its own chat
**Decision:** Coop chat moves into the client the way the console and the pause menu did: its own
chat feed on the HUD and its own chat box, which select, copy and paste like the console. Lines
the client itself causes, such as the recorded partner taking the runner's name, and lines only
mods read, such as SourceAutoRecord's sync messages, are kept out of it.
**Means:** #989: `frontend/chat_takeover` hooks the game's chat HUD and hands its lines and the
say binds to `features/coop`; the feature row `chat_takeover` (on, allowed) and the Settings rows
"Client chat" and "Seconds a chat line stays" (General, Chat) control it. The console's line
editor gained word jumps and a paste separator for it. `docs/re/chat.md` holds the notes; Linux
keeps the game's chat until its port issue lands.

### 2026-12-10 · maintainer · Either coop player can restart
**Decision:** In coop the guest (orange) should be able to restart the chamber or the run as well,
with the same outcome as when the host restarts: everything restarts for both players and the
attempt counts as a reset on both sides.
**Means:** #993: a guest's Restart in a chamber (or any map in Practice) sends the same
`mp_restart_level` the host's does; the host's server takes it from either player, as from the
stock pause menu (docs/re/restart.md, "A coop guest's restart"). A guest's fullgame run reset is
asked of a P2SR host's client over the coop link (`p2sr_coop_restart`), which runs its own
Restart unless it is in a menu or loading. The guest's run-finished panel offers Restart too, which
takes the same path as the key. The guest sees a toast when nothing happens within
about a second, or when a stock host can't reset a run. The wiki's Coop, Controls and menus pages say so.

### 2026-12-10 · maintainer · The Run badge checks the whole command list
**Decision:** The Run badge should check everything the rules' command list (and the rules' prose)
limits that the client can see, `rate` and the other network rates included, rather than the
subset #985 picked. A row the list marks "Banned" with a value next to it means the player may
not change that setting, and the value shown is the one the game itself uses.
**Means:** #992: `run/rules.h` covers ranges, "Non-NaN" values, banned settings (`rate`,
`cl_interp`, `cl_interp_ratio`, `cl_cmdrate`, `cl_updaterate`, `vm_debug`, `net_fake*`) and the
tickrate. A banned setting is allowed at the list's value or, for `rate`, at the value the engine
gave it from Steam's own setting as the game started (docs/re/rules.md). A setting outside the
rules during an attempt keeps marking it once set back. docs/verification.md (R-cmd and R-misc)
and the wiki's What-counts-as-a-legal-run page say so; the crosshair note is #995.

### 2026-12-10 · maintainer · A Practice session goes back to Practice
**Decision:** When a chamber was started from the Practice screen, every way back to a chamber
list should lead to the Practice screen, not to the challenge mode browser; sessions started from
the browser keep going back to the browser.
**Means:** #988: the finish panel remembers which list the session started from (set at each start
from Practice or the browser, kept through Next and Restart). Its Chamber list and the end of its
Watch demo open that list, Practice at the finished chamber with its card options as they were.
In such a session the pause menu's Select chamber reads "Back to the Practice screen" and leaves
the map for it, except in an online coop session, where it keeps its in-session list so the
partner isn't dropped. Leaving to the menu opens no list, so nothing changes there.

### 2026-12-10 · maintainer · Skip ahead to me is on by default
**Decision:** The recorded partner's Skip ahead to me setting (#967) should be on unless the
player turns it off.
**Means:** `recorded_partner_skip` defaults to on; `docs/recorded_partner.md` says so. A player
who saved it off keeps it off.

### 2026-12-10 · maintainer · The release demo signing key exists
**Decision:** The maintainer made the release key pair for demo signatures and added its seed as
the `P2SR_DEMO_SIGNING_KEY` repository secret.
**Means:** `release_public_key` in `src/features/demos/demo_signature.cpp` holds its public half,
so release builds sign demos that verify as "valid (release build)". A tag build checks that the
secret matches this key before it packages anything.

### 2026-12-10 · maintainer · Demos carry the client's own signature
**Decision:** A demo's CRC-32 can be worked out again by anyone who edits it, and SourceAutoRecord's
signature can't be had while the client runs (the client blocks SAR), so the maintainer wants the
client to sign its demos itself.
**Means:** #980: the seal at a demo's end gains Ed25519 (Monocypher, vendored) over the demo's
SHA-256 and the stamp fields (badge and reasons, test mode, native mods), ahead of the CRC frame,
which stays for SAR's tools. Release builds sign with a key from the `P2SR_DEMO_SIGNING_KEY`
secret; other builds sign as "development build". The Demos screen and `p2sr_demo_verify` show the
signature; docs/releasing.md has the key setup and docs/verification.md the states. The native
mods come from #979's loader; test mode is filled in by #984 once #978 lands.

### 2026-12-10 · maintainer · The Run badge stops calling unchecked setups legal
**Decision:** The Run mode badge must not say a setup is legal while something it doesn't look at
is going on. Three gaps were named: a session started in test mode, development commands that
still worked in Run mode, and console settings outside the limits of the rules' command list.
**Means:** #978: test mode is a "not legal" reason for the whole session (attempts still save
locally, since test runs never reach the boards), and `RunMode::test_mode( )` lets the demo stamp
record it. Development commands that change something (`p2sr_debug_draw`, `_drive`, `_teleport`,
`_client_player`, `p2sr_coop_spawn_test`) are refused in Run mode, and a refused one, or one still
on when Run mode begins, makes the attempt not legal; the print-only ones keep working. The game
settings the rules limit (`run/rules.h`, from p2sr/rules `commands.csv` at `3cb8816`) are
read when Run mode starts and when one changes, and one outside its limits is a reason with a
one-click fix in the pre-run check. `docs/verification.md` (R-cmd) and the wiki's Run mode page
say so.

### 2026-12-10 · maintainer · Step 6 of the adaptive partner goes ahead
**Decision:** The maintainer approved the optional sixth step of the adaptive partner plan: a
setting that lets the recorded partner skip ahead along its run when the player is faster and
waits for it at a gate.
**Means:** #967 is unblocked and built: "Skip ahead to me", off by default, on the Practice
screen and in Settings > Practice > Recorded partner (`docs/recorded_partner.md`, "Skipping
ahead to the player (#967)").

### 2026-12-10 · maintainer · First-party mods are recognised by hash
**Decision:** Being in the client's own `mods` folder shouldn't make a native mod first-party,
since a native mod can run any code. A mod counts as first-party only when the hash of its
library matches the list the build made of the mods it ships; every other native mod is
unverified, wherever it was found.
**Means:** #979: the build compiles each first-party mod's id and SHA-256 into the client
(`cmake/first_party_mods.cmake`), the loader hashes each native library once at start, the Mods
page labels the rest **Unverified** and the badge reads "Run · unverified mods". The loader lists
each loaded native mod's id and hash for the demo stamp (#980). `docs/modding.md` says so.

### 2026-12-10 · maintainer · The adaptive partner plan is approved
**Decision:** The maintainer approved the plan in `docs/recorded_partner_adaptive.md` for a
recorded partner that waits for the player at doors and the like, and asked for work to start
with its first step: reading the run's gates from the demos.
**Means:** the plan's steps become issues in the order the doc gives, each blocked until the one
before it merges. Step 1 starts now.

### 2026-12-10 · maintainer · Plan first for a partner that adapts to the player
**Decision:** The recorded partner should eventually play along with the live player: wait at a
door, airlock or button it depends on until the player has opened it, then carry on from there,
instead of passing through on its run's clock. The maintainer wants a written plan to approve
before any of it is built.
**Means:** #955: `docs/recorded_partner_adaptive.md` covers the gates found in the Lasers and
Laser Crusher demos, how the partner waits (a time shift per segment), the faster player,
timing, failure cases and the ordered steps. Nothing is implemented until it is approved.

### 2026-12-09 · maintainer · The crosshair shows only where the game shows its own
**Decision:** The client's crosshair and portal indicator should be drawn only where the stock game
would draw its own crosshair: not without the HUD's crosshair (before the portal gun, while
dead, in cutscenes and camera views, during loading), and not in the pause menu.
**Means:** #957: the engine bridge keeps the stock crosshair's own draw check's answer
(`EngineBridge::crosshair_drawn`, docs/re/crosshair.md), and the crosshair feature also hides
while the game is paused, which that check doesn't cover. Without the check (a build where it
isn't found) the crosshair draws as before and `p2sr_status` says why. The
wiki's crosshair section says so.

### 2026-12-09 · maintainer · The portal indicator can be turned off completely
**Decision:** The player should be able to turn the portal indicator off altogether, so none of
it is drawn and it costs nothing while off.
**Means:** #953: a "Hide the portal indicator" toggle in the Crosshair section, ahead of the
indicator's pictures and style. While it is on, neither the game's brackets nor the custom ones
are drawn, whether the "Custom portal indicator" row is on or off, and the portal gun isn't read
per frame. It is a toggle rather than a style choice so it can be bound to a key. It hides HUD
only, so it is allowed in runs like the custom indicator. The wiki's crosshair section says so.

### 2026-12-09 · maintainer · The crosshair colour tints picture crosshairs
**Decision:** A picture crosshair should take the crosshair colour, not only the drawn shapes: the
picture is multiplied by the colour, so a white or grey picture comes out in it. The opacity and
outline settings act on a picture the same way they act on the shapes.
**Means:** #952: the picture document multiplies each picture by an `image-color` the feature
sets (tweened), and an outline is eight black copies of the picture around it. There is no extra
row to keep a picture's own colours: the colour's default, white, already does that, and the
Colour row's help says so. The Settings preview tints the same way. The wiki's crosshair page
says so.

### 2026-12-10 · maintainer · Laser Crusher's recorded partner runs ahead of its run
**Decision:** On Laser Crusher, the recorded partner touched the ground at about 1.8 s and the run
finished about half a second under the WR it came from. A partner replaying its own run can't beat
it like that, so it's a bug. The partner should land when its demo did, and a driven run should
time within a tick or two of the WR, with Lasers unchanged.
**Means:** #954: when the partner's demo has no timer of its own (a guest's that began recording
after the timer started), the run's start comes from the other robot's demo of the same run.
`Boards::partner_demo` keeps one download per robot. There is a new game test,
`tests/game/test_drive_laser_crusher.cfg`, and `docs/recorded_partner.md` has the numbers.

### 2026-12-09 · maintainer · A Settings page's first visit must not freeze the menu
**Decision:** the first time a session opens Video, Audio or Controls the menu stalls for a few
hundred milliseconds while the page loads. The menu should never freeze. Loading pages ahead is
fine, but it must not hitch the menu where it happens either.
**Means:** #946 loads Settings and its pages ahead once the main menu shows, one document at a
time while nothing on screen changes, and a hidden document makes its rows a few each frame
(`third_party/rmlui/P2SR_PATCHES.md`).

### 2026-12-09 · maintainer · A hidden playback bar leaves nothing behind
**Decision:** When the player hides the demo playback bar, nothing should stay in its place: no
pill or hint saying how to bring it back. The key that shows it still works and stays listed
with the other binds. The HUD's elements near the bottom, which the client moves up so the bar
doesn't cover them, should sit higher only while the bar shows, going back to their own places
when it is hidden and up again when it returns, tweened both ways.
**Means:** #948: the "Show the bar" pill from #878 is gone. `PlaybackControls` tells
`HudRegistry::set_lifted` whether the bar shows, and the registry tweens the bottom-edge
elements over 0.12 s, quadratic-out. `p2sr_playback state` prints the lift. The wiki's demo
viewer page says so.

### 2026-12-09 · maintainer · Toasts fit their text and keep clear of footers
**Decision:** On the main menu, a toast whose text wraps to two lines (the blocked-plugin notice)
had its top line cut off, and the toast stack covered the screen's key hints at the bottom and
the backdrop's caption. Toasts should grow to fit one, two or three lines, the stack should stay
clear of every screen's footer and the screen edges, the movement should stay tweened, and the
plugin notice should be worded more tightly.
**Means:** #945: each toast's slot follows the toast's laid-out height (and the UI reads the
screen size before applying queued toasts), and the stack rises above any open screen's
`.footer`, `.hints` and `.backdrop-caption` (the playback bar's `toast-clear` id became
`.footer`). The notice now reads "Blocked the server plugin <name>: P2SR Client doesn't load
other plugins". ui_sandbox has `--toasts one|long|stack`.

### 2026-12-09 · maintainer · Switching Settings categories must feel instant
**Decision:** picking another category in Settings visibly hitched. A switch should take about
one frame, with the usual fade, and the worst one well under a 60 Hz frame.
**Means:** #941 measures every switch and removes the costs (UI restyling, layout, re-reading the
display's modes and data updates on every page turn); `tests/game/settings_switch.cfg` tours the
categories in the game with the frames traced.

### 2026-12-09 · maintainer · A setting keeps co-op's partner view open
**Decision:** Players keep co-op's remote view (the partner's picture) open with a bind that adds
`+remote_view` after another command, which works only because the engine never sends that
second command's release. The client should offer a proper on/off setting instead: off by
default, kept through level changes, restarts and respawns, working alongside the player's own
Remote view key, and allowed in Run mode since it shows the stock view and changes nothing in play.
**Means:** #935: Settings › Timer & splits › Coop › **Always show partner's view**
(`coop_remote_view`, `coop/remote_view.h`). The client holds `+remote_view -1`, a key place of
its own, in coop maps (not during demo playback) and lets go with `-remote_view -1`.
`docs/re/coop.md` ("`+remote_view`") has the evidence; the wiki's Settings and Coop pages say so.

### 2026-12-09 · maintainer · Other server plugins are kept out, not only detected
**Decision:** The client should stop other server plugins, SourceAutoRecord among them, from
loading at all, instead of only noticing them. Since Valve took out `plugin_load`, plugins load
only from `addons/*.vdf` while the engine starts, so the block works there, at runtime and in
memory: no vdf in the game folder is deleted or renamed.
**Means:** #933: `fixes/stability/plugin_block` rewrites the engine's call that loads a vdf's plugin
when `engine.dll` is mapped, before it runs. What it kept out is listed in `p2sr_status`, printed
to the console and shown in a toast. Without the hook (Linux until #942) the existing detection
still marks such a run unverified. `docs/re/server_plugins.md` and the wiki's Legal runs page say
so.

### 2026-12-09 · maintainer · The pre-run check comes up by itself before a run that could count
**Decision:** The player shouldn't have to open the pre-run check. When it has any problem, it
should come up on its own before a start whose result could be submitted: a challenge mode
attempt or a fullgame run started in Run mode, from the menus, Continue or a restart. It never
comes up for Practice-mode starts or when nothing is wrong, and it shouldn't ask again on every
quick restart. It offers each fix, Play anyway and Cancel.
**Means:** #934: the CM browser's Play, the main menu's Continue, Next chamber, the pause
menu's Select chamber in challenge mode, every Restart and the Fullgame screen's starts go
through the check in Run mode. It asks once per set of problems per session: after Play anyway
the same set goes straight through, a different set asks again, and a start with no problems
forgets the set. A restart held in a running map pauses the game under the check. The wiki's
pre-run check page says so.

### 2026-12-09 · maintainer · No progress section in the README
**Decision:** now that a beta is out, the README no longer carries the progress bars and the
recently landed list.
**Means:** the README's progress section, `scripts/progress.py`, its workflow and
`docs/progress/` are removed; the README's note says the client is in beta.

### 2026-12-09 · maintainer · First public pre-release after #931
**Decision:** The maintainer approved a first public pre-release, `v0.1.0-beta.1`. It is cut
from `main` once #931 (the recorded partner's view) has merged.
**Means:** the release is tagged and published from `main` after #931; nothing else waits on it.

### 2026-12-09 · maintainer · The pending hand tests are done
**Decision:** The maintainer ran the hand tests that were still open: a co-op spawn across two
computers, unloading keel, the playback pill, holding number binds in the game, and mods waiting
to apply until the right moment.
**Means:** none of these blocks the pre-release any longer.

### 2026-12-09 · maintainer · The recorded partner aims where its runner looked
**Decision:** In the showcase's Solo Co-op shot, the recorded partner's model and portal gun,
seen from the other robot, don't point where its runner was looking. That is a bug: from the
outside the partner should face and aim as in its run, checked tick by tick against its demo's
recorded view, with the guest's command lag taken into account.
**Means:** #931: the partner's view on the client is set to the run's each frame, as the test
drive's is (in Solo Co-op its model aims with that view). Test mode checks the partner's view on
the server, on the client and as the server sent it against its run. `docs/recorded_partner.md`
and `docs/re/engine_events.md` (`SetActiveSplitScreenPlayerSlot`) describe it.

### 2026-12-09 · maintainer · A board run's ghost runs on the run's own clock
**Decision:** A ghost from a single player board run's demo trailed the run by a few ticks. It
should be placed with the demo's own timer, as the board run's splits now are (#923), and
otherwise behave as before, since showcase clips are being recorded with it.
**Means:** #928: the ghost reads a single player demo through `demos::read_run_positions_file`;
coop demos and demos without the timer are placed by the run's time as before.
`docs/re/ghost.md` ("Where the run starts") says so.

### 2026-12-09 · maintainer · Sample data looks like real runs; a fresh main menu picture
**Decision:** The README's main menu picture should show the current client, and so should any
other picture that has fallen behind. The ui_sandbox samples behind those pictures should look
like real runs: times no runner could get, such as a 9 s PB on Portal Carousel, are wrong.
World records come from the public boards, PBs sit a little slower than them, splits add up,
deltas match their colours and only a segment that beats the best is a gold.
**Means:** #924: every ui_sandbox sample (menu, challenge mode browser and boards, HUD, finish
panel, demos, fullgame, practice partner, console) uses the public boards' WRs and their
runners' names (speedrun.com's times for fullgame), with made-up PBs, attempts and ranks where such
times place. `docs/images/main-menu.png` and the wiki pictures that show sample times were
captured again.

### 2026-12-09 · maintainer · A driven player's view turns evenly every frame
**Decision:** After #921 the driven view in the showcase's Propulsion Flings shot still moves in
steps during fast single-player turns: it follows each game step for most of it and then
stands still for the rest. That is a bug: the driven view should move evenly on every frame,
with no still frames inside a turn, and without losing #921's steadiness, timing or crouch.
**Means:** #922: between two of the run's packets a server step apart, the driven view goes
evenly from one packet's view to the next's instead of through the commands in between, which
are a tick off the packets. The drive counts the frames where its view stood still in a turn.
`docs/recorded_partner.md` ("Driving a player in test mode") describes it.

### 2026-12-09 · maintainer · A board run's own-zone splits and the watched demo's agree with the run
**Decision:** A board run used as the PB and the same demo watched gave different times for the
player's own zones. Both should give the run's real times, placed in the demo at the right tick
(its start, the zone entries, and the demo's length against the board's time).
**Means:** #923: a single player run is placed in its demo by the run's own challenge mode timer,
which the demo's packets carry, for the board run's splits and the watched demo alike. On
Propulsion Intro's #1 run that gives 7.30 and 8.33 for the Ramp and Drop zones, the times a live
drive of the run splits at, not the 7.23 and 8.26 the viewer showed before. Coop demos and demos
without the timer are still placed by the run's time. `docs/re/demo_playback.md` ("Where a single
player run sits in its demo") has the evidence.

### 2026-12-09 · maintainer · A driven player's view is as steady as the runner's
**Decision:** In the showcase clips the driven player's view moves up and down, and the
Propulsion Flings drive also looks choppy. Both are bugs: a driven player's view should be as
steady and as smooth as the runner's own, with no bob, stutter or freezes the run didn't have.
Find the cause of each (steering, pull-backs, view timing, interpolation, skipped command
steps) and fix it, checked frame by frame against the demo.
**Means:** #919: the drive logs each frame's drawn eye and view next to the run's and prints
its motion against the run's. Vertical steering no longer piles up, steering and pull-backs go
by the player's newest command instead of the server's tick, a shot or use within a unit of the
run no longer teleports, and the view is set every frame for the moment the client draws.
`docs/recorded_partner.md` ("Driving a player in test mode") and `docs/re/demo_playback.md`
("A driven player on the screen") describe them.

### 2026-12-09 · maintainer · A board run's splits, a watched demo's end and the sum of best are exact
**Decision:** Three timer readings found while recording the showcase must be right. A board run
measured against the player's own zones splits where that run went through them, not at the
boards' splits of another category taken in order. A watched demo's timer ends on the run's
time, so the final time and its delta show. The sum of best is the best segments of the whole
route added up, also when the PB is a board run that lacks some of the chamber's splits.
**Means:** #918: the boards' segments are matched in order only for a split set a demo can't
replay (`triggers::replayable`); a set of zones takes the run's demo. The timer's route is the
trigger set's checkpoints with the PB's times (the PB's own only when it has splits the set
doesn't), and a run's segment over two of the route's, or its way to the finish before the
route's last split, is no gold (`timer::route_segment`). A watched run is finished from
`timer::watch_end_ticks` before its end, as a demo's last frame comes up to two ticks early.
`docs/triggers.md` and the wiki's Timer and Demos pages say so.

### 2026-12-09 · maintainer · A driven player sees and crouches as the runner did
**Decision:** A player driven from a demo in test mode should look where the demo's runner
looked on every tick, as the demo recorded it, not only where its commands pointed. Its crouch
should come only from what the runner's inputs and state produced: a mid-air crouch the game
wouldn't give a real player is a bug to find and fix at its cause.
**Means:** #916: the drive sets the client's view from the run each frame and checks it against
the demo each frame. Steering no longer lifts the player with the run's recorded upward
velocity, and the drive checks the player's crouch against the runner's.
`docs/recorded_partner.md` ("Driving a player in test mode") describes both.

### 2026-12-09 · maintainer · Test mode can drive a player from a demo (showcase)
**Decision:** For the showcase video and for game tests, a test-mode-only command should drive a
player from a demo's recorded inputs. In Solo Co-op blue replays one runner's demo of a board
run while the recorded partner plays the other's, so it looks like the real coop run. In single
player the player runs a demo while the ghost races another. It uses the recorded partner's own
replay, factored into one shared unit rather than copied. It exists only under `-p2sr_test`:
players never see it, and it has no menu row or wiki page.
**Means:** #915: `recorded_partner::Replay` (`replay.h`) is the per-player replay the partner
plays through. `TestDrive` and `p2sr_test_drive <0|1> <demo file> [run ticks] | off` drive one
or both players with it. `EngineBridge::server_player` reads one player by slot.
`docs/recorded_partner.md` has a "Driving a player in test mode" section.

### 2026-12-09 · maintainer · The recorded partner puts what it drops where the run did
**Decision:** When the recorded partner lets go of an object, the object should end up where the
run's did, not where our physics carries it. To get there the partner may move objects in the
world, but only the ones the run's partner carried or dropped, and only in practice. The engine
side stays in `engine/`, and the feature turns itself off cleanly when the game can't do it.
PortalRex/p2-practice, which places carried objects from recorded state, gets credit for the
idea. It has no license, so none of its code is used.
**Means:** #914: the partner reads what its runner carried from the demo's entities
(`demos::read_carried`) and, from each drop to the object's rest, moves our matching entity onto
the recorded path (`EngineBridge::move_entity`). `docs/recorded_partner.md`, `docs/re/coop.md`
and `docs/re/engine_events.md` are updated to match.

### 2026-12-09 · maintainer · Key & conditions opens on right click, no button
**Decision:** The square icon button on Settings rows that opened "Key & conditions" didn't look
right, so it goes away. A row's Key & conditions now opens only from a right click on the row or
from Shift+Enter, and the hint bar under the list names both.
**Means:** #913: the button, its `key` icon and its click handlers are gone from the Settings list
and the Video, Audio and Controls pages. A right click on a Settings row opens its menu under the
row's controls (above them when there is no room), with the row highlighted; on those three pages
it opens a number's value-bind bar. Rows without one ignore it. This replaces the parts of the
two 2026-12-08 entries that gave the menu a labelled button, then an icon button. The wiki's
Settings and Controls pages say so.

### 2026-12-08 · maintainer · The recorded partner replays board runs as well as local ones
**Decision:** A partner replayed from a board run has to be as accurate as one replayed from a
run recorded on this computer: its portal shots land where the run's did and the cubes it drops
end where the run's ended. Board runs of orange are guest recordings, so this is about replaying
a guest's inputs on the run's own timing. A contributor's practice tool, which drives the partner
from the run's recorded state, was given as a reference to learn from; its code isn't used.
**Means:** #912: the partner runs a guest's commands as late as the run's server ran them,
measured from each demo's packets (`demos::command_lag`). This corrects the 2026-12-08 entry
below, "A recorded partner should play like a real player": a guest's recorded command ticks
don't carry its latency. `docs/recorded_partner.md` and `docs/re/coop.md` are updated to match.

### 2026-12-08 · maintainer · A run that had cheats on stays not legal
**Decision:** The run badge reflects the whole attempt or run, not only the present moment. If
sv_cheats or host_timescale were changed at any point while an attempt or run was going, it stays
"Run · not legal" after they are set back, until that attempt is over. Such a run never counts:
challenge mode already held this for storing attempts and the leaderboard upload, and full game
runs now do too. Solo Co-op runs, where cheats are allowed, are not affected.
**Means:** run mode remembers the two settings for the attempt or run going on (#911), with two
new reasons ("sv_cheats was on in this run", and the same for the timescale). This memory clears
when the attempt resets or starts again, when a map loads outside a run, or when the mode
switches. A finish keeps it until the next start, so the badge agrees with the finish panel. The
pre-run check and the finish panel name the new reasons. A full game run that had a counting
reason is no longer stored, so it can't set a PB or golds. Wiki: What-counts-as-a-legal-run.

### 2026-12-08 · maintainer · Searching never freezes the menu
**Decision:** Typing in a search field must never stall the menu. What a key costs has to stay
well inside one frame, and the results still fade instead of popping. Moving work to another
thread was offered as one way; the aim is the frame time, not the thread.
**Means:** the Settings search (#910) keeps the work per key small on the UI thread itself: only
the page that is typed in shows the results, the results list keeps its rows and changes them in
place (a row that shows something else fades in again), a key that finds the same matches
changes nothing, the list shows at most 32 rows (the note asks to type more past that), result
rows and the settings rows' text are laid out without nested flex boxes, and hidden documents
aren't laid out (an RmlUi patch, `third_party/rmlui/P2SR_PATCHES.md`). Matching stays on the
game thread: it takes about 0.2 ms. ui_sandbox's `--frame-times` prints what each recorded frame
costs, to measure keys with a `--timeline`.

### 2026-12-08 · maintainer · Binds is part of the Controls page
**Decision:** Settings has one Controls page instead of Controls and Binds. It is one scrolling
list: the mouse first, then every key bind section in the order Binds had, then Setting binds.
Setting binds (the binds that set a client or game setting, such as a number's toggle or hold
modes) is its own section in the navigation and is listed even while it has no row. Making a
setting bind, from a Settings row's key menu or from a number's Key & conditions on Controls
itself, scrolls Controls smoothly to the new row, with the same glide the section navigation
uses, and keeps the row in view while it waits for a key.
**Means:** `page_t::binds` and the Binds page's id, screen and title are gone (`page_count` is 3);
every key row is on `page_t::controls`. Controls' Restore defaults resets the mouse and the keys
together, with one Undo, and the "Restore default binds" wording is gone. An empty Setting binds
shows a short note on how to add one. A page that opens at a sub-section now waits for its list's
layout before it scrolls (`ScrollSpy`), so a jump into a page no longer stays at the top. Config
storage is unchanged: settings are saved by name, and the "Binds" section text of the old key
settings never named a page. Help text, comments, test scripts and the wiki now say Controls.
The 2026-12-01 entry's one Binds page is now the Controls page.

### 2026-12-08 · maintainer · Render scale and Intensity count as verified
**Decision:** Render scale below 100% (`mat_viewportscale`) and Intensity other than 1.0
(`r_intensity`) are now treated as verified. Changing either no longer marks a run as not
verified. This reverses the 2026-12-02 entry that held them back.
**Means:** the mechanism behind that entry is gone, not switched off:
`DisplayAdjustments::unverified( )` and `display_unverified( )`, `RunMode::set_display_source`,
the display argument of `run_mode::make_badge` and `setup_run_status`, and the pre-run check's
Render scale and Intensity lines with their fixes. The two Video rows no longer say the badge
changes. Only an active `pending_approval` row (none but the modpacks, which have their own
reason) makes the badge say "fixes not verified" now. The wiki's pages were updated to match.

### 2026-12-08 · maintainer · The game options, Triggers and Modpacks pages scroll like the client pages
**Decision:** Video, Audio, Controls, Binds, Triggers and Modpacks work the way the client's
settings pages have since #898: each is one scrolling list of all its sections under their
headings, a section clicked in the navigation is scrolled to smoothly and highlighted, and the
highlight follows the scroll. Page Up and Page Down walk the sections and go on to the pages
around, as on the client pages.
**Means:** #902 reuses the one scroll spy (`ui/elements/scroll_spy.h`) through Settings' shared
navigation (`SettingsScreen::bind_navigation`, `set_subsection`, `turn_from`), so no page has its
own copy. Up and Down on the game options pages move through the whole page. The Triggers page
lists the player's own sets first, then the base sets, and gets Page Up and Page Down too. The
wiki's pages for these screens were updated.

### 2026-12-08 · maintainer · The notify area at the top left is off by default
**Decision:** **Lines at the top left** (`contimes`) starts at 0, so no console lines show at
the top left of the screen unless the player turns it up in Settings.
**Means:** the client's default for the row is 0 (it was 8). Configs that saved another value
keep it. The Settings wiki page says so.

### 2026-12-08 · maintainer · Row popups stay on screen; number keys get the toggle rows' hold modes
**Decision:** a row's menu (and any other popup opened from a row) must never run off the
bottom of the screen; the bar that binds a number keeps its buttons inside its outline; and a
number's key offers the same three modes as an on/off row's: toggle between the two values,
the second value only while held, the first value only while held, worded and chosen the same
way on Settings rows and on the game options' rows.
**Means:** #903: `<keep-on-screen>` (`ui/elements/keep_in_view.h`) opens the row menu and the theme's
dropdown above their button when there is no room below, or as far up as fits, and keeps them
unseen until placed so nothing jumps. The number bar grows down over the list with a segmented
choice (Toggle · Second value while held · First value while held), the two fields and compact
buttons; the key capture prompt's Cancel is compact too. The holds are
`+p2sr_setting_second` / `+p2sr_setting_first <setting> <a> <b>`: down sets the held value,
up the other one, each saved as typing it is. A `p2sr_setting_switch` bind saved before stays
the toggle. The wiki's Settings and Binds pages describe the modes.

### 2026-12-08 · maintainer · Settings pages are balanced scroll lists; row buttons become icons
**Decision:** the client's settings are spread over several pages of similar size instead of one
"Client" page holding nearly everything. Each page is one scrolling list of its sections with
headings; the navigation scrolls smoothly to a clicked section and its highlight follows the
scroll. A row's "Key & conditions…" and Reset buttons are small icon buttons whose names show as
tips, on Settings and on the game options pages alike.
**Means:** #898 puts the grouping in one table (`features/settings/settings_layout.cpp`):
Timer & splits, Practice, HUD & crosshair, Demos & boards, Performance, General, then Mod
settings. The list's scroll spy is `ui/elements/scroll_spy.h`. The icons are `key` and `reset` in
`ui/theme/icons` (`restart` keeps meaning restart). Shift+Enter and Delete still open the menu
and reset, and the hints under the list still name them. "Reset section" in headings stays a
text button. The labelled button of the keyboard entry (#872) becomes the key icon, its label
the tip. The wiki's Settings paths were updated to the new pages.

### 2026-12-08 · maintainer · The console's filter text is a setting kept between sessions
**Decision:** for the console filter asked for in #897, the maintainer chose the client console's
own filter, not the game's `con_filter_*` variables: its text is remembered from one session to
the next and can be edited both in the console and in Settings.
**Means:** #897: *Settings > Client > Console* gets **Filter** (text, empty by default: no filter).
The console's Filter box starts with the saved text; what is typed into the box is stored in the
setting and saved when the console closes; changing the row changes the box at once. The game's
`con_filter_enable`, `con_filter_text` and `con_filter_text_out` stay untouched.

### 2026-12-08 · maintainer · Applying a mod change: restart only if it is safe, else quit
**Decision:** the Mods page's way to apply a changed switch restarts the game only through a
restart path the client already has, or by closing the game cleanly and starting it again
through the client's own launcher without touching the game folder. If that can't be done
safely, the page offers to quit instead and says so.
**Means:** the client has no game restart path (only the level restart), so #880 adds "Quit to
apply", which asks before it quits. A real restart would need the launcher to wait for the old
game to end, which is a separate task.

### 2026-12-08 · maintainer · The console: developer always on, no penetration error boxes, its display settings in Settings
**Decision:** the game's developer output stays on without being a player setting; the console's
display settings players use belong in Settings; the game's physics penetration error boxes are
off by default. All of it stays changeable from the console for the session.
**Means:** #897: the **Developer messages** row is gone; the client runs `developer 1` and
`phys_penetration_error_time 0` once at the start (the game's help: it only sets how long the
vphysics penetration error boxes show; no cheat flag, no gameplay change). *Settings > Client >
Console* keeps **Lines at the top left** (`contimes`) and gets **Seconds at the top left**
(`con_notifytime`, 8 by default, 1 to 60). These are display settings: the feature table and Run
mode treat them like the console itself (allowed). The game's own console filter
(`con_filter_enable`, `con_filter_text`, `con_filter_text_out`) got no rows: in the game it passes
on only the matched pieces of a line, not whole lines, so the client's console showed fragments;
the console's own filter field stays the console filter (#847) until the maintainer decides
otherwise on #897.

### 2026-12-08 · maintainer · Settings works by keyboard; one label for a row's menu
**Decision:** following the entry below, the Settings screen gets full keyboard use with no
gamepad code, and a row's menu is opened by one labelled button everywhere.
**Means:** #872 adds the keyboard model only (rows, values, sections and pages, the row's menu,
Reset). The button that opens a row's menu is labelled "Key & conditions…", and the game
options' rows (#873) use the same label.

### 2026-12-08 · maintainer · Keyboard and mouse only, no controller support
**Decision:** the client doesn't need controller or gamepad input anywhere; nobody plays it with
one. Every screen is driven by keyboard and mouse.
**Means:** no task adds gamepad navigation, gamepad binds or controller prompts, and a review
finding that asks for them is closed as not needed.

### 2026-12-08 · maintainer · Every finding of the UX review gets fixed
**Decision:** the maintainer had three reviewers go over the client's screens with ui_sandbox
captures and wants all of their findings fixed, not only the serious ones.
**Means:** the findings became issues #871 to #874. #871: the run badge has one shared template
(`theme/run_badge.rml`) with a colour per level on an opaque base, toasts clear the HUD's
bottom-right elements and the demo playback bar, slide when the stack changes, keep errors up
longer and show at most three, and `ui_sandbox --screenshot name.png` writes a real PNG.

### 2026-12-08 · maintainer · The portal hitch on Future Starter's panel gets fixed, whoever causes it
**Decision:** the one-frame hitch for each portal placed on the moving wall panel in sp_a1_intro6
(#845) is to be fixed even if the stock game turns out to cause it. Before calling something stock,
it has to be timed in the game with no client loaded at all, not only with the client's features
off.
**Means:** #845 was reopened and timed in the stock game (D3D9 and `-vulkan`): the stock game has
no hitch there. It came from the in-memory savestates' allocator hook, which is always installed;
`docs/re/savestates.md` ("The CRTs' per-thread data") has the cause and the fix, and
`tests/game/portal_panel.ps1` checks it.

### 2026-12-08 · maintainer · A recorded partner should play like a real player
**Decision:** practising with a recorded partner should feel like playing with a real player: it
follows chamber changes, the player can be either robot, and ping is taken into account. The
work starts from a written plan.
**Means:** #848: `docs/recorded_partner.md` is the plan, and #852 to #857 are its steps (the
server's clock, steering and exact shots, chamber changes, playing as orange, pings and taunts,
the Practice and Board UI). The partner doesn't simulate a latency: its recorded commands run on
the server ticks their client made them for, which already carry the recording player's latency.

### 2026-12-08 · maintainer · The console: developer on, its settings, the game's completion
**Decision:** the client's console starts with the game's developer messages on, with settings
for them and the on-screen line count. It offers the game's own argument completion (map names
for `map`, say), and Tab goes through every match, not only the ones shown.
**Means:** #847: *Settings > Client > Console* gets **Developer messages** (on by default:
`developer 1`) and **Lines at the top left** (`contimes`, 8 by default, 0 to 32). The
console's own filter field is the console filter. The game's completion function runs on the
game thread when the typed line changes (docs/re/console.md). The suggestion list shows 8 at a
time and scrolls with Tab. Tab after a value typed without a completion no longer replaces it
with the bare command name.

### 2026-12-07 · maintainer · In coop the host's Run / Practice mode is both players'
**Decision:** in coop, the host's Run or Practice mode applies to the guest too: the guest
follows each switch, can't switch on its own, and gets the practice tools the game allows a
guest while the host is in Practice.
**Means:** #844: a P2SR host sends its mode over the coop link (`mode run|practice`, even with
the link's row off); the guest's switch and bind show a toast saying the host picks the mode. A
guest can noclip while the host has `sv_cheats` on; its other tools stay unavailable with the
reason. On leaving Practice the host holds `sv_cheats 0` for two seconds so the guest's noclip
goes off first (docs/re/coop.md). With a stock partner nothing changes.

### 2026-12-07 · maintainer · A coop run finishes at the flags
**Decision:** a coop challenge mode run that goes to Practice and back to Run, restarts and
reaches the flags must finish.
**Means:** #843: the client finishes a coop CM run when both players' flags are in, as single
player does at its flag, instead of waiting for the game's result message. The game sends that
message only inside a match session that never had cheats on (docs/re/coop.md), and Practice
turns cheats on. The message still finishes a run that is still running. `p2sr_test_teleport`
takes an optional player number (1 is a coop host's partner) for the tests.

### 2026-12-07 · maintainer · The challenge mode flags work in coop
**Decision:** the challenge mode end flags must work in coop.
**Means:** #841: a coop map the client starts in challenge mode outside the game's own challenge
mode session (Solo Co-op from the Practice screen, a recorded partner, a chamber started with a
partner) has its end flags on every load, the first one included. The client sets
`sv_bonus_challenge` right before the server's level init, which is when the game decides whether
to spawn the flags, through a new hook on `IServerGameDLL::LevelInit` (docs/re/engine_events.md).
A coop map started with challenge mode off gets no flags, even right after a run with it on.

### 2026-12-07 · maintainer · The player guide moves to the wiki
**Decision:** the player guide belongs on the repository's GitHub wiki rather than in `docs/`.
**Means:** #838: the 15 pages of `docs/guide/` are wiki pages now (the index is Home, a sidebar
lists them), with links between them as wiki page links and their pictures in the wiki's
`images/`. `docs/guide/` and `docs/images/guide-*.png` are removed, and the README and docs link
the wiki. AGENTS.md and the PR template say a player-facing change updates its wiki page, through
the `aIIison/client.wiki` git repository. The 2026-12-02 "A player guide in docs/guide" entry
still holds for what the guide says; only where it lives changes. Older entries that name a
`docs/guide/` page mean the wiki page of the same title.

### 2026-12-07 · maintainer · A VPK in the modpacks folder is a modpack
**Decision:** a VPK put straight into the `modpacks` folder should load, not just a folder.
**Means:** #837: `find_packs` lists every single-file VPK and every `_dir.vpk` at the top of the
modpacks folder as a modpack named after the file; a directory file's archives go with it. Such a
modpack is read, refused for a `.phy` and mounted from a copy exactly as a folder's own VPK is.
docs/guide/mods.md is updated.

### 2026-12-07 · maintainer · Practice can start maps in challenge mode
**Decision:** the Practice screen should let the player choose whether a map starts in challenge
mode, and practising with a recorded partner should always be in challenge mode.
**Means:** #833: a **Challenge mode** switch on the Practice screen, kept in the hidden
`practice.challenge_mode` setting. Single-player maps start through the game's own challenge mode
session, and maps started with `map`, `changelevel` or `ss_map` (Solo Co-op) get
`sv_bonus_challenge` at every start of that level, so a restart keeps it. The recorded-partner
start always asks for challenge mode. docs/guide/practice.md is updated.

### 2026-12-07 · maintainer · In practice the Restart key restarts any level
**Decision:** the Restart key should work outside challenge mode too: in practice mode it starts the
current level again from its start, the way it restarts a chamber in challenge mode.
**Means:** #832: `restart::plan_reset` restarts the level in practice on any map (`restart_level`,
or `mp_restart_level` for a coop host; a guest leaves it to the host). Run mode is unchanged: a
chamber restarts, and outside challenge mode the fullgame run resets. docs/guide/binds.md and
menus.md are updated.

### 2026-12-07 · maintainer · The ghost model matches its trail and moves smoothly
**Decision:** the untextured ghost model should be the same blue as its trail, and it should move
smoothly instead of once a tick.
**Means:** #806's follow-up tints the model in the accent at about half its brightness, because the
game brightens a model's colour on its way to the screen and turned the accent cyan. The model,
its pose and the trail are drawn at a clock that moves on by each frame's time between the game's
ticks (`ghost_clock`), so they move every frame. docs/re/ghost.md notes the brightening.

### 2026-12-07 · maintainer · Ghosts are the player model again, untextured
**Decision:** the ghost should be the player model after all, but drawn without its textures in a
see-through look close to the flat figure's. This replaces the 2026-12-06 "Ghosts are flat figures
again" entry; the figure stays only as the fallback where the model can't be drawn.
**Means:** #806 brings back `engine/world/player_model.*`, its signatures and docs/re/ghost.md notes,
and draws the model in the game's untextured `debug/debugtranslucentsinglecolor` material through
its own copy of the model's renderable vtable, tinted in the figure's accent at the same opacity;
`p2sr_status` says whether the ghost is the model or the figure. docs/guide/timer-and-ghost.md is
updated.

### 2026-12-07 · maintainer · One switch edits every HUD layout
**Decision:** the HUD editor's proposal for changing several layouts at once is approved: a
switch on the bar that makes every edit apply to all the layouts, plus a button that copies the
edited layout over the others.
**Means:** #803 adds **Edit all layouts** and **Copy to all layouts** to the HUD layout editor;
the element picker's own "All layouts" switch is folded into it, and the selected element's
**All layouts** button is now **Copy to all**. docs/guide/hud.md is updated.

### 2026-12-07 · maintainer · No coop loading videos
**Decision:** the game's coop loading videos shouldn't play; keeping them from starting is better
than stopping them once they run.
**Means:** #823 keeps the four coop loading videos (`coop_bots_load`, `coop_bots_load_wave`,
`coop_bluebot_load`, `coop_orangebot_load`) from starting in the client's
`playvideo_end_level_transition` wrap, on the host and the guest; the client's loading screen
covers those loads. Other videos play as before. docs/re/coop.md and docs/guide/coop.md are
updated.

### 2026-12-07 · maintainer · Dev builds say which commit they are
**Decision:** a build made from a checkout shouldn't all report the same `0.0.0-dev`; each one
should carry its own version so testers and bug reports can tell builds apart.
**Means:** #822 works the version out on every build (`cmake/version.cmake`):
`0.0.0-dev.<commit count>+<short hash>`, with `.dirty` for uncommitted changes. Release builds
keep the version they are given. Update checks still treat these as dev builds.

### 2026-12-07 · maintainer · Invites accept from a card; Swap host gets its own icon
**Decision:** taking a friend's coop invite should be one click on a popup, not a trip through the
challenge mode browser and a chamber to the coop lobby. The pause menu's Swap host entry should
show a swap icon, not the client's logo.
**Means:** #816 shows the newest invite of each friend as a card with Accept and Dismiss on the
main menu and the pause menu (`coop_lobby::InviteCard`), and the arrival toast says where it is;
the pause menu uses `theme/icons/swap.tga` for Swap host. docs/guide/coop.md is updated.

### 2026-12-06 · maintainer · Ghosts are flat figures again
**Decision:** the ghost should look like a ghost, not a textured player: a flat, half-opaque
figure with an outline, as the first ghosts were. This replaces the player-model part of the
2026-12-03 ghost rule; in coop only the ghost of the robot being played still shows.
**Means:** #806 draws every ghost as the client's figure (`ghost::draw_figure`, crouched when the
run was) and removes the player-model code (`engine/world/player_model.*`, its signatures and
docs/re/ghost.md notes); docs/guide/timer-and-ghost.md is updated.

### 2026-12-06 · PortalRex · Test runs keep the LiveSplit mod off
**Decision:** a test run must never reach a LiveSplit open on the same computer, so the client's
bundled LiveSplit mod is off in every run the test scripts start.
**Means:** #817 adds `Initialize-TestConfig` to `scripts/lib/game_process.ps1`: each run's own
`config.ini` starts with `mods.livesplit = 0` (and the frame cap where the script uses one) unless
the test's config already names it. `game_test.ps1`, `coop_test.ps1` and `bench.ps1` use it.

### 2026-12-06 · maintainer · Trigger zones start hidden in Practice mode
**Decision:** the practice trigger view (*Show triggers*) is off in a fresh config; turning it on
stays a Settings choice.
**Means:** [#807](https://github.com/aIIison/client/issues/807): the `trigger_view` row's default
is 0. As for the `newer_dxvk` default, the maintainer's own issue stands in for the contract issue
a default change needs. A config that has it on keeps it on. The Practice and Settings guides say
it starts off.
### 2026-12-06 · maintainer · A lighter default HUD
**Decision:** a fresh HUD shows less: the Inputs, speed and Attempt elements start off in every
mode's layout and stay in the editor's picker. A layout someone already saved keeps what it has.
**Means:** [#802](https://github.com/aIIison/client/issues/802). The request named a "Velocity"
element; the Velocity readout was already off, so the Speed element (the speed meter) is the one
turned off. `docs/guide/hud.md` says what a new HUD shows.

### 2026-12-06 · maintainer · A recorded coop partner replays its inputs and comes from board runs
**Decision:** for practising a coop map with a partner played back from a demo, the partner runs
the demo's recorded inputs and is moved back to the recorded position when it drifts. Its demo
comes from a board run. A pull-back is shown on screen, and a setting can turn that off.
**Means:** [#775](https://github.com/aIIison/client/issues/775) is split into
[#795](https://github.com/aIIison/client/issues/795) (reading every field of a demo's user
commands), [#796](https://github.com/aIIison/client/issues/796) (an engine provider for one
player's commands) and [#797](https://github.com/aIIison/client/issues/797) (the practice feature).

### 2026-12-06 · maintainer · A PNG decoder library may be vendored
**Decision:** the client may use a third-party PNG decoder library for the crosshair and portal
indicator pictures, rather than a hand-written one.
**Means:** [#781](https://github.com/aIIison/client/issues/781): stb_image 2.34 is vendored in
`third_party/stb/` (PNG only, see `THIRD_PARTY_NOTICES.md`); `decode_image` also reads PNG files.

### 2026-12-06 · PortalRex · Test copies never transfer files with a server
**Decision:** after a public warning about a Source remote-code exploit through coop, every game
copy the test scripts start has custom file downloads and uploads turned off.
**Means:** `scripts/lib/game_launcher.cs` writes `cl_allowdownload 0` and `cl_allowupload 0` into
the test profile's `config.cfg` (the game runs `config.cfg` again after `autoexec.cfg`, so only
that file holds archived cvars), and `scripts/lib/game_process.ps1` adds all four
`cl_`/`sv_` `allowdownload`/`allowupload` cvars at 0 to the command line on both OSes.

### 2026-12-06 · maintainer · Solo Co-op full screen uses ss_pipsplit 2
**Decision:** while the "only your robot's view" row is on in split screen, the game's
`ss_pipsplit` is 2, because at the game's default of 1 the shown robot's view doesn't fill the
screen on some setups.
**Means:** [#772](https://github.com/aIIison/client/issues/772): the fix holds `ss_pipsplit` at 2
while both slots are local players and the row is on, and puts the player's own value back when
the row goes off, the map is left or the client unloads. Online coop is not changed. The RE note
and the Settings guide say so.

### 2026-12-06 · maintainer · The Inputs element's shortest press is one of its options
**Decision:** how long a press stays lit on the Inputs element is set with the element's other
options in the HUD editor, not as a row in Settings > HUD.
**Means:** [#787](https://github.com/aIIison/client/issues/787): the Inputs element has a
**Shortest press shown** option (per layout); a value from the old `hud_inputs_hold` setting moves
into the layouts once, and the old row is no longer listed. The HUD and Settings guides say so.

### 2026-12-06 · maintainer · The crosshair size steps through real window heights
**Decision:** the - and + buttons of the crosshair size row move between common window heights
(480, 720, 1080 and so on), not one pixel at a time.
**Means:** [#788](https://github.com/aIIison/client/issues/788): the row walks a list
(`window_heights`, `listed_step`); a height typed by hand still works. The guide's Settings page
says so.

### 2026-12-05 · maintainer · Coop is tested as real online coop, not only splitscreen
**Decision:** coop changes need a way to be checked between two real games, a host and a guest,
not just in splitscreen, so that the host swap in particular can be tested. The host swap itself
should be close to one click: each player presses the same entry, and the swap happens once both
have.
**Means:** `scripts/coop_test.ps1` runs two hidden, muted copies on one computer, the guest
connecting to the host over loopback; `p2sr_expect_state` checks `coop_role` and `partner`.
docs/testing-coop.md says how it works and what it can't reach: a real swap needs two Steam
accounts ([#782](https://github.com/aIIison/client/issues/782)). The one-click swap is its own issue.

### 2026-12-05 · maintainer · Split screen shows only the controlled robot
**Decision:** in split screen coop, the view of the robot you are controlling fills the screen.
**Means:** [#772](https://github.com/aIIison/client/issues/772): the `ss_fullscreen_active` row
(appended, on by default, allowed) lays the controlled robot's view over the whole screen and
follows the Switch robot key; docs/re/splitscreen.md, the settings guide and docs/verification.md
say so.

### 2026-12-05 · maintainer · Savestates work in split screen
**Decision:** savestates should work in split screen coop, as in single player.
**Means:** [#771](https://github.com/aIIison/client/issues/771): Practice lets the in-memory
savestates save and load while both coop players are on this computer; online coop still refuses
them. `tests/game/splitscreen_savestates.cfg` checks it; the practice guide says so.

### 2026-12-05 · maintainer · Coop maps from the Practice screen start Solo Co-op
**Decision:** picking a coop map on the Practice screen without a coop game running starts it in
Solo Co-op instead of doing nothing. A practice partner played back from a demo is a possible
later mode.
**Means:** [#770](https://github.com/aIIison/client/issues/770): outside a coop session the Practice
screen starts a coop map with `ss_map`, like the Fullgame screen's Solo Co-op (#401); a host still
starts it with the partner, and a guest still can't. The demo partner is #775. The practice guide
says so.

### 2026-12-05 · maintainer · Instant savestates aren't a setting; no portal gun shadow is allowed
**Decision:** savestates are always the in-memory kind when it can start, with no setting to switch
it off. They work in Practice mode only, so they don't count against runs. The verifiers approved
the setting that keeps shadows off the portal gun.
**Means:** [#769](https://github.com/aIIison/client/issues/769) (contract): the `instant_savestates`
row is removed from `core/feature_table.h`; the client always installs the in-memory savestates and
falls back to save files when they can't start. `-p2sr_file_savestates` makes a scripted game use
the save files (`tests/game/savestates.ps1`). `no_viewmodel_shadow` is `allowed`, so a stock setup's
badge reads "Run · legal". The pre-run check and Settings lose the instant savestates row; the
guides and docs/verification.md say so.

### 2026-12-05 — maintainer — Ui can take a screen away (contract)
**Decision:** the contract change in #767 is approved as proposed, append only: `Ui` gets `remove_screen( id )`, and adding a screen id that already exists replaces that screen instead of adding a second one.
**Means:** `ui/ui.h` and its section of docs/contracts.md gain the call and the replace rule; the mod loader removes a mod's screens when it unloads (#762).

### 2026-12-04 — maintainer — Game objects use the SDK's names
**Decision:** a field the game owns is named as the Source SDK names it (`m_vecOrigin`, `m_fFlags`, and a plain name where the SDK has no prefix). Our own structs keep `m_` snake_case. Engine, fixes and frontend code read game objects through typed fields and named methods, never through raw offsets.
**Means:** [#725](https://github.com/aIIison/client/issues/725). `docs/style.md` has the naming row and the rule on reading game objects. Each PR of the issue renames the fields it uses, checked against the SDK headers and `docs/re/`; there are no rename-only PRs.

### 2026-12-04 · maintainer · A coop pair of splits is one checkpoint
**Decision:** a chamber's Blue and Orange splits of the same place show as one checkpoint. Its time is
the later of the two hits, and each player's own time stays visible.
**Means:** [#723](https://github.com/aIIison/client/issues/723): the HUD, comparisons, golds and sum of
best use checkpoints (`data/checkpoints.h`). Trigger sets, stored splits, timer events and the coop link
keep one split per player. The coop guide and docs/triggers.md say so.

### 2026-12-04 · maintainer · The sum of best includes the way to the finish
**Decision:** the time from the last split to the finish is a segment like any other: it has a gold,
named after the chamber's stop rule, and counts in the sum of best.
**Means:** [#722](https://github.com/aIIison/client/issues/722): imports and finished attempts store it;
it isn't a split, so the split rows stay as they are. docs/triggers.md and the timer guide say so.

### 2026-12-04 · maintainer · Savestates are instant by default
**Decision:** savestates use the in-memory kind without a setting to find, at about 350 MB each. The
game's own save files stay as the fallback. Savestates still work in Practice mode only.
**Means:** [#713](https://github.com/aIIison/client/issues/713): the `instant_savestates` row is on by
default. It stays `pending_approval`, since it replaces the game's memory manager in Run mode too, so
a stock setup's badge reads "Run · fixes not verified" until verifiers approve it.

### 2026-12-04 · maintainer · Newer DXVK is allowed in runs
**Decision:** Newer DXVK is approved for runs. The client as a whole still isn't approved for
submissions to the boards.
**Means:** [#720](https://github.com/aIIison/client/issues/720): the `newer_dxvk` row is `allowed`,
so a stock setup's badge reads "Run · legal"; the player guide and docs/verification.md say so.

### 2026-12-04 · maintainer · Virtual calls on game objects go through interface classes
**Decision:** a virtual call on an engine object is written inside the interface class for that object in `src/engine/interfaces/`, and the code that needs it calls that class's named methods. `call_virtual` stays the one shared helper. A class keeps its own slot numbers and version string.
**Means:** [#724](https://github.com/aIIison/client/issues/724): `sdk::IInputStackSystem` in `src/engine/interfaces/input_stack.h` replaces the raw calls in `frontend/menu_cursor.cpp`, and its slots leave `frontend_signatures_t`, since they are the same on both OS. `docs/style.md` states the rule, and `docs/re/frontend.md` names the methods. The other raw call sites are tracked in #725.

### 2026-12-03 · PortalRex · An event for crouch flying
**Decision:** the contract change in #692 is approved as proposed, append only, while the
maintainer is away.
**Means:** `core/events.h` and its section of docs/contracts.md gain `crouch_fly`, so #653 can make
crouch-fly splits work.

### 2026-12-03 · PortalRex · Open issues released while the maintainer is away
**Decision:** every open issue is ready to work on and assigned to PortalRex while the maintainer
is away for a few days, including work the maintainer had started.
**Means:** all open issues are labelled `agent-ready`; #612 and #619 continue on their existing
branches. #387 still waits for verifiers.

### 2026-12-03 · maintainer · Config can return a stand-in value
**Decision:** the contract change in #620 is approved: `Config` gets `set_override`,
`clear_override`, `overridden` and `saved` as proposed, append only.
**Means:** `core/config.h` and its section of docs/contracts.md gain them, so a Settings row's
condition or hold bind can act on any row without changing the saved value.

### 2026-12-03 · maintainer · UI, trigger editor, split and practice feedback
**Decision:** after trying the client, the maintainer asked for these fixes and features:
- **Triggers:** a split rule tied to a map trigger stays in the editor when that map entity is gone; crouch-fly splits need a live event and an editor control; switching Practice to Run always clears the overlay; clicking a trigger in the world selects its rule; the editor's spacing is tidied and the fired-input list moves into its own window.
- **Settings and menus:** a row's bind can be removed from its own menu; Ctrl+F focuses search on every screen that has one; numeric rows can be typed anywhere and bound to two values, with modifier steps; category and sub-section switches crossfade, and returning to the main menu fades too; long times never overlap each other or the next column; a menu's times are loaded before its list is shown.
- **Runs and data:** practice never saves golds; golds get a default baseline from the player's board PB splits; sum of best is unknown when any split has no gold; Practice mode turns `sv_cheats` on by itself; the ghost always races the run selected in Compare, not the PB after a finish; single-player demos stay tick-aligned after seeks.
- **HUD:** an element can be added or configured in every mode layout at once; the type-anywhere, modifier-step and two-value bind rules cover HUD numeric options too.
- **Ghosts:** the ghost is drawn with the player model (Chell in single player, Atlas and P-body in coop), and in coop only the ghost of the role being played is shown.
- **Coop demos:** a coop board run offers both the blue and the orange demo from the menu, and the viewer switches between them mid-playback while keeping the time and splits.

**Means:** #641 to #667. The crossfade replaces the "instant category switch" part of the 2026-12-01 decision (#310); the ghost rule clarifies #371; the crouch-fly event needs its own `core/events.h` contract issue. These are filed for scheduling, not `agent-ready` yet, because several share a scope folder.

### 2026-12-03 · maintainer · Coop spawn fix always on, with no pause screen
**Decision:** the coop spawn fix, after SourceAutoRecord's PR #393, is always on and has no
setting. The short pause it makes at high ping only holds the game still. It shows no CM board or
pause screen.
**Means:** #624 adds `coop_spawn_fix`, an allowed row with no Settings entry. The hold hides the
pause image on both sides (docs/re/coop_spawn.md). It acts only when the partner's client
follows the host's schedule; with any other partner the host plays stock (docs/guide/coop.md,
docs/verification.md).

### 2026-12-03 · maintainer · Store read for where resets end
**Decision:** the contract change in #618 is approved: `Store::reset_segments` is added as proposed, append only.
**Means:** `data/store.h` and the `data/store.h` section of docs/contracts.md gain the read; the attempt stats view (#614) reads it directly, its callback is removed, and the reset map shows in game and in the guide.

### 2026-12-03 · maintainer · New features: setting conditions and binds, search, pre-run check, splits, stats, movement HUD, sharing, coop connection
**Decision:** the client gets these features:
- a right-click menu on Settings rows that limits a row to single player or coop, to blue or orange, or to CM, fullgame or practice, and binds any on/off row as a toggle, hold-on or hold-off key;
- a search box in Settings;
- a pre-run check screen that lists what keeps an attempt from counting or from being verified, each with a fix;
- sum of best, the possible time save per split, and gold splits;
- attempt stats per chamber and where attempts get reset;
- practice-only jump and strafe stats on the HUD;
- export and import of HUD layouts and trigger sets;
- the coop connection quality on the HUD.

Showing the partner's inputs isn't wanted.
**Means:** #609 (conditions and binds), #610 (search), #611 (pre-run check), #613 (splits), #614 (attempt stats), #615 (movement HUD), #616 (sharing) and #612 (coop connection). A row's condition can only turn it off, never past Run mode.

### 2026-12-03 · maintainer · Test content may come from the game's files, never into the game folder
**Decision:** for #606 the maintainer allowed in-game tests to build their test modpacks from the
game's own files (player models out of its VPKs), read without changing anything, and only into
the test run's own data folder. Agents leave the maintainer's real data folder and its modpacks
alone, and test with a data folder of their own.
**Means:** `tests/game/modpacks.ps1 -Players` builds its player model pack this way, as the
existing model swap step already did; the rule that the game install is never modified is
unchanged.

### 2026-12-03 · maintainer · The performance fixes are allowed in runs
**Decision:** verifiers reviewed p2boost's performance fixes and attached conditions to five of
them: no timescale drift from `frame_limiter`, `vgui_shadow_skip` only in the coop lobby,
`shadow_depth_fps` only at 0 or 30 to 1000, and cheat protection for `shadow_cull` and
`vgui_screen_fps`. #580 met each one (limiter fixed and measured, hub-only skip, a Run mode
minimum of 30, the last two removed), so the maintainer treats the performance fixes as verified.
The three load rows are the client's own but match commands the rules allow
(`ui_loadingscreen_*`, `sar_loads_uncap`), so they go with them. The client as a whole still isn't
approved for submissions (R-ext).
**Means:** all 14 rows of the `performance` group in `core/feature_table.h` are `allowed`. Still
pending: `newer_dxvk`, `modpacks`, `no_viewmodel_shadow`, and Render scale below 100% or
Intensity other than 1.0. The badge reason for those reads "Unverified fixes on" (badge text
unchanged, "Run · fixes not verified"), and the run-finished reason "unverified fixes were on".
`shadow_depth_fps` keeps its Run mode minimum of 30. The settings notes, `AGENTS.md`'s Run mode
rule, `docs/plan.md`, `docs/contracts.md`, `docs/performance.md`, `docs/verification.md` and the
guide's legal-runs, settings and troubleshooting pages say so. The top note of the legal-runs
page and auto-submit (#387) stay as they are.

### 2026-12-03 · maintainer · No weapon sway and Prevent EHM count as allowed in runs
**Decision:** the two rows that do exactly what an allowed SourceAutoRecord command does
(`sar_disable_weapon_sway`, and `sar_prevent_ehm`, which the rules recommend) are allowed in runs
instead of waiting on the verifiers.
**Means:** `no_weapon_sway` and `prevent_ehm` are `allowed` in `core/feature_table.h`, so they no
longer set "fixes not verified"; `docs/verification.md` and the guide's settings and legal-runs
pages say so. `no_viewmodel_shadow` stays pending.

### 2026-12-03 · maintainer · The coop stats popup timing isn't a concern
**Decision:** how `hide_cm_popup` behaves in coop Challenge Mode doesn't matter for verification,
and coop timing is about to change anyway, so there is nothing to measure or match to SAR's
partner rule now.
**Means:** #597 closes as not planned; `docs/verification.md` drops it from the open questions.

### 2026-12-03 · maintainer · No in-game check on a Linux GPU
**Decision:** nobody will run the Linux fixes on a machine with a real GPU, so that check is no
longer owed. A Linux port is done once it installs, its values are noted in `docs/re/` and a
hidden Linux run (software Vulkan) shows it active.
**Means:** #215 closes without a depth map seen rendering on Linux; `docs/verification.md`'s Linux
section says the Linux rows rest on the Windows measurements and those hidden runs.

### 2026-12-03 · maintainer · HUD readouts show at most 2 decimals in Run mode
**Decision:** the speedrun rules allow position, angle and velocity HUDs at most 2 decimal places
(`sar_hud_precision` and `sar_hud_velocity_precision`, 0 to 2), so in Run mode the client's
readouts show no more than 2, whatever the saved layout asks for. Practice mode keeps up to 3.
**Means:** #596 adds `hud::shown_decimals` (`features/hud/hud_readouts.h`); the HUD editor's row
reads "Decimal places (up to 2 in runs)", and `docs/guide/hud.md` and `docs/verification.md` say so.

### 2026-12-03 · maintainer · The feature table's Run mode minimum is approved (contract)
**Decision:** the new `feature_info_t::m_run_minimum` field from #580 is an approved change to the
frozen `core/feature_table.h` contract: a rate row can name the lowest non-zero value Run mode
allows, and a value below it counts as off in Run mode.
**Means:** `docs/contracts.md` describes the field (it landed with #595); only `shadow_depth_fps`
uses it (30).

### 2026-12-03 · maintainer · Every feature is checked against the speedrun rules, with measurements
**Decision:** before the client goes to the verifiers, every row of the feature table gets a
verdict against the Portal 2 speedrun rules (rules.portal2.sr and what speedrun.com links), and
each verdict rests on something measured in the game (game time against wall time, tick counts,
what is drawn, demo contents), not on how the code is supposed to behave. The five notes the
verifiers wrote about p2boost's fixes are treated as claims to reproduce or disprove with numbers.
A performance fix that the checks would leave as practice only is taken out of the client
completely (its code, row, setting, tests and docs), with the reason kept under "Investigated and
rejected" in `docs/performance.md`; no performance fix stays as a practice-only row. A fix that
is legal only under some condition (a value range, certain maps) keeps working, and Run mode
enforces the condition. The demos' verification stamps must show what each row really does in
the run.
**Means:** #580 adds `docs/verification.md` (one row per feature: rule, risk, measurement,
result, status) and the repeatable `tests/game/timescale.ps1`. `frame_limiter` was found to run
game time ahead of wall time and is fixed; `shadow_depth_fps` is off in Run mode below 30
(`m_run_minimum` in `core/feature_table.h`); `vgui_shadow_skip` acts only in the co-op hub;
`shadow_cull` and `vgui_screen_fps` are removed. `docs/guide/legal-runs.md` and
`docs/performance.md` follow.

### 2026-12-03 · maintainer · The client's menus get sounds
**Decision:** the client's screens should no longer be silent. Pointing at, clicking, switching and
stepping things, going back, and screens coming and going make sounds, taken from Portal 2's own
stock UI sounds and played through the game's sound system at runtime, so nothing is added to the
game folder. Every screen sounds the same because the shared components make the sounds, hovers
are limited so a fast sweep doesn't rattle, and players can switch the sounds off and set their
volume in Settings > Audio (on by default).
**Means:** #584 adds `src/ui/ui_sounds.*` (a listener on the UI's RmlUi context, so every
clickable element sounds by its click action), `sdk::IEngineSound` and
`EngineBridge::play_ui_sound` in `src/engine/`, and `src/features/settings/menu_sounds.*` with the
**Menu sounds** and **Menu sound volume** rows on the Audio page. The picks per action are listed
in `docs/guide/settings.md` for the maintainer to adjust; `docs/re/menu_sounds.md` has the
engine notes. Linux confirms the sound slot in #591.

### 2026-12-03 · maintainer · The HUD editor draws only shown elements; the rest come from a picker
**Decision:** the HUD layout editor no longer puts hidden elements on screen, so a HUD with many
elements (mods may add a hundred) stays readable. Elements are brought in through an Add element
picker on the editor's bar, which lists every element by where it comes from (the client or each
mod), can be searched and has a switch per element; it must stay smooth with hundreds of entries
and cost nothing while closed. A remove action on the selected element hides it again. All of this
works on the layout being edited, each mode's separately, and is saved like any other edit.
**Means:** #585 drops the editor's Show hidden switch and the selected element's Visible switch
for the picker (`src/features/hud/hud_picker.*`, a scrolling window of rows) and a Remove button
(Delete). An element's frame fades in and out with it. `hud_element_t` gains `m_source`, which the
mod loader fills with the mod's name. `docs/guide/hud.md` describes the picker.

### 2026-12-02 · maintainer · Demos carry verification data in SourceAutoRecord's layout
**Decision:** every demo the client records carries what verifiers check in a SourceAutoRecord
demo: a file checksum, the client's identity and binary checksum, Run or Practice mode and the
run status, the settings at the start and each change, game file checksums and timer events. It
is written in SourceAutoRecord's own custom data framing, message types and checksum placement,
byte for byte where tools depend on them, so existing verifier tools (mdp and others) read our
demos. The code is our own; SourceAutoRecord is only the reference for the layout. Where the
layout would name SourceAutoRecord, the demo names P2SR Client instead. Players read the data on
the Demos screen; a dev command prints it.
**Means:** #583 adds `engine/demo_recorder_data.*` (the recorder's `RecordCustomData`, slot 14,
`docs/re/engine_events.md`) and `features/demos/demo_stamps.*`, `stamp_format.*` and
`stamp_summary.*`, the Demos screen's Verification block and `p2sr_demo_verify`. The client's
binary checksum sits in the field SourceAutoRecord uses for its own, so verifiers whitelist our
checksums the way they whitelist SAR builds. SourceAutoRecord's signed checksum needs its private
key and is not written. Linux follows in #587. `docs/guide/demos.md` and
`docs/guide/legal-runs.md` describe it.

### 2026-12-02 · maintainer · No frame time floor above 1000 fps, always on
**Decision:** the client removes the engine's 1 ms minimum frame time, the clamp that makes game
time and physics run faster than real time above 1000 fps, as SourceAutoRecord's frame time
uncap option does (a reference only). It is not a player choice: always on, no Settings row, and
allowed in runs, the same treatment as the portal gun fix.
**Means:** #579 adds the `frametime_uncap` row (`allowed`, on, unlisted) and
`src/fixes/fps/frametime_uncap.*`, which skips the floor in Host_AccumulateTime while a level runs
and keeps it during loads. The PR asks the maintainer to confirm `allowed`. Linux follows in
#581. `docs/guide/legal-runs.md` and `docs/re/frametime.md` describe it.

### 2026-12-02 · maintainer · Showcase in-game footage: scripted pointer, capture that doesn't throttle
**Decision:** everything in the showcase that lives in the game (the HUD and its editor, trigger
zones and editing them, the performance overlay) is real in-game footage, not ui_sandbox. That
needs a way to drag in the client's screens from a hidden game's script without OS input or
anyone's mouse, and the performance overlay must show the game's real frame rate, which the
per-frame capture had pulled down to its own pace.
**Means:** two test-mode-only commands (#574, docs/testing.md): `p2sr_test_pointer` drives the
UI's own scripted pointer through its normal input path with a drawn arrow (the arrow and the
key names moved from `tools/ui_sandbox` to `src/ui`, shared with `--timeline`), and
`p2sr_test_record` saves a frame only every 1/fps s of wall time, reading it back a few frames
later on a worker thread, so the game runs uncapped. Scripts also get `p2sr_wait_seconds`.

### 2026-12-02 · maintainer · Showcase footage shows the screens in real use
**Decision:** the showcase's second cut wants the client's screens recorded as they are used
(the HUD editor, the trigger editor, settings, the browsers) instead of stills with pans, and
the UI clips must play smoothly: one continuous run per clip, so sample data, graphs and tweens
don't restart between frames as the first cut's one-run-per-frame clips did. Gameplay of the
features in use is recorded in a hidden game and sped up in the edit.
**Means:** `ui_sandbox --record <folder> --frames N --fps F` renders a clip in one run on a fixed
step per frame (the UI's clock too, `set_ui_clock` in `ui_backend.h`), and `--timeline <file>`
plays scripted pointer, wheel and key input through the UI's own input path, with a drawn
cursor (`tools/ui_sandbox/timeline.h`). The showcase repo keeps the timelines and scripts.

### 2026-12-02 · maintainer · An option to keep running at full speed while unfocused
**Decision:** like SourceAutoRecord's option of the same purpose, the client can stop the game
from yielding the CPU while its window isn't focused. Players switch it in the menus, and the
project's own background game runs use it so they aren't slowed down.
**Means:** #563 adds the `no_focus_sleep` row ("Don't sleep when unfocused", *Settings > Client >
Fixes*): saved, off by default, `allowed`. `scripts/lib/game_process.ps1` starts every background
game with the new `-p2sr_no_focus_sleep` launch switch, which turns the row on in that run's own
data folder. Linux follows in #565. `docs/guide/settings.md`, `legal-runs.md`, `docs/testing.md`
and `docs/re/fixes.md` describe it.

### 2026-12-02 · maintainer · Demos can't change the player's setup as they play
**Decision:** commands a demo carries are blocked during playback, the way SourceAutoRecord's demo
blacklist works (a reference only, never copied). It is on by default with a default list aimed at
what changes the player's setup or session: configs, binds, aliases, settings such as sensitivity,
field of view and volume, connecting, quitting, the console and cheats. The default list must never
block the `+`/`-` input commands a demo carries, nor anything playback needs, and the commands coop
timing relies on always run. Players pick off, the list or all commands in the Demos settings and
edit the list there, never through the console. It only affects playback, so it is allowed in run
mode.
**Means:** #548 adds `src/features/demos/demo_commands.*`, extends the demo command read patched by
#545 (`src/engine/demo_player.*`) into one filter, the two rows in *Settings > Client > Demos*, the
RE note "Blocking a demo's commands" in `docs/re/demo_playback.md` and a section in
`docs/guide/demos.md`.

### 2026-12-02 · maintainer · Heavy entities are always sent when hosting coop as blue
**Decision:** sending heavy entities all the time is not a player choice after all. It is always
on, but takes effect only in coop and only when the local player is blue (Atlas); in single player
and as orange it does nothing. Being a fix with no option, it is allowed in runs, like the portal
gun fix. This replaces the earlier wording that made it a pending, off-by-default Settings row.
**Means:** #547's `send_heavy_entities` row is allowed and on, with no Settings row (#310), and
works only while this game hosts coop (the host always plays Atlas). `docs/guide/settings.md`,
`legal-runs.md` and `docs/re/server_fixes.md` say so.

### 2026-12-02 · maintainer · SourceAutoRecord's server fixes come to the client
**Decision:** the client gets its own versions of three of SAR's server fixes: always sending
heavy entities to a coop partner, keeping a partner connected through a failed Steam logon check,
and control over entity slot serials. Keeping slots off the EHM serial is acceptable in runs, but
setting a serial to cause EHM on purpose is a practice tool only. The Steam logon fix is switched
on by default.
**Means:** #547 adds `send_heavy_entities` (changed later the same day, see above) and
`prevent_ehm` (pending approval, off, rows under *Settings > Client > Fixes*), `keep_steam_logon` (allowed, on, no row as it only corrects the
game, #310) and `custom_ehm` (practice only, the **Set slot serial** key). Linux follows in #556.
docs/guide (settings, practice, binds, legal-runs) and docs/re/server_fixes.md were updated.

### 2026-12-02 · maintainer · The portal gun's view model options come over from SourceAutoRecord
**Decision:** the client gets SourceAutoRecord's three view model options, written anew: no
weapon sway, no shadows on the portal gun, and the fix for the portal gun disappearing. The first
two are player choices: Settings rows, off by default, not yet approved for runs. The third is not
a choice: it is always on, has no row, and is allowed in runs, since all it does is put back the
gun the stock game should have had.
**Means:** #546 adds `no_weapon_sway` and `no_viewmodel_shadow` (`pending_approval`, a new
*Portal gun* section under *Settings > Client*) and `fix_viewmodel` (`allowed`, on, unlisted).
Linux follows in #552. `docs/guide/settings.md`, `legal-runs.md` and `troubleshooting.md` describe
them; `docs/re/viewmodel.md` has the notes.

### 2026-12-02 · maintainer · Game options rows for portal visibility and save screenshots (#549)
**Decision:** two more game cvars get Video page rows: `r_portal_use_pvs_optimization` and
`save_screenshot`. The client's own default for both is off (the stock game turns them on), and the
client keeps them across restarts like the frame cap and field of view.
**Means:** the rows are "Portal visibility optimization" and "Screenshots with saves", both
toggles in the Quality section. Unlike the other kept options, the client owns the value: it sets
it (off when nothing is saved) on the first frame and at every level start, so a load or a config
can't turn it back on, and the live value is never read back at exit. `docs/guide/settings.md`
lists the rows.

### 2026-12-02 · maintainer · Single-player demos start aligned to their tick pairs
**Decision:** single-player demos must play back smoothly. The client always fixes how a demo's
start lines up with the game's `sv_alternateticks` tick pairs, the way SourceAutoRecord's
`sar_demo_remove_broken` does it (used as a reference only, never copied). The fix touches only
demo playback, never live play, and leaves coop demos alone. `sv_alternateticks` always goes back
to its earlier value when playback ends or stops. The demo's own commands are held while the fix
runs, and the timer, the CM demo HUD, the playback bar and test captures treat the demo as started
only once the fix is done.
**Means:** #545 adds the fix (`src/features/demos/demo_start.*`, `src/engine/demo_player.*`), the
RE note "Starting a demo aligned" in `docs/re/demo_playback.md`, and a line in
`docs/guide/demos.md`. The Linux signatures are #553.

### 2026-12-02 · maintainer · The showcase video lives in its own private repo
**Decision:** the client gets a showcase video: real gameplay mixed with motion graphics, cut to
a song the maintainer picked. Its project files never go into this repo, but they are versioned:
they live in the private repo `aIIison/client-showcase`, with the edit as code (Remotion), media in
Git LFS and every finished cut tagged. Gameplay is rendered from demos in a hidden game, as for
tests; the client's screens come from `ui_sandbox`.
**Means:** nothing in this repo changes for it. Footage tools that need the client stay in the
showcase repo unless a dev-only capture helper is worth adding here through its own PR.

### 2026-12-02 · maintainer · Swapping the coop host is a real, legal host swap
**Decision:** two coop players on the client can swap who hosts, but only as a real swap: the
result must be the same as if the other player had started from the stock main menu and invited
the first. The new host really runs the listen server, owns the session and plays Atlas. Swapping
robots or teams, or making the game merely look as if the other player hosts, is not wanted,
because who hosts matters for runs. Both players have to agree, and the run that was going ends.
**Means:** [#431](https://github.com/aIIison/client/issues/431): `coop::HostSwap` drives only the
game's own leave, create, invite and join steps; the pause menu offers Swap host only when both
players run a client with coop protocol 2. docs/re/coop.md (Coop host swap) and docs/guide/coop.md
describe it.

### 2026-12-02 · maintainer · Each event takes up to 64 listeners (contract #539 approved)
**Decision:** the frame event had filled its 32 listener slots, so one more listener silently
left another out (the game test runner, in #530's first version). The maintainer approved
doubling the table instead of making each new feature squeeze into an existing listener.
**Means:** [#539](https://github.com/aIIison/client/issues/539): `Events::max_listeners` in
`core/events.h` is 64. Dispatch walks only the slots in use, so nothing changes per frame;
the fixed table grows by a few KB. docs/contracts.md says so.

### 2026-12-02 · maintainer · A challenge mode demo shows the CM timer like a live run
**Decision:** watching a challenge mode demo should show the challenge mode HUD as it looked
during the run: the time, the splits as the demo reaches them, and the chosen comparison with its
deltas. It follows the demo's own ticks, so pausing, the speed, seeking and rewinding keep it
right; a rewind takes the splits back to the new point. Nothing from a watched demo is ever saved
as an attempt, a PB or a gold.
**Means:** [#530](https://github.com/aIIison/client/issues/530): `features/demos/watched_run.*`
reads a played demo's run (the final time from the demo index for the player's own demos, else
the demo's length; the splits replayed through the chamber's split triggers like a board run's)
on its own thread. The timer gets `watch`, `set_watched_run` and `stop_watching`: a watched run
follows the game's tick during playback, never stores, never sends timer events and never counts.
During a watched demo the HUD uses its challenge mode layout. `Client::play_demo` starts the
watch, since the engine has no getter for the played file. The guide's demos page says what the
player sees.

### 2026-12-02 · maintainer · A performance overlay that scales from one number to full stats
**Decision:** the HUD offers a performance overlay that the player can keep as small as a frame
rate counter or open up to frame time statistics with graphs, every part of it chosen in its
options. It starts switched off, and while off it costs nothing.
**Means:** [#502](https://github.com/aIIison/client/issues/502): a `performance` element
(`screens/hud/performance.rml`, on the readouts' `readout.rcss`), hidden in every layout by
default, showing the FPS (on), frame time, 1% low and min / max, and a frame time graph and an
FPS graph with their length (2 to 10 s) and tops as options, plus the title, labels and layout.
`features/hud/hud_performance.h` keeps the frame times in fixed rings (no allocation per frame),
works the numbers out four times a second and formats only those shown that read differently;
the graphs come from a new `<graph>` element (`ui/elements/graph_element.h`) in the theme's colours whose
geometry is built again only when its points change, at most 30 times a second while shown. The
player guide's HUD page lists it.

### 2026-12-02 · maintainer · Every screen event runs on the game thread
**Decision:** screens' events (clicks, keys, typing) reach game state, so they belong on the game
thread, as the UI contract already says. The fix is one shared hand-off in the UI layer for every
screen, not a hand-off per screen: the UI backend queues each event where RmlUi raises it, and the
game thread runs the queue once a frame. Events therefore run one frame after the input.
**Means:** [#504](https://github.com/aIIison/client/issues/504): `UiBackend::raise_event` and
`run_events` over a fixed lock-free ring (`core/spsc_ring.h`, which the UI's input ring now uses
too); the client runs the queue as its first frame listener and `ui_sandbox` in its loop. A
destroyed model's queued events are dropped, and a text field's model shows no value older than
what was typed until its change has run. The Modpacks page's own hand-off from #488
(`modpacks/page_requests.h`) is gone. `ui/ui.h` and `docs/contracts.md` are unchanged.

### 2026-12-02 · maintainer · The HUD gets SAR's basic readouts, each one fully customizable
**Decision:** the HUD offers the plain readouts runners know from SourceAutoRecord (the player's
position, view angles and velocity) as client elements of their own, and the player can tune every
part of each one. They start switched off, so the default HUD looks the same as before.
**Means:** [#501](https://github.com/aIIison/client/issues/501): `position`, `angles` and
`velocity` elements (`screens/hud/position.rml`, `angles.rml`, `velocity.rml`, sharing
`readout.rcss`), hidden in every layout by default. Each has its axes, decimal places (0 to 3),
a title, axis labels and a column or one-line layout as options; the numbers come from
`features/hud/hud_readouts.h`, which formats an axis only while its element shows and only when
the value reads differently at the shown precision. The player guide's HUD page lists them.

### 2026-12-02 · maintainer · Modpacks may never change collision
**Decision:** a collision file (`.phy`) changes a model's physics shape and so gameplay, so no
modpack may carry one. A modpack that holds a `.phy` anywhere in it, loose in its folder or inside
one of its VPKs, is refused whole: never mounted, in a run or in practice. The Modpacks page shows
it as refused with the reason and the file found.
**Means:** [#517](https://github.com/aIIison/client/issues/517): `scan` refuses such a pack and a
mounted one that gains a `.phy` comes out at the next apply; the collision reload kind, its
counter and its page text are gone, `.phy` is no longer a model file the client packs, and the
guide's modpacks section and `docs/re/modpacks.md` say so.

### 2026-12-02 · maintainer · The first start brings the player's own data from the boards
**Decision:** a player who already has board times shouldn't find an empty client. Once the game
reports the Steam ID, the client reads, once and in the background, everything the boards know of
that player that the client can use: the PB of every challenge mode chamber, each chamber's PB
history, and golds from the segments of their board runs. Nothing is made up and nothing is ever
sent to the boards. Imported rows stay marked as coming from the boards, a faster local run still
wins, the reads are spaced out and can be stopped, a small toast reports progress, and Settings
has a button to import again. Nothing runs per frame while no import does.
**Means:** [#523](https://github.com/aIIison/client/issues/523): `features/boards/board_import.*`
(one request at a time, 250 ms apart, written in one store write when every answer is in, so a
failed or cancelled import changes nothing); store schema 3 adds a `source` column to `pb_history`
and `golds` and a `board_pbs` table, and `Store::import_board` is appended to `data/store.h` (append
only; the maintainer approved this contract change on the PR, 2026-12-02).
The hidden `leaderboards.imported` setting remembers whose data came in. Settings headings take a
button through one call (`SettingsScreen::set_heading_button`), which HUD's "Edit layout" now uses
too. `ui_sandbox --cm imported` shows the browser filled only by an import. docs/contracts.md and
the guide's challenge mode, settings and timer pages say so.

### 2026-12-02 · maintainer · A modpack change applied in a map restarts the level
**Decision:** some modpack changes only fully show once the map loads again, so whenever a change
applies while a map is loaded (Reload, the folder watch, switching a modpack on or off), the client
restarts the level itself, once per change. A challenge mode chamber restarts through the Restart
key's path, so a run's attempt ends as a reset; other maps use the restart the game itself offers.
Nothing restarts in the menu.
**Means:** [#503](https://github.com/aIIison/client/issues/503): `modpacks/level_reload.h` picks
the restart per mode (the Restart key in a chamber, `restart_level` in single player,
`mp_restart_level` for a coop host, none for a coop guest), the Modpacks page's "What Reload does"
and the guide's modpacks section say so, and `tests/game/modpacks.ps1` checks the restart.

### 2026-12-02 · maintainer · The UI styles any HUD element (contract #512 approved)
**Decision:** the maintainer approved adding `set_hud_element_style` to `ui/ui.h`, appended next to
the anchor call. The UI scales an element about its anchor point, multiplies its opacity into the
element's own show and hide fade, and switches its panel off through a class on the document's
body that the theme reads; every change tweens in 0.12 s. The HUD registry applies the size,
opacity and background options through it for every element, the fullgame timer's and mods'
included, and the client's documents stop binding those three themselves. The mod API stays as it is.
**Means:** [#512](https://github.com/aIIison/client/issues/512): `Ui::set_hud_element_style`
(docs/contracts.md), `UiBackend::style_hud`, the `.hud-bare` rules in `theme/components.rcss`;
`HudRegistry::style` calls it, `hud_element_size` reports the scaled size so the editor's frames no
longer scale it themselves, and `screens/hud/*.rml` keep only their own options. The player
guide's HUD page no longer says the fullgame timer and mods' elements lack the options.

### 2026-12-02 · maintainer · The desktop icon gets a background; the menu logo doesn't change
**Decision:** the client's desktop icon must read on light desktops too, so it gets a background,
while the logo shown in the client's own menus stays as it is.
**Means:** the desktop and taskbar icons (`res/p2sr.ico`, `res/p2sr.png` for the Linux menu entry,
the game window's icon in `src/os/app_icon.h`) are the mark on a rounded dark tile, built by
`scripts/make_icons.py` from the bare mark (`res/p2sr_mark.png`). The menus keep
`src/ui/theme/icons/p2sr.tga`.

### 2026-12-02 · maintainer · The boards know the player from the main menu on
**Decision:** the client reads the player's Steam ID from the Steam API when the game starts,
instead of waiting for the first map, so the boards' profile is set in the main menu. The local
player's info stays the fallback, and a missing Steam API never crashes the game.
**Means:** [#495](https://github.com/aIIison/client/issues/495): `src/engine/steam_user.*` calls
steam_api's flat exports `SteamAPI_SteamUser_v021` and `SteamAPI_ISteamUser_GetSteamID` (the
shipped `steam_api.dll` has no plain `SteamUser` export; the flat getter also sidesteps the
compilers' different `CSteamID` return conventions). `docs/re/steam_user.md` has the evidence.

### 2026-12-02 · maintainer · Every HUD element is customizable in the HUD editor
**Decision:** the HUD editor sets more than where an element sits and whether it shows. Every
element has a size, an opacity and a background switch, and each element declares a short list of
its own options (switches, choices and numbers) that the editor shows for the selected element. The
options are saved with each layout. The coming position, angles, velocity and performance elements
use the same mechanism, and the public mod API stays as it is for now.
**Means:** [#500](https://github.com/aIIison/client/issues/500): `features/hud/hud_options.h` holds
the option table and the setting format (a layout's setting keeps its placement and then only the
options that differ from their defaults); the timer, status chips, inputs, speed and attempt
elements declare their options; the editor's options panel edits them. A mod's element (and the
fullgame timer) get the common options once the UI can style a document it doesn't own, proposed
as contract [#512](https://github.com/aIIison/client/issues/512). The player guide's HUD page lists
the options.

### 2026-12-02 · maintainer (review of #513) · Render scale and Intensity aren't approved for runs
**Decision:** verifiers haven't approved Render scale or Intensity, and Render scale only works
because the client lifts `mat_viewportscale`'s cheat flag. Render scale below 100% and Intensity
other than 1.0 therefore count like the performance fixes: the badge reads "fixes not verified"
while either is on, and times still count. At 100% and 1.0 they leave the badge alone.
Brightness is the game's own setting and stays legal.
**Means:** [#497](https://github.com/aIIison/client/issues/497): `display_unverified( )` in
`platform/display_adjustments.h`; the run badge reads it every frame with `sv_cheats`
(`run_mode::RunMode::set_display_source`), and `make_badge`/`setup_run_status` take it. The two
rows' descriptions, docs/guide/settings.md, legal-runs.md and troubleshooting.md say so.

### 2026-12-02 · maintainer · p2boost's display adjustments come to the client
**Decision:** the client takes over p2boost's display adjustments so the game's own brightness
works under the `-vulkan` renderer. The monitor gamma pass runs only in a window, bordered or
borderless: in exclusive fullscreen the game's own gamma ramp already reaches the screen, and a
second pass would double it. `mat_viewportscale` gets a Video row, Render scale, shown as a
percentage, and the picture is always stretched back to fill its slot; players get no switch for
that stretch. `r_intensity`, p2boost's brightness multiplier, gets a row beside Brightness.
**Means:** [#497](https://github.com/aIIison/client/issues/497): `platform/display_adjustments.*`
(the passes run from the render hook's Present; SetViewport is hooked there too), the shader in
`ui/shaders/monitor_gamma.hlsl`, and the Video rows Render scale, Brightness and Intensity
(`features/game_options/`), both new values kept across restarts. The Render scale row needs
`mat_viewportscale` without its cheat flag, which the client removes while it runs; it only
changes how the picture is drawn. `mat_viewportupscale` is no longer read. The Intensity row
starts at 0.2, not 0, so the screen can't be made fully black. docs/re/display_adjustments.md;
the Linux viewport patch is #510, handing the hooks to the fixes is #511.

### 2026-12-02 · maintainer · Switching a modpack off never crashes the game
**Decision:** taking a loaded modpack out (its switch on the Modpacks page) must leave the game
running, in a map and in the menu, with the stock files back. Where it can't be done safely at
that moment, it waits until it can.
**Means:** [#488](https://github.com/aIIison/client/issues/488): the page's clicks run on the
game thread (`modpacks/page_requests.h`), a change never applies while a load runs
(`apply_wait`), and `tests/game/modpacks.cfg` switches the modpack off in a running map.
`docs/re/modpacks.md`, "Switching a modpack off", says what was found.

### 2026-12-02 · maintainer · The stock cheated-run popup never shows
**Decision:** the game's own dialog for a challenge mode run finished with cheats on must not
appear; the client's run-finished panel already tells the player that cheats were on.
**Means:** [#489](https://github.com/aIIison/client/issues/489): `hide_cm_popup` also drops the
client's `ChallengeModeCheatSession` handler (docs/re/frontend.md, "The cheated-run popup").

### 2026-12-02 · maintainer · The client starts from its own shortcut, not Portal 2's launch option
**Decision:** installing the client leaves Portal 2's Steam entry as it is. The installer adds a
shortcut that starts the client directly (desktop and Start menu on Windows, an applications menu
entry on Linux), and the guides explain how players can add the client to Steam as a non-Steam
game if they want it there. Players are never asked to add `-vulkan`: the client already picks the
Vulkan renderer when it starts the game. Safe mode gets its own shortcut instead of a launch
option switch, and uninstalling removes the shortcuts with the client.
**Means:** [#494](https://github.com/aIIison/client/issues/494): `scripts/install.ps1` writes the
Windows shortcuts (P2SR Client, P2SR Client (safe mode), Uninstall P2SR Client) and
`Uninstall.cmd`; the new `scripts/install.sh` installs the Linux package and writes
`p2sr-client.desktop` and `p2sr-client-safe.desktop`. The Linux boot step now finds the game
through Steam when its arguments are only switches, as Windows already did, and unit tests check
that both direct starts add `-vulkan`. README, CONTRIBUTING, `docs/plan.md`, `docs/releasing.md`,
the player guide and the release notes no longer mention a launch option.

### 2026-12-02 · maintainer · The pause menu restarts the whole run in fullgame and chapter runs
**Decision:** out of challenge mode, in a fullgame or chapter run, the pause menu offers Restart run
in place of Restart chamber, and it starts the entire run again.
**Means:** the pause menu's Restart follows the restart key's plan (#400): "Restart run" for a
fullgame or chapter run, "Restart chamber" in a challenge mode chamber, and where the key can't act
the entry is off and says why.

### 2026-12-02 · maintainer · The pause menu's chamber selector gets the CM browser's sidebar
**Decision:** Select chamber in the pause menu shows, next to its chamber list, the same panel the
challenge mode browser shows for the highlighted chamber: its numbers, attempts, PB history,
board and toggles. Both screens use one shared implementation of that panel, never a copy.
**Means:** [#491](https://github.com/aIIison/client/issues/491): the panel's model is
`cm::ChamberPanel` (`features/challenge_mode/chamber_panel.h`) and its markup the `p2sr-chamber-panel`
template with its style sheet (`ui/screens/challenge_mode/chamber_panel.rml` and `.rcss`);
`CmScreen` and `PauseScreen` each bind one into their own model and keep only their own buttons.

### 2026-12-02 · maintainer · The stock challenge mode timer gets a setting, off by default
**Decision:** the game's own challenge mode timer (the Portals and Time panel) gets a setting to
show it in game, and it is hidden unless the player turns it on.
**Means:** issue #492 adds the setting and hides the stock panel by default; the client's own
timer stays the one players see.

### 2026-12-02 · maintainer · No restart key hint on the attempt widget
**Decision:** the attempt widget no longer shows a key hint for the instant restart; it gave no
useful information.
**Means:** the hint and the divider above it are removed from the attempt HUD element and from the
theme gallery's copy of it.

### 2026-12-02 · maintainer · The demo viewer's Space key cap was unreadable
**Decision:** the Pause button's Space key cap in the demo viewer must be readable.
**Means:** small primary buttons (the demo viewer's Play/Pause, the trigger editor's Save and test)
get the accent fill that their dark key cap and text were made for.

### 2026-12-02 · maintainer · Performance fixes and Newer DXVK stay on by default
**Decision:** the performance fixes and Newer DXVK remain on by default, even though, until
verifiers approve them, a stock setup's run badge reads "Run · fixes not verified" instead of
"Run · legal".
**Means:** no default changes. A player who wants a "Run · legal" badge today turns off All
performance fixes and Newer DXVK (from the next start) with no modpack loaded; the player guide's
legal-runs page already says so.

### 2026-12-02 · maintainer · IDA evidence accepted for PortalRex's reverse engineering
**Decision:** reverse engineering done with IDA (including idalib) by contributor PortalRex is
accepted in place of REA. Their PRs merge on the usual terms: passing Windows and Linux CI, no
conflicts, and a `docs/re` note that says what was read and how each value was found.
**Means:** the REA-only rule in AGENTS.md ("Reverse engineering: use REA") still applies to
every other contributor and agent; this is an exception for PortalRex's notes, which cite IDA
instead of REA evidence ids. Applied to PRs #469, #473–#480 and #483–#485.

### 2026-12-02 · maintainer · Modpacks mark a run only while one is loaded
**Decision:** modpacks affect the run badge only while at least one modpack is actually mounted,
and then with a reason of their own rather than the performance fixes' wording. The verifier
status of the performance fixes and Newer DXVK stays as it is; which of them keep a stock setup
from reading legal is reported, not changed.
**Means:** [#464](https://github.com/aIIison/client/issues/464): `run_mode` has a `modpacks`
reason ("Modpack loaded: not verified", badge "Run · modpacks not verified") fed by
`Modpacks::mounted( )`, and `Client::run_status( )` counts the `modpacks` row only while one is
mounted. The row itself stays `pending_approval` in `core/feature_table.h`. This replaces the
last sentence of the 2026-12-01 "Modpacks load in runs too" entry. `docs/guide/legal-runs.md`,
`mods.md`, `troubleshooting.md` and `docs/re/modpacks.md` say so.

### 2026-12-02 · maintainer · The client says when a newer release is out
**Decision:** the update check runs on the network worker the client already has, with the
client's existing HTTP code, at most once a day, and sends nothing about the player beyond a
generic `P2SR-Client/<version>` User-Agent. It only tells (a quiet toast and a line with a link
in Settings > About); it never downloads or installs. While the repository is private the
releases address answers 404: that stays quiet (no toast, no repeated errors) and the About line
says the releases couldn't be reached. The address is one constant so it can move to a public
endpoint later. Development builds never nag, and players can switch the check off in Settings.
**Means:** [#385](https://github.com/aIIison/client/issues/385): `features/update_check/`; the
leaderboard's worker runs other features' network tasks (`Leaderboard::run_task`);
docs/releasing.md, "How players hear about a release", describes it.

### 2026-12-02 · maintainer · A player guide in docs/guide
**Decision:** testers and players get a guide written for them, not for developers: install and
uninstall, every screen, every Settings section, Run and Practice mode, what counts as a legal run,
coop, fullgame, mods and troubleshooting. It never tells a player to type a command except
`p2sr_status` for a bug report. Control names come from the UI's own text, not from memory, and
its pictures come from `ui_sandbox`, never from a player's screen.
**Means:** [#386](https://github.com/aIIison/client/issues/386): `docs/guide/` (an index and one
page per topic), its pictures in `docs/images/guide-*.png`, and the README links it. When a screen,
a Settings row or a bind is renamed or added, the guide page that names it changes in the same PR.

### 2026-12-01 · maintainer · What a wall hides is drawn dimmed and dashed
**Decision:** the in-world overlay (zones, ghost, practice markers, debug drawing) has to tell
apart what is in view from what lies behind walls, and has to look as finished as the menus.
The hidden part is drawn dimmed with dashed edges; the depth must come from the existing
`-vulkan` (DXVK) D3D9 path, with no new renderer path, and the overlay keeps its old
always-on-top look, with the reason in `p2sr_status`, wherever the depth can't be used.
**Means:** [#408](https://github.com/aIIison/client/issues/408): the overlay is drawn against
the scene's depth just before the view model (docs/re/world_overlay.md, `engine/world/scene_depth.h`);
docs/style.md, World overlay, gives the look. Linux follows in #446.

### 2026-12-01 · maintainer · Coop runs reset progress from the lobby, the game's own way
**Decision:** a coop campaign run's lobby gets a Reset progress step, so the full progress reset
the rules ask for before every online coop run needs no console. It runs the game's own commands,
and the client writes nothing of the progress itself. A run can still start without it, with a
notice. Because it wipes everyone's coop progress for good, the first press only asks: a
confirm panel says it resets everyone in the game, the partner included, and can't be undone,
and only its button runs it (review on #445).
**Means:** [#399](https://github.com/aIIison/client/issues/399), docs/re/coop.md "Coop progress
reset (#399)". The commands are `mp_mark_all_maps_incomplete` and `mp_lock_all_taunts` (the
rules' names carry a `coop_` the game doesn't have); they only act on a running coop server and
reset every player in it, so the host resets both: with the partner in the lobby, the run's first
map loads for both, the commands run, a partner on the client confirms over the coop link, then
the menu comes back (the match session keeps the progress it was created with), the lobby hosts
the run again and invites the partner again. Alone it resets in a splitscreen game of its own. A
stock partner is reset by the host's game too, but can't confirm it, and the lobby says so. The
player's own progress isn't restored afterwards. In-game tests of it reset the coop progress of
the account the game runs on, so they are run only on an account that may lose it.

### 2026-12-01 · maintainer · Practice shows the map's triggers too
**Decision:** in Practice mode the trigger view is to show every trigger a run depends on: our
split zones and also the map's own trigger entities that entity-input rules hang on, drawn from
the entity's collision box. Showing all of a map's `trigger_*` entities is an extra that the
player switches on. It uses the world overlay's look from #411.
**Means:** [#429](https://github.com/aIIison/client/issues/429): the engine bridge reads the
server's entities at level start (`engine/world/map_entities.h`, `docs/re/map_triggers.md`), the
trigger view draws the tied ones in the accent blue with the rule's name, and *Settings →
Triggers → Show every map trigger* adds the others in grey. `docs/triggers.md` and the World
overlay colours in `docs/style.md` say so. Linux draws zones only until #442.

### 2026-12-01 · maintainer · The HUD works for the coop guest
**Decision:** playing coop as orange, the player who doesn't host, the HUD was dead. Every HUD
element has to work for the guest as it does for the host: the timer, splits, speed, inputs and
comparisons. Whatever the guest's game lacks because the server runs on the host has to come
from the guest's own client or from the coop link.
**Means:** [#428](https://github.com/aIIison/client/issues/428): the engine bridge filled
`game_state_t`'s players only from the server's player entities, so a guest's own player was
always unknown (speed 0, no inputs, no zone or jump splits). On a guest it now reads them from
the client: the local player's networked position, velocity and flags, its view angles, and its
buttons from the client's own `+`/`-` button commands; the partner's networked position too
(docs/re/coop.md, "A guest's own player"). The guest's timer events were already its own
(#103), and comparisons are local. Splitscreen keeps the server's players; the one HUD there
follows the first player, and a HUD per screen half is a separate question.

### 2026-12-01 · maintainer · Every gameplay key is a game bind on one Binds page
**Decision:** Each gameplay action, the client's included, is a console command, and its key is
the game's own bind of that command. One Binds page sets, clears and reads those binds; no
other page holds a gameplay key. The client's own listener for gameplay keys goes wherever a
game bind replaces it. Keys used inside the client's screens (menu navigation, Enter, Escape,
the arrows, a screen's own shortcuts) stay as they are.
**Means:** [#424](https://github.com/aIIison/client/issues/424): the game options pages gain
Binds, which takes every key row from Controls (now the mouse only) plus Restart
(`p2sr_restart`), the practice tools (`p2sr_practice <action>`, a new command) and the trigger
editor (`p2sr_trigger edit` and `zone`). `features/hotkeys/` and UiBackend's key listener are
removed, and with them the `restart_key`, practice, trigger and `console_key` key settings and
`p2sr_hotkey`. A key a player had in one of those settings (or its default: R for Restart, F7
and F8 for the trigger editor) becomes the matching game bind once, at the first level start, replacing
the key's game bind as the old listener overrode it in a map (`game_options/old_keys.h`); Settings never lists a
client key setting. Mods' own key settings stay in their mod's section, since the mod API is
append-only.

### 2026-12-01 · maintainer · Settings hold player choices only; options the game forgets are kept
**Decision:** Settings is for choices a player makes. Rows that only hold what the client
remembers for itself, or that no player would change, leave the list, and each one gets a
fixed behaviour. The frame cap the client offers and sets is 30 to 999, both included, and it
survives a game restart the way the fields of view do. Every game option the client changes is
either kept across restarts or session-only on purpose, with the list written down. Newer DXVK
starts switched on.
**Means:** [#424](https://github.com/aIIison/client/issues/424): the main menu's last chamber,
the Practice screen's last map, the Steam ID the boards follow and the boards' address move to
hidden settings (`menu.last_chamber`, `practice.last_map`, `leaderboards.steam_id`,
`leaderboards.base_url`); the client still keeps and uses them. The Video page's FPS cap row
runs from 30 to 999, and `game_options/remembered_cvar.h` keeps `fps_max` beside `cl_fov` and
`cl_viewmodelfov` (`game_options.fps_max`, written when the page sets it, at every level start and at
shutdown, set again on the first frame); load_uncap's 0 during a load is never kept. The `newer_dxvk` row
defaults to on (the maintainer's own issue stands in for the contract issue a default change
needs), so a run that loads it is `pending_approval` until verifiers approve the build; the
Linux side still waits on #389. The audit of every option is in the PR.

### 2026-12-01 · maintainer · Board runs read demo positions as the feet
**Decision:** the run path and the split replay made from a board run's demo took the demo's
position for an eye and lowered it by 64 units, like the ghost did. They now use it as read.
**Means:** [#435](https://github.com/aIIison/client/issues/435): `boards/board_runs.cpp` keeps
the position, `demo_position_t` names it `m_origin`, and the `demos` comments and
`docs/triggers.md` say it is the feet. Board-run splits replayed from demos can move, since zones
are now judged at the true height; the compared path sits on the floor.

### 2026-12-01 · maintainer · Rewinding keeps the playback bar; Watch demo has to really work
**Decision:** in the demo viewer, going back in a demo must not take the progress bar away: it
stays up and shows where the demo now is, without popping. The run-finished panel's Watch demo
still did nothing after #350/#359, and its real cause had to be found in the game and fixed.
**Means:** [#426](https://github.com/aIIison/client/issues/426). A hidden run showed both causes
(`docs/re/demo_playback.md`, "Seeking back" and "Playing a demo over a challenge mode map"):
- a seek back makes the game stop the demo, load its map again and skip to the tick. The
  controls took that for a new demo and lost its length, so the seek bar went away and the
  position started from 0. They now stay up through it, keep the demo's length and title, and
  show the target position at once; the game's tick during playback is the demo's own, so the
  position stays right. The seek bar shows and hides with `.swap` instead of `data-if`.
- Watch demo ran `playdemo` over the paused chamber. The demo started and was stopped in the same
  moment, as the game closed the chamber's session and shut its server down after it. Watch
  demo now leaves the map like Next chamber and Back, and plays the demo from the menu, the way
  the browser's watch flow does; the finished demo is kept through the level's end for that.
`tests/game/cm_finish.ps1` checks both.

### 2026-12-01 · maintainer · Ghosts stand on the floor
**Decision:** ghosts were drawn about 64 units into the ground and have to stand on the floor,
for ghosts from the player's own runs and from board demos alike, crouched or not.
**Means:** [#430](https://github.com/aIIison/client/issues/430): a Portal 2 demo's recorded view
origin is the player's origin (the feet), not the eye, standing or ducked, as a hidden run
showed (the demo's height equals the player's origin height on the floor, and does not change
when ducking). The ghost took it for an eye and subtracted 64. Board-demo ghost samples now keep
the position as read; local samples were already right (they record the origin). The same
mistaken offset was also in `boards/board_runs.cpp` (the run path and split replay) and the
`demos` doc comments; [#435](https://github.com/aIIison/client/issues/435) fixed that follow-up.

### 2026-12-01 · maintainer · Find why the frame rate halves while playing
**Decision:** with `fps_max 999` the maintainer sees the frame rate drop to about half while the
game takes input (playing) and come straight back when it is paused or the console is open. The
cause is to be found by switching features one at a time, fixed where it lives, and named.
The maintainer then marked the issue critical, to be fixed ahead of other work.
**Means:** [#427](https://github.com/aIIison/client/issues/427). A hidden test game never has
input focus, so it couldn't be reproduced there; the maintainer has exact steps on the issue to
narrow it down further. The first fix takes away the client's share of the in-game path: while
no client screen is open, the pointer moves a captured cursor sends every frame are no longer
queued for the UI (which hit-tested the HUD with each one); the UI keeps only the last
position and applies it once when a screen opens (`ui/ui_backend`).

### 2026-12-01 · maintainer · Changing chamber from the pause menu keeps the session
**Decision:** the pause menu gets a way to pick another chamber that moves the player there
inside the session they are already in. Coop partners can then switch chambers together without
a new invite: only the host chooses, the guest sees that the choice is the host's, and both end
up in the new chamber. In single player the chamber loads in whatever mode the player is in.
**Means:** [#425](https://github.com/aIIison/client/issues/425): the pause menu's "Select
chamber" entry swaps its entries for a chamber list built with the CM browser's rows
(`cm::build_rows`), limited to the session's kind of chamber (coop courses in coop, single
player chapters otherwise). Loading resumes the game and goes through `Client::start_map` in
the current mode: in coop that is the host's `changelevel`, which keeps the partner and starts
no match session. For a guest and during demo playback the entry is greyed out with the reason
as its subtitle. `tests/game/pause_select_chamber.cfg` checks it in splitscreen coop.

### 2026-12-01 · maintainer · Modpacks load in runs too
**Decision:** modpacks are no longer limited to Practice mode: they load in Run mode as well.
Verifiers haven't approved them, so they get the run status the other allowed-but-unapproved
client features have: the badge says not verified while modpacks are on, and attempts still
count, as with the performance fixes. This reverses the "practice only" part of the entry below.
**Means:** [#415](https://github.com/aIIison/client/issues/415): the `modpacks` row in
`core/feature_table.h` is `pending_approval` instead of `practice_only` (a run status change the
maintainer asked for directly, outside a `contract` issue); `run_mode::counting_reasons` already
leaves that status out of what stops an attempt counting. The Modpacks page's "In runs" row and
`docs/re/modpacks.md` ("Run mode") say so. The badge's reason still reads "Performance fixes: not
verified", the text every `pending_approval` row shares.

### 2026-12-01 · maintainer · The approved run saves ship with the client
**Decision:** the Vault and Container Ride saves are the ones published in speedrun.com's Portal 2
resources. They are cleared for use and the client ships them by default. Custom saves are not
offered: the player neither imports their own nor makes one, and there is no download button in
the client. The files are fetched when the client is packaged or installed, checked against
pinned hashes, and never committed. This replaces an earlier, unmerged plan in which the client
would neither ship nor download the community's saves.
**Means:** [#398](https://github.com/aIIison/client/issues/398): `scripts/lib/run_saves.ps1`
(called by `package.ps1`, so the release workflow too, and by `install.ps1`) downloads both from
this repository's `run-saves` prerelease, which holds the speedrun.com downloads unchanged since
speedrun.com refuses scripts. It checks each SHA-256, takes the `.sav` out of each zip and puts
them in the client folder as `saves/p2sr_vault.sav` and `saves/p2sr_containerride.sav`. The save
redirect (#393) loads run saves from there instead of `<user data>/saves`. The Fullgame screen's
save starts are on whenever the files are there; a build without them greys the start out and
says it is missing. THIRD_PARTY_NOTICES.md credits the authors (Mlugg, Canteven) and names the
sources.

### 2026-12-01 · maintainer · Coop level timing approved; run mode follows the speedrun rules
**Decision:** two calls. First, the contract change for coop level timing (#392) is approved:
two events are appended for the moment a coop level's players get their screens back and the
moment its end video starts. Second, run mode allows exactly what the main game's speedrun
rules allow. The chapter variables (Betsrighter, the crouch fly in chapter 9) and Solo Co-op's
robot switch are legal in a run when they are applied the way the rules and their srconfigs
apply them; anything past that stays practice only.
**Means:** [#395](https://github.com/aIIison/client/issues/395) appends
`coop_level_resume` and `coop_level_transition` to `core/events.h` and the event table in
`docs/contracts.md`, fired by the engine bridge ([docs/re/coop.md](re/coop.md), "Coop level
timing"). The rules call shapes the variable and Solo Co-op work in #401 and #402.

### 2026-12-01 · maintainer · The README progress really updates hourly
**Decision:** the progress section should refresh about once an hour; it was set to an hourly
schedule, but GitHub skipped most of those runs.
**Means:** `.github/workflows/progress.yml` asks every 20 minutes and after merges and closed
issues, and only regenerates when the last progress commit is at least 55 minutes old, so main
still gets at most one progress commit an hour.

### 2026-12-01 · maintainer · Modpacks start now, practice only
**Decision:** work on hot-reloadable modpacks (#230) starts now instead of waiting for wave 4.
The first step settles the engine questions and ships modpack folders, their order and a
reload of the materials and textures that changed; models, sounds, a folder watcher and the
Linux side follow as their own issues. Of the two run statuses the issue offered, the safer
one applies until verifiers say otherwise: modpacks load in Practice mode only.
**Means:** [#413](https://github.com/aIIison/client/pull/413): `core/feature_table.h` gains the
appended `modpacks` row (`practice_only`, group client, not listed in Settings, Client: the
Modpacks page switches each modpack); `docs/re/modpacks.md` holds the RE. Modpacks are mounted
as VPKs at the head of the file system's VPK list, never as search paths, so the game's own DLC
mounting stays exactly as it is (see "Lean mounts are dropped" below).

### 2026-12-01 · maintainer · A fullgame run's time is its demos' time
**Decision:** the rules time a run by its demos, so the fullgame timer must count exactly the
ticks the run's demos hold from the start rule, not a few more per load.
**Means:** [#412](https://github.com/aIIison/client/issues/412): the extra ticks were at each
level's start, not its end. A recording started in a level counts from the full update it asks
for, 4 to 10 ticks after the level start, and nothing records the ticks before. The engine
bridge now fires `demo_start` when the recording counts its first tick (the recorder's
`SetSignonState`, docs/re/engine_events.md), with that tick, and the timer counts a level from
the later of its start and its demo's first tick. The live time holds still for those few ticks
instead of stepping back. `tests/game/fullgame_demos.ps1` checks the match in the game.

### 2026-12-01 · maintainer · What the client draws in the world must match the menus
**Decision:** the in-world drawing (trigger zones and their labels, the ghost, practice markers,
debug drawing) still looked unpolished next to the menus, and has to reach the same quality:
labels in the UI's own font, smooth edges with a steady pixel weight, soft fills under crisp
outlines, theme colours, labels that never overlap, fades instead of pops, and the selected thing
highlighted like UI focus.
**Means:** [#388](https://github.com/aIIison/client/issues/388): `engine/world/world_draw` builds
anti-aliased triangles (`core/overlay_shapes.h`) and labels; the UI draws the labels as pills in
Inter (`ui/render/world_labels.h`). docs/style.md has a "World overlay" part under UI. Showing what a
wall hides needs the scene's depth, which is gone by the time the UI draws; that is
[#408](https://github.com/aIIison/client/issues/408).

### 2026-12-01 · maintainer · Fullgame and coop fullgame get the same care as challenge mode
**Decision:** fullgame runs, single player and coop, are to be as well supported as challenge
mode. A coop fullgame run must be startable from the client; chapter and course runs are timed
in single player and in coop; the Vault save start and the other setups runners commonly use are
supported. The work follows research into how runs are actually done (speedrun.com's categories,
rules.portal2.sr's timing, srconfigs), not guesses.
**Means:** tracked in [#390](https://github.com/aIIison/client/issues/390) to
[#402](https://github.com/aIIison/client/issues/402), with the research summary on #402. #390
comes first: on the Fullgame screen, New game and Chapter select on a coop category open the
coop lobby for a campaign run instead of failing. The lobby hosts the game's campaign session
(`coop`, not `coop_challenge`) on the run's first map (the Calibration Course for New game) and
shows "Campaign run: <category>" in place of the chamber list; Start loads that map for both
players out of challenge mode, so the fullgame timer's coop start rule fires. A host who already
plays with a partner starts at once, its online session switched to the campaign first.

### 2026-12-01 · maintainer · Workshop maps don't download while the client runs
**Decision:** for now the game fetches no workshop map at all while the client runs. Dropping
only the downloads too big for memory (the entry on #193 below) still let Steam download every
subscribed map and the game read the small ones; the stock game's background sync is stopped
where it starts its downloads instead, with dropping every finished download as the fallback
when that place isn't found. This replaces #193's size check.
**Means:** [#382](https://github.com/aIIison/client/issues/382): the `ugc_download_guard` row
(same id, on by default, `allowed`, no Settings switch, like the other fixes that only correct
the game) holds the game's workshop manager, whose per-frame update runs every details query
and every download the sync queues: the queues are never worked, so Steam is asked for nothing.
When that update isn't found it falls back to handing the game every finished download as
failed, so nothing downloaded is read. `p2sr_status` names the active mode, and the row's help
says workshop maps are paused while the client runs. docs/re/steam_ugc.md has the sync and the signatures; Linux follows in
[#364](https://github.com/aIIison/client/issues/364).

### 2026-12-01 · maintainer · Release packages come from a version tag, as a draft
**Decision:** testers install from packages built by CI rather than building the client. A
version tag is the one source of the version; the release is created as a draft that a
maintainer checks and publishes. To keep CI minutes down the release workflow runs only on `v*`
tags and by hand, and a hand run is a dry run that publishes nothing. The installer only copies
the client into its own folder and shows the launch option; it never touches Steam or the game.
**Means:** [#384](https://github.com/aIIison/client/issues/384): `.github/workflows/release.yml`
builds, tests and packages Windows and Linux and drafts the release with `SHA256SUMS.txt`;
`build.yml` no longer runs on tags or packages. CMake takes the version from `P2SR_VERSION`
(`0.0.0-dev` otherwise) and writes `version.txt`; `package.ps1` names the packages after it and
adds `install.ps1` and `Install.cmd`; *Settings > About* shows the version and the client folder.
docs/releasing.md says how a release is cut; the README's install section describes the packages.

### 2026-12-01 · maintainer · p2boost's DXVK is an option loaded from the client folder
**Decision:** p2boost's tested DXVK build becomes a setting that is off by default and not yet
approved for runs. It is loaded at start from the client's own folder before the game would load
its DXVK, never by replacing or writing the game's file. The binary is pinned, fetched by a script
with its license notice and never committed; if it can't be used the game keeps its own DXVK and
the status says why. Benchmarks aren't repeated: p2boost's numbers are for the same file.
**Means:** [#383](https://github.com/aIIison/client/issues/383): row `newer_dxvk`
(`pending_approval`, group `client` so `p2sr_performance`, which can't unload it, leaves it alone)
and *Settings → Client → Performance → Newer DXVK*. The core loads `<client>/dxvk/dxvk_d3d9.dll`
right after reading the config, inside `p2sr.exe`'s start and before `launcher.dll`; the row then
says whether this run has it (what the run badge reads) and the setting what the next start
loads. `scripts/lib/dxvk.ps1` fetches DXVK 3.0.2 for `install.ps1` and `package.ps1`
(THIRD_PARTY_NOTICES.md); docs/performance.md and docs/re/renderer.md describe it. Linux port: #389.

### 2026-12-01 · maintainer · The client's wiring is split by area, and binds members in one line
**Decision:** following the entry on focused files below, `core/client.cpp` no longer holds
every feature's wiring, and the context lambdas that only cast the context back to call a
member are gone.
**Means:** [#322](https://github.com/aIIison/client/issues/322): `client.cpp` keeps the install
order, the feature rows and the shutdown order; each area's wiring sits in its own file
(`client_engine.cpp`, `client_run.cpp`, `client_menu.cpp`, `client_screens.cpp`), with the
console commands in `client_commands.cpp` and `p2sr_status`/`p2sr_feature` in
`client_status.cpp`. A callback that only calls a member is written with `member_callback< ... >`
from `core/callback.h` (docs/style.md); a row a feature turns off on the game thread goes
through `Client::feature_failed`. No behaviour changed; docs/contracts.md says where a new
feature's `require( )` line goes.

### 2026-12-01 · maintainer · A loop between two split zones gets its own key and choices
**Decision:** the last practice tool that still needed the console, a segment loop between two
of the map's split zones, gets a control like the others, practice mode only.
**Means:** [#309](https://github.com/aIIison/client/issues/309): *Settings → Client → Practice*
has a *Loop between splits* key and two choices, *Loop start split* and *Loop end split*,
listing the current map's split zones (read from its split set when a map loads in practice
mode, or when the mode switches to practice). They default to *First split zone* and *Next
split zone*, so the key alone loops between a map's first two zones. The key starts the loop or
ends any running one; messages name these controls. `tests/game/practice_split_loop.cfg`
checks it in a map.

### 2026-12-01 · maintainer · The ghost races the compared run, and looks like a player
**Decision:** the ghost is always the run the splits compare against: the PB for the PB
comparison, the WR's demo for the WR, the run picked on the Board tab for a board run. Best
segments are no single run, so they keep the PB's ghost. The old in-world drawing (a wire box
with a view line) wasn't good enough; the ghost should look polished and read as a player.
**Means:** [#371](https://github.com/aIIison/client/issues/371): the ghost picks its run from
the timer's comparison (`ghost::race_for`) and gets the WR's or the chosen run's demo through
`Boards::run_demo`, which replaces `own_demo`. A comparison changed while a ghost races takes over
at the next attempt; a demo that is missing or still downloading shows no ghost, and `p2sr_status`
says why. The ghost is now a soft figure in the theme's accent (a filled capsule body and a head
with a light rim, a short beam along its view) with a fading trail, faded out when it comes close
to the player's eyes and a little with distance. For that the world drawing gained filled,
soft-edged capsules and ribbons drawn as triangles beside its lines (`WorldDraw::add_capsule`,
`add_ribbon`), and its colours are now premultiplied as the UI's blend expects. The player-facing
name is now "Ghost" ("Race the run your splits compare against"); the `pb_ghost` row id stays.
`p2sr_test_capture <name>` (test mode only) saves a frame to `logs/` for `tests/game/ghost_wr.cfg`.

### 2026-12-01 · maintainer · The main menu shows the board PB too
**Decision:** the main menu's Continue card was still showing the client's own PB when the
player's run on the boards was faster. Like every other screen since #360, it shows the faster
of the two and measures its gap to the WR from it, and Recent PBs leaves out local PBs the board
run beat.
**Means:** [#372](https://github.com/aIIison/client/issues/372): the player's board times were
only asked for when a board screen (the CM browser, the finish panel) opened, so the menu shown
at start-up never had them. The boards now ask for them as soon as the player is known (the
remembered Steam ID at start-up, a new Steam ID, the leaderboards row switched on), once per
profile time-to-live and from the cache when offline; the menu rebuilds when they arrive.
`p2sr_menu` prints what the menu shows, for `tests/game/menu_board_pb.cfg`.

### 2026-12-01 · maintainer · One shared virtual-call helper
**Decision:** keep files focused and small, and don't repeat helpers: a virtual call on an
engine object is written with the one shared `call_virtual` in `memory/vmt.h`, not with
per-file function-pointer aliases or local wrapper functions. Shared utilities live in the
lowest layer that fits.
**Means:** `docs/style.md` (cross-platform rules) names the helper (#321); every call site in
`src/` moved over, and the old `Interface::invoke` and the local wrappers are gone.

### 2026-12-01 · maintainer · The shared display formats and capitalisation
**Decision:** following the "one consistent look" rule, the UI uses one set of formats: an em
dash for a missing value, two-digit chamber numbers, `#12` ranks, `7 / 12` counts, a space
between a number and its unit, ISO dates in UTC and relative times for recent events. Labels and
titles are sentence case ("Challenge mode"), labels are spelled out where they fit ("World
record"), and empty states are short sentences ending in a period. Showing and hiding fade in
0.12 s and toasts in 0.2 s, all with the same easing; HUD readouts stay instant.
**Means:** [#331](https://github.com/aIIison/client/issues/331): `features/display_format.h`
formats for every screen, `components.rcss` holds the motion helpers (`.reveal`, `.swap`,
`.appear`), `.text-field` and `.empty-state`, and docs/style.md has a UI section with the rules.
The timer's own console and log lines keep their `-` for no time.

### 2026-12-01 · maintainer · Undoing a patch never writes into an unloaded module
**Decision:** the exit-crash fix is general, not one guard in the feature that crashed: no
wrapped command, hook or patch is put back into a game module the game has already unloaded.
It reuses the client's existing module lookup instead of a second unload tracker, and the client's
shutdown order stays readable.
**Means:** [#369](https://github.com/aIIison/client/issues/369): `ModuleWatch` in
`memory/module.h` remembers the image a patch went into; `VmtHook`, `CallSitePatch`,
`BytePatch` (and so `Detour`), `CommandWrap` and the console registry's flag restore skip the
write once that image is gone. A unit test removes a hook and a patch from an unloaded library.

### 2026-12-01 · maintainer · Your PB is the faster of your board run and the local PB
**Decision:** a PB the client stored locally is only used or shown when it beats the player's
own run on the boards; otherwise that board run is the PB. A local run is a new PB only when it
beats both. While the boards don't know the chamber yet, the local PB stands in, and the switch
comes when the board answers, never per frame.
**Means:** [#360](https://github.com/aIIison/client/issues/360): the timer asks the boards for
the player's own entry (found by their Steam ID) through the same path as a compared board run
(`Boards::board_run` with `personal_best`, splits from the boards' segments or the demo), and
takes it as the PB when it is faster (`timer::board_pb_wins`); the HUD, the finish panel's New
PB and previous PB, the coop link and the timer's comparison follow `Timer::pb_ticks`. The PB
ghost races the board run's demo when that run is the PB and has one, and keeps the local
ghost file in step with the local PB. The main menu's Recent PBs and the CM browser's PB
history leave out local PBs the board run beat. The store is unchanged.
`p2sr_test_you <row>` (test mode only) makes a board row's runner "you" for
`tests/game/pb_board.cfg`.

### 2026-12-01 · maintainer · A workshop download too big for memory is dropped, not a crash
**Decision:** the game's background sync of subscribed workshop maps no longer stops the game
when a map is too big for the memory left: that download is dropped and the game tries it again
at its next start. It is always on with no Settings switch, like the other fixes that only
correct the game.
**Means:** [#193](https://github.com/aIIison/client/issues/193): the `ugc_download_guard` row,
on by default, `allowed`, failing closed and listed by `p2sr_status` (docs/re/steam_ugc.md).
Linux follows in [#364](https://github.com/aIIison/client/issues/364); until then the row is
unavailable there.

### 2026-12-01 · maintainer · The run-finished panel pauses the game, and its demo ends at the finish
**Decision:** finishing a challenge mode chamber pauses the game behind the client's
run-finished panel, the way the stock scoreboard pauses it, until one of the panel's actions
runs or the panel closes. The attempt's automatic demo stops at the finish itself, not when the
level ends, and the panel's Watch demo plays that demo.
**Means:** [#350](https://github.com/aIIison/client/issues/350): the panel runs the game's
`gameui_activate` as the stock scoreboard's `leaderboard_open` does, which pauses the game
(`setpause nomsg`), and the pause takeover opens no menu over it; Restart, Watch demo and Esc
unpause with `gameui_hide`, and Next chamber and Back leave the map, which ends the pause
(docs/re/frontend.md, "How the stock scoreboard pauses the game"). Demos files a finished
attempt's demo at the game timer's finish, and Watch demo plays that file.
`tests/game/cm_finish.ps1` checks the pause, the demo and Watch demo.

### 2026-12-01 · maintainer · Loads run uncapped
**Decision:** like SourceAutoRecord, the client lifts the frame cap while a level loads and puts
the player's own cap back once the load is over, however it ends. It is on by default, as one of
the performance fixes still waiting for verifier approval.
**Means:** [#355](https://github.com/aIIison/client/issues/355): a `load_uncap` row in the
performance group (on, `pending_approval`, *Settings → Client → Performance*). While a load runs
`fps_max` is 0; the player's exact value comes back on the first frame after it, in a level or at
the menu, when the row goes off and when the game shuts down. `fps_max` isn't archived, so no
config the game writes holds the 0 (docs/re/loads.md). Like the other fixes, it doesn't stop a
run from counting. The maintainer knows from experience that it makes loads faster, so it
ships without a load-time benchmark (the entry below); unit tests and one hidden game test
cover the restore.

### 2026-12-01 · maintainer · Spend as little time as possible; test just enough
**Decision:** everything should take the least time it can. Testing stays necessary, but only
as much as it takes to show a change works; long series of runs and benchmarks for something
already known are waste. Uncapping fps_max during loads is known to make loads faster and
needs no benchmark.
**Means:** AGENTS.md: a new "Keep it lean" rule under Testing in the game (unit tests plus
one hidden game run per acceptance check, one rerun only after a known flaky crash), and
`performance` PRs take one short bench session, or none for a fix the maintainer vouches for.

### 2026-12-01 · maintainer · Board run and WR comparisons work on every chamber
**Decision:** comparing against a board run or the WR gives live feedback on every challenge
mode chamber, not only those whose split rules are all zones. The boards already publish each
run's split times (read from its demo when they render it), so those are the first source. A
run's own demo comes next, and a pace against the run's path covers runs the boards hold no
splits for.
**Means:** the boards' `changelog/<id>/segments` answer is fetched through the leaderboard's
request queue and cache and matched by name onto the chamber's split rules on the worker thread
([#356](https://github.com/aIIison/client/issues/356)). Without segments, the run's demo
replays the zone rules (#304); a demo that replays no split gives a pace from its recorded
path. The HUD names what it compares against, with the target time ("vs name (WR) 16.31"), and
"Board run" with no run picked measures against the WR. The ghost is left for later. The
source works for any board entry, so #360 can use it for the player's own run.
`docs/triggers.md` describes the order.

### 2026-12-01 · maintainer · A HUD layout per mode, picked automatically
**Decision:** the HUD gets one layout per mode, Challenge mode, Fullgame and Practice, and the
client picks the one that fits what the player is doing. Coop needs no layout of its own: coop
challenge mode uses the Challenge mode layout, where the partner's delta shows only with a
partner. Layouts are the only thing that differs by mode. A switch happens on a mode change,
never per frame, and its elements fade. The HUD editor's bar picks the layout to edit, says which
one is in use, shows or hides each element per layout and resets one layout. Everyone's existing
placement carries over into every layout, minus the elements that don't belong in a mode.
**Means:** [#336](https://github.com/aIIison/client/issues/336): each element keeps one text
setting per layout, `hud.<cm|fullgame|practice>.<id>`, which Settings leaves to the editor (its HUD
section no longer lists element switches). Practice mode picks Practice, otherwise the map's
challenge mode flag picks Challenge mode or Fullgame. The CM timer and the attempt element are
hidden in the Fullgame layout, the fullgame timer (now at the CM timer's corner) in the other two.
The old `hud_<id>_visible`, `_anchor`, `_x` and `_y` values move into every layout once and go
back to their defaults. `Ui::set_hud_element_visible` now fades an element in and out (no
signature change), and the fullgame timer element no longer hides itself in challenge mode.
`ui_sandbox --hud cm|fullgame|practice` shows each layout; `p2sr_hud_layout` and `p2sr_pause mode`
serve `tests/game/hud_layouts.cfg`.

### 2026-12-01 · maintainer · Lean mounts are dropped
**Decision:** the client won't skip the game's extra content mounts at startup. The gain isn't
worth it, and DLC and other mounted content should keep working whatever happens with
hot-reloadable modpacks later.
**Means:** the `lean_mounts` row is removed from `core/feature_table.h` (it had no code behind it),
and the plan no longer lists it. [#16](https://github.com/aIIison/client/issues/16) drops mount
trimming from its scope, and [#230](https://github.com/aIIison/client/issues/230) doesn't take it
over. This replaces the lean mounts part of "Savestates redirect by file name; lean mounts wait".

### 2026-12-01 · maintainer · The coop score panel and SAR's chat sync lines are hidden
**Decision:** the game's coop score panel never shows, in coop maps or coop demos, and the
lines a partner's SourceAutoRecord sends over chat to sync with its own copy (and its hello)
are kept out of the chat and the console. Both are always on, with no Settings switch, like the
other fixes that only correct the game. SAR's lines are hidden from display only; they still
arrive, so SAR keeps working for the partner.
**Means:** [#335](https://github.com/aIIison/client/issues/335): two feature rows,
`hide_coop_score` and `hide_sar_chat`, on by default, `allowed`, failing closed and listed by
`p2sr_status`, with no row in Settings (docs/re/coop_hud.md). Linux follows in
[#347](https://github.com/aIIison/client/issues/347); until then both rows are unavailable there.

### 2026-12-01 · maintainer · PortalRex's board-run splits are finished on our side
**Decision:** PortalRex's agents have stopped, so the maintainer had his draft for the WR's
demo splits finished here instead of redone: brought up to date with main on his own branch
(merged, never rebased), with the comparison source named for any board run rather than the
WR alone, and kept to what it already held. The download, read, replay and timer wiring he
left out, and comparing against any player's board run, came next in one follow-up.
**Means:** [#299](https://github.com/aIIison/client/pull/299) merged main and renamed the
source (`m_board_run_splits`); [#304](https://github.com/aIIison/client/issues/304) adds
*Compare* on each Board tab row, the `run` choice of *Compare against* (Settings, the CM
browser and `p2sr_compare run [row]`), the demo read on a worker, the per map and run cache,
and the WR on the same path, which closes [#256](https://github.com/aIIison/client/issues/256).
Where a run's splits can't be worked out, the timer compares its final time with "-" splits
and the Board tab says why.

### 2026-12-01 · maintainer · Unapproved performance fixes don't stop a run from counting
**Decision:** the client as a whole isn't approved for submissions yet, and that is a matter for
the client, not for its performance fixes. Having the fixes on, approved or not, never keeps a
run from being saved or submitted; cheats, the timescale, practice mode, unknown legality and
unapproved mods still do.
**Means:** [#326](https://github.com/aIIison/client/issues/326): `run_mode::counting_reasons`
leaves the fixes reason out of what the timer and the leaderboard guard check. The run mode
badge still shows "fixes not verified".

### 2026-12-01 · maintainer · A finished chamber ends like the stock game, and only legal runs count
**Decision:** reaching the end of a challenge mode chamber finishes the run the way the stock
game does, the game's own leaderboard submission included, and the client's own run-finished
panel takes the place of the stock scoreboard. A run only counts when run mode found the setup
legal for the whole attempt: anything that isn't (cheats or the timescale changed at any point,
practice mode or its tools, unknown legality, an unapproved mod) is never
saved and never submitted. Test runs never save to the player's data and never submit.
**Means:** [#326](https://github.com/aIIison/client/issues/326): the timer stores only attempts
that count, so an illegal one is never a PB, a gold, a split or a finished attempt (practice
attempts aren't stored at all any more); the PB ghost and PB demo follow it. Run mode reads
sv_cheats and host_timescale every frame. `frontend/leaderboard_guard` hooks the game's upload
and lets it run only for a counting attempt outside `-p2sr_test`; where it can't be hooked,
`p2sr_status` and the panel say an illegal finish may still be submitted. The panel shows the
final time, the delta to the PB (a new PB highlighted), golds and sum of best, the board rank
when known, and "Not saved" with the reason for an illegal attempt, with Restart, Next chamber,
Back to chamber list and Watch demo on buttons and keys. Game tests assert that no upload ran
and that the player's own store is unchanged.

### 2026-12-01 · maintainer · Every Settings category has sub-sections in the side list
**Decision:** not only the Client category but every Settings category (Video, Audio, Controls,
Mods, Triggers) is split into sub-sections that the side list shows under it, with the same look
and behaviour as Client's.
**Means:** [#327](https://github.com/aIIison/client/issues/327): each page lists its sub-sections
under its own entry while it shows and shows one at a time, as Client does. Video, Audio and
Controls group their rows (Display, Quality, Field of view; Volume, Voice; Mouse, Movement,
Portal gun, Interaction, Coop, Game) and get Client's search; Mods lists each mod by its manifest
name; Triggers splits the player's sets from the base sets. A typed number past an end of a
Video, Audio or Controls range is clamped when the field commits instead of refused, as on Client.

### 2026-12-01 · maintainer · Leaving a demo never leaves a button held
**Decision:** however a demo is left (Stop, Esc, the playback controls, the demo's own end or a
disconnect), no movement or other `+` command it ran may stay on afterwards.
**Means:** [#334](https://github.com/aIIison/client/issues/334): a demo replays the `+`/`-`
commands its recording ran, so leaving between the two held the button. When playback stops,
the engine bridge runs `-name` for every `+name` command (`docs/re/demo_playback.md`);
`tests/game/demo_held_keys.cfg` leaves a demo each way and logs the buttons in the next map.

### 2026-12-01 · maintainer · Settings are the same in every game mode
**Decision:** global settings don't change with the game mode, so setting profiles (challenge
mode, fullgame, practice) are removed, along with the Settings screen's profile selector. What
does differ by mode is the HUD, and that is handled by per-mode HUD layouts that are picked
automatically ([#336](https://github.com/aIIison/client/issues/336)).
**Means:** [#337](https://github.com/aIIison/client/issues/337), an approved contract change:
`core/config.h` loses `config_profile_t`, `Config::profile( )` / `set_profile( )` and
`setting_info_t::m_per_profile`, and every setting keeps one value. The config file goes to
version 2 without sections; a version 1 file still loads, taking each setting's challenge mode
value and ignoring the other profiles. The mod API keeps `p2sr_setting_info_t::m_per_profile`
for its layout but ignores it (docs/modding.md). docs/contracts.md and docs/plan.md match.

### 2026-12-01 · maintainer · Trigger displays show the whole set from the map's load
**Decision:** when a map loads, every split trigger of that map is shown at once, whether or not
it has been hit yet. A hit may be marked for the attempt in progress, and that mark goes away
on a restart. Nothing of an earlier map, attempt or game session is shown.
**Means:** [#313](https://github.com/aIIison/client/issues/313): the HUD's splits panel lists the
loaded map's split triggers (`Matcher::split_names`) from the level's start, with the
comparison's time beside the ones not reached, instead of only the PB's splits and this
attempt's hits. After a restart, no split counts as reached until the next attempt starts.
This replaces the part of #250 that kept the splits shown on a restart; the timer itself still
keeps them for `p2sr_compare`. The `trigger_view` overlay is cleared when the level ends, so
none of it stays over the menu, a loading screen or the next map (docs/triggers.md).

### 2026-12-01 · maintainer · The loading screen doesn't wait for the game thread
**Decision:** the client's loading screen should keep drawing on its own while the game thread is
busy loading, so the stock loading screen is never visible, not even briefly on a restart, and
the progress bar moves smoothly instead of in jumps. Asked afterwards about giving the loading
screen a window and D3D9 device of its own to fill the stretches in which the game thread never
calls back, the maintainer declined: the client keeps to the game's one device.
**Means:** [#312](https://github.com/aIIison/client/issues/312): the loading screen is opaque from
the first frame of a load, presents more often during it, and eases its bar between the
engine's real load stages. Each load logs how often it presented and whether any frame lacked
it (`tests/game/loading_present.cfg`). A second thread can't present on the game's device
(`docs/re/loading_thread.md`), so all presents stay on the game thread and the screen still
pauses for those stretches; [#323](https://github.com/aIIison/client/issues/323) (its own window
and device) is closed.

### 2026-12-01 · maintainer · The client remembers both fields of view across restarts
**Decision:** the game forgets the field of view every time it starts, so the client remembers
it. The portal gun field of view is remembered the same way.
**Means:** [#249](https://github.com/aIIison/client/issues/249) /
[#301](https://github.com/aIIison/client/pull/301): while `hold_fov` and `hold_viewmodel_fov`
are on, the client keeps `cl_fov` and `cl_viewmodelfov` in its own config (`game_options.fov`
and `game_options.viewmodel_fov`, not shown in Settings) and sets them again when the game has
started. The game's `config.cfg` is never written. `scripts/game_test.ps1 -DataFolder` lets two
test runs share one user data folder, for checks across a restart.

### 2026-12-01 · maintainer · The HUD editor's info bar keeps out of the way
**Decision:** the HUD layout editor's info bar must never stop an element from being placed,
or seen, in the part of the screen it covers.
**Means:** [#315](https://github.com/aIIison/client/issues/315): the bar is one compact line.
It fades out and lets clicks through while an element is dragged, moves to the bottom edge
when the selected or dragged element reaches into its strip at the top, and H (shown on the
bar) hides and shows it, with a small hint in a corner while it is hidden. The fade, the move
between edges and the hint all tween with RCSS transitions in the screen fade's 0.12 s (#331).

### 2026-12-01 · maintainer · The portal gun field of view holds through loads, with no switch
**Decision:** the client keeps the portal gun field of view the player sets, as it does the
field of view. Like that fix, it only changes how this client draws the view, so it is allowed
in runs, and it has no Settings switch: it is simply on. The Video page keeps its row for
setting the portal gun field of view.
**Means:** [#248](https://github.com/aIIison/client/issues/248) /
[#300](https://github.com/aIIison/client/pull/300): `hold_viewmodel_fov` is a feature table row,
on by default, `allowed`, fails closed and is listed by `p2sr_status`, with no row in Settings.
The Video page's *Portal gun field of view* row sets `cl_viewmodelfov` (40 to 90).

### 2026-12-01 · maintainer · One consistent look, and nothing pops
**Decision:** the screens must agree with each other on how they show things, such as chamber
numbers with two digits everywhere. Every visible change is animated, either a fade or a tween;
nothing appears, disappears or jumps abruptly.
**Means:** a hard rule in AGENTS.md. [#331](https://github.com/aIIison/client/issues/331) audits
every screen, adds shared formatters and theme transitions, and writes the rules into a UI
section of docs/style.md. UI work in flight follows the rule now.

### 2026-12-01 · maintainer · Console arrows walk the suggestions
**Decision:** while the console shows suggestions for what's typed, the arrow keys move through
them, the same way Tab does.
**Means:** Down picks the next suggestion and Up the one before. With nothing typed, or while a
line from the history is shown, Up and Down browse the history as before.

### 2026-12-01 · maintainer · The coop invite list gets room and profile pictures
**Decision:** the coop lobby's list of friends to invite has to read cleanly: every row keeps its
own height with space around it, shows the friend's Steam profile picture, and has an Invite
button at full size.
**Means:** [#314](https://github.com/aIIison/client/issues/314): the rows no longer shrink to fit
the card (the list scrolls instead), long names end in an ellipsis, and the status sits under the
name. Pictures come from Steam through `frontend/match_lobby`, are asked for once per friend
off the per-frame path, show a neutral square until they arrive and are freed when the lobby
closes; `ui/render/ui_images.h` turns them into textures. Names in scripts the theme's fonts lack use a
font the OS already has; no font file is added.

### 2026-12-01 · maintainer · The client's console is a top bar with selectable text
**Decision:** the client's console drops down as a bar across the top of the screen, with the
game still visible beneath it, instead of covering the whole screen. Text in both its output
and its input line can be selected and copied.
**Means:** [#311](https://github.com/aIIison/client/issues/311): the bar's height is a setting
(*Console height*, 40% by default) and it opens and closes with the screen fade. A drag selects
output across lines, Ctrl+A selects all of it, and Ctrl+C, the Copy button or a right click's
Copy puts the selection on the clipboard. The input line selects with Shift and the arrows, a
drag or Ctrl+A, and copies, cuts and pastes.

### 2026-12-01 · maintainer · The client's icon
**Decision:** the maintainer supplied the client's icon: a stick figure stepping out of a blue
portal beside a white R.
**Means:** `res/p2sr.png` and `res/p2sr.ico` hold it. `p2sr.exe` carries it, the game window
gets it at runtime on both OSes (`os::set_window_icon`, from `os/app_icon.h`), and the package
ships the PNG. No game file changes.

### 2026-12-01 · maintainer · Settings switch categories in place, number fields take typing, placement stays in the HUD editor
**Decision:** moving between the Settings categories is a change inside one screen, so it plays
no screen fade and never shows what is behind Settings. Typing into a number setting has to
work reliably: the text stays as typed until the edit ends. Where a HUD element sits is set
only in the HUD layout editor; Settings shows no per-element position, anchor or size rows.
Following up: controls must not jump or shift when they are clicked or change state; a mod is
shown by its manifest name, not its id; and a fix or menu takeover that only corrects the game,
with no downside, gets no switch in Settings.
**Means:** [#310](https://github.com/aIIison/client/issues/310): Settings' pages share one
screen group, and a switch between screens of a group is instant (fades between other screens,
#281, stay). Number fields apply their value on Enter or when they lose focus, clamped into the
setting's range then. The HUD placement settings stay in the config and the editor still
writes them; the Settings list leaves them out. The key capture prompt lies over the top bar
instead of pushing the list down, and key buttons keep one width. A mod's side-list entry and
heading use its name. The rows for hold_fov, hide_stock_menu, lean_mounts, loading_screen,
hide_cm_popup, coop_lobby and console are gone: those features stay in the feature table, on
by default, fail closed and listed by `p2sr_status`.

### 2026-12-01 · maintainer · CI is the merge gate again
**Decision:** GitHub Actions runs again, so the stopgap of merging on a local Windows check ends.
**Means:** PRs merge once their CI run passes on Windows and Linux, as before the outage. This
replaces "Merge on the local Windows check while Actions is down" and "Linux PRs merge on a
Windows build". Linux code merged during the outage gets its first Linux build from CI on main;
any failure there is fixed first.

### 2026-12-01 · maintainer · Savestates redirect by file name; lean mounts wait
**Decision:** savestates stay out of the game folder through a hook on the game's file opens
that moves only the client's own savestate files to its user data folder. Skipping extra
mounted folders at startup gains too little on most installs to build now.
**Means:** [#208](https://github.com/aIIison/client/issues/208): hook the file system's open,
size, exists, rename and remove for savestate names only, practice_only. Every other file is
left alone; a save's level-state files still go to the game's SAVE folder, as for any save.
[#16](https://github.com/aIIison/client/issues/16)'s `lean_mounts` moves to
[#230](https://github.com/aIIison/client/issues/230).

### 2026-12-01 · maintainer · Linux PRs merge on a Windows build
**Decision:** while there is no CI, Linux work is merged once the local Windows build, tests and
format check pass, even though nobody has run it on Linux. The maintainer also left the choice
between the two screen-fade PRs to the agent.
**Means:** PortalRex's open Linux PRs are merged (compile-checked for Linux where a local
container build works). Linux behaviour is checked later, when someone can run it. The fades are
[#281](https://github.com/aIIison/client/pull/281): the whole screen fades as one layer, so its
backdrops fade with its panels; [#268](https://github.com/aIIison/client/pull/268) is closed.

### 2026-12-01 · maintainer · Splits compare against other players' runs, not your older ones
**Decision:** for your own runs, comparing against your PB and best segments is enough. The
comparison the maintainer wants beyond that is against another player's run from a chamber's
board.
**Means:** contract [#254](https://github.com/aIIison/client/issues/254) (reading any past
attempt's splits) is closed without a change.
[#304](https://github.com/aIIison/client/issues/304) adds *Compare against this run* to each board
row, with that player's splits replayed from their demo through the split triggers, building on
the WR demo replay in [#299](https://github.com/aIIison/client/pull/299).

### 2026-12-01 · maintainer · The client's console pastes, and lets go of held keys
**Decision:** following up on the client's own console, text can be pasted into its input line,
and keys held in a map when it opens must not stay held, matching what the game's own console
does.
**Means:** [#288](https://github.com/aIIison/client/issues/288): Ctrl+V, Shift+Insert or a right
click pastes (`os::paste_text` beside `os::copy_text`; several lines join as `a; b`), and
key releases always reach the game, even over the client's screens, so the engine ends the `+`
command of a key it saw pressed, as with its own console (docs/re/console.md, "Key releases").

### 2026-12-01 · maintainer · Feature switches sit with the settings they switch
**Decision:** the maintainer left it to the agent to move each feature's switch out of the one
Features section into the section of the settings it belongs to, if that reads better. It does:
the switch now leads its own section (e.g. *Restart behind PB pace* next to the auto-restart
margin under Challenge mode).
**Means:** [#289](https://github.com/aIIison/client/issues/289): `FeatureSettings` names each
row's section; the Features section is gone, *Keep my field of view* sits under Fixes, and the
Performance section starts with one switch for every performance fix.

### 2026-12-01 · maintainer · Demo names carry no dot but the extension's
**Decision:** demos of finished attempts must play. Their file names get no `.` besides the
`.dem`, and demos already recorded under the older dotted names keep playing, without renaming
anything outside the client's own folders.
**Means:** [#282](https://github.com/aIIison/client/issues/282): new names write the time as
`9-42` or `1-35-13` (`demos::file_name`), and the `playdemo` line keeps the `.dem` so older
`..._9.42.dem` names still open.

### 2026-12-01 · maintainer · The main menu must keep taking clicks after a demo
**Decision:** the maintainer found that once a demo had played and the game was back at the main
menu, part of the menu no longer reacted to clicks. That is a bug: playing a demo must leave the
menus exactly as usable as before.
**Means:** [#277](https://github.com/aIIison/client/issues/277): the cause is fixed where it
lives, and `tests/game/demo_menu.cfg` checks in the game that every main menu entry is still
reached by a click after a demo played and stopped.

### 2026-12-01 · maintainer · Our own console replaces the game's
**Decision:** the game's console is hard to use, so the client draws its own console screen. It
shows the game's console output and runs commands through the game's console behind the scenes;
the stock console window is no longer shown.
**Means:** #276. Output capture and hiding the stock console are hooks in `engine/` or
`frontend/`; the screen is a feature with its own ui_sandbox mode. Dev commands, test scripts, the
net console and `-condebug` keep working unchanged. Players still never need a console (entry
below).

### 2026-11-30 · maintainer · Players never need the console
**Decision:** every feature, option and action a player uses must be reachable from the client's
own menus (settings rows, screen buttons, key binds). The console is for development, testing and
scripting only.
**Means:** new hard rule in `AGENTS.md`. #263 audits the existing `p2sr_*` commands and feature
rows and adds the missing controls once the settings screen rework (#258) merges. Help text tells
players where a control is, not which command to type.

### 2026-11-30 · maintainer · Menus fade in and out quickly
**Decision:** screens and menus no longer pop in: opening, closing and switching them uses a short
fade, for example the pause menu fading in when the game pauses.
**Means:** #260, one shared fade in the UI layer rather than per screen. The pause blur (#246)
stays separate.

### 2026-11-30 · maintainer · HUD elements stay at their anchor whatever their size
**Decision:** the maintainer saw HUD elements end up out of place when their content changed
size. An element has to stay attached to its anchor point at any size: one at the right edge
grows to the left, a centred one grows both ways, one at the bottom grows upward.
**Means:** [#261](https://github.com/aIIison/client/issues/261): the client's own elements are
anchored to the corner or edge they sit at by default instead of all hanging from their top-left
corner, and configs still holding the old top-left defaults move to the new ones.

### 2026-11-30 · maintainer · Contract #234 approved: two dead feature rows go, one shutdown event
**Decision:** the maintainer approved the contract change in #234. The `hide_workshop` and
`no_background_map` rows leave the feature table, since nothing implements them (the stock menu
is hidden as a whole and the menu background is skipped by a launch switch). The client's
`Shutdown` is hooked once, by the engine bridge, which raises a new internal `client_shutdown`
event; the fixes listen to it instead of hooking the same slot themselves.
**Means:** `core/feature_table.h` loses both rows (saved values for them are ignored;
`lean_mounts` stays until #16 closes). `core/events.h` gains `client_shutdown` at the end,
documented in `docs/contracts.md`; the mod API doesn't mirror it, so `sdk/p2sr_mod.h` and mods
are unchanged. `docs/re/frontend.md` no longer says the `hide_workshop` row stays.

### 2026-11-30 · maintainer · A tidier settings menu
**Decision:** the settings screen should be better organized. The side navigation lists each
page by name only, with no line of subtitle text under it, and the open page's sub-sections are
listed beneath it so a player can go straight to one.
**Means:** [#258](https://github.com/aIIison/client/issues/258): the client's settings become a
"Client" page whose sections (and each mod with settings) sit under it in the navigation, one
section shown at a time; the page subtitles and the settings count are gone from every Settings
page's navigation.

### 2026-11-30 · maintainer · Choose what splits compare against; splits reset on a map change
**Decision:** the player picks what the timer's splits are measured against: the world record
or another run instead of only the PB. The maintainer also reported that the last attempt's
splits stayed on the HUD after moving to a different map; a new map must start with clean splits.
**Means:** [#250](https://github.com/aIIison/client/issues/250): the timer clears its splits and
comparison when a different map loads (a restart of the same chamber keeps them), and a
`timer_compare` setting (Personal best, Best segments, World record) is picked from a dropdown in
Settings › Timer, in the CM browser's panel, or with `p2sr_compare`. The HUD names the active
comparison. Comparing against another saved run waits for a store read of one attempt's splits
(contract #254); WR split times from a downloaded demo are #256.

### 2026-11-30 · maintainer · Readable, uncrowded screens; the pause menu blurs the game
**Decision:** text over chamber pictures must stay readable, so list screens fade the picture from
the left like the main menu. Long lists scroll with proper row spacing instead of being crammed,
content never spills out of its box (it scrolls, with the scrollbar clear of the content), and tab
labels never wrap. The pause menu shows no chamber picture; it blurs the paused game behind it.
**Means:** #240 (left fade on the CM browser and coop lobby), #245 (rows don't shrink, the CM
detail panel scrolls inside its card, tabs keep their width, no pause picture), and #246 (the
pause menu blurs the game frame once when it opens).

### 2026-11-30 · maintainer · An FOV setting that stays put
**Decision:** players should be able to set their field of view in the client's menu and have
it hold. The maintainer prefers removing the reason `cl_fov` resets over re-applying it after
every load the way SAR does.
**Means:** #210: a Field of view row on the Video page, and the `hold_fov` fix (client group,
allowed in runs) that skips the client's own `cl_fov` reset at its source
(`docs/re/fov.md`). Linux signatures: #232.

### 2026-11-30 · maintainer · Chamber pictures on the practice, demos and fullgame screens
**Decision:** the blurred chamber pictures that sit behind the CM browser should also sit behind
the practice map selector (the selected map), the demos screen (the selected demo's map) and the
fullgame screen (the selected chapter), with the same left-to-right fade so the lists stay
readable. A selection without a picture keeps the plain background.
**Means:** [#243](https://github.com/aIIison/client/issues/243): the three screens reuse
`features/menus/chamber_backdrop.*` and `theme/backdrop.rcss` (`.backdrop-fade-left.wide`) the way the
CM browser does.

### 2026-11-30 · maintainer · Hot-reloadable modpacks, later
**Decision:** a later feature: custom asset packs (materials, models, sounds) should be
reloadable while the game runs, ideally as plain folders instead of VPKs in a DLC folder, and
reloading only what changed.
**Means:** #230 (wave 4, needs RE first). The game folder stays untouched: modpacks live in the
client's user data and are mounted at runtime.

### 2026-11-30 · maintainer · Chamber pictures behind the menus
**Decision:** the maintainer supplied a picture of every challenge mode chamber. Blurred, they
go behind the CM browser and the other screens that are about one chamber, fading into the
theme's normal background so the content stays readable. The main menu slowly cycles through
them.
**Means:** [#228](https://github.com/aIIison/client/issues/228): a shared chamber backdrop
(`features/menus/chamber_backdrop.h`, `theme/backdrop.rcss`) fed by pictures that
`scripts/chamber_images.py` blurs and shrinks; the originals aren't committed. The pictures
are Valve's content, listed in their own row of `THIRD_PARTY_NOTICES.md`.

### 2026-11-30 · maintainer · The test scripts make sure Steam is up
**Decision:** Steam often goes down while test games start and stop, so the scripts themselves
must check that Steam is running before every game start, not leave it to the agent.
**Means:** `Start-BackgroundGame` (`scripts/lib/game_process.ps1`, used by `game_test.ps1` and
`bench.ps1`) calls `Wait-SteamReady`: it starts Steam with `-silent` when it isn't running and
waits until it is signed in. AGENTS.md and `docs/testing.md` say so.

### 2026-11-30 · PortalRex · Test copies never trigger a firewall prompt
**Decision:** every hidden test copy started from a new build folder made Windows Firewall ask
the player for access, and the prompts piled up. Test copies must never do that.
**Means:** `scripts/lib/game_process.ps1` starts every test copy (game tests, benches) with
`-ip 127.0.0.1`, so the game's sockets bind to loopback only and Windows has nothing to ask
about. `docs/testing.md` says so.

### 2026-11-30 · maintainer · Merge on the local Windows check while Actions is down
**Decision:** GitHub Actions can't start jobs (the account's payment or spending limit), and
Linux doesn't matter for now. Until Actions works again, a PR merges once the Windows build,
unit tests and format check pass locally; Linux isn't a merge gate.
**Means:** the coordinator rebases each PR on `main` and runs `scripts/build.ps1` and
`scripts/format.ps1 -Check` on Windows before merging. Linux build breaks are fixed later. The
CI rule in AGENTS.md (both OSes must pass) applies again as soon as Actions runs.

### 2026-11-30 · maintainer · Contract #203 approved (HUD anchors and sizes in ui.h)
**Decision:** the maintainer approved contract [#203](https://github.com/aIIison/client/issues/203):
`Ui` gains `set_hud_element_anchor` and `hud_element_size`, appended, nothing existing changed.
**Means:** the HUD layout editor (#189, PR #202) anchors elements to a corner or edge and snaps
them using their measured sizes. `docs/contracts.md` describes the two calls.

### 2026-11-30 · maintainer · README progress updates hourly
**Decision:** the README progress section shouldn't add a commit for every closed issue or
merge; updating it about once an hour is enough.
**Means:** `.github/workflows/progress.yml` runs hourly and on demand only (#199).

### 2026-11-30 · maintainer · Choice settings use dropdowns
**Decision:** settings with a list of values, such as the resolution, are picked from a dropdown
rather than stepped through one value at a time.
**Means:** #198 (a shared dropdown for every choice row on the game options and settings
screens; the resolution list comes from the display's real modes), after the key binder (#195).

### 2026-11-30 · maintainer · The Steam crash in load tests doesn't block faster loads
**Decision:** the crash seen during the load tests (a fatal assert in Steam's code, reached
from a Steam callback in the game's `client.dll`, after which Steam itself went down) is not
caused by the client, so it doesn't hold up the faster-loads work.
**Means:** #146 (PR #150) is finished without waiting on it. The crash is tracked in #193; the
load test and bench run challenge mode last, where it showed up most.

### 2026-11-30 · maintainer · Faster builds; a live progress view in the README
**Decision:** the build is too slow and should be made faster. The README should show how far
the project is (a percentage and progress visuals) and keep itself up to date as work lands.
**Means:** first-party targets compile their files in parallel with MSVC (`/MP`) and
`scripts/build.ps1` builds independent projects at once (`--parallel`): a clean Windows build
went from about 209 s to 55 s on a 28-core machine; rebuilds after a small change take a few
seconds. Precompiled headers saved only about 5 s more and were left out. #194 adds the README
progress section and the workflow that keeps it current.

### 2026-11-30 · maintainer · Store contract #182 approved
**Decision:** the maintainer approved contract [#182](https://github.com/aIIison/client/issues/182):
the store takes the player's board PBs, and a chamber's PB becomes the better of the local and
the board time, with both also given on their own. Splits, golds and PB history stay local.
**Means:** `data/store.h` gains `board_pb_t`, `set_board_pbs` and two `chamber_stats_t` fields
(append only); `features/boards` pushes the player's board times into the store, and
`features/challenge_mode` reads them from there instead of merging on its own. The main menu's Continue
card, the timer (and with it the ghost and auto-restart) compare against the board PB with no
change in their folders. `docs/contracts.md` describes the new calls.

### 2026-11-30 · maintainer · A HUD layout editor; key binding takes every key, several per action
**Decision:** HUD elements are moved with an easy on-screen editor that snaps and aligns them
(to the screen and to each other), not by typing positions. The key binder must accept every
key, Space and the mouse wheel included, and let one action have several keys.
**Means:** #189 (HUD layout editor with snapping, guides and resolution-proof anchoring) and
#188 (key binding: every key and mouse input binds, several keys per action).

### 2026-11-30 · maintainer · Agents may start Steam; keep working without waiting
**Decision:** when Steam isn't running on the test machine, an agent starts it itself (quietly,
minimised) instead of waiting for the maintainer, and keeps working. Process questions the
docs don't settle (such as how to verify a signature when a tool fails) are the coordinator's
call: pick the best and most efficient way and carry on.
**Means:** AGENTS.md "Testing in the game" says an agent may start Steam with `-silent`; it
still never closes Steam or a game it didn't start. The pause menu (#161) is verified in game
while the client.dll facts wait for REA with a longer analysis timeout.

### 2026-11-30 · maintainer · Mod API 1.1 timer events approved
**Decision:** the maintainer approved contract #169: an append-only mod API 1.1 with start,
split, reset and finish events from the client's challenge mode and fullgame timers (trigger
splits flagged), a call for a timer's live time and a call for a mod's own status line. The
main menu's LiveSplit line stays a published value the menu reads, not an API.
**Means:** #99 (PR #171) implements #169 in `sdk/p2sr_mod.h`, `core/events.h`, both timers and
the mod loader, and builds the LiveSplit bridge on it. First-party mods loading from the
client's own `mods/` folder is its own task, #174.

### 2026-11-30 · maintainer · A client loading screen
**Decision:** a load must never look like a frozen game. The client shows its own loading
screen during every load (map name, progress, badge), drawn by its UI without slowing the load.
**Means:** #172 builds it (and fixes the stock loading screen staying hidden after the stock
front end is hidden); #146 doesn't add one and keeps its load fixes compatible.

### 2026-11-30 · maintainer · Board PBs, coop through a partner, no stock CM popup, a visible cursor
**Decision:** after playing the client, the maintainer asked for four changes:
- the mouse cursor must be visible in every client menu (marked critical);
- a player's PB is their PB on the boards, not only runs set with the client, and the PB
  history per chamber comes from the boards too;
- coop needs the client's own invite-a-partner screens: starting a coop challenge mode map must
  never drop the player into it alone in single player;
- the game's own challenge mode stats popup is hidden, as SourceAutoRecord can do.
**Means:** the cursor fix is in progress (its own bug issue and PR); #166 (board PBs and
history), #168 (coop maps never start in single player, until the lobby exists), #143 (the coop
lobby, with the new criteria in its comments) and #167 (hide the CM stats popup).

### 2026-11-29 · maintainer · Input HUD shows the game's inputs; loads as fast as possible
**Decision:** the input HUD shows the game's own inputs (the `+jump`-style actions), so a
jump bound to the scroll wheel shows like any other jump. Loads (map changes, restarts, save
loads) should be as fast as possible, faster than what SourceAutoRecord achieves if the game
allows it.
**Means:** #145 keeps one-command presses visible and counts every user command of a tick;
#146 measures and cuts load time with new `pending_approval` fixes, possibly with the client's
own loading screen.

### 2026-11-29 · maintainer · Every menu is ours; the stock menus are never needed
**Decision:** the player never has to use a stock Portal 2 menu. The client builds its own
screens for everything the stock front end offered: the challenge mode browser, fullgame (new
game, continue, chapter select), practice, demos, game options (video, audio, controls) and a
coop lobby. The in-game pause menu is the client's own too. `p2sr` keeps starting the game with
`-vulkan` by default.
**Means:** this replaces the "Fullgame screen: Settings and the HUD element only" default from
#98. Each screen is its own task (#92 and new wave 3 issues); a screen that isn't built yet does
nothing rather than show the stock menu.

### 2026-11-29 · maintainer · Three contract changes approved
**Decision:** the maintainer approved the append-only contract changes #109 (a store read for a
chamber's PB history), #126 (UI calls for mod stylesheets and fonts, and the `/p2sr/theme/`
paths) and #132 (a `choice` setting type, so picks from a list such as the fullgame category
are a dropdown instead of typed text).
**Means:** each is implemented in its own PR as its issue describes; nothing existing in the
contract headers changes.

### 2026-11-28 · maintainer · The run badge also reads the game's own settings
**Decision:** in Run mode the badge says the setup is not legal while `sv_cheats` is on or
`host_timescale` isn't 1, and that it is unverified while a server plugin is loaded (SAR
included), on top of the feature table's pending fixes and the native-mod rule. Practice mode
is never shown as legal. (Answer to the question on #96.)
**Means:** `features/run/` reads both cvars on a low-rate check and looks for server
plugins at map loads; `p2sr_status` lists every reason. The client also starts in Run mode on
every start.

### 2026-11-28 · maintainer · Where session and reset stats show
**Decision:** the session attempt stats and where resets happen are shown in the HUD's attempt
element and in the CM browser's chamber detail panel. A per-chamber PB history (progression)
needs a new store read, so it goes through a `contract` issue; the rest of 3.2 doesn't wait for it.
**Means:** #93 provides the numbers (`features/run/`); #92 draws them in the detail panel,
and the HUD's attempt element shows them in #110. The store read is the `contract` issue #109.

### 2026-11-28 · contributor (PortalRex) · Visible test windows for the front-end checks
**Decision:** for #16's checks only, an agent may start a visible Portal 2 window (muted, and
never activated or brought to the front), but only while the person at the computer has been
away for several minutes and isn't running the game.
**Means:** hidden test copies stay the default (`docs/testing.md`). The front-end trims in #16
were checked and timed that way; `docs/re/frontend.md` says what such a window can and can't
show.

### 2026-11-28 · maintainer · Keep the code clean, check it regularly
**Decision:** the code must stay clean and well organized: anything obsolete is removed, not
left behind, and code quality is checked periodically rather than only once.
**Means:** `AGENTS.md` gets the hard rule "Leave it cleaner than you found it" and a "Code health
checks" section: a code-health pass over `main` after every wave or about ten merged feature
PRs, with findings in a `code-health` issue and fixed in small PRs.

### 2026-11-28 · maintainer · Fullgame categories and demos
**Decision:** fullgame attempts are recorded as demos, like CM attempts. The client ships the
main Portal 2 categories listed on speedrun.com. SLA (save/load abuse) categories are left out
for now, or offered only as an experimental option, because menuing is part of the timed run
there and the client replaces the stock menu.
**Means:** task 3.7 (#98) records fullgame demos, ships the main speedrun.com categories, and
keeps any SLA category behind an experimental setting that is off by default.

### 2026-11-28 · maintainer · steam_appid.txt may be rewritten
**Decision:** the game rewriting `steam_appid.txt` in its own folder when it starts outside Steam
(test and bench runs) is acceptable; nothing needs to prevent it. It's the game's own write with
unchanged content, not the client's.
**Means:** no task for it. The rule that the client and its scripts never write into the game
install is unchanged; #83 still moves DXVK's log out of the game folder.

### 2026-11-28 · maintainer · Replace the stock front end, don't patch it
**Decision:** the client replaces Valve's front end instead of trimming it piece by piece. The
stock main menu is stopped from being created or drawn at all, and our own RmlUi menu is the
only one on screen. The intro and the background map are skipped the same way. Hiding single
stock panels (like the workshop buttons in #71) isn't the direction. Every contributor's agents
work from the plan and this log, not from their own interpretation of a task.
**Means:** #16's next trim is hiding the whole stock menu plus showing our main menu (#55) in
the game; `hide_workshop` is removed once that lands. Before starting a task, agents check that
their approach matches `docs/plan.md` and this log, and ask on the issue when it doesn't.

### 2026-11-28 · maintainer · Clean code, shared utils
**Decision:** code should be as clean and direct as possible. Existing helpers are reused rather
than rewritten (a jump encoder was duplicated even though `memory/x86.h` has one), and anything
needed in more than one place becomes a shared util.
**Means:** new hard rule "Reuse before you write" in `AGENTS.md`; duplicated helpers already in
the code are being folded into the shared ones.

### 2026-11-28 · maintainer · Push work early, work as a team
**Decision:** agents push their work early and often so nothing nearly finished is lost when
usage runs out, and other contributors' agents don't rebuild it from scratch. Agents cooperate
like a team: check what others have in progress and build on it.
**Means:** `AGENTS.md` loop: step 2 checks for existing PRs and branches before starting, and
step 6 opens a draft PR after the first commit and pushes WIP at every step and before stopping.

### 2026-11-28 · maintainer · Mod licensing approved
**Decision:** the maintainer and PortalRex, the other current copyright holder, agreed on the
mod licensing draft from #49 as proposed: `sdk/` is MIT-licensed, and the client's GPL-3.0 gets
a section 7 additional permission so a mod that only uses the mod API may use any license.
**Means:** the permission is appended to `LICENSE`, `sdk/LICENSE` holds the MIT text,
`docs/licensing-mods.md` is the final explanation for mod authors, and `README.md`,
`CONTRIBUTING.md` (contributions are made under these terms), `docs/modding.md` and the
`sdk/p2sr_mod.h` comment say so. Closes #49.

### 2026-11-28 · PortalRex · Agents choose their next task
**Decision:** the contributor's agent decides on its own what to work on next (which issue,
whether to wait for a review) instead of asking at the end of each task.

**Means:** AGENTS.md step 9 applies to choosing work too; the agent still stops for the
critical decisions listed there.

### 2026-11-27 · PortalRex · Agents open their own PRs
**Decision:** the contributor's agent pushes its issue branch, opens the PR and marks it ready
by itself once the local build, tests and format check pass, without asking for each one.

**Means:** AGENTS.md steps 5 and 6 still decide when a PR is ready; only the per-PR approval
step on the contributor's side goes away.

### 2026-11-27 · PortalRex · Hidden test launches of the game are allowed
**Decision:** the contributor's agent may start its own copy of Portal 2 to check work in game,
on Windows and under WSL, as long as that copy stays hidden, muted and unfocused beside any game
the contributor is playing, and is closed when the check ends.

**Means:** in-game checks (e.g. `-p2sr_ui_test` captures for #7) run without asking first; the
AGENTS.md "Testing in the game" rules still apply unchanged.

### 2026-11-27 · maintainer · Work autonomously, wait only on critical decisions
**Decision:** the maintainer is often away from the computer. Agents report testable progress
but keep working without waiting for a reply, and only stop for input on critical decisions.

**Means:** AGENTS.md steps 8 and 9: report, then continue; decide non-critical questions from
the docs and sensible defaults and note the choice in the PR; wait only for contract changes,
legality or licensing calls, destructive or hard-to-undo actions, and product decisions the
docs don't cover.

### 2026-11-27 · maintainer · Report testable progress
**Decision:** whenever there is reasonable progress that can be tried by hand, the maintainer
wants to hear about it so they can test it themselves.

**Means:** AGENTS.md step 8: agents tell their human as soon as something new is testable,
with exact steps (what to build or download, launch option, what to do, what to expect).

### 2026-11-27 · maintainer · Portal 2 only for now
**Decision:** the client supports Portal 2 only for now, not Portal Stories: Mel or other mods
with their own client.

**Means:** plan section 1 non-goals lists it. The Mel profile dropped from the p2boost seed (#2)
stays out; `game::profile_t` keeps its shape so one can be added later.

### 2026-11-27 · maintainer · Summaries, not quotes
**Decision:** this log records decisions as neutral summaries. Nobody's exact wording is
copied into the repository, issues or PRs.

**Means:** every earlier entry was rewritten as a summary; the entry format above says so.

### 2026-11-27 · maintainer · Run CI only when necessary
**Decision:** CI should run only when it adds information, to keep waits short and stay within
GitHub's limits.

**Means:** the workflow runs on non-draft PR pushes that change code or build files, on `v*`
tags and on manual dispatch, not on every branch push, docs-only changes or merges to main.
Packaging and artifact upload happen only on tags and manual runs. Agents build, test and
format locally, iterate in draft PRs and push once (AGENTS.md step 6, plan section 8).

### 2026-11-27 · maintainer · Coop with stock players, built-in mtriggers
**Decision:** the client supports coop, and a client player can play with a partner who doesn't
use the client. SAR-style mtriggers are built in with a much easier way to make them, and the
base mtriggers from srconfigs ship with the client in a form that can be updated.

**Means:** coop (CM and fullgame, host and guest) is a goal, and the client stays
network-compatible with a partner on the stock game: everything it adds in coop is local
(plan section 1, "Coop"). Mtriggers become built-in triggers with an in-game editor; the base
set from p2sr/portal2-mtriggers (the srconfigs submodule, Unlicense) ships pinned to a commit and
updates into the user data folder without overwriting the user's own triggers (plan section 1,
"Triggers"). New tasks: 2.11 coop RE (#27), 2.12 triggers core (#28); 3.12 coop and 3.13 trigger
editor and base set are in the plan and get issues with the rest of Wave 3. #3 and #8 gained the
`entity_input`, `portal_placed` and `cm_flags` events and coop fields in `game_state`.

### 2026-11-27 · maintainer · The client never modifies game files
**Decision:** the client doesn't modify the game install. Everything lives outside the game or
happens at runtime.

**Means:** nothing in the Portal 2 install is written, replaced or deleted, by the client, its
scripts or an agent. Binaries live in the client's own folder, user data (config, store, mods,
demos, cache) in the user data folder; every change to the game is made at runtime in memory.
The optional DXVK upgrade loads from the client folder instead of replacing the game's DLL.
`scripts/install.ps1` installs into the client folder. Updated: plan section 2 ("The game
install is never modified"), section 3 (DXVK upgrade), section 4 (mod folder), AGENTS.md hard
rules, CONTRIBUTING.md, issues #6, #9, #13, #16, #23.

### 2026-11-27 · maintainer · In-game tests run in the background; record every decision
**Decision:** in-game testing must never interrupt the person using the computer: it runs in
the background and never locks the cursor. Every instruction the maintainer gives is recorded
so other contributors and their agents know it, and their agents record theirs too.

**Means:** agents test the game off-screen or unfocused, never take the mouse, keyboard or
focus, and read results from logs (AGENTS.md, "Testing in the game"). New task 1.8 (#26)
builds a background game test runner. This file exists, and every agent records its human's
decisions here (AGENTS.md hard rule, plan section 8).

### 2026-11-27 · maintainer · Merge the skeleton and continue
**Decision:** merge the task 0.1 PR once CI is green and carry on with Wave 0.

**Means:** PR #25 merged after CI passed on both OSes; Wave 0 work continues in parallel.

### 2026-11-27 · maintainer · Leaderboards and watching runs inside the client
**Decision:** the CM leaderboards are part of the client, including watching runs from the
board. The new boards are at preview.portal2.sr, the old ones at board.portal2.sr. Once the
plan covers this, implementation starts.

**Means:** plan section 5 and tasks 2.10 and 3.11. The new boards' API is at
`preview.portal2.sr/api/v1`; the old boards are the fallback. Implementation started.

### 2026-11-27 · maintainer · Mods
**Decision:** the client is modular. It ships everything speedrunning needs, and users can write
their own mods that interface cleanly with it and distribute them without them being part of
the client.

**Means:** plan section 4: content mods and native mods over a versioned C API
(`sdk/p2sr_mod.h`), loaded from their own folder, distributed by their authors. Tasks 1.7, 2.9,
3.10. Mod SDK licensing waits on the maintainer (#20).

### 2026-11-27 · maintainer · Windows and Linux, performance, Vulkan, REA
**Decision:** the client runs on Windows and Linux and is as fast as possible. p2boost (Vulkan
renderer via DXVK) is the inspiration and may be copied, keeping in mind its fixes aren't
verified yet. All reverse engineering uses REA.

**Means:** both OSes in CI from day one; Vulkan (`-vulkan`, DXVK) is the only renderer;
p2boost may be copied; its performance fixes ship as `pending_approval` until verifiers approve
them; all reverse engineering goes through REA with a note per signature. Plan sections 2, 3, 6.

### 2026-11-27 · maintainer · Name and visibility
**Decision:** the repository is called `client`, the product "P2SR Client", and the repository
is private for now.

**Means:** repository `aIIison/client`, product name "P2SR Client".

### 2026-11-27 · maintainer · Plan, repo and multi-agent process
**Decision:** write a plan and open a GitHub repository, with a process built to finish as
quickly as possible using many agents, open to contributors using their own AI models. Code
style follows p2boost; the mockups live in the repository.

**Means:** `docs/plan.md` (waves, contracts, one issue per agent), `AGENTS.md`, issue
templates, `docs/style.md` following p2boost, mockups in `docs/mockups/`.

### 2026-11-27 · maintainer · Mockups
**Decision:** make visual mockups of the client.

**Means:** the main menu, CM browser and HUD mockups in `docs/mockups/`.

### 2026-11-27 · maintainer · A real client, loaded before the engine, professional look
**Decision:** the client isn't a launcher app or a server plugin. It loads with the game right
away, and it looks professional, never like a game cheat.

**Means:** our boot binary loads the core before the engine (plan section 2, "How it loads");
no launcher app, no server plugin, no injector. The UI follows the mockups' calm, professional
style.

### 2026-11-27 · maintainer · The goal
**Decision:** a custom Portal 2 client for speedrunning, mainly Challenge Mode with fullgame
supported: a lean version of the game with everything unnecessary removed, plus the features
speedrunners need (in the spirit of SAR, not copied from it), user friendly, fast and clean.

**Means:** plan section 1. Challenge Mode first, fullgame supported; a lean front end; SAR-like
features written from scratch (SAR is reference only, AGENTS.md).

# Finding your way in the code

For someone who has never seen this code. It says what lives where, what happens while the game
runs, where to add something and where to look when something breaks. The rules for writing code are
in [style.md](style.md); the headers you may not change without asking are in
[contracts.md](contracts.md).

## The idea in one minute

- Portal 2 runs unchanged on disk. `p2sr.exe` starts it with our library, `p2sr_core`, already
  loaded in the same process.
- The library **hooks** the game: it replaces a pointer or patches a function in memory, so that our
  function is called first and then calls the game's.
- `EngineBridge` turns those hooks into **events** ("a map loaded", "a frame", "the challenge mode
  timer stopped") and a snapshot of the game, `game_state_t`. Features listen to events and read the
  snapshot. They never hook anything themselves.
- `Client` (one object, `g_client`) owns every feature. Each is a class in a file of its own that **adds itself** and says
  what it needs, from which the client works out the order (`src/core/component.h`).
- Screens and HUD elements are RML and RCSS files, close to HTML and CSS, drawn by RmlUi. The C++
  side gives them values under a name, the **data model**.

A class calls the game and the other classes directly, and the unit tests put a fake game behind it (`tests/fake_game/`).
Many classes still have the older form, a `sources_t`: a struct with the objects and callbacks they may use, so that a test
can give them others. [#2496](https://github.com/aIIison/client/issues/2496) replaces them one by one. A callback
is a plain function pointer with a `void*` context, which is nearly always the `Client`.

## The folders

```
src/
  boot/                p2sr.exe (p2sr on Linux): finds the game, applies updates, loads the core, starts the game
  core/                the client itself: start and end, status, what adds itself, events, the settings interface, frame
                       traces
  engine/              the game's modules, interfaces and console; most of the code below uses it
    bridge/            reads the running game and turns it into events and the snapshot, coop included
    world/             drawing in the game's world, and what is read to draw it
    assets/            mounting files into the game, making it load models and sounds again, and muting its mixer
    savestates/        instant savestates
  platform/            the graphics side: the hook on each picture shown, display settings, raw mouse, Vulkan layer
                       and when each picture is done (frame_ends.h)
  frontend/            hooks that hide or replace the game's own menus, popups, console, chat and loading screen
  fixes/               the fixes, each a class that adds itself, and Fixes, which has what they share
    fps/               less work per frame
    latency/           when a frame starts and how long input waits
    visuals/           view, weapon model, crosshair and the game's own panels
    coop/              faults in online coop
    loading/           faster loads, and a record of where a load's time goes
    stability/         game faults that end a session, and other plugins
  features/
    run/               one attempt: challenge mode timer, restart, instant restart, ghost, route line, attempt stats, Run mode, pre-run check
    fullgame/          the fullgame timer, its screen, and speedrun.com's boards and demos
    challenge_mode/    the chamber browser, the chamber panel and the run-finished panel
    workshop/          workshop maps: what ends one, an attempt's time and PB, the panel at its end, the maps on this PC,
                       their download, and the Workshop page with its pictures and its questions to Steam
    board_submit/      linking the player's account on the boards, and submitting runs, which is held back
    boards/            leaderboard data, watching a run from the boards, the playback controls
    triggers/          split triggers: files, matching, editor, page and the sets we ship
    viewsnaps/         viewsnap routes: files, editor, page and the routes we ship
    practice/          practice tools, and the Practice screen with its Takeover block
    recorded_partner/  a coop partner replayed from a demo
    partner_screen/    the screen that starts a full coop run with a recorded partner, and downloads its demos
    partner_session/   a full coop run with a recorded partner, level after level
    takeover/          taking over from a recorded run: its timeline, playing up to a point, the handover
    coop/              the link between two clients, the lobby, host swap, robot switch, chat
    demos/             recording, signing, stamping and playing demos, and the Demos screen
    demo_files/        reading what a demo or a map file holds; changes nothing in the game
    hud/               HUD elements, HUD editor, crosshair, share codes
    subtitles/         the karaoke subtitles: the game's texts, when each word is said, and their HUD element
    menus/             main menu, pause menu and what the menu screens share
    loading/           boot, loading and restart screens, and coming back after a restart
    settings/          the Settings screen, its pages' layout (settings_layout.cpp) and its rows
    game_options/      the game's own options as rows of Settings' pages, and the Keys & mouse page with its
                       key map (key_*)
    custom_actions/    the player's own actions, the keys they have for a place, and key remaps
    import/            bringing over a SAR setup or LiveSplit splits
    console/           the client's console
    modpacks/          finding, checking and mounting modpacks
    update_check/      looking for a newer release; the boot program uses it too
  ui/                  the layer screens talk to (Ui), the code behind it, input and sounds
    elements/          controls and list helpers a screen's RML can use
    render/            drawing the UI: D3D9, fonts, pictures, world labels
    screens/           one folder of RML and RCSS per screen; hud/ has the HUD elements
    theme/             the look every screen shares, with a gallery of the components
    shaders/           the UI's shaders
    test/              documents for UI tests
  data/                what is kept on disk: settings files, run history (SQLite), and the lists of maps
  leaderboard/         downloading and caching the online boards
  mods/                loading mods and giving them the public API
  source_sdk/          everything of the game's and of Direct3D's and Vulkan's: classes, functions, slots, fields,
                       flags and signatures for both systems, a folder per module. nowhere else has any of it
  splash/              p2sr_splash: plays the startup film in a window of its own over the game's start and over a
                       restart; os/splash.h is how the boot program and the client talk to it
  os/                  the client's Windows and Linux code
  util/                small helpers that know nothing about the client: text, files, hashes, JSON
    memory/            pattern scans, hooks and detours, and the types the declarations in source_sdk/ are made of
```

Outside `src/`: `tests/` has the unit tests, `tests/fake_game/` the game they run against and the client they put a class in,
`tests/bridge/` the tests of the real bridge, `tests/game/` the scripts that run in the real game, and `tests/in_game/`
the code that runs them there, which no build for players has;
`tools/ui_sandbox/` shows screens without the game; `sdk/` is the header for mods; `docs/re/` says
how each address in the game was found.

`tools/partner_segments/` chooses the recorded partner's All Main Courses demos. From the repository
root, run `build/vs2022-x86/Release/partner_segments.exe build src/data/partner_segments.cpp` after a
Windows build. On Linux use `build/linux-x86/Release/partner_segments` with the same arguments. The first folder
holds the speedrun.com cache. The tool prints the alternatives for each level, removes the downloaded
demos and writes the list for `partner_sets::amc_list( )` only after the run times and route check out.

**Includes** start at the area folder, not at `src/`: `src/features/run/timer.h` is
`#include "run/timer.h"`. The build finds a new `.cpp` file by itself.

### Who owns what

`Client` (`src/core/client.h`) holds the shared services: events, config, store, UI and the engine bridge. Everything else
adds itself and is asked for by its class: `g_client.get< timer::Timer >( )` is the challenge mode timer.
`Client::startup( )` in `src/core/client.cpp` starts the services and puts the rest in, one `stage_t` after the other
(`src/core/component.h`), and `Client::shutdown( )` takes it out the other way round. What `p2sr_status` prints is in
`src/core/client_status.cpp`.

What adds itself lies in the folder of its feature:
- the game's picture (`src/platform/game_display.h`), its DXVK and Vulkan layer (`renderer_libraries.h`), the frame trace
  (`src/core/frame_trace.h`) and the graphics vendor's latency rows (`src/core/latency_rows.h`);
- the feature rows of Settings (`src/features/settings/feature_settings.h`), their values by place (`values_by_place.h`), and
  when the game's own config is written (`game_config_writer.h`);
- starting a map or a Solo Co-op session (`src/features/run/map_start.h`), and what every menu asks of the game: pausing it,
  leaving the map, quitting (`src/features/menus/game_menu.h`);
- Run mode (`run_mode.h`), this session's attempts (`attempts.h`), and what keeps the game's own upload from the boards
  (`src/frontend/leaderboard_guard.h`);
- the menus' screens, the console, the boards, submitting runs and the SAR setup import;
- the demos: recording them (`demos.h`), what goes into each (`demo_stamps.h`), starting one aligned (`demo_start.h`),
  its run on the timer (`watched_run.h`), and in `src/features/boards/` the controls over it (`playback.h`) and the way
  back to the browser (`chamber_watch.h`);
- coop (`src/features/coop/`): the link to the partner's client, Switch robot, the partner view kept open, the lobby with
  the game's match session behind it (`src/frontend/match_lobby.h`), and the host swap;
- the recorded partner, its demos and a full run with it;
- what belongs to a run or to practice: the timers, restart and instant restart, the takeover, the practice tools
  (`src/features/practice/practice_rows.h` has their switches), split triggers and their editor, viewsnaps, the load
  delay and the funnel;
- loading (`src/features/loading/`): the loading and boot screens, closing and starting the game again
  (`game_restart.h`) and the startup film (`startup_film_client.h`); the calls the engine makes during a load are in
  `src/frontend/load_hooks.h`;
- what Settings shows beside its own rows: the game's own options and Keys & mouse, the options the client keeps for the
  game (`src/features/game_options/kept_options.h`), the custom actions and the keys that run them
  (`src/features/custom_actions/key_runs.h`), what an action or a snap holds for a while
  (`src/features/settings/held_values.h`), the tools of Session settings (`session_tools.h`), the menus' sounds, About
  and the update check. `OpenSettings` (`open_settings.h`) opens Settings and loads its pages ahead;
- the pages of split triggers and viewsnaps, and the sets that ship with the client;
- mods and modpacks (`src/mods/`, `src/features/modpacks/`), and their pages;
- the HUD, its elements and its layout editor (`src/features/hud/`);
- the worker that asks the boards (`src/leaderboard/leaderboard.h`), for the boards, submitting runs and the update check.

What a class with a `sources_t` asks of the rest of the client is in its `x_client.cpp`. A class's console commands are
there too, or in an `x_commands.cpp` when there are many.

## How it runs

### From p2sr.exe to the first frame

1. `wWinMain` in `src/boot/main_windows.cpp` installs a waiting update, finds the game and makes the
   process look like `portal2.exe`. It loads `p2sr_core.dll`, calls `p2sr_core_start`, and only then
   calls the game's own `LauncherMain`. On Linux `src/boot/main_linux.cpp` starts the game with the
   core in `LD_PRELOAD`, and `src/core/library_entry_linux.cpp` runs before the game's `main`.
2. `start_core( )` in `src/core/core_start.cpp` picks the user data folder and calls
   `Client::startup( )`.
3. It loads the settings, opens the run history and installs every feature. The game's modules aren't loaded yet, so most features only add their listeners here.
4. Two threads now wait for the game. `RenderHook::watch( )` (`src/platform/render_hook.cpp`) waits
   for the graphics device and hooks its `Present`, so the boot screen can be drawn while the engine
   starts. `EngineBridge::watch( )` (`src/engine/bridge/engine_bridge.cpp`) waits for the game's
   client module and hooks `FrameStageNotify`, which the engine calls several times a frame.
5. The first `FrameStageNotify` runs `EngineBridge::install_game_thread( )`: it recognises the game
   version, finds the interfaces and puts in the other hooks.
6. The first frame event finishes the work that needed the engine: `Client::first_frame( )` puts the fixes in, calls
   everything's own `first_frame( )` (the console commands go in there), then switches on the rows that worked. The few fixes
   that need the display adjustments go in once those are on the graphics device (`GameDisplay::adjustments_known( )`).
7. `MenuScreen::frame( )` (`src/features/menus/menu_screen.cpp`) sees that no map is running and
   opens the main menu.

### When the game ends

Every way out (Quit in our menu, the game's own `quit`, the window's close button, a restart) shuts the
game's client.dll down first and ends with the game's main returning.

1. `EngineBridge::Shutdown( )` (`src/engine/bridge/engine_bridge.cpp`) dispatches `client_shutdown`. The fixes
   come out and the UI lets go of the graphics device here (`Client::game_quits( )`),
   not at the end: [renderer.md](re/renderer.md#quitting-who-ends-the-device) says why.
2. After the game's main, `boot( )` in `src/boot/main_windows.cpp` calls `p2sr_core_stop`; on Linux
   `start_then_main( )` in `src/core/library_entry_linux.cpp` does the same.
3. `stop_core( )` in `src/core/core_start.cpp` runs `Client::shutdown( )` and waits until the settings are
   on disk. This has to happen before the process ends: Windows ends all other threads first, the ones
   that save included. On Windows DXVK's threads still run here as well. The log then says
   `client stopped: everything is saved`.
4. After a restart, the new `p2sr.exe` waits for the old process to be gone, so whatever the client does
   here makes a restart longer. A worker that is joined here must stop soon when asked.

### The startup film

`p2sr_splash` plays it, a program of its own, so that a loading game never holds it up. `p2sr` starts it before
the core, and a restart that switches instant savestates starts it in the game that ends. A level's own loads have
their loading screen as always.

1. The film falls down a shaft, in rounds, for as long as it takes. `src/splash/film.cpp` has the order of its pictures.
2. `StartupFilm::nearly_ready( )` tells it when the menu or the resumed map is a second or two away. It leaves the
   soonest it can, and hangs in the air before its last part until `end_splash( )` says that it really is there.
3. It ends through a portal into the real picture below it. Until then the game under it is silent, takes no input and a
   level in it is paused.

A restart's film has a line of text low on it that says what the restart changes (`src/splash/caption.cpp`). It isn't in
the film's file: it is drawn for the window's size, and is gone before the logo comes. While `p2sr` installs an update
under the film (`src/boot/boot_film.cpp`, [releasing.md](releasing.md)), the text says that, with `os::say_on_splash( )`. The
film's own volume is on top of the game's master volume.

After a game with instant savestates the film asks whether this one has them too (`src/splash/question.cpp`). It stands
still once the lights are on, `question_picture`, and goes on from there with the answer, which `p2sr` waits for in
`os::wait_for_splash_answer( )` before it starts the game. Only then does the window take the mouse and the keyboard. Where no
film can play, a dialog of the system asks the same.

Its two files, `film.mp4` (on Linux `film.webm`, in VP9) and `sound.flac`, aren't in the repository. Without them, or
where it can't play, the boot screen and the restart's cover do its work.

On Linux nothing it needs is part of the client, and without one of these there is no film: Steam's own 32-bit FFmpeg
(or the system's, of the same versions), X11 with a compositor, and OpenGL. It doesn't play under gamescope. While the
player is in another program that it would hide, its window is off the screen, and the film goes on by the clock. When a
fullscreen game ends the compositing (KWin on X11), the film is over right before its portal opens.

### One frame

1. The engine calls `FrameStageNotify` with the frame-start stage, on the game thread.
   `EngineBridge::on_frame( )` refreshes `game_state_t` (map, tick, players, paused, loading).
2. If a level just began it sends `level_start_event_t`, with `restart_event_t` before it when it is the
   same map again.
3. It sends `frame_event_t`. Listeners run in the order they were added: clicks and keys from the UI
   come early (`UiBackend::run_events( )`), so later listeners already see what they did. Among those
   are the timer (`Timer::on_frame( )`) and the HUD (`Hud::on_frame( )`), which marks the values that
   changed.
4. Shapes that features put into the game's world, such as the ghost, the route line and trigger
   boxes, are turned into lines on the screen after the listeners, by `src/engine/world/world_draw.cpp`.
5. The game renders and presents the picture. `RenderHook::Present( )` draws the UI over it through
   `UiBackend::frame( )` (`src/ui/ui_backend.cpp`), then lets the game's `Present` run. This can be
   another thread, so features never touch RmlUi directly, only `Ui`.

The console runs the commands that wait between two frames. `CommandWatch` (`src/engine/bridge/command_watch.h`) hears of
each one, finds out who asked for it and tells the demos (`src/features/demos/demo_stamps_input.cpp`). Code that runs a
command for a key, a custom action or a place says so first, with a `CommandWatch::SourceScope`.

Server ticks are separate: a frame can have none or several. After each one
`EngineBridge::on_game_frame( )` reads the players and the game's challenge mode timer, and sends the
events that belong to an exact tick.

### A map load

1. The engine says a load starts. `LoadHooks` (`src/frontend/load_hooks.cpp`) passes that on, and
   `LoadingScreen::begin( )` (`src/features/loading/loading_screen.cpp`) covers the picture. No
   frames run during most of a load, so the load's progress calls move the bar and present it. While a
   coop guest waits for the server they do run: a load that stands still then gets its Leave button
   (`load_hangs`).
2. If a map was running, `EngineBridge::LevelShutdown( )` sends `level_end_event_t`. Don't rely on
   whether this or step 1 comes first.
3. The new map's objects exist: `EngineBridge::LevelInitPostEntity( )` sends `map_loaded_event_t`.
   `SplitTriggers::load( )` reads the map's split triggers, and the timer looks up the chamber's PB.
   Slow work such as reading a file belongs here, not in a frame.
4. The load finishes, and `LoadingScreen::finish( )` lets the cover go.
5. The first frame in the level sends `level_start_event_t`. `KeptOptions` puts the
   player's options back, and `Demos::on_level_start( )` (`src/features/demos/demos.cpp`) starts
   recording.

### A challenge mode run, start to finish

1. **Play** on a chamber calls `MapStart::play_chamber( )`. The pre-run check
   (`PreflightScreen::start( )`, `src/features/run/preflight_screen.cpp`) holds the start if something
   would keep the run from counting. Otherwise `MapStart::start_map( )` asks the bridge to start the
   chamber the way the game's own menu does. The map loads as above.
2. The game starts its own timer. The bridge notices at the next tick and sends
   `cm_timer_start_event_t`; `Timer::start( )` (`src/features/run/timer.cpp`) begins the attempt and
   sends `timer_start_event_t`.
3. The player passes a split. `Matcher` (`src/features/triggers/triggers_matcher.cpp`) compares what
   happens in the level with the map's rules and calls `Timer::split( )`, which sends
   `timer_split_event_t`. The HUD shows the time against the PB.
4. All the while `Timer::check_legal( )` asks `RunMode` (`src/features/run/run_mode.cpp`) whether
   anything keeps the run from counting, and remembers it.
5. The chamber is finished: the game stops its timer and the bridge sends `cm_timer_stop_event_t`.
   First `Demos::on_timer_stop( )` ends the demo. Then `Timer::end( )` takes the game's own tick
   count as the time, hands an attempt that counts to `Store::record_attempt( )`
   (`src/data/store.cpp`, written to disk by a worker) and sends `timer_finish_event_t`.
6. `CmFinishScreen::open_finish( )` fills the run-finished panel
   (`src/features/challenge_mode/cm_finish_screen.cpp`). `LeaderboardGuard`
   (`src/frontend/leaderboard_guard.cpp`) lets the game upload the time only if the run counts.
7. **Restart** calls `Restart::request_checked( )`, then `Restart::request( )`
   (`src/features/run/restart.cpp`). The level loads again. An attempt still running ends as a reset.
8. **The Restart key in practice**, in a game with instant savestates, asks `InstantRestart`
   (`src/features/run/instant_restart.cpp`) first. Every load in practice keeps the level's start as a savestate
   while the bridge holds `level_start` back (`src/engine/bridge/start_hold.h`), and a restart loads it. Every event comes in the same order as after a load, only `map_loaded` doesn't come.

A fullgame run has its own timer, `src/features/fullgame/fullgame.cpp`, and its categories are in
`fullgame_categories.h` there. It goes on across maps and
splits when the map changes, and sends the same `timer_*` events with `timer_kind_t::fullgame`.
It keeps every visit to a map (`run_history.h`), which the demos carry (`src/features/demos/demo_stamps_run.cpp`).
Only the run's own maps count: `run_map` says which those are (the official maps of the category's game mode), and a map
in challenge mode or in a demo never is one. On any other map a run that is open waits (`Timer::waiting`): no rule
fires, no time counts and nothing splits, until one of its own maps loads. A run that ends with a map ends when the map
that map leads to (`leads_to`) loads right after it. Leaving to the menu, or loading any other map, doesn't end it.

A workshop map is timed by `WorkshopRun` (`src/features/workshop/workshop_run.cpp`), from the level's start, or in coop
from when both players are there, to the first input that ends the map (`read_sign( )` in `workshop_end.cpp`). It stores
the result in a category of its own, `workshop` or `workshop_coop`, and `FinishScreen` (`workshop_finish.cpp`) shows it over the paused map, before the map's own exit fades to black
([re/frontend.md](re/frontend.md), "The end of a workshop map"). A guest's game sees no such input, so the host's client
tells it over the coop link (`src/features/coop/workshop_partner.cpp`).

The Workshop page is `WorkshopScreen` (`workshop_screen.cpp`; its lists and search in `workshop_list.cpp`, what it shows in `workshop_view.cpp`, subscriptions, votes
and Steam's other answers in `workshop_account.cpp`). It holds the list it shows. `SteamLists` (`steam_lists.cpp`) asks Steam for the lists, votes and subscriptions
([re/steam_ugc.md](re/steam_ugc.md)), and `Pictures` (`workshop_pictures.cpp`) loads the rows' pictures on its workers. Once the player rests on a map,
`SteamDetails` (`steam_details.cpp`) asks for its facts and description, then `Comments` (`comments.cpp`) for its newest
comments, on a worker. `MapAbout` (`map_about.cpp`) keeps the last answers and has what the card shows of them, and
`stranger_text.cpp` turns Steam's formatting tags into plain text. Play goes through
`MapStart::start_map`, or for a map for two to the coop lobby, which also starts `MapStart::start_solo_coop` (`workshop_start.cpp`).

Behind the page lies the marked map's picture, which `Pictures` makes on its workers (`picture_behind( )` in
`map_picture.cpp`). It comes from a large copy of its own, up to 1920 pixels wide; the rows and the card share a small one.
Many maps only have a picture of 555 x 312, so one that is small for a screen is softened, and light parts are dimmed. The
loading screen shows the same for a workshop map: it reads the `thumb<item>.jpg` beside the map once as the load starts
(`LoadingScreen::show_picture`). Marking a map replaces a smaller one saved there before (`replace_saved_picture( )`). A map without a picture has one
of the game's in both places. `ChamberBackdrop` crossfades them like the chambers' pictures.

Behind the main menu, `GamePictures` shows the game's own menu and loading pictures, and `game_picture( )` is the one that
shows now, for every other screen that isn't about a map. They are files of the theme like the chambers' pictures, made by
`scripts/menu_pictures.py` and put into a client folder by `scripts/lib/menu_pictures.ps1`. `PictureReader` reads each of
these files on a thread of its own before it shows, and `PictureUpload` hands it to the graphics card over a few frames.

`LocalMaps` (`local_maps.cpp`) knows the workshop maps on this PC, for one player and for two. Its worker reads
`maps/workshop/` in the game's folder and in `<user data>/workshop/` whenever the page asks for a list, and reads each new map's
entities once to tell coop maps. Names and authors come from Steam and stay in `<user data>/workshop/index.json`.
The loading screen, HUD, pause menu, Demos screen and a map's end panel take the names from there (`map_names.h`); they ask nothing of Steam.

`MapDownload` (`map_download.cpp`) downloads one map at a time through Steam into `<user data>/workshop/`. Its worker
(`own_files.cpp`) checks the finished file, gives it its place, and deletes the maps not played for longest once they
take more than the setting allows. Meanwhile it fetches the map's picture and saves it beside the map, named as the game
names its own. The game finds that folder as its last search path, but never in an official coop map
(`SearchPaths::use_workshop`; `MatchLobby` says when there is a coop session).

The coop lobby on a workshop map is `LobbyWorkshop` (`src/features/coop/lobby_workshop.cpp`): what is shown of the map, the
guest's download, and what both games tell each other through `MatchLobby` (`match_lobby_workshop.cpp`). `ItemQuery`
(`item_query.cpp`) asks Steam about that one map, and `CommunityCoopHold` keeps the game's own way through it still
([re/coop.md](re/coop.md), "The lobby of a coop workshop map").

The page's Delete goes through `LocalMaps::delete_map` to `delete_map( )` in `own_files.cpp`: the map, its picture and
their folder, if nothing else is in it. A map in the game's folder is never deleted; the page opens its folder instead.

A page that couldn't go in (`WorkshopScreen::installed`) never opens, and the pause menu doesn't offer it.

## Adding something

The build finds a new file by itself, a test file too. Three commands tell you whether a change is
right: `pwsh scripts/build.ps1` builds and runs the unit tests (`-SkipTests` leaves them to CI), `pwsh scripts/format.ps1 -Check` checks
the layout and the style, and `python scripts/lint.py` shows on Windows what the Linux build would warn
about. How the code should look is in [style.md](style.md#readable-code).

### A setting

Example: "Seconds behind your PB", `auto_restart_margin`.

1. In the feature's `install( )`, fill a `setting_info_t` (name, section, label, description, type,
   default, limits) and pass it to `Config::add( )`: `Restart::install( )` in
   `src/features/run/restart.cpp`. Keep the id it returns.
2. Read it with that id, `config.decimal( id )`. Saving is automatic.
3. Give it a line in `src/features/settings/settings_layout.cpp`, under the section and page where a
   player looks for it: whether it is a slider or under Advanced, and names it had before, which the
   search still finds. Without a line it shows in a section of its own on General.
4. If it should also be in the pause menu's Session settings, add it to
   `src/features/settings/session_rows.h`.
5. Add its name to `client_rows` in `tests/test_settings_pages.cpp`, which checks that every row is on
   exactly one page. Test it in the feature's test file, here `tests/test_restart.cpp`, or in
   `tests/test_settings.cpp` for how the row shows.

The on/off switch of a whole feature comes with the feature, see below.

### A feature

Example: the route line, which shows where the ghost's run goes next.

1. The class, in the folder of its area: `src/features/run/route_line.h` and `src/features/run/route_line.cpp`, derived
   from `Feature< RouteLine >`. Its constructor names its row in Settings, its default, its run rule and what it needs;
   `install( )` starts it. That is all: no list, table or build file has to know it.
2. Tests: `tests/test_route_line.cpp`, a file of its own that adds itself too.

Whether it is fair in a run is recorded in `docs/verification.md`. One that isn't says `practice_only( )`. One whose value
and state don't tell what it is doing says that in `report( )`, for the demos: `src/features/run/ghost.cpp` has an
example. The state gets a line in `docs/verification.md`, "What a demo says of each feature", which a test compares.

### A HUD element

Example: the speed.

1. The document: `src/ui/screens/hud/speed.rml`. Its name and its `data-model` are the element's id. (The timer's model
   is `hud`: mods' documents read it.)
2. The class: `src/features/hud/hud_speed.h` and `src/features/hud/hud_speed.cpp`, derived from
   `HudElement< SpeedElement >`. The constructor gives it a place, its options and its values; `update( )` works the
   values out each frame. The HUD editor, the preview in `ui_sandbox --hud-editor every` and the test that lays out
   every element have it from there.
3. Tests, if it works something out: `tests/test_hud_options.cpp`.

`src/features/hud/hud.cpp` keeps the layouts and runs the frame, and knows no element by name. An element that belongs to
another area lives there: `takeover/takeover_hud.cpp`.

### A console command

Example: `p2sr_preflight`, which prints the pre-run check.

1. Put the work in a function of the feature: `PreflightScreen::print( )`.
2. Add the command with `game( ).add_command( name, help, function )` in the class's `first_frame( )`, here in
   `src/features/run/preflight_screen.cpp`. What still belongs to a part has its commands in
   `add_commands( )` of that part.
3. Use it from a game script, as `tests/game/preflight.cfg` does.

One that only tests need is called `p2sr_test_…` and goes into `tests/in_game/`, a file for each area: a class that adds
itself there, as `TestCommands` does (`test_commands.cpp`), and adds its commands after a check of
`client( ).test_mode( )`. Nothing in `src/` may call it: players' builds are linked without it.

Commands are for development and tests. Whatever a player needs must also have a button, a setting
or a key bind.

### A fix

Example: `xinput_throttle`, which stops the game from looking for missing controllers every frame.

1. The class, in the folder of its kind: `src/fixes/fps/xinput_throttle.h` and
   `src/fixes/fps/xinput_throttle.cpp`. Its constructor has its row and says that it goes in at the first
   frame. `install( )` finds the place in the game and hooks it, or calls `fail( )` with the reason. Nothing else has
   to know it.
2. The place in the game: `XInputGetState` in `src/source_sdk/inputsystem/input_system.h`, with the
   signature for each system ([style.md](style.md), "The game's functions in one place"), and a note on
   how it was found, here in `docs/re/fixes.md`.
3. What fixes share is in `src/fixes/fixes.h`: the game's modules and interfaces, and its console, where a fix finds
   variables and adds commands of its own. A fix that uses it says `needs< Fixes >( )`.
4. Tests: `tests/test_fps_fixes.cpp`. Whether it is fair in a run is recorded in `docs/verification.md`.

### A screen

Example: the pre-run check.

1. The document: `src/ui/screens/preflight/preflight.rml`. Build it from the components in
   `src/ui/theme/`; `src/ui/theme/README.md` lists them.
2. The logic without any UI, so it can be tested: `src/features/run/preflight.cpp`.
3. The screen class: `src/features/run/preflight_screen.h` and `src/features/run/preflight_screen.cpp`, derived from
   `Screen< PreflightScreen >` (`src/features/menus/screen.h`). Its name is the document's and the model's.
   `bind_values( )` names what the document uses, `prepare( )` fills it as it opens, and `frame( )` runs while it is
   open. The badge, the HUD editor and closing all screens reach it from there.
4. What it asks of the client: in the same file, which calls the other classes directly. No list and no other file has
   to know the screen, except the one with the button or the key that opens it.
5. The preview: a sample in `tools/ui_sandbox/`. This one is in `tools/ui_sandbox/sample_pause.cpp`,
   as the check opens over the pause menu.
6. Tests: `tests/test_preflight.cpp`.

## When something breaks

**First, `p2sr_status`** in the console. It prints the version and mode, every feature with its value
and state, what the main parts are doing, and at the end `issues:`, the reason for everything that
couldn't start. A feature that fails to install stays off and says so there; it doesn't stop the
game. The texts come from the `require( ok, "reason" )` calls, so searching the code for one leads to
the line that failed.

**Then the logs**, in `logs` of the user data folder (`p2sr_status` prints where that is):

| File | What is in it |
|---|---|
| `p2sr.log` | the start: boot program, core, everything before the console exists; then why the engine left a map, in its own words |
| `p2sr.previous.log` | the same from the run before, for a crash |
| `ui.log` | whether the hook on the picture found the graphics device |
| `portal2_d3d9.log`, on Linux `portal2_linux_d3d9.log` | DXVK's own log: its version, the GPU and what it refused |
| `test.log` | the result of a scripted game test |

Messages while playing go to the console. *Client details* (Settings > General > Console > Advanced)
adds more of them. The client writes no crash dumps: Steam keeps them in its `dumps` folder, and Windows
in `%LOCALAPPDATA%\CrashDumps` if its local dumps are switched on (they are off by default).

**Which test covers what:**

- `tests/test_<subject>.cpp` are unit tests without the game, run by `scripts/build.ps1`. A big area has
  several, named after it: `tests/test_timer.cpp` and `tests/test_timer_watch.cpp`. What they share is
  in `<area>_test_support.h`, and what all tests share in `tests/test_support.h`. The client as a whole
  is in `tests/test_client.cpp`, the bridge's parts and signatures in `tests/test_bridge.cpp`. Two programs run them:
  `p2sr_tests`, with the fake game, and `p2sr_bridge_tests`, with the real bridge.
- `python scripts/check_jumps.py` finds what moves in a single frame on any screen or on the HUD.
- `ui_sandbox` shows a screen with sample data. `ui_sandbox --help` lists what it can open. Use it for
  anything about looks, and when a document has an error: it prints RmlUi's warnings, which the game
  sends only to a debugger.
- `tests/game/*.cfg` run in the real game, hidden, with `pwsh scripts/game_test.ps1 -Script <file>`.
  Start with `tests/game/smoke.cfg`; `tests/game/cm_timer.cfg`, `tests/game/restart.cfg`,
  `tests/game/loading.cfg` and `tests/game/pause.cfg` cover what their names say. See
  [testing.md](testing.md). `ScriptedTest` in `tests/in_game/` runs them.
- `pwsh scripts/smoke_player.ps1` starts the build that players get, which can't run those scripts.

| It looks like this | Look here |
|---|---|
| a feature is off or its row is greyed out | `issues:` in `p2sr_status` |
| events stopped after a game update | the bridge's lines in `p2sr_status`, then the class it names in `src/source_sdk/` |
| no UI at all | the last lines of `issues:`, `ui.log`, `src/platform/render_hook.cpp` |
| a value on a screen doesn't change | the `dirty( )` call after the value was set, and its name in the RML |
| a run didn't count | the run badge (click it), `src/features/run/run_mode.cpp` |
| a setting is back at its default | `settings.ini` in the user data folder, `src/data/config_file.cpp` |

## Read on

- [style.md](style.md): how code is written here.
- [contracts.md](contracts.md): the shared headers and what each function promises.
- [plan.md](plan.md): what is being built and why.
- [practice.md](practice.md), [recorded_partner.md](recorded_partner.md), [viewsnaps.md](viewsnaps.md),
  [triggers.md](triggers.md) and [speedrun_com.md](speedrun_com.md): how the bigger features work.
- [performance.md](performance.md), [verification.md](verification.md), [modding.md](modding.md) and
  [re/](re/README.md): performance, the speedrun rules, mods and reverse engineering.

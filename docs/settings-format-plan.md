# Settings on disk: plan

Status: plan only (maintainer request, 2026-12-18). Nothing here is implemented yet; the
tasks at the end become issues once the maintainer agrees.

## 1. What we have today (origin/main, bc835f27)

Everything a player sets, plus most of what the client remembers, goes into one file,
`<user data>/config.ini` (`%APPDATA%\P2SR Client` on Windows, `$XDG_DATA_HOME/p2sr-client` on
Linux, `os/user_data.h`). `Config` (`core/config.h`, `data/config.cpp`, `data/config_file.cpp`)
keeps every registered setting; features register theirs as they install (55 `add` calls in
~40 files). Unknown lines (a mod not loaded) are kept and written back. A real file from a
player's folder (read-only look, 2026-12-18) is 290 lines.

Problems, by how much they hurt a reader of the file:

1. **Three kinds of data in one flat list.** Of the 290 lines, about 90 are settings a player
   has a row for, about 40 are state the client remembers (`menu.last_chamber`,
   `cm.board_tab`, `coop.starred_friends`, `leaderboards.steam_id`, `livesplit_import.*`,
   `practice.*`, `viewsnaps.saved`) and about 70 are leftovers kept only to migrate older
   values: `hud_<id>_visible/_anchor/_x/_y` for 13 elements (`hud/hud_layout.h:47-52`),
   `hud_inputs_hold`, 13 `*_key` settings (`settings_model.cpp:79-82`), `settings.only_in`
   (`feature_settings.h:88-91`). The rest is HUD layouts.
2. **Order is registration order** (`config.cpp:259-266`), so related values are scattered:
   `feature_viewsnaps` is 60 lines from the `viewsnap_*` rows, `hud.cm.timer` sits between
   `fullgame_start` and `hud_timer_visible`. The Settings screen's pages and sections
   (`settings_layout.cpp:16-47`) are not reflected at all.
3. **Every value is written, defaults included** (`config.cpp:259`). The file is long, the
   player can't see what they changed, and a better default in a later release never reaches
   a player who never touched the row: the old default is frozen in their file.
4. **Structured data packed into strings.** `custom_actions.list` is a JSON array inside an
   escaped string (`custom_actions.h:123`); `settings.by_place` is a private mini-language
   (`row_places.h:62-68`, `"feature_no_weapon_sway=coop:1"`); `hud.<mode>.<element>` is a
   positional string (`"1 bottom 0 -0.10416669 splits=0 sum_of_best=0 gold_flash=0"`,
   `hud.cpp:368`); `viewsnaps.picks` (viewsnaps branch) carries `\n` inside a value.
5. **"Hidden" is a naming convention.** A `.` in the name hides a value from the Settings list
   (`settings_model.cpp:91`), plus a growing exclusion list in the same line. `game_options.*`
   and `audio.*` have dots but are player choices; nothing marks state as state.
6. **Unhelpful text.** Toggles are `0`/`1`, choices are quoted like free text, and nothing says
   what a line is although every setting carries a label and a description.
7. **One bad line resets everything.** A malformed line makes the whole file "corrupt"
   (`config_file.cpp:206-209`); `Config::load` moves it aside and starts from defaults
   (`config.cpp:311-319`). For a file people are told they may edit, that is harsh.
8. **Saving is everyone's job.** `save()` is called from about 40 places in 27 files, each
   deciding when. It is coalesced on the worker, but nothing guarantees it's never on a hot
   path, and a feature that forgets to call it loses the change.
9. **The write is not durable.** `write_file` (`util/files.cpp:79-99`) writes a `.tmp`,
   flushes the stream (to the OS, not the disk) and renames. A power cut after the rename can
   leave an empty file on some file systems.
10. **Loose files in the folder root.** `update_check.json` and `update_releases.json` are a
    cache; `restart.json` and `instant_savestates_ran` are one-shot marks; they sit next to
    the settings file.

What is fine and stays: one setting per name, names in `[A-Za-z0-9_.-]`, the version line, a
newer file left alone (`config_parse_t::newer`), unknown lines kept for mods not loaded, the
worker write, user data folder only.

## 2. Decisions

- **Names don't change.** A setting's name is its id in demo stamps
  (`demos/setting_stamps.cpp:75`), share codes, SAR import tables and `p2sr_*` commands.
  Sections in the file are headings for the reader; the reader looks names up globally, so a
  row moving to another page never breaks a file.
- **Two INI files for flat values, JSON only for real structure.** INI is what a player
  expects to open in Notepad; JSON is already what trigger sets, routes and manifests use.
  - `settings.ini`: every value a player chooses in a menu. Grouped by Settings page, then
    section, in the Settings screen's order.
  - `state.ini`: what the client remembers for the player (last chamber, tabs, starred
    friends, imports done). Grouped by the name's prefix. No comments; nobody needs to edit it.
  - `custom_actions.json`, `hud_layouts.json`: lists and per-mode layouts, pretty-printed.
- **Defaults are omitted.** Only values that differ from the default are written. The file
  then says exactly what the player changed, stays short (a typical file is 20-50 lines), and
  a better default in a new release reaches everyone who didn't choose otherwise. Cost: a
  player who chose the old default by hand follows a changed default; a release that changes
  a default says so in `CHANGELOG.md`.
- **Every written line has a comment** from its label and description, with the default and
  the allowed values, regenerated on each write. The header says the file is rewritten, so
  the player's own comments don't survive.
- **Plain value words.** Toggles `on`/`off` (`0`/`1`/`true`/`false` still read); choices bare
  (`boost`); text always double-quoted with today's escapes; numbers as today.
- **Values by place sit beside the value.** `name @ <place> = value` lines follow the setting's
  own line, in the list's order. A place is the condition words of `row_conditions.h`
  (`single_player`, `coop`, `blue`, `orange`, `cm`, `fullgame`, `practice`) and map files,
  space-separated. This replaces `settings.by_place`.
- **State is marked, not named.** `setting_info_t` gets an appended `m_store` field
  (`settings` by default, or `state`); the Settings list uses it instead of the `.` rule.
- **Bad lines are skipped, not fatal.** A line that doesn't parse is skipped and named (file,
  line, why) in the log and `p2sr_status`; the other values load. If any line was skipped, a
  copy of the file is kept as `settings.ini.bad-<unix time>` before the next save rewrites it.
  A whole-file failure (unreadable bytes, no version) keeps today's move-aside.
- **Config saves itself.** Setters mark the file dirty; the Client calls `save()` at fixed
  points: its once-a-second housekeeping tick (only when dirty), a screen closing, a map load
  and shutdown. `save()` with nothing changed does nothing. Features stop calling it.

## 3. The files

### `settings.ini` (example: the file above, converted)

```ini
# P2SR Client settings, version 3.
# Only settings you changed are listed; anything not here uses its default.
# Change them in the game's Settings menu. If you edit this file, close the
# game first: the client rewrites it, comments included.
version = 3

[video]
# Field of view. The game's field of view, kept by the client. Default: 90 (75 to 120).
game_options.fov = 105
# Render scale. Draws the world at a fraction of the window size. Default: 1 (0.5 to 1).
game_options.render_scale = 0.75
# Frame cap. Highest frame rate the game runs at. Default: 300 (30 to 999).
game_options.fps_max = 999
# NVIDIA Reflex. Lowers input latency on NVIDIA cards. Default: off (off, on, boost).
video_reflex = boost

[audio]
# Menu sounds volume. How loud the menus' clicks and moves are. Default: 1 (0 to 1).
audio.menu_sounds_volume = 0.8

[timer]
# --- Fullgame ---
# Chapter splits for Betsrighter. Default: off.
fullgame_chapter_betsrighter = on

[practice]
# Practice timescale. The game's speed while the timescale tool is on. Default: 0.25 (0.1 to 1).
practice_timescale = 0.5

[hud]
# --- Crosshair ---
# Crosshair picture. A picture from the crosshairs folder; empty for the drawn one. Default: "".
crosshair_picture = "ql_2"
# Colour. The drawn crosshair's colour. Default: "#FFFFFF".
crosshair_colour = "#FF7F00"

[performance]
# Remove weapon sway. Keeps the portal gun still while you move. Default: on.
feature_no_weapon_sway = off
feature_no_weapon_sway @ coop = on
# Shadow depth rate. How often shadow depth is redrawn, per second. Default: 60 (30 to 300).
feature_shadow_depth_fps = 120

[demos]
# Demos to keep. Oldest automatic demos past this count are deleted. Default: 50 (0 to 1000).
demos_keep = 100
# Leaderboard address. Default: "https://board.portal2.sr".
leaderboards.base_url = "https://preview.portal2.sr"

[general]
# --- Updates ---
# Pre-releases. Offer test versions too. Default: off.
update_prereleases = on

[session]
# Viewsnaps. Snap the view to set angles with your binds. Default: off.
feature_viewsnaps = on
# Crazy Box route. Default: easy (easy, hard).
viewsnap_crazy_box = easy

[mod.livesplit]
# Connect to LiveSplit. Default: on.
livesplit_enabled = on
```

(Labels, descriptions and defaults above are illustrative; the writer takes them from each
`setting_info_t`.)

Section names are the Settings page ids from `layout_pages` (`settings_layout.h`); the
`--- Section ---` comment lines are the page's sections, in `layout_sections` order. A mod's
settings go under `[mod.<id>]`, after the client's pages. Lines for settings that aren't
registered this session (a mod not loaded) are written back in the section they were read
from, unchanged.

### `state.ini`

```ini
# P2SR Client state: what the menus remember. Rewritten by the client.
version = 1

[cm]
board_tab = 1
browsed_chamber = "sp_a3_crazy_box"

[coop]
starred_friends = "76561198000000001, 76561198000000002"

[leaderboards]
steam_id = "76561198000000000"
imported = "76561198000000000"

[menu]
last_chamber = "sp_a3_crazy_box"

[practice]
last_map = "mp_coop_laser_crusher"
with_partner = on
```

The section is the name up to its first `.`, the key the rest (`cm.board_tab` is `board_tab`
under `[cm]`); a name without a dot goes under `[client]`. Defaults are omitted here too.

### `custom_actions.json` and `hud_layouts.json`

```json
{
  "version": 1,
  "actions": [
    { "id": 1, "name": "azoom", "mode": "hold", "only_in": "",
      "steps": [ { "kind": "option", "row": "cl_fov", "value": "45" },
                 { "kind": "option", "row": "sensitivity", "value": "0.38" } ] }
  ]
}
```

```json
{
  "version": 1,
  "layouts": {
    "fullgame": {
      "name": "",
      "elements": {
        "fullgame": { "shown": true, "anchor": "top_left", "x": 0.025, "y": 0.044 }
      }
    }
  }
}
```

`hud_layouts.json` lists, per mode, only elements that differ from the default layout, with
only the fields that differ; `hud_name.<mode>` becomes the mode's `"name"`.

### What stays where it is

- Trigger sets (`triggers/`), viewsnap routes (`*.viewsnaps.json`, viewsnaps branch), ghosts,
  crosshair pictures, demos, `mods/`, `mod_data/`, `modpacks/`, `logs/`: per-item files the
  player shares or replaces; each already has its own versioned format.
- `history.db`: the run store (`data/store.h`), its own schema and migrations.
- `restart.json`, `instant_savestates_ran`: one-shot marks read at the next start.
- `console_history.txt`: a plain list, fine as is.
- Game binds stay in the game's own config; the client never writes them to a file.

`update_check.json` and `update_releases.json` move into `cache/` (they are a cache).

## 4. Versioning

- `settings.ini` starts at `version = 3` (the format's third version after `config.ini`'s 1
  and 2), `state.ini` and the JSON files at 1. Each reader accepts its own version and older;
  a newer file is read but never written (today's `newer` rule), so running an older build
  can't wipe a newer file.
- A format change bumps the version and adds a step to the reader in the same PR; old steps
  are kept until a release notes them gone.
- Retired settings stay in `retired_settings` (`config.cpp:31-34`): their lines are dropped on
  read.

## 5. Migration (automatic, once, with a backup)

1. `Config::load` reads `settings.ini` and `state.ini` when `settings.ini` exists. Otherwise
   it reads `config.ini` (version 1 or 2, today's parser) and treats every line as "from the
   old file". Values are applied as settings register, as today.
2. Each feature that owns a moved value converts it on install, the way viewsnap routes moved
   to files in #1306: when its new file is missing and the old setting holds something, it
   writes the file and resets the old setting.
   - custom actions: `custom_actions.list` to `custom_actions.json`;
   - HUD: `hud.<mode>.<element>` and `hud_name.<mode>` to `hud_layouts.json`; the
     single-layout `hud_<id>_*` and `hud_inputs_hold` values are dropped (every file written
     since #336 already has the per-mode values; an older one still goes through the existing
     move first);
   - values by place: `settings.by_place` and `settings.only_in` to `@` lines.
3. The first save after that writes `settings.ini` and `state.ini`. Only once both are
   written does the worker move `config.ini` to `backups/config-v2.ini` (a second migration
   numbers it `-2`). If the game stops before, the next start migrates again from the
   untouched `config.ini`.
4. The 13 old `*_key` settings and the HUD's single-layout settings stop being registered once
   their moves are done, so they leave the files (a value only ever lands in `state.ini`
   while it isn't the default).

## 6. Write safety

- One writer per file, the existing worker; `save()` formats on the game thread from a
  housekeeping point, never from the frame path, and hands the text over.
- `write_file` becomes durable: write `<name>.tmp`, flush it to disk (`FlushFileBuffers` /
  `fsync`, through a new `os::sync_file`), then rename over the old file (on Linux also sync
  the folder). A leftover `.tmp` is deleted at load.
- `settings.ini` and `state.ini` are written as separate files; nothing needs both to change
  together.
- Settings never change per frame. A value written from a hot path (e.g. a stand-in value)
  only marks dirty; `set_override` stays unsaved.

## 7. Tests (headless, `tests/test_config.cpp` and the owners' test files)

- Format round trip: every type, escapes, `@` lines in order, unknown lines kept in their
  section, comments regenerated, defaults omitted, a reset value disappears.
- Grouping: page and section order follow `settings_layout`, mods after the client, state by
  prefix.
- Reading: `on/off/true/false/0/1`; a bad line skipped and reported, the rest kept, the
  `.bad-` copy made once; a newer version never written; BOM and CRLF.
- Migration: a fixture `config.ini` v1 (profiles) and v2 (the converted example above) give
  the expected `settings.ini`, `state.ini`, `custom_actions.json`, `hud_layouts.json`, and
  `backups/config-v2.ini`; a second start changes nothing; a crash before the first save
  (simulated by not running the worker) migrates again.
- Save policy: `save()` with nothing changed writes nothing; setters never write on their own.
- Durable write: `os::sync_file` on both OSes; a `.tmp` left behind is removed.

## 8. Contract changes (one `contract` issue, first)

`core/config.h` and its section in `docs/contracts.md`:

- `setting_info_t`: append `setting_store_t m_store{ setting_store_t::settings }` (`settings`,
  `state`). Appended with a default, so existing initializers compile unchanged.
- `Config`: values by place as first-class data, so the file can write them beside the value:
  `std::size_t variant_count( id )`, `bool variant( id, index, const char*& place, double& value
  / const char*& text )`, `bool set_variants( id, const setting_variant_t* list, count )`. The
  place is opaque text to `Config` (`[a-z0-9_ ]`, validated), interpreted by
  `features/settings/row_places`.
- `Config`: `set_file_order( order_fn_t fn, void* context )`, where the function gives a
  setting's section heading and rank; `features/settings` installs it from `settings_layout`,
  so `data/` never learns the pages.
- Wording: `save()` writes only when something changed and is the Client's to call; file names
  and format described as above.

`sdk/p2sr_mod.h` does not change: mods still add settings by name and never see the file.

## 9. Tasks, in order

Scopes don't overlap within a step; steps run in order.

1. **Contract: settings file v3 in `core/config.h`** (label `contract`). Scope:
   `src/core/config.h`, `docs/contracts.md`. The three additions above, no behaviour.
2. In parallel, after 1:
   - **2a. Config writes `settings.ini` and `state.ini`.** Scope: `src/data/config.cpp`,
     `src/data/config_file.*`, `tests/test_config.cpp`, `tests/fixtures/config/`. Format,
     grouping hook, defaults omitted, comments, `@` lines, per-line tolerance, reading
     `config.ini` v1/v2, the backup move, `save()` no-op when clean.
   - **2b. Durable writes and a JSON writer.** Scope: `src/util/files.*`, `src/util/json.*`,
     `src/os/` (new `sync_file` both OSes), `tests/test_os.cpp`, `tests/test_data.cpp`.
     `json::writer_t` (pretty, ordered) so 4b/4c don't hand-roll JSON; `triggers` may adopt
     it in a later code-health pass.
3. **Mark state and wire the file order.** Scope: `src/features/settings/settings_layout.*`,
   `settings_model.cpp` (replace the `.` rule with `m_store`), and the registration lines of
   the state values in `features/menu`, `cm`, `practice_screen`, `coop_lobby`, `boards`,
   `livesplit_import`, `modpacks`, `fullgame_screen`. Mechanical. Ship 2a and 3 in the same
   release; don't tag between them.
4. In parallel, after 3:
   - **4a. Values by place as `@` lines.** Scope: `src/features/settings/feature_settings.*`,
     `row_places.*`, `place_editor.*`, `tests/test_settings.cpp`. Migrate `settings.by_place`
     and `settings.only_in`, then drop both settings.
   - **4b. Custom actions in `custom_actions.json`.** Scope: `src/features/custom_actions/`,
     `tests/test_custom_actions.cpp`.
   - **4c. HUD layouts in `hud_layouts.json`.** Scope: `src/features/hud/`,
     `tests/test_hud.cpp`. Drop the single-layout and `hud_inputs_hold` settings.
   - **4d. Retire the old key settings.** Scope: `src/features/game_options/old_keys.*`,
     `tests/test_game_options.cpp`. Stop registering them after their move.
   - **4e. Caches into `cache/`.** Scope: `src/features/update_check/`. Move the two update
     files, reading the old place once.
5. **The Client owns saving.** Scope: `src/core/client*.cpp` and every feature file's
   `save()` call (about 40 lines in 27 files), nothing else in them. Housekeeping-tick and
   event save points; remove the feature calls. Last, alone, since it touches many folders.
6. **Viewsnaps follow-up** (on the `viewsnaps` branch or after it merges): mark
   `viewsnaps.saved` and `viewsnaps.picks` as state (`[viewsnaps]` in `state.ini`); picks
   stay one text value there.

Each PR updates `docs/plan.md` section 2's list of user data files when it moves one. Players
never need these files (hard rule), so no wiki page changes.

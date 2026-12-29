# Writing mods

P2SR Client ships what every speedrunner needs. Anything else, like a personal stat tracker, a
different HUD look or a community tool, can be a **mod**: you write it, you distribute it, and the
client loads it from the player's mods folder. Mods are never merged into the client.

This guide covers both kinds of mod, the versioning promise and what mods mean for run legality.
The API itself is documented in its header, [`sdk/p2sr_mod.h`](../sdk/p2sr_mod.h); every function
and field there says what it does, who owns the memory and which thread may call it. The manifest
format is [`sdk/mod.schema.json`](../sdk/mod.schema.json).

## Two kinds of mod

| | Content mod | Native mod |
|---|---|---|
| What it is | A folder of RML, RCSS, fonts and images, plus `mod.json` | The same, plus a `.dll` (Windows) or `.so` (Linux) built against `sdk/p2sr_mod.h` |
| Can do | Themes, HUD layouts, new HUD elements and screens bound to data the client already publishes | Everything a content mod can, plus its own logic: listen to game events, read the game state, add console commands, cvars and settings, keep data, publish values for its documents |
| Risk to the player | None: it's data | It runs inside the game like any native plugin |
| Run legality | The run shows as unverified unless its files are approved; times still count | No attempt counts while it is loaded, unless verifiers approve it |

Start with a content mod if you can. Reach for a native mod only when you need logic the client
doesn't have.

Neither kind can hook the game, scan for signatures or call engine interfaces through the API.
If your idea needs the game to do something new, ask for an event or a value in an issue: the
client stays the one owner of every hook, which is what keeps runs verifiable and mods working
across game updates.

## Where mods live

```
<user data>/
  mods/
    <mod id>/          the mod folder: mod.json and everything it ships
  mod_data/
    <mod id>/          created by the client; a native mod's writable folder
```

`<user data>` is the client's user data folder, never the Portal 2 install. A mod is a folder; to
install one, put its folder in `mods/`. The **Mods & modpacks** page in Settings lists every mod with its
version, author, kind and state (loaded, off in Run mode, off, or the error that stopped it), and
has a switch for each. Mods load once, when the game starts, so a switch applies at the next
start; the page says so. `p2sr_status` lists the same states in the console.

The client ships its own **first-party** mods (the LiveSplit bridge) in a `mods/` folder next to
its binaries. They load first, the same way, each with its own switch, and the Mods & modpacks page marks
them **Built in**: they come and go with the client, so the page never offers to delete them.
Their writable folder is still `<user data>/mod_data/<mod id>/`. A mod in `<user data>/mods/`
with the id of a first-party mod isn't loaded; the Mods & modpacks page shows it with the reason.

On Linux the client is by default installed into the user data folder, so both `mods/` folders are
one. It is read once, as the player's: all mods in it load in name order, and a copy of a
first-party mod put there replaces the client's own.

A native mod counts as first-party by what it is, not where it sits (#979). The build writes the
id and SHA-256 of every first-party library it makes (`cmake/first_party_mods.cmake`) and compiles
that list into the client, so a development build's list holds its own libraries. At start the
loader hashes each native mod's library once, before it is switched on or loaded: only a library
whose hash is on the list for its id is first-party. Any other native mod, including a changed
copy of a first-party one or a library dropped into the client's own `mods/` folder, is
unverified: the Mods & modpacks page labels it **Unverified** and the Run-mode badge reads
"Run · unverified mods". The loader also lists each loaded native mod's id and hash
(`ModLoader::native_mods`) for the demo stamp.

A content mod is checked the same way, wherever it sits (#1758). As it loads, the client reads
every file in its folder once and hashes them: BLAKE3 of one line per file in path order,
`<path> <the file's BLAKE3>\n`, `mod.json` included. Only an id and hash on the client's approved
list (`src/mods/approved_content_mods.cpp`) leave a run verified. A changed file, one more file, or
a file that can't be read makes it another mod. It still loads and looks the same, labelled
**Unverified**. The UI then shows those same bytes, not the folder's, so a file changed while the
game runs shows at the next start. A mod with more than 64 MB of files isn't hashed, so it can't be
approved.

Launch with `-p2sr_safe` to start with every mod disabled; their switches stay as they are.

## The manifest

Every mod has a `mod.json` at the root of its folder. The folder name must equal `id`.

```json
{
  "$schema": "https://github.com/aIIison/client/raw/main/sdk/mod.schema.json",
  "id": "jump_counter",
  "name": "Jump counter",
  "version": "1.0.0",
  "author": "you",
  "description": "Counts your jumps in each attempt and in total.",
  "license": "MIT",
  "api_version": "1.0",
  "platforms": ["windows", "linux"],
  "run_status": "allowed",
  "native": {
    "windows": "bin/jump_counter.dll",
    "linux": "bin/libjump_counter.so"
  },
  "hud_elements": [
    { "id": "jumps", "document": "hud/jumps.rml", "label": "Jump counter", "x": 0.02, "y": 0.4 }
  ]
}
```

| Field | Required | Meaning |
|---|---|---|
| `id` | yes | 2 to 32 characters, `a-z`, `0-9` and `_`, starting with a letter. Prefixes your commands, cvars and settings and names your data model. The client's own data model and screen names are reserved and refused (for example `hud`, `menu`, `cm`, `settings`, `mods`, `main_menu`, `fullgame`, `game_options`, and every client HUD element's id, such as `timer` or `speed`), and so is a screen whose `<id>_<name>` equals one of them (a mod `main` with a screen `menu`) |
| `name`, `author` | yes | Shown on the Mods & modpacks page |
| `version` | yes | Your mod's version, `major.minor.patch` |
| `api_version` | yes | The mod API version you built against, `major.minor`. Content mods use the version whose documentation they followed |
| `platforms` | yes | `windows`, `linux` or both |
| `run_status` | yes | `allowed` or `practice_only`; see [Run legality](#run-legality) |
| `native` | native mods | The library per OS, relative to the mod folder. Every platform listed needs one |
| `screens` | no | Full-window screens: `id`, `document`, `title` |
| `hud_elements` | no | HUD elements: `id`, `document`, `label`, default `x` and `y` (fractions of the screen) |
| `stylesheets` | no | RCSS files applied after the client's theme to every client document, for themes |
| `fonts` | no | `.ttf` files your documents use by the family name stored in the font |
| `description`, `license`, `homepage` | no | Shown on the Mods & modpacks page |

Paths are relative to the mod folder, use `/`, and can't leave the folder. A listed stylesheet
or font that isn't there keeps the mod from loading, with the reason on the Mods & modpacks page.

## A content mod

A content mod is documents and styles, written against the client's design system
([`src/ui/theme/README.md`](../src/ui/theme/README.md)): the same tokens, components and
templates the client's own screens use. Two common shapes:

**A theme.** List one or more stylesheets; they load after the client's theme, so a rule with the
same selector wins. They apply to every client screen and HUD element while the mod is loaded,
and switching the mod off on the Mods & modpacks page takes them away at the next start.

```json
{
  "id": "orange_accent",
  "name": "Orange accent",
  "version": "1.0.0",
  "author": "you",
  "api_version": "1.0",
  "platforms": ["windows", "linux"],
  "run_status": "allowed",
  "stylesheets": ["accent.rcss"]
}
```

```css
/* accent.rcss: make the selected menu item and primary buttons orange. */
.menu-item.selected { background-color: #FF9A4D1F; border-color: #FF9A4D59; }
.menu-item.selected .menu-icon { background-color: #FF9A4D; }
.button.primary { background-color: #FF9A4D; border-color: #FF9A4D; }
```

**A HUD layout or element.** Add `hud_elements`, each an RML document using the HUD template.
Its documents bind to the data models the client publishes (for example the timer's), which the
features that own them document as they land; a content mod can't create new data.

The player moves every element, a mod's included, in the HUD layout editor (Settings > HUD & crosshair >
Edit layout, the pause menu, or `p2sr_hud_edit`). The `x` and `y` you declare are the element's
default top-left corner, and it shows in every HUD layout (challenge mode, fullgame, practice) by
default; once moved or hidden, its place in each layout is saved in that layout's setting
(`hud.<layout>.<id>`) as an anchor (a corner, an edge or the centre) plus an offset, so it stays
put at any resolution. The editor measures what the document draws from its corner, so
keep the content there and sized to fit: the HUD template does this; a document without it
gives its body `display: flex; flex-direction: column; align-items: flex-start;`.

```html
<rml>
<head>
	<link type="text/template" href="/p2sr/theme/hud.rml"/>
</head>
<body template="p2sr-hud">
	<div class="hud-title">My panel</div>
</body>
</rml>
```

A mod's documents reach the client's theme through the fixed path `/p2sr/theme/`:
`/p2sr/theme/screen.rml` and `/p2sr/theme/hud.rml` (the templates), `/p2sr/theme/theme.rcss`,
`/p2sr/theme/components.rcss`, `/p2sr/theme/icons/` and `/p2sr/theme/fonts/`. Every other path
in a document is relative to the document, inside the mod folder. Keep in
mind the RmlUi differences listed in the theme README: text directly inside a flex container is
dropped, `rgba()` takes alpha as 0-255, images are TGA and fonts TrueType.

## A native mod

A native mod is a 32-bit library that exports one function, `p2sr_mod_init`. The client calls it
once after loading the library, passing a table of functions (`p2sr_api_t`) and the mod's own
record (`p2sr_mod_t`). The mod registers what it provides and keeps the table pointer.

### Walkthrough: a jump counter

The mod counts jumps in the current attempt and in total, shows them in a HUD element, adds a
setting to hide it and a command to reset the total.

The source is shown here as a walkthrough; the repo doesn't ship it. The shipped examples are in `examples/mods/`:

```c
#include "p2sr_mod.h"

#include <stdio.h>
#include <stdlib.h>

static const p2sr_api_t* g_api;
static p2sr_mod_t*       g_mod;
static p2sr_value_t      g_attempt_value;
static p2sr_value_t      g_total_value;
static p2sr_setting_t    g_show_setting;
static int32_t           g_attempt;
static int32_t           g_total;
static uint32_t          g_previous_buttons;

static void P2SR_CALL on_frame( void* context, p2sr_event_t event, const void* payload ) {
	const p2sr_frame_event_t*  frame  = (const p2sr_frame_event_t*)payload;
	const p2sr_player_state_t* player = &frame->m_state->m_player;
	const uint32_t             pressed = player->m_buttons & ~g_previous_buttons;
	(void)context;
	(void)event;

	g_previous_buttons = player->m_buttons;
	if( ( pressed & P2SR_BUTTON_JUMP ) && player->m_grounded ) {
		++g_attempt;
		++g_total;
		// setting a value is cheap and never allocates; the UI redraws once per frame.
		g_api->set_value_integer( g_mod, g_attempt_value, g_attempt );
		g_api->set_value_integer( g_mod, g_total_value, g_total );
	}
}

static void P2SR_CALL on_restart( void* context, p2sr_event_t event, const void* payload ) {
	(void)context;
	(void)event;
	(void)payload;
	g_attempt = 0;
	g_api->set_value_integer( g_mod, g_attempt_value, 0 );
}

static void P2SR_CALL on_setting( void* context, uint32_t setting ) {
	(void)context;
	if( setting == g_show_setting )
		g_api->set_hud_element_visible( g_mod, "jumps", g_api->setting_toggle( g_mod, g_show_setting ) );
}

static void P2SR_CALL reset_command( void* context, int32_t count, const char* const* arguments ) {
	(void)context;
	(void)count;
	(void)arguments;
	g_total = 0;
	g_api->set_value_integer( g_mod, g_total_value, 0 );
	g_api->log( g_mod, P2SR_LOG_INFO, "total reset" );
}

static void P2SR_CALL on_shutdown( p2sr_mod_t* mod ) {
	char text[ 16 ];
	snprintf( text, sizeof( text ), "%d", (int)g_total );
	// queued; the game doesn't wait on disk.
	g_api->store_set( mod, "total", text );
}

P2SR_MOD_EXPORT p2sr_bool_t P2SR_CALL p2sr_mod_init( const p2sr_api_t* api, p2sr_mod_t* mod ) {
	p2sr_setting_info_t setting = { 0 };
	p2sr_command_info_t command = { 0 };
	char                saved[ 16 ];

	if( !P2SR_API_COMPATIBLE( api->m_version, P2SR_API_VERSION ) )
		return P2SR_FALSE;

	g_api              = api;
	g_mod              = mod;
	mod->m_api_version = P2SR_API_VERSION;
	mod->m_shutdown    = on_shutdown;

	if( api->store_get( mod, "total", saved, sizeof( saved ) ) >= 0 )
		g_total = atoi( saved );

	// {{ jump_counter.attempt }} and {{ jump_counter.total }} in the document.
	g_attempt_value = api->add_value( mod, "attempt", P2SR_VALUE_INTEGER, 0 );
	g_total_value   = api->add_value( mod, "total", P2SR_VALUE_INTEGER, 0 );
	api->set_value_integer( mod, g_total_value, g_total );

	setting.m_size        = sizeof( setting );
	setting.m_name        = "show";  // registered as jump_counter_show
	setting.m_label       = "Show jump counter";
	setting.m_description = "Shows how many times you jumped this attempt and in total.";
	setting.m_type        = P2SR_SETTING_TOGGLE;
	setting.m_default     = 1;
	g_show_setting        = api->add_setting( mod, &setting );

	command.m_size     = sizeof( command );
	command.m_name     = "reset";  // registered as jump_counter_reset
	command.m_help     = "Resets the total jump count.";
	command.m_callback = reset_command;

	if( g_show_setting == P2SR_INVALID_SETTING || !api->add_command( mod, &command ) )
		return P2SR_FALSE;

	api->add_setting_listener( mod, on_setting, NULL );
	api->add_listener( mod, P2SR_EVENT_FRAME, on_frame, NULL );
	api->add_listener( mod, P2SR_EVENT_RESTART, on_restart, NULL );
	return P2SR_TRUE;
}
```

The HUD element was declared in `mod.json` above, so the client loads it with the mod; a native
mod can also register elements and screens at runtime with `add_hud_element` and `add_screen`.
The declared elements are added after `p2sr_mod_init` returns, so the values you add there are
bound before the document loads. An element you add yourself inside `p2sr_mod_init` must come
after the `add_value` calls its document binds, or it shows the raw `{{ }}` text.
`hud/jumps.rml`:

```html
<rml>
<head>
	<link type="text/template" href="/p2sr/theme/hud.rml"/>
</head>
<body template="p2sr-hud" data-model="jump_counter">
	<div class="row spread"><span class="text-3">Jumps</span><span class="mono strong">{{ attempt }}</span></div>
	<div class="row spread"><span class="text-3">Total</span><span class="mono strong">{{ total }}</span></div>
</body>
</rml>
```

### Building

The SDK (`sdk/`, or a release's `p2sr-sdk-<mod API version>.zip`) comes with a CMake helper,
[`sdk/p2sr_mod.cmake`](../sdk/p2sr_mod.cmake). One call builds the library with the right
flags and lays out the mod folder next to it, ready to copy into `<user data>/mods/`:

```cmake
cmake_minimum_required(VERSION 3.24)
project(jump_counter C)
include(path/to/sdk/p2sr_mod.cmake)

p2sr_add_mod(jump_counter
  MANIFEST mod.json                 # the id and the library path for each OS come from here
  SOURCES src/jump_counter.c        # leave SOURCES out for a content mod
  FILES hud/jumps.rml LICENSE       # copied into the folder, relative to mod.json
)
```

```powershell
# Windows: the folder is build/Release/mods/jump_counter
cmake -S . -B build -A Win32
cmake --build build --config Release
```

```sh
# Linux: the folder is build/mods/jump_counter
cmake -S . -B build
cmake --build build
```

What the helper does for you:

- **32-bit.** Portal 2 is a 32-bit game. On Linux the helper adds `-m32` when the compiler
  targets 64-bit (install your distribution's multilib package); on Windows it stops with a
  message unless you configure with `-A Win32`.
- **Only the entry point is exported.** Symbols are hidden by default; `P2SR_MOD_EXPORT` exports
  `p2sr_mod_init`.
- **No runtime to install.** MSVC links its runtime statically; on Linux `libgcc` and, for C++
  sources, `libstdc++` are linked statically, because the game ships its own runtime libraries.
- **The folder.** `mod.json` and `FILES` are copied on every build, and the library goes where
  `mod.json`'s `native` entry for this OS says. The target's `P2SR_MOD_FOLDER` property names
  the folder, for scripts that install or zip it.

The two examples in the SDK build this way: [`examples/mods/hud_theme`](../examples/mods/hud_theme)
is a content mod (a large timer bound to the HUD's own values) and
[`examples/mods/hud_value`](../examples/mods/hud_value) a native one (it publishes the attempt's
top speed for its HUD element). They are MIT-licensed like the SDK, so start from either.

Any compiler that targets the game's platform works without the helper too, because the boundary
is plain C: MSVC, Clang or MinGW on Windows, GCC or Clang on Linux. A mod in C++ is fine; only
the entry point and the callbacks need C linkage and `P2SR_CALL`.

### Rules for native mods

- **Game thread.** The client calls you on the game's main thread, and you call the table from it.
  `log` is the one function any thread may call.
- **The frame event is the per-frame path.** The whole game waits for it: no allocation, no disk,
  no waiting on locks or the network, no string formatting that isn't shown.
- **Copy what you keep.** Event payloads and their strings are borrowed for the call.
- **Nothing to clean up at the client's side.** When your mod unloads, the client removes every
  listener, command, cvar, setting, document and value you added. `m_shutdown` is for your own
  resources.
- **Fail closed.** Return `P2SR_FALSE` from `p2sr_mod_init` after logging why if something you
  need is missing; the client reports it on the Mods & modpacks page and carries on without you.
- **Use your folders.** `m_folder` is where your files are (treat it as read-only), `m_data_folder`
  is yours to write. Never write into the game install.

### Demo data

A native mod can put its own data into every demo the game records, in the speedrun moderators'
**Plugin Demo Data** format (API 1.2, #1018; the format: docs/verification.md). The client writes
and signs the demo; your mod only adds messages under its own name:

```c
static void P2SR_CALL on_demo_start( void* context ) {
    // a new demo file started: write the state a verifier needs to read the rest.
    api->write_demo_data( mod, "start", 5 );
}

// in p2sr_mod_init:
api->register_demo_data( mod, "MyMod", 1 );          // the name verifiers see, your format version
api->set_demo_data_callback( mod, on_demo_start, NULL );
```

- **One name.** 1 to 16 printable ASCII characters, unique, not `SAR` or `P2SR`. A name stays
  with your library until the client closes; it appears in every demo's loaded-plugin record
  with your library's file name and BLAKE3 hash.
- **Write while recording.** `write_demo_data` returns `P2SR_FALSE` when no demo is recording,
  when Run mode keeps your mod off, or past `P2SR_DEMO_DATA_MAX` bytes. A demo that changes
  level is a new file: your callback runs again at each file's start, so don't count on state
  you wrote in an earlier one.
- **Bump the version byte** when you change what your messages mean, so tools that read your
  data can tell old demos from new.
- Never write your own signature or anything under another name: the client signs the whole file
  as it closes, and any byte changed after that fails the signature.

## Versioning

The API version is `major.minor`, `P2SR_API_VERSION_MAJOR` and `P2SR_API_VERSION_MINOR` in the
header. The promise:

- **Within a major version nothing breaks.** Functions are only added at the end of `p2sr_api_t`,
  fields only at the end of their struct, constants only with new values. Nothing is removed,
  reordered, renamed or changed in meaning.
- **A mod built for `1.2` loads on every `1.x` client from `1.2` on.** It is refused, with the
  reason on the Mods & modpacks page, by a `1.0` or `1.1` client (too old) and by a `2.x` client (another
  major).
- **Structs carry their size.** Every growable struct starts with `m_size`. Set it to
  `sizeof( the struct )` in anything you pass in; check `P2SR_HAS_FIELD` before reading a field
  of a client struct that is newer than the minor you build against.
- **A new major version is rare and announced**, with a migration note in this guide.

What each minor version added:

| Version | Added |
|---|---|
| 1.0 | The first API |
| 1.1 | The client's own timers for challenge mode and fullgame: `TIMER_START`, `TIMER_SPLIT` (trigger splits flagged), `TIMER_RESET` and `TIMER_FINISH` events, `timer_ticks` (the live time, loads excluded) and `set_status` (a line next to the mod on the Mods & modpacks page and in `p2sr_status`) (#169) |
| 1.2 | Demo data: `register_demo_data`, `write_demo_data`, `set_demo_data_callback`, `demo_recording` and `P2SR_DEMO_DATA_MAX` (#1018, below) |

`p2sr_setting_info_t::m_per_profile` is ignored: the client has no setting profiles any more, so
every setting keeps one value in every game mode (#337). The field stays so the struct keeps its
layout; leave it zero.

The mod's own `version` is yours: bump it however you like.

## Run legality

Runs have to be verifiable, so the client tells the player, and verifiers, what is loaded:

- **A content mod** can't change gameplay, but it can hide or restyle what the player and a verifier
  see. Unless its files are on the approved list (see [Where mods live](#where-mods-live)), the badge
  reads "Run · unverified mods" from the start and after a switch from Practice. It is never blocked
  or unloaded, and times still count. The log's `loaded` line gives the hash an entry needs; every
  release of your mod needs a new one.
- **A native mod** can run any code, so while one is loaded the badge reads "Run · unverified mods"
  and no attempt counts, unless it is one of the client's first-party mods, checked by the hash of
  its library (see [Where mods live](#where-mods-live)), or on the list of mods verifiers have
  approved (to be set up by the verifiers later).
- **`practice_only` mods** get no events or commands in Run mode, and come back in Practice mode. A
  native one stays loaded, so attempts still don't count until it is switched off in Settings >
  Mods & modpacks and the game has started again. Declare `practice_only` if your mod changes
  anything a run is timed on, or helps the player in a way a leaderboard wouldn't accept.
- The run status you declare is a claim. Verifiers decide what counts for a leaderboard.

## Distributing

A mod is a folder, or a zip of one. Host it wherever you like and tell players to put the folder
in `<user data>/mods/`. Include `mod.json`, your documents and assets, the library for every
platform you list, and your license. The client has no mod index; that may come later.

The SDK in `sdk/` is MIT-licensed, and the client grants an additional permission so mods may
use any license; see [licensing-mods.md](licensing-mods.md).

# Code style

This file decides how code looks here. The naming and formatting come from **p2boost**;
[Readable code](#readable-code) and the [cross-platform rules](#cross-platform) win wherever its habits
differ. When this file doesn't cover a case, match `src/features/challenge_mode/cm_screen_client.cpp`.

`pwsh scripts/format.ps1` lays the code out (clang-format, config in `.clang-format`). With `-Check` it
changes nothing and fails, as CI does, on:
- a layout clang-format would change;
- what `scripts/check_style.py` finds (needs Python): a function over 100 lines, a file over 1000 (a test
  file 1500), a comment over three lines, an issue number in a comment, a lambda with several steps, a
  `?:` inside another, a function named `is_…` or `has_…`, our old name for an engine type, a forced inline,
  an `inline` that `constexpr` makes needless, a header's `constexpr` constant without `inline`, braces around one
  statement, a guard clause without a blank line after it, standard headers out of order, a `std::numeric_limits` call
  without parentheses, `NULL`, `dynamic_cast` and `typeid`, a value of the engine's outside `src/source_sdk/` (one
  that is declared there already, or one whose comment names the SDK's header), and anything else there that describes
  the game: a declaration of its functions or variables, a signature, or a `method_pointer_t`.

It needs clang-format 19.1.5 exactly, the one Visual Studio 2022 brings; anywhere else,
`pip install clang-format==19.1.5`. Reviewers check everything else in this file.

---

## Formatting (`.clang-format`)

- **Tabs** for indentation, width 4. Spaces for alignment after the indent.
- **No line limit.** clang-format keeps the line breaks it finds, so you choose them ("Line breaks" below, under
  Readable code). Break after `&&`, `||`, `=` and commas: a break before one of them is joined. A list with braced
  entries goes on one line, or one entry per line.
- **A comma after the last entry** puts each entry of a list on a line of its own.
- **Attached braces,** with `else` on its own line. `public:` / `private:` sit flush with the `class` line.
- **Namespace bodies are indented**, with no `// namespace x` closing comments.
- **Pointers and references bind left:** `char* p`, `const T& x`.
- **Spaces inside `( )`, `< >` and `[ ]`, including empty ones:** `f( x )`, `f( )`, `std::vector< int >`, `a[ i ]`, `[ this ]`.
- **No space before `(`:** `if( x )`, `for( ;; )`, `switch( v )`, `catch( ... )`.
- **No space before a braced init list:** `m_x{ }`, `Address{ p }`; empty braces are `{ }`.
- **Never single-line** ifs, loops, blocks or enums.
- **Aligned** consecutive declarations, assignments, macros and bitfields. A blank line ends the alignment: leave one
  next to a much wider declaration, and before a condition of several lines whose first line would move on its own.
- **Templates break:** `template < typename t >` goes on its own line.
- Two spaces before a trailing comment. Includes are never re-sorted.

### Habits clang-format doesn't enforce
- **No braces around a single-statement `if` / `for` / `else` body**, including `else if` chains.
  Use braces only for bodies with more than one statement.
- Leave a blank line after a guard clause, and usually one before the final `return`.
- Never single-line functions. A getter takes three lines.
- A short constructor initializer list stays on the constructor's line. A longer one goes on a continuation line that
  starts with `    : `.
- Write an empty body as `{` and then `}` on the next line, never `{}`.
- Parenthesize `std::numeric_limits` calls: `( std::numeric_limits< int >::max )( )`.

```cpp
namespace p2sr {
	// tracks split times for one challenge mode attempt and compares them to the PB.
	class SplitTimer {
	public:
		~SplitTimer( );
		SplitTimer( )                              = default;
		SplitTimer( const SplitTimer& )            = delete;
		SplitTimer& operator=( const SplitTimer& ) = delete;

		bool install( const portal2_modules_t& modules, Events* events );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

	private:
		static SplitTimer* m_instance;

		bool             m_installed{ };
		std::atomic_bool m_enabled{ true };
	};
}
```

---

## Readable code

Code is written for the person who reads it next. It should read almost like English, be easy on
the eyes and never look cramped. This is the default for every new line, in `src/`, `tests/`,
`tools/` and `examples/` alike.

```cpp
// plays the faster PB: the one on the boards or the local one.
bool CmScreen::watch_pb( const char* map ) {
	boards::Boards& boards = get< boards::Boards >( );

	// one download at a time.
	if( boards.downloading( ) ) {
		notice( "Another demo is still downloading" );
		return true;
	}

	// is there a local PB?
	demo_t             local{ };
	const bool         has_local   = get< demos::Demos >( ).local_pb( map, local );
	const std::int32_t local_ticks = has_local ? local.m_ticks : no_time;

	// play the boards' PB: they only answer when theirs is faster.
	if( boards.on( ) && boards.watch_own( map, local_ticks ) ) {
		notice( "Getting your PB's demo from the boards" );
		return true;
	}

	// play the local one.
	return has_local && get< boards::ChamberWatch >( ).play_local_pb( map );
}
```

- **Small steps with air between them.** A function is a list of steps: get what you need, check it,
  do it, return. A blank line separates every step, follows every guard clause, and comes before the
  last `return`. About a quarter of a file is blank lines, never two in a row.
- **A short comment above each step** of a function that has several: one line, lowercase, plain
  words, ending with a period. It says what the step does or asks its question
  (`// does this list have any rows?`), so a reader can follow the function by its comments alone.
  A one-step function needs none inside. When something has to be explained at length, that goes to
  `docs/` or to the member it is about; a comment never grows past three lines. A list of formats or
  states is laid out as a table between `// clang-format off` and `on`, which has no limit.
- **Leave early.** Handle what can't go on first and return, or `continue` in a loop. At most three
  levels of nesting.
- **One thing per line.** A condition with four or more parts is split into checks of their own or
  named (`const bool boards_on = ...`). No `?:` inside another, and no call in a call in a call: name
  the result in the middle.
- **`else` starts its own line.** When its branch has a comment, a blank line and the comment come
  before the `else`.
- **Names say what happens:** `play_from_browser`, `has_local`; never `ok`, `res` or `cb`. A long path
  used more than twice gets a named reference.
- **No lambdas, except one short statement** such as a sort order. A command, an event handler or a
  button's action is a named member function, bound with `member_callback< ... >` or one of the short names in
  "Callbacks" below. A callback never starts by casting its context back.
- **Structs are filled by name,** one field per line, in groups. No rows of unnamed values, except the
  tables of signatures and data. Seven or more parameters become a struct.
- **Classes read from the outside in:** what it does first, then its data. Members stand in groups, each
  under a one-line comment, with types and names aligned.
- **Functions** aim at 40 lines and stay under 100; tables are exempt. Don't cut one only to meet the
  number: a piece that needs six parameters was not a step.
- **A file holds one subject** and says it in its first comment, in one sentence. It is ordered like a
  story: set-up first, then what that calls, in the order it is called, with `// -- name --` between
  subjects. Past 800 lines, look for the second subject.
- **Line breaks** are for the reader. A declaration or a call stays on one line while it reads well there. When it
  doesn't, break it between its parts, with parts of the same kind below each other: the Windows and Linux signature,
  the rows of a table, the conditions of a check. A name never stands alone on a line, away from its type. A data table
  that needs its columns goes between `// clang-format off` and `on`.
- **No issue or PR numbers** in comments: git knows them. A link to `docs/re/...` is fine.

---

## Files and layout

- `snake_case.h` / `.cpp`. Never `.hpp`.
- `#pragma once` in every header. No include guards.
- Each area folder under `src/` (`core`, `engine`, `features`, ...) is an include directory, so a header is included by its path from its area folder: `#include "hook.h"` for `src/util/memory/hook.h`, `#include "vstdlib/cvar.h"` for `src/source_sdk/vstdlib/cvar.h`. Never include from `src/`: `#include "memory/hook.h"` is wrong. A topic folder below an area is part of the path:
  `#include "run/timer.h"` for `src/features/run/timer.h`.
- `util/` holds the general helpers (text, files, hashes, JSON, the memory helpers in `util/memory/`) and depends only on `os/` and the standard library, never on `core/`, `engine/` or a feature. A helper that is not about the client goes there, not into `core/` or a feature folder.
- **Include order** (manual, with a blank line between groups):
  1. in a `.cpp`, its own header first;
  2. project headers (bare quoted names);
  3. `<Windows.h>` and other platform headers (`<d3d9.h>`, `<wrl/client.h>`);
  4. standard headers in `<cstdint>` style, alphabetical.
- **Header-only:** small primitives and ABI wrappers (memory, interfaces, tables).
  **Split `.h`/`.cpp`:** every feature. Trivial accessors stay inline as three-line bodies.
- **Put testable logic in free functions declared in the feature's header**, so tests can call
  them without the game. Example: `margin_ticks( ... )`, `format_time( ... )`.
- When a class is split across files, comment the private section with the file that implements it:
  `// hud_editor_client.cpp`.
- No file headers and no license headers. A file starts with `#pragma once` or `#include`.

---

## Naming

| Kind | Convention | Example |
|---|---|---|
| Root namespace | `p2sr` | `namespace p2sr { }` |
| Sub-namespaces | snake_case, nested C++17 syntax | `p2sr::sdk`, `p2sr::game`, `p2sr::pattern` |
| File-local code | anonymous namespace inside `p2sr` | |
| Classes that own hooks or state | PascalCase | `Client`, `Timer`, `DemoRecorder`, `UiBackend`, `VmtHook` |
| Plain data, ABI layouts, enums, results | snake_case + `_t` | `attempt_t`, `split_t`, `feature_info_t`, `write_result_t` |
| Type aliases | `_t`; function pointers `_fn_t` | `tick_t`, `present_fn_t`, `listener_fn_t` |
| Source SDK mirror types | Valve's names and PascalCase methods, for the engine's own types; generic maths types (`vec3_t`, `vector_t`, `view_matrix_t`) keep ours | `sdk::IVEngineClient`, `ConVar`, `GetLevelName( )` |
| Hooks of a game function | the SDK's name for the callback, `m_` before it for the `Hook`; an unknown one gets a descriptive name in our style | `IsInPVS`, `m_IsInPVS` |
| Methods and free functions | snake_case | `install`, `remove`, `set_enabled`, `find_unique` |
| Bool functions | no `is_` / `has_` prefix | `installed( )`, `enabled( )`, `running( )` |
| Setters | `set_x` | `set_mode`, `set_enabled` |
| Console command handlers | `<name>_command` | `status_command`, `restart_command` |
| Members (also statics and struct fields) | `m_` + snake_case | `m_attempts`, `static Client* m_instance;` |
| Game-owned fields (typed in `src/source_sdk/`) | the SDK's spelling; a plain name where the SDK has no prefix | `m_vecOrigin`, `m_fFlags`, `tickcount` |
| Globals | `g_` + snake_case | `g_client` |
| Constants | snake_case `constexpr`, no `k` prefix, no caps | `max_splits`, `default_interval_per_tick` |
| Enums | `enum class`, snake_case values | `run_mode_t::practice` |
| Template parameters | snake_case `_t` | `template < typename function_t >` |
| Macros | avoid them; build defines are `P2SR_` upper snake | `P2SR_VERSION` |
| Console commands and cvars | `p2sr_` + snake_case | `p2sr_status`, `p2sr_restart` |
| Declarations of the game's functions and globals | the SDK's name, in the class it belongs to; a descriptive one where the SDK has none, with a comment that says so | `CBaseEntity::AcceptInput`, `CPortalMPGameRules::StartRun` |
| Parameters and locals | full words, no Hungarian notation, no abbreviations | `old_protection`, `engine_client` |

---

## Patterns

### What adds itself
Everything the client does is a class in a file of its own, and no other file has to name it. A new feature, fix, HUD
element or screen is that file and its test:

```cpp
class ButtonStick : public Feature< ButtonStick > { ... };

ButtonStick::ButtonStick( ) : Feature{ "button_stick", "a floor button you were on for one tick ..." } {
	practice_only( );
}

void ButtonStick::install( ) {
	listen< &ButtonStick::on_tick >( );
}
```

- **The constructor says what it is:** its name, its row in Settings, its default, its run rule and what it needs. It does
  nothing else.
- **`install( )` starts it:** it listens, finds its place in the game, and calls `fail( "why" )` when it can't work.
  `first_frame( )` comes once the game's console is there: a command of its own goes in there.
- **The order comes from `needs< X >( )`** (X first, and this one off when X is) and `after< X >( )` (X first, both hear the
  same event). Never rely on an order that isn't said there: a test mixes it.
- **Off costs nothing:** what `listen` names hears nothing while the feature is off.
- **`report( )` says what it is really doing**, for the demos (`src/core/report.h`): a word and the values that change
  what it does, where its row's value and state don't already say it. It is asked once a tick while a demo records, so it
  only reads members, and it names the same states whatever happens. It never names a key as text, a path, an address, a
  Steam ID or a text of the player's.
- It reaches the rest of the client with `events( )`, `config( )`, `store( )`, `ui( )`, `game( )` and `get< X >( )`, and
  calls the real functions: `game( ).run_command( line )`. Nothing is handed to it for a test's sake: a test puts the class
  in a `TestClient`, whose game is a fake one ("Tests" below). `src/frontend/demo_from_map.cpp` is the example.
- What it says in `p2sr_status` is its `status( )`. A problem that leaves it working goes to `client( ).require( )`.
- **The old way:** many classes still have a second `install( const sources_t& )` that takes what they use as pointers, and
  an `x_client.cpp` whose `install( )` fills them (`listen< >( )` comes after it). No new class gets one, and
  [#2496](https://github.com/aIIison/client/issues/2496) changes the others over, folder by folder. Until then,
  match the class you are in.
- **A HUD element's document** reads the element's values by the names its constructor gives them, and its options as
  `option_<id>`.
- The bases are `Feature` (`src/core/feature.h`), `HudElement` (`src/features/hud/hud_element.h`) and `Screen`
  (`src/features/menus/screen.h`), all on `Component` (`src/core/component.h`).
- What has no row derives from `SelfAdding< X, Component >` and gives its stage (`stage_t`), which only says roughly when:
  most orders are `needs` and `after`.
- `remove( )` can be called twice, and the destructor calls it where something would stay behind.

### Callbacks
- A callback is for what calls back: a listener, a command, a worker that is done. To ask the game or another class
  something, call it.
- It is a plain function pointer with a `void*` context, which is the `Client`. A sources table binds one in a line:
  `component_callback< &X::method >`, `engine_callback< &EngineBridge::method >` or `member_callback< &Client::method >`
  (`client_callbacks.h`). One with logic of its own is a member function too.

### Shared constants
- A constant that means the same in two places is defined once, in the lowest header both can use:
  maths in `util/maths.h` (`pi`, `radians_per_degree`), ticks in `util/ticks.h`, an engine value beside its
  type in `src/source_sdk/`, the player's sizes in `src/engine/player_size.h`. Two constants that only happen to have
  the same value stay apart.
- No bare number that needs explaining: give it a name, or a comment where it is used once.

### Shared helpers
Use these instead of writing the steps out; `src/features/menus/menu_screen.cpp` shows both.
- **Binding a screen's model:** `model_binder_t` (`ui_bind.h`), one line per value, list and event.
  It takes the type and size from the member, and `m_bound` says at the end whether all of it worked.
  `also( )` adds the result of something that binds itself, or of a text buffer reached through a
  pointer (`ui.bind_text`).
  ```cpp
  model_binder_t bind{ ui, m_model, this };  // this: the events' context
  bind.value( "focus", m_focus );
  bind.list( "recent", recent_fields, m_view.m_recent.data( ), m_view.m_recent_count );
  bind.also( m_badge.bind( ui, m_model ) );
  ```
- **A setting that may exist already:** `m_start = find_or_add( config, info );` (`find_or_add.h`).
  A place that treats "found" differently from "added" keeps its own code.
- **Listing a folder:** a file's name comes from `path_text( )` (`util/folders.h`), not from `u8string( )`, which throws
  on Windows for a name that isn't text. Step with `increment( error )`: a range-for throws when a step fails.

### Hooks and memory
- A function of the game is replaced with a `Hook` (`util/memory/typed_hook.h`, below), bytes in the middle of one with a
  `BytePatch` or a `CallSitePatch` (`util/memory/hook.h`). Both are non-copyable and verified on write. "A later owner
  wins": never overwrite bytes that changed after we installed.
- Hook callbacks are `static` member functions, written as plain functions. They reach their object through
  `static T* m_instance`, which is set before install and cleared on remove only when `m_instance == this`.
- Chain to the original with `original( )`.
- **Signatures** are IDA-style strings, declared with the game's function (below). A scan must match
  **exactly once**. Nothing hard-codes an address.
- **Instruction bytes** the client writes or compares have names (`util/memory/opcodes.h`): `x86::call_rel32`, not
  `0xe8`. Only signatures, and copies of the game's code in tests, are plain bytes.
- `Address` propagates null, so chains don't need a check at every step.
- **Features never scan or hook directly.** That belongs to `engine/` or `platform/`. A feature
  asks for an event or a getter.
- **Game objects** in engine, fixes and frontend code are read the way features read them: typed fields and named methods, never `at< T >( offset )` or a literal offset. Each offset is pinned with a `static_assert` where its struct is declared, in `src/source_sdk/`.

### The game's functions in one place
What the game has is declared once, in `src/source_sdk/`, in the file of its class, with the values of both systems. That
is everything: classes, slots, fields, containers, and also Direct3D's methods (`d3d9/`), Vulkan's types (`vulkan/`) and
the places a patch changes. Flags, enums and constants keep the SDK's names: `FCVAR_CHEAT`, `FL_ONGROUND`.

An offset that differs between the systems stands in the function that reads it, not in a constant beside it:

```cpp
// the first of its held_button_bits_t.
std::uint8_t* held_button_bits( ) noexcept {
	return &field< std::uint8_t >( os::linux_build ? 0x9a0 : 0x99c );
}
```

```cpp
class CPlayer {
public:
	// found by its signature. the bytes before | are the ones a hook moves.
	static inline Method< bool( CPlayer* player, int slot ) > Holds{
	    server,
	    "55 8B EC 51 53 | 8B 5D 08",
	    "55 57 56 53 31 DB | 83 EC 0C",
	};
};

// virtual functions, by their slots. nothing goes before the union.
class IPanel : public Interface {
public:
	using VirtualDtor::Virtual;

	union {
		Virtual< void( bool visible ), 14 > SetVisible;
		Virtual< bool( ), 15 >              Visible;
	};
};
static_assert( sizeof( IPanel ) == 1, "nothing may stand before a Virtual" );
```

Where the systems differ, the first value is Windows' and the second Linux's: signatures, slots and exported names. A
value that holds on both is written once. For a system without the function, `nullptr` stands in place of its
signature or name, `windows_only` or `linux_only` in place of its slot: `Virtual< void( ), linux_only, 21 >`.

A virtual destructor above them moves every virtual function one slot further on Linux. Such a class says
`using VirtualDtor::Virtual;` right before its union, and only Windows' slots are written.

Each declaration is wide, with its type and name on one line. A signature is one string. Two of them go one per line,
Windows above Linux, with a comma after the last one.

Each kind has a name of its own:

| In the SDK | What it is |
|---|---|
| `Method< bool( CPlayer* player, int slot ) >` | a member function, by its signature; the object is its first argument |
| `Function< bool( int slot ) >` | a function that belongs to no class, by its signature |
| `Global< CInput* >` | a variable, by a signature of code that uses it |
| `ExportedMethod`, `Export`, `ExportedGlobal` | the same three, by the name a module exports them under |
| `WinApi< void*( std::uint32_t index ) >` | an exported function that is called as Windows' own are |
| `VMT< CEngine > vmt{ engine, "CEngine" }` | the VMT of a class whose objects can't be reached, by the class's name or by signatures |

A function that another one calls is found through the mark around the call: `GetPlayer{ Draw.mark( 1 ) }`.

Brackets are around what a signature leads to: `[E8 ? ? ? ?]` is the function that call goes to, `[? ? ? ?]` the
address stored there. What else a feature reads out of the code gets a number, and the comment says what each is:

```cpp
// 1 is the offset of the sad horn flag in the node.
const auto touch    = &sdk::CChallengeModeEndNode::Touch;
const int  sad_horn = touch.mark( 1 ).value< std::int32_t >( );

// 1 is the server's entity list.
const auto create   = &sdk::CBasePlayer::CreateViewModel;
const auto entities = create.mark( 1 ).lead( ).as< const CBaseEntityList* const* >( );
```

All of them are called like any function, on every thread. A call of one that isn't found does nothing and returns an
empty value. The first call looks for the function, and the ones after it know where it is. `&` gives where it is.

**Nobody outside `src/source_sdk/` keeps a pointer to one**, or code bytes or an offset of its own. An install asks once
whether what it needs is there, and the code calls the function by its name:

```cpp
if( !&sdk::CShadowMgr::RemoveAllElements )
	return false;

sdk::CShadowMgr::RemoveAllElements( &buckets.m_elements );
```

It has to ask before a hook changes the bytes that the function is found by. Only a struct that a test fills with
functions of its own has pointers, as `decltype( &sdk::ISteamUGC::SendQueryUGCRequest )`.

A `Hook` takes `&` of a function and a plain function. The two are named as the SDK names the game's function:

```cpp
static bool Holds( CPlayer* player, int slot );
static inline Hook< bool( CPlayer* player, int slot ) > m_Holds;

m_Holds.install< &Holds >( &sdk::CPlayer::Holds );              // false when it isn't found
m_Visible.install< &Visible >( &panel->Visible, module );       // or when the slot isn't in that module
m_Holds.original( player, slot );                               // the game's own, or an earlier hook
```

A function that belongs to no class is replaced with a `FunctionHook`, and a pointer that the game keeps to one of
Windows' with a `WinApiHook`.

The other places a hook can go (`src/util/memory/typed_hook.h`):

| `install…` | Hooks |
|---|---|
| `_on_top` | a slot that another hook of ours has already |
| `_with_caller` | a slot, and the callback also gets where the game called it from |
| `_in_table` | a function that was found by its signature, in the one slot that holds it |
| `_in_object` | a slot of a table that we made as a copy of its class's |
| `_at_call` | one call of a function, by the mark around it: its other calls stay as they are |

A signature that fits nowhere or twice gives null, and so does `&`. Look a function up once, at install: `&` goes
through the whole module each time. A place in the middle of a function, where a patch changes a few bytes or takes over
one call, is a plain `Signature` in the function's class.

What a slot, a signature or a call leads to isn't compared once more to be sure that it is the right function. An address
that is read out of the code only has to lie in the right module.

A signature is as short as it can be: the fewest bytes, five or more, that fit in exactly one place at every address the
module can be loaded at. Longer ones are only for code whose bytes also show that an offset is right.
`python scripts/shorten_signatures.py --write` cuts them.

### Interfaces
- Each interface is a `final` class deriving `sdk::Interface`, with
  `static constexpr const char* version` and its methods in a union of `Virtual`s (above).
- Fetch interfaces once at startup through `InterfaceFactory`, and hand features non-owning pointers.

### Console
- A class adds its commands in `first_frame( )`, one `add_command( name, help, function )` each; many of them get an
  `x_commands.cpp`. A handler longer than a few lines is a named function.
  One that only tests need goes into `tests/in_game/`, after a `test_mode( )` check.
- Parse arguments strictly and reject bad input rather than coercing it.
- All output goes through `console_print( "[p2sr] ...\n" )`:
  lowercase after the tag, printf-style formatting, ending in `\n`. Text from other threads is
  queued, and the main thread prints it at the start of its next frame.
- A player sees only errors, a feature that went off and why, and the answer to a command they
  ran (`p2sr_status` and the `p2sr_*` commands). Status chatter, per-event traces and debug
  detail go through `console_detail( ... )` (or `console_detail_line` as a print callback),
  which prints only while Settings > General > Client details is on and formats nothing
  while it is off. A caller that formats a detail line itself checks `console_details( )` first.
  A game test that reads such lines turns the row on with `+p2sr_hold console_details`.

### Errors and types
- Report errors through `bool` returns and fail closed. No `assert`. Use `static_assert` for ABI
  sizes and table sizes. Exceptions only inside a file that also catches them.
- `noexcept` on accessors and low-level functions.
- **Use:** `std::vector`, `std::array`, `std::string`, atomics, `std::mutex` with
  `const std::lock_guard lock{ m };`, `std::unique_ptr` (rarely), and
  `ComPtr< T >` (WRL `ComPtr`) for COM.
- **Avoid:** `std::shared_ptr`, `std::function`, `std::optional`, iostreams,
  RTTI, `NULL`, C-style casts. `std::string_view` only to compare or cut text that outlives it, never as a member.
- Callbacks are plain function pointers with a `void* context`: `member_callback` first
  (`util/callback.h`), never a lambda with logic in it.
- Use brace initialization everywhere (`DWORD old_protection{ };`, `return { };`).
  `const` locals by default, and `auto` in moderation (cast results, lambdas, iterators).
- **`inline`** lets a header define something that many files include. It isn't there for speed.
  - A function defined in a header outside a class is `inline`. One inside its class, a `constexpr` one and a
    template need no word.
  - A constant in a header is `inline constexpr`. In a class it is `static constexpr`, and any other static member
    with a value is `static inline`.
  - Nothing is force-inlined: the compiler decides.
  - `__noinline` only where the code would be wrong without it, with a comment that says why.

---

## Comments
- Only `//` comments. No `/* */`, no Doxygen, no TODO/FIXME (open an issue instead).
- One short line above each step (Readable code, above). Say why where the code can't: an engine fact,
  an order that matters, a case that looks wrong but isn't. Mostly lowercase, ending with a period.
- Reverse-engineering notes can include the disassembly that justifies a patch.

---

## Tests
- No framework. `bool test_xxx( )` functions in an anonymous namespace return `false` at the
  first failed check. `tests/test_main.cpp` runs a `test_t` table.
- One file per subject (`tests/test_timer_watch.cpp`, `tests/test_hud_editor.cpp`, …), each ending with
  `const add_tests_t add{ tests };`, which adds its table to the run. A file that nears 1000 lines is split
  by subject; what the parts share goes into `<area>_test_support.h`.
- Code that only runs in a game test is in `tests/in_game/`, never in `src/` ([map.md](map.md#a-console-command)). It is in
  the core only with `P2SR_IN_GAME_TESTS`, and needs no `#ifdef`: its files are compiled in or they aren't.
- A test that writes files does it in a `TempFolder` (`tests/test_support.h`), so two runs never share one.
- Tests link the client's static library and never need the game: `tests/fake_game/fake_game.cpp` has every function of
  `EngineBridge`, in place of the real ones.
- **To test a class, put it in a client** (`tests/fake_game/test_client.h`):
  ```cpp
  TestClient client;
  FakeGame&  game = client.game( );
  game.enter( "sp_a1_intro3" );
  game.m_cvar = fake_cvar_t::start( );  // fake_cvars.h

  if( !client.start< DemoFromMap >( ) )
  	return false;

  client.frame( );  // the first one is also its first_frame( )
  playdemo.m_fnCommandCallback( fake_command_t{ "playdemo", "a" }.command( ) );

  return game.m_commands == std::vector< std::string >{ "disconnect" };
  ```
  What else the class asks for with `get< X >( )` is the real one: bring it into its state with its own functions, the
  store, the config or an event.
- **The fake game answers only what a test has needed.** For one more answer, give `FakeGame` a field in the block of its
  area and let the function in `fake_game.cpp` read it. Without a field it says that no game is there.
- **Nothing in `src/` is there only for a test:** no getter, no stand-in, no switch. It goes to `tests/`. Only the workers
  keep their `set_transport( )` and `set_clock( )`, as the real server and the real clock are no part of a test.
- What needs the real bridge, in a process without the game, is in `tests/bridge/` (`p2sr_bridge_tests`).
- Cover patch primitives, pattern shapes, ABI `sizeof` contracts, and every pure algorithm a
  feature exports (timer math, split deltas, store queries, demo header parsing).

---

## Cross-platform
P2SR Client targets 32-bit Windows (MSVC) and 32-bit Linux (Clang or GCC, `-m32`). The rules:

- **One OS layer.** All OS-specific code lives in `src/os/`, with the shared declarations in a
  header and implementations in `<name>_windows.cpp` / `<name>_linux.cpp`. The build picks the
  file; there is no `#ifdef _WIN32` anywhere else. If another area needs something OS-specific,
  it goes into `os/` through an issue. The only other per-OS files are the program entry
  points (`boot/main_<os>.cpp`, `core/library_entry_<os>.cpp`) and, as a documented
  exception, the boot files that run before the client exists: `boot/boot_hooks_windows.cpp` (patches kernelbase) and
  `boot/boot_log_<os>.cpp`, the startup film's player (`splash/<name>_<os>.cpp`), a program of its own, and the
  savestates' `engine/savestates/<name>_<os>.cpp`, which hook the system itself
  with `Hook` and the game's types, which `os/` may not include.
- **Same exception for renderer types.** `<d3d9.h>` comes from the Windows SDK on Windows and
  from DXVK-native's headers (vendored) on Linux, so D3D9-facing code itself has no `#ifdef`.
- **Calling conventions** need no thought outside `util/memory/`: the SDK's types and the hooks have the right one, and
  what the game calls as a free function, such as a console command, is a plain function. Direct3D's methods are
  `__stdcall`.
- **Compiler words** have MSVC's names. What MSVC has is written as it is, and the Linux build defines it. What it
  doesn't have (`__edx`, `__noinline`, `__register_thunk`) is a macro in `os/abi.h`, the one place macros are allowed
  besides build defines. No `P2SR_` macros for these.
- **Virtual calls on game objects** go through the `Virtual`s of the class in `src/source_sdk/`: no per-file `fn_t`
  alias, and no `vfunc` or raw slot at a call site.
- **No MSVC-only constructs outside `os/`.** `__asm`, `__declspec( naked )`, SEH and `#pragma comment` each have a
  per-compiler version in `os/`.
- **Signatures are per OS.** A declaration has both (above), or says that one OS doesn't have it.
- **Paths and text.** Use `/` in code; `os/` converts. Strings are UTF-8 internally; the
  Windows layer converts to and from UTF-16 at the API boundary.
- **Both CIs must pass.** Warnings are errors on MSVC, Clang and GCC alike.

---

## Build and scripts
- CMake 3.24 or newer, C++17, **32-bit only** (a 64-bit configure is a fatal error).
  Presets: `vs2022-x86` (Ninja, Visual Studio 2022's x86 MSVC) and `linux-x86` (Ninja, Clang
  `-m32`). `scripts/build.ps1` sets up the MSVC developer environment the Windows preset needs.
- Windows: `/W4 /WX /permissive- /Zc:__cplusplus /guard:cf`, static CRT, definitions
  `WIN32_LEAN_AND_MEAN NOMINMAX`; the version comes from the generated `p2sr_version.h`.
- Linux: `-Wall -Wextra -Werror -fvisibility=hidden`, `-static-libstdc++ -static-libgcc`
  and a `--version-script` for the preloaded core. Export only the three entry points in
  `src/core/library_entry_linux.cpp` so the game keeps using its own C++ runtime.
- Lowercase CMake commands, 2-space indent, `P2SR_` variables. No file lists: `CMakeLists.txt` finds the files
  (`CONFIGURE_DEPENDS`, so a new one is built without configuring by hand).
- Third-party code is **vendored** in `third_party/` (no FetchContent, vcpkg or submodules), kept
  byte-exact through `.gitattributes`, and listed in `THIRD_PARTY_NOTICES.md`.
- Scripts are PowerShell 7 (`pwsh`), so the same script runs on both OSes. They start with a
  `param( )` block, then `$ErrorActionPreference = 'Stop'` and
  `$repo = Split-Path -Parent $PSScriptRoot`. Check `$LASTEXITCODE` after every native command.
  Use `-LiteralPath`, `Join-Path` (never hard-coded `\`), 4-space indent, camelCase variables.
- Files are UTF-8 without BOM, LF line endings (enforced by `.gitattributes`), with a final newline.

## Mod API (`sdk/`)
The public mod API is the one place we write C, not C++, because mods may use another compiler.
- C99-compatible header that also compiles as C++; `extern "C"` guarded.
- Same naming as the rest of the project, with a `p2sr_` prefix on everything public:
  functions `p2sr_snake_case`, types `p2sr_thing_t`, constants `P2SR_UPPER_SNAKE` (the one
  place upper-case constants are used, because C has no `constexpr`).
- Every struct starts with a `uint32_t m_size` field so it can grow without breaking old mods.
- New functions are appended to the end of the API table, never inserted. Nothing is removed
  within a major version.
- Every function and struct field has a `//` comment saying what it does, who owns memory,
  and which thread may call it. This header is the documentation mod authors read first.

## UI
Every screen shows the same kind of value the same way, and nothing pops. The components and
tokens are in `src/ui/theme/README.md`, and what each screen shows and where is in [design.md](design.md).

**Formats.** C++ formats values through `features/display_format.h` (`p2sr::display`), never
with its own `snprintf`. Feature models fill their bound strings with it; the RML only shows them.
- Times: `display::format_time` (`9.41`, `1:02.37`), and gaps `display::format_gap` (`+0.58`,
  `-0.12`), coloured with `.behind` and `.ahead`.
- A missing value is an em dash (`display::missing_text`), coloured with `.empty`. Never `-`,
  `None`, `N/A` or an empty cell.
- Chamber numbers have two digits: `01`. Ranks have a hash: `#12`. Counts of a whole have
  spaced slashes: `7 / 12` (`display::format_count`). A count and its noun are
  `display::count_text`: `1 split`, `1,204 splits`.
- Numbers and units have a space between them: `45 s`, `12 min`, `1 h 12 min`, `2.4 MB`. A
  percent sign has none: `34%`.
- Whole numbers have a comma every three digits: `18,342` (`display::format_number`).
- When others did something (an update, a comment) is `display::format_when`: relative for a month, then the day alone,
  `2024-03-12`.
- Dates are `2026-11-30 14:05` (UTC). Recent times are relative: `just now`, `2 min ago`,
  `3 h ago`, `yesterday`, `5 days ago`. When the player did something themselves (an import),
  the date is in their local time: `display::format_local_date`.

**Text.** Titles, labels, buttons and settings are sentence case: "Challenge mode", "Personal
best", "Gap to WR". Nothing is set in capitals. Spell a label out
when it has room ("World record", not "WR"); keep short forms for table heads and the HUD. An
empty state is one or two short sentences ending in a period, in `.empty-state`: "No demos yet.
They are recorded while you play and show up here."

**Components.** Use the theme's classes instead of a screen-local copy: `.text-field` (with
`.number` for a short number) for every input, `.empty-state` for empty lists, `.button`,
`.dropdown`, `.toggle`, `.segment`, and the `p2sr-colour-picker` template for every colour.
A screen's own `<style>` only places things (width, margin, gap), it doesn't restyle a component.
Sizes and colours come from the theme's README: a white bar for what is selected, one blue button for the main action, text at
the edges with the picture open between them, and a slight tilt in the menus only.

**Motion.** Anything that appears, disappears, moves or changes colour fades or tweens.
- Durations are 0.12 s (hover, focus, select, show and hide) and 0.2 s (toasts, larger panels),
  always `quadratic-out`. Screens fade in and out the same 0.12 s: a closing screen fades out over
  the one behind it. Pages of one `screen-group` cross over in place (what all of them show in
  the same place, such as Settings' navigation, has `shared-part` and moves in both at once), and a
  page whose rows change with its sub-section has `.page-turn`. A screen whose body has `steps-back-for` with a group's
  name fades out while a page of that group is open over it: the pause menu under Settings, as both show the game
  behind them. A document added as several screens tells them apart by
  its body's `p2sr-screen` attribute, the screen's id (`body[p2sr-screen="..."]`), rather than by a
  data binding all of them share (#941). Only the top open screen takes the pointer: a screen under
  it, a closing screen and the HUD take none, so a click beside a screen can't pull another one in
  front of it without a fade (#758).
- Never show or hide with `data-if`, it can't transition. Bind `data-class-hidden="!shown"` on an
  element with `.reveal` (overlays: fades in and out) or `.swap` (content among other content: it
  fades while the space it takes opens or closes, `ui/fold_motion.h`). `.appear` fades an element
  in when it is created. A `data-if` is fine where it picks the kind of row in a list whose elements
  are reused, or shows what can't change while the document is open.
- A box whose content changes its size (a HUD panel, a card, a row with a note that wraps) has
  `.glide`: it grows or shrinks to the new size (`ui/size_motion.h`).
- C++ that moves a length and later puts it back, or sets it at once in between, uses `LengthMotion`
  (`ui/length_motion.h`), never RmlUi's `Animate`: that one still writes its last value afterwards.
- A part that shows something else as a whole (another chamber, another tab's rows) is a
  `<page-turn data-attr-page="...">`: it fades in again, and what differs in it changes at once
  under that fade.
- `python scripts/check_jumps.py` presses every switch of every screen and names what still moves,
  appears or goes in a single frame, and what is still out of place after fast clicks. Run it after a change to a screen, and add a new screen to its
  list.
- Interactive components carry their own transitions in `components.rcss`; a screen that adds a
  hover or selected state to its own element adds a 0.12 s `quadratic-out` transition with it.
- HUD readouts (timer, splits, inputs, speed) change instantly: they are measurements. Only the
  panel around them glides.
- After the startup film the main menu arrives in its own time: its background in 0.6 s `exponential-out`, each part
  in 0.3 s `quadratic-out`. The film's sound is timed to it.
- Transitions run only while something changes. Never animate forever. What moves other elements
  (`width`, `height`, margins) moves only through `.swap` and `.glide`.

**Sound.** Screens never play sounds themselves (#584): `ui/ui_sounds.h` hears every element with
a `data-event-click` and picks the sound from it. A `.toggle` (or an element holding one) sounds as
a switch; a click action named `back` or `leave`, starting with `cancel` or ending in `close` or
`dismiss` sounds as going back; one ending in `step` (and `speed`, `seek`, `rotate`) as a step;
anything else as a confirm. Name a new screen's actions that way and it sounds right. An element with
the `greyed` class can't act now but still takes the click, to say why: it sounds as something that
can't be done.

**World overlay.** Everything drawn in the game's world (trigger zones and labels, the ghost,
practice markers, debug drawing) goes through `engine/world/world_draw.h` and looks like the menus.
Features never draw their own lines or text.
- Colours are theme tokens (`overlay::accent`, `mint`, `orange`, `gold`, `text` in `core/overlay_shapes.h`): split
  zones mint, portal zones orange, the selected thing accent `#6DBEFF` with a heavier
  edge and a stronger fill. Map triggers a split is tied to are accent,
  every other map trigger Text 4 `#AEB6BC` at 55% without a label.
- Every edge is anti-aliased: lines are quads with a pixel of feather, shapes have a feathered
  border. Weights are in dp and stay the same in pixels at any distance: edges 1.5 dp, focused
  edges 2.25 dp, handles a 4.5 dp disc with a 1.5 dp rim.
- Volumes have soft fills and crisp outlines: faces toward the camera at 0.16 alpha and a little
  lighter, faces away at 0.07, edges at 0.9. Zones fade to half strength between 2500 and 5000
  units.
- Labels are square boxes in the UI's font (Barlow Condensed SemiBold, 15 dp) like the HUD's `.tag.hud` chip: a dot
  of the thing's colour, the text in `text`. They never overlap: nearer ones and the focused one
  are placed first, the rest move up with a thin leader back to their point, and one that would
  go too far isn't shown. They fade out between 2500 and 5000 units. Labels under an open
  panel (the trigger editor's) dim to 30% and those just past its edge partly, so none reads
  as cut off (`WorldDraw::set_label_shade`, #874).
- Nothing pops: a layer fades in and out in 0.12 s, `quadratic-out`. Give shapes that are drawn
  again after an edit a key (`text_key` of the thing's name) so they keep their fade and tween to
  a new colour instead of flashing.
- What a wall hides is drawn dimmed with dashed edges (#408): fills at 0.35 of their strength,
  edges at 0.6 in 5.5 dp dashes every 9 dp (`overlay::hidden_*`, `dash_*`). Shapes are tested a
  little nearer than they are, so a zone's floor isn't hidden by the floor it lies on. Labels
  always show. Where the scene's depth isn't known (Linux for now, split screen, loads) the
  overlay is drawn whole, as before.
- No overlay shown costs nothing: `WorldDraw::frame` is one branch and the UI skips the drawing.

## Performance
- Know what runs per frame. On the frame path: no heap allocation, no locks the game thread can
  wait on, no disk, no string formatting unless the output is visible.
- Disabled means free: a feature that is off costs one relaxed atomic load.
- Prefer fixed-size `std::array` and preallocated buffers over containers that grow.
- PRs labelled `performance` include `scripts/bench.ps1` numbers (before and after), in
  p2boost's format.

---

## Commits
- Subject: a short sentence, usually imperative, sentence case, **no trailing period**, no
  Conventional Commits prefixes. Example: `Find the CM timer when SAR loaded first`.
- Optional scope prefix naming a file or area, only when it helps: `docs: ...`, `cm_timer: ...`.
- Join two related changes with a semicolon.
- Body (for non-trivial changes): prose wrapped at about 72 columns. Explain the problem and its
  cause, then what changed. No bullet lists.
- Releases: exactly `Version X.Y.Z`. Format-only commits: `Apply clang-format`.

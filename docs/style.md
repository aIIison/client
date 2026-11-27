# Code style

P2SR Client follows **p2boost's** style exactly. New code should be indistinguishable from
p2boost's. When this document and p2boost disagree, p2boost wins. When neither covers a case,
match the code around you.

`scripts/format.ps1` (clang-format, config in `.clang-format`) enforces the mechanical rules,
and CI fails on any diff. Everything below the formatting section is convention, and reviewers
enforce it.

---

## Formatting (`.clang-format`)

- **Tabs** for indentation, width 4. Spaces for alignment after the indent.
- **No column limit.** Lines stay as written, and manual breaks are kept.
- **Attached braces.** `public:` / `private:` sit flush with the `class` line.
- **Namespace bodies are indented**, with no `// namespace x` closing comments.
- **Pointers and references bind left:** `char* p`, `const T& x`.
- **Spaces inside `( )`, `< >` and `[ ]`, including empty ones:** `f( x )`, `f( )`, `std::vector< int >`, `a[ i ]`, `[ this ]`.
- **No space before `(`:** `if( x )`, `for( ;; )`, `switch( v )`, `catch( ... )`.
- **No space before a braced init list:** `m_x{ }`, `Address{ p }`; empty braces are `{ }`.
- **Never single-line** functions, ifs, loops, blocks or enums. A getter takes three lines.
- **Aligned** consecutive declarations, assignments, macros and bitfields.
- **Templates break:** `template < typename t >` goes on its own line.
- Two spaces before a trailing comment. Includes are never re-sorted.

### Habits clang-format doesn't enforce
- **No braces around a single-statement `if` / `for` / `else` body**, including `else if` chains.
  Use braces only for bodies with more than one statement.
- Leave a blank line after a guard clause, and usually one before the final `return`.
- Constructor initializer lists go on a continuation line that starts with `    : `.
- Break long parameter lists one per line, with the names aligned.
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

## Files and layout

- `snake_case.h` / `.cpp`. Never `.hpp`.
- `#pragma once` in every header. No include guards.
- Every `src/` subfolder is an include directory: `#include "hook.h"`, not `"memory/hook.h"`.
- **Include order** (manual, with a blank line between groups):
  1. in a `.cpp`, its own header first;
  2. project headers (bare quoted names);
  3. `<Windows.h>` and other platform headers (`<d3d9.h>`, `<wrl/client.h>`);
  4. standard headers in `<cstdint>` style, alphabetical.
- **Header-only:** small primitives and ABI wrappers (memory, interfaces, tables).
  **Split `.h`/`.cpp`:** every feature. Trivial accessors stay inline as three-line bodies.
- **Put testable logic in free functions declared in the feature's header**, so tests can call
  them without the game. Example: `split_delta( ... )`, `format_time( ... )`.
- When a class is split across files, comment the private section with the file that implements it:
  `// client_commands.cpp`.
- No file headers and no license headers. A file starts with `#pragma once` or `#include`.

---

## Naming

| Kind | Convention | Example |
|---|---|---|
| Root namespace | `p2sr` | `namespace p2sr { }` |
| Sub-namespaces | snake_case, nested C++17 syntax | `p2sr::sdk`, `p2sr::game`, `p2sr::pattern` |
| File-local code | anonymous namespace inside `p2sr` | |
| Classes that own hooks or state | PascalCase | `Client`, `CmTimer`, `DemoRecorder`, `UiLayer`, `VmtHook` |
| Plain data, ABI layouts, enums, results | snake_case + `_t` | `attempt_t`, `split_t`, `feature_info_t`, `write_result_t` |
| Type aliases | `_t`; function pointers `_fn_t` | `tick_t`, `present_fn_t`, `listener_fn_t` |
| Source SDK mirror types | Valve's names and PascalCase methods | `sdk::IVEngineClient`, `GetLevelName( )` |
| Methods and free functions | snake_case | `install`, `remove`, `set_enabled`, `find_unique` |
| Bool queries | no `is_` / `has_` prefix | `installed( )`, `enabled( )`, `running( )` |
| Setters | `set_x` | `set_mode`, `set_enabled` |
| Hook entry points | PascalCase, named after the engine function | `UiLayer::Present`, `UiLayer::Reset` |
| Console command handlers | `<name>_command` | `status_command`, `restart_command` |
| Members (also statics and struct fields) | `m_` + snake_case | `m_attempts`, `static Client* m_instance;` |
| Globals | `g_` + snake_case | `g_client` |
| Constants | snake_case `constexpr`, no `k` prefix, no caps | `max_splits`, `present_slot` |
| Enums | `enum class`, snake_case values | `mode_t::practice` |
| Template parameters | snake_case `_t` | `template < typename function_t >` |
| Macros | avoid them; build defines are `P2SR_` upper snake | `P2SR_VERSION` |
| Console commands and cvars | `p2sr_` + snake_case | `p2sr_status`, `p2sr_restart` |
| Signature fields | descriptive snake_case; relative offsets `xref_` | `cm_timer_start`, `xref_cm_timer_start` |
| Parameters and locals | full words, no Hungarian notation, no abbreviations | `old_protection`, `engine_client` |

---

## Patterns

### Feature lifecycle
- Every feature is a **member object of `Client`**, not a self-registering global.
- `Client::install_features( )` calls each feature's `install( ... )`, passing dependencies by
  reference or as non-owning pointers, and wraps the call in `require( ok, "reason" )`.
  A failure is collected and shown by `p2sr_status`. It never crashes the game.
- `bool install( ... )`, an idempotent `void remove( )` (also called from the destructor),
  `installed( ) const noexcept`, `set_enabled( bool ) noexcept` backed by a `std::atomic_bool`
  (relaxed).
- `Client::shutdown( )` removes features in an explicit order, with comments that explain the order.
- Feature toggles are table-driven (`feature_table.h`): an `enum class` plus a table row, with a
  `static_assert` that keeps the two in sync. Each row also records whether the feature is
  allowed in **Run mode**.

### Hooks and memory
- Use the RAII primitives in `memory/hook.h` (`VmtHook`, `CallSitePatch`, `BytePatch`):
  non-copyable, self-removing, and verified on write. "A later owner wins": never overwrite bytes
  that changed after we installed.
- Hook callbacks are `static` member functions with an explicit calling convention. They reach
  their object through `static T* m_instance`, which is set before install and cleared on remove
  only when `m_instance == this`.
- Chain to the original with `previous< fn_t >( )`.
- **Signatures** are IDA-style strings kept in `game::profile_t` (`game_profile.h`). Each one has
  a comment naming the engine function. A scan must match **exactly once** (`find_unique`).
  Features read `game::active( )->field` and never hard-code addresses.
- `Address` propagates null, so chains don't need a check at every step.
- **Features never scan or hook directly.** That belongs to `engine/` or `platform/`. A feature
  asks for an event or a getter.

### Interfaces
- Each interface is a `final` class deriving `sdk::Interface`, with
  `static constexpr const char* version` and `*_slot` constants. A method declares a local
  `function_t` and calls `invoke< slot, function_t >( ... )`.
- Fetch interfaces once at startup through `InterfaceFactory`, and hand features non-owning pointers.

### Console
- Commands live in a static `command_t` table (name, help, handler, completion).
- Parse arguments strictly and reject bad input rather than coercing it.
- All output goes through `console_print( "[p2sr] ...\n" )` or `console_print_color( ... )`:
  lowercase after the tag, printf-style formatting, ending in `\n`. Text from worker threads is
  queued and printed on the main thread.

### Errors and types
- Report errors through `bool` returns and fail closed. No `assert`. Use `static_assert` for ABI
  sizes and table sizes. Exceptions only inside a file that also catches them.
- `noexcept` on accessors and low-level functions.
- **Use:** `std::vector`, `std::array`, `std::string`, atomics, `std::mutex` with
  `const std::lock_guard lock{ m };`, `std::unique_ptr` (rarely), and
  `com_ptr< T >` (WRL `ComPtr`) for COM.
- **Avoid:** `std::shared_ptr`, `std::function`, `std::optional`, `std::string_view`, iostreams,
  RTTI, `NULL`, C-style casts.
- Callbacks are plain function pointers with a `void* context`, usually given a captureless lambda.
- Use brace initialization everywhere (`DWORD old_protection{ };`, `return { };`).
  `const` locals by default, and `auto` in moderation (cast results, lambdas, iterators).
- `inline constexpr` for tables and constants in headers.

---

## Comments
- Only `//` comments. No `/* */`, no Doxygen, no TODO/FIXME (open an issue instead).
- Put a short comment above almost every declaration and non-trivial block, explaining **why**:
  intent, an invariant, or an engine fact. Mostly lowercase, ending with a period.
- Reverse-engineering notes can include the disassembly that justifies a patch.

---

## Tests
- No framework. `bool test_xxx( )` functions in an anonymous namespace return `false` at the
  first failed check. `tests/test_main.cpp` runs a `test_t` table.
- One file per area (`tests/test_timer.cpp`, `tests/test_data.cpp`, …), each exposing its own
  table, already registered in `test_main.cpp`. A task adds tests only to its own area's file.
- Tests link the `p2sr_core` static library and never need the game.
- Cover patch primitives, pattern shapes, ABI `sizeof` contracts, and every pure algorithm a
  feature exports (timer math, split deltas, store queries, demo header parsing).

---

## Build and scripts
- CMake 3.24 or newer, C++17, MSVC (VS 2022), **Win32 only** (a 64-bit configure is a fatal error),
  static CRT.
- Flags `/W4 /WX /permissive- /Zc:__cplusplus /guard:cf`. Definitions
  `WIN32_LEAN_AND_MEAN NOMINMAX P2SR_VERSION="…"`.
- List sources explicitly (no glob). Lowercase CMake commands, 2-space indent, `P2SR_` variables.
  One deliberate difference from p2boost: each `src/<area>/sources.cmake` lists that area's files,
  so parallel tasks never edit the same CMake file.
- Third-party code is **vendored** in `third_party/` (no FetchContent, vcpkg or submodules), kept
  byte-exact through `.gitattributes`, and listed in `THIRD_PARTY_NOTICES.md`.
- PowerShell scripts start with a `param( )` block, then `$ErrorActionPreference = 'Stop'` and
  `$repo = Split-Path -Parent $PSScriptRoot`. Check `$LASTEXITCODE` after every native command.
  Use `-LiteralPath`, 4-space indent, camelCase variables.
- Files are UTF-8 without BOM, with a final newline.

---

## Commits
- Subject: a short sentence, usually imperative, sentence case, **no trailing period**, no
  Conventional Commits prefixes. Example: `Find the CM timer when SAR loaded first`.
- Optional scope prefix naming a file or area, only when it helps: `docs: ...`, `cm_timer: ...`.
- Join two related changes with a semicolon.
- Body (for non-trivial changes): prose wrapped at about 72 columns. Explain the problem and its
  cause, then what changed. No bullet lists.
- Releases: exactly `Version X.Y.Z`. Format-only commits: `Apply clang-format`.

# Steam user: the signed-in account at startup

Issue #495. The boards key "you" on the player's 64-bit Steam ID. The engine bridge used to read it
only from the local player's `player_info_t` (`EngineBridge::local_steam_id`), which exists once a
map is loaded; now it reads the signed-in account from the Steam API as soon as the game has
initialised Steam, in the main menu, and keeps the player's info as the fallback
(`src/engine/steam_user.*`). Format: [README](README.md).

There are **no byte signatures** here: two exports by name, called through `os::module_export`.

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/steam_api.dll` | `25a1975363e587f7c64eee7cf2fdcb02eb7511e178f1ae0b38783322a2bd6339` | image base `0x3b400000`, 1059 exports; same file as in [coop_lobby.md](coop_lobby.md). A copy in `research/rea/bin/steamid-495/` opened in REA (Ghidra 12.1.2) |
| Linux | `bin/linux32/libsteam_api.so` | not checked | not on the analysis machine (the Windows install has no Linux Steam API); see the Linux lines below |

REA evidence: `research/rea/steamid_495_steam_api.evidence.json` (gitignored). Evidence ids below
are the first 12 hex digits of REA's `ev_...` ids.

---

### No `SteamUser` export

- **Module:** `steam_api.dll` (Windows)
- **Function:** the issue expected the classic `SteamUser()` accessor as an export. This build has
  none: the export table lists `SteamAPI_SteamUser_v021`, `SteamAPI_ISteamClient_GetISteamUser`
  and the `SteamAPI_ISteamUser_*` flat functions, but no plain `SteamUser`. In the current public
  Steamworks headers `SteamUser()` is an inline function in the game's own code that calls
  `SteamAPI_SteamUser_v021`, so the game itself never needs the export.
- **Used by:** the choice of exports below.
- **Signature (Windows):** n/a (export table).
- **Signature (Linux):** n/a; the same holds for the public headers' Linux build, unverified on the
  binary.
- **Matches:** `SteamUser` 0; `SteamAPI_SteamUser_v021` 1; `SteamAPI_ISteamUser_GetSteamID` 1.
- **How found:** REA `search_procedures` for `SteamUser` (`ev_4acfa88742ec`), then the PE export
  table of the copy read with a script (1059 names) to rule out a name Ghidra might have shown
  differently.
- **Evidence:** `ev_4acfa88742ec`; the export table by script.
- **Confidence:** observed.
- **Status:** verified (Windows).
- **Risks:** none for the client: it never asks for `SteamUser`.

### steam_user (SteamAPI_SteamUser_v021)

- **Module:** `steam_api.dll` (Windows), `libsteam_api.so` (Linux)
- **Function:** the ISteamUser accessor. At `0x3b406210` (RVA `0x6210`) it calls
  `SteamInternal_ContextInit` (`0x3b40a310`, export 1054) with a context at `0x3b43c000` and returns
  the interface pointer that context holds. The context's init function (`0x3b4014b0`) asks
  `SteamInternal_FindOrCreateUserInterface( GetHSteamUser( ), "SteamUser021" )`. `ContextInit`
  runs that init only when the context's counter differs from the global one that `SteamAPI_Init`
  bumps, so before the game initialised Steam it returns the empty slot: **null**, never a crash.
  Plain `cdecl`, no arguments, the pointer in `eax`.
- **Used by:** `SteamUser::connect` / `SteamUser::steam_id` (`src/engine/steam_user.cpp`), via
  `EngineBridge::install_game_thread` and `engine_signatures_t::steam_api_module`; #495.
- **Signature (Windows):** n/a (export `SteamAPI_SteamUser_v021`).
- **Signature (Linux):** n/a (the same export name); unverified on the binary. #219 found every
  flat export the coop lobby uses in `libsteam_api.so` once each, and the public Steamworks
  headers declare this accessor for both OSes (`S_API ISteamUser *SteamAPI_SteamUser_v021()`).
  To check: `nm -D --defined-only libsteam_api.so | grep -E 'SteamAPI_SteamUser_v021|SteamAPI_ISteamUser_GetSteamID'`.
- **Matches:** 1 export.
- **How found:** the export by name; REA `procedure_assembly` on it (`ev_85eb5cb62db9`), the
  pseudocode of `SteamInternal_ContextInit` (`ev_aac0c109655c`), the context's first word read
  from the copy (`0x3b4014b0`) and that init function's pseudocode (`ev_12fa1eb9411d`, the string
  `SteamUser021`).
- **Evidence:** `ev_85eb5cb62db9`, `ev_aac0c109655c`, `ev_12fa1eb9411d`.
- **Confidence:** observed (Windows); inferred for Linux from the public headers and #219.
- **Status:** verified (Windows), verified in game on Windows (the id shows in `p2sr_status` at the
  main menu, before any map). Linux: unverified: needs the Linux binary and a Linux game run.
- **Risks:** a Steam API update that drops `_v021` leaves the export missing; `connect` fails, the
  bridge lists the problem in `p2sr_status`, and the id comes from the player's info once a map
  loads, as before.

### steam_id (SteamAPI_ISteamUser_GetSteamID)

- **Module:** `steam_api.dll` (Windows), `libsteam_api.so` (Linux)
- **Function:** the flat wrapper for `ISteamUser::GetSteamID`. At `0x3b4054c0` (RVA `0x54c0`) it
  takes the interface as its one stack argument, loads it into `ecx`, pushes the address of an
  8-byte local and calls **vtable slot 2** (`call [eax + 0x8]`): MSVC's `__thiscall` with the
  `CSteamID` returned through a hidden pointer, which the callee pops. It then loads the returned
  pointer's two words into `eax` (low) and `edx` (high) and returns with a plain `ret`: `cdecl`,
  `uint64` in `edx:eax`.
- **The return convention.** `GetSteamID` returns a `CSteamID` (a class around one `uint64`) by
  value. MSVC (Windows) returns a class from a member function through a hidden pointer pushed
  after `this` goes in `ecx`; GCC on 32-bit Linux returns it through a hidden pointer passed as
  the first stack argument, before `this`, and pops it in the callee (`ret $4`). Calling slot 2
  directly would need a different call on each compiler. The flat wrapper is compiled into
  `steam_api` for its own OS, so it does that call itself, and what the client calls,
  `uint64 ( cdecl* )( ISteamUser* )`, is the same on both: a 64-bit integer comes back in
  `edx:eax` under MSVC and under the i386 System V ABI alike. The client declares it with
  `P2SR_CDECL` from `os/abi.h` (empty on Linux, where cdecl is the default).
- **Used by:** `SteamUser::steam_id` (`src/engine/steam_user.cpp`); #495.
- **Signature (Windows):** n/a (export `SteamAPI_ISteamUser_GetSteamID`).
- **Signature (Linux):** n/a (the same export name); unverified on the binary. The public
  Steamworks headers declare it for both OSes as
  `S_API uint64_steamid SteamAPI_ISteamUser_GetSteamID( ISteamUser* self )`, and GetSteamID is
  slot 2 of every `ISteamUser` version (after `GetHSteamUser` and `BLoggedOn`).
- **Matches:** 1 export.
- **How found:** the export by name; REA `procedure_assembly` (`ev_85c3b98d384e`).
- **Evidence:** `ev_85c3b98d384e`.
- **Confidence:** observed (Windows); inferred for Linux (the public headers' declaration, and a
  `uint64` return is `edx:eax` in the i386 System V ABI).
- **Status:** verified (Windows), verified in game on Windows. Linux: unverified: needs the Linux
  binary and a Linux game run.
- **Risks:** it is never called with a null interface (`SteamUser::steam_id` checks first). An
  answer that isn't an individual account in the public universe (`individual_steam_id`: account
  type bits 52-55 = 1, universe bits 56-63 = 1, a nonzero account id in the low 32 bits, the
  layout in the public headers' `CSteamID`) counts as no answer, so the player's info is used.

## How the client uses it

- The bridge connects both exports on the game thread once the engine is up
  (`install_game_thread`); a missing module or export is a `p2sr_status` problem, never a crash.
- `EngineBridge::steam_account_id` asks Steam until it answers, then remembers the id (the account
  doesn't change while the game runs). `local_steam_id` is that, else the local player's info.
- The client hands the id to the boards from a frame listener that removes itself once the id is
  known or once a map loads, where the level start's `local_steam_id` takes over
  (`src/core/client/menus_part.cpp`, `install_boards`).

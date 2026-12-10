# Rules' settings: what the game sets them to

Issue #992: the Run badge checks every setting the rules limit (`src/features/run_mode/rules.h`).
The command list bans `rate`, `cl_interp` and `cl_interp_ratio` with a value next to them
(10000, 0.1, 2), and #978 saw the game start with `rate` at 30000. This note says what sets it,
and what the other settings start at. No signature or offset is added: the client reads the
settings through the console (`ICvar::FindCommand`) and its change callback, as #978 did.
Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | image base `0x10000000`; a copy in `research/rea/bin/rules-992/` opened in REA (Ghidra 12.1.2) |
| Linux | `bin/linux32/engine.so` | not checked | unverified: needs the Linux binaries (see "Linux" below) |

REA evidence: `research/rea/rules-992-rate.json` (exported bundle). Game log:
`tests/game/rules_rate.cfg`, one hidden run on Windows (2026-12-10).

---

### rate: set from Steam's "Rate" registry value as the engine starts

- **Module:** `engine.dll` (Windows).
- **Function:** the client part of the engine's start-up, in `cl_main.cpp` (its assert names
  the file), at `0x10097330` (RVA `0x97330`), called once from `0x10198b40`. It reads
  `HKEY_CURRENT_USER\Software\Valve\Steam`, value `Rate`, with `"10000"` as the default
  (through the registry helper at `0x101f6620`, which passes `0x80000001`, HKCU, to
  `0x101f64b0`). When the text is a number above 0, it clamps it to 1000..30000 and sets the
  `rate` ConVar to it with `SetValue( int )` (`PTR_DAT_10438784` points at the ConVar at
  `0x10674190`; the call goes through its IConVar part, `+0x18`).
- **The ConVar:** registered by a static constructor at `0x10334800`: name `"rate"`
  (`0x10351858`), default `"10000"` (`0x103604c8`), flags `0x200` (`FCVAR_USERINFO`, no
  `FCVAR_ARCHIVE`, so `config.cfg` never holds it). Bytes:
  `68 50 7B 15 10 68 64 E3 37 10 68 00 02 00 00 68 C8 04 36 10 68 58 18 35 10 B9 90 41 67 10 E8 ...`
  (push callback, help, flags, default, name; `mov ecx, 0x10674190`; call the constructor).
- **Other writers looked at:** the two other uses of `"30000"` (`0x10146c80` and `0x10190e60`)
  write the userinfo of the SourceTV and replay fake clients (`rate`, `cl_updaterate`,
  `cl_interp_ratio`, ...), not the local ConVar. The other uses of `"rate"` (`0x10064c70`,
  `0x101f30b0`) read a client's userinfo on the server side. Nothing else in `engine.dll` sets
  the local `rate`.
- **The client:** no code in `src/` sets `rate` (searched for `"rate`, `cl_cmdrate`,
  `cl_updaterate`, `cl_interp`); p2boost's fixes don't either.
- **Game log (Windows, this machine):** `"rate" = "30000" ( def. "10000" ) user`, before and
  after loading `sp_a1_intro1`; Steam's `Rate` value on this machine is 30000.
- **Used by:** `rules.h` (`rate`: game kind, own value 10000, start values 1000 to 30000) and
  `RunMode::watch_rules`, which keeps the value each setting has when the client first reads it.
- **How found:** REA string search for `30000` and `10000` in `engine.dll`, then the references
  to each, then the pseudocode of each referencing function; the ConVar from the references to
  the `"rate"` string and the bytes at the one outside a function.
- **Evidence:** search `ev_261a8807c4de`, references `ev_1dfbaa35b15a` (`"30000"`) and
  `ev_0839b3b7a998` (`"10000"`), pseudocode `ev_b9b2f8b545c3` (`0x10097330`), `ev_f2a306aedacf`
  and `ev_46211bf67a78` (the fake clients), `ev_91c3bcfef038` and `ev_07a9b758e2af` (the server's
  reads), registry helper `ev_62363e2b52ce`, bytes `ev_82bf2cc1ffc0` (`"Rate"`, `"10000"`),
  `ev_32a30fe303a3` (the constructor) and `ev_58340b31a33c` (the ConVar pointer), callers
  `ev_6a285921229d`.
- **Confidence:** observed (static) and seen in the game log.
- **Status:** verified in game on Windows.
- **Risks:** the start value depends on Steam's own setting, so a machine with another `Rate`
  value starts elsewhere in 1000..30000; the client reads it as the game's own value when it
  first reads the console (the first frame). A player's `autoexec.cfg` runs before that, so a
  `rate` it sets within 1000..30000 also reads as the start value; one outside reads as changed.

### The other settings' own values

From the game log (`"<name>" = "<value>" ( def. "<default>" ) <flags>`; the default shows only
when it differs), Windows, fresh client user data:

| Setting | Value at start | Default | Flags | In `rules.h` |
|---|---|---|---|---|
| `rate` | 30000 | 10000 | user | game: 10000, start 1000..30000 |
| `cl_cmdrate` | 30 | 30 | archive user, min 10 max 100 | game: 30 |
| `cl_updaterate` | 20 | 20 | archive user | game: 20 |
| `cl_interp` | 0.1 | 0.1 | client user, min 0 max 0.5 | game: 0.1 |
| `cl_interp_ratio` | 2 | 2.0 | client user | game: 2 |
| `vm_debug` | 0 | 0 | client cheat (a ConVar, not a command) | game: 0 |
| `net_fakelag`, `net_fakejitter`, `net_fakeloss` | 0 | 0 | cheat | game: 0 |
| `sensitivity` | 3 | 3 | client archive | finite, fix 3 |
| `cl_yawspeed`, `cl_pitchspeed` | 210, 225 | the same | client | finite |
| `m_yaw`, `m_pitch` | 0.022 | 0.022 | client archive | finite |
| `m_forward`, `m_side` | 1, 0.8 | the same | client archive | finite |
| `zoom_sensitivity_ratio` | 0.5 | 0.5 | client | finite |
| `cl_anglespeedkey` | 0.67 | 0.67 | client | finite |

`cl_cmdrate` and `cl_updaterate` are archived: a player's `config.cfg` can hold another value,
which the badge then names. The tick interval is the game state's `m_interval_per_tick`
(`docs/re/engine_events.md`), 1/60 s.

### Linux

Unverified: needs the Linux binaries. The same function should exist in `engine.so`; whether it
reads Steam's `Rate` value there (Steam on Linux keeps its registry in `registry.vdf`) or falls
back to `10000` decides the start value. Checks that would settle it: in `engine.so`, the
references to the `"Rate"` and `"Software\\Valve\\Steam"` strings and the pseudocode of the
function that uses them; and `rate` printed in a hidden Linux game run. Either way the badge
reads correctly: 10000 is always allowed, and a start value in 1000..30000 is the game's own.

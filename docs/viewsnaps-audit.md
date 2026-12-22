# Viewsnaps audit: P2SR Client vs srconfigs + SAR

**Decisions taken on this audit (2026-12-18, #1396; docs/decisions.md has them in full):**
anything touching raw counts must behave like a mouse DPI change (X and Y apart allowed), and
everything else must be doable with the stock game and a cfg. Arming at a challenge mode load
becomes a Settings row, on by default, keeping #1382's timing. The restore at a restart or timer
reset stays in every mode. The per-axis Auto count divider stays, on by default. Viewsnaps, the
snap hint and the angle decay patches are on by default. #1396 then made pitch use 0.022, ported
srconfigs' mini-snap exactly, dropped the zero-count lock, went back to 0.0001 for pitch held,
saves and restores `m_rawinput`, matches SAR's player for the small angle decay patch and fixed
the doc claims listed below. The audit below is as written, against `main` at `7e9db0b9`.

Read-only audit, 2026-12-18. Nothing here is committed. Every claim was checked against code or
the shipped `client.dll`, not against our docs. Where something could not be checked, it says so.

**Sources**

- **Ours:** `main` at `7e9db0b9`. Open PR #1397 (`1396-viewsnap-precision`) is covered where it
  changes the answer.
- **srconfigs:** `p2sr/srconfigs` at `e27e63b4` (2026-12-10), mainly `srconfigs/viewsnap.cfg`. It
  was read as data and never run.
- **SAR:** `p2sr/SourceAutoRecord` at `5eaa7a6d` (2026-12-08): `src/Modules/InputSystem.cpp`,
  `src/Modules/Client.cpp`, `src/Features/ConfigPlus.cpp` and `src/Offsets/Portal 2 10256.hpp`.
  It was read for behaviour only; no code was copied.
- **Rules:** https://rules.portal2.sr/, fetched today. Its last rule change is dated about
  2025-03-19.
- **Game:** Windows `client.dll`, SHA-256 `643505815f0d…a8f`, opened in REA (Ghidra 12.2).

## The standard used

These are the user's standards, in this order:

1. **Raw counts.** Anything that touches raw mouse counts must behave like a real mouse set to a
   lower DPI in its own software. That is the reason the count divider, like `sar_dpi_scale`, is
   accepted at all.
2. **Everything else.** It must be possible in the unmodified game with stock cvars, binds,
   aliases and an exec'd cfg, the way srconfigs works (it also uses SAR's scripting).
3. **Angle decay patches.** SAR's angle decay patches count only as a Linux/Windows parity fix.

Each item below is classed as one of:

- **DPI**: equivalent to a real mouse DPI change.
- **CFG**: equivalent to stock cvars and binds.
- **NEITHER**: needs something else.

Rules risk is rated against rules.portal2.sr. This assumes verifiers accept the client in SAR's
place at all. The rules say SAR is "the only permitted external modification", so every rating
below depends on that.

## Facts established in the game binary (REA)

These change the lock recommendations, so they come first.

| cvar | Registration in `client.dll` (static initializer near `0x106f2f00`) | Effect |
|---|---|---|
| `sensitivity` | `ConVar("sensitivity", "3", 0x80, …, bMin=1, fMin=0.0001 (0x38d1b717 at 0x10741d44), bMax=1, fMax=1e7 (0x4b189680 at 0x107797f0))` | Stock minimum is **0.0001**. srconfigs' `+customsens 0` clamps to 0.0001. That is where srconfigs' "held" sensitivity comes from. |
| `m_yaw` | `ConVar("m_yaw", "0.022", 0x80, "Mouse yaw factor.")`: the 4-argument constructor, with no bounds and no vtable override | `m_yaw 0` is a real, exact stock **yaw lock**. |
| `m_pitch` | `ConVar("m_pitch", "0.022", 0x8080 /*ARCHIVE \| SS*/, "Mouse pitch factor.")`, then its vtable is replaced (`mov [0x109e8250], 0x1077960c`). Slot 19 (`0x1015a110`) is a `GetFloat` override. | Without `sv_cheats`, the override returns **+0.022 if the base value is > 0, otherwise −0.022** (floats at `0x1077972c` and `0x10779728`). It finds `sv_cheats` by name (`0x10742cf4`). |
| ApplyMouse's pitch factor | Our own `apply_mouse_acos` signature contains `mov eax, [edx+0x4c]; call eax; fmul [ebp+0x18]`. `0x4c / 4` is slot 19, the override above, multiplied by `mouse_y`. | The game always turns pitch by **±0.022 × sensitivity** per count. **`m_pitch 0` does not lock pitch; it inverts it.** A tiny `m_pitch` gives +0.022. Stock has **no exact pitch lock** without cheats. |

Consequences:

- **Stock pitch locks.** The best stock "pitch lock" is the one srconfigs uses: sensitivity
  0.0001, the minimum, with `m_yaw` carrying the turn. Pitch still moves 0.0001 × 0.022 =
  2.2e-6° per game count. srconfigs reduces that to 4.4e-9° per raw count, because
  `sar_dpi_scale` divides **both** axes. For a `sens_horiz_only_snap` turn the scale is about 45,
  which gives 4.9e-8° per raw count.
- **Stock yaw locks.** The exact stock "yaw lock" is `m_yaw 0`. srconfigs' `sens_vert_only` uses
  it, and so does any snap whose yaw change is 0.
- **Our m_pitch bug.** We read `m_pitch`'s raw float (`Client::variable_value` →
  `con_var_t::value_float`, `src/core/client/client_engine.cpp:632`, `src/engine/console_commands.h:69`).
  We do not read the bounded value the game uses.
  - `Viewsnaps::arm` divides by `|m_pitch|` (`src/features/viewsnaps/viewsnaps.cpp:363-366`).
    `auto_dividers` uses it too (`snap_math.h:150-156`).
  - A player whose `m_pitch` isn't ±0.022 gets a pitch snap that **misses**. For example, with
    `m_pitch 0.03` we set sensitivity 27% too low.
  - srconfigs hard-codes 0.022 (`svar_fdiv __tmp 0.022`) and is right.

---

## 1. Arming and advancing: binds, attack, auto-arm

**srconfigs.** `viewsnap_next` and `viewsnap_prev` are aliases the player binds; srconfigs binds
nothing itself (README: "`viewsnap_next` - go to the next viewsnap setting").

- **Steps.** Each step is `__viewsnap_N`, which runs `viewsnap …` and then
  `__viewsnap_setnext <prev> <next> <toast>`. After the last step, `viewsnap_next` runs
  `__viewsnap_last`, which runs `reset_sens`.
- **Auto-arm** is opt-in and **off by default**: `__set_if_empty_persist viewsnap_enable_on_load 0`.
  When on, it fires through
  `sar_on_load cond "?viewsnap_enable_on_load=1 & ?__viewsnap_on_load=1 & (?category=sp_cm | ?category=coop_cm)" "viewsnap_next"`.
  - Routes with a setup step set `__viewsnap_on_load 0` and never auto-arm: Smooth Jazz, Column
    Blocker, bts2, Turret Sabotage, Conversion Intro.
  - The cfg comments: "Changing sensitivity on load is banned outside of CM!"
- **Attack.** srconfigs has no attack-linked snap.

**SAR.** `sar_on_load` runs at `SESSION_START`, immediately (`ConfigPlus.cpp:875`,
`engine->ExecuteCommand(cmd, true)`). `Session::Start` fires it once the session begins after the
load (`Session.cpp:127`).

**Ours.**

- **Binds.** `p2sr_viewsnap next|prev|reset` (`client_commands.cpp:686`) calls
  `Viewsnaps::action` (`viewsnaps.cpp:409-439`). Next past the last step calls `restore()`
  (`:431-432`), as srconfigs does.
- **Auto-arm happens always.** There is **no row** to turn auto-arm off. The rows are at
  `viewsnaps.cpp:15-29`, and `viewsnap_enable_on_load` is dropped on SAR import
  (`docs/viewsnaps-plan.md:182`).
  - In CM, `on_map_loaded` (`:517-528`) arms step 0 for every route with `m_auto_arm` (default
    `true`, `routes.h:58`). `on_level_start` (`:530-555`) arms if the map load couldn't.
  - `load_may_arm` returns `challenge_mode` (`viewsnap_logic.h:47-49`).
- **Next-snap-on-attack does not exist.** There is no such code on `main`, in PR #1397 or in any
  branch (`git log --all -G attack` over the viewsnap files is empty). If someone believes it
  exists, it doesn't.

**Equivalent?**

- **Key-press arming:** yes.
- **Auto-arm: no.**
  - srconfigs' default is off; ours is always on in CM with no way to opt out.
  - Ours fires earlier: at the client's level init, not at SAR's session start.
- **Attack:** nothing exists, so there's nothing to compare.

**What ours adds that a srconfigs user couldn't do by hand:** nothing. A srconfigs user gets the
same result with `viewsnap_enable_on_load 1`.

## 2. Which values change

| Value | srconfigs (`set_sens`, `__viewsnap_h2`, `reset_sens`) | Ours (`viewsnaps.cpp:348-378`) |
|---|---|---|
| `sensitivity` | `|dP| / vsteps / 0.022` (`+customsens`); `__old_sens` is saved once | `|dP| / vsteps / |m_pitch|`; saved once (`m_saved_on`). **Uses the raw `m_pitch`, which is wrong: see above.** |
| `m_yaw` | `|dY| / hsteps / sensitivity`, where sensitivity is read back from the cvar after its clamp | Same formula, computed from our float sensitivity (`snap_math.h:127-130`) |
| `m_rawinput` | Saved, set to 1, restored by `reset_sens` | Set to 1 at the **first frame** and whenever the feature is turned on (`raw_input_on`, `:317-324`, `:591-592`, `:312-313`) and at every arm. **Never saved and never restored.** |
| `m_customaccel` | Saved, set to 0, restored | Saved, set to 0, restored. Same. |
| `sar_dpi_scale` / divider | `sar_dpi_scale $viewsnap_dpi_scale` (500), one value for both axes; restored | `CountDivider` per axis (`raw_mouse.h:73-126`); 500 on both axes only with **Auto count divider off**. Auto is **on by default** (`viewsnaps.cpp:19`). Restore sets it back to 1/1. |
| `m_pitch` | Never touched | Never touched (read only) |

**Equivalent?**

- Sensitivity, `m_yaw` and `m_customaccel`: yes, as long as `|m_pitch|` is 0.022.
- `m_rawinput`: no. Ours forces it permanently and only because the feature is on.
- Divider: no while Auto is on. See items 3 and 4.

## 3. Per-axis vs single-axis scaling

**srconfigs and SAR.** `sar_dpi_scale` is one integer applied to x and y alike
(`InputSystem.cpp:33-55`). Each case gets one value:

- normal snap: 500;
- turn (`sens_horiz_only_snap`): `round(2 × 45.4545 / old_sens)`;
- mini-snap: `round(sens / old_sens)`.

Per-axis turn rates come only from `sensitivity × m_yaw` (x) and `sensitivity × 0.022` (y).

**Ours.** `CountDivider` keeps separate `n` for x and y. With Auto on, which is the default, and
always for mini-snaps (`viewsnaps.cpp:376-377`), `auto_dividers` sets each axis to
`round(angle per game count / player's own angle per raw count)`. An axis the step doesn't turn
gets **1** (`snap_math.h:150-156`). Examples:

- **Crazy Box at sensitivity 2:** 2045 × 1328 (`docs/verification.md:250`), against srconfigs'
  500 × 500.
- **Pitch-held steps.** For a turn step, or a yaw-only snap such as Prop Intro step 1 or Secret
  Panel waffle CM step 1, y gets divider 1 at sensitivity 0.0001.
  - That is 2.2e-6° of pitch per raw y count.
  - srconfigs gives 4.9e-8° (turn) or 4.4e-9° (snap) per raw count. That is **45× to 500× more
    pitch drift than srconfigs** for the same incidental hand movement.
  - Example: 5000 raw y counts of hand wobble during a wallstrafe drift pitch by 0.011° with
    ours, against 0.00024° or less with srconfigs.
  - PR #1397 replaces this with `CountDivider::hold`, which gives zero y counts (see 6).

**Is a per-axis divider like a real DPI?** Some vendor software does have independent X/Y DPI:

- Logitech G HUB, on HERO 2 sensor mice ([Logitech support](https://support.logi.com/hc/en-ca/articles/16236725620887-How-do-I-independently-configure-X-and-Y-sensitivity-on-my-Gaming-mouse-with-HERO-2));
- SteelSeries GG, for example on the Rival 3 Gen 2 ([SteelSeries support](https://support.steelseries.com/hc/en-us/articles/36739847764493-Can-I-customize-the-Rival-3-Gen-2-s-X-Y-DPI-independently)).

I found no confirmation for Razer Synapse. So per-axis is **DPI**-equivalent only on mice that
support it, and only for whole-number scales.

Two caveats apply to all divider sizes, ours and SAR's alike:

- **Magnitude.** No vendor software goes as low as a scale of 500 gives (1600 DPI / 500 = 3.2
  DPI). As I understand it, the usual minimum is around 50–100 DPI; I didn't verify that.
- **No real DPI of zero.** The "1" on an unturned axis is a real DPI (unchanged). PR #1397's hold
  (a zero divider) is not.

**What ours adds:** the same hand distance as the player's own turn, on each axis. With
srconfigs and SAR a player can't get that, except by hand-tuning `viewsnap_dpi_scale` per snap.
It still turns only by settings the rules allow. It is not srconfigs behaviour.

## 4. Fractional counts and remainders

**SAR.** `DPIScaleDeltas` (`InputSystem.cpp:33-55`) works like this:

- `saved += x; x = saved / scale; saved %= scale;`, using C integer division, toward zero, with
  the sign kept in the remainder.
- The remainder is **kept** across reads.
- It is cleared **only when the scale value changes** (`if (scale != last_dpi_scale)`). So two
  consecutive snaps at the same 500 carry the first snap's remainder into the second.

**Ours (`main`).** `CountDivider::divide` (`raw_mouse.h:114-119`) uses the same arithmetic:

- `carry += counts; out = carry / n; carry -= out*n`, toward zero.
- `set()` clears the carry on **every** arm, even when `n` doesn't change (`:78-84`).

**Ours (PR #1397).** The output is the net raw total since arming divided by `n` (toward zero),
and each read hands out the difference. Going out and coming back gives every count back. That
differs from SAR's per-read hysteresis on reversals: SAR turns 600 then −200 into 1 count, while
#1397 gives 0.

**Equivalent?**

- `main` matches SAR to within less than one game count. The only difference is that it clears
  the carry on a re-arm at the same scale. Both are **DPI**-like, since a real sensor also keeps
  its sub-count remainder.
- #1397 is closer to a coarse sensor quantizing physical position. Its zero bin is 2n−1 raw
  counts wide around the arming point; a real sensor's bins are n wide, with an arbitrary phase.
- I'd class both as **DPI**-equivalent. Neither is exactly a sensor, because firmware remainder
  handling is vendor-specific and wasn't verified.

**Fractional counts.** The game only ever receives integer counts. That is true of SAR, of ours
and of a real mouse.

## 5. When it takes effect

**At load.**

- **srconfigs.** It arms (only with `viewsnap_enable_on_load 1`) at SAR's session start.
  `sar_dpi_scale` changes at once and its carry resets because the scale changed. Any
  `GetRawMouseAccumulators` read between the level init and the session start goes through
  undivided.
- **Ours.** It arms at `map_loaded`, the client's level init (#1382, `viewsnaps.cpp:511-528`). Any
  counts still summed in the input system are divided at the first read.
- **Not verified:** whether the stock game reads the mouse at all between the level init and the
  session start. So I can't say how much input this actually catches.
- **Class: NEITHER.** No DPI change happens without a press. srconfigs doesn't do it by default
  either.

**Mid-frame.**

- **srconfigs.** `set_sens` and the rest run as one command chain. `sar_dpi_scale` takes effect
  on the next read.
- **Ours.**
  - The divider is set synchronously (`m_set_divider`, `client_run.cpp:388-390`).
  - `sensitivity`, `m_yaw` and `m_customaccel` go through `ClientCmd_Unrestricted`
    (`engine_bridge.cpp:787-793`), which queues them in the command buffer.
  - From a bind, they should run in the same buffer pass. I didn't verify this.
  - From `map_loaded`, they run at the next buffer pass. For that window the divider is active
    and the old sensitivity still stands. Normally nothing reads the mouse then; not verified.
  - `arm()` works around a related race with `m_put_back` (`:349-355`).

## 6. Mini-snaps and locks

**srconfigs**, `viewsnap … 1 [size=2]`, via `__viewsnap_h` and `__viewsnap_h3`:

- `vsteps = ceil(|dP| / size)`, with **size 2°** by default (the 6th argument).
- `hsteps = round(|dY| × vsteps / |dP|)`, at least 1. That keeps the yaw:pitch count ratio.
- One `sar_dpi_scale = round(sens / old_sens)` on both axes.
- **If dP = 0, srconfigs sets dP := dY.** Pitch then turns at about the player's own speed and is
  free, not locked. This applies to Secret Panel waffle CM step 1 and the `0 -180 0 90 1` mini.

**Ours** (`snap_math.h:113-137`):

- Each axis gets `ceil(|Δ| / (20 × m_pitch))`, a cap of **0.44° per count**. The axes are
  computed independently, with no ratio.
- Each axis gets its own auto divider.
- The 6th argument (`size`) is ignored by the parser (`srconfigs_routes.cpp:76-80`).
- An axis that doesn't turn is **locked** (`srconfigs_routes.cpp:69-75`):
  - pitch-locked: sensitivity 0.0001, y divider 1;
  - yaw-locked: `m_yaw 0`.
- Example, Repulsion Intro (`viewsnap 0 -90 -19.9065 174.831 1`):
  - srconfigs: 10 pitch counts and 48 yaw counts.
  - Ours: 46 and 217 (PR #1397's body confirms 217 / −46).

**Equivalent?** No.

- Ours uses a finer step (4.5× more game counts, which must all be exact to land).
- It uses a different yaw:pitch count ratio.
- It locks the pitch where srconfigs leaves it free.

**Class.**

- Sensitivity and `m_yaw`: CFG. Per-axis divider: DPI on X/Y-capable mice.
- The pitch "lock":
  - On `main` (0.0001 + divider 1): CFG. It isn't really a lock.
  - On #1397 (`hold`, zero y counts): **NEITHER**. No DPI is 0, and stock can't zero pitch,
    because `m_pitch` is bounded to ±0.022.
- The yaw lock (`m_yaw 0`): CFG, exact.

**What ours adds:** a frozen pitch on yaw-only steps. srconfigs deliberately doesn't do that, and
stock can't do it exactly.

## 7. Restoring

**srconfigs.** `reset_sens` restores:

- `sensitivity` (`-customsens`, from the `__old_sens` text);
- `m_yaw`, `sar_dpi_scale`, `m_rawinput`, `m_customaccel` and `fps_max`, each from its saved
  text.

It runs:

- on the player's own bind;
- at the end of a route (`__viewsnap_last`);
- at SAR exit (`sar_on_exit reset_sens`).

`sar_on_load` runs `viewsnap_reset`, which resets the route position but **not** the mouse
values. A restart mid-snap therefore keeps the snap sensitivity until the player resets.

**Ours.** `restore()` (`viewsnaps.cpp:389-407`) restores `sensitivity`, `m_yaw` and
`m_customaccel` from floats formatted with `%.9g`. It does not restore `m_rawinput`. It sets the
divider to 1/1. It is called:

- by the Reset mouse bind;
- past the last step;
- at quit (`shutdown`);
- at the next start after a crash (`on_first_frame`, `:578-594`);
- **by the `restart` and `timer_reset` events** (#1358, `on_reset`, `:571-576`), in any mode,
  including outside CM.

**Equivalent?**

- Bind, end of route and quit: yes.
- **Restore on restart and timer reset: no.** srconfigs never changes sensitivity on a
  load or reset by itself. Outside CM that would be automation of a Functional command. The
  rules say such automation "is limited to non-functional commands during the run". Class:
  **NEITHER** (no key press).
- **Textual restore on main:** `0.76` comes back as `0.759999990`. The float is the same, but the
  config text differs. PR #1397 fixes this.
- **`m_rawinput` is never restored.**
- **Crash restore** is extra. It behaves like an autoexec, so it counts as CFG.

## 8. Angle decay patches

**Minor.**

| | SAR (`Client.cpp:681-696`, `:1132-1135`; offset `ApplyMouse_Mid 0x3E1`) | Ours (`src/fixes/visuals/angle_decay.cpp:141-225`; `signatures_windows.cpp:279-280`) |
|---|---|---|
| Site | `ApplyMouse + 0x3E1` = `0x103894E1`, `E8 rel32` → `_CIacos` (`0x106b6680`), Windows only | Same address: signature at `0x103894d9`, +8, Windows only |
| Bytes written | MinHook `E9 rel32` (5 bytes) → mid-hook: `fstp [input]; result = acosf(input); fld [result]; jmp site+5` | `E8 rel32` → own thunk `83 EC 04  D9 1C 24  E8 <precise_acos>  83 C4 04  C3` |
| Maths | Argument rounded to float, CRT `acosf`, float result in st0 | Argument rounded to float, `std::acos(float)` (= `acosf`), float result in st0 |
| When active | Only during `ApplyMouse`, while the cvar is on | Permanently while the row is on. Same effect: the site exists only inside ApplyMouse. |

**Equivalent:** yes. Results could differ in the last bit only if the two builds' CRT `acosf`
differ; not checked.

**Parity:** SAR hides the cvar on Linux, so SAR itself treats this as a Windows-only fix.
Consistent with the parity standard. Linux's own ApplyMouse calls the C library's `acosf` in float
(#1289, docs/re/angle_decay.md), so the patch makes Windows compute the pitch as Linux does.

**Small.**

| | SAR (`Client.cpp:747-788`) | Ours (`angle_decay.h:21-26`, `angle_decay.cpp:274-291`) |
|---|---|---|
| Yaw rule | `mouse_x == 0 && Δyaw != 0` → old yaw | Same |
| Pitch rule | `(up.z == 1 \|\| |pitch| < 45) && [Win] |pitch| > 15 && mouse_y == 0 && Δpitch != 0` | Same, `min_pitch` 15 on Windows |
| Player used for "upright" | `client->GetPlayer(nSlot + 1)`: the slot's player | `GetLocalPlayer(-1)`: the **active** split-screen player. Differs in split-screen coop. |
| OS | Windows **and Linux** (only the 15° floor is Windows-only) | Windows only (signatures) |

**Equivalent:** yes in single player; the player lookup differs in split screen.

**Parity: no.** SAR runs the small patch on Linux too, so it isn't a Linux/Windows parity fix. It
changes stock behaviour on both OSes. Under the user's standard it's **NEITHER**. The rules list
it as Functional (allowed).

**Major patch:** not built, as the rules ban it. Correct.

**Documentation contradictions.** `feature_table.h:233-234` marks both decay rows `allowed`, but
the Settings help says "Not yet approved for runs" (`feature_settings.cpp:68-69`).
`docs/viewsnaps-plan.md:88-92` still says "The client has no such fix".

## 9. What we do automatically that srconfigs needs a key press for

| Automatic in ours | srconfigs | Class |
|---|---|---|
| CM arm at map load, always on (`:517-528`, `:552-553`) | Opt-in `viewsnap_enable_on_load 1`, at session start | NEITHER |
| Restore on restart and timer reset, any mode (`:571-576`) | Never; the player presses `reset_sens` | NEITHER |
| `m_rawinput 1` at the first frame and when the feature is enabled, never undone (`:317-324`, `:591-592`) | Only while a snap is armed, then restored | CFG (autoexec-like), but not srconfigs |
| Divider value picked per snap (Auto) | Fixed `viewsnap_dpi_scale` | DPI on a press (the arm key) |
| Crash restore at the next start | `sar_on_exit` (clean exit only) | CFG |
| Re-arm when a divider row changes (`:489-492`) | — | Player-initiated in a menu; fine |
| Mouse reports dropped while the window isn't in front (`raw_input_windows.cpp:166-170`, `raw_mouse_thread`) | Stock: no `WM_INPUT` without focus | Matches stock |

## Extra: held sensitivity 0.0001 vs 2^-13 (PR #1397)

PR #1397 changes `held_sensitivity` to 2^-13 so that "each count turns exactly 2.0 degrees". I
measured this with a float32 model: `yaw -= f(m_yaw × f(k × sens))` per frame, k counts per frame,
2000 random chunkings. The script is `C:\Users\Laszlo\AppData\Local\Temp\claude\s\186122593269\scratchpad\tools\sens_err.py`.

- **srconfigs' values** (sensitivity 0.0001 → float `9.99999974e-05`, `m_yaw 20000`):
  - per count, `f(20000 × s)` rounds to exactly **2.0f**;
  - 45 counts from −90 and 49 counts from −90 land exactly, in every chunking;
  - 45 counts from 0 land within **7.6e-6°**, which is **1 float ulp** of the angle at 90°.
- **2^-13 and `m_yaw 16384`:** exact in all three cases.
- **A one-count snap** (Crazy Box easy): sensitivity 2656.73 carries a 1.9e-6° pitch error from
  the float `sensitivity` itself. That error exists with any held value.
- **Other causes are far bigger:**
  - ApplyMouse's own rotation matrix (see `docs/re/angle_decay.md`);
  - the pitch drift from a divider of 1 on `main`: 1e-3 to 1e-2° per wallstrafe;
  - the per-read hysteresis on reversals: up to 1 game count, 2°.

**Verdict:** 0.0001's float error is at most one ulp of the view angle. It has no practical
effect. 2^-13 is a plain cvar value (CFG) above the stock minimum, so it isn't a rules problem.
But there's no strong reason to leave srconfigs' exact values. **Go back to `sensitivity 0.0001`,
with `m_yaw = turn / 0.0001`**: 20000 for the 2° turn, as srconfigs.

## Verdicts

| # | Item | vs srconfigs + SAR | Standard class | Rules risk | Why |
|---|---|---|---|---|---|
| 1a | Arm, next, prev and reset on a key | equivalent | CFG + DPI | low | One press, Functional values only, no Action command |
| 1b | CM auto-arm, always on | **looser** (srconfigs: opt-in, off) | **NEITHER** | low | The rules allow CM functional automation "if the command could have been performed manually prior to the run", but it fails the user's standard. |
| 1c | Next snap on attack | doesn't exist | — | — | No code anywhere |
| 2a | `sensitivity` from raw `m_pitch` | **not equivalent** (wrong when |m_pitch| ≠ 0.022) | CFG | low | Accuracy bug, not a rules issue |
| 2b | `m_rawinput` forced, not restored | **looser** | CFG | low | Functional, but set at the first frame without a press |
| 3 | Per-axis divider (Auto, default on) | **not equivalent** | DPI on X/Y-capable mice | medium | SAR has one scale; the rules list one `sar_dpi_scale`; verifiers haven't ruled (`docs/verification.md:504` says "pending") |
| 3b | Divider 1 on a pitch-held axis (`main`) | **looser** (45–500× more pitch drift) | DPI | low | Worse snaps, not a rules issue |
| 4 | Remainder carry (`main`) | equivalent within 1 count | DPI | low | Same arithmetic as SAR; carry clears on every arm |
| 4b | Net-total divider (#1397) | not equivalent on reversals | DPI (closest to a sensor) | low-medium | Differs from `sar_dpi_scale`, which the rules name |
| 5 | Dividing counts during a load | **stricter** (divides more) | **NEITHER** | low in CM | No press; srconfigs arms later and only when opted in |
| 6 | Mini-snap maths | **not equivalent** (0.44° vs 2° steps, no ratio, `size` ignored) | CFG + DPI | low | Same kind of values, different numbers |
| 6b | Mini-snap pitch lock | **stricter** than srconfigs (srconfigs leaves pitch free) | CFG on `main`; **NEITHER** on #1397 (`hold`) | low on `main`, medium with `hold` | No DPI is 0; stock can't zero pitch (`m_pitch` is bounded) |
| 7a | Restore on a key, at the end of a route, at quit | equivalent (except `m_rawinput`) | CFG | low | — |
| 7b | Restore on restart and timer reset (#1358) | **looser** | **NEITHER** | **medium** | Automates a Functional change outside CM, during a run |
| 8a | Minor angle decay | equivalent | parity fix | low | Same site, same maths; Functional on the rules page |
| 8b | Small angle decay | equivalent (SP); split-screen player differs | **NEITHER** (not parity) | low by the rules | SAR applies it on Linux too |
| X | Held sensitivity 2^-13 (#1397) | not srconfigs' value | CFG | low | ≤1 ulp of the angle; no gain worth the change |

## Changes needed to match srconfigs exactly

1. **Auto-arm.** Add a row like srconfigs' `viewsnap_enable_on_load`, **off by default**, or
   remove auto-arm; under the user's standard, remove it. If it stays, arm at session or level
   start, as `sar_on_load` does, not at `map_loaded`. Map `viewsnap_enable_on_load` on SAR import.
2. **Restore on restart and timer reset.** Drop the #1358 event handlers. Restore only on Reset
   mouse, past the last step, at quit and on crash recovery. A player who wants it on restart can
   bind restart and Reset mouse to one key; that is stock-bindable and one press.
3. **Divider.** Default **Auto count divider off**, using one value on both axes (500, the Count
   divider row). Per step type, use srconfigs' formulas on both axes:
   - turn: `round(2 × 45.4545 / own_sens)`;
   - `set_sens` with a third argument: that value;
   - mini: `round(sens / own_sens)`.

   Keep the auto divider only if the user explicitly wants per-axis behaviour (DPI on X/Y mice).
4. **Remainder.** Clear the carry only when the scale changes, as SAR does. Otherwise keep
   `main`'s per-read semantics. Don't take #1397's net-total model if the goal is "exactly
   srconfigs + SAR".
5. **Pitch factor.** Use 0.022 (signed by `m_pitch`'s sign), not the raw `m_pitch` float. The game
   bounds it to ±0.022 without cheats.
6. **Locks.**
   - Yaw lock: `m_yaw 0`, already right.
   - Pitch hold: srconfigs' sensitivity 0.0001 **with the same divider on y as on x**, which
     restores srconfigs' drift level.
   - Don't use `CountDivider::hold` (#1397): it's neither DPI nor stock.
   - **No exact stock pitch lock exists.** `m_pitch 0` inverts pitch rather than locking it (REA,
     above).
7. **Mini-snaps.** Use srconfigs' algorithm: size default 2 (honour the 6th argument),
   ratio-matched `hsteps`, dP := dY when dP = 0 (pitch free), one divider
   `round(sens / old_sens)`. Remove the converter's lock for mini-snaps whose pitch doesn't turn.
8. **`m_rawinput`.** Save it at arm, set it to 1, and restore it in `restore()`. Stop forcing it at
   the first frame and when the feature is turned on.
9. **Held sensitivity.** Keep srconfigs' 0.0001 and `m_yaw = turn / 0.0001`. Revert #1397's 2^-13.
10. **Small angle decay.** Use the slot's player (as `GetPlayer(nSlot + 1)` does), or keep it as is
    for single player. Fix the "Not yet approved" help text, or the feature table, so the two
    agree. Under the user's parity standard, consider dropping the small patch.
11. **Next on attack.** Nothing to change; it doesn't exist. If wanted: a bind
    `+attack; Arm next snap` on one key is stock-bindable and legal (one Action command).

## Doc claims that are false on `main`

- **`docs/viewsnaps-plan.md:24`:** "saves … `m_rawinput` … and the count divider". It doesn't
  save `m_rawinput` (`viewsnaps.cpp:348-360`).
- **`docs/viewsnaps-plan.md:64-65` and `docs/verification.md:247-248`:** "arming refuses without
  [m_rawinput 1]". It sets it to 1 instead (`viewsnaps.cpp:317-324`).
- **`docs/viewsnaps-plan.md:88-92`:** "The client has no such fix". It does: `src/fixes/visuals/angle_decay.*`.
- **`docs/viewsnaps-plan.md:320`:** viewsnaps "stay `pending_approval`". They are `allowed`
  (`feature_table.h:232`). `verification.md:504` still says "pending".
- **`docs/verification.md:504`:** "a load arms only in Practice mode and challenge mode". The code
  is challenge mode only (`viewsnap_logic.h:47-49`).
- **`docs/viewsnaps-plan.md:60-61`:** "as SAR's `sar_dpi_scale` behaves". True except that the
  carry clears on every arm, and SAR has one value for both axes.
- **`src/features/settings/feature_settings.cpp:68-69`:** "Not yet approved for runs" for the
  decay rows, which are `allowed`.

## Not verified

- Whether the stock game reads the raw mouse between the level init and the session start (item 5).
- Whether `ClientCmd_Unrestricted` text queued from inside a bind runs in the same buffer pass
  (item 5).
- CRT `acosf` bit-equality between SAR's build and ours.
- Which vendor tools besides Logitech G HUB (HERO 2) and SteelSeries GG offer X/Y DPI, and the
  minimum DPI each allows.
- The float model in the "Extra" section approximates ApplyMouse with a plain subtraction. The
  game rotates through a matrix, and nothing here was run in game.

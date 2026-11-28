# Trigger files (mtriggers)

Custom split triggers ("mtriggers") split a single map into named segments. The client keeps
each category in a readable JSON file, `<map>.triggers.json`, and converts to and from SAR's
`sar_speedrun_cc_*` commands so the community set
([p2sr/portal2-mtriggers](https://github.com/p2sr/portal2-mtriggers), Unlicense) carries over
without loss. The code is in `src/features/triggers/`; `triggers.h` is the API.

## Where files live and which one wins

| Folder | What it holds |
|---|---|
| `<user data>/triggers/base/<map>.triggers.json` | The base set, installed from the client folder at every start (see [The base set](#the-base-set)) |
| `<user data>/triggers/user/<map>.triggers.json` | Your own sets and edits; never touched by the client |

When a map loads, the client reads the **user** file for that map if there is one, otherwise
the **base** file. A user file replaces the base file for that map as a whole; the two are
never merged. If the user file exists but can't be read, the error is reported and the base
file is *not* used instead, so a broken edit is noticed rather than silently ignored. A
category that covers several maps (`"maps"`) is written once per map, under each map's name.

## The base set

The client ships the community set from
[p2sr/portal2-mtriggers](https://github.com/p2sr/portal2-mtriggers) (Unlicense), pinned to one
upstream commit, in its own folder as `triggers/base/<map>.triggers.json` next to the core.

- **Making it.** `scripts/triggers_base.ps1` checks the upstream repository out at the pinned
  commit (in the ignored `.tools/portal2-mtriggers`), runs `tools/triggers_import` (built with the
  client) over it and rewrites `src/features/triggers/base/`. The tool runs every category file
  through `import_upstream`, which is `import_sar` plus each set's `source` (upstream, commit and
  the file's path upstream), and writes one file per map with `write_set`. To take upstream
  fixes, bump `-Commit` in the script, run it, update `THIRD_PARTY_NOTICES.md`, and commit the
  result. With that checkout present, the full-set test checks the shipped files are exactly
  what the importer makes of it.
- **Shipping it.** The build copies the folder next to the core, and `scripts/package.ps1` and
  `scripts/install.ps1` ship it with `ui/`.
- **Installing it.** At startup a worker thread (`BaseInstaller`, never the game thread) brings
  `<user data>/triggers/base/` up to the shipped set: a map's file is written when it is
  missing, can't be read, or comes from another commit than the shipped one. Files already
  current are left alone, and `triggers/user/` is never read or written. Maps loaded before the
  worker finished (only on the very first start) find their set from the next map load on.
- **When it fails.** If the base folder can't be made or a file can't be written, the sets in
  `triggers/user/` still load, and `p2sr_status` says why on its `triggers base:` line; when all
  is well that line reads `152 sets at a3c5992, 0 updated this start`.

Fetching newer upstream commits online, without a client release, is left to the trigger editor
task (3.13); `import_upstream` is the conversion it can reuse.

## The format

```json
{
  "version": 1,
  "name": "Doors",
  "maps": [ "mp_coop_doors" ],
  "default_action": "split",
  "conditions": { "categories": [ "cm" ] },
  "source": { "upstream": "p2sr/portal2-mtriggers", "commit": "a3c5992...", "file": "portal2/coop/01_team-building/01_doors.cfg" },
  "rules": [
    { "name": "Start", "kind": "load", "action": "force_start" },
    { "name": "Ground Blue", "kind": "zone", "center": [ 0, 0, 0.031 ], "size": [ 65536, 65536, 50 ], "angle": 0, "player": 0 },
    { "name": "Portal", "kind": "portal", "center": [ -10272.05, -544.03, 64.15 ], "size": [ 127.9, 1, 127.99 ], "angle": 0 },
    { "name": "End Trigger Blue", "kind": "entity", "target_name": "team_door-team_proxy", "input": "OnProxyRelay1" },
    { "name": "Flags Blue", "kind": "flags", "player": 0 },
    { "name": "End", "kind": "end", "action": "stop" }
  ]
}
```

### The set

| Key | Required | Meaning |
|---|---|---|
| `version` | yes | The format version; this client reads 1. A newer file is refused, not guessed at |
| `name` | yes | The category name, shown in the timer and used for PBs |
| `maps` | yes | Every map file name the category applies to (alias maps such as `st_a1_tramride` and `sp_a1_tramride`) |
| `default_action` | no (`split`) | The action of rules that don't set one |
| `conditions` | no | When the set applies: `coop` (`true` only in coop, `false` only in single player; absent for both) and `categories` (e.g. `["cm"]`; absent or empty for every category) |
| `source` | no | Where the set came from: `upstream` repository, `commit`, and `file` path inside it |
| `rules` | yes | The rules, in order; names are unique within a set |

Sets imported from portal2-mtriggers get `"conditions": { "categories": [ "cm" ] }`, because
that set only switches itself on in challenge mode.

### Rules

Every rule has a `name` and a `kind`, and may have:

| Key | Meaning |
|---|---|
| `action` | `start` (only when not running), `force_start` (start over even when running), `split`, `stop`, `pause`, `resume`; absent means the set's `default_action` |
| `player` | `0` (blue, or the first splitscreen player) or `1` (orange, or the partner); absent means either. Ignored when the event doesn't say which player it was (entity inputs) |
| `after` | The name of another rule in the set; this rule only fires after that one fired in the same run |
| `cycle` | `[ start, every ]`: the rule's tick moves forward to the next tick that ends a cycle of `every` ticks counted from `start`, as in SAR |

| Kind (SAR's name) | Fires when | Its keys |
|---|---|---|
| `load` (`load`) | The level starts | |
| `entity` (`entity`) | An entity receives an input | `target_name` and/or `class_name` (at least one), `input` (required), `parameter` (optional; when present it must match exactly). Names match exactly; a trailing `*` matches the rest of a name (`door_*`) |
| `zone` (`zone`) | A player is inside the box | `center` and `size` (three numbers each; size is the full width on each axis), `angle` (degrees about the vertical axis) |
| `portal` (`portal`) | A portal is placed inside the box | as `zone`, plus `portal`: `"blue"` (primary) or `"orange"` (secondary); absent for either |
| `jump` (`jump`) | A player jumps (the jump button goes down while on the ground) inside the box | as `zone` |
| `flags` (`flags`) | A player touches the challenge mode end flags | |
| `end` (`end`) | The level ends | |
| `crouch_fly` (`fly`) | A player crouch flies | |

A point exactly on a box's edge is outside it, as in SAR. Each rule fires at most once per
run; starting a run (or a new level) makes every rule ready again.

`crouch_fly` needs a crouch-fly event the engine bridge doesn't produce yet; until it does, the
matcher exposes `Matcher::crouch_fly( player, tick )` for whoever detects it.

## SAR's syntax

`import_sar` reads what the community set uses:

```
sar_speedrun_cc_start "Doors" map=mp_coop_doors action=split
sar_speedrun_cc_rule "Start" load action=force_start
sar_speedrun_cc_rule "Ground Blue" zone center=0,0,0.031 size=65536,65536,50 angle=0 player=0
sar_speedrun_cc_finish
sar_on_load cond "var:__mtriggers_enable=1 & map=mp_coop_doors" sar_speedrun_category "Doors"
```

- `sar_speedrun_cc_start` gives the name, `map=a|b` and the default `action`.
- Each `sar_speedrun_cc_rule` gives a name, SAR's type name, and `key=value` options:
  `targetname`, `classname`, `inputname`, `parameter`, `center`, `size`, `angle`, `portal`,
  `player`, `ccafter` (or SAR's own `after=<category> - <rule>`), `cycle=<start>,<every>`,
  `action`, and `map` when it equals the category's maps.
- The `sar_on_load cond "...map=..." sar_speedrun_category` hookup must name the same maps.
  `var:__mtriggers_enable=1 &` in it becomes the `cm` category condition.
- Anything else (another command, an unknown option, a rule for other maps than its
  category) is refused with its line number, never dropped silently.

`export_sar` writes a set back in the same form. Import followed by export gives the same
commands with the same options (their order may differ). Every category file in the pinned
portal2-mtriggers commit round-trips; the tests check the copies in `tests/data/triggers/`,
and the whole set when a checkout is in `.tools/portal2-mtriggers`.

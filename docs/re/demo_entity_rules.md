# Demo entity rules

How a watched demo's split rules on entity inputs are judged without a server, #1146. Format:
[README](README.md). Nothing is hooked and no signature or offset is added: the client reads
the map's BSP file and the demo, and follows what the engine does with them
(`src/features/demo_files/map_io.cpp`, `src/features/boards/demo_rules.cpp`).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/server.dll` (portal2) | `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` | image base `0x10000000` |

The copy in `research/rea/bin/1146/` was read with REA (Ghidra provider); the game folder was
only read. Evidence bundle: `research/rea/1146_logic_relay_refire.json`. The Linux
`server.so` wasn't read: the client uses no address from either, only the behaviour below.

## The map's entities (BSP)

A Portal 2 map (`<game>/{portal2,portal2_dlc1,portal2_dlc2}/maps/<map>.bsp`) starts with
`VBSP`, its version (21), then 64 lumps of four 32-bit words each: offset, length, version and
the length before compression (0: not compressed). Lump 0 is the entity text
(`{ "key" "value" ... }` blocks); an output's value is target, input, parameter, delay and
times, separated by ESC (`0x1b`), which is what tells an output from another key: a `math_counter`'s
is `OutValue`, not `On...`. Lump 14 holds the brush models, 48 bytes each: mins, maxs,
origin (three floats each), then head node, first face and face count; an entity with
`"model" "*N"` has model N's box around its origin, turned by the entity's `angles` (pitch, yaw,
roll, as the public SDK's `AngleMatrix`): the model lump holds it unturned, and the game turns the
brush's collision with the entity. A trigger in an instance placed at a quarter turn has its
model's x and y swapped in the world (#1458: Flings' `airlock_2-trigger_team_airlock`, model
-184..184 × -224..224 at `angles -0 -90 0`, fills the airlock between its walls at x -96..352,
y 112..480; unturned it reached 40 units past the airlock's entry wall, and a partner waiting
there never touched it). Every chamber's lumps 0 and 14 are
uncompressed; a compressed one fails closed (the rules it would judge stay unjudged).

## `logic_relay`'s refire

- **Module:** `server.dll`
- **Function:** `FUN_1019f200`, the relay's `Trigger` input; found by the `EnableRefire`
  string (`0x105f9eac`), referenced from it and from `FUN_10196f70` (another entity's input with
  the same pattern over 8 random outputs). Its other string, `"*** ERROR: logic_relay %s has been
  triggered but is awaiting refire. OUTPUTS WILL NOT BE FIRED!!!"`, names the class.
- **What it does:** when not disabled (`+0x38c`) and not waiting (`+0x38d`), fires
  `OnTrigger`, then: spawnflag 1 (only once) removes the relay; without spawnflag 2 (fast
  retrigger) it sets the wait and posts `EnableRefire` to itself through the event queue
  (`FUN_10114730`) with a delay of its outputs' longest delay (`FUN_10113bb0`) plus 0.001 s.
- **Used for:** a rule on a relay's `EnableRefire` (Portal Gun's "Drop Trigger") fires that
  long after the relay's `Trigger`: with outputs of no delay, the next tick.

## Timing

Outputs go through the event queue, which fires an event on the first tick at or past its
time; the client counts a delay of d seconds as ceil(d × 60) ticks and a delay of 0 as the
same tick. A trigger fires when the player's box (32 × 32 × 72 units from the feet, standing)
meets the trigger's; between two demo positions the crossing is placed along the line between
them. Checked against Portal Gun's WR (SAR demo, 166711), whose board segments came from SAR's
own timing: Door Trigger 306 ticks (board 306), Drop Trigger 579 (580), Portal Entry 838 (838),
Portal Passthrough 898 (898), Orange Portal Trigger 1211 (1212), End Door Trigger 1280 (1280)
(`tests/test_demo_rules.cpp: test_demo_rules_shipped`, with `P2SR_TEST_GAME` and `P2SR_TEST_DEMOS`).

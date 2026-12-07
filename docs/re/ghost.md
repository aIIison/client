# The ghost

What coop demos say about a run, for the ghost (#664). The ghost used to be drawn with the
game's player model (#665); since #806 it is a flat figure drawn by the client, and the
signatures that model needed are gone (see this file's history for the notes).

## Coop demos
What a board run's demo says about a coop run, for the ghost of the robot you play (#664). Read
from eight demos of new-board coop runs (Doors, Buttons; both players of each run) on 2026-12-03.
No signatures: this is demo protocol 4, the same on both OSes.

### Whose demo it is
Each player records their own view. The second command info of a packet (for a second splitscreen
view) is all zeros in an online coop demo, so one demo never has the partner's path. The boards keep
both players' demos, and `p1_is_host` says who was Atlas; about half of the older runs leave it null.

The demo itself always says. Its first sign-on packet holds two network messages:

| Bits | What |
|---|---|
| 6, then text | `svc_Print` (16) and the server's text ("Portal 2 Coop, Map: ..."), zero-terminated |
| 6 | `svc_ServerInfo` (8) |
| 162 | protocol 16, server count 32, two flags, 32, 32, class count 16, 32 |
| 8 | the recording player's slot: 0 the host (Atlas, blue), 1 the guest (P-body, orange) |
| 8 | the most players: 2 in coop |
| 32 | the tick interval (1/60 as a float) |

The slot agreed with `p1_is_host` in every demo that had both. `demos::recorded_robot` reads it.

### Where the run starts
A single player demo ends with its run and usually starts with it, within 3 ticks. Some start late,
when the recording began some way into the elevator (#716): of 1137 random demos from the old board,
about 80 start 9 to 203 ticks late. Their first position is where other runs' elevators are that many
ticks in (Laser Catapult: 128 ticks late, height -186; other runs are at -185 and -175 by then). The
ghost waits there until the timer reaches it. Four more demos are over 1200 ticks short: not the
whole run, so they play from their start.

A coop demo starts when its player has loaded in, and
the timer starts later: the Doors WR (374 ticks) has a host demo of 626 ticks and a guest demo of 421.
Both end with the run, within 3 ticks by the server tick in their packets. So the run is the last
`final` ticks of either demo (`demos::keep_run`).

# Ghosts from coop demos

What a board run's demo says about a coop run, for the ghost of the robot you play (#664). Read
from eight demos of new-board coop runs (Doors, Buttons; both players of each run) on 2026-12-03.
No signatures: this is demo protocol 4, the same on both OSes.

## Whose demo it is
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

## Where the run starts
A single player demo is as long as its run. A coop demo starts when its player has loaded in, and
the timer starts later: the Doors WR (374 ticks) has a host demo of 626 ticks and a guest demo of 421.
Both end with the run, within 3 ticks by the server tick in their packets. So the run is the last
`final` ticks of either demo (`demos::keep_run`).

# Demos and the demo viewer

A demo is a recording of a run that the game can play back. With **Auto demos** on (*Settings >
Client > Demos*, on by default) the client records every attempt for you and keeps your personal
bests forever. Other demos are kept up to **Demos to keep** (100 by default; 0 keeps them all). A
full game or chapter run's demos count as one. Demos are in `demos` inside your data folder (see
[Install](install.md#where-things-are)).

## The Demos screen

Open **Demos** from the main menu.

- The table lists **Map**, **Category**, **Time**, **Date** and **Size**. Personal bests carry a
  **PB** tag, a reset attempt shows "Reset" for its time, and a demo whose file is gone shows
  "Missing".
- **All demos** / **PBs only** (key **P**) filters the list. The arrows beside **Map** pick one
  map or "All maps" (left and right arrows).
- The card on the right names the demo, its file, **Time**, **Recorded (UTC)** and **Size**.

Buttons:

| Button | What it does |
|---|---|
| **Play** (Enter) | Watches the demo in the game. This screen comes back when it ends |
| **Open folder** (O) | Opens the demos folder |
| **Delete** (Del) | Asks "Delete this demo? The file is removed for good." and has **Delete** and **Cancel**. A PB demo asks again, "This is a personal best demo. Delete it anyway?", with **Delete PB demo** |

If a file is gone, **Delete** only removes it from the list.

### Verification

Every demo the client records carries verification data for the people who check runs: a
checksum of the whole file, which client recorded it (version, a checksum of its files, Run or
Practice mode and the run badge), the settings at the start and every change during the demo,
checksums of the game's script and pack files, and the timer's start, splits, pauses and finish.
It is written in the same layout SourceAutoRecord uses, so the tools verifiers already use read
it. The demo still plays in the game without the client.

The card's **Verification** block reads it from the selected file:

| Line | What it shows |
|---|---|
| **Checksum** | "Checksum matches", "Changed after it was recorded" (in red), or "No verification data" for a demo from elsewhere |
| **Client** | The client's version, the mode, and the run badge's status for the demo |
| **Settings** | How many settings differ from the defaults at the start, and how many changed during the demo |
| **Game files** | How many game files were checked |
| **Timer** | "Finished" or "Reset" with the time, the splits and the pauses |

## Watching other demos

- **Watch demo** (W) on the [run-finished panel](challenge-mode.md#when-you-finish) plays the
  demo of the run you just finished.
- **Watch PB demo** in the chamber browser plays your best run, from the boards when it is faster
  than the one on this computer.
- **Watch** on a row of a chamber's **Board** tab downloads and plays that player's run. On a
  coop run, each player's **Watch** plays it from their side. Downloaded
  demos use up to **Demo cache size (MB)** of disk (*Settings > Client > Leaderboards*), the least
  recently watched going first.

Watching a demo never changes your runs: the bar says "Watching a demo · nothing here changes your
runs".

Single-player demos play smoothly. The game runs single player in steps of two ticks, and a demo
that starts on the wrong tick of a step looks choppy, so the client lines it up first: right after
the demo loads it jumps back to the start once and takes one step a tick at a time. This takes a
moment, and the playback bar and the timer appear once it's done. Coop demos of online games
are evened out as they start: their recordings hold the network's unevenness, which would show as a
stuttering camera. The recording itself doesn't change.
Nothing is needed from you: it happens for every demo you watch through the client, and the game's
own settings are back as they were afterwards.

## Commands in demos

A demo keeps the console commands its recording ran and runs them again as it plays, so someone
else's demo could load their config, rebind your keys or change your sensitivity. The client stops
that. In *Settings > Client > Demos*:

- **Block demo commands**: **All commands** (the default) blocks every one, **The list** blocks only
  the commands on the list below, **Off** lets them all run. A demo's movement and other key commands
  (`+jump`, `-forward`...) and the few commands coop timing needs always run.
- **Blocked demo commands**: the list for **The list**, separated by commas. An entry blocks every command whose name
  starts with it, so `m_` covers every mouse setting. It starts with: `exec`, `bind`, `unbind`,
  `alias`, `host_writeconfig`, `p2sr_`, `sensitivity`, `m_`, `joy_`, `cl_fov`, `fov_desired`,
  `volume`, `snd_musicvolume`, `fps_max`, `connect`, `disconnect`, `quit`, `exit`, `toggleconsole`,
  `showconsole`, `con_enable` and `sv_cheats`. **Reset** brings it back.

This works for every demo, also ones the game plays itself, and only while a demo plays, so it's
fine during runs. On Linux it isn't there yet: it comes with the aligned start.

## The timer while you watch

A challenge mode demo shows the challenge mode HUD the way the run looked live: the timer counts
the run's time, each split appears when the demo reaches it, and the comparison you picked (*Compare
against*, see [Timer and ghost](timer-and-ghost.md)) stays on screen with its deltas. The timer
follows the demo itself, so it stays right when you pause, change the speed or jump forward or
back. Going back clears the splits the demo hasn't reached yet.

- For your own demos the final time is the attempt's time. For a board run it is the demo's
  length.
- Splits come from the chamber's split triggers. A chamber whose splits need more than zones (a
  button, a portal) shows the time and the final comparison, without splits.
- A watched run is never saved: it doesn't count as an attempt, a PB or a gold.

## The HUD while you watch

The HUD shows the recorded run: speed, position, angles, velocity and inputs come from the demo, not
from you. A demo doesn't say when the player stood on the ground, so the jump stats and strafe sync
show "—", and the coop connection stays hidden. A demo started from the console shows "—" for the
player's values.

To see only the game, press **H** (or **Hide UI** in the playback bar). The demo plays on, the bar's
keys still work, and **H** brings everything back. So does the end of the demo.

To keep the HUD but hide the playback bar, press **C** (or **Hide bar**). **C** brings the bar
back; **H** still hides everything, and brings back the HUD without the bar. Both are also on the
Binds page under **Demos**, for a key of your own.

## The playback bar

While a demo plays, a bar at the bottom shows its title, the elapsed time and the length, with a
seek bar you can click. The buttons:

| Button | Key | What it does |
|---|---|---|
| **Start** | R | Back to the beginning |
| **-5 s** | Left arrow | Back five seconds |
| **Play** / **Pause** | Space | Plays or pauses |
| **+5 s** | Right arrow | Forward five seconds |
| **Frame** | F | One frame forward |
| **Slower** / **Faster** | Down / Up arrow | Changes the speed, shown between them |
| **Blue: name** / **Orange: name** | B | A coop run from a board: switches to that player's side |
| **Hide bar** | C | Fades out only the bar; the HUD stays. **C** brings it back |
| **Hide UI** | H | Fades out the bar, the HUD and notices; **H** brings them back |
| **Stop** | Esc | Ends the demo |

Going back keeps the bar up and shows where the demo now is.

Switching sides goes on from the same moment, paused or not, at the same speed. The other player's
demo downloads while you watch; if it isn't there yet, the run plays on until it is, and the bar
says so. If it can't be downloaded, the side you are on stays.

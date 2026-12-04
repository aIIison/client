# Challenge mode

Challenge mode is the client's main feature: a chamber browser, a timer that counts the game's own
ticks, instant restart, automatic demos and a ghost of your PB.

## Your times from the boards

The first time the client starts with your Steam account, it reads what the boards already know of
you, so nothing starts empty: your personal best on every challenge mode chamber, each chamber's PB
history and, from your board runs that have splits, your best segments (golds). A short message
says when it starts and what came in. It runs in the background, a little at a time, and only reads
from the boards: nothing is ever sent to them. If the boards can't be reached, nothing is changed
and the next start tries again.

Imported times are marked as from the boards: the chamber browser says **From the boards** under
such a PB, and the PB history lists them with your local ones. A run you play that is faster still
becomes your PB and your gold, as always. To read your data from the boards again, for example
after a new PB on another computer, use **Import my times** in *Settings > Client > Leaderboards*.
Switching **Leaderboards** off stops an import that is running.

## The chamber browser

![The challenge mode browser](../images/guide-challenge-mode.png)

Open it from the main menu with **Challenge mode**.

**Choosing a chamber.** The **Chapter** pills (1 to 9) and the **Coop** pills (1 to 6) switch the
list. The table shows each chamber's **#**, **Chamber** name, your **PB**, the world record
(**WR**), your **Gap** to it and your **Attempts**. Above the table, **Sum of PBs** adds up your
bests and **Completed** counts the chambers you have finished. Type in **Search chambers** to find
a chamber across every chapter.

The times of a chapter show together once the boards have answered, and stay as they are while you
look at them. A newer answer shows the next time you open the chapter.

**The panel on the right** shows the selected chamber. Its four tabs are:

- **Your runs**: your personal best, the world record, your gap to it and your board rank, a chart
  of your last 16 finished attempts with their median, this session's attempts and the segments
  you reset in most.
- **PB history**: your personal bests, newest first, from the boards and from this client.
- **Stats**: every attempt this client has kept of the chamber. **Attempts**, **Finished** and
  **Finish rate** count run and practice attempts alike. **Average** is the average of your last
  64 finished runs (at most) and **Best time** your best finished run, both from Run mode only.
  **Where attempts end** shows each reset attempt by the split it was heading for, with a bar,
  the count and its share; the segment you reset in most is highlighted.
- **Board**: the chamber's leaderboard, with your place. Each row has **Compare** (make this run
  what your splits compare against, see [Timer, splits, comparisons and the
  ghost](timer-and-ghost.md)), **Watch** (play its demo, see [Demos](demos.md)) and **Video**
  (opens its page in your browser). A coop run shows both players, Atlas in blue above P-body in
  orange, each with a **Watch** for the demo from their side; on older runs, where the boards don't
  know who hosted, they have no colour. A download shows its progress with a **Cancel** button. The
  tab only appears when the boards know the chamber.

Below the **Your runs** and **PB history** tabs are four rows you can change without leaving the
page:

| Row | What it does |
|---|---|
| **Ghost** | Race the run your splits compare against |
| **Auto-restart when behind** | Restarts once you fall behind PB pace |
| **Record demo** | Saves every attempt, keeps PBs forever |
| **Compare against** | What your splits are measured against |

They are the same switches as *Settings > Client* ("Ghost", "Restart behind PB pace", "Auto demos",
"Compare against").

**Buttons.**

- **Play** (Enter) starts the chamber in the current mode. For a coop chamber it opens the
  [coop lobby](coop.md) to invite a partner.
- **Practice** starts the chamber in [Practice mode](practice.md).
- **Watch PB demo** plays your best run's demo: the one on the boards when that run is faster than
  the PB on this computer, which is downloaded first, else the one on this computer. The demo's title
  says which. Offline, you get the one on this computer.

Keys: the up and down arrows pick a chamber, left and right change the chapter, **G** toggles the
ghost, **B** opens the board, **Esc** goes back.

## Playing a chamber

The timer starts and stops by itself, from the game's ticks. Press your **Restart** key
(Binds > Run; R by default) for an instant new attempt, or use **Restart chamber** in the
[pause menu](menus.md#pause-menu). Every attempt records a demo while **Auto demos** is on; your
PBs are kept forever.

If **Restart behind PB pace** is on, the client restarts for you once you are behind your PB by the
**Auto-restart margin** (0.5 seconds by default, set in *Settings > Client > Challenge mode*).

## When you finish

![The run-finished panel](../images/guide-run-finished.png)

The client's own run-finished panel replaces the game's scoreboard. It shows:

- your **Final time**, with a **New PB** tag when you beat your best, and your **vs PB** gap
  and **Previous PB**,
- **Sum of best**, the **World record** and your **Board rank**,
- each split with its time and possible time save; one where you beat your best segment (a gold)
  lights up as the panel opens,
- **Golds**, the splits where you beat your best segment,
- whether the run was **Saved**, or **Not saved** with the reason (for example you were in
  Practice mode, see [What counts as a legal run](legal-runs.md)),
- what happens with the boards, for example "The game submits it to the boards" or "Not submitted
  to the boards". The client holds back the game's own submission for a run that doesn't count.

Buttons: **Restart** (R), **Next chamber** (N), **Back to chamber list** (B), **Watch demo** (W).
Left and right choose, Enter selects, Esc closes.

In coop, a guest sees "Your host's time", since the host's game times the chamber.

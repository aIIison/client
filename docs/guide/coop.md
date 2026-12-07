# Coop

![The coop lobby](../images/guide-coop-lobby.png)

The client has its own coop lobby in place of the game's. You host, invite a friend, and start
together. Your partner does not need the client: you can play with someone on the stock game. When
they have the client too, you also share the timer and splits (*Settings > Client > Challenge
mode > Coop link*).

Coop loads show the client's loading screen only: the game's coop loading videos (the robots
shown while you wait for your partner, while you join and between levels) don't play.

## The lobby

You reach it from **Play** on a coop chamber in [Challenge mode](challenge-mode.md) (the Coop
pills), or from **Play** on an online coop category on the [Fullgame screen](fullgame.md). The
button on the left says **Back** and, once you are in a session, **Leave**.

- The top right switch picks **Challenge mode**, **Practice** or, for a campaign run,
  **Fullgame**.
- The **Course** pills (1 to 6) and the chamber table (**#**, **Chamber**) pick the chamber. For a
  campaign run the table is replaced by "Campaign run: <category>".
- The card on the right says whether **You host** or **You joined** (or "No lobby yet"), the map,
  and a status line, and has two rows: **You** and your partner ("Waiting for a partner" until
  one joins), each with a **Ready** tag.
- **Invites** lists invitations you received, each with **Accept**.
- **Invite a friend** lists your online Steam friends ("In Portal 2" or "Online") with an
  **Invite** button each. **Steam overlay** (I) opens Steam's friends list instead, and **Refresh**
  (R) reloads the list. With nobody online it says "No friend online: invite through the Steam
  overlay".
- **Create lobby** (Enter) makes the lobby. **Start** (Enter) is available once both players are
  ready. A guest sees "Waiting for the host" instead.
- **Leave lobby** closes it.

Keys: the up and down arrows pick the chamber, left and right the course, **Tab** the mode, **I**
invites, **Esc** leaves.

## Accepting an invite

You don't need the Steam overlay or the coop lobby to take a friend's invite. When one comes in, a
notice says who sent it, and a **Coop invite** card shows in the top right of the main menu and
the pause menu: "<friend> invited you to play coop", with **Accept** and **Dismiss**.

- **Accept** joins your friend's session, as accepting in the overlay does. In a map you leave it
  for theirs.
- **Dismiss** hides the card. The friend's next invite shows again.
- A friend who invites you several times shows once, with their newest invite. If several friends
  invite you, the newest shows first and the next one after you accept or dismiss it.

## The host picks

Only the host chooses the chamber. A guest who tries sees "The host picks the chamber", and the
host starts the chamber.

### Select chamber in the pause menu

Once you are playing, **Select chamber** in the [pause menu](menus.md#pause-menu) changes the
chamber without a new invite. In coop only the host can use it; for the guest it is greyed out and
says so. The host picks, and both of you end up in the new chamber.

## Resetting coop progress

The speedrun rules ask for a full reset of your coop progress before an online coop run. A
campaign run's lobby has a **Coop progress** card for it, with a **Reset progress** button, so you
never need the console.

Because it **wipes everyone's coop progress for good**, the first press only asks. A panel says
"This resets the coop progress of everyone in this game, your partner included: every course and
taunt is locked again. It can't be undone." Only its **Reset for everyone** button does it;
**Cancel** (Esc) backs out.

How it goes:

1. The host presses **Reset progress** and confirms.
2. With a partner in the lobby, the run's first map loads for both of you, the reset runs, and a
   partner on the client confirms it. Alone, it resets in a splitscreen game of its own.
3. The menu comes back, the lobby hosts the run again and invites your partner again.

The card shows the state ("Progress reset" per player). A stock partner is reset by your game
too, but can't confirm it, and the lobby says so. Your own progress isn't restored afterwards.

A run can still start without it. The lobby then says "Started without a progress reset: online
coop runs need one first".

## Swapping who hosts

When you both use the client, you can swap who hosts without leaving the game's own flow. You
both press the same thing: **Swap host** in the [pause menu](menus.md#pause-menu) of a coop map
(or a key bound to `p2sr_coop_swap_host`). The swap starts as soon as both of you have pressed it.

- Whoever presses first sees the entry turn into **Cancel host swap** ("Waiting for ... to press
  Swap host too"); pressing it again takes the press back.
- The other player gets a message saying their partner wants to swap, and their entry still says
  **Swap host**, with a note that the partner pressed it. Pressing it starts the swap.
- Not pressing is a no: a press nobody answers lapses after a minute, and nothing changes.

Once both of you pressed it:

1. The run or attempt that was going ends as a reset. Nothing of the swap counts as run time.
2. The player who becomes host leaves the session, creates a new one from the menu, the same
   session the stock **Play with a friend** creates (the campaign, or challenge mode on the
   chamber you were in), and invites the other player. Its lobby opens.
3. The former host's game closes its session and joins the new one from that invite.
4. The new host presses **Start**. From then on they really host: their game runs the server, they
   own the session and play Atlas, as if they had started from the main menu and invited you.

The entry only shows when it can work: both players on the client (a version with the host swap),
an online session from the game's lobby in campaign or challenge mode, and the coop link on. It
never shows with a stock partner or in splitscreen.

If something goes wrong halfway, nobody is left without a host. A press taken back, one that
lapses, or the connection dropping before anyone left just calls the swap off. If the new session can't be
created, or its invite never comes, the former host hosts again and invites the other player back.

### Trying it out

You need two Steam accounts that are friends, both on the client: two computers, or a second
account on this one (see [testing real coop](../testing-coop.md); two copies on one account can play
coop but can't swap, since the swap goes through a Steam invite).

1. Host a coop chamber from the coop lobby and invite your partner. Start it.
2. As the host, press Esc and pick **Swap host**. It turns into **Cancel host swap**. Pick it again:
   the press is taken back on both sides.
3. Press **Swap host** again. On the partner's computer a message appears; press Esc there: the
   menu has **Swap host** with a note that you pressed it. Wait a minute without pressing: the
   swap lapses, and both of you stay in the chamber with the host hosting.
4. Press **Swap host** on both sides. Both games leave the chamber. The partner's game shows its
   coop lobby, now as host, with you joining. Press **Start** on the new host's side.
5. Check that the lobby card says **You host** on the new host's side and **You joined** on the
   other, and that the new host plays Atlas once the chamber loads.
6. Do the same with the guest pressing first, with both pressing at about the same time, with a key
   bound to `p2sr_coop_swap_host`, and once in a campaign session from the Fullgame screen.

## The partner's respawn and drop

When you host and your partner uses the client too, your partner (orange) respawns and drops on
the same ticks every attempt. Orange appears 6 ticks before you, and the drop from the tube
always takes 71 ticks. Without it, both depended on orange's connection. Above 200 ms ping, the
game holds still for a moment while orange's demo starts, so the drop isn't cut into. During that
moment there's no pause screen, board or menu. It is always on, there's nothing to set, and it
counts in runs. With a partner who doesn't use the client, coop plays as the stock game.

## In the HUD and the finish panel

The [HUD](hud.md) works for the host and for the guest (orange). The timer shows your partner's
delta when they use the client too.

A checkpoint both players have to reach is one row. Its time is the later of the two, and the line
under it says when Blue (Atlas) and Orange (P-body) each got there. The PB, the golds and the sum of
best count these checkpoints.

A guest's run-finished panel shows "Your host's time", since
the host's game times the chamber.

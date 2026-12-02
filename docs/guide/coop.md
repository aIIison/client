# Coop

![The coop lobby](../images/guide-coop-lobby.png)

The client has its own coop lobby in place of the game's. You host, invite a friend, and start
together. Your partner does not need the client: you can play with someone on the stock game. When
they have the client too, you also share the timer and splits (*Settings > Client > Challenge
mode > Coop link*).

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

## In the HUD and the finish panel

The [HUD](hud.md) works for the host and for the guest (orange). The timer shows your partner's
delta when they use the client too. A guest's run-finished panel shows "Your host's time", since
the host's game times the chamber.

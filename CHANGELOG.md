# Changelog

What changed for players in each release, newest first. Keep it short: one line per change a
player would notice, grouped as **New**, **Changed** and **Fixed**. Internal work (refactors,
tests, docs) isn't listed. A PR that a player would notice adds its line under **Unreleased**, and
cutting a release gives that section its version (docs/releasing.md, "Cutting a release"); the
release notes have it after the install steps, and a tag without a section fails the release.

## 1.0.0

**This is the first full release. The verifiers approved the client, so you can use it for your runs.** What follows is new
since 0.1.0-beta.19.

**New**
- **The client can submit your runs to the boards**, with their demos: single player challenge mode, when a run beats your
  time there. Link your account and turn on *Submit runs to the boards* in *Settings > Demos & boards*. Set it up in the
  checklist before? Then it's on as soon as your account is linked. Unverified runs go too, with a modpack for example.
- **Practise the full co-op run from any chamber.** With *Challenge mode* off, the Practice screen's recorded partner plays
  that route with you, on to the end of the course.
- In practice, *Select chamber* opens the Practice screen in single player and without a recorded partner too.
- The Practice screen has the same search as Challenge mode, with Ctrl+F.
- The console counts a message that comes again and again instead of filling up with it, and long messages fold: click
  the button after their first line.
- The console can hide messages you don't want to see, by rules as in SAR.
- **Go on after a lost connection.** When an online co-op run loses a player, the lobby can go on with the run's level. Such
  a run is marked *Reconnect* and doesn't count as a PB.
- When a chamber has a viewsnap for your run, a card says so.
- **Take over the world record at any moment.** Drag along the run's timeline on the Practice screen: it shows the speed, and
  marks portals, doors and cubes. You see 1 second of the run before you play, not 2. *Select chamber* in practice offers it
  too.
- **The community's verified modpacks are approved for runs**, by the same checksums as in SAR. Any other modpack still
  makes a run unverified.
- The SAR import can bring all your aliases, not only the ones bound to a key.
- The startup film asks whether you want instant savestates again, when your last game had them. *Start for runs* is
  picked first.
- A run's demo that lacks some of its verification data says so, and its card in *Demos* has a *Data* row.

**Changed**
- **The client updates to full releases only.** For betas too, turn on *Test versions too* in *Settings > General*.
- **Linux: far more frames per second**, 57% more in our test. Systems with an older C library gain less.
- **Low latency does far more.** With vsync at 60 Hz the input delay goes from 51 to 5 ms, and it also helps when the
  graphics card is the limit.
- NVIDIA Reflex and AMD Anti-Lag 2 work together with Low latency, and also with it off.
- The HUD's input delay counts from your key press, so the number changes with your FPS cap.
- **Fewer slow frames in a run:** at the first portal, at splits, and in the first lap after a load.
- Split screen and the partner's view run more evenly.
- The menus no longer hitch when you drag a slider, change chamber or tab, or open a page. The Workshop no longer stalls
  while it loads names.
- The SAR import's list no longer lags.
- *Select chamber* in the pause menu shows only the chambers of the game you are playing, single player or co-op.
- Practice that you start from *Full game* ends when you go back out: you are in Run mode again.
- *Settings* opened from the pause menu shows your game behind it.
- **Click a setting, then change it with the mouse wheel or the arrow keys**, sliders included. Scrolling through a page
  changes nothing. The volumes go in 1% steps up to 10%.
- With another plugin or a native mod that isn't the client's own, the run badge says *Run isn't legal* instead of
  *unverified*. Such runs never counted.
- When a HUD number gets shorter or longer, everything around it moves smoothly at once.
- **The crosshair and the portal indicator have one switch each:** on from the start in the game's own look, *Portal 2*, and
  off hides them, the game's too. Settings shows only what the chosen style uses. Your setup is kept.
- **The crosshair page shows your crosshair over pictures of the game**, a bright room, a metal wall and a dark place, and
  every setting for it is in sight.
- *Settings > General > About* opens the folder with your settings, demos and mods.
- HUD panels have the same space at both sides.
- While your times come in from the boards, every menu shows how far that is. Quit in the middle, and the next start goes
  on where it stopped.
- A restart no longer makes a menu sound.
- **Co-op runs start faster**, with one load. *Reload level* restarts only the level, not the run.
- The co-op lobby's friend list refreshes by itself.
- Shorter waits when the game starts, on the Workshop page and for downloads.
- The Practice screen no longer lists Tube Ride and Long Fall, where there is nothing to play.
- The game starts about a second earlier.
- **The recorded partner gets through the whole co-op run**, also after you fall, die or come late.
- **The menus' backgrounds are sharp and have new colours.** The chambers' pictures have the new colours too.
- The *Full game* screen's background changes by itself and fits the category. The *Moving background* setting is gone.
- A workshop map with a large picture has a sharp background. One with only a small picture has a soft one.
- A full game run always has the game's portal funneling on, also when your own setting is off.
- **Linked your boards account before? Link it again.** It takes a key from board.portal2.sr now.
- The message after an instant save says how long it took.
- Linux: the first instant save takes a third of the time.

**Fixed**
- A long list, such as what a search in Challenge mode finds, scrolls along with the arrow keys.
- **A coop run starts without leaving the session.** The progress reset before it threw both players back to the menu, and
  your partner had to be invited again. Now the run starts as soon as both of you are reset.
- **Your partner's reset is confirmed.** Their client's answer never reached the host, so a reset took 12 seconds longer
  and ended with "Couldn't confirm your partner's reset". Your partner is now told about the reset too.
- **A taunt with your partner no longer ends the game.** At high frame rates the game could throw the host back to the menu
  when both robots taunted together, as in the levels that make you taunt. Both of you need this version.
- A partner who has seen the coop credits can be confirmed as reset, and *Restart* works for them as the host.
- **Restart on a mouse button works at every press.** Now and then it needed a second one after a load, and so did any
  other action on a mouse button.
- **Restart works for both of you at any time.** It waits for a partner who still loads, and the run restarts once when you
  both press it.
- A coop level starts for a partner on a bad connection too. They could be stuck while the level waited.
- Online, both players keep hearing each other after many levels, and a guest who loses the host keeps the finish.
- **Online, the host goes back to the co-op lobby by itself when the partner is gone**, and can go on from there. It stayed
  alone in the level before.
- Online, a guest's *Restart* and *Reload level* no longer say that they didn't work when they did, and one pressed during
  a load isn't lost.
- Online, the guest's time stops while the host loads, and its demos of one run stay together.
- A portal shot no longer crashes Finale 3 after a loaded save.
- Motion blur stays off when you turn it off.
- A mouse move under the loading screen no longer turns the view at the level's start.
- **The recorded partner no longer crouches in the middle of a jump** in which its run stood.
- **The recorded partner waits in front of an end door** until it opens. It got stuck inside the shut door and exploded
  there again and again.
- **The recorded partner waits for your throw** on Team Retrieval and catches it. It took the ball out of your hands.
- **The recorded partner waits for you where you push each other along**, as on the way to the end doors of Laser Crusher
  and Cooperative Polarity. It used to walk on alone. In Adaptive.
- Slanted text, boxes and lines in the menus are sharp and smooth.
- The startup film is sharp on screens larger than 1080p.
- A selected row stays readable under the mouse, and *Settings*, *Demos* and *Full game* open without their last picture
  showing through.
- A long name on the HUD's timer no longer cuts off the "(WR)" after it.
- No cursor shows over the startup film, and the loading cursor no longer stays in the menu.
- With instant savestates the game drew on one processor thread only, which cost frame rate.
- A demo names the crosshair pictures you played with, not the files as they are when it opens.
- Linux: the recorded partner no longer explodes at an end door, and an online host keeps hearing its guest's settings.
- The game no longer freezes for a moment now and then while the client writes its log.

## 0.1.0-beta.19

**New**
- **A short checklist at the first start**: SAR import, LiveSplit's splits, your boards account, your speedrun.com name
  and the HUD. Already have the client? Open it in *Settings > Import*.
- **Link your boards account** in *Settings > Demos & boards*, with SAR's key or a new one. The client doesn't submit
  any runs yet: that stays off until the boards approve it.
- In split screen practice, a one-tick hop on a button as Orange is a button stick, as it is online.
- In practice with a partner, *Select chamber* opens the Practice screen, so you can change robot, timing or partner.
- A pin of the running game starts the client, with its film and updates. Unpin and pin it again if you get two buttons.

**Changed**
- **A full co-op run with a recorded partner can be finished**, as either robot. The partner waits when you are late and
  goes back for you after a fall. It can still get stuck in a few levels after you fall or die; that's being worked on.
- The client always draws through its own newer DXVK, so that switch is gone.
- In Settings, angle decay is with the viewsnaps, the startup film's volume is under Audio, disk space is under General,
  and all performance fixes are in one section. What you had set stays.

**Fixed**
- The ghost moves with modpack player models instead of standing with its arms out, and it looks airborne in the air.
- Long chat messages have a background behind every line and no longer overlap.
- Linux: the game no longer crashes now and then in its first second, and a start that fails says why.
- Linux: the window is back in its place after borderless and fullscreen.
- Sliders and dragging in the menus keep up with mice that report very often. On Linux they could lag.
- Linux: updates install during the startup film on systems without a 32-bit libcurl too.
- Linux: GNOME's search lists the client before its safe mode.

## 0.1.0-beta.18

**New**
- **Go to hub** is in the pause menu in coop, below *Select chamber*. It takes both players there.
- A coop load that hangs has a **Leave** button after 10 seconds, or press Esc. The console key works there too.
- Betsrighter and CFG are chosen on the chapter's page under *Full game*, over Play, and the PB and runs there follow
  the choice. They are no longer in Settings.

**Changed**
- In coop, a full game run asks before it starts when either player's progress isn't reset.
- The SAR import says why nothing changes, and *Show skipped* goes right to what can't come over.
- A demo that can't play says why.
- The HUD's top right moves down while the game shows its "Connection Problem" warning.

**Fixed**
- Linux: voice lines play, and the game starts, on systems without the old libraries it needs.
- Splits are the right robot's when you play Orange. Times saved before this stay as they are, so an old gold may be
  Blue's.
- Orange's ghost from a coop demo is no longer up to a tenth of a second off.
- *Watch* works from a chamber's own board while your attempt is being recorded.
- The full game timer no longer shows on maps that its category doesn't have.
- Menu backgrounds no longer turn white after half a minute.
- No more yellow walls when a take over starts with a longer lead-in.
- Importing from SAR no longer puts your viewsnaps back to srconfigs' own.

## 0.1.0-beta.17

**The client has a new look and a startup film.** The update is about 90 MB this time instead of 13, mostly for
the film. Nobody has seen either on a real Linux desktop yet, so if you play on Linux, please tell us how they look.

**New**
- **A new look** for every menu, Settings and the HUD: sharper, with larger names and times and more room. The main menu
  changes between Portal 2's own pictures, and every chamber has a new picture.
- **A startup film** plays while the game loads and leads right into the menu. It also plays when you switch instant
  savestates on or off. Its volume is in *Settings > General*.
- **Updates install while the film plays.** From this version on, you start the client once and have the newest version.
- **Practise a full coop run with a recorded partner**: *Full game*, *Cooperative: All Main Courses*. Start at any
  level, as Blue or Orange. It isn't finished: the partner gets stuck in a few levels, and Course 5 is untested.

**Changed**
- What to race is three buttons now, in the chamber panel and on the finish screen: PB, WR or Golds.
- Boards have demo buttons only, no video buttons. The demo and Compare buttons are always in view.
- The main menu no longer lists your recent PBs and the session.
- *Record every attempt* is only in Settings, under Demos.
- In the pause menu the HUD fades out, and the Portal 2 logo no longer shows behind it.
- Right-clicking another setting while a setting's menu is open opens that setting's menu.
- The recorded partner spares the portals you still need when you are late, and gets through more timed doors.
- When *Reset progress* in coop leaves finished maps, Restart no longer starts the run, and the lobby says what to do.

**Fixed**
- Solo Co-op can no longer save coop maps you haven't finished while a coop lobby or an invite is open.
- A full game run keeps its time when a recording starts in the middle of a level.
- A coop full game run counts the chambers its category asks for, also after a trip through the hub.
- Linux: a chamber's time and splits no longer clear right after you finish it in coop.

## 0.1.0-beta.16

**This version is mostly for Linux.** If the client never started for you there, it can't update itself: run the install
command again. We couldn't try everything, such as NVIDIA cards and two monitors, so please tell us what doesn't work.

**New**
- **Karaoke subtitles** for practice: the words fill as they are said, so you can hit a dialogue cue without sound. Turn
  them on in the HUD editor's Practice layout. Only the English voices have times.

**Fixed**
- Linux: starting from the applications menu starts Portal 2.
- Linux: the client starts on Ubuntu 22.04, Linux Mint 21, Debian 12 and anything newer.
- Linux: the mouse cursor shows in the client's menus.
- Linux: a Steam installed as a Snap is found, and the client's folder may have spaces in its name.
- Linux: installing into a folder you picked, and removing the client from it, leaves every other folder alone.
- Linux: a download that hangs can be cancelled.
- Linux: deleting a workshop map always deletes its file.
- Linux: Chinese, Japanese and Korean names show with more system fonts.
- Taking over again after your recorded partner fell no longer crashes the game.
- A chamber's Board tab no longer stays on "Loading the board" at the first start.
- In Solo Co-op, *Load delay* no longer goes back to zero when a level restarts.
- Deleting a run that beat an imported best segment brings the imported one back.
- Your brightness still works when the game can't switch to fullscreen.
- Nothing jumps when you switch the file in the LiveSplit import or the filter in Workshop.

## 0.1.0-beta.15

**Swapping hosts works differently now and hasn't been tried between two PCs yet.** Both of you need this version.
Please tell us if you don't end up in the same map.

**New**
- **Favourites** in Settings: right-click a setting and add it. They are on a page of their own, first on the left.
- The Inputs element on the HUD shows your use key.

**Changed**
- Swapping hosts is one loading screen: the same map starts again with the robots swapped, and nobody presses Start.
- *Select chamber* in the pause menu stays in the game everywhere: in Practice and in workshop maps too, you pick the
  next map over the paused one.
- The recorded partner always plays the world record. It used to play the run your splits compare against, which could
  be your own PB.
- The right-click menu in Settings opens at the mouse and never covers its setting.
- The searches on the keyboard picture, for a custom action's step and in Session settings read descriptions too.
- Rushing to a takeover's point or a coop run's start is faster, also with a frame cap.
- Numbers and words are written the same way on every screen, such as "3 / 1,200" and "Not bound".
- Notes and buttons that used to appear or go at once fade.

**Fixed**
- The game could crash at the start of a map, in rare cases, while the client asked the boards for something.
- No sped-up sounds at the start of a rush.
- A finish rate says "<1%" or ">99%" where it used to round to 0% or 100%.

## 0.1.0-beta.14

**Check your full game PBs if you played with beta.12.** A full game or chapter run that you left open could be
finished by another map, such as a chamber in challenge mode, and was saved as a PB no real run can beat. This version
doesn't do that any more, but it can't tell which saved runs are false. Delete them under *Full game > Your runs*: your
PB, splits and golds are then worked out again from the runs that are left.

**Playing workshop maps with a partner over Steam is new and hasn't been tried between two PCs yet.** Please tell us what
doesn't work.

**New**
- **Workshop** in the main menu: find, download, play and delete workshop maps for one or two players, without
  subscribing. Each map shows its description, rating, comments and your PB.
- Coop workshop maps, in Solo Co-op or online. Your partner sees the map in the lobby and gets it with one press; a
  partner on the stock game gets it by itself.
- Workshop maps have a time, a PB, demos, and a panel at the end with Restart and Next map.
- Workshop maps go by their names everywhere, and the loading screen shows the map's picture and author.
- Delete one of your own full game runs. Its demos stay.
- A setup on Windows, and one command on Linux, install the client without extracting anything.

**Changed**
- Instant restarts in Practice are instant from the first one after a load. With *Wait after a restart* set, you can move
  at the same tick each time, at any frame rate.
- In Solo Co-op, an instant restart begins where the robots drop, without the wait in the tube.
- A full game run that skips one of its maps still runs to its end, but isn't saved. The client says why.
- The full game board loads whole and says how many runs it has.
- Restart and Reload level work in every workshop map, whatever full game category is picked.
- The HUD shows the names of chambers without challenge mode.
- *Game's own timer* is under *Settings > HUD & crosshair*.
- Every demo of a full game run says which run it belongs to and has the splits so far.

**Fixed**
- Only a full game run's own maps count, split and finish it, in single player and coop.
- A full game run's demos have its real finish or reset, once, and no reset at the first map change.
- In online coop, the guest gets the host's splits and times after the first map change too.
- Every row on the Demos screen leads to its demo, and a run's folder holds only its own maps.
- A demo that can't be saved at once is kept, also after a crash, and tried again. A notice says so.
- A screen's keys work again after you close the one over it, however often you open it.
- Linux: updating by hand while the game runs can't crash it.

## 0.1.0-beta.12

**Two bugs in every version up to beta.11 that you should know about:**
- With the default settings, a full game or chapter run over more than one map was marked "not legal"
  and wasn't saved. Such a run can't be brought back; only its demos are left, with its time in the
  folder's name.
- With Chapter 2 to 9 picked as the full game category, a challenge mode attempt at that chapter's first
  chamber had no damage (and crouch fly in chapter 9), as a chapter run does. The client can't tell which
  of your saved times had it, so it doesn't change them.

**If you start it on Linux with `p2sr %command%`,** a version up to beta.11 may not be able to update
itself. Start the client once from the applications menu, or run `install.sh` from this package.
On Windows, the update to this version can say once that the client's folder can't be written. It tries
again at the next start.

**New**
- Instant restarts in Practice: with instant savestates on, Restart puts you back at the start without a
  loading screen, in single player and Solo Co-op.
- Takeover in Practice: the WR plays the chamber up to a point you pick, then you play on from there. Set
  it up on the Practice screen.
- Savestates in online coop, for host and guest, when both have this version.
- Route line: a line near the floor shows where the run you compare with goes next (Practice).
- Key map (Settings > Keys & mouse): a picture of your keyboard and mouse with what each key does, also
  for one place only, such as coop or challenge mode.
- Your points, places and best times on the main menu, with your picture.
- HUD scale from 50 to 200 percent, and up to 9 decimals for position, angles and velocity outside Run mode.
- Demos of workshop maps are saved.
- The console completes binds, values and custom actions.
- Linux: viewsnaps, "Mouse on its own thread", and no drift of the view while the mouse is still.

**Changed**
- Settings are sorted by what you do, with sliders and an Advanced part. What belongs to a map or a session
  is on the Practice and Full game screens and in Session settings; the search still finds it.
- No viewsnap arms until *Arm next snap* has a key. A card says so.
- The challenge mode timer and the full game autosplitter can't be switched off any more.
- A held key acts once in the menus.
- Prevent EHM is on by default.
- A first start only gives Restart a key, and leaves F7 and F8 alone.
- A run that doesn't count says why when it ends, and greyed entries of the pause menu say why they can't act.
- A full game run's demos are one run on the Demos screen, and can be deleted together.
- The game is silent while the client rushes it, such as in a demo's skips.
- Export for SAR is gone. The import stays.

**Fixed**
- No crash while quitting, after loading a savestate, or when `playdemo` is used in a map.
- A savestate loaded after its level had ended no longer hangs maps with paint.
- Settings and binds aren't lost after a crash or a savestate load.
- Cancelling Play on the Full game screen no longer ends the run that is going, and Restart works for
  Solo Co-op runs.
- Chambers without end flags, such as Laser Intro and Finale 1, finish at the level's exit.
- In single player, Run mode after Practice gives results again without leaving the chamber.
- The run you pick with Compare is still picked after the next start.
- Your PB demo is found after many resets, and a savestate no longer cuts a finished demo.
- A download that breaks off isn't kept as a good demo.
- The client's own update no longer fails when an antivirus reads the new files (from the next update on).
- Your own viewsnap routes stay when their file can't be read, and moving the mouse during a load no
  longer shifts the first snap.
- Sounds of modpacks play, and modpacks, folders and pictures that can't be used are named with the reason.
- Undo in the HUD editor goes back one step at a time, and in the trigger editor takes back an import.
- The coop spawn fix works again with the game's December update.
- Linux: restarts and updates work inside Steam's container, and levels load faster.

## 0.1.0-beta.11

**Changed**
- The run-finished panel lists only the chapters of the mode you play: single player chapters or coop
  courses, both numbered from 1.
- A recorded partner needs challenge mode for now: with Challenge mode off, the Practice screen starts
  a coop chamber alone. Your choice of a partner comes back when you switch it on.
- In Adaptive the recorded partner goes through your portals where they really are: one that stands further
  along the same wall, floor or ceiling than in its run is fine if it can get there.
- In Adaptive the recorded partner no longer shoots away a portal of yours it still has to go through: it
  shoots right beside it when there is room.

**Fixed**
- The recorded partner shoots, uses and jumps on the exact tick of its run, in Exact and Adaptive. As
  orange it was often a tick or more off, left some quick presses out, or crouched in a jump its run stood
  up in (Vertical Flings).
- With a recorded partner, cubes and balls drop where and when they did in its run, in Exact and Adaptive.
- With a recorded partner, a map's own timers (droppers, lasers, moving panels) are as far as they were in
  its run. The run starts up to about two seconds later for that.
- In Adaptive, with a player who is on time, the recorded partner no longer falls on Vertical Flings and
  Bridge Fling, or stands for nothing on Bridge Testing, Bridge Catch and Catapult Catch.
- A portal of the recorded partner's that misses, or a floor button it doesn't quite reach, is put right
  one tick after the run instead of 0.1 s after it.
- Exact no longer holds a shot for you while you go into the portal it moves. Adaptive still does.
- Practice's Challenge mode switch works: off no longer starts a recorded partner, which is always in
  challenge mode, and the HUD no longer shows the challenge mode timer and splits there.

## 0.1.0-beta.10

**New**
- The recorded partner plays like a real player. It has a body: what blocks a player blocks it, you
  can block it, and it can block you.
- It waits when something is missing (your portals, a door, a bridge, the floor) and says in the
  chat what it waits for. It can wait hanging still in a funnel too.
- It keeps its portals, bridge or funnel until you have used them, and does what its run did during
  your flight at the same point of yours.
- A broken jump makes it fall for real. It stays down until you restart or load a savestate, and it
  says in the chat what was missing.
- The Full game board loads more places as you scroll, past the first 100.
- Fullbright and its brightness are in Session settings too; the default brightness is now 0.05.

**Changed**
- Partner timing is Adaptive (now the default) or Exact, in place of Meeting points and Strict. Exact
  is the old Strict: its recording, tick for tick.
- The recorded partner can't be killed.
- The Splits tab after a chamber lists the partner's waits: what for, when and how long.
- Changing You play while a recorded partner is on starts the chamber again with you as the other robot.
- The recorded partner always pings and taunts where its runner did; the setting for it is gone.
- Meeting points are gone, with their times on the HUD and in the Splits tab, the partner's catch up,
  and Retry and Loop between meeting points.
- A run's demos from a Drive folder download much faster, six at a time.

**Fixed**
- Starting a Solo Co-op chamber from inside another Solo Co-op chamber no longer hangs.
- Restart in a coop fullgame run waits until the progress reset has arrived, so the progress is really cleared.
- Linux: the game closes again after using savestates, a run's demos play one after another, and beta.9's
  fix for the split-screen crash on Bridge Testing is there too.

## 0.1.0-beta.9

**New**
- Coop challenge mode with a recorded partner: the partner's clock, meeting points (Strict timing
  by default), a sync card, retry from a meeting point, loop and finish splits.
- Load delay is a coop session setting; it is never saved and returns to 0 when a session starts
  or ends.
- Full game board playback: a run's demos play in run order with a seek bar, Previous / Next, a
  Maps list and the fullgame timer.
- Crosshair: one pixel size with a Scale with resolution toggle, thickness in 0.5 steps, and a
  Hidden option.

**Changed**
- Modpacks are allowed in Run mode. A pack that isn't approved makes the run unverified, with a
  warning; packs with .phy files are refused in Run mode. Modpack hashes are now BLAKE3.
- The Full game screen is one card like challenge mode, with stats; the HUD shows the sum of your
  best per category, and Play always starts in Run mode.
- Crosshair Hidden works only with the custom portal indicator on; its preview follows Scaling.
- Linux: one-click restarts, the alias list, and a run's demos recording through loads.

**Fixed**
- The recorded partner meets at Flings' airlock and no longer waits once a runner's portal is
  anywhere over the run's end.
- Split-screen Bridge Testing no longer crashes.
- The view turns again after an alt-tab back into the game.
- The AMC intro is skipped on the coop start map.
- Playback: leaving ends it, runs that aren't challenge mode aren't treated as such, and lists go
  on after a paused end.
- Known limit: on Linux a fullgame demo list stops after one demo for now (#1483).

## 0.1.0-beta.8

**New**
- Viewsnaps now match srconfigs: the same divider and mini-snaps, and your sensitivity comes back
  exactly as it was after a restart, a run reset or a crash.
- Viewsnaps, the snap hint and angle decay are on by default.
- Viewsnaps > Arm at a challenge mode load: a snap arms at the map load, before the first mouse
  read.

**Changed**
- Swap host always shows in the coop lobby; when it can't be used it is greyed with the reason.
- Coop invites list only your friends' Portal 2 lobby invites.
- When your coop partner disconnects, you go back to the lobby.
- A Run mode attempt keeps the crosshair and the portal indicator fixed.
- Tests the developers run no longer open windows or take your keyboard or mouse.

**Fixed**
- Resets count once in coop and Solo Co-op.
- A run's demo recording goes on through its loads.
- The frame limiter no longer lets a carried frame run early; it waits for 1 ms of new time.

## 0.1.0-beta.7

**New**
- Viewsnaps, with no SAR and no console: one small mouse movement turns the view onto an exact
  angle for portal shots in about fifteen maps. Routes per map come from srconfigs' community set,
  or your own; pick them in Session settings or Settings > Timer & splits > Viewsnaps, with binds
  to arm, step back and reset the mouse, a hint card and an in-game route editor. Only the mouse
  values the rules allow are changed, and they come back after a restart, a run reset or a crash.
  Windows only for now.
- The community viewsnap routes update online once a day, like the trigger base sets (Settings >
  Viewsnaps, Update the community viewsnap routes).
- A SAR setup's viewsnap commands, binds and route choices now come over in the import.
- Coop lobby: star friends in the invite list so they're listed first (S, or the star button).
- Run mode loads a modpack without approval when every file in it is a custom texture on the
  rules' allowed list.

**Changed**
- Your settings are saved as readable `settings.ini` and `state.ini` files, with only the values
  you changed; your old `config.ini` moves over by itself.
- The chamber panel shows Your runs, PB history and Stats on one Your runs page, next to Board.
- Menus open where you left them: the chamber panel's tab, the chamber you browsed and Practice's
  map and start choice.
- Run mode demos record more for verifiers: which key ran which Action commands (through
  aliases), the save a fullgame run started from, the ticks each pause added to the timer, values
  by place the client changed by itself, libraries it couldn't hash and messages dropped at a
  level change.

**Fixed**
- A coop reset or Restart also clears GLaDOS's dialogue and the DLC reveal, so lines from an
  earlier attempt play again.
- Viewsnaps: In use and Loaded now mark the route that actually arms, map names aren't doubled and
  the snap hint is off by default.

## 0.1.0-beta.6

**New**
- Import LiveSplit splits (Settings > General > Import): pick one or more `.lss` files, or let
  the client find the Portal 2 splits LiveSplit opened lately, check how each file's segments
  match, and bring its PB, best segments and every attempt with its resets into the Fullgame
  screen, its stats and the splits, chapter and course files included; Undo removes the import.
- Import your SAR setup (Settings > General > Import): your binds, settings and split triggers
  from SAR or srconfigs, reviewed before anything changes; your cfg files are only read, and Undo
  puts everything back.
- On the first start the main menu offers both imports once: the SAR setup when one is found in
  your cfg folder, and LiveSplit splits.
- Your keys (Settings > Controls): every bound key in one list, with what it does and where it was
  set up (Controls, a setting or a custom action), conflicts marked, and Change key, Clear and Go
  to on each.
- Values by place: right-click a setting (or Shift+Enter) and Add a place to give it another
  value in coop, as orange, in challenge mode, in a full game, in Practice mode or on maps you
  pick; it goes back to its own value when you leave. The list opens under the setting, with its
  own value first and each place on a line you can change, move or remove. A tag on the row
  shows them, and "Changed by place" in the Settings bar lists every setting that has one. The
  FPS cap and the fields of view on the Video page change by place too. A SAR setup's
  `sar_on_load` rules for maps, modes and fullgame categories come over as values by place.

**Changed**
- Slow walk is a key you hold (Settings > Controls > Movement), next to its speed; a key you had
  bound to it moves to the new row. A SAR setup's `+slowwalk` keys come over the same way.
- Your keys replaces the Setting binds and Custom actions sections on Controls.
- A SAR alias that rebinds a key while held or switched on (`+jumpscript` binding the wheel to
  jump) comes over as a custom action.
- The SAR setup import starts with only autoexec.cfg and what it runs chosen; other cfg files are
  listed for you to pick.
- A setting's "Only in" is now one of its values by place: the setting is off elsewhere and on
  (or its old value) in that place, as before.
- The SAR setup import's review is quicker with a big setup: search it, fold sections and the
  tree of cfg files, see the cfg line each change comes from, and switch single lines off.
- The SAR setup import brings over more of SAR's settings, with their values: the field of view
  (`sar_force_fov`), the portal gun's, real frame time above 1000 fps and blocking demo commands.
  HUD and crosshair settings don't come over; each skipped line says where to set it in the
  client.

**Fixed**
- Slow walk works in challenge mode; the game no longer refuses its speeds as cheats.

## 0.1.0-beta.5

**New**
- One continuous loading screen: from the game's first frame at start-up to the menu, and over
  every load in play (level changes, chapters, challenge mode, coop, save loads), with no black
  frames between. Load times, the timer and load removal are unchanged.
- Seamless restarts: switching to or from instant savestates keeps one screen up through the
  restart and lands where you were: the same menu or map, split screen with both players, and in
  Practice mode your position and speed.
- The console's height can be changed by dragging its bottom edge; a double-click resets it.
- Confirm mode switches (Settings > General > Interface, on by default): turn it off and the pause
  menu's switch to Practice no longer asks while a run is going.

**Changed**
- Switch to Practice in Session settings switches at once and keeps the panel open, with the
  practice sections fading in.
- Instant savestates are no longer a setting: Restart with instant savestates in Practice mode
  turns them on for that game only, and the next launch asks whether to start with them or for
  runs (Start for runs is the default).
- The loading and start-up screens' bar moves on smoothly between load stages instead of
  stepping and stalling, and fills to 100% as the screen fades instead of jumping there.
- Removed the Loading screen repaint rate setting; it never made loads measurably faster. A saved
  value is ignored.
- The HUD's status chip keeps the run badge's colors.
- The HUD editor's options panel always fits on screen: long lists scroll, a row too wide for
  its label puts its control below, and the Performance element's options are grouped.

**Fixed**
- Switching between exclusive and borderless fullscreen no longer leaves the keyboard dead and the
  mouse locked until a restart.

## 0.1.0-beta.4

**New**
- Lower input delay: Low latency (Settings > Performance, on by default) starts each frame just in
  time when it would wait for the graphics card or the display, so what you do shows about 2 ms
  sooner with no frame cap and about 4 ms sooner with vertical sync.
- Mouse on its own thread (on by default): a 4000 or 8000 Hz mouse no longer lowers the frame
  rate; aiming, clicks and the wheel stay the same. Windows for now.
- NVIDIA Reflex (Off, On, On + Boost) and AMD Anti-Lag 2 (Off, On) under Settings > Video >
  Display, shown only on a graphics card that has them. Both off by default, and they switch
  without a restart, also when Steam runs as administrator.
- Instant savestates are a choice per launch (Settings > Practice, off by default): Restart with
  instant savestates starts the game with them, and Restart for runs goes back, each in a few
  seconds.
- Performance HUD: Input delay (average, or with the 1% high), Render time and an Input delay
  graph, all off by default and measured only while shown.
- The challenge mode finish screen's Splits tab has its own Compare against, starting at your
  timer's comparison, with Compare and Delta columns.
- Session settings shows what you change while playing, by where you are: Run options always,
  practice tools, savestates, segment loops, the recorded partner and its options, coop, trigger
  tools and EHM in Practice mode. A click beside it closes it, and a click on the pause menu acts
  at once.
- Vertical sync works in a borderless or normal window too, not only in fullscreen.

**Changed**
- Steadier frames: the frame limiter waits on a precise timer instead of keeping a processor core
  busy.
- The Performance page is grouped into Frame rate & latency, Rendering, Input, Loading and Fixes.
  The six rendering fixes are one Faster rendering row and the two loading fixes one Faster loads
  row.
- Display modes are called Exclusive fullscreen and Borderless fullscreen.
- Number controls step in sizes that suit the value: frame caps through common rates, volumes and
  render scale by 5%, small values in small steps and large ones in larger steps.
- The pre-run check's fix buttons set the best value for a run (an FPS cap of 999, full movement
  speed), or the nearest allowed value for a personal choice such as the field of view.
- Don't sleep when unfocused is off by default, and Loading screen repaint rate is 0 (the game's
  own rate) by default.
- Render queue depth offers 1 to 2.
- Funnel into portals can be switched in a challenge mode run; fullgame runs keep it on.
- The Timer and Fullgame timer elements and the finish screen drop the Gold and Time save
  columns; compare against Best segments instead.
- Loop start and end split, the recorded partner's options and Guest bookmarks moved from
  Settings to Session settings.
- File savestates are gone.
- HUD elements leave no space for parts they don't show, and a single readout is centered.
- The HUD editor keeps an element's options open while Add element is open, and Add element has
  a Close button.

**Fixed**
- The first instant savestate load no longer stops the game.
- Highlighted rows in lists no longer touch their text.

## 0.1.0-beta.3

**New**
- Steam profile pictures on every board, single player and coop, with a small badge for your
  friends.
- Every board scrolls the whole leaderboard, with My PB and WR jumps, without hitching the game.
- The challenge mode finish screen puts chamber select, your run's splits and the board in one
  window.
- Session settings from the pause menu: run options (auto-restart, ghost, comparison, record demo)
  and practice tools in one place.
- Custom actions: build your own bindable actions from base actions, including key remaps.
- Settings rows for slow walk, fullbright, funnel into portals and mute dialogue (allowed in runs).
- Coop boards: Video and Practice with this partner for either player.
- Watched demos show splits and deltas against your comparison: the client's own demos, board
  demos (from the run's board segments) and many other demos, worked out from the demo itself.

**Changed**
- The client checks for updates every time it starts, instead of once a day.
- One layout system for every screen: it scales from 1080p, fills wide screens and has an
  Interface scale setting.
- Row actions (Edit, Duplicate, Reload and similar) are icon buttons.
- Coop splits compare each player with the same player, shown as blue and orange pills under the
  split name; the HUD keeps its solo width, hides rows the comparison never reached, and Delta
  only ever shows a difference.
- The recorded partner plays its run like p2-practice: placed on its run every tick, with no
  steering or pull-backs. Wait for me and Skip ahead to me are off by default.
- Practice mode shows and saves no golds.
- Unapproved modpacks load in Run mode as pending approval; one that changes collision (.phy)
  loads there only when approved.
- Mod settings open from the mod on the Mods page (click it or its settings icon); the Mod
  settings page is gone.
- Tools that only act when used have Settings rows that do what their bind does; practice-only
  rows are greyed out in Run mode.
- Chamber lists keep full-size rows whenever they fit.
- Demo skipping and seeking land only on ticks that play in step.
- The Coop connection element is hidden in split-screen coop.
- Settings rows no longer show a Saved tag; the client chat toggle is gone (always on).

**Fixed**
- Coop split comparisons against your PB, golds and board runs (per-player splits were missing
  and board splits from demos were early).
- The coop ghost ran far ahead of the comparison run.
- Closing a client screen no longer snaps the view.
- Lines at the top left shows the number of lines it says.
- Chat hides older SAR versions' sync messages too.
- Opening the console pauses exactly like the stock console.

## 0.1.0-beta.2

**New**
- Automatic updates: new releases download in the background and install at the next start.
  Settings > General > Updates has "Include pre-releases" and "Install updates automatically",
  both on.
- Recorded partner: plays its run's presses, uses, pickups and portals on every map, waits for you
  at doors, exits and catches, and can skip ahead to you. Clean full runs on all ten coop maps
  from the world-record demos, on either side (Bridge Testing as orange still stalls at the end
  levers).
- Bookmarks work for a coop guest in Practice, through a P2SR host. The host can refuse them under
  Practice tools > Guest bookmarks.
- The coop guest can restart the chamber or the run.
- The client's own chat feed and chat box (select, copy and paste), switchable under General >
  Chat.
- Coop: Always show partner's view.
- Demos use the speedrun moderators' Plugin Demo Data format and are signed by the client, every
  recording included. They record the loaded libraries, the crosshair and portal indicator
  settings and the mounted modpacks. `p2sr_demo_settings` prints the recorded settings.
- Console > Show client details: the client's status lines, off by default.

**Changed**
- Opening the client's console pauses a level like the stock console.
- The crosshair and portal indicator settings lock while a map is loaded; change them from the
  main menu.
- Run mode loads only moderator-approved modpacks (none are approved yet); Practice loads any.
- The Steam logon fix and the frame time fix have Settings rows under Performance > Fixes.
- Render queue depth defaults to 1; partner view rate in Run mode is 0 or 30 and up.
- A coop partner Steam reports as not logged on is dropped, as in the stock game.
- The viewport patch applies only when render scale is below 100%.
- The pre-run check shows before any run that could be submitted.

**Fixed**
- A coop host's console no longer fills with "GetUserSetting … unknown" lines.
- The crosshair draws only where the game draws its own, and hiding the portal indicator hides
  it completely.
- Settings opens its pages without a freeze, and toasts fit their text.

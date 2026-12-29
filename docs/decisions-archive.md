# Decisions archive

Every full decisions-log entry up to the 2026-12-11 split, and the recorded partner's up to
2026-12-22, unchanged and newest first. Agents read the short index in [decisions.md](decisions.md)
first and open an entry here when their issue touches its area. New entries go into `decisions.md`
in full; a later cleanup moves them here, to the top, and leaves a one-line index entry behind.
Don't edit or delete entries here; a reversed decision gets a new entry in `decisions.md`.

The `partner-body-plan.md` some entries name was deleted once it was built (#1555); its last
version is in commit a8130fb7.

---

### 2026-12-22 · maintainer · The partner trusts the player like a challenge mode partner does
**Decision:** in challenge mode both players mostly push along a way they know and trust the other to
be there; only a few places adapt to the other. A run that fails because the player was late or played
badly is no fault of the partner's.
**Means:** the measure of the partner is the record's pace, on every chamber and both sides. A wait
ends at once when what it waits for is there, and in doubt the partner goes. No waits are added for a
player who is behind; other players' runs that fail for that aren't bugs. Changes #1554, #1557 and
#1560. Written in `partner-body-plan.md`, Rule 5.

### 2026-12-22 · maintainer · A partner that fell stays down
**Decision:** the recorded partner isn't brought back after a fall: in challenge mode the player resets
then anyway.
**Means:** released from its track, the partner falls like a player and stays where it comes to rest; the
HUD says what was missing. A run start, a restart or a savestate load puts it back. The way back to its
takeoff isn't built. A bump in the air that is over a few ticks later isn't a fall: it takes the same jump
up again. Replaces the return to its takeoff that "No second tries for the partner, and it can't be
killed" kept. Written in `partner-body-plan.md`, Rule 4 and PB4.

### 2026-12-22 · maintainer · No second tries for the partner, and it can't be killed
**Decision:** the partner doesn't have to help a player who missed something try it again, at least for
now: in challenge mode the player resets. It could matter for all main courses later. Nor is work
needed on the partner dying: a death can be random (turrets), so it should be immune.
**Means:** the plan's "A second go" and everything for a dead partner go. The partner takes no damage
while it plays; a death its recording has is played as recorded. After a broken jump it still comes
back to its takeoff, but nothing is built to make the next try better: what counts is that it doesn't
fall on the first. Changes #1552, #1557, #1560 and #1564. Written in
`partner-body-plan.md`, Rules 4 and 5 and PB4.

### 2026-12-22 · maintainer · The partner only has to play the record's route
**Decision:** a player on a completely different route than the partner's recording doesn't have to be
supported.
**Means:** the partner has to adapt to when and how the player does the record's route, not to another
way through the chamber: there it stands and says what it needs. In the final sweep (#1555) another
run on the record's route has to finish; one on a different route is listed as a split and not fixed.
Written in `partner-body-plan.md`, PB7.

### 2026-12-22 · maintainer · Meeting points are removed
**Decision:** the recorded partner's meeting points were flawed and can go, now that the partner
waits for what its body and the runner need.
**Means:** Catch up, the meetings files with their importer, and the meeting rows on the HUD and in
the Splits tab are deleted in #1553; the partner's waits stay on screen. A stuck partner is no longer
moved on: it says what it needs. The times at the meeting points aren't missed there either: the
splits on the map's triggers show them. Replaces the part of "No automatic savestates at meeting points"
that kept them. Written in `partner-body-plan.md`, "What stays of the links"
and PB5.

### 2026-12-21 · maintainer · A better way to test the partner than its own recording
**Decision:** the maintainer asked for a better test than driving the player along the record the
partner itself comes from.
**Means:** `partner-body-plan.md`, "How it is tested": a simulator that plays
each record pair against itself without the game with random delays (PB10, #1564), and game runs where
the player is driven by other people's slower runs and has a body too (PB11, #1565). PB7's sweep uses both.

### 2026-12-21 · maintainer · Build the new partner; the relation scan comes first
**Decision:** go ahead with building the plan, in whatever order gives the best outcome, fast and
with parallel agents. The scan that finds the relations needs no game, so it is built first and
run over every chamber's record pair: a hole in the rule shows before anything is built on it.
**Means:** `partner-body-plan.md`: new PB0 (#1562, the scan and its report); PB8
(#1557) and PB9 (#1560) now only play its ties. PB0, PB1 and PB2 start together.

### 2026-12-21 · maintainer · One relation scan instead of a hold per mechanic
**Decision:** more tricks the partner has to get right were named: a ball passed by grab or by
throw (Team Retrieval), the partner's portal catching the falling player (Vertical Flings), and
the partner timing a crouch and its last shot off the player (Funnel Catch). The maintainer's
view: these should not each get a rule. One thing should check every relation: what the player
touched, where that thing comes from, and then the partner keeps it until the touch, or acts as
many ticks after as in the run.
**Means:** `partner-body-plan.md`, Rule 5 is now "relations" and replaces
the earlier Rule 5 (a touch is a use) and Rule 6 (the cue): one scan finds the partner's things,
the player's touches of them, and from each touch a keep, sync or ready tie. The hold links go.
PB8 (#1557) is rewritten to touches and keep; new PB9 (#1560) is sync and ready; PB7 follows PB9.

### 2026-12-21 · maintainer · No full coop run (AMC) with the recorded partner for now
**Decision:** the recorded partner's known limits (it knows one route, can't improvise or re-time)
are accepted for challenge mode, where the same mistakes would end the run anyway. A full
Cooperative: All Main Courses run with a recorded partner is not plausible for now and is not
worked on.
**Means:** #1419, #1423, #1424, #1427 and #1430 are closed as not planned (#1443 and #1446 were
closed with the old plan). `recorded-partner-plan.md` says so at its top. The recorded partner's
work is PB1 to PB8 in `partner-body-plan.md`, for challenge mode chambers.
Replaces "left open, on hold" in "The recorded partner plays like a real player" below.

### 2026-12-21 · maintainer · The partner's plan covers hits and timed jumps
**Decision:** asked whether the new plan covers three tricks: the partner blocking the player on
Multifling's catapult, the prewalk with wallstrafes at an end door, and the partner moving its
portal on Cooperative Bridges only after the player has hit their head on its bridge. It didn't
cover the first fully or the third at all, and the maintainer agreed to add two general rules.
**Means:** `partner-body-plan.md`, Rule 5 (a touch is a use: a hit of the
player against the partner's bridge or body builds the same hold as standing on it, and frees it
live) and Rule 6 (the cue: where the partner jumped to meet the player in the air, it jumps when
our player is in the air where the run's was). New task PB8 (#1557), before PB7. The end door's prewalk
needs no rule: the partner stands at the tick its door opened and leaves at its recorded speed.

### 2026-12-21 · maintainer · The recorded partner plays like a real player
**Decision:** the recorded partner as built is rejected. Playing with it has to feel like playing
with a real player, with real cause and effect in both directions: the player and the partner
collide, each can be blocked by a bridge that comes out of the other's portal, each goes through
the other's portals. No workarounds and nothing per map. For now only a plan is wanted: complete,
and so direct that an implementing agent has nothing left to decide. The old plan's issues are
closed and new ones opened.
**Means:** `partner-body-plan.md`: the partner takes each step of its
recording only if our game's world lets a body take it (the way is free, the floor, portal,
funnel and gel are there), stands on the ground otherwise, checks a whole jump before it leaves
the ground, and is let go to the game's physics when a jump it is in breaks. Holds and the
partner's timed acts stay as links; the wait links, the joins as stops and `clear_of` go. Tasks
PB1 to PB7 (#1548 to #1555). It replaces "Partner timing adapts to real dependencies" and the entries built on it
for how the partner plays; Adaptive and Exact stay as the two choices, Exact unchanged.
`recorded-partner-plan.md` is marked superseded for those parts. Closed as the old plan's:
#1417, #1443, #1446, #1496, #1497, #1498, #1499, #1503, #1515, #1516, #1522. Left open, on hold
and untouched by this plan: #1419, #1423, #1424, #1427, #1430 (the full run session) and #1518.

### 2026-12-21 · maintainer · No automatic savestates at meeting points
**Decision:** the client takes no savestate by itself when a recorded partner's meeting point is
met, so Retry from meeting point and Loop between meeting points are taken out, pause menu entry
and binds included. Meeting points themselves stay for the HUD's sync, the run-finished splits
and the partner's clock. Reverses "Retry from a meeting point: challenge mode first"
(2026-12-19).
**Means:** `practice::meeting_slot`, `Practice::meeting_met`, the `retry_meeting` and
`loop_meetings` actions, `RecordedPartner`'s `m_met` source and the pause entry are deleted;
`savestates::slot_limit` is back to 9. A key still bound to a removed action only prints that
the action doesn't exist. `docs/recorded_partner.md`, the plan's RP8 and the wiki updated.

### 2026-12-21 · maintainer · Partner timing reads Adaptive / Exact; setting rows grow to fit
**Decision:** the two Partner timing choices are called Adaptive and Exact wherever a player sees
them, with a one-line description, and the saved values stay `adaptive` and `strict`. A setting
row whose description wraps grows to fit it instead of overlapping the row below; the fix sits in
the shared theme, not in per-row nudges.
**Means:** `.setting` in `src/ui/theme/components.rcss` has a minimum height instead of a fixed
one; the Practice screen, the Settings row, `docs/recorded_partner.md`, code comments and the
wiki's Practice-mode, Settings and Coop pages use the new names.

### 2026-12-20 · maintainer · Door waits commit; Catapult Catch's start isn't held
**Decision:** a door wait the recorded partner left the ground for before the door opened is
committed by the existing rule for portal, carrier and moving-part waits; no new rule. The run's
start is never held to match the record's map time: first check whether our harness starts
earlier than a real run, and otherwise rely on the world-brought object wait. Bridge Testing's
4-tick late door is the game's own and stays.
**Means:** #1541's second PR; plan "Committed, too" names doors, and "The exact drive after AT9"
records the start-time evidence.

### 2026-12-20 · maintainer · Exact-drive failures after AT9 are fixed at their cause
**Decision:** the chambers the exact drive (a player who plays the record and never waits) left
unfinished, Turret Walls and Catapult Catch, are fixed at their cause; for Turret Walls, first
find out whether a robot dies and whether the run can still finish after a respawn, and if not,
that is the bug. The short stands at doors are explained: a constant offset in how doors are read
or timed is fixed, the game's own variance is shown with evidence. The test's false "stood for
good" is fixed. Root causes only, no per-map cases, no timeouts, no faked events; where a case
proves the plan wrong, the plan is corrected. Separate fixes go in separate PRs, merged by the
maintainer as they come.
**Means:** #1541. A killed partner (or driven player) stands from its death until it respawns;
carrier waits are watched from `p`; the plan's "The exact drive after AT9" records the findings,
and the claim that the track's start matches the world's clock is corrected.

### 2026-12-20 · maintainer · The partner goes on once the player has used its part
**Decision:** after playing a fling chamber against the recorded partner with Adapts to you, the
maintainer found the partner stopping next to them right after they had come through its
portals. What they expect: the partner plays its own run and waits only where the game needs
both robots, or for something only the player can provide; a player who did their part never
sees it stop for them. They questioned whether the approach as a whole holds up and asked for
the cause, a judgement of the design against a real player rather than the test drive, and a
revised plan if one is needed, preferring rules deleted over rules added. The review only plans;
other agents implement.
**Means:** the plan has the review ("Review after hand play (2026-12-20)"). The base of the
design stays. Its holds change (a hold's block tick is before the partner's own ending act, it is
free when the runner's use is over, and committed holds and their notice go), the slow-down
before a block tick goes, and the tests get a player who plays the record exactly, one who is
late and one who isn't placed on the record's path. Tasks AT7 (#1534), AT8 (#1535) and AT9
(#1536). Keeping holds at all is the review's proposal: the plan names deleting them as the one
choice left to the maintainer.

### 2026-12-20 · maintainer · Turret Ninja with orange as the partner (#1529)
**Decision:** the recorded partner has to finish Turret Ninja on both sides, fixed at the cause:
no per-map case and no game event faked for the partner (never kill a turret for it). The cause
was found by logging both the run and the demo tick by tick first. A turret that kills a robot
on its run (Turret Walls) is only reported here unless it has the same cause.
**Changes:** the partner's clock keeps a laser's think phase before a strike on what the run held
(plan, "The partner's clock", step 4); `server_entity_field` reads tick fields.

### 2026-12-20 · maintainer · Catapult Catch and Cooperative Bridges
**Decision:** fix the remaining Catapult Catch (both sides) and Cooperative Bridges (blue as the
partner) stalls at their cause. The test drive plays like a runner on the record's route. The
proposed rule "a hold the other robot was placed past counts as used" is checked against that
before it is adopted.
**Means:** #1524 found both causes upstream of the proposed rule, so the rule isn't added. A held
object is no longer moved each tick: that turned Catapult Catch's cube into the fizzler, and it
revises "objects the partner holds sit exactly where the recording had them each tick" in the
entry below. A portal whose shot the demo lost is placed on its tick (Cooperative Bridges' orange
at 792), so blue goes through the real pair and the drive sees it. `docs/recorded_partner.md`.

### 2026-12-20 · maintainer · Recorded partner finishes every coop chamber on both sides
**Decision:** the recorded partner has to finish every coop challenge mode chamber's world
record pair with either robot as the partner, under Adapts to you. Each stall is fixed where it
starts (the link, its live check, the drive or the plan), never per map and never by faking a
game event; a drive fix counts only when a real runner on the record's route gives the partner
the same thing. Objects the partner holds sit exactly where the recording had them each tick.
Gel waits stay off for now (#1521).
**Means:** `docs/recorded-partner-plan.md` is corrected wherever a chamber proves it wrong; the
sweep over all 48 pairs, both sides, is the check.

### 2026-12-20 · maintainer · Partner timing keeps two choices; gel and bumps adapt too
**Decision:** two corrections to the entry below. First, Partner timing stays as a row with two
choices: the adaptive mode as the default, and a second one that doesn't adapt at all (the
partner's run on its own clock: no waits, no links, nothing held for the runner). The choices
are named so a player understands them without the docs. Second, the rule "wherever the
partner's move depends on the runner, it adapts" has no exceptions by mechanic: gel and bumps
in the air are covered unless real demos show they never decide a move. Rules the first plan
hadn't checked against real data are checked, and what was checked is written into the plan.
**Means:** `docs/recorded-partner-plan.md`: the choices are **Adapts to you** (`adaptive`,
default) and **Exact playback** (today's Strict, value `strict` kept, renamed in every text; a
saved `meetings` reads as `adaptive`). Contact (kind 9) now covers touches in the air and reads
the demos' ground entity; carriers (kind 10) have a wait and a hold and read the projected
entities' source portal; projectors and sprayers the runner switches are gates; a press group
of any size replaces the two-button rule (Buttons' four timer buttons); gel is kind 11
(#1503, AT6). The demos show gel does decide moves, so it is covered; its bounce rule and the
engine's gel query are the parts not validated yet and stay off until AT6 proves them. The
field types of #1495 were confirmed with REA in the Windows server. Issues #1495 to #1499,
#1417 and #1430 updated. Replaces, in the entry below, "Strict … and the Partner timing row go"
and "gel and bumps in the air are not waited for".

### 2026-12-20 · maintainer · Partner timing adapts to real dependencies
**Decision:** the recorded partner's timing is wrong at the root: it waits at places the map
defines, whether or not its next move needs the runner, which deadlocks Laser Crusher and leaves
it waiting on Flings after the runner has shot. Wherever the partner's move depends on the
runner it must adapt, from one coherent rule and not from fixes added case by case. The design
has to be final: no per-map lists or tolerances, nothing "for now", and exact enough that
implementing it leaves no design choice open. All recorded partner work goes on the
`recorded-partner` branch, and its PRs merge without waiting for CI. The open partner issues
the rework replaces are closed or rewritten, never deleted. Choices the planning agent made,
following the maintainer's wish for one mode that works: Strict, Meeting points as a mode and
the Partner timing row go; a general time warp is left out, with only a slow-down into a wait
and a skip of the recording's own loitering; gel and bumps in the air are not waited for,
since no demo records the first and a run times the second.
**Means:** `docs/recorded-partner-plan.md`, "The design: adaptive timing": links read from both
robots' recording (who used what of whom), each with a block tick after the partner's last own
action, checked against the game's state (the runner's portals in either colour, a gate's own
field, the object, the runner's place), holds for what the runner still needs from the partner,
and meeting points kept as joins, retry points and splits. Issues #1495 to #1499 (AT1 to AT5);
#1446, #1430, #1424, #1427, #1443 and #1417 rewritten to match. Replaces "Strict is the default
Partner timing" and the waiting parts of "Strict partner timing replaces Wait for me and Skip
ahead to me" (2026-12-19); the `serves` rule of #1464 stays, now for either portal of the pair.

### 2026-12-19 · maintainer · A runner's portal counts for the partner's wait anywhere over the run's
**Decision:** the agent on #1464 found that the partner's wait for the runner's portal (D1) only
ended for a portal within 48 units of the recording's exact spot, so a player's own shot on the
same wall (60 units along it on Flings) left the partner waiting for good. A runner's portal now
ends the wait when it is on the recording's portal's surface and its opening overlaps the
recording's: the partner is put on its own path, so what it needs is the runner's portal there,
not at the recording's exact spot. A portal the runner placed first and then moved a portal's
width or more along the same wall (Lasers' blue portal 2) still doesn't count.
**Means:** `recorded_partner::serves` decides it for placed and `NewLocation` portals alike, for
every chamber's D1 waits. `docs/recorded_partner.md` and `docs/recorded-partner-plan.md` (D1)
updated.

### 2026-12-19 · maintainer · Strict is the default Partner timing, for now
**Decision:** the recorded partner's Partner timing starts on Strict, where the partner plays
its run on its own time; Meeting points stays available as the other choice. This holds for now
and can be revisited.
**Means:** `recorded_partner_timing` defaults to `strict` (`timing_setting_info`); the unit test,
`docs/recorded_partner.md`, `docs/recorded-partner-plan.md`, the feature table text, the
Meeting points game test notes and the wiki's Practice-mode and Settings pages say so. Replaces
"Meeting points, the default" in the 2026-12-19 entries below.

### 2026-12-19 · maintainer · Retry from a meeting point: challenge mode first
**Decision:** RP8 is done for coop challenge mode chambers only for now; its AMC campaign parts
wait. Choices the agent made: the level's start counts as the first meeting point, so its
savestate is taken when the partner's level starts and a retry never restarts the level; the
exit takes none, since nothing is left to retry there; Strict takes them too; the savestate goes
to a tenth engine slot of its own, so the player's nine are never overwritten; the button is a
pause menu entry shown only in Practice mode with a recorded partner, and the loop is its own
bind, Loop between meeting points, beside the other loops.
**Means:** #1428 adds `practice::meeting_slot`, `Practice::meeting_met`, the `retry_meeting` and
`loop_meetings` actions and binds, `RecordedPartner`'s `m_met` source and the pause menu's Retry
from meeting point; `savestates::slot_limit` is 10.

### 2026-12-19 · maintainer · Partner sync feedback: challenge mode first
**Decision:** RP9's sync feedback is done for coop challenge mode chambers only for now: the HUD
element and the run-finished panel. Its fullgame and AMC parts (the fullgame HUD, per-level waits
over a full run) wait. Choices the agent made: the feedback is one practice-only HUD element,
"Recorded partner", at the top centre; meeting points are named by kind ("Airlock", "Airlock 2",
"Exit"), not by the map's logic names; the partner's waits sit as pills under the meeting point
that followed them on the Splits tab, at most three a row.
**Means:** #1429 replaces RP5's countdown, wait and catch up toasts with
`hud/partner_sync_hud` and adds the Splits tab's meeting point rows; the countdown runs to the
catch up while a dependency holds the partner. The fullgame parts moved to #1443.

### 2026-12-19 · maintainer · No effect at the partner's feet when it catches up
**Decision:** Asked whether a catch up should show a marker at the partner's feet, the maintainer
left it to the agents; the choice is none: the partner only fades out and back in.
**Means:** #1425's catch up uses the fade alone. Settled alongside it: the meeting points ship
with the client in `<core>/meetings/base`, without a fade source there is no catch up (fail
closed), and when the partner stood at a meeting point first it stands on for the run's gap to the
runner's arrival, so later dependencies line up.

### 2026-12-19 · maintainer · Recorded partner: challenge mode first, a client-only fade, no CI wait on its branch
**Decision:** The recorded partner's challenge mode pieces come before the AMC campaign ones. Of
the coop campaign engine needs (#1419), the partner fade (E5) is done first: a smooth fade of a
player's model that leaves what the game sends and what demos record unchanged, or, if no such
fade exists, a report on the issue instead. The held player (E2) and the coop level change (E4)
wait for the AMC work. A PR into a feature branch such as `recorded-partner` may merge once its
local build, tests and format check pass, without waiting for CI.
**Means:** #1419 stays open after the fade's PR for E2 and E4; the fade is
`EngineBridge::set_player_fade` (docs/re/coop_campaign.md). PRs into `recorded-partner` merge on
a passing local build; main still merges on passing CI.
The fade and its note went again with Catch up, its only use (#1553).

### 2026-12-19 · maintainer · The recorded partner work goes on its own branch
**Decision:** The recorded partner plan's work (both parts) is built on a feature branch,
`recorded-partner`, made from main, and merges to main only after the maintainer has tried it,
the way viewsnaps were done.
**Means:** every issue of `docs/recorded-partner-plan.md` targets `recorded-partner`; its PRs
merge there on passing CI, and one PR takes the branch to main once the maintainer has tested it.

### 2026-12-19 · maintainer · Full run practice starts at a course or a level, never in the hub
**Decision:** A practice session with a recorded partner starts at the run's start
(Calibration), at any course's start, or at any level in a course. It never starts in the
middle of the hub, so the client never has to set coop progress and the game install stays as
it is.
**Means:** the plan's "Starting points": a course or level start is a Solo Co-op session on that
level and ends at the course's last exit; the hub plays only in a run from Calibration. The
engine need for setting coop progress (E3) is dropped. Issues #1427, #1430.

### 2026-12-19 · maintainer · AMC partner sets come from speedrun.com, with in-game fullgame boards
**Decision:** For All Main Courses, the partner's demos are downloaded by the client from
speedrun.com runs. To pick them, the Full game screen gets fullgame boards like the challenge
mode boards, for the single player and coop fullgame categories: the player browses a board's
runs, then practises with a coop run as the partner set or watches any run. Challenge mode keeps
one board run per chamber, as today. When a run's demos can't be downloaded, an imported folder
or the player's own Solo Co-op demos are the fallback. Downloaded demos live in the user data
folder, never in the game folder.
**Means:** part 2 of `docs/recorded-partner-plan.md` (fullgame boards from speedrun.com, with
what the API offers: demos are links in a run's comment, mostly Google Drive, never attached
files), issues #1420 to #1426; partner sets build from a downloaded run, an imported folder or
your own demos (#1424, #1430).

### 2026-12-19 · maintainer · The recorded partner catches up by itself, only at meeting points
**Decision:** Catching the partner up is automatic, with no bind or button. It happens only at a
meeting point, and the partner fades out and in rather than popping.
**Means:** the plan's "Catch up": when the runner is in the next meeting point and the partner
waits for something the runner skipped, the partner moves to its arrival there with a fade. The
fade becomes a required engine need (E5, #1419); the catch up is part of #1425.

### 2026-12-19 · maintainer · Strict partner timing replaces Wait for me and Skip ahead to me
**Decision:** The Wait for me and Skip ahead to me options are removed. The partner meets the
runner at the meeting points by default, and a Strict choice makes it ignore the runner and play
its recording on its own time, for timing drills.
**Means:** a Partner timing row (Meeting points or Strict) replaces the two rows on the Practice
screen and the Settings page; #1425 removes the old settings with the waiting and skipping code.
The 2026-12-12 decision that kept both rows off by default no longer applies once #1425 merges.

### 2026-12-19 · maintainer · A plan for practising a whole coop run with a recorded partner
**Decision:** The maintainer finds the recorded partner's waiting and skipping still poor, and
the real aim is practising a full All Main Courses run alone against a recorded partner. The
waiting and skipping design is to be redone from research into how coop runs actually sync and
what runners need, not patched piece by piece. A written plan comes first, and no implementation
issues are opened until the maintainer has reviewed it.
**Means:** `docs/recorded-partner-plan.md` (meeting points from the maps, a partner clock that
lines up again at each one, partner sets for a full run, tasks RP1 to RP11, open questions).
`docs/recorded_partner_adaptive.md` and the Wait for me and Skip ahead to me rows stay until the
plan is approved and RP5 replaces them.

### 2026-12-14 · maintainer · The partner's crouch and firing as close to p2-practice as our client gets
**Decision:** The maintainer asked for the last two differences from p2-practice to be closed:
the crouched eye height while placed, and firing portals, pickups and buttons the way p2-practice
does, unless that turns out to be a bad idea. Both came out differently from the request. The
crouch is right once the game's own movement for the partner stays on: turning it off (which
only ever lasted until the level's start respawned the players) also left the partner a tick
behind its run and kept it from touching the finish. Firing stays the run's own shots and uses
plus the outcomes, which land almost everything already. p2-practice's direct firing exists
because its robots get no commands.
**Means:** #1139: replaces the 2026-12-12 entry's "the game's own movement for it is off while it
plays". The movement switch and its engine field are removed. docs/recorded_partner.md, "The
game's movement stays on (#1139)".

### 2026-12-14 · maintainer · The recorded partner plays like p2-practice, with nothing left of the old drive
**Decision:** After trying the placed partner, the maintainer found it still differed from
PortalRex's p2-practice and carried many functions it no longer needs. The partner is to match
p2-practice's playback wherever our client can, with p2-practice used as a reference only, and
everything the per-tick placement made obsolete goes: steering, pull-backs, hard syncs, the
fallback for builds without placement, and the settings and help text that served them. Without
the engine's placement the feature stays off and says why in `p2sr_status` (fail closed). Wait
for me and Skip ahead to me stay, off by default, as long as they work on the placed path.
**Means:** #1129: replaces the 2026-12-12 entry's steering fallback. The rows "Recorded partner
pull-back" (`recorded_partner_reach`) and "Show partner pull-backs" (`recorded_partner_cue`) are
gone. The path between a guest's moments is a curve through them with their velocities, each side
of a portal goes on with its own velocity, a take-off gets the rise it makes, the partner gives
way to the other player every tick, and the test drive is placed too. docs/recorded_partner.md,
"1:1 with p2-practice (#1129)"; wiki: Practice-mode, Settings.

### 2026-12-12 · maintainer · The recorded partner is placed on its run every tick
The maintainer chose to have the partner's default playback work like the p2-practice plugin's,
with the engine pieces it needs added through their own issues, over fixing the input replay
within the feature. Each server tick the partner is put where its run had it, with the run's
velocity, and the game's own movement for it is off while it plays (#1118, #1120). Its recorded
commands still run, for its view, shots and uses. Steering and pull-backs remain only as the
fallback for a build where the placement functions aren't found. Wait for me and Skip ahead to
me stay opt-in. See docs/recorded_partner.md, "Placed on its run every tick (#1108)".

### 2026-12-12 · maintainer · Recorded partner waits and skips are off by default
**Decision:** Wait for me and Skip ahead to me are too unreliable to be on for every player, so
both start off until they work well. The default partner playback should instead follow how
PortalRex's p2-practice plays a run back, learned from its behaviour, not copied.
**Means:** both settings default to off (`recorded_partner.cpp`); players can still switch them on.
The playback rework is #1108, which is left for others to pick up.

### 2026-12-11 · maintainer · The client updates itself, pre-releases included until the first full release
**Decision:** The client should download a newer release by itself and install it, instead of
only saying that one is out. Pre-releases count as updates by default for now, since there is no
full release yet; that default may change once there is. Both are settings the player can turn
off. The maintainer approved working on this without interruption.
**Means:** #1028: the update check reads the list of releases; Settings > General > Updates gains
"Include pre-releases" and "Install updates automatically" (both on). The release workflow signs
`SHA256SUMS.txt` with the release key (`SHA256SUMS.txt.sig`, a `p2sr-update-v1` message); the
client downloads only a signed release's package from its GitHub assets, checks it and stages it
in `<client>/update/`, and the boot binary swaps it in at the next start with rollback
(`boot/boot_update.h`). v0.1.0-beta.1, which has no signature, is only announced. No `os/http.h`
change was needed: `http_get` already streams the body to a sink and follows redirects.
docs/releasing.md, "How players get a release"; the wiki's Settings page.

### 2026-12-11 · maintainer · The recorded partner gets fixed until it works perfectly
**Decision:** The maintainer approved working through every partner problem that is left, without
stopping to ask in between, until the partner plays all ten WR-demo coop maps through cleanly
with the partner on either robot. Fixes go to the replay's causes, not to single maps, unless a
map needs something its demos don't hold.
**Means:** #1009: `tests/game/partner_full_runs.ps1` plays the twenty runs; the results table and
each fix are in docs/recorded_partner.md, "Full runs on the ten maps (#1009)".

### 2026-12-10 · maintainer · The recorded partner's portals land where the run's did
**Decision:** Every portal the partner's run placed should end up where the run had it. Where the
partner's own shot still lands elsewhere, or not at all, the client puts the partner's portal of
that pair at the run's place and facing through the game itself, and counts it as done for the
partner rather than missed.
**Means:** #1007: `Replay::place_portal` in `src/features/recorded_partner/outcomes.cpp` uses
the portal's `NewLocation` input (docs/re/portal_placement.md); the demo reader keeps each
portal's facing (`demos::gate_t::m_angles`); docs/recorded_partner.md, "The run's portals".

### 2026-12-10 · maintainer · The recorded partner reproduces its run's effects on every map
**Decision:** Playback should reproduce what the run did to the world exactly, on any coop map,
through one general mechanism rather than map-by-map workarounds. Every button the partner's
run pressed, every object it picked up or dropped and every portal it placed is read from the
demos; when the player's game doesn't get the same effect within a few ticks of the run's
moment, the client applies it to that entity directly. Inputs and positions are replayed as
before, with the effects on top.
**Means:** reverses the Fling Crushers part of the #1000 entry below: the per-map `input` and
`window` gates and `mp_coop_fling_crushers.gates.json` are gone, as is the pull-back carry
(`Replay::carry`), replaced by the held sync; `src/features/recorded_partner/outcomes.cpp`,
`src/features/demo_files/demo_presses.h`; docs/recorded_partner.md, "The run's outcomes" (#1004).

### 2026-12-10 · agent (#1000) · A partner's hold gives up after a minute; Fling Crushers waits for the player's button
**Decision:** The issue asked for a safety net under the partner's waits. A wait whose gate never
opens in the player's game now ends 60 s past the run's own wait there, with a log line naming
the gate, and the partner goes on with its run. On Fling Crushers the partner waits before its
first wall button until the player has pressed theirs, at most a second before, because the start
door needs both presses within 2 s.
**Means:** `hold_give_up` in `src/features/recorded_partner/replay.h`; `input` and `window` in the
per-map gate lists, used by `mp_coop_fling_crushers.gates.json`; docs/recorded_partner.md (#1000).

### 2026-12-10 · maintainer · The crosshair hides by the game's own rules
**Decision:** The custom crosshair and portal indicator show only when the game would show its
own crosshair: not while an object is held, nor wherever the game's own check hides it. The
portal indicator also follows the player's `hud_quickinfo`, which the client reads but never
changes. "Hide the portal indicator" hides the game's brackets from the moment the game starts.
**Means:** #1001: `features/hud` reads `hud_quickinfo` through a source, and
`fixes/visuals/crosshair_scale` hands a saved setting to the HUD when the fixes install;
docs/re/crosshair.md lists the game's rules.

### 2026-12-10 · maintainer · The chat box keeps the lines in place, without key hints
**Decision:** The chat box's row of key hints added nothing, and opening the box shouldn't push the
chat lines up: they stay where the feed shows them and the box's line opens under them.
**Means:** `src/ui/screens/chat/chat.rml` drops the hints; its lines end where the feed's do and
the box's line sits just below.

### 2026-12-10 · maintainer · The client draws its own chat
**Decision:** Coop chat moves into the client the way the console and the pause menu did: its own
chat feed on the HUD and its own chat box, which select, copy and paste like the console. Lines
the client itself causes, such as the recorded partner taking the runner's name, and lines only
mods read, such as SourceAutoRecord's sync messages, are kept out of it.
**Means:** #989: `frontend/chat_takeover` hooks the game's chat HUD and hands its lines and the
say binds to `features/coop`; the feature row `chat_takeover` (on, allowed) and the Settings rows
"Client chat" and "Seconds a chat line stays" (General, Chat) control it. The console's line
editor gained word jumps and a paste separator for it. `docs/re/chat.md` holds the notes; Linux
keeps the game's chat until its port issue lands.

### 2026-12-10 · maintainer · Either coop player can restart
**Decision:** In coop the guest (orange) should be able to restart the chamber or the run as well,
with the same outcome as when the host restarts: everything restarts for both players and the
attempt counts as a reset on both sides.
**Means:** #993: a guest's Restart in a chamber (or any map in Practice) sends the same
`mp_restart_level` the host's does; the host's server takes it from either player, as from the
stock pause menu (docs/re/restart.md, "A coop guest's restart"). A guest's fullgame run reset is
asked of a P2SR host's client over the coop link (`p2sr_coop_restart`), which runs its own
Restart unless it is in a menu or loading. The guest's run-finished panel offers Restart too, which
takes the same path as the key. The guest sees a toast when nothing happens within
about a second, or when a stock host can't reset a run. The wiki's Coop, Controls and menus pages say so.

### 2026-12-10 · maintainer · The Run badge checks the whole command list
**Decision:** The Run badge should check everything the rules' command list (and the rules' prose)
limits that the client can see, `rate` and the other network rates included, rather than the
subset #985 picked. A row the list marks "Banned" with a value next to it means the player may
not change that setting, and the value shown is the one the game itself uses.
**Means:** #992: `run/rules.h` covers ranges, "Non-NaN" values, banned settings (`rate`,
`cl_interp`, `cl_interp_ratio`, `cl_cmdrate`, `cl_updaterate`, `vm_debug`, `net_fake*`) and the
tickrate. A banned setting is allowed at the list's value or, for `rate`, at the value the engine
gave it from Steam's own setting as the game started (docs/re/rules.md). A setting outside the
rules during an attempt keeps marking it once set back. docs/verification.md (R-cmd and R-misc)
and the wiki's What-counts-as-a-legal-run page say so; the crosshair note is #995.

### 2026-12-10 · maintainer · A Practice session goes back to Practice
**Decision:** When a chamber was started from the Practice screen, every way back to a chamber
list should lead to the Practice screen, not to the challenge mode browser; sessions started from
the browser keep going back to the browser.
**Means:** #988: the finish panel remembers which list the session started from (set at each start
from Practice or the browser, kept through Next and Restart). Its Chamber list and the end of its
Watch demo open that list, Practice at the finished chamber with its card options as they were.
In such a session the pause menu's Select chamber reads "Back to the Practice screen" and leaves
the map for it, except in an online coop session, where it keeps its in-session list so the
partner isn't dropped. Leaving to the menu opens no list, so nothing changes there.

### 2026-12-10 · maintainer · Skip ahead to me is on by default
**Decision:** The recorded partner's Skip ahead to me setting (#967) should be on unless the
player turns it off.
**Means:** `recorded_partner_skip` defaults to on; `docs/recorded_partner.md` says so. A player
who saved it off keeps it off.

### 2026-12-10 · maintainer · The release demo signing key exists
**Decision:** The maintainer made the release key pair for demo signatures and added its seed as
the `P2SR_DEMO_SIGNING_KEY` repository secret.
**Means:** `release_public_key` in `src/features/demos/demo_signature.cpp` holds its public half,
so release builds sign demos that verify as "valid (release build)". A tag build checks that the
secret matches this key before it packages anything.

### 2026-12-10 · maintainer · Demos carry the client's own signature
**Decision:** A demo's CRC-32 can be worked out again by anyone who edits it, and SourceAutoRecord's
signature can't be had while the client runs (the client blocks SAR), so the maintainer wants the
client to sign its demos itself.
**Means:** #980: the seal at a demo's end gains Ed25519 (Monocypher, vendored) over the demo's
SHA-256 and the stamp fields (badge and reasons, test mode, native mods), ahead of the CRC frame,
which stays for SAR's tools. Release builds sign with a key from the `P2SR_DEMO_SIGNING_KEY`
secret; other builds sign as "development build". The Demos screen and `p2sr_demo_verify` show the
signature; docs/releasing.md has the key setup and docs/verification.md the states. The native
mods come from #979's loader; test mode is filled in by #984 once #978 lands.

### 2026-12-10 · maintainer · The Run badge stops calling unchecked setups legal
**Decision:** The Run mode badge must not say a setup is legal while something it doesn't look at
is going on. Three gaps were named: a session started in test mode, development commands that
still worked in Run mode, and console settings outside the limits of the rules' command list.
**Means:** #978: test mode is a "not legal" reason for the whole session (attempts still save
locally, since test runs never reach the boards), and `RunMode::test_mode( )` lets the demo stamp
record it. Development commands that change something (`p2sr_debug_draw`, `_drive`, `_teleport`,
`_client_player`, `p2sr_coop_spawn_test`) are refused in Run mode, and a refused one, or one still
on when Run mode begins, makes the attempt not legal; the print-only ones keep working. The game
settings the rules limit (`run/rules.h`, from p2sr/rules `commands.csv` at `3cb8816`) are
read when Run mode starts and when one changes, and one outside its limits is a reason with a
one-click fix in the pre-run check. `docs/verification.md` (R-cmd) and the wiki's Run mode page
say so.

### 2026-12-10 · maintainer · Step 6 of the adaptive partner goes ahead
**Decision:** The maintainer approved the optional sixth step of the adaptive partner plan: a
setting that lets the recorded partner skip ahead along its run when the player is faster and
waits for it at a gate.
**Means:** #967 is unblocked and built: "Skip ahead to me", off by default, on the Practice
screen and in Settings > Practice > Recorded partner (`docs/recorded_partner.md`, "Skipping
ahead to the player (#967)").

### 2026-12-10 · maintainer · First-party mods are recognised by hash
**Decision:** Being in the client's own `mods` folder shouldn't make a native mod first-party,
since a native mod can run any code. A mod counts as first-party only when the hash of its
library matches the list the build made of the mods it ships; every other native mod is
unverified, wherever it was found.
**Means:** #979: the build compiles each first-party mod's id and SHA-256 into the client
(`cmake/first_party_mods.cmake`), the loader hashes each native library once at start, the Mods
page labels the rest **Unverified** and the badge reads "Run · unverified mods". The loader lists
each loaded native mod's id and hash for the demo stamp (#980). `docs/modding.md` says so.

### 2026-12-10 · maintainer · The adaptive partner plan is approved
**Decision:** The maintainer approved the plan in `docs/recorded_partner_adaptive.md` for a
recorded partner that waits for the player at doors and the like, and asked for work to start
with its first step: reading the run's gates from the demos.
**Means:** the plan's steps become issues in the order the doc gives, each blocked until the one
before it merges. Step 1 starts now.

### 2026-12-10 · maintainer · Plan first for a partner that adapts to the player
**Decision:** The recorded partner should eventually play along with the live player: wait at a
door, airlock or button it depends on until the player has opened it, then carry on from there,
instead of passing through on its run's clock. The maintainer wants a written plan to approve
before any of it is built.
**Means:** #955: `docs/recorded_partner_adaptive.md` covers the gates found in the Lasers and
Laser Crusher demos, how the partner waits (a time shift per segment), the faster player,
timing, failure cases and the ordered steps. Nothing is implemented until it is approved.

### 2026-12-09 · maintainer · The crosshair shows only where the game shows its own
**Decision:** The client's crosshair and portal indicator should be drawn only where the stock game
would draw its own crosshair: not without the HUD's crosshair (before the portal gun, while
dead, in cutscenes and camera views, during loading), and not in the pause menu.
**Means:** #957: the engine bridge keeps the stock crosshair's own draw check's answer
(`EngineBridge::crosshair_drawn`, docs/re/crosshair.md), and the crosshair feature also hides
while the game is paused, which that check doesn't cover. Without the check (a build where it
isn't found) the crosshair draws as before and `p2sr_status` says why. The
wiki's crosshair section says so.

### 2026-12-09 · maintainer · The portal indicator can be turned off completely
**Decision:** The player should be able to turn the portal indicator off altogether, so none of
it is drawn and it costs nothing while off.
**Means:** #953: a "Hide the portal indicator" toggle in the Crosshair section, ahead of the
indicator's pictures and style. While it is on, neither the game's brackets nor the custom ones
are drawn, whether the "Custom portal indicator" row is on or off, and the portal gun isn't read
per frame. It is a toggle rather than a style choice so it can be bound to a key. It hides HUD
only, so it is allowed in runs like the custom indicator. The wiki's crosshair section says so.

### 2026-12-09 · maintainer · The crosshair colour tints picture crosshairs
**Decision:** A picture crosshair should take the crosshair colour, not only the drawn shapes: the
picture is multiplied by the colour, so a white or grey picture comes out in it. The opacity and
outline settings act on a picture the same way they act on the shapes.
**Means:** #952: the picture document multiplies each picture by an `image-color` the feature
sets (tweened), and an outline is eight black copies of the picture around it. There is no extra
row to keep a picture's own colours: the colour's default, white, already does that, and the
Colour row's help says so. The Settings preview tints the same way. The wiki's crosshair page
says so.

### 2026-12-10 · maintainer · Laser Crusher's recorded partner runs ahead of its run
**Decision:** On Laser Crusher, the recorded partner touched the ground at about 1.8 s and the run
finished about half a second under the WR it came from. A partner replaying its own run can't beat
it like that, so it's a bug. The partner should land when its demo did, and a driven run should
time within a tick or two of the WR, with Lasers unchanged.
**Means:** #954: when the partner's demo has no timer of its own (a guest's that began recording
after the timer started), the run's start comes from the other robot's demo of the same run.
`Boards::partner_demo` keeps one download per robot. There is a new game test,
`tests/game/test_drive_laser_crusher.cfg`, and `docs/recorded_partner.md` has the numbers.

### 2026-12-09 · maintainer · A Settings page's first visit must not freeze the menu
**Decision:** the first time a session opens Video, Audio or Controls the menu stalls for a few
hundred milliseconds while the page loads. The menu should never freeze. Loading pages ahead is
fine, but it must not hitch the menu where it happens either.
**Means:** #946 loads Settings and its pages ahead once the main menu shows, one document at a
time while nothing on screen changes, and a hidden document makes its rows a few each frame
(`third_party/rmlui/P2SR_PATCHES.md`).

### 2026-12-09 · maintainer · A hidden playback bar leaves nothing behind
**Decision:** When the player hides the demo playback bar, nothing should stay in its place: no
pill or hint saying how to bring it back. The key that shows it still works and stays listed
with the other binds. The HUD's elements near the bottom, which the client moves up so the bar
doesn't cover them, should sit higher only while the bar shows, going back to their own places
when it is hidden and up again when it returns, tweened both ways.
**Means:** #948: the "Show the bar" pill from #878 is gone. `PlaybackControls` tells
`HudRegistry::set_lifted` whether the bar shows, and the registry tweens the bottom-edge
elements over 0.12 s, quadratic-out. `p2sr_playback state` prints the lift. The wiki's demo
viewer page says so.

### 2026-12-09 · maintainer · Toasts fit their text and keep clear of footers
**Decision:** On the main menu, a toast whose text wraps to two lines (the blocked-plugin notice)
had its top line cut off, and the toast stack covered the screen's key hints at the bottom and
the backdrop's caption. Toasts should grow to fit one, two or three lines, the stack should stay
clear of every screen's footer and the screen edges, the movement should stay tweened, and the
plugin notice should be worded more tightly.
**Means:** #945: each toast's slot follows the toast's laid-out height (and the UI reads the
screen size before applying queued toasts), and the stack rises above any open screen's
`.footer`, `.hints` and `.backdrop-caption` (the playback bar's `toast-clear` id became
`.footer`). The notice now reads "Blocked the server plugin <name>: P2SR Client doesn't load
other plugins". ui_sandbox has `--toasts one|long|stack`.

### 2026-12-09 · maintainer · Switching Settings categories must feel instant
**Decision:** picking another category in Settings visibly hitched. A switch should take about
one frame, with the usual fade, and the worst one well under a 60 Hz frame.
**Means:** #941 measures every switch and removes the costs (UI restyling, layout, re-reading the
display's modes and data updates on every page turn); `tests/game/settings_switch.cfg` tours the
categories in the game with the frames traced.

### 2026-12-09 · maintainer · A setting keeps co-op's partner view open
**Decision:** Players keep co-op's remote view (the partner's picture) open with a bind that adds
`+remote_view` after another command, which works only because the engine never sends that
second command's release. The client should offer a proper on/off setting instead: off by
default, kept through level changes, restarts and respawns, working alongside the player's own
Remote view key, and allowed in Run mode since it shows the stock view and changes nothing in play.
**Means:** #935: Settings › Timer & splits › Coop › **Always show partner's view**
(`coop_remote_view`, `coop/remote_view.h`). The client holds `+remote_view -1`, a key place of
its own, in coop maps (not during demo playback) and lets go with `-remote_view -1`.
`docs/re/coop.md` ("`+remote_view`") has the evidence; the wiki's Settings and Coop pages say so.

### 2026-12-09 · maintainer · Other server plugins are kept out, not only detected
**Decision:** The client should stop other server plugins, SourceAutoRecord among them, from
loading at all, instead of only noticing them. Since Valve took out `plugin_load`, plugins load
only from `addons/*.vdf` while the engine starts, so the block works there, at runtime and in
memory: no vdf in the game folder is deleted or renamed.
**Means:** #933: `fixes/stability/plugin_block` rewrites the engine's call that loads a vdf's plugin
when `engine.dll` is mapped, before it runs. What it kept out is listed in `p2sr_status`, printed
to the console and shown in a toast. Without the hook (Linux until #942) the existing detection
still marks such a run unverified. `docs/re/server_plugins.md` and the wiki's Legal runs page say
so.

### 2026-12-09 · maintainer · The pre-run check comes up by itself before a run that could count
**Decision:** The player shouldn't have to open the pre-run check. When it has any problem, it
should come up on its own before a start whose result could be submitted: a challenge mode
attempt or a fullgame run started in Run mode, from the menus, Continue or a restart. It never
comes up for Practice-mode starts or when nothing is wrong, and it shouldn't ask again on every
quick restart. It offers each fix, Play anyway and Cancel.
**Means:** #934: the CM browser's Play, the main menu's Continue, Next chamber, the pause
menu's Select chamber in challenge mode, every Restart and the Fullgame screen's starts go
through the check in Run mode. It asks once per set of problems per session: after Play anyway
the same set goes straight through, a different set asks again, and a start with no problems
forgets the set. A restart held in a running map pauses the game under the check. The wiki's
pre-run check page says so.

### 2026-12-09 · maintainer · No progress section in the README
**Decision:** now that a beta is out, the README no longer carries the progress bars and the
recently landed list.
**Means:** the README's progress section, `scripts/progress.py`, its workflow and
`docs/progress/` are removed; the README's note says the client is in beta.

### 2026-12-09 · maintainer · First public pre-release after #931
**Decision:** The maintainer approved a first public pre-release, `v0.1.0-beta.1`. It is cut
from `main` once #931 (the recorded partner's view) has merged.
**Means:** the release is tagged and published from `main` after #931; nothing else waits on it.

### 2026-12-09 · maintainer · The pending hand tests are done
**Decision:** The maintainer ran the hand tests that were still open: a co-op spawn across two
computers, unloading keel, the playback pill, holding number binds in the game, and mods waiting
to apply until the right moment.
**Means:** none of these blocks the pre-release any longer.

### 2026-12-09 · maintainer · The recorded partner aims where its runner looked
**Decision:** In the showcase's Solo Co-op shot, the recorded partner's model and portal gun,
seen from the other robot, don't point where its runner was looking. That is a bug: from the
outside the partner should face and aim as in its run, checked tick by tick against its demo's
recorded view, with the guest's command lag taken into account.
**Means:** #931: the partner's view on the client is set to the run's each frame, as the test
drive's is (in Solo Co-op its model aims with that view). Test mode checks the partner's view on
the server, on the client and as the server sent it against its run. `docs/recorded_partner.md`
and `docs/re/engine_events.md` (`SetActiveSplitScreenPlayerSlot`) describe it.

### 2026-12-09 · maintainer · A board run's ghost runs on the run's own clock
**Decision:** A ghost from a single player board run's demo trailed the run by a few ticks. It
should be placed with the demo's own timer, as the board run's splits now are (#923), and
otherwise behave as before, since showcase clips are being recorded with it.
**Means:** #928: the ghost reads a single player demo through `demos::read_run_positions_file`;
coop demos and demos without the timer are placed by the run's time as before.
`docs/re/ghost.md` ("Where the run starts") says so.

### 2026-12-09 · maintainer · Sample data looks like real runs; a fresh main menu picture
**Decision:** The README's main menu picture should show the current client, and so should any
other picture that has fallen behind. The ui_sandbox samples behind those pictures should look
like real runs: times no runner could get, such as a 9 s PB on Portal Carousel, are wrong.
World records come from the public boards, PBs sit a little slower than them, splits add up,
deltas match their colours and only a segment that beats the best is a gold.
**Means:** #924: every ui_sandbox sample (menu, challenge mode browser and boards, HUD, finish
panel, demos, fullgame, practice partner, console) uses the public boards' WRs and their
runners' names (speedrun.com's times for fullgame), with made-up PBs, attempts and ranks where such
times place. `docs/images/main-menu.png` and the wiki pictures that show sample times were
captured again.

### 2026-12-09 · maintainer · A driven player's view turns evenly every frame
**Decision:** After #921 the driven view in the showcase's Propulsion Flings shot still moves in
steps during fast single-player turns: it follows each game step for most of it and then
stands still for the rest. That is a bug: the driven view should move evenly on every frame,
with no still frames inside a turn, and without losing #921's steadiness, timing or crouch.
**Means:** #922: between two of the run's packets a server step apart, the driven view goes
evenly from one packet's view to the next's instead of through the commands in between, which
are a tick off the packets. The drive counts the frames where its view stood still in a turn.
`docs/recorded_partner.md` ("Driving a player in test mode") describes it.

### 2026-12-09 · maintainer · A board run's own-zone splits and the watched demo's agree with the run
**Decision:** A board run used as the PB and the same demo watched gave different times for the
player's own zones. Both should give the run's real times, placed in the demo at the right tick
(its start, the zone entries, and the demo's length against the board's time).
**Means:** #923: a single player run is placed in its demo by the run's own challenge mode timer,
which the demo's packets carry, for the board run's splits and the watched demo alike. On
Propulsion Intro's #1 run that gives 7.30 and 8.33 for the Ramp and Drop zones, the times a live
drive of the run splits at, not the 7.23 and 8.26 the viewer showed before. Coop demos and demos
without the timer are still placed by the run's time. `docs/re/demo_playback.md` ("Where a single
player run sits in its demo") has the evidence.

### 2026-12-09 · maintainer · A driven player's view is as steady as the runner's
**Decision:** In the showcase clips the driven player's view moves up and down, and the
Propulsion Flings drive also looks choppy. Both are bugs: a driven player's view should be as
steady and as smooth as the runner's own, with no bob, stutter or freezes the run didn't have.
Find the cause of each (steering, pull-backs, view timing, interpolation, skipped command
steps) and fix it, checked frame by frame against the demo.
**Means:** #919: the drive logs each frame's drawn eye and view next to the run's and prints
its motion against the run's. Vertical steering no longer piles up, steering and pull-backs go
by the player's newest command instead of the server's tick, a shot or use within a unit of the
run no longer teleports, and the view is set every frame for the moment the client draws.
`docs/recorded_partner.md` ("Driving a player in test mode") and `docs/re/demo_playback.md`
("A driven player on the screen") describe them.

### 2026-12-09 · maintainer · A board run's splits, a watched demo's end and the sum of best are exact
**Decision:** Three timer readings found while recording the showcase must be right. A board run
measured against the player's own zones splits where that run went through them, not at the
boards' splits of another category taken in order. A watched demo's timer ends on the run's
time, so the final time and its delta show. The sum of best is the best segments of the whole
route added up, also when the PB is a board run that lacks some of the chamber's splits.
**Means:** #918: the boards' segments are matched in order only for a split set a demo can't
replay (`triggers::replayable`); a set of zones takes the run's demo. The timer's route is the
trigger set's checkpoints with the PB's times (the PB's own only when it has splits the set
doesn't), and a run's segment over two of the route's, or its way to the finish before the
route's last split, is no gold (`timer::route_segment`). A watched run is finished from
`timer::watch_end_ticks` before its end, as a demo's last frame comes up to two ticks early.
`docs/triggers.md` and the wiki's Timer and Demos pages say so.

### 2026-12-09 · maintainer · A driven player sees and crouches as the runner did
**Decision:** A player driven from a demo in test mode should look where the demo's runner
looked on every tick, as the demo recorded it, not only where its commands pointed. Its crouch
should come only from what the runner's inputs and state produced: a mid-air crouch the game
wouldn't give a real player is a bug to find and fix at its cause.
**Means:** #916: the drive sets the client's view from the run each frame and checks it against
the demo each frame. Steering no longer lifts the player with the run's recorded upward
velocity, and the drive checks the player's crouch against the runner's.
`docs/recorded_partner.md` ("Driving a player in test mode") describes both.

### 2026-12-09 · maintainer · Test mode can drive a player from a demo (showcase)
**Decision:** For the showcase video and for game tests, a test-mode-only command should drive a
player from a demo's recorded inputs. In Solo Co-op blue replays one runner's demo of a board
run while the recorded partner plays the other's, so it looks like the real coop run. In single
player the player runs a demo while the ghost races another. It uses the recorded partner's own
replay, factored into one shared unit rather than copied. It exists only under `-p2sr_test`:
players never see it, and it has no menu row or wiki page.
**Means:** #915: `recorded_partner::Replay` (`replay.h`) is the per-player replay the partner
plays through. `TestDrive` and `p2sr_test_drive <0|1> <demo file> [run ticks] | off` drive one
or both players with it. `EngineBridge::server_player` reads one player by slot.
`docs/recorded_partner.md` has a "Driving a player in test mode" section.

### 2026-12-09 · maintainer · The recorded partner puts what it drops where the run did
**Decision:** When the recorded partner lets go of an object, the object should end up where the
run's did, not where our physics carries it. To get there the partner may move objects in the
world, but only the ones the run's partner carried or dropped, and only in practice. The engine
side stays in `engine/`, and the feature turns itself off cleanly when the game can't do it.
PortalRex/p2-practice, which places carried objects from recorded state, gets credit for the
idea. It has no license, so none of its code is used.
**Means:** #914: the partner reads what its runner carried from the demo's entities
(`demos::read_carried`) and, from each drop to the object's rest, moves our matching entity onto
the recorded path (`EngineBridge::move_entity`). `docs/recorded_partner.md`, `docs/re/coop.md`
and `docs/re/engine_events.md` are updated to match.

### 2026-12-09 · maintainer · Key & conditions opens on right click, no button
**Decision:** The square icon button on Settings rows that opened "Key & conditions" didn't look
right, so it goes away. A row's Key & conditions now opens only from a right click on the row or
from Shift+Enter, and the hint bar under the list names both.
**Means:** #913: the button, its `key` icon and its click handlers are gone from the Settings list
and the Video, Audio and Controls pages. A right click on a Settings row opens its menu under the
row's controls (above them when there is no room), with the row highlighted; on those three pages
it opens a number's value-bind bar. Rows without one ignore it. This replaces the parts of the
two 2026-12-08 entries that gave the menu a labelled button, then an icon button. The wiki's
Settings and Controls pages say so.

### 2026-12-08 · maintainer · The recorded partner replays board runs as well as local ones
**Decision:** A partner replayed from a board run has to be as accurate as one replayed from a
run recorded on this computer: its portal shots land where the run's did and the cubes it drops
end where the run's ended. Board runs of orange are guest recordings, so this is about replaying
a guest's inputs on the run's own timing. A contributor's practice tool, which drives the partner
from the run's recorded state, was given as a reference to learn from; its code isn't used.
**Means:** #912: the partner runs a guest's commands as late as the run's server ran them,
measured from each demo's packets (`demos::command_lag`). This corrects the 2026-12-08 entry
below, "A recorded partner should play like a real player": a guest's recorded command ticks
don't carry its latency. `docs/recorded_partner.md` and `docs/re/coop.md` are updated to match.

### 2026-12-08 · maintainer · A run that had cheats on stays not legal
**Decision:** The run badge reflects the whole attempt or run, not only the present moment. If
sv_cheats or host_timescale were changed at any point while an attempt or run was going, it stays
"Run · not legal" after they are set back, until that attempt is over. Such a run never counts:
challenge mode already held this for storing attempts and the leaderboard upload, and full game
runs now do too. Solo Co-op runs, where cheats are allowed, are not affected.
**Means:** run mode remembers the two settings for the attempt or run going on (#911), with two
new reasons ("sv_cheats was on in this run", and the same for the timescale). This memory clears
when the attempt resets or starts again, when a map loads outside a run, or when the mode
switches. A finish keeps it until the next start, so the badge agrees with the finish panel. The
pre-run check and the finish panel name the new reasons. A full game run that had a counting
reason is no longer stored, so it can't set a PB or golds. Wiki: What-counts-as-a-legal-run.

### 2026-12-08 · maintainer · Searching never freezes the menu
**Decision:** Typing in a search field must never stall the menu. What a key costs has to stay
well inside one frame, and the results still fade instead of popping. Moving work to another
thread was offered as one way; the aim is the frame time, not the thread.
**Means:** the Settings search (#910) keeps the work per key small on the UI thread itself: only
the page that is typed in shows the results, the results list keeps its rows and changes them in
place (a row that shows something else fades in again), a key that finds the same matches
changes nothing, the list shows at most 32 rows (the note asks to type more past that), result
rows and the settings rows' text are laid out without nested flex boxes, and hidden documents
aren't laid out (an RmlUi patch, `third_party/rmlui/P2SR_PATCHES.md`). Matching stays on the
game thread: it takes about 0.2 ms. ui_sandbox's `--frame-times` prints what each recorded frame
costs, to measure keys with a `--timeline`.

### 2026-12-08 · maintainer · Binds is part of the Controls page
**Decision:** Settings has one Controls page instead of Controls and Binds. It is one scrolling
list: the mouse first, then every key bind section in the order Binds had, then Setting binds.
Setting binds (the binds that set a client or game setting, such as a number's toggle or hold
modes) is its own section in the navigation and is listed even while it has no row. Making a
setting bind, from a Settings row's key menu or from a number's Key & conditions on Controls
itself, scrolls Controls smoothly to the new row, with the same glide the section navigation
uses, and keeps the row in view while it waits for a key.
**Means:** `page_t::binds` and the Binds page's id, screen and title are gone (`page_count` is 3);
every key row is on `page_t::controls`. Controls' Restore defaults resets the mouse and the keys
together, with one Undo, and the "Restore default binds" wording is gone. An empty Setting binds
shows a short note on how to add one. A page that opens at a sub-section now waits for its list's
layout before it scrolls (`ScrollSpy`), so a jump into a page no longer stays at the top. Config
storage is unchanged: settings are saved by name, and the "Binds" section text of the old key
settings never named a page. Help text, comments, test scripts and the wiki now say Controls.
The 2026-12-01 entry's one Binds page is now the Controls page.

### 2026-12-08 · maintainer · Render scale and Intensity count as verified
**Decision:** Render scale below 100% (`mat_viewportscale`) and Intensity other than 1.0
(`r_intensity`) are now treated as verified. Changing either no longer marks a run as not
verified. This reverses the 2026-12-02 entry that held them back.
**Means:** the mechanism behind that entry is gone, not switched off:
`DisplayAdjustments::unverified( )` and `display_unverified( )`, `RunMode::set_display_source`,
the display argument of `run_mode::make_badge` and `setup_run_status`, and the pre-run check's
Render scale and Intensity lines with their fixes. The two Video rows no longer say the badge
changes. Only an active `pending_approval` row (none but the modpacks, which have their own
reason) makes the badge say "fixes not verified" now. The wiki's pages were updated to match.

### 2026-12-08 · maintainer · The game options, Triggers and Modpacks pages scroll like the client pages
**Decision:** Video, Audio, Controls, Binds, Triggers and Modpacks work the way the client's
settings pages have since #898: each is one scrolling list of all its sections under their
headings, a section clicked in the navigation is scrolled to smoothly and highlighted, and the
highlight follows the scroll. Page Up and Page Down walk the sections and go on to the pages
around, as on the client pages.
**Means:** #902 reuses the one scroll spy (`ui/elements/scroll_spy.h`) through Settings' shared
navigation (`SettingsScreen::bind_navigation`, `set_subsection`, `turn_from`), so no page has its
own copy. Up and Down on the game options pages move through the whole page. The Triggers page
lists the player's own sets first, then the base sets, and gets Page Up and Page Down too. The
wiki's pages for these screens were updated.

### 2026-12-08 · maintainer · The notify area at the top left is off by default
**Decision:** **Lines at the top left** (`contimes`) starts at 0, so no console lines show at
the top left of the screen unless the player turns it up in Settings.
**Means:** the client's default for the row is 0 (it was 8). Configs that saved another value
keep it. The Settings wiki page says so.

### 2026-12-08 · maintainer · Row popups stay on screen; number keys get the toggle rows' hold modes
**Decision:** a row's menu (and any other popup opened from a row) must never run off the
bottom of the screen; the bar that binds a number keeps its buttons inside its outline; and a
number's key offers the same three modes as an on/off row's: toggle between the two values,
the second value only while held, the first value only while held, worded and chosen the same
way on Settings rows and on the game options' rows.
**Means:** #903: `<keep-on-screen>` (`ui/elements/keep_in_view.h`) opens the row menu and the theme's
dropdown above their button when there is no room below, or as far up as fits, and keeps them
unseen until placed so nothing jumps. The number bar grows down over the list with a segmented
choice (Toggle · Second value while held · First value while held), the two fields and compact
buttons; the key capture prompt's Cancel is compact too. The holds are
`+p2sr_setting_second` / `+p2sr_setting_first <setting> <a> <b>`: down sets the held value,
up the other one, each saved as typing it is. A `p2sr_setting_switch` bind saved before stays
the toggle. The wiki's Settings and Binds pages describe the modes.

### 2026-12-08 · maintainer · Settings pages are balanced scroll lists; row buttons become icons
**Decision:** the client's settings are spread over several pages of similar size instead of one
"Client" page holding nearly everything. Each page is one scrolling list of its sections with
headings; the navigation scrolls smoothly to a clicked section and its highlight follows the
scroll. A row's "Key & conditions…" and Reset buttons are small icon buttons whose names show as
tips, on Settings and on the game options pages alike.
**Means:** #898 puts the grouping in one table (`features/settings/settings_layout.cpp`):
Timer & splits, Practice, HUD & crosshair, Demos & boards, Performance, General, then Mod
settings. The list's scroll spy is `ui/elements/scroll_spy.h`. The icons are `key` and `reset` in
`ui/theme/icons` (`restart` keeps meaning restart). Shift+Enter and Delete still open the menu
and reset, and the hints under the list still name them. "Reset section" in headings stays a
text button. The labelled button of the keyboard entry (#872) becomes the key icon, its label
the tip. The wiki's Settings paths were updated to the new pages.

### 2026-12-08 · maintainer · The console's filter text is a setting kept between sessions
**Decision:** for the console filter asked for in #897, the maintainer chose the client console's
own filter, not the game's `con_filter_*` variables: its text is remembered from one session to
the next and can be edited both in the console and in Settings.
**Means:** #897: *Settings > Client > Console* gets **Filter** (text, empty by default: no filter).
The console's Filter box starts with the saved text; what is typed into the box is stored in the
setting and saved when the console closes; changing the row changes the box at once. The game's
`con_filter_enable`, `con_filter_text` and `con_filter_text_out` stay untouched.

### 2026-12-08 · maintainer · Applying a mod change: restart only if it is safe, else quit
**Decision:** the Mods page's way to apply a changed switch restarts the game only through a
restart path the client already has, or by closing the game cleanly and starting it again
through the client's own launcher without touching the game folder. If that can't be done
safely, the page offers to quit instead and says so.
**Means:** the client has no game restart path (only the level restart), so #880 adds "Quit to
apply", which asks before it quits. A real restart would need the launcher to wait for the old
game to end, which is a separate task.

### 2026-12-08 · maintainer · The console: developer always on, no penetration error boxes, its display settings in Settings
**Decision:** the game's developer output stays on without being a player setting; the console's
display settings players use belong in Settings; the game's physics penetration error boxes are
off by default. All of it stays changeable from the console for the session.
**Means:** #897: the **Developer messages** row is gone; the client runs `developer 1` and
`phys_penetration_error_time 0` once at the start (the game's help: it only sets how long the
vphysics penetration error boxes show; no cheat flag, no gameplay change). *Settings > Client >
Console* keeps **Lines at the top left** (`contimes`) and gets **Seconds at the top left**
(`con_notifytime`, 8 by default, 1 to 60). These are display settings: the feature table and Run
mode treat them like the console itself (allowed). The game's own console filter
(`con_filter_enable`, `con_filter_text`, `con_filter_text_out`) got no rows: in the game it passes
on only the matched pieces of a line, not whole lines, so the client's console showed fragments;
the console's own filter field stays the console filter (#847) until the maintainer decides
otherwise on #897.

### 2026-12-08 · maintainer · Settings works by keyboard; one label for a row's menu
**Decision:** following the entry below, the Settings screen gets full keyboard use with no
gamepad code, and a row's menu is opened by one labelled button everywhere.
**Means:** #872 adds the keyboard model only (rows, values, sections and pages, the row's menu,
Reset). The button that opens a row's menu is labelled "Key & conditions…", and the game
options' rows (#873) use the same label.

### 2026-12-08 · maintainer · Keyboard and mouse only, no controller support
**Decision:** the client doesn't need controller or gamepad input anywhere; nobody plays it with
one. Every screen is driven by keyboard and mouse.
**Means:** no task adds gamepad navigation, gamepad binds or controller prompts, and a review
finding that asks for them is closed as not needed.

### 2026-12-08 · maintainer · Every finding of the UX review gets fixed
**Decision:** the maintainer had three reviewers go over the client's screens with ui_sandbox
captures and wants all of their findings fixed, not only the serious ones.
**Means:** the findings became issues #871 to #874. #871: the run badge has one shared template
(`theme/run_badge.rml`) with a colour per level on an opaque base, toasts clear the HUD's
bottom-right elements and the demo playback bar, slide when the stack changes, keep errors up
longer and show at most three, and `ui_sandbox --screenshot name.png` writes a real PNG.

### 2026-12-08 · maintainer · The portal hitch on Future Starter's panel gets fixed, whoever causes it
**Decision:** the one-frame hitch for each portal placed on the moving wall panel in sp_a1_intro6
(#845) is to be fixed even if the stock game turns out to cause it. Before calling something stock,
it has to be timed in the game with no client loaded at all, not only with the client's features
off.
**Means:** #845 was reopened and timed in the stock game (D3D9 and `-vulkan`): the stock game has
no hitch there. It came from the in-memory savestates' allocator hook, which is always installed;
`docs/re/savestates.md` ("The CRTs' per-thread data") has the cause and the fix, and
`tests/game/portal_panel.ps1` checks it.

### 2026-12-08 · maintainer · A recorded partner should play like a real player
**Decision:** practising with a recorded partner should feel like playing with a real player: it
follows chamber changes, the player can be either robot, and ping is taken into account. The
work starts from a written plan.
**Means:** #848: `docs/recorded_partner.md` is the plan, and #852 to #857 are its steps (the
server's clock, steering and exact shots, chamber changes, playing as orange, pings and taunts,
the Practice and Board UI). The partner doesn't simulate a latency: its recorded commands run on
the server ticks their client made them for, which already carry the recording player's latency.

### 2026-12-08 · maintainer · The console: developer on, its settings, the game's completion
**Decision:** the client's console starts with the game's developer messages on, with settings
for them and the on-screen line count. It offers the game's own argument completion (map names
for `map`, say), and Tab goes through every match, not only the ones shown.
**Means:** #847: *Settings > Client > Console* gets **Developer messages** (on by default:
`developer 1`) and **Lines at the top left** (`contimes`, 8 by default, 0 to 32). The
console's own filter field is the console filter. The game's completion function runs on the
game thread when the typed line changes (docs/re/console.md). The suggestion list shows 8 at a
time and scrolls with Tab. Tab after a value typed without a completion no longer replaces it
with the bare command name.

### 2026-12-07 · maintainer · In coop the host's Run / Practice mode is both players'
**Decision:** in coop, the host's Run or Practice mode applies to the guest too: the guest
follows each switch, can't switch on its own, and gets the practice tools the game allows a
guest while the host is in Practice.
**Means:** #844: a P2SR host sends its mode over the coop link (`mode run|practice`, even with
the link's row off); the guest's switch and bind show a toast saying the host picks the mode. A
guest can noclip while the host has `sv_cheats` on; its other tools stay unavailable with the
reason. On leaving Practice the host holds `sv_cheats 0` for two seconds so the guest's noclip
goes off first (docs/re/coop.md). With a stock partner nothing changes.

### 2026-12-07 · maintainer · A coop run finishes at the flags
**Decision:** a coop challenge mode run that goes to Practice and back to Run, restarts and
reaches the flags must finish.
**Means:** #843: the client finishes a coop CM run when both players' flags are in, as single
player does at its flag, instead of waiting for the game's result message. The game sends that
message only inside a match session that never had cheats on (docs/re/coop.md), and Practice
turns cheats on. The message still finishes a run that is still running. `p2sr_test_teleport`
takes an optional player number (1 is a coop host's partner) for the tests.

### 2026-12-07 · maintainer · The challenge mode flags work in coop
**Decision:** the challenge mode end flags must work in coop.
**Means:** #841: a coop map the client starts in challenge mode outside the game's own challenge
mode session (Solo Co-op from the Practice screen, a recorded partner, a chamber started with a
partner) has its end flags on every load, the first one included. The client sets
`sv_bonus_challenge` right before the server's level init, which is when the game decides whether
to spawn the flags, through a new hook on `IServerGameDLL::LevelInit` (docs/re/engine_events.md).
A coop map started with challenge mode off gets no flags, even right after a run with it on.

### 2026-12-07 · maintainer · The player guide moves to the wiki
**Decision:** the player guide belongs on the repository's GitHub wiki rather than in `docs/`.
**Means:** #838: the 15 pages of `docs/guide/` are wiki pages now (the index is Home, a sidebar
lists them), with links between them as wiki page links and their pictures in the wiki's
`images/`. `docs/guide/` and `docs/images/guide-*.png` are removed, and the README and docs link
the wiki. AGENTS.md and the PR template say a player-facing change updates its wiki page, through
the `aIIison/client.wiki` git repository. The 2026-12-02 "A player guide in docs/guide" entry
still holds for what the guide says; only where it lives changes. Older entries that name a
`docs/guide/` page mean the wiki page of the same title.

### 2026-12-07 · maintainer · A VPK in the modpacks folder is a modpack
**Decision:** a VPK put straight into the `modpacks` folder should load, not just a folder.
**Means:** #837: `find_packs` lists every single-file VPK and every `_dir.vpk` at the top of the
modpacks folder as a modpack named after the file; a directory file's archives go with it. Such a
modpack is read, refused for a `.phy` and mounted from a copy exactly as a folder's own VPK is.
docs/guide/mods.md is updated.

### 2026-12-07 · maintainer · Practice can start maps in challenge mode
**Decision:** the Practice screen should let the player choose whether a map starts in challenge
mode, and practising with a recorded partner should always be in challenge mode.
**Means:** #833: a **Challenge mode** switch on the Practice screen, kept in the hidden
`practice.challenge_mode` setting. Single-player maps start through the game's own challenge mode
session, and maps started with `map`, `changelevel` or `ss_map` (Solo Co-op) get
`sv_bonus_challenge` at every start of that level, so a restart keeps it. The recorded-partner
start always asks for challenge mode. docs/guide/practice.md is updated.

### 2026-12-07 · maintainer · In practice the Restart key restarts any level
**Decision:** the Restart key should work outside challenge mode too: in practice mode it starts the
current level again from its start, the way it restarts a chamber in challenge mode.
**Means:** #832: `restart::plan_reset` restarts the level in practice on any map (`restart_level`,
or `mp_restart_level` for a coop host; a guest leaves it to the host). Run mode is unchanged: a
chamber restarts, and outside challenge mode the fullgame run resets. docs/guide/binds.md and
menus.md are updated.

### 2026-12-07 · maintainer · The ghost model matches its trail and moves smoothly
**Decision:** the untextured ghost model should be the same blue as its trail, and it should move
smoothly instead of once a tick.
**Means:** #806's follow-up tints the model in the accent at about half its brightness, because the
game brightens a model's colour on its way to the screen and turned the accent cyan. The model,
its pose and the trail are drawn at a clock that moves on by each frame's time between the game's
ticks (`ghost_clock`), so they move every frame. docs/re/ghost.md notes the brightening.

### 2026-12-07 · maintainer · Ghosts are the player model again, untextured
**Decision:** the ghost should be the player model after all, but drawn without its textures in a
see-through look close to the flat figure's. This replaces the 2026-12-06 "Ghosts are flat figures
again" entry; the figure stays only as the fallback where the model can't be drawn.
**Means:** #806 brings back `engine/world/player_model.*`, its signatures and docs/re/ghost.md notes,
and draws the model in the game's untextured `debug/debugtranslucentsinglecolor` material through
its own copy of the model's renderable vtable, tinted in the figure's accent at the same opacity;
`p2sr_status` says whether the ghost is the model or the figure. docs/guide/timer-and-ghost.md is
updated.

### 2026-12-07 · maintainer · One switch edits every HUD layout
**Decision:** the HUD editor's proposal for changing several layouts at once is approved: a
switch on the bar that makes every edit apply to all the layouts, plus a button that copies the
edited layout over the others.
**Means:** #803 adds **Edit all layouts** and **Copy to all layouts** to the HUD layout editor;
the element picker's own "All layouts" switch is folded into it, and the selected element's
**All layouts** button is now **Copy to all**. docs/guide/hud.md is updated.

### 2026-12-07 · maintainer · No coop loading videos
**Decision:** the game's coop loading videos shouldn't play; keeping them from starting is better
than stopping them once they run.
**Means:** #823 keeps the four coop loading videos (`coop_bots_load`, `coop_bots_load_wave`,
`coop_bluebot_load`, `coop_orangebot_load`) from starting in the client's
`playvideo_end_level_transition` wrap, on the host and the guest; the client's loading screen
covers those loads. Other videos play as before. docs/re/coop.md and docs/guide/coop.md are
updated.

### 2026-12-07 · maintainer · Dev builds say which commit they are
**Decision:** a build made from a checkout shouldn't all report the same `0.0.0-dev`; each one
should carry its own version so testers and bug reports can tell builds apart.
**Means:** #822 works the version out on every build (`cmake/version.cmake`):
`0.0.0-dev.<commit count>+<short hash>`, with `.dirty` for uncommitted changes. Release builds
keep the version they are given. Update checks still treat these as dev builds.

### 2026-12-07 · maintainer · Invites accept from a card; Swap host gets its own icon
**Decision:** taking a friend's coop invite should be one click on a popup, not a trip through the
challenge mode browser and a chamber to the coop lobby. The pause menu's Swap host entry should
show a swap icon, not the client's logo.
**Means:** #816 shows the newest invite of each friend as a card with Accept and Dismiss on the
main menu and the pause menu (`coop_lobby::InviteCard`), and the arrival toast says where it is;
the pause menu uses `theme/icons/swap.tga` for Swap host. docs/guide/coop.md is updated.

### 2026-12-06 · maintainer · Ghosts are flat figures again
**Decision:** the ghost should look like a ghost, not a textured player: a flat, half-opaque
figure with an outline, as the first ghosts were. This replaces the player-model part of the
2026-12-03 ghost rule; in coop only the ghost of the robot being played still shows.
**Means:** #806 draws every ghost as the client's figure (`ghost::draw_figure`, crouched when the
run was) and removes the player-model code (`engine/world/player_model.*`, its signatures and
docs/re/ghost.md notes); docs/guide/timer-and-ghost.md is updated.

### 2026-12-06 · PortalRex · Test runs keep the LiveSplit mod off
**Decision:** a test run must never reach a LiveSplit open on the same computer, so the client's
bundled LiveSplit mod is off in every run the test scripts start.
**Means:** #817 adds `Initialize-TestConfig` to `scripts/lib/game_process.ps1`: each run's own
`config.ini` starts with `mods.livesplit = 0` (and the frame cap where the script uses one) unless
the test's config already names it. `game_test.ps1`, `coop_test.ps1` and `bench.ps1` use it.

### 2026-12-06 · maintainer · Trigger zones start hidden in Practice mode
**Decision:** the practice trigger view (*Show triggers*) is off in a fresh config; turning it on
stays a Settings choice.
**Means:** [#807](https://github.com/aIIison/client/issues/807): the `trigger_view` row's default
is 0. As for the `newer_dxvk` default, the maintainer's own issue stands in for the contract issue
a default change needs. A config that has it on keeps it on. The Practice and Settings guides say
it starts off.
### 2026-12-06 · maintainer · A lighter default HUD
**Decision:** a fresh HUD shows less: the Inputs, speed and Attempt elements start off in every
mode's layout and stay in the editor's picker. A layout someone already saved keeps what it has.
**Means:** [#802](https://github.com/aIIison/client/issues/802). The request named a "Velocity"
element; the Velocity readout was already off, so the Speed element (the speed meter) is the one
turned off. `docs/guide/hud.md` says what a new HUD shows.

### 2026-12-06 · maintainer · A recorded coop partner replays its inputs and comes from board runs
**Decision:** for practising a coop map with a partner played back from a demo, the partner runs
the demo's recorded inputs and is moved back to the recorded position when it drifts. Its demo
comes from a board run. A pull-back is shown on screen, and a setting can turn that off.
**Means:** [#775](https://github.com/aIIison/client/issues/775) is split into
[#795](https://github.com/aIIison/client/issues/795) (reading every field of a demo's user
commands), [#796](https://github.com/aIIison/client/issues/796) (an engine provider for one
player's commands) and [#797](https://github.com/aIIison/client/issues/797) (the practice feature).

### 2026-12-06 · maintainer · A PNG decoder library may be vendored
**Decision:** the client may use a third-party PNG decoder library for the crosshair and portal
indicator pictures, rather than a hand-written one.
**Means:** [#781](https://github.com/aIIison/client/issues/781): stb_image 2.34 is vendored in
`third_party/stb/` (PNG only, see `THIRD_PARTY_NOTICES.md`); `decode_image` also reads PNG files.

### 2026-12-06 · PortalRex · Test copies never transfer files with a server
**Decision:** after a public warning about a Source remote-code exploit through coop, every game
copy the test scripts start has custom file downloads and uploads turned off.
**Means:** `scripts/lib/game_launcher.cs` writes `cl_allowdownload 0` and `cl_allowupload 0` into
the test profile's `config.cfg` (the game runs `config.cfg` again after `autoexec.cfg`, so only
that file holds archived cvars), and `scripts/lib/game_process.ps1` adds all four
`cl_`/`sv_` `allowdownload`/`allowupload` cvars at 0 to the command line on both OSes.

### 2026-12-06 · maintainer · Solo Co-op full screen uses ss_pipsplit 2
**Decision:** while the "only your robot's view" row is on in split screen, the game's
`ss_pipsplit` is 2, because at the game's default of 1 the shown robot's view doesn't fill the
screen on some setups.
**Means:** [#772](https://github.com/aIIison/client/issues/772): the fix holds `ss_pipsplit` at 2
while both slots are local players and the row is on, and puts the player's own value back when
the row goes off, the map is left or the client unloads. Online coop is not changed. The RE note
and the Settings guide say so.

### 2026-12-06 · maintainer · The Inputs element's shortest press is one of its options
**Decision:** how long a press stays lit on the Inputs element is set with the element's other
options in the HUD editor, not as a row in Settings > HUD.
**Means:** [#787](https://github.com/aIIison/client/issues/787): the Inputs element has a
**Shortest press shown** option (per layout); a value from the old `hud_inputs_hold` setting moves
into the layouts once, and the old row is no longer listed. The HUD and Settings guides say so.

### 2026-12-06 · maintainer · The crosshair size steps through real window heights
**Decision:** the - and + buttons of the crosshair size row move between common window heights
(480, 720, 1080 and so on), not one pixel at a time.
**Means:** [#788](https://github.com/aIIison/client/issues/788): the row walks a list
(`window_heights`, `listed_step`); a height typed by hand still works. The guide's Settings page
says so.

### 2026-12-05 · maintainer · Coop is tested as real online coop, not only splitscreen
**Decision:** coop changes need a way to be checked between two real games, a host and a guest,
not just in splitscreen, so that the host swap in particular can be tested. The host swap itself
should be close to one click: each player presses the same entry, and the swap happens once both
have.
**Means:** `scripts/coop_test.ps1` runs two hidden, muted copies on one computer, the guest
connecting to the host over loopback; `p2sr_expect_state` checks `coop_role` and `partner`.
docs/testing-coop.md says how it works and what it can't reach: a real swap needs two Steam
accounts ([#782](https://github.com/aIIison/client/issues/782)). The one-click swap is its own issue.

### 2026-12-05 · maintainer · Split screen shows only the controlled robot
**Decision:** in split screen coop, the view of the robot you are controlling fills the screen.
**Means:** [#772](https://github.com/aIIison/client/issues/772): the `ss_fullscreen_active` row
(appended, on by default, allowed) lays the controlled robot's view over the whole screen and
follows the Switch robot key; docs/re/splitscreen.md, the settings guide and docs/verification.md
say so.

### 2026-12-05 · maintainer · Savestates work in split screen
**Decision:** savestates should work in split screen coop, as in single player.
**Means:** [#771](https://github.com/aIIison/client/issues/771): Practice lets the in-memory
savestates save and load while both coop players are on this computer; online coop still refuses
them. `tests/game/splitscreen_savestates.cfg` checks it; the practice guide says so.

### 2026-12-05 · maintainer · Coop maps from the Practice screen start Solo Co-op
**Decision:** picking a coop map on the Practice screen without a coop game running starts it in
Solo Co-op instead of doing nothing. A practice partner played back from a demo is a possible
later mode.
**Means:** [#770](https://github.com/aIIison/client/issues/770): outside a coop session the Practice
screen starts a coop map with `ss_map`, like the Fullgame screen's Solo Co-op (#401); a host still
starts it with the partner, and a guest still can't. The demo partner is #775. The practice guide
says so.

### 2026-12-05 · maintainer · Instant savestates aren't a setting; no portal gun shadow is allowed
**Decision:** savestates are always the in-memory kind when it can start, with no setting to switch
it off. They work in Practice mode only, so they don't count against runs. The verifiers approved
the setting that keeps shadows off the portal gun.
**Means:** [#769](https://github.com/aIIison/client/issues/769) (contract): the `instant_savestates`
row is removed from `core/feature_table.h`; the client always installs the in-memory savestates and
falls back to save files when they can't start. `-p2sr_file_savestates` makes a scripted game use
the save files (`tests/game/savestates.ps1`). `no_viewmodel_shadow` is `allowed`, so a stock setup's
badge reads "Run · legal". The pre-run check and Settings lose the instant savestates row; the
guides and docs/verification.md say so.

### 2026-12-05 — maintainer — Ui can take a screen away (contract)
**Decision:** the contract change in #767 is approved as proposed, append only: `Ui` gets `remove_screen( id )`, and adding a screen id that already exists replaces that screen instead of adding a second one.
**Means:** `ui/ui.h` and its section of docs/contracts.md gain the call and the replace rule; the mod loader removes a mod's screens when it unloads (#762).

### 2026-12-04 — maintainer — Game objects use the SDK's names
**Decision:** a field the game owns is named as the Source SDK names it (`m_vecOrigin`, `m_fFlags`, and a plain name where the SDK has no prefix). Our own structs keep `m_` snake_case. Engine, fixes and frontend code read game objects through typed fields and named methods, never through raw offsets.
**Means:** [#725](https://github.com/aIIison/client/issues/725). `docs/style.md` has the naming row and the rule on reading game objects. Each PR of the issue renames the fields it uses, checked against the SDK headers and `docs/re/`; there are no rename-only PRs.

### 2026-12-04 · maintainer · A coop pair of splits is one checkpoint
**Decision:** a chamber's Blue and Orange splits of the same place show as one checkpoint. Its time is
the later of the two hits, and each player's own time stays visible.
**Means:** [#723](https://github.com/aIIison/client/issues/723): the HUD, comparisons, golds and sum of
best use checkpoints (`data/checkpoints.h`). Trigger sets, stored splits, timer events and the coop link
keep one split per player. The coop guide and docs/triggers.md say so.

### 2026-12-04 · maintainer · The sum of best includes the way to the finish
**Decision:** the time from the last split to the finish is a segment like any other: it has a gold,
named after the chamber's stop rule, and counts in the sum of best.
**Means:** [#722](https://github.com/aIIison/client/issues/722): imports and finished attempts store it;
it isn't a split, so the split rows stay as they are. docs/triggers.md and the timer guide say so.

### 2026-12-04 · maintainer · Savestates are instant by default
**Decision:** savestates use the in-memory kind without a setting to find, at about 350 MB each. The
game's own save files stay as the fallback. Savestates still work in Practice mode only.
**Means:** [#713](https://github.com/aIIison/client/issues/713): the `instant_savestates` row is on by
default. It stays `pending_approval`, since it replaces the game's memory manager in Run mode too, so
a stock setup's badge reads "Run · fixes not verified" until verifiers approve it.

### 2026-12-04 · maintainer · Newer DXVK is allowed in runs
**Decision:** Newer DXVK is approved for runs. The client as a whole still isn't approved for
submissions to the boards.
**Means:** [#720](https://github.com/aIIison/client/issues/720): the `newer_dxvk` row is `allowed`,
so a stock setup's badge reads "Run · legal"; the player guide and docs/verification.md say so.

### 2026-12-04 · maintainer · Virtual calls on game objects go through interface classes
**Decision:** a virtual call on an engine object is written inside the interface class for that object in `src/engine/interfaces/`, and the code that needs it calls that class's named methods. `call_virtual` stays the one shared helper. A class keeps its own slot numbers and version string.
**Means:** [#724](https://github.com/aIIison/client/issues/724): `sdk::IInputStackSystem` in `src/engine/interfaces/input_stack.h` replaces the raw calls in `frontend/menu_cursor.cpp`, and its slots leave `frontend_signatures_t`, since they are the same on both OS. `docs/style.md` states the rule, and `docs/re/frontend.md` names the methods. The other raw call sites are tracked in #725.

### 2026-12-03 · PortalRex · An event for crouch flying
**Decision:** the contract change in #692 is approved as proposed, append only, while the
maintainer is away.
**Means:** `core/events.h` and its section of docs/contracts.md gain `crouch_fly`, so #653 can make
crouch-fly splits work.

### 2026-12-03 · PortalRex · Open issues released while the maintainer is away
**Decision:** every open issue is ready to work on and assigned to PortalRex while the maintainer
is away for a few days, including work the maintainer had started.
**Means:** all open issues are labelled `agent-ready`; #612 and #619 continue on their existing
branches. #387 still waits for verifiers.

### 2026-12-03 · maintainer · Config can return a stand-in value
**Decision:** the contract change in #620 is approved: `Config` gets `set_override`,
`clear_override`, `overridden` and `saved` as proposed, append only.
**Means:** `core/config.h` and its section of docs/contracts.md gain them, so a Settings row's
condition or hold bind can act on any row without changing the saved value.

### 2026-12-03 · maintainer · UI, trigger editor, split and practice feedback
**Decision:** after trying the client, the maintainer asked for these fixes and features:
- **Triggers:** a split rule tied to a map trigger stays in the editor when that map entity is gone; crouch-fly splits need a live event and an editor control; switching Practice to Run always clears the overlay; clicking a trigger in the world selects its rule; the editor's spacing is tidied and the fired-input list moves into its own window.
- **Settings and menus:** a row's bind can be removed from its own menu; Ctrl+F focuses search on every screen that has one; numeric rows can be typed anywhere and bound to two values, with modifier steps; category and sub-section switches crossfade, and returning to the main menu fades too; long times never overlap each other or the next column; a menu's times are loaded before its list is shown.
- **Runs and data:** practice never saves golds; golds get a default baseline from the player's board PB splits; sum of best is unknown when any split has no gold; Practice mode turns `sv_cheats` on by itself; the ghost always races the run selected in Compare, not the PB after a finish; single-player demos stay tick-aligned after seeks.
- **HUD:** an element can be added or configured in every mode layout at once; the type-anywhere, modifier-step and two-value bind rules cover HUD numeric options too.
- **Ghosts:** the ghost is drawn with the player model (Chell in single player, Atlas and P-body in coop), and in coop only the ghost of the role being played is shown.
- **Coop demos:** a coop board run offers both the blue and the orange demo from the menu, and the viewer switches between them mid-playback while keeping the time and splits.

**Means:** #641 to #667. The crossfade replaces the "instant category switch" part of the 2026-12-01 decision (#310); the ghost rule clarifies #371; the crouch-fly event needs its own `core/events.h` contract issue. These are filed for scheduling, not `agent-ready` yet, because several share a scope folder.

### 2026-12-03 · maintainer · Coop spawn fix always on, with no pause screen
**Decision:** the coop spawn fix, after SourceAutoRecord's PR #393, is always on and has no
setting. The short pause it makes at high ping only holds the game still. It shows no CM board or
pause screen.
**Means:** #624 adds `coop_spawn_fix`, an allowed row with no Settings entry. The hold hides the
pause image on both sides (docs/re/coop_spawn.md). It acts only when the partner's client
follows the host's schedule; with any other partner the host plays stock (docs/guide/coop.md,
docs/verification.md).

### 2026-12-03 · maintainer · Store read for where resets end
**Decision:** the contract change in #618 is approved: `Store::reset_segments` is added as proposed, append only.
**Means:** `data/store.h` and the `data/store.h` section of docs/contracts.md gain the read; the attempt stats view (#614) reads it directly, its callback is removed, and the reset map shows in game and in the guide.

### 2026-12-03 · maintainer · New features: setting conditions and binds, search, pre-run check, splits, stats, movement HUD, sharing, coop connection
**Decision:** the client gets these features:
- a right-click menu on Settings rows that limits a row to single player or coop, to blue or orange, or to CM, fullgame or practice, and binds any on/off row as a toggle, hold-on or hold-off key;
- a search box in Settings;
- a pre-run check screen that lists what keeps an attempt from counting or from being verified, each with a fix;
- sum of best, the possible time save per split, and gold splits;
- attempt stats per chamber and where attempts get reset;
- practice-only jump and strafe stats on the HUD;
- export and import of HUD layouts and trigger sets;
- the coop connection quality on the HUD.

Showing the partner's inputs isn't wanted.
**Means:** #609 (conditions and binds), #610 (search), #611 (pre-run check), #613 (splits), #614 (attempt stats), #615 (movement HUD), #616 (sharing) and #612 (coop connection). A row's condition can only turn it off, never past Run mode.

### 2026-12-03 · maintainer · Test content may come from the game's files, never into the game folder
**Decision:** for #606 the maintainer allowed in-game tests to build their test modpacks from the
game's own files (player models out of its VPKs), read without changing anything, and only into
the test run's own data folder. Agents leave the maintainer's real data folder and its modpacks
alone, and test with a data folder of their own.
**Means:** `tests/game/modpacks.ps1 -Players` builds its player model pack this way, as the
existing model swap step already did; the rule that the game install is never modified is
unchanged.

### 2026-12-03 · maintainer · The performance fixes are allowed in runs
**Decision:** verifiers reviewed p2boost's performance fixes and attached conditions to five of
them: no timescale drift from `frame_limiter`, `vgui_shadow_skip` only in the coop lobby,
`shadow_depth_fps` only at 0 or 30 to 1000, and cheat protection for `shadow_cull` and
`vgui_screen_fps`. #580 met each one (limiter fixed and measured, hub-only skip, a Run mode
minimum of 30, the last two removed), so the maintainer treats the performance fixes as verified.
The three load rows are the client's own but match commands the rules allow
(`ui_loadingscreen_*`, `sar_loads_uncap`), so they go with them. The client as a whole still isn't
approved for submissions (R-ext).
**Means:** all 14 rows of the `performance` group in `core/feature_table.h` are `allowed`. Still
pending: `newer_dxvk`, `modpacks`, `no_viewmodel_shadow`, and Render scale below 100% or
Intensity other than 1.0. The badge reason for those reads "Unverified fixes on" (badge text
unchanged, "Run · fixes not verified"), and the run-finished reason "unverified fixes were on".
`shadow_depth_fps` keeps its Run mode minimum of 30. The settings notes, `AGENTS.md`'s Run mode
rule, `docs/plan.md`, `docs/contracts.md`, `docs/performance.md`, `docs/verification.md` and the
guide's legal-runs, settings and troubleshooting pages say so. The top note of the legal-runs
page and auto-submit (#387) stay as they are.

### 2026-12-03 · maintainer · No weapon sway and Prevent EHM count as allowed in runs
**Decision:** the two rows that do exactly what an allowed SourceAutoRecord command does
(`sar_disable_weapon_sway`, and `sar_prevent_ehm`, which the rules recommend) are allowed in runs
instead of waiting on the verifiers.
**Means:** `no_weapon_sway` and `prevent_ehm` are `allowed` in `core/feature_table.h`, so they no
longer set "fixes not verified"; `docs/verification.md` and the guide's settings and legal-runs
pages say so. `no_viewmodel_shadow` stays pending.

### 2026-12-03 · maintainer · The coop stats popup timing isn't a concern
**Decision:** how `hide_cm_popup` behaves in coop Challenge Mode doesn't matter for verification,
and coop timing is about to change anyway, so there is nothing to measure or match to SAR's
partner rule now.
**Means:** #597 closes as not planned; `docs/verification.md` drops it from the open questions.

### 2026-12-03 · maintainer · No in-game check on a Linux GPU
**Decision:** nobody will run the Linux fixes on a machine with a real GPU, so that check is no
longer owed. A Linux port is done once it installs, its values are noted in `docs/re/` and a
hidden Linux run (software Vulkan) shows it active.
**Means:** #215 closes without a depth map seen rendering on Linux; `docs/verification.md`'s Linux
section says the Linux rows rest on the Windows measurements and those hidden runs.

### 2026-12-03 · maintainer · HUD readouts show at most 2 decimals in Run mode
**Decision:** the speedrun rules allow position, angle and velocity HUDs at most 2 decimal places
(`sar_hud_precision` and `sar_hud_velocity_precision`, 0 to 2), so in Run mode the client's
readouts show no more than 2, whatever the saved layout asks for. Practice mode keeps up to 3.
**Means:** #596 adds `hud::shown_decimals` (`features/hud/hud_readouts.h`); the HUD editor's row
reads "Decimal places (up to 2 in runs)", and `docs/guide/hud.md` and `docs/verification.md` say so.

### 2026-12-03 · maintainer · The feature table's Run mode minimum is approved (contract)
**Decision:** the new `feature_info_t::m_run_minimum` field from #580 is an approved change to the
frozen `core/feature_table.h` contract: a rate row can name the lowest non-zero value Run mode
allows, and a value below it counts as off in Run mode.
**Means:** `docs/contracts.md` describes the field (it landed with #595); only `shadow_depth_fps`
uses it (30).

### 2026-12-03 · maintainer · Every feature is checked against the speedrun rules, with measurements
**Decision:** before the client goes to the verifiers, every row of the feature table gets a
verdict against the Portal 2 speedrun rules (rules.portal2.sr and what speedrun.com links), and
each verdict rests on something measured in the game (game time against wall time, tick counts,
what is drawn, demo contents), not on how the code is supposed to behave. The five notes the
verifiers wrote about p2boost's fixes are treated as claims to reproduce or disprove with numbers.
A performance fix that the checks would leave as practice only is taken out of the client
completely (its code, row, setting, tests and docs), with the reason kept under "Investigated and
rejected" in `docs/performance.md`; no performance fix stays as a practice-only row. A fix that
is legal only under some condition (a value range, certain maps) keeps working, and Run mode
enforces the condition. The demos' verification stamps must show what each row really does in
the run.
**Means:** #580 adds `docs/verification.md` (one row per feature: rule, risk, measurement,
result, status) and the repeatable `tests/game/timescale.ps1`. `frame_limiter` was found to run
game time ahead of wall time and is fixed; `shadow_depth_fps` is off in Run mode below 30
(`m_run_minimum` in `core/feature_table.h`); `vgui_shadow_skip` acts only in the co-op hub;
`shadow_cull` and `vgui_screen_fps` are removed. `docs/guide/legal-runs.md` and
`docs/performance.md` follow.

### 2026-12-03 · maintainer · The client's menus get sounds
**Decision:** the client's screens should no longer be silent. Pointing at, clicking, switching and
stepping things, going back, and screens coming and going make sounds, taken from Portal 2's own
stock UI sounds and played through the game's sound system at runtime, so nothing is added to the
game folder. Every screen sounds the same because the shared components make the sounds, hovers
are limited so a fast sweep doesn't rattle, and players can switch the sounds off and set their
volume in Settings > Audio (on by default).
**Means:** #584 adds `src/ui/ui_sounds.*` (a listener on the UI's RmlUi context, so every
clickable element sounds by its click action), `sdk::IEngineSound` and
`EngineBridge::play_ui_sound` in `src/engine/`, and `src/features/settings/menu_sounds.*` with the
**Menu sounds** and **Menu sound volume** rows on the Audio page. The picks per action are listed
in `docs/guide/settings.md` for the maintainer to adjust; `docs/re/menu_sounds.md` has the
engine notes. Linux confirms the sound slot in #591.

### 2026-12-03 · maintainer · The HUD editor draws only shown elements; the rest come from a picker
**Decision:** the HUD layout editor no longer puts hidden elements on screen, so a HUD with many
elements (mods may add a hundred) stays readable. Elements are brought in through an Add element
picker on the editor's bar, which lists every element by where it comes from (the client or each
mod), can be searched and has a switch per element; it must stay smooth with hundreds of entries
and cost nothing while closed. A remove action on the selected element hides it again. All of this
works on the layout being edited, each mode's separately, and is saved like any other edit.
**Means:** #585 drops the editor's Show hidden switch and the selected element's Visible switch
for the picker (`src/features/hud/hud_picker.*`, a scrolling window of rows) and a Remove button
(Delete). An element's frame fades in and out with it. `hud_element_t` gains `m_source`, which the
mod loader fills with the mod's name. `docs/guide/hud.md` describes the picker.

### 2026-12-02 · maintainer · Demos carry verification data in SourceAutoRecord's layout
**Decision:** every demo the client records carries what verifiers check in a SourceAutoRecord
demo: a file checksum, the client's identity and binary checksum, Run or Practice mode and the
run status, the settings at the start and each change, game file checksums and timer events. It
is written in SourceAutoRecord's own custom data framing, message types and checksum placement,
byte for byte where tools depend on them, so existing verifier tools (mdp and others) read our
demos. The code is our own; SourceAutoRecord is only the reference for the layout. Where the
layout would name SourceAutoRecord, the demo names P2SR Client instead. Players read the data on
the Demos screen; a dev command prints it.
**Means:** #583 adds `engine/demo_recorder_data.*` (the recorder's `RecordCustomData`, slot 14,
`docs/re/engine_events.md`) and `features/demos/demo_stamps.*`, `stamp_format.*` and
`stamp_summary.*`, the Demos screen's Verification block and `p2sr_demo_verify`. The client's
binary checksum sits in the field SourceAutoRecord uses for its own, so verifiers whitelist our
checksums the way they whitelist SAR builds. SourceAutoRecord's signed checksum needs its private
key and is not written. Linux follows in #587. `docs/guide/demos.md` and
`docs/guide/legal-runs.md` describe it.

### 2026-12-02 · maintainer · No frame time floor above 1000 fps, always on
**Decision:** the client removes the engine's 1 ms minimum frame time, the clamp that makes game
time and physics run faster than real time above 1000 fps, as SourceAutoRecord's frame time
uncap option does (a reference only). It is not a player choice: always on, no Settings row, and
allowed in runs, the same treatment as the portal gun fix.
**Means:** #579 adds the `frametime_uncap` row (`allowed`, on, unlisted) and
`src/fixes/fps/frametime_uncap.*`, which skips the floor in Host_AccumulateTime while a level runs
and keeps it during loads. The PR asks the maintainer to confirm `allowed`. Linux follows in
#581. `docs/guide/legal-runs.md` and `docs/re/frametime.md` describe it.

### 2026-12-02 · maintainer · Showcase in-game footage: scripted pointer, capture that doesn't throttle
**Decision:** everything in the showcase that lives in the game (the HUD and its editor, trigger
zones and editing them, the performance overlay) is real in-game footage, not ui_sandbox. That
needs a way to drag in the client's screens from a hidden game's script without OS input or
anyone's mouse, and the performance overlay must show the game's real frame rate, which the
per-frame capture had pulled down to its own pace.
**Means:** two test-mode-only commands (#574, docs/testing.md): `p2sr_test_pointer` drives the
UI's own scripted pointer through its normal input path with a drawn arrow (the arrow and the
key names moved from `tools/ui_sandbox` to `src/ui`, shared with `--timeline`), and
`p2sr_test_record` saves a frame only every 1/fps s of wall time, reading it back a few frames
later on a worker thread, so the game runs uncapped. Scripts also get `p2sr_wait_seconds`.

### 2026-12-02 · maintainer · Showcase footage shows the screens in real use
**Decision:** the showcase's second cut wants the client's screens recorded as they are used
(the HUD editor, the trigger editor, settings, the browsers) instead of stills with pans, and
the UI clips must play smoothly: one continuous run per clip, so sample data, graphs and tweens
don't restart between frames as the first cut's one-run-per-frame clips did. Gameplay of the
features in use is recorded in a hidden game and sped up in the edit.
**Means:** `ui_sandbox --record <folder> --frames N --fps F` renders a clip in one run on a fixed
step per frame (the UI's clock too, `set_ui_clock` in `ui_backend.h`), and `--timeline <file>`
plays scripted pointer, wheel and key input through the UI's own input path, with a drawn
cursor (`tools/ui_sandbox/timeline.h`). The showcase repo keeps the timelines and scripts.

### 2026-12-02 · maintainer · An option to keep running at full speed while unfocused
**Decision:** like SourceAutoRecord's option of the same purpose, the client can stop the game
from yielding the CPU while its window isn't focused. Players switch it in the menus, and the
project's own background game runs use it so they aren't slowed down.
**Means:** #563 adds the `no_focus_sleep` row ("Don't sleep when unfocused", *Settings > Client >
Fixes*): saved, off by default, `allowed`. `scripts/lib/game_process.ps1` starts every background
game with the new `-p2sr_no_focus_sleep` launch switch, which turns the row on in that run's own
data folder. Linux follows in #565. `docs/guide/settings.md`, `legal-runs.md`, `docs/testing.md`
and `docs/re/fixes.md` describe it.

### 2026-12-02 · maintainer · Demos can't change the player's setup as they play
**Decision:** commands a demo carries are blocked during playback, the way SourceAutoRecord's demo
blacklist works (a reference only, never copied). It is on by default with a default list aimed at
what changes the player's setup or session: configs, binds, aliases, settings such as sensitivity,
field of view and volume, connecting, quitting, the console and cheats. The default list must never
block the `+`/`-` input commands a demo carries, nor anything playback needs, and the commands coop
timing relies on always run. Players pick off, the list or all commands in the Demos settings and
edit the list there, never through the console. It only affects playback, so it is allowed in run
mode.
**Means:** #548 adds `src/features/demos/demo_commands.*`, extends the demo command read patched by
#545 (`src/engine/demo_player.*`) into one filter, the two rows in *Settings > Client > Demos*, the
RE note "Blocking a demo's commands" in `docs/re/demo_playback.md` and a section in
`docs/guide/demos.md`.

### 2026-12-02 · maintainer · Heavy entities are always sent when hosting coop as blue
**Decision:** sending heavy entities all the time is not a player choice after all. It is always
on, but takes effect only in coop and only when the local player is blue (Atlas); in single player
and as orange it does nothing. Being a fix with no option, it is allowed in runs, like the portal
gun fix. This replaces the earlier wording that made it a pending, off-by-default Settings row.
**Means:** #547's `send_heavy_entities` row is allowed and on, with no Settings row (#310), and
works only while this game hosts coop (the host always plays Atlas). `docs/guide/settings.md`,
`legal-runs.md` and `docs/re/server_fixes.md` say so.

### 2026-12-02 · maintainer · SourceAutoRecord's server fixes come to the client
**Decision:** the client gets its own versions of three of SAR's server fixes: always sending
heavy entities to a coop partner, keeping a partner connected through a failed Steam logon check,
and control over entity slot serials. Keeping slots off the EHM serial is acceptable in runs, but
setting a serial to cause EHM on purpose is a practice tool only. The Steam logon fix is switched
on by default.
**Means:** #547 adds `send_heavy_entities` (changed later the same day, see above) and
`prevent_ehm` (pending approval, off, rows under *Settings > Client > Fixes*), `keep_steam_logon` (allowed, on, no row as it only corrects the
game, #310) and `custom_ehm` (practice only, the **Set slot serial** key). Linux follows in #556.
docs/guide (settings, practice, binds, legal-runs) and docs/re/server_fixes.md were updated.

### 2026-12-02 · maintainer · The portal gun's view model options come over from SourceAutoRecord
**Decision:** the client gets SourceAutoRecord's three view model options, written anew: no
weapon sway, no shadows on the portal gun, and the fix for the portal gun disappearing. The first
two are player choices: Settings rows, off by default, not yet approved for runs. The third is not
a choice: it is always on, has no row, and is allowed in runs, since all it does is put back the
gun the stock game should have had.
**Means:** #546 adds `no_weapon_sway` and `no_viewmodel_shadow` (`pending_approval`, a new
*Portal gun* section under *Settings > Client*) and `fix_viewmodel` (`allowed`, on, unlisted).
Linux follows in #552. `docs/guide/settings.md`, `legal-runs.md` and `troubleshooting.md` describe
them; `docs/re/viewmodel.md` has the notes.

### 2026-12-02 · maintainer · Game options rows for portal visibility and save screenshots (#549)
**Decision:** two more game cvars get Video page rows: `r_portal_use_pvs_optimization` and
`save_screenshot`. The client's own default for both is off (the stock game turns them on), and the
client keeps them across restarts like the frame cap and field of view.
**Means:** the rows are "Portal visibility optimization" and "Screenshots with saves", both
toggles in the Quality section. Unlike the other kept options, the client owns the value: it sets
it (off when nothing is saved) on the first frame and at every level start, so a load or a config
can't turn it back on, and the live value is never read back at exit. `docs/guide/settings.md`
lists the rows.

### 2026-12-02 · maintainer · Single-player demos start aligned to their tick pairs
**Decision:** single-player demos must play back smoothly. The client always fixes how a demo's
start lines up with the game's `sv_alternateticks` tick pairs, the way SourceAutoRecord's
`sar_demo_remove_broken` does it (used as a reference only, never copied). The fix touches only
demo playback, never live play, and leaves coop demos alone. `sv_alternateticks` always goes back
to its earlier value when playback ends or stops. The demo's own commands are held while the fix
runs, and the timer, the CM demo HUD, the playback bar and test captures treat the demo as started
only once the fix is done.
**Means:** #545 adds the fix (`src/features/demos/demo_start.*`, `src/engine/demo_player.*`), the
RE note "Starting a demo aligned" in `docs/re/demo_playback.md`, and a line in
`docs/guide/demos.md`. The Linux signatures are #553.

### 2026-12-02 · maintainer · The showcase video lives in its own private repo
**Decision:** the client gets a showcase video: real gameplay mixed with motion graphics, cut to
a song the maintainer picked. Its project files never go into this repo, but they are versioned:
they live in the private repo `aIIison/client-showcase`, with the edit as code (Remotion), media in
Git LFS and every finished cut tagged. Gameplay is rendered from demos in a hidden game, as for
tests; the client's screens come from `ui_sandbox`.
**Means:** nothing in this repo changes for it. Footage tools that need the client stay in the
showcase repo unless a dev-only capture helper is worth adding here through its own PR.

### 2026-12-02 · maintainer · Swapping the coop host is a real, legal host swap
**Decision:** two coop players on the client can swap who hosts, but only as a real swap: the
result must be the same as if the other player had started from the stock main menu and invited
the first. The new host really runs the listen server, owns the session and plays Atlas. Swapping
robots or teams, or making the game merely look as if the other player hosts, is not wanted,
because who hosts matters for runs. Both players have to agree, and the run that was going ends.
**Means:** [#431](https://github.com/aIIison/client/issues/431): `coop::HostSwap` drives only the
game's own leave, create, invite and join steps; the pause menu offers Swap host only when both
players run a client with coop protocol 2. docs/re/coop.md (Coop host swap) and docs/guide/coop.md
describe it.

### 2026-12-02 · maintainer · Each event takes up to 64 listeners (contract #539 approved)
**Decision:** the frame event had filled its 32 listener slots, so one more listener silently
left another out (the game test runner, in #530's first version). The maintainer approved
doubling the table instead of making each new feature squeeze into an existing listener.
**Means:** [#539](https://github.com/aIIison/client/issues/539): `Events::max_listeners` in
`core/events.h` is 64. Dispatch walks only the slots in use, so nothing changes per frame;
the fixed table grows by a few KB. docs/contracts.md says so.

### 2026-12-02 · maintainer · A challenge mode demo shows the CM timer like a live run
**Decision:** watching a challenge mode demo should show the challenge mode HUD as it looked
during the run: the time, the splits as the demo reaches them, and the chosen comparison with its
deltas. It follows the demo's own ticks, so pausing, the speed, seeking and rewinding keep it
right; a rewind takes the splits back to the new point. Nothing from a watched demo is ever saved
as an attempt, a PB or a gold.
**Means:** [#530](https://github.com/aIIison/client/issues/530): `features/demos/watched_run.*`
reads a played demo's run (the final time from the demo index for the player's own demos, else
the demo's length; the splits replayed through the chamber's split triggers like a board run's)
on its own thread. The timer gets `watch`, `set_watched_run` and `stop_watching`: a watched run
follows the game's tick during playback, never stores, never sends timer events and never counts.
During a watched demo the HUD uses its challenge mode layout. `Client::play_demo` starts the
watch, since the engine has no getter for the played file. The guide's demos page says what the
player sees.

### 2026-12-02 · maintainer · A performance overlay that scales from one number to full stats
**Decision:** the HUD offers a performance overlay that the player can keep as small as a frame
rate counter or open up to frame time statistics with graphs, every part of it chosen in its
options. It starts switched off, and while off it costs nothing.
**Means:** [#502](https://github.com/aIIison/client/issues/502): a `performance` element
(`screens/hud/performance.rml`, on the readouts' `readout.rcss`), hidden in every layout by
default, showing the FPS (on), frame time, 1% low and min / max, and a frame time graph and an
FPS graph with their length (2 to 10 s) and tops as options, plus the title, labels and layout.
`features/hud/hud_performance.h` keeps the frame times in fixed rings (no allocation per frame),
works the numbers out four times a second and formats only those shown that read differently;
the graphs come from a new `<graph>` element (`ui/elements/graph_element.h`) in the theme's colours whose
geometry is built again only when its points change, at most 30 times a second while shown. The
player guide's HUD page lists it.

### 2026-12-02 · maintainer · Every screen event runs on the game thread
**Decision:** screens' events (clicks, keys, typing) reach game state, so they belong on the game
thread, as the UI contract already says. The fix is one shared hand-off in the UI layer for every
screen, not a hand-off per screen: the UI backend queues each event where RmlUi raises it, and the
game thread runs the queue once a frame. Events therefore run one frame after the input.
**Means:** [#504](https://github.com/aIIison/client/issues/504): `UiBackend::raise_event` and
`run_events` over a fixed lock-free ring (`core/spsc_ring.h`, which the UI's input ring now uses
too); the client runs the queue as its first frame listener and `ui_sandbox` in its loop. A
destroyed model's queued events are dropped, and a text field's model shows no value older than
what was typed until its change has run. The Modpacks page's own hand-off from #488
(`modpacks/page_requests.h`) is gone. `ui/ui.h` and `docs/contracts.md` are unchanged.

### 2026-12-02 · maintainer · The HUD gets SAR's basic readouts, each one fully customizable
**Decision:** the HUD offers the plain readouts runners know from SourceAutoRecord (the player's
position, view angles and velocity) as client elements of their own, and the player can tune every
part of each one. They start switched off, so the default HUD looks the same as before.
**Means:** [#501](https://github.com/aIIison/client/issues/501): `position`, `angles` and
`velocity` elements (`screens/hud/position.rml`, `angles.rml`, `velocity.rml`, sharing
`readout.rcss`), hidden in every layout by default. Each has its axes, decimal places (0 to 3),
a title, axis labels and a column or one-line layout as options; the numbers come from
`features/hud/hud_readouts.h`, which formats an axis only while its element shows and only when
the value reads differently at the shown precision. The player guide's HUD page lists them.

### 2026-12-02 · maintainer · Modpacks may never change collision
**Decision:** a collision file (`.phy`) changes a model's physics shape and so gameplay, so no
modpack may carry one. A modpack that holds a `.phy` anywhere in it, loose in its folder or inside
one of its VPKs, is refused whole: never mounted, in a run or in practice. The Modpacks page shows
it as refused with the reason and the file found.
**Means:** [#517](https://github.com/aIIison/client/issues/517): `scan` refuses such a pack and a
mounted one that gains a `.phy` comes out at the next apply; the collision reload kind, its
counter and its page text are gone, `.phy` is no longer a model file the client packs, and the
guide's modpacks section and `docs/re/modpacks.md` say so.

### 2026-12-02 · maintainer · The first start brings the player's own data from the boards
**Decision:** a player who already has board times shouldn't find an empty client. Once the game
reports the Steam ID, the client reads, once and in the background, everything the boards know of
that player that the client can use: the PB of every challenge mode chamber, each chamber's PB
history, and golds from the segments of their board runs. Nothing is made up and nothing is ever
sent to the boards. Imported rows stay marked as coming from the boards, a faster local run still
wins, the reads are spaced out and can be stopped, a small toast reports progress, and Settings
has a button to import again. Nothing runs per frame while no import does.
**Means:** [#523](https://github.com/aIIison/client/issues/523): `features/boards/board_import.*`
(one request at a time, 250 ms apart, written in one store write when every answer is in, so a
failed or cancelled import changes nothing); store schema 3 adds a `source` column to `pb_history`
and `golds` and a `board_pbs` table, and `Store::import_board` is appended to `data/store.h` (append
only; the maintainer approved this contract change on the PR, 2026-12-02).
The hidden `leaderboards.imported` setting remembers whose data came in. Settings headings take a
button through one call (`SettingsScreen::set_heading_button`), which HUD's "Edit layout" now uses
too. `ui_sandbox --cm imported` shows the browser filled only by an import. docs/contracts.md and
the guide's challenge mode, settings and timer pages say so.

### 2026-12-02 · maintainer · A modpack change applied in a map restarts the level
**Decision:** some modpack changes only fully show once the map loads again, so whenever a change
applies while a map is loaded (Reload, the folder watch, switching a modpack on or off), the client
restarts the level itself, once per change. A challenge mode chamber restarts through the Restart
key's path, so a run's attempt ends as a reset; other maps use the restart the game itself offers.
Nothing restarts in the menu.
**Means:** [#503](https://github.com/aIIison/client/issues/503): `modpacks/level_reload.h` picks
the restart per mode (the Restart key in a chamber, `restart_level` in single player,
`mp_restart_level` for a coop host, none for a coop guest), the Modpacks page's "What Reload does"
and the guide's modpacks section say so, and `tests/game/modpacks.ps1` checks the restart.

### 2026-12-02 · maintainer · The UI styles any HUD element (contract #512 approved)
**Decision:** the maintainer approved adding `set_hud_element_style` to `ui/ui.h`, appended next to
the anchor call. The UI scales an element about its anchor point, multiplies its opacity into the
element's own show and hide fade, and switches its panel off through a class on the document's
body that the theme reads; every change tweens in 0.12 s. The HUD registry applies the size,
opacity and background options through it for every element, the fullgame timer's and mods'
included, and the client's documents stop binding those three themselves. The mod API stays as it is.
**Means:** [#512](https://github.com/aIIison/client/issues/512): `Ui::set_hud_element_style`
(docs/contracts.md), `UiBackend::style_hud`, the `.hud-bare` rules in `theme/components.rcss`;
`HudRegistry::style` calls it, `hud_element_size` reports the scaled size so the editor's frames no
longer scale it themselves, and `screens/hud/*.rml` keep only their own options. The player
guide's HUD page no longer says the fullgame timer and mods' elements lack the options.

### 2026-12-02 · maintainer · The desktop icon gets a background; the menu logo doesn't change
**Decision:** the client's desktop icon must read on light desktops too, so it gets a background,
while the logo shown in the client's own menus stays as it is.
**Means:** the desktop and taskbar icons (`res/p2sr.ico`, `res/p2sr.png` for the Linux menu entry,
the game window's icon in `src/os/app_icon.h`) are the mark on a rounded dark tile, built by
`scripts/make_icons.py` from the bare mark (`res/p2sr_mark.png`). The menus keep
`src/ui/theme/icons/p2sr.tga`.

### 2026-12-02 · maintainer · The boards know the player from the main menu on
**Decision:** the client reads the player's Steam ID from the Steam API when the game starts,
instead of waiting for the first map, so the boards' profile is set in the main menu. The local
player's info stays the fallback, and a missing Steam API never crashes the game.
**Means:** [#495](https://github.com/aIIison/client/issues/495): `src/engine/steam_user.*` calls
steam_api's flat exports `SteamAPI_SteamUser_v021` and `SteamAPI_ISteamUser_GetSteamID` (the
shipped `steam_api.dll` has no plain `SteamUser` export; the flat getter also sidesteps the
compilers' different `CSteamID` return conventions). `docs/re/steam_user.md` has the evidence.

### 2026-12-02 · maintainer · Every HUD element is customizable in the HUD editor
**Decision:** the HUD editor sets more than where an element sits and whether it shows. Every
element has a size, an opacity and a background switch, and each element declares a short list of
its own options (switches, choices and numbers) that the editor shows for the selected element. The
options are saved with each layout. The coming position, angles, velocity and performance elements
use the same mechanism, and the public mod API stays as it is for now.
**Means:** [#500](https://github.com/aIIison/client/issues/500): `features/hud/hud_options.h` holds
the option table and the setting format (a layout's setting keeps its placement and then only the
options that differ from their defaults); the timer, status chips, inputs, speed and attempt
elements declare their options; the editor's options panel edits them. A mod's element (and the
fullgame timer) get the common options once the UI can style a document it doesn't own, proposed
as contract [#512](https://github.com/aIIison/client/issues/512). The player guide's HUD page lists
the options.

### 2026-12-02 · maintainer (review of #513) · Render scale and Intensity aren't approved for runs
**Decision:** verifiers haven't approved Render scale or Intensity, and Render scale only works
because the client lifts `mat_viewportscale`'s cheat flag. Render scale below 100% and Intensity
other than 1.0 therefore count like the performance fixes: the badge reads "fixes not verified"
while either is on, and times still count. At 100% and 1.0 they leave the badge alone.
Brightness is the game's own setting and stays legal.
**Means:** [#497](https://github.com/aIIison/client/issues/497): `display_unverified( )` in
`platform/display_adjustments.h`; the run badge reads it every frame with `sv_cheats`
(`run_mode::RunMode::set_display_source`), and `make_badge`/`setup_run_status` take it. The two
rows' descriptions, docs/guide/settings.md, legal-runs.md and troubleshooting.md say so.

### 2026-12-02 · maintainer · p2boost's display adjustments come to the client
**Decision:** the client takes over p2boost's display adjustments so the game's own brightness
works under the `-vulkan` renderer. The monitor gamma pass runs only in a window, bordered or
borderless: in exclusive fullscreen the game's own gamma ramp already reaches the screen, and a
second pass would double it. `mat_viewportscale` gets a Video row, Render scale, shown as a
percentage, and the picture is always stretched back to fill its slot; players get no switch for
that stretch. `r_intensity`, p2boost's brightness multiplier, gets a row beside Brightness.
**Means:** [#497](https://github.com/aIIison/client/issues/497): `platform/display_adjustments.*`
(the passes run from the render hook's Present; SetViewport is hooked there too), the shader in
`ui/shaders/monitor_gamma.hlsl`, and the Video rows Render scale, Brightness and Intensity
(`features/game_options/`), both new values kept across restarts. The Render scale row needs
`mat_viewportscale` without its cheat flag, which the client removes while it runs; it only
changes how the picture is drawn. `mat_viewportupscale` is no longer read. The Intensity row
starts at 0.2, not 0, so the screen can't be made fully black. docs/re/display_adjustments.md;
the Linux viewport patch is #510, handing the hooks to the fixes is #511.

### 2026-12-02 · maintainer · Switching a modpack off never crashes the game
**Decision:** taking a loaded modpack out (its switch on the Modpacks page) must leave the game
running, in a map and in the menu, with the stock files back. Where it can't be done safely at
that moment, it waits until it can.
**Means:** [#488](https://github.com/aIIison/client/issues/488): the page's clicks run on the
game thread (`modpacks/page_requests.h`), a change never applies while a load runs
(`apply_wait`), and `tests/game/modpacks.cfg` switches the modpack off in a running map.
`docs/re/modpacks.md`, "Switching a modpack off", says what was found.

### 2026-12-02 · maintainer · The stock cheated-run popup never shows
**Decision:** the game's own dialog for a challenge mode run finished with cheats on must not
appear; the client's run-finished panel already tells the player that cheats were on.
**Means:** [#489](https://github.com/aIIison/client/issues/489): `hide_cm_popup` also drops the
client's `ChallengeModeCheatSession` handler (docs/re/frontend.md, "The cheated-run popup").

### 2026-12-02 · maintainer · The client starts from its own shortcut, not Portal 2's launch option
**Decision:** installing the client leaves Portal 2's Steam entry as it is. The installer adds a
shortcut that starts the client directly (desktop and Start menu on Windows, an applications menu
entry on Linux), and the guides explain how players can add the client to Steam as a non-Steam
game if they want it there. Players are never asked to add `-vulkan`: the client already picks the
Vulkan renderer when it starts the game. Safe mode gets its own shortcut instead of a launch
option switch, and uninstalling removes the shortcuts with the client.
**Means:** [#494](https://github.com/aIIison/client/issues/494): `scripts/install.ps1` writes the
Windows shortcuts (P2SR Client, P2SR Client (safe mode), Uninstall P2SR Client) and
`Uninstall.cmd`; the new `scripts/install.sh` installs the Linux package and writes
`p2sr-client.desktop` and `p2sr-client-safe.desktop`. The Linux boot step now finds the game
through Steam when its arguments are only switches, as Windows already did, and unit tests check
that both direct starts add `-vulkan`. README, CONTRIBUTING, `docs/plan.md`, `docs/releasing.md`,
the player guide and the release notes no longer mention a launch option.

### 2026-12-02 · maintainer · The pause menu restarts the whole run in fullgame and chapter runs
**Decision:** out of challenge mode, in a fullgame or chapter run, the pause menu offers Restart run
in place of Restart chamber, and it starts the entire run again.
**Means:** the pause menu's Restart follows the restart key's plan (#400): "Restart run" for a
fullgame or chapter run, "Restart chamber" in a challenge mode chamber, and where the key can't act
the entry is off and says why.

### 2026-12-02 · maintainer · The pause menu's chamber selector gets the CM browser's sidebar
**Decision:** Select chamber in the pause menu shows, next to its chamber list, the same panel the
challenge mode browser shows for the highlighted chamber: its numbers, attempts, PB history,
board and toggles. Both screens use one shared implementation of that panel, never a copy.
**Means:** [#491](https://github.com/aIIison/client/issues/491): the panel's model is
`cm::ChamberPanel` (`features/challenge_mode/chamber_panel.h`) and its markup the `p2sr-chamber-panel`
template with its style sheet (`ui/screens/challenge_mode/chamber_panel.rml` and `.rcss`);
`CmScreen` and `PauseScreen` each bind one into their own model and keep only their own buttons.

### 2026-12-02 · maintainer · The stock challenge mode timer gets a setting, off by default
**Decision:** the game's own challenge mode timer (the Portals and Time panel) gets a setting to
show it in game, and it is hidden unless the player turns it on.
**Means:** issue #492 adds the setting and hides the stock panel by default; the client's own
timer stays the one players see.

### 2026-12-02 · maintainer · No restart key hint on the attempt widget
**Decision:** the attempt widget no longer shows a key hint for the instant restart; it gave no
useful information.
**Means:** the hint and the divider above it are removed from the attempt HUD element and from the
theme gallery's copy of it.

### 2026-12-02 · maintainer · The demo viewer's Space key cap was unreadable
**Decision:** the Pause button's Space key cap in the demo viewer must be readable.
**Means:** small primary buttons (the demo viewer's Play/Pause, the trigger editor's Save and test)
get the accent fill that their dark key cap and text were made for.

### 2026-12-02 · maintainer · Performance fixes and Newer DXVK stay on by default
**Decision:** the performance fixes and Newer DXVK remain on by default, even though, until
verifiers approve them, a stock setup's run badge reads "Run · fixes not verified" instead of
"Run · legal".
**Means:** no default changes. A player who wants a "Run · legal" badge today turns off All
performance fixes and Newer DXVK (from the next start) with no modpack loaded; the player guide's
legal-runs page already says so.

### 2026-12-02 · maintainer · IDA evidence accepted for PortalRex's reverse engineering
**Decision:** reverse engineering done with IDA (including idalib) by contributor PortalRex is
accepted in place of REA. Their PRs merge on the usual terms: passing Windows and Linux CI, no
conflicts, and a `docs/re` note that says what was read and how each value was found.
**Means:** the REA-only rule in AGENTS.md ("Reverse engineering: use REA") still applies to
every other contributor and agent; this is an exception for PortalRex's notes, which cite IDA
instead of REA evidence ids. Applied to PRs #469, #473–#480 and #483–#485.

### 2026-12-02 · maintainer · Modpacks mark a run only while one is loaded
**Decision:** modpacks affect the run badge only while at least one modpack is actually mounted,
and then with a reason of their own rather than the performance fixes' wording. The verifier
status of the performance fixes and Newer DXVK stays as it is; which of them keep a stock setup
from reading legal is reported, not changed.
**Means:** [#464](https://github.com/aIIison/client/issues/464): `run_mode` has a `modpacks`
reason ("Modpack loaded: not verified", badge "Run · modpacks not verified") fed by
`Modpacks::mounted( )`, and `Client::run_status( )` counts the `modpacks` row only while one is
mounted. The row itself stays `pending_approval` in `core/feature_table.h`. This replaces the
last sentence of the 2026-12-01 "Modpacks load in runs too" entry. `docs/guide/legal-runs.md`,
`mods.md`, `troubleshooting.md` and `docs/re/modpacks.md` say so.

### 2026-12-02 · maintainer · The client says when a newer release is out
**Decision:** the update check runs on the network worker the client already has, with the
client's existing HTTP code, at most once a day, and sends nothing about the player beyond a
generic `P2SR-Client/<version>` User-Agent. It only tells (a quiet toast and a line with a link
in Settings > About); it never downloads or installs. While the repository is private the
releases address answers 404: that stays quiet (no toast, no repeated errors) and the About line
says the releases couldn't be reached. The address is one constant so it can move to a public
endpoint later. Development builds never nag, and players can switch the check off in Settings.
**Means:** [#385](https://github.com/aIIison/client/issues/385): `features/update_check/`; the
leaderboard's worker runs other features' network tasks (`Leaderboard::run_task`);
docs/releasing.md, "How players hear about a release", describes it.

### 2026-12-02 · maintainer · A player guide in docs/guide
**Decision:** testers and players get a guide written for them, not for developers: install and
uninstall, every screen, every Settings section, Run and Practice mode, what counts as a legal run,
coop, fullgame, mods and troubleshooting. It never tells a player to type a command except
`p2sr_status` for a bug report. Control names come from the UI's own text, not from memory, and
its pictures come from `ui_sandbox`, never from a player's screen.
**Means:** [#386](https://github.com/aIIison/client/issues/386): `docs/guide/` (an index and one
page per topic), its pictures in `docs/images/guide-*.png`, and the README links it. When a screen,
a Settings row or a bind is renamed or added, the guide page that names it changes in the same PR.

### 2026-12-01 · maintainer · What a wall hides is drawn dimmed and dashed
**Decision:** the in-world overlay (zones, ghost, practice markers, debug drawing) has to tell
apart what is in view from what lies behind walls, and has to look as finished as the menus.
The hidden part is drawn dimmed with dashed edges; the depth must come from the existing
`-vulkan` (DXVK) D3D9 path, with no new renderer path, and the overlay keeps its old
always-on-top look, with the reason in `p2sr_status`, wherever the depth can't be used.
**Means:** [#408](https://github.com/aIIison/client/issues/408): the overlay is drawn against
the scene's depth just before the view model (docs/re/world_overlay.md, `engine/world/scene_depth.h`);
docs/style.md, World overlay, gives the look. Linux follows in #446.

### 2026-12-01 · maintainer · Coop runs reset progress from the lobby, the game's own way
**Decision:** a coop campaign run's lobby gets a Reset progress step, so the full progress reset
the rules ask for before every online coop run needs no console. It runs the game's own commands,
and the client writes nothing of the progress itself. A run can still start without it, with a
notice. Because it wipes everyone's coop progress for good, the first press only asks: a
confirm panel says it resets everyone in the game, the partner included, and can't be undone,
and only its button runs it (review on #445).
**Means:** [#399](https://github.com/aIIison/client/issues/399), docs/re/coop.md "Coop progress
reset (#399)". The commands are `mp_mark_all_maps_incomplete` and `mp_lock_all_taunts` (the
rules' names carry a `coop_` the game doesn't have); they only act on a running coop server and
reset every player in it, so the host resets both: with the partner in the lobby, the run's first
map loads for both, the commands run, a partner on the client confirms over the coop link, then
the menu comes back (the match session keeps the progress it was created with), the lobby hosts
the run again and invites the partner again. Alone it resets in a splitscreen game of its own. A
stock partner is reset by the host's game too, but can't confirm it, and the lobby says so. The
player's own progress isn't restored afterwards. In-game tests of it reset the coop progress of
the account the game runs on, so they are run only on an account that may lose it.

### 2026-12-01 · maintainer · Practice shows the map's triggers too
**Decision:** in Practice mode the trigger view is to show every trigger a run depends on: our
split zones and also the map's own trigger entities that entity-input rules hang on, drawn from
the entity's collision box. Showing all of a map's `trigger_*` entities is an extra that the
player switches on. It uses the world overlay's look from #411.
**Means:** [#429](https://github.com/aIIison/client/issues/429): the engine bridge reads the
server's entities at level start (`engine/world/map_entities.h`, `docs/re/map_triggers.md`), the
trigger view draws the tied ones in the accent blue with the rule's name, and *Settings →
Triggers → Show every map trigger* adds the others in grey. `docs/triggers.md` and the World
overlay colours in `docs/style.md` say so. Linux draws zones only until #442.

### 2026-12-01 · maintainer · The HUD works for the coop guest
**Decision:** playing coop as orange, the player who doesn't host, the HUD was dead. Every HUD
element has to work for the guest as it does for the host: the timer, splits, speed, inputs and
comparisons. Whatever the guest's game lacks because the server runs on the host has to come
from the guest's own client or from the coop link.
**Means:** [#428](https://github.com/aIIison/client/issues/428): the engine bridge filled
`game_state_t`'s players only from the server's player entities, so a guest's own player was
always unknown (speed 0, no inputs, no zone or jump splits). On a guest it now reads them from
the client: the local player's networked position, velocity and flags, its view angles, and its
buttons from the client's own `+`/`-` button commands; the partner's networked position too
(docs/re/coop.md, "A guest's own player"). The guest's timer events were already its own
(#103), and comparisons are local. Splitscreen keeps the server's players; the one HUD there
follows the first player, and a HUD per screen half is a separate question.

### 2026-12-01 · maintainer · Every gameplay key is a game bind on one Binds page
**Decision:** Each gameplay action, the client's included, is a console command, and its key is
the game's own bind of that command. One Binds page sets, clears and reads those binds; no
other page holds a gameplay key. The client's own listener for gameplay keys goes wherever a
game bind replaces it. Keys used inside the client's screens (menu navigation, Enter, Escape,
the arrows, a screen's own shortcuts) stay as they are.
**Means:** [#424](https://github.com/aIIison/client/issues/424): the game options pages gain
Binds, which takes every key row from Controls (now the mouse only) plus Restart
(`p2sr_restart`), the practice tools (`p2sr_practice <action>`, a new command) and the trigger
editor (`p2sr_trigger edit` and `zone`). `features/hotkeys/` and UiBackend's key listener are
removed, and with them the `restart_key`, practice, trigger and `console_key` key settings and
`p2sr_hotkey`. A key a player had in one of those settings (or its default: R for Restart, F7
and F8 for the trigger editor) becomes the matching game bind once, at the first level start, replacing
the key's game bind as the old listener overrode it in a map (`game_options/old_keys.h`); Settings never lists a
client key setting. Mods' own key settings stay in their mod's section, since the mod API is
append-only.

### 2026-12-01 · maintainer · Settings hold player choices only; options the game forgets are kept
**Decision:** Settings is for choices a player makes. Rows that only hold what the client
remembers for itself, or that no player would change, leave the list, and each one gets a
fixed behaviour. The frame cap the client offers and sets is 30 to 999, both included, and it
survives a game restart the way the fields of view do. Every game option the client changes is
either kept across restarts or session-only on purpose, with the list written down. Newer DXVK
starts switched on.
**Means:** [#424](https://github.com/aIIison/client/issues/424): the main menu's last chamber,
the Practice screen's last map, the Steam ID the boards follow and the boards' address move to
hidden settings (`menu.last_chamber`, `practice.last_map`, `leaderboards.steam_id`,
`leaderboards.base_url`); the client still keeps and uses them. The Video page's FPS cap row
runs from 30 to 999, and `game_options/remembered_cvar.h` keeps `fps_max` beside `cl_fov` and
`cl_viewmodelfov` (`game_options.fps_max`, written when the page sets it, at every level start and at
shutdown, set again on the first frame); load_uncap's 0 during a load is never kept. The `newer_dxvk` row
defaults to on (the maintainer's own issue stands in for the contract issue a default change
needs), so a run that loads it is `pending_approval` until verifiers approve the build; the
Linux side still waits on #389. The audit of every option is in the PR.

### 2026-12-01 · maintainer · Board runs read demo positions as the feet
**Decision:** the run path and the split replay made from a board run's demo took the demo's
position for an eye and lowered it by 64 units, like the ghost did. They now use it as read.
**Means:** [#435](https://github.com/aIIison/client/issues/435): `boards/board_runs.cpp` keeps
the position, `demo_position_t` names it `m_origin`, and the `demos` comments and
`docs/triggers.md` say it is the feet. Board-run splits replayed from demos can move, since zones
are now judged at the true height; the compared path sits on the floor.

### 2026-12-01 · maintainer · Rewinding keeps the playback bar; Watch demo has to really work
**Decision:** in the demo viewer, going back in a demo must not take the progress bar away: it
stays up and shows where the demo now is, without popping. The run-finished panel's Watch demo
still did nothing after #350/#359, and its real cause had to be found in the game and fixed.
**Means:** [#426](https://github.com/aIIison/client/issues/426). A hidden run showed both causes
(`docs/re/demo_playback.md`, "Seeking back" and "Playing a demo over a challenge mode map"):
- a seek back makes the game stop the demo, load its map again and skip to the tick. The
  controls took that for a new demo and lost its length, so the seek bar went away and the
  position started from 0. They now stay up through it, keep the demo's length and title, and
  show the target position at once; the game's tick during playback is the demo's own, so the
  position stays right. The seek bar shows and hides with `.swap` instead of `data-if`.
- Watch demo ran `playdemo` over the paused chamber. The demo started and was stopped in the same
  moment, as the game closed the chamber's session and shut its server down after it. Watch
  demo now leaves the map like Next chamber and Back, and plays the demo from the menu, the way
  the browser's watch flow does; the finished demo is kept through the level's end for that.
`tests/game/cm_finish.ps1` checks both.

### 2026-12-01 · maintainer · Ghosts stand on the floor
**Decision:** ghosts were drawn about 64 units into the ground and have to stand on the floor,
for ghosts from the player's own runs and from board demos alike, crouched or not.
**Means:** [#430](https://github.com/aIIison/client/issues/430): a Portal 2 demo's recorded view
origin is the player's origin (the feet), not the eye, standing or ducked, as a hidden run
showed (the demo's height equals the player's origin height on the floor, and does not change
when ducking). The ghost took it for an eye and subtracted 64. Board-demo ghost samples now keep
the position as read; local samples were already right (they record the origin). The same
mistaken offset was also in `boards/board_runs.cpp` (the run path and split replay) and the
`demos` doc comments; [#435](https://github.com/aIIison/client/issues/435) fixed that follow-up.

### 2026-12-01 · maintainer · Find why the frame rate halves while playing
**Decision:** with `fps_max 999` the maintainer sees the frame rate drop to about half while the
game takes input (playing) and come straight back when it is paused or the console is open. The
cause is to be found by switching features one at a time, fixed where it lives, and named.
The maintainer then marked the issue critical, to be fixed ahead of other work.
**Means:** [#427](https://github.com/aIIison/client/issues/427). A hidden test game never has
input focus, so it couldn't be reproduced there; the maintainer has exact steps on the issue to
narrow it down further. The first fix takes away the client's share of the in-game path: while
no client screen is open, the pointer moves a captured cursor sends every frame are no longer
queued for the UI (which hit-tested the HUD with each one); the UI keeps only the last
position and applies it once when a screen opens (`ui/ui_backend`).

### 2026-12-01 · maintainer · Changing chamber from the pause menu keeps the session
**Decision:** the pause menu gets a way to pick another chamber that moves the player there
inside the session they are already in. Coop partners can then switch chambers together without
a new invite: only the host chooses, the guest sees that the choice is the host's, and both end
up in the new chamber. In single player the chamber loads in whatever mode the player is in.
**Means:** [#425](https://github.com/aIIison/client/issues/425): the pause menu's "Select
chamber" entry swaps its entries for a chamber list built with the CM browser's rows
(`cm::build_rows`), limited to the session's kind of chamber (coop courses in coop, single
player chapters otherwise). Loading resumes the game and goes through `Client::start_map` in
the current mode: in coop that is the host's `changelevel`, which keeps the partner and starts
no match session. For a guest and during demo playback the entry is greyed out with the reason
as its subtitle. `tests/game/pause_select_chamber.cfg` checks it in splitscreen coop.

### 2026-12-01 · maintainer · Modpacks load in runs too
**Decision:** modpacks are no longer limited to Practice mode: they load in Run mode as well.
Verifiers haven't approved them, so they get the run status the other allowed-but-unapproved
client features have: the badge says not verified while modpacks are on, and attempts still
count, as with the performance fixes. This reverses the "practice only" part of the entry below.
**Means:** [#415](https://github.com/aIIison/client/issues/415): the `modpacks` row in
`core/feature_table.h` is `pending_approval` instead of `practice_only` (a run status change the
maintainer asked for directly, outside a `contract` issue); `run_mode::counting_reasons` already
leaves that status out of what stops an attempt counting. The Modpacks page's "In runs" row and
`docs/re/modpacks.md` ("Run mode") say so. The badge's reason still reads "Performance fixes: not
verified", the text every `pending_approval` row shares.

### 2026-12-01 · maintainer · The approved run saves ship with the client
**Decision:** the Vault and Container Ride saves are the ones published in speedrun.com's Portal 2
resources. They are cleared for use and the client ships them by default. Custom saves are not
offered: the player neither imports their own nor makes one, and there is no download button in
the client. The files are fetched when the client is packaged or installed, checked against
pinned hashes, and never committed. This replaces an earlier, unmerged plan in which the client
would neither ship nor download the community's saves.
**Means:** [#398](https://github.com/aIIison/client/issues/398): `scripts/lib/run_saves.ps1`
(called by `package.ps1`, so the release workflow too, and by `install.ps1`) downloads both from
this repository's `run-saves` prerelease, which holds the speedrun.com downloads unchanged since
speedrun.com refuses scripts. It checks each SHA-256, takes the `.sav` out of each zip and puts
them in the client folder as `saves/p2sr_vault.sav` and `saves/p2sr_containerride.sav`. The save
redirect (#393) loads run saves from there instead of `<user data>/saves`. The Fullgame screen's
save starts are on whenever the files are there; a build without them greys the start out and
says it is missing. THIRD_PARTY_NOTICES.md credits the authors (Mlugg, Canteven) and names the
sources.

### 2026-12-01 · maintainer · Coop level timing approved; run mode follows the speedrun rules
**Decision:** two calls. First, the contract change for coop level timing (#392) is approved:
two events are appended for the moment a coop level's players get their screens back and the
moment its end video starts. Second, run mode allows exactly what the main game's speedrun
rules allow. The chapter variables (Betsrighter, the crouch fly in chapter 9) and Solo Co-op's
robot switch are legal in a run when they are applied the way the rules and their srconfigs
apply them; anything past that stays practice only.
**Means:** [#395](https://github.com/aIIison/client/issues/395) appends
`coop_level_resume` and `coop_level_transition` to `core/events.h` and the event table in
`docs/contracts.md`, fired by the engine bridge ([docs/re/coop.md](re/coop.md), "Coop level
timing"). The rules call shapes the variable and Solo Co-op work in #401 and #402.

### 2026-12-01 · maintainer · The README progress really updates hourly
**Decision:** the progress section should refresh about once an hour; it was set to an hourly
schedule, but GitHub skipped most of those runs.
**Means:** `.github/workflows/progress.yml` asks every 20 minutes and after merges and closed
issues, and only regenerates when the last progress commit is at least 55 minutes old, so main
still gets at most one progress commit an hour.

### 2026-12-01 · maintainer · Modpacks start now, practice only
**Decision:** work on hot-reloadable modpacks (#230) starts now instead of waiting for wave 4.
The first step settles the engine questions and ships modpack folders, their order and a
reload of the materials and textures that changed; models, sounds, a folder watcher and the
Linux side follow as their own issues. Of the two run statuses the issue offered, the safer
one applies until verifiers say otherwise: modpacks load in Practice mode only.
**Means:** [#413](https://github.com/aIIison/client/pull/413): `core/feature_table.h` gains the
appended `modpacks` row (`practice_only`, group client, not listed in Settings, Client: the
Modpacks page switches each modpack); `docs/re/modpacks.md` holds the RE. Modpacks are mounted
as VPKs at the head of the file system's VPK list, never as search paths, so the game's own DLC
mounting stays exactly as it is (see "Lean mounts are dropped" below).

### 2026-12-01 · maintainer · A fullgame run's time is its demos' time
**Decision:** the rules time a run by its demos, so the fullgame timer must count exactly the
ticks the run's demos hold from the start rule, not a few more per load.
**Means:** [#412](https://github.com/aIIison/client/issues/412): the extra ticks were at each
level's start, not its end. A recording started in a level counts from the full update it asks
for, 4 to 10 ticks after the level start, and nothing records the ticks before. The engine
bridge now fires `demo_start` when the recording counts its first tick (the recorder's
`SetSignonState`, docs/re/engine_events.md), with that tick, and the timer counts a level from
the later of its start and its demo's first tick. The live time holds still for those few ticks
instead of stepping back. `tests/game/fullgame_demos.ps1` checks the match in the game.

### 2026-12-01 · maintainer · What the client draws in the world must match the menus
**Decision:** the in-world drawing (trigger zones and their labels, the ghost, practice markers,
debug drawing) still looked unpolished next to the menus, and has to reach the same quality:
labels in the UI's own font, smooth edges with a steady pixel weight, soft fills under crisp
outlines, theme colours, labels that never overlap, fades instead of pops, and the selected thing
highlighted like UI focus.
**Means:** [#388](https://github.com/aIIison/client/issues/388): `engine/world/world_draw` builds
anti-aliased triangles (`core/overlay_shapes.h`) and labels; the UI draws the labels as pills in
Inter (`ui/render/world_labels.h`). docs/style.md has a "World overlay" part under UI. Showing what a
wall hides needs the scene's depth, which is gone by the time the UI draws; that is
[#408](https://github.com/aIIison/client/issues/408).

### 2026-12-01 · maintainer · Fullgame and coop fullgame get the same care as challenge mode
**Decision:** fullgame runs, single player and coop, are to be as well supported as challenge
mode. A coop fullgame run must be startable from the client; chapter and course runs are timed
in single player and in coop; the Vault save start and the other setups runners commonly use are
supported. The work follows research into how runs are actually done (speedrun.com's categories,
rules.portal2.sr's timing, srconfigs), not guesses.
**Means:** tracked in [#390](https://github.com/aIIison/client/issues/390) to
[#402](https://github.com/aIIison/client/issues/402), with the research summary on #402. #390
comes first: on the Fullgame screen, New game and Chapter select on a coop category open the
coop lobby for a campaign run instead of failing. The lobby hosts the game's campaign session
(`coop`, not `coop_challenge`) on the run's first map (the Calibration Course for New game) and
shows "Campaign run: <category>" in place of the chamber list; Start loads that map for both
players out of challenge mode, so the fullgame timer's coop start rule fires. A host who already
plays with a partner starts at once, its online session switched to the campaign first.

### 2026-12-01 · maintainer · Workshop maps don't download while the client runs
**Decision:** for now the game fetches no workshop map at all while the client runs. Dropping
only the downloads too big for memory (the entry on #193 below) still let Steam download every
subscribed map and the game read the small ones; the stock game's background sync is stopped
where it starts its downloads instead, with dropping every finished download as the fallback
when that place isn't found. This replaces #193's size check.
**Means:** [#382](https://github.com/aIIison/client/issues/382): the `ugc_download_guard` row
(same id, on by default, `allowed`, no Settings switch, like the other fixes that only correct
the game) holds the game's workshop manager, whose per-frame update runs every details query
and every download the sync queues: the queues are never worked, so Steam is asked for nothing.
When that update isn't found it falls back to handing the game every finished download as
failed, so nothing downloaded is read. `p2sr_status` names the active mode, and the row's help
says workshop maps are paused while the client runs. docs/re/steam_ugc.md has the sync and the signatures; Linux follows in
[#364](https://github.com/aIIison/client/issues/364).

### 2026-12-01 · maintainer · Release packages come from a version tag, as a draft
**Decision:** testers install from packages built by CI rather than building the client. A
version tag is the one source of the version; the release is created as a draft that a
maintainer checks and publishes. To keep CI minutes down the release workflow runs only on `v*`
tags and by hand, and a hand run is a dry run that publishes nothing. The installer only copies
the client into its own folder and shows the launch option; it never touches Steam or the game.
**Means:** [#384](https://github.com/aIIison/client/issues/384): `.github/workflows/release.yml`
builds, tests and packages Windows and Linux and drafts the release with `SHA256SUMS.txt`;
`build.yml` no longer runs on tags or packages. CMake takes the version from `P2SR_VERSION`
(`0.0.0-dev` otherwise) and writes `version.txt`; `package.ps1` names the packages after it and
adds `install.ps1` and `Install.cmd`; *Settings > About* shows the version and the client folder.
docs/releasing.md says how a release is cut; the README's install section describes the packages.

### 2026-12-01 · maintainer · p2boost's DXVK is an option loaded from the client folder
**Decision:** p2boost's tested DXVK build becomes a setting that is off by default and not yet
approved for runs. It is loaded at start from the client's own folder before the game would load
its DXVK, never by replacing or writing the game's file. The binary is pinned, fetched by a script
with its license notice and never committed; if it can't be used the game keeps its own DXVK and
the status says why. Benchmarks aren't repeated: p2boost's numbers are for the same file.
**Means:** [#383](https://github.com/aIIison/client/issues/383): row `newer_dxvk`
(`pending_approval`, group `client` so `p2sr_performance`, which can't unload it, leaves it alone)
and *Settings → Client → Performance → Newer DXVK*. The core loads `<client>/dxvk/dxvk_d3d9.dll`
right after reading the config, inside `p2sr.exe`'s start and before `launcher.dll`; the row then
says whether this run has it (what the run badge reads) and the setting what the next start
loads. `scripts/lib/dxvk.ps1` fetches DXVK 3.0.2 for `install.ps1` and `package.ps1`
(THIRD_PARTY_NOTICES.md); docs/performance.md and docs/re/renderer.md describe it. Linux port: #389.

### 2026-12-01 · maintainer · The client's wiring is split by area, and binds members in one line
**Decision:** following the entry on focused files below, `core/client.cpp` no longer holds
every feature's wiring, and the context lambdas that only cast the context back to call a
member are gone.
**Means:** [#322](https://github.com/aIIison/client/issues/322): `client.cpp` keeps the install
order, the feature rows and the shutdown order; each area's wiring sits in its own file
(`client_engine.cpp`, `client_run.cpp`, `client_menu.cpp`, `client_screens.cpp`), with the
console commands in `client_commands.cpp` and `p2sr_status`/`p2sr_feature` in
`client_status.cpp`. A callback that only calls a member is written with `member_callback< ... >`
from `core/callback.h` (docs/style.md); a row a feature turns off on the game thread goes
through `Client::feature_failed`. No behaviour changed; docs/contracts.md says where a new
feature's `require( )` line goes.

### 2026-12-01 · maintainer · A loop between two split zones gets its own key and choices
**Decision:** the last practice tool that still needed the console, a segment loop between two
of the map's split zones, gets a control like the others, practice mode only.
**Means:** [#309](https://github.com/aIIison/client/issues/309): *Settings → Client → Practice*
has a *Loop between splits* key and two choices, *Loop start split* and *Loop end split*,
listing the current map's split zones (read from its split set when a map loads in practice
mode, or when the mode switches to practice). They default to *First split zone* and *Next
split zone*, so the key alone loops between a map's first two zones. The key starts the loop or
ends any running one; messages name these controls. `tests/game/practice_split_loop.cfg`
checks it in a map.

### 2026-12-01 · maintainer · The ghost races the compared run, and looks like a player
**Decision:** the ghost is always the run the splits compare against: the PB for the PB
comparison, the WR's demo for the WR, the run picked on the Board tab for a board run. Best
segments are no single run, so they keep the PB's ghost. The old in-world drawing (a wire box
with a view line) wasn't good enough; the ghost should look polished and read as a player.
**Means:** [#371](https://github.com/aIIison/client/issues/371): the ghost picks its run from
the timer's comparison (`ghost::race_for`) and gets the WR's or the chosen run's demo through
`Boards::run_demo`, which replaces `own_demo`. A comparison changed while a ghost races takes over
at the next attempt; a demo that is missing or still downloading shows no ghost, and `p2sr_status`
says why. The ghost is now a soft figure in the theme's accent (a filled capsule body and a head
with a light rim, a short beam along its view) with a fading trail, faded out when it comes close
to the player's eyes and a little with distance. For that the world drawing gained filled,
soft-edged capsules and ribbons drawn as triangles beside its lines (`WorldDraw::add_capsule`,
`add_ribbon`), and its colours are now premultiplied as the UI's blend expects. The player-facing
name is now "Ghost" ("Race the run your splits compare against"); the `pb_ghost` row id stays.
`p2sr_test_capture <name>` (test mode only) saves a frame to `logs/` for `tests/game/ghost_wr.cfg`.

### 2026-12-01 · maintainer · The main menu shows the board PB too
**Decision:** the main menu's Continue card was still showing the client's own PB when the
player's run on the boards was faster. Like every other screen since #360, it shows the faster
of the two and measures its gap to the WR from it, and Recent PBs leaves out local PBs the board
run beat.
**Means:** [#372](https://github.com/aIIison/client/issues/372): the player's board times were
only asked for when a board screen (the CM browser, the finish panel) opened, so the menu shown
at start-up never had them. The boards now ask for them as soon as the player is known (the
remembered Steam ID at start-up, a new Steam ID, the leaderboards row switched on), once per
profile time-to-live and from the cache when offline; the menu rebuilds when they arrive.
`p2sr_menu` prints what the menu shows, for `tests/game/menu_board_pb.cfg`.

### 2026-12-01 · maintainer · One shared virtual-call helper
**Decision:** keep files focused and small, and don't repeat helpers: a virtual call on an
engine object is written with the one shared `call_virtual` in `memory/vmt.h`, not with
per-file function-pointer aliases or local wrapper functions. Shared utilities live in the
lowest layer that fits.
**Means:** `docs/style.md` (cross-platform rules) names the helper (#321); every call site in
`src/` moved over, and the old `Interface::invoke` and the local wrappers are gone.

### 2026-12-01 · maintainer · The shared display formats and capitalisation
**Decision:** following the "one consistent look" rule, the UI uses one set of formats: an em
dash for a missing value, two-digit chamber numbers, `#12` ranks, `7 / 12` counts, a space
between a number and its unit, ISO dates in UTC and relative times for recent events. Labels and
titles are sentence case ("Challenge mode"), labels are spelled out where they fit ("World
record"), and empty states are short sentences ending in a period. Showing and hiding fade in
0.12 s and toasts in 0.2 s, all with the same easing; HUD readouts stay instant.
**Means:** [#331](https://github.com/aIIison/client/issues/331): `features/display_format.h`
formats for every screen, `components.rcss` holds the motion helpers (`.reveal`, `.swap`,
`.appear`), `.text-field` and `.empty-state`, and docs/style.md has a UI section with the rules.
The timer's own console and log lines keep their `-` for no time.

### 2026-12-01 · maintainer · Undoing a patch never writes into an unloaded module
**Decision:** the exit-crash fix is general, not one guard in the feature that crashed: no
wrapped command, hook or patch is put back into a game module the game has already unloaded.
It reuses the client's existing module lookup instead of a second unload tracker, and the client's
shutdown order stays readable.
**Means:** [#369](https://github.com/aIIison/client/issues/369): `ModuleWatch` in
`memory/module.h` remembers the image a patch went into; `VmtHook`, `CallSitePatch`,
`BytePatch` (and so `Detour`), `CommandWrap` and the console registry's flag restore skip the
write once that image is gone. A unit test removes a hook and a patch from an unloaded library.

### 2026-12-01 · maintainer · Your PB is the faster of your board run and the local PB
**Decision:** a PB the client stored locally is only used or shown when it beats the player's
own run on the boards; otherwise that board run is the PB. A local run is a new PB only when it
beats both. While the boards don't know the chamber yet, the local PB stands in, and the switch
comes when the board answers, never per frame.
**Means:** [#360](https://github.com/aIIison/client/issues/360): the timer asks the boards for
the player's own entry (found by their Steam ID) through the same path as a compared board run
(`Boards::board_run` with `personal_best`, splits from the boards' segments or the demo), and
takes it as the PB when it is faster (`timer::board_pb_wins`); the HUD, the finish panel's New
PB and previous PB, the coop link and the timer's comparison follow `Timer::pb_ticks`. The PB
ghost races the board run's demo when that run is the PB and has one, and keeps the local
ghost file in step with the local PB. The main menu's Recent PBs and the CM browser's PB
history leave out local PBs the board run beat. The store is unchanged.
`p2sr_test_you <row>` (test mode only) makes a board row's runner "you" for
`tests/game/pb_board.cfg`.

### 2026-12-01 · maintainer · A workshop download too big for memory is dropped, not a crash
**Decision:** the game's background sync of subscribed workshop maps no longer stops the game
when a map is too big for the memory left: that download is dropped and the game tries it again
at its next start. It is always on with no Settings switch, like the other fixes that only
correct the game.
**Means:** [#193](https://github.com/aIIison/client/issues/193): the `ugc_download_guard` row,
on by default, `allowed`, failing closed and listed by `p2sr_status` (docs/re/steam_ugc.md).
Linux follows in [#364](https://github.com/aIIison/client/issues/364); until then the row is
unavailable there.

### 2026-12-01 · maintainer · The run-finished panel pauses the game, and its demo ends at the finish
**Decision:** finishing a challenge mode chamber pauses the game behind the client's
run-finished panel, the way the stock scoreboard pauses it, until one of the panel's actions
runs or the panel closes. The attempt's automatic demo stops at the finish itself, not when the
level ends, and the panel's Watch demo plays that demo.
**Means:** [#350](https://github.com/aIIison/client/issues/350): the panel runs the game's
`gameui_activate` as the stock scoreboard's `leaderboard_open` does, which pauses the game
(`setpause nomsg`), and the pause takeover opens no menu over it; Restart, Watch demo and Esc
unpause with `gameui_hide`, and Next chamber and Back leave the map, which ends the pause
(docs/re/frontend.md, "How the stock scoreboard pauses the game"). Demos files a finished
attempt's demo at the game timer's finish, and Watch demo plays that file.
`tests/game/cm_finish.ps1` checks the pause, the demo and Watch demo.

### 2026-12-01 · maintainer · Loads run uncapped
**Decision:** like SourceAutoRecord, the client lifts the frame cap while a level loads and puts
the player's own cap back once the load is over, however it ends. It is on by default, as one of
the performance fixes still waiting for verifier approval.
**Means:** [#355](https://github.com/aIIison/client/issues/355): a `load_uncap` row in the
performance group (on, `pending_approval`, *Settings → Client → Performance*). While a load runs
`fps_max` is 0; the player's exact value comes back on the first frame after it, in a level or at
the menu, when the row goes off and when the game shuts down. `fps_max` isn't archived, so no
config the game writes holds the 0 (docs/re/loads.md). Like the other fixes, it doesn't stop a
run from counting. The maintainer knows from experience that it makes loads faster, so it
ships without a load-time benchmark (the entry below); unit tests and one hidden game test
cover the restore.

### 2026-12-01 · maintainer · Spend as little time as possible; test just enough
**Decision:** everything should take the least time it can. Testing stays necessary, but only
as much as it takes to show a change works; long series of runs and benchmarks for something
already known are waste. Uncapping fps_max during loads is known to make loads faster and
needs no benchmark.
**Means:** AGENTS.md: a new "Keep it lean" rule under Testing in the game (unit tests plus
one hidden game run per acceptance check, one rerun only after a known flaky crash), and
`performance` PRs take one short bench session, or none for a fix the maintainer vouches for.

### 2026-12-01 · maintainer · Board run and WR comparisons work on every chamber
**Decision:** comparing against a board run or the WR gives live feedback on every challenge
mode chamber, not only those whose split rules are all zones. The boards already publish each
run's split times (read from its demo when they render it), so those are the first source. A
run's own demo comes next, and a pace against the run's path covers runs the boards hold no
splits for.
**Means:** the boards' `changelog/<id>/segments` answer is fetched through the leaderboard's
request queue and cache and matched by name onto the chamber's split rules on the worker thread
([#356](https://github.com/aIIison/client/issues/356)). Without segments, the run's demo
replays the zone rules (#304); a demo that replays no split gives a pace from its recorded
path. The HUD names what it compares against, with the target time ("vs name (WR) 16.31"), and
"Board run" with no run picked measures against the WR. The ghost is left for later. The
source works for any board entry, so #360 can use it for the player's own run.
`docs/triggers.md` describes the order.

### 2026-12-01 · maintainer · A HUD layout per mode, picked automatically
**Decision:** the HUD gets one layout per mode, Challenge mode, Fullgame and Practice, and the
client picks the one that fits what the player is doing. Coop needs no layout of its own: coop
challenge mode uses the Challenge mode layout, where the partner's delta shows only with a
partner. Layouts are the only thing that differs by mode. A switch happens on a mode change,
never per frame, and its elements fade. The HUD editor's bar picks the layout to edit, says which
one is in use, shows or hides each element per layout and resets one layout. Everyone's existing
placement carries over into every layout, minus the elements that don't belong in a mode.
**Means:** [#336](https://github.com/aIIison/client/issues/336): each element keeps one text
setting per layout, `hud.<cm|fullgame|practice>.<id>`, which Settings leaves to the editor (its HUD
section no longer lists element switches). Practice mode picks Practice, otherwise the map's
challenge mode flag picks Challenge mode or Fullgame. The CM timer and the attempt element are
hidden in the Fullgame layout, the fullgame timer (now at the CM timer's corner) in the other two.
The old `hud_<id>_visible`, `_anchor`, `_x` and `_y` values move into every layout once and go
back to their defaults. `Ui::set_hud_element_visible` now fades an element in and out (no
signature change), and the fullgame timer element no longer hides itself in challenge mode.
`ui_sandbox --hud cm|fullgame|practice` shows each layout; `p2sr_hud_layout` and `p2sr_pause mode`
serve `tests/game/hud_layouts.cfg`.

### 2026-12-01 · maintainer · Lean mounts are dropped
**Decision:** the client won't skip the game's extra content mounts at startup. The gain isn't
worth it, and DLC and other mounted content should keep working whatever happens with
hot-reloadable modpacks later.
**Means:** the `lean_mounts` row is removed from `core/feature_table.h` (it had no code behind it),
and the plan no longer lists it. [#16](https://github.com/aIIison/client/issues/16) drops mount
trimming from its scope, and [#230](https://github.com/aIIison/client/issues/230) doesn't take it
over. This replaces the lean mounts part of "Savestates redirect by file name; lean mounts wait".

### 2026-12-01 · maintainer · The coop score panel and SAR's chat sync lines are hidden
**Decision:** the game's coop score panel never shows, in coop maps or coop demos, and the
lines a partner's SourceAutoRecord sends over chat to sync with its own copy (and its hello)
are kept out of the chat and the console. Both are always on, with no Settings switch, like the
other fixes that only correct the game. SAR's lines are hidden from display only; they still
arrive, so SAR keeps working for the partner.
**Means:** [#335](https://github.com/aIIison/client/issues/335): two feature rows,
`hide_coop_score` and `hide_sar_chat`, on by default, `allowed`, failing closed and listed by
`p2sr_status`, with no row in Settings (docs/re/coop_hud.md). Linux follows in
[#347](https://github.com/aIIison/client/issues/347); until then both rows are unavailable there.

### 2026-12-01 · maintainer · PortalRex's board-run splits are finished on our side
**Decision:** PortalRex's agents have stopped, so the maintainer had his draft for the WR's
demo splits finished here instead of redone: brought up to date with main on his own branch
(merged, never rebased), with the comparison source named for any board run rather than the
WR alone, and kept to what it already held. The download, read, replay and timer wiring he
left out, and comparing against any player's board run, came next in one follow-up.
**Means:** [#299](https://github.com/aIIison/client/pull/299) merged main and renamed the
source (`m_board_run_splits`); [#304](https://github.com/aIIison/client/issues/304) adds
*Compare* on each Board tab row, the `run` choice of *Compare against* (Settings, the CM
browser and `p2sr_compare run [row]`), the demo read on a worker, the per map and run cache,
and the WR on the same path, which closes [#256](https://github.com/aIIison/client/issues/256).
Where a run's splits can't be worked out, the timer compares its final time with "-" splits
and the Board tab says why.

### 2026-12-01 · maintainer · Unapproved performance fixes don't stop a run from counting
**Decision:** the client as a whole isn't approved for submissions yet, and that is a matter for
the client, not for its performance fixes. Having the fixes on, approved or not, never keeps a
run from being saved or submitted; cheats, the timescale, practice mode, unknown legality and
unapproved mods still do.
**Means:** [#326](https://github.com/aIIison/client/issues/326): `run_mode::counting_reasons`
leaves the fixes reason out of what the timer and the leaderboard guard check. The run mode
badge still shows "fixes not verified".

### 2026-12-01 · maintainer · A finished chamber ends like the stock game, and only legal runs count
**Decision:** reaching the end of a challenge mode chamber finishes the run the way the stock
game does, the game's own leaderboard submission included, and the client's own run-finished
panel takes the place of the stock scoreboard. A run only counts when run mode found the setup
legal for the whole attempt: anything that isn't (cheats or the timescale changed at any point,
practice mode or its tools, unknown legality, an unapproved mod) is never
saved and never submitted. Test runs never save to the player's data and never submit.
**Means:** [#326](https://github.com/aIIison/client/issues/326): the timer stores only attempts
that count, so an illegal one is never a PB, a gold, a split or a finished attempt (practice
attempts aren't stored at all any more); the PB ghost and PB demo follow it. Run mode reads
sv_cheats and host_timescale every frame. `frontend/leaderboard_guard` hooks the game's upload
and lets it run only for a counting attempt outside `-p2sr_test`; where it can't be hooked,
`p2sr_status` and the panel say an illegal finish may still be submitted. The panel shows the
final time, the delta to the PB (a new PB highlighted), golds and sum of best, the board rank
when known, and "Not saved" with the reason for an illegal attempt, with Restart, Next chamber,
Back to chamber list and Watch demo on buttons and keys. Game tests assert that no upload ran
and that the player's own store is unchanged.

### 2026-12-01 · maintainer · Every Settings category has sub-sections in the side list
**Decision:** not only the Client category but every Settings category (Video, Audio, Controls,
Mods, Triggers) is split into sub-sections that the side list shows under it, with the same look
and behaviour as Client's.
**Means:** [#327](https://github.com/aIIison/client/issues/327): each page lists its sub-sections
under its own entry while it shows and shows one at a time, as Client does. Video, Audio and
Controls group their rows (Display, Quality, Field of view; Volume, Voice; Mouse, Movement,
Portal gun, Interaction, Coop, Game) and get Client's search; Mods lists each mod by its manifest
name; Triggers splits the player's sets from the base sets. A typed number past an end of a
Video, Audio or Controls range is clamped when the field commits instead of refused, as on Client.

### 2026-12-01 · maintainer · Leaving a demo never leaves a button held
**Decision:** however a demo is left (Stop, Esc, the playback controls, the demo's own end or a
disconnect), no movement or other `+` command it ran may stay on afterwards.
**Means:** [#334](https://github.com/aIIison/client/issues/334): a demo replays the `+`/`-`
commands its recording ran, so leaving between the two held the button. When playback stops,
the engine bridge runs `-name` for every `+name` command (`docs/re/demo_playback.md`);
`tests/game/demo_held_keys.cfg` leaves a demo each way and logs the buttons in the next map.

### 2026-12-01 · maintainer · Settings are the same in every game mode
**Decision:** global settings don't change with the game mode, so setting profiles (challenge
mode, fullgame, practice) are removed, along with the Settings screen's profile selector. What
does differ by mode is the HUD, and that is handled by per-mode HUD layouts that are picked
automatically ([#336](https://github.com/aIIison/client/issues/336)).
**Means:** [#337](https://github.com/aIIison/client/issues/337), an approved contract change:
`core/config.h` loses `config_profile_t`, `Config::profile( )` / `set_profile( )` and
`setting_info_t::m_per_profile`, and every setting keeps one value. The config file goes to
version 2 without sections; a version 1 file still loads, taking each setting's challenge mode
value and ignoring the other profiles. The mod API keeps `p2sr_setting_info_t::m_per_profile`
for its layout but ignores it (docs/modding.md). docs/contracts.md and docs/plan.md match.

### 2026-12-01 · maintainer · Trigger displays show the whole set from the map's load
**Decision:** when a map loads, every split trigger of that map is shown at once, whether or not
it has been hit yet. A hit may be marked for the attempt in progress, and that mark goes away
on a restart. Nothing of an earlier map, attempt or game session is shown.
**Means:** [#313](https://github.com/aIIison/client/issues/313): the HUD's splits panel lists the
loaded map's split triggers (`Matcher::split_names`) from the level's start, with the
comparison's time beside the ones not reached, instead of only the PB's splits and this
attempt's hits. After a restart, no split counts as reached until the next attempt starts.
This replaces the part of #250 that kept the splits shown on a restart; the timer itself still
keeps them for `p2sr_compare`. The `trigger_view` overlay is cleared when the level ends, so
none of it stays over the menu, a loading screen or the next map (docs/triggers.md).

### 2026-12-01 · maintainer · The loading screen doesn't wait for the game thread
**Decision:** the client's loading screen should keep drawing on its own while the game thread is
busy loading, so the stock loading screen is never visible, not even briefly on a restart, and
the progress bar moves smoothly instead of in jumps. Asked afterwards about giving the loading
screen a window and D3D9 device of its own to fill the stretches in which the game thread never
calls back, the maintainer declined: the client keeps to the game's one device.
**Means:** [#312](https://github.com/aIIison/client/issues/312): the loading screen is opaque from
the first frame of a load, presents more often during it, and eases its bar between the
engine's real load stages. Each load logs how often it presented and whether any frame lacked
it (`tests/game/loading_present.cfg`). A second thread can't present on the game's device
(`docs/re/loading_thread.md`), so all presents stay on the game thread and the screen still
pauses for those stretches; [#323](https://github.com/aIIison/client/issues/323) (its own window
and device) is closed.

### 2026-12-01 · maintainer · The client remembers both fields of view across restarts
**Decision:** the game forgets the field of view every time it starts, so the client remembers
it. The portal gun field of view is remembered the same way.
**Means:** [#249](https://github.com/aIIison/client/issues/249) /
[#301](https://github.com/aIIison/client/pull/301): while `hold_fov` and `hold_viewmodel_fov`
are on, the client keeps `cl_fov` and `cl_viewmodelfov` in its own config (`game_options.fov`
and `game_options.viewmodel_fov`, not shown in Settings) and sets them again when the game has
started. The game's `config.cfg` is never written. `scripts/game_test.ps1 -DataFolder` lets two
test runs share one user data folder, for checks across a restart.

### 2026-12-01 · maintainer · The HUD editor's info bar keeps out of the way
**Decision:** the HUD layout editor's info bar must never stop an element from being placed,
or seen, in the part of the screen it covers.
**Means:** [#315](https://github.com/aIIison/client/issues/315): the bar is one compact line.
It fades out and lets clicks through while an element is dragged, moves to the bottom edge
when the selected or dragged element reaches into its strip at the top, and H (shown on the
bar) hides and shows it, with a small hint in a corner while it is hidden. The fade, the move
between edges and the hint all tween with RCSS transitions in the screen fade's 0.12 s (#331).

### 2026-12-01 · maintainer · The portal gun field of view holds through loads, with no switch
**Decision:** the client keeps the portal gun field of view the player sets, as it does the
field of view. Like that fix, it only changes how this client draws the view, so it is allowed
in runs, and it has no Settings switch: it is simply on. The Video page keeps its row for
setting the portal gun field of view.
**Means:** [#248](https://github.com/aIIison/client/issues/248) /
[#300](https://github.com/aIIison/client/pull/300): `hold_viewmodel_fov` is a feature table row,
on by default, `allowed`, fails closed and is listed by `p2sr_status`, with no row in Settings.
The Video page's *Portal gun field of view* row sets `cl_viewmodelfov` (40 to 90).

### 2026-12-01 · maintainer · One consistent look, and nothing pops
**Decision:** the screens must agree with each other on how they show things, such as chamber
numbers with two digits everywhere. Every visible change is animated, either a fade or a tween;
nothing appears, disappears or jumps abruptly.
**Means:** a hard rule in AGENTS.md. [#331](https://github.com/aIIison/client/issues/331) audits
every screen, adds shared formatters and theme transitions, and writes the rules into a UI
section of docs/style.md. UI work in flight follows the rule now.

### 2026-12-01 · maintainer · Console arrows walk the suggestions
**Decision:** while the console shows suggestions for what's typed, the arrow keys move through
them, the same way Tab does.
**Means:** Down picks the next suggestion and Up the one before. With nothing typed, or while a
line from the history is shown, Up and Down browse the history as before.

### 2026-12-01 · maintainer · The coop invite list gets room and profile pictures
**Decision:** the coop lobby's list of friends to invite has to read cleanly: every row keeps its
own height with space around it, shows the friend's Steam profile picture, and has an Invite
button at full size.
**Means:** [#314](https://github.com/aIIison/client/issues/314): the rows no longer shrink to fit
the card (the list scrolls instead), long names end in an ellipsis, and the status sits under the
name. Pictures come from Steam through `frontend/match_lobby`, are asked for once per friend
off the per-frame path, show a neutral square until they arrive and are freed when the lobby
closes; `ui/render/ui_images.h` turns them into textures. Names in scripts the theme's fonts lack use a
font the OS already has; no font file is added.

### 2026-12-01 · maintainer · The client's console is a top bar with selectable text
**Decision:** the client's console drops down as a bar across the top of the screen, with the
game still visible beneath it, instead of covering the whole screen. Text in both its output
and its input line can be selected and copied.
**Means:** [#311](https://github.com/aIIison/client/issues/311): the bar's height is a setting
(*Console height*, 40% by default) and it opens and closes with the screen fade. A drag selects
output across lines, Ctrl+A selects all of it, and Ctrl+C, the Copy button or a right click's
Copy puts the selection on the clipboard. The input line selects with Shift and the arrows, a
drag or Ctrl+A, and copies, cuts and pastes.

### 2026-12-01 · maintainer · The client's icon
**Decision:** the maintainer supplied the client's icon: a stick figure stepping out of a blue
portal beside a white R.
**Means:** `res/p2sr.png` and `res/p2sr.ico` hold it. `p2sr.exe` carries it, the game window
gets it at runtime on both OSes (`os::set_window_icon`, from `os/app_icon.h`), and the package
ships the PNG. No game file changes.

### 2026-12-01 · maintainer · Settings switch categories in place, number fields take typing, placement stays in the HUD editor
**Decision:** moving between the Settings categories is a change inside one screen, so it plays
no screen fade and never shows what is behind Settings. Typing into a number setting has to
work reliably: the text stays as typed until the edit ends. Where a HUD element sits is set
only in the HUD layout editor; Settings shows no per-element position, anchor or size rows.
Following up: controls must not jump or shift when they are clicked or change state; a mod is
shown by its manifest name, not its id; and a fix or menu takeover that only corrects the game,
with no downside, gets no switch in Settings.
**Means:** [#310](https://github.com/aIIison/client/issues/310): Settings' pages share one
screen group, and a switch between screens of a group is instant (fades between other screens,
#281, stay). Number fields apply their value on Enter or when they lose focus, clamped into the
setting's range then. The HUD placement settings stay in the config and the editor still
writes them; the Settings list leaves them out. The key capture prompt lies over the top bar
instead of pushing the list down, and key buttons keep one width. A mod's side-list entry and
heading use its name. The rows for hold_fov, hide_stock_menu, lean_mounts, loading_screen,
hide_cm_popup, coop_lobby and console are gone: those features stay in the feature table, on
by default, fail closed and listed by `p2sr_status`.

### 2026-12-01 · maintainer · CI is the merge gate again
**Decision:** GitHub Actions runs again, so the stopgap of merging on a local Windows check ends.
**Means:** PRs merge once their CI run passes on Windows and Linux, as before the outage. This
replaces "Merge on the local Windows check while Actions is down" and "Linux PRs merge on a
Windows build". Linux code merged during the outage gets its first Linux build from CI on main;
any failure there is fixed first.

### 2026-12-01 · maintainer · Savestates redirect by file name; lean mounts wait
**Decision:** savestates stay out of the game folder through a hook on the game's file opens
that moves only the client's own savestate files to its user data folder. Skipping extra
mounted folders at startup gains too little on most installs to build now.
**Means:** [#208](https://github.com/aIIison/client/issues/208): hook the file system's open,
size, exists, rename and remove for savestate names only, practice_only. Every other file is
left alone; a save's level-state files still go to the game's SAVE folder, as for any save.
[#16](https://github.com/aIIison/client/issues/16)'s `lean_mounts` moves to
[#230](https://github.com/aIIison/client/issues/230).

### 2026-12-01 · maintainer · Linux PRs merge on a Windows build
**Decision:** while there is no CI, Linux work is merged once the local Windows build, tests and
format check pass, even though nobody has run it on Linux. The maintainer also left the choice
between the two screen-fade PRs to the agent.
**Means:** PortalRex's open Linux PRs are merged (compile-checked for Linux where a local
container build works). Linux behaviour is checked later, when someone can run it. The fades are
[#281](https://github.com/aIIison/client/pull/281): the whole screen fades as one layer, so its
backdrops fade with its panels; [#268](https://github.com/aIIison/client/pull/268) is closed.

### 2026-12-01 · maintainer · Splits compare against other players' runs, not your older ones
**Decision:** for your own runs, comparing against your PB and best segments is enough. The
comparison the maintainer wants beyond that is against another player's run from a chamber's
board.
**Means:** contract [#254](https://github.com/aIIison/client/issues/254) (reading any past
attempt's splits) is closed without a change.
[#304](https://github.com/aIIison/client/issues/304) adds *Compare against this run* to each board
row, with that player's splits replayed from their demo through the split triggers, building on
the WR demo replay in [#299](https://github.com/aIIison/client/pull/299).

### 2026-12-01 · maintainer · The client's console pastes, and lets go of held keys
**Decision:** following up on the client's own console, text can be pasted into its input line,
and keys held in a map when it opens must not stay held, matching what the game's own console
does.
**Means:** [#288](https://github.com/aIIison/client/issues/288): Ctrl+V, Shift+Insert or a right
click pastes (`os::paste_text` beside `os::copy_text`; several lines join as `a; b`), and
key releases always reach the game, even over the client's screens, so the engine ends the `+`
command of a key it saw pressed, as with its own console (docs/re/console.md, "Key releases").

### 2026-12-01 · maintainer · Feature switches sit with the settings they switch
**Decision:** the maintainer left it to the agent to move each feature's switch out of the one
Features section into the section of the settings it belongs to, if that reads better. It does:
the switch now leads its own section (e.g. *Restart behind PB pace* next to the auto-restart
margin under Challenge mode).
**Means:** [#289](https://github.com/aIIison/client/issues/289): `FeatureSettings` names each
row's section; the Features section is gone, *Keep my field of view* sits under Fixes, and the
Performance section starts with one switch for every performance fix.

### 2026-12-01 · maintainer · Demo names carry no dot but the extension's
**Decision:** demos of finished attempts must play. Their file names get no `.` besides the
`.dem`, and demos already recorded under the older dotted names keep playing, without renaming
anything outside the client's own folders.
**Means:** [#282](https://github.com/aIIison/client/issues/282): new names write the time as
`9-42` or `1-35-13` (`demos::file_name`), and the `playdemo` line keeps the `.dem` so older
`..._9.42.dem` names still open.

### 2026-12-01 · maintainer · The main menu must keep taking clicks after a demo
**Decision:** the maintainer found that once a demo had played and the game was back at the main
menu, part of the menu no longer reacted to clicks. That is a bug: playing a demo must leave the
menus exactly as usable as before.
**Means:** [#277](https://github.com/aIIison/client/issues/277): the cause is fixed where it
lives, and `tests/game/demo_menu.cfg` checks in the game that every main menu entry is still
reached by a click after a demo played and stopped.

### 2026-12-01 · maintainer · Our own console replaces the game's
**Decision:** the game's console is hard to use, so the client draws its own console screen. It
shows the game's console output and runs commands through the game's console behind the scenes;
the stock console window is no longer shown.
**Means:** #276. Output capture and hiding the stock console are hooks in `engine/` or
`frontend/`; the screen is a feature with its own ui_sandbox mode. Dev commands, test scripts, the
net console and `-condebug` keep working unchanged. Players still never need a console (entry
below).

### 2026-11-30 · maintainer · Players never need the console
**Decision:** every feature, option and action a player uses must be reachable from the client's
own menus (settings rows, screen buttons, key binds). The console is for development, testing and
scripting only.
**Means:** new hard rule in `AGENTS.md`. #263 audits the existing `p2sr_*` commands and feature
rows and adds the missing controls once the settings screen rework (#258) merges. Help text tells
players where a control is, not which command to type.

### 2026-11-30 · maintainer · Menus fade in and out quickly
**Decision:** screens and menus no longer pop in: opening, closing and switching them uses a short
fade, for example the pause menu fading in when the game pauses.
**Means:** #260, one shared fade in the UI layer rather than per screen. The pause blur (#246)
stays separate.

### 2026-11-30 · maintainer · HUD elements stay at their anchor whatever their size
**Decision:** the maintainer saw HUD elements end up out of place when their content changed
size. An element has to stay attached to its anchor point at any size: one at the right edge
grows to the left, a centred one grows both ways, one at the bottom grows upward.
**Means:** [#261](https://github.com/aIIison/client/issues/261): the client's own elements are
anchored to the corner or edge they sit at by default instead of all hanging from their top-left
corner, and configs still holding the old top-left defaults move to the new ones.

### 2026-11-30 · maintainer · Contract #234 approved: two dead feature rows go, one shutdown event
**Decision:** the maintainer approved the contract change in #234. The `hide_workshop` and
`no_background_map` rows leave the feature table, since nothing implements them (the stock menu
is hidden as a whole and the menu background is skipped by a launch switch). The client's
`Shutdown` is hooked once, by the engine bridge, which raises a new internal `client_shutdown`
event; the fixes listen to it instead of hooking the same slot themselves.
**Means:** `core/feature_table.h` loses both rows (saved values for them are ignored;
`lean_mounts` stays until #16 closes). `core/events.h` gains `client_shutdown` at the end,
documented in `docs/contracts.md`; the mod API doesn't mirror it, so `sdk/p2sr_mod.h` and mods
are unchanged. `docs/re/frontend.md` no longer says the `hide_workshop` row stays.

### 2026-11-30 · maintainer · A tidier settings menu
**Decision:** the settings screen should be better organized. The side navigation lists each
page by name only, with no line of subtitle text under it, and the open page's sub-sections are
listed beneath it so a player can go straight to one.
**Means:** [#258](https://github.com/aIIison/client/issues/258): the client's settings become a
"Client" page whose sections (and each mod with settings) sit under it in the navigation, one
section shown at a time; the page subtitles and the settings count are gone from every Settings
page's navigation.

### 2026-11-30 · maintainer · Choose what splits compare against; splits reset on a map change
**Decision:** the player picks what the timer's splits are measured against: the world record
or another run instead of only the PB. The maintainer also reported that the last attempt's
splits stayed on the HUD after moving to a different map; a new map must start with clean splits.
**Means:** [#250](https://github.com/aIIison/client/issues/250): the timer clears its splits and
comparison when a different map loads (a restart of the same chamber keeps them), and a
`timer_compare` setting (Personal best, Best segments, World record) is picked from a dropdown in
Settings › Timer, in the CM browser's panel, or with `p2sr_compare`. The HUD names the active
comparison. Comparing against another saved run waits for a store read of one attempt's splits
(contract #254); WR split times from a downloaded demo are #256.

### 2026-11-30 · maintainer · Readable, uncrowded screens; the pause menu blurs the game
**Decision:** text over chamber pictures must stay readable, so list screens fade the picture from
the left like the main menu. Long lists scroll with proper row spacing instead of being crammed,
content never spills out of its box (it scrolls, with the scrollbar clear of the content), and tab
labels never wrap. The pause menu shows no chamber picture; it blurs the paused game behind it.
**Means:** #240 (left fade on the CM browser and coop lobby), #245 (rows don't shrink, the CM
detail panel scrolls inside its card, tabs keep their width, no pause picture), and #246 (the
pause menu blurs the game frame once when it opens).

### 2026-11-30 · maintainer · An FOV setting that stays put
**Decision:** players should be able to set their field of view in the client's menu and have
it hold. The maintainer prefers removing the reason `cl_fov` resets over re-applying it after
every load the way SAR does.
**Means:** #210: a Field of view row on the Video page, and the `hold_fov` fix (client group,
allowed in runs) that skips the client's own `cl_fov` reset at its source
(`docs/re/fov.md`). Linux signatures: #232.

### 2026-11-30 · maintainer · Chamber pictures on the practice, demos and fullgame screens
**Decision:** the blurred chamber pictures that sit behind the CM browser should also sit behind
the practice map selector (the selected map), the demos screen (the selected demo's map) and the
fullgame screen (the selected chapter), with the same left-to-right fade so the lists stay
readable. A selection without a picture keeps the plain background.
**Means:** [#243](https://github.com/aIIison/client/issues/243): the three screens reuse
`features/menus/chamber_backdrop.*` and `theme/backdrop.rcss` (`.backdrop-fade-left.wide`) the way the
CM browser does.

### 2026-11-30 · maintainer · Hot-reloadable modpacks, later
**Decision:** a later feature: custom asset packs (materials, models, sounds) should be
reloadable while the game runs, ideally as plain folders instead of VPKs in a DLC folder, and
reloading only what changed.
**Means:** #230 (wave 4, needs RE first). The game folder stays untouched: modpacks live in the
client's user data and are mounted at runtime.

### 2026-11-30 · maintainer · Chamber pictures behind the menus
**Decision:** the maintainer supplied a picture of every challenge mode chamber. Blurred, they
go behind the CM browser and the other screens that are about one chamber, fading into the
theme's normal background so the content stays readable. The main menu slowly cycles through
them.
**Means:** [#228](https://github.com/aIIison/client/issues/228): a shared chamber backdrop
(`features/menus/chamber_backdrop.h`, `theme/backdrop.rcss`) fed by pictures that
`scripts/chamber_images.py` blurs and shrinks; the originals aren't committed. The pictures
are Valve's content, listed in their own row of `THIRD_PARTY_NOTICES.md`.

### 2026-11-30 · maintainer · The test scripts make sure Steam is up
**Decision:** Steam often goes down while test games start and stop, so the scripts themselves
must check that Steam is running before every game start, not leave it to the agent.
**Means:** `Start-BackgroundGame` (`scripts/lib/game_process.ps1`, used by `game_test.ps1` and
`bench.ps1`) calls `Wait-SteamReady`: it starts Steam with `-silent` when it isn't running and
waits until it is signed in. AGENTS.md and `docs/testing.md` say so.

### 2026-11-30 · PortalRex · Test copies never trigger a firewall prompt
**Decision:** every hidden test copy started from a new build folder made Windows Firewall ask
the player for access, and the prompts piled up. Test copies must never do that.
**Means:** `scripts/lib/game_process.ps1` starts every test copy (game tests, benches) with
`-ip 127.0.0.1`, so the game's sockets bind to loopback only and Windows has nothing to ask
about. `docs/testing.md` says so.

### 2026-11-30 · maintainer · Merge on the local Windows check while Actions is down
**Decision:** GitHub Actions can't start jobs (the account's payment or spending limit), and
Linux doesn't matter for now. Until Actions works again, a PR merges once the Windows build,
unit tests and format check pass locally; Linux isn't a merge gate.
**Means:** the coordinator rebases each PR on `main` and runs `scripts/build.ps1` and
`scripts/format.ps1 -Check` on Windows before merging. Linux build breaks are fixed later. The
CI rule in AGENTS.md (both OSes must pass) applies again as soon as Actions runs.

### 2026-11-30 · maintainer · Contract #203 approved (HUD anchors and sizes in ui.h)
**Decision:** the maintainer approved contract [#203](https://github.com/aIIison/client/issues/203):
`Ui` gains `set_hud_element_anchor` and `hud_element_size`, appended, nothing existing changed.
**Means:** the HUD layout editor (#189, PR #202) anchors elements to a corner or edge and snaps
them using their measured sizes. `docs/contracts.md` describes the two calls.

### 2026-11-30 · maintainer · README progress updates hourly
**Decision:** the README progress section shouldn't add a commit for every closed issue or
merge; updating it about once an hour is enough.
**Means:** `.github/workflows/progress.yml` runs hourly and on demand only (#199).

### 2026-11-30 · maintainer · Choice settings use dropdowns
**Decision:** settings with a list of values, such as the resolution, are picked from a dropdown
rather than stepped through one value at a time.
**Means:** #198 (a shared dropdown for every choice row on the game options and settings
screens; the resolution list comes from the display's real modes), after the key binder (#195).

### 2026-11-30 · maintainer · The Steam crash in load tests doesn't block faster loads
**Decision:** the crash seen during the load tests (a fatal assert in Steam's code, reached
from a Steam callback in the game's `client.dll`, after which Steam itself went down) is not
caused by the client, so it doesn't hold up the faster-loads work.
**Means:** #146 (PR #150) is finished without waiting on it. The crash is tracked in #193; the
load test and bench run challenge mode last, where it showed up most.

### 2026-11-30 · maintainer · Faster builds; a live progress view in the README
**Decision:** the build is too slow and should be made faster. The README should show how far
the project is (a percentage and progress visuals) and keep itself up to date as work lands.
**Means:** first-party targets compile their files in parallel with MSVC (`/MP`) and
`scripts/build.ps1` builds independent projects at once (`--parallel`): a clean Windows build
went from about 209 s to 55 s on a 28-core machine; rebuilds after a small change take a few
seconds. Precompiled headers saved only about 5 s more and were left out. #194 adds the README
progress section and the workflow that keeps it current.

### 2026-11-30 · maintainer · Store contract #182 approved
**Decision:** the maintainer approved contract [#182](https://github.com/aIIison/client/issues/182):
the store takes the player's board PBs, and a chamber's PB becomes the better of the local and
the board time, with both also given on their own. Splits, golds and PB history stay local.
**Means:** `data/store.h` gains `board_pb_t`, `set_board_pbs` and two `chamber_stats_t` fields
(append only); `features/boards` pushes the player's board times into the store, and
`features/challenge_mode` reads them from there instead of merging on its own. The main menu's Continue
card, the timer (and with it the ghost and auto-restart) compare against the board PB with no
change in their folders. `docs/contracts.md` describes the new calls.

### 2026-11-30 · maintainer · A HUD layout editor; key binding takes every key, several per action
**Decision:** HUD elements are moved with an easy on-screen editor that snaps and aligns them
(to the screen and to each other), not by typing positions. The key binder must accept every
key, Space and the mouse wheel included, and let one action have several keys.
**Means:** #189 (HUD layout editor with snapping, guides and resolution-proof anchoring) and
#188 (key binding: every key and mouse input binds, several keys per action).

### 2026-11-30 · maintainer · Agents may start Steam; keep working without waiting
**Decision:** when Steam isn't running on the test machine, an agent starts it itself (quietly,
minimised) instead of waiting for the maintainer, and keeps working. Process questions the
docs don't settle (such as how to verify a signature when a tool fails) are the coordinator's
call: pick the best and most efficient way and carry on.
**Means:** AGENTS.md "Testing in the game" says an agent may start Steam with `-silent`; it
still never closes Steam or a game it didn't start. The pause menu (#161) is verified in game
while the client.dll facts wait for REA with a longer analysis timeout.

### 2026-11-30 · maintainer · Mod API 1.1 timer events approved
**Decision:** the maintainer approved contract #169: an append-only mod API 1.1 with start,
split, reset and finish events from the client's challenge mode and fullgame timers (trigger
splits flagged), a call for a timer's live time and a call for a mod's own status line. The
main menu's LiveSplit line stays a published value the menu reads, not an API.
**Means:** #99 (PR #171) implements #169 in `sdk/p2sr_mod.h`, `core/events.h`, both timers and
the mod loader, and builds the LiveSplit bridge on it. First-party mods loading from the
client's own `mods/` folder is its own task, #174.

### 2026-11-30 · maintainer · A client loading screen
**Decision:** a load must never look like a frozen game. The client shows its own loading
screen during every load (map name, progress, badge), drawn by its UI without slowing the load.
**Means:** #172 builds it (and fixes the stock loading screen staying hidden after the stock
front end is hidden); #146 doesn't add one and keeps its load fixes compatible.

### 2026-11-30 · maintainer · Board PBs, coop through a partner, no stock CM popup, a visible cursor
**Decision:** after playing the client, the maintainer asked for four changes:
- the mouse cursor must be visible in every client menu (marked critical);
- a player's PB is their PB on the boards, not only runs set with the client, and the PB
  history per chamber comes from the boards too;
- coop needs the client's own invite-a-partner screens: starting a coop challenge mode map must
  never drop the player into it alone in single player;
- the game's own challenge mode stats popup is hidden, as SourceAutoRecord can do.
**Means:** the cursor fix is in progress (its own bug issue and PR); #166 (board PBs and
history), #168 (coop maps never start in single player, until the lobby exists), #143 (the coop
lobby, with the new criteria in its comments) and #167 (hide the CM stats popup).

### 2026-11-29 · maintainer · Input HUD shows the game's inputs; loads as fast as possible
**Decision:** the input HUD shows the game's own inputs (the `+jump`-style actions), so a
jump bound to the scroll wheel shows like any other jump. Loads (map changes, restarts, save
loads) should be as fast as possible, faster than what SourceAutoRecord achieves if the game
allows it.
**Means:** #145 keeps one-command presses visible and counts every user command of a tick;
#146 measures and cuts load time with new `pending_approval` fixes, possibly with the client's
own loading screen.

### 2026-11-29 · maintainer · Every menu is ours; the stock menus are never needed
**Decision:** the player never has to use a stock Portal 2 menu. The client builds its own
screens for everything the stock front end offered: the challenge mode browser, fullgame (new
game, continue, chapter select), practice, demos, game options (video, audio, controls) and a
coop lobby. The in-game pause menu is the client's own too. `p2sr` keeps starting the game with
`-vulkan` by default.
**Means:** this replaces the "Fullgame screen: Settings and the HUD element only" default from
#98. Each screen is its own task (#92 and new wave 3 issues); a screen that isn't built yet does
nothing rather than show the stock menu.

### 2026-11-29 · maintainer · Three contract changes approved
**Decision:** the maintainer approved the append-only contract changes #109 (a store read for a
chamber's PB history), #126 (UI calls for mod stylesheets and fonts, and the `/p2sr/theme/`
paths) and #132 (a `choice` setting type, so picks from a list such as the fullgame category
are a dropdown instead of typed text).
**Means:** each is implemented in its own PR as its issue describes; nothing existing in the
contract headers changes.

### 2026-11-28 · maintainer · The run badge also reads the game's own settings
**Decision:** in Run mode the badge says the setup is not legal while `sv_cheats` is on or
`host_timescale` isn't 1, and that it is unverified while a server plugin is loaded (SAR
included), on top of the feature table's pending fixes and the native-mod rule. Practice mode
is never shown as legal. (Answer to the question on #96.)
**Means:** `features/run/` reads both cvars on a low-rate check and looks for server
plugins at map loads; `p2sr_status` lists every reason. The client also starts in Run mode on
every start.

### 2026-11-28 · maintainer · Where session and reset stats show
**Decision:** the session attempt stats and where resets happen are shown in the HUD's attempt
element and in the CM browser's chamber detail panel. A per-chamber PB history (progression)
needs a new store read, so it goes through a `contract` issue; the rest of 3.2 doesn't wait for it.
**Means:** #93 provides the numbers (`features/run/`); #92 draws them in the detail panel,
and the HUD's attempt element shows them in #110. The store read is the `contract` issue #109.

### 2026-11-28 · contributor (PortalRex) · Visible test windows for the front-end checks
**Decision:** for #16's checks only, an agent may start a visible Portal 2 window (muted, and
never activated or brought to the front), but only while the person at the computer has been
away for several minutes and isn't running the game.
**Means:** hidden test copies stay the default (`docs/testing.md`). The front-end trims in #16
were checked and timed that way; `docs/re/frontend.md` says what such a window can and can't
show.

### 2026-11-28 · maintainer · Keep the code clean, check it regularly
**Decision:** the code must stay clean and well organized: anything obsolete is removed, not
left behind, and code quality is checked periodically rather than only once.
**Means:** `AGENTS.md` gets the hard rule "Leave it cleaner than you found it" and a "Code health
checks" section: a code-health pass over `main` after every wave or about ten merged feature
PRs, with findings in a `code-health` issue and fixed in small PRs.

### 2026-11-28 · maintainer · Fullgame categories and demos
**Decision:** fullgame attempts are recorded as demos, like CM attempts. The client ships the
main Portal 2 categories listed on speedrun.com. SLA (save/load abuse) categories are left out
for now, or offered only as an experimental option, because menuing is part of the timed run
there and the client replaces the stock menu.
**Means:** task 3.7 (#98) records fullgame demos, ships the main speedrun.com categories, and
keeps any SLA category behind an experimental setting that is off by default.

### 2026-11-28 · maintainer · steam_appid.txt may be rewritten
**Decision:** the game rewriting `steam_appid.txt` in its own folder when it starts outside Steam
(test and bench runs) is acceptable; nothing needs to prevent it. It's the game's own write with
unchanged content, not the client's.
**Means:** no task for it. The rule that the client and its scripts never write into the game
install is unchanged; #83 still moves DXVK's log out of the game folder.

### 2026-11-28 · maintainer · Replace the stock front end, don't patch it
**Decision:** the client replaces Valve's front end instead of trimming it piece by piece. The
stock main menu is stopped from being created or drawn at all, and our own RmlUi menu is the
only one on screen. The intro and the background map are skipped the same way. Hiding single
stock panels (like the workshop buttons in #71) isn't the direction. Every contributor's agents
work from the plan and this log, not from their own interpretation of a task.
**Means:** #16's next trim is hiding the whole stock menu plus showing our main menu (#55) in
the game; `hide_workshop` is removed once that lands. Before starting a task, agents check that
their approach matches `docs/plan.md` and this log, and ask on the issue when it doesn't.

### 2026-11-28 · maintainer · Clean code, shared utils
**Decision:** code should be as clean and direct as possible. Existing helpers are reused rather
than rewritten (a jump encoder was duplicated even though `memory/x86.h` has one), and anything
needed in more than one place becomes a shared util.
**Means:** new hard rule "Reuse before you write" in `AGENTS.md`; duplicated helpers already in
the code are being folded into the shared ones.

### 2026-11-28 · maintainer · Push work early, work as a team
**Decision:** agents push their work early and often so nothing nearly finished is lost when
usage runs out, and other contributors' agents don't rebuild it from scratch. Agents cooperate
like a team: check what others have in progress and build on it.
**Means:** `AGENTS.md` loop: step 2 checks for existing PRs and branches before starting, and
step 6 opens a draft PR after the first commit and pushes WIP at every step and before stopping.

### 2026-11-28 · maintainer · Mod licensing approved
**Decision:** the maintainer and PortalRex, the other current copyright holder, agreed on the
mod licensing draft from #49 as proposed: `sdk/` is MIT-licensed, and the client's GPL-3.0 gets
a section 7 additional permission so a mod that only uses the mod API may use any license.
**Means:** the permission is appended to `LICENSE`, `sdk/LICENSE` holds the MIT text,
`docs/licensing-mods.md` is the final explanation for mod authors, and `README.md`,
`CONTRIBUTING.md` (contributions are made under these terms), `docs/modding.md` and the
`sdk/p2sr_mod.h` comment say so. Closes #49.

### 2026-11-28 · PortalRex · Agents choose their next task
**Decision:** the contributor's agent decides on its own what to work on next (which issue,
whether to wait for a review) instead of asking at the end of each task.

**Means:** AGENTS.md step 9 applies to choosing work too; the agent still stops for the
critical decisions listed there.

### 2026-11-27 · PortalRex · Agents open their own PRs
**Decision:** the contributor's agent pushes its issue branch, opens the PR and marks it ready
by itself once the local build, tests and format check pass, without asking for each one.

**Means:** AGENTS.md steps 5 and 6 still decide when a PR is ready; only the per-PR approval
step on the contributor's side goes away.

### 2026-11-27 · PortalRex · Hidden test launches of the game are allowed
**Decision:** the contributor's agent may start its own copy of Portal 2 to check work in game,
on Windows and under WSL, as long as that copy stays hidden, muted and unfocused beside any game
the contributor is playing, and is closed when the check ends.

**Means:** in-game checks (e.g. `-p2sr_ui_test` captures for #7) run without asking first; the
AGENTS.md "Testing in the game" rules still apply unchanged.

### 2026-11-27 · maintainer · Work autonomously, wait only on critical decisions
**Decision:** the maintainer is often away from the computer. Agents report testable progress
but keep working without waiting for a reply, and only stop for input on critical decisions.

**Means:** AGENTS.md steps 8 and 9: report, then continue; decide non-critical questions from
the docs and sensible defaults and note the choice in the PR; wait only for contract changes,
legality or licensing calls, destructive or hard-to-undo actions, and product decisions the
docs don't cover.

### 2026-11-27 · maintainer · Report testable progress
**Decision:** whenever there is reasonable progress that can be tried by hand, the maintainer
wants to hear about it so they can test it themselves.

**Means:** AGENTS.md step 8: agents tell their human as soon as something new is testable,
with exact steps (what to build or download, launch option, what to do, what to expect).

### 2026-11-27 · maintainer · Portal 2 only for now
**Decision:** the client supports Portal 2 only for now, not Portal Stories: Mel or other mods
with their own client.

**Means:** plan section 1 non-goals lists it. The Mel profile dropped from the p2boost seed (#2)
stays out; `game::profile_t` keeps its shape so one can be added later.

### 2026-11-27 · maintainer · Summaries, not quotes
**Decision:** this log records decisions as neutral summaries. Nobody's exact wording is
copied into the repository, issues or PRs.

**Means:** every earlier entry was rewritten as a summary; the entry format above says so.

### 2026-11-27 · maintainer · Run CI only when necessary
**Decision:** CI should run only when it adds information, to keep waits short and stay within
GitHub's limits.

**Means:** the workflow runs on non-draft PR pushes that change code or build files, on `v*`
tags and on manual dispatch, not on every branch push, docs-only changes or merges to main.
Packaging and artifact upload happen only on tags and manual runs. Agents build, test and
format locally, iterate in draft PRs and push once (AGENTS.md step 6, plan section 8).

### 2026-11-27 · maintainer · Coop with stock players, built-in mtriggers
**Decision:** the client supports coop, and a client player can play with a partner who doesn't
use the client. SAR-style mtriggers are built in with a much easier way to make them, and the
base mtriggers from srconfigs ship with the client in a form that can be updated.

**Means:** coop (CM and fullgame, host and guest) is a goal, and the client stays
network-compatible with a partner on the stock game: everything it adds in coop is local
(plan section 1, "Coop"). Mtriggers become built-in triggers with an in-game editor; the base
set from p2sr/portal2-mtriggers (the srconfigs submodule, Unlicense) ships pinned to a commit and
updates into the user data folder without overwriting the user's own triggers (plan section 1,
"Triggers"). New tasks: 2.11 coop RE (#27), 2.12 triggers core (#28); 3.12 coop and 3.13 trigger
editor and base set are in the plan and get issues with the rest of Wave 3. #3 and #8 gained the
`entity_input`, `portal_placed` and `cm_flags` events and coop fields in `game_state`.

### 2026-11-27 · maintainer · The client never modifies game files
**Decision:** the client doesn't modify the game install. Everything lives outside the game or
happens at runtime.

**Means:** nothing in the Portal 2 install is written, replaced or deleted, by the client, its
scripts or an agent. Binaries live in the client's own folder, user data (config, store, mods,
demos, cache) in the user data folder; every change to the game is made at runtime in memory.
The optional DXVK upgrade loads from the client folder instead of replacing the game's DLL.
`scripts/install.ps1` installs into the client folder. Updated: plan section 2 ("The game
install is never modified"), section 3 (DXVK upgrade), section 4 (mod folder), AGENTS.md hard
rules, CONTRIBUTING.md, issues #6, #9, #13, #16, #23.

### 2026-11-27 · maintainer · In-game tests run in the background; record every decision
**Decision:** in-game testing must never interrupt the person using the computer: it runs in
the background and never locks the cursor. Every instruction the maintainer gives is recorded
so other contributors and their agents know it, and their agents record theirs too.

**Means:** agents test the game off-screen or unfocused, never take the mouse, keyboard or
focus, and read results from logs (AGENTS.md, "Testing in the game"). New task 1.8 (#26)
builds a background game test runner. This file exists, and every agent records its human's
decisions here (AGENTS.md hard rule, plan section 8).

### 2026-11-27 · maintainer · Merge the skeleton and continue
**Decision:** merge the task 0.1 PR once CI is green and carry on with Wave 0.

**Means:** PR #25 merged after CI passed on both OSes; Wave 0 work continues in parallel.

### 2026-11-27 · maintainer · Leaderboards and watching runs inside the client
**Decision:** the CM leaderboards are part of the client, including watching runs from the
board. The new boards are at preview.portal2.sr, the old ones at board.portal2.sr. Once the
plan covers this, implementation starts.

**Means:** plan section 5 and tasks 2.10 and 3.11. The new boards' API is at
`preview.portal2.sr/api/v1`; the old boards are the fallback. Implementation started.

### 2026-11-27 · maintainer · Mods
**Decision:** the client is modular. It ships everything speedrunning needs, and users can write
their own mods that interface cleanly with it and distribute them without them being part of
the client.

**Means:** plan section 4: content mods and native mods over a versioned C API
(`sdk/p2sr_mod.h`), loaded from their own folder, distributed by their authors. Tasks 1.7, 2.9,
3.10. Mod SDK licensing waits on the maintainer (#20).

### 2026-11-27 · maintainer · Windows and Linux, performance, Vulkan, REA
**Decision:** the client runs on Windows and Linux and is as fast as possible. p2boost (Vulkan
renderer via DXVK) is the inspiration and may be copied, keeping in mind its fixes aren't
verified yet. All reverse engineering uses REA.

**Means:** both OSes in CI from day one; Vulkan (`-vulkan`, DXVK) is the only renderer;
p2boost may be copied; its performance fixes ship as `pending_approval` until verifiers approve
them; all reverse engineering goes through REA with a note per signature. Plan sections 2, 3, 6.

### 2026-11-27 · maintainer · Name and visibility
**Decision:** the repository is called `client`, the product "P2SR Client", and the repository
is private for now.

**Means:** repository `aIIison/client`, product name "P2SR Client".

### 2026-11-27 · maintainer · Plan, repo and multi-agent process
**Decision:** write a plan and open a GitHub repository, with a process built to finish as
quickly as possible using many agents, open to contributors using their own AI models. Code
style follows p2boost; the mockups live in the repository.

**Means:** `docs/plan.md` (waves, contracts, one issue per agent), `AGENTS.md`, issue
templates, `docs/style.md` following p2boost, mockups in `docs/mockups/`.

### 2026-11-27 · maintainer · Mockups
**Decision:** make visual mockups of the client.

**Means:** the main menu, CM browser and HUD mockups in `docs/mockups/`.

### 2026-11-27 · maintainer · A real client, loaded before the engine, professional look
**Decision:** the client isn't a launcher app or a server plugin. It loads with the game right
away, and it looks professional, never like a game cheat.

**Means:** our boot binary loads the core before the engine (plan section 2, "How it loads");
no launcher app, no server plugin, no injector. The UI follows the mockups' calm, professional
style.

### 2026-11-27 · maintainer · The goal
**Decision:** a custom Portal 2 client for speedrunning, mainly Challenge Mode with fullgame
supported: a lean version of the game with everything unnecessary removed, plus the features
speedrunners need (in the spirit of SAR, not copied from it), user friendly, fast and clean.

**Means:** plan section 1. Challenge Mode first, fullgame supported; a lean front end; SAR-like
features written from scratch (SAR is reference only, AGENTS.md).

# Changelog

What changed for players in each release, newest first. Keep it short: one line per change a
player would notice, grouped as **New**, **Changed** and **Fixed**. Internal work (refactors,
tests, docs) isn't listed. Whoever cuts a release writes its section from the PRs merged since
the last tag, before tagging (docs/releasing.md, "Cutting a release"); the release notes start
with it, and a tag without a section fails the release.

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

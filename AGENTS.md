# Working on P2SR Client with an AI agent

This file is for any AI coding agent (Claude, Codex, Gemini, Cursor, Copilot, …) and the
human running it. Read it fully before touching anything. `CLAUDE.md` and
`.github/copilot-instructions.md` point here, so this is the only source of truth.

## Read first, every time
1. [docs/plan.md](docs/plan.md): what we're building, the waves, the architecture.
2. [docs/style.md](docs/style.md): code style. Its "Readable code" section is the default for
   everything you write.
3. `docs/contracts.md`: the shared interfaces.
4. [docs/decisions.md](docs/decisions.md): new decisions in full, then a short index of every
   decision still in force, by area. It overrides older wording anywhere else. When your issue
   touches an area, open the full entries its lines link to in
   [docs/decisions-archive.md](docs/decisions-archive.md); don't read the whole archive.
5. [docs/map.md](docs/map.md): what lives where, what runs when, and where to add something.
6. The GitHub issue you're working on. It is your spec.

The plan and the decisions log set the direction; an issue narrows it to one task. If the
approach you'd pick for an issue doesn't match the plan's direction (for example patching a
stock feature piece by piece where the plan replaces it), stop and ask on the issue first.

## The loop
1. **Pick** an open issue labelled `agent-ready` and not `blocked` or `in-progress`.
   Prefer the lowest wave. Filter by what you can verify: `headless` if you have no Portal 2,
   `os:linux` / `os:windows` for your platform, and skip `needs-re` unless your agent has REA.
2. **Claim** it: assign yourself and add `in-progress` (`gh issue edit <n> --add-assignee @me --add-label in-progress`).
   Before you start, look for work that already exists: open and draft PRs, branches named
   `<n>-…` and comments on the issue (`gh pr list --search <n>`, `git branch -r | grep <n>`).
   If someone else's half-done work is there, continue it on their branch or ask them on the
   PR; never redo it from scratch.
3. **Branch** from up-to-date `main`: `<issue-number>-<short-slug>`, e.g. `12-cm-timer-core`.
   Running several agents on one machine? Give each its own worktree:
   `git worktree add .claude/worktrees/12 -b 12-cm-timer-core`. Worktrees live there, inside the
   repository (gitignored), never as new folders next to it.
4. **Stay in scope.** Each issue lists the folders you may touch. Don't edit anything else.
   If you truly must, stop and comment on the issue first.
5. **Build and format** before you mark a PR ready, and leave the unit tests to CI:
   `pwsh scripts/build.ps1 -SkipTests` (configures and builds for your OS), then
   `pwsh scripts/format.ps1 -Check` (layout, and the rules of docs/style.md a script can judge).
   On Windows, `python scripts/lint.py` shows clang's warnings for the files you changed, which
   would fail the Linux build.

   **Run only what could find a problem with this change.** When in doubt between two rows, take the smaller:

   | What changed | What to run |
   |---|---|
   | docs | nothing |
   | comments | the format check |
   | tests only, a rename, a row, a text, a condition, a refactor that does the same as before | one local build, the format check, and one CI run, which has the unit tests |
   | hooks, signatures, gameplay, build files, code for the OS you can't build, a new feature | that, and the game run the issue asks for |

   CI runs the unit tests on both OSes, so don't run them all on your own PC too; one you are writing or fixing, run by
   its name. Windows **and** Linux must pass. Docs and comments need no CI run: put `[skip ci]` in the last commit's
   message and merge. Never run anything a second time that already passed on the same code.
6. **Open a draft PR early and push often.** After your first real commit, push the branch and
   open a draft PR that says `Closes #<n>` and fills in the template, with a short
   **Status / what's left** section at the top that you keep current. Push a WIP commit at every
   meaningful step, and always before you might stop (usage limit, end of session), so nothing
   that's almost done exists only on your machine and another agent can pick it up. One issue
   per PR, kept small. CI doesn't run on drafts, so pushing to one costs nothing. Mark it ready
   (`gh pr ready`) once the checks of step 5 pass. If a player would notice the change, add its line to `CHANGELOG.md`,
   under **Unreleased**. If it needs CI, wait for that one run and don't poll it in a loop.
7. **Verify** against the issue's acceptance criteria and say exactly how you verified each one,
   on which OS. If something needs the game and you couldn't run it, say so plainly. Never claim
   untested behavior.
8. **Tell your human when there's something to try.** When your work (or a merge) makes
   something new testable by hand, such as the game booting through `p2sr`, a screen in
   `ui_sandbox` or a feature in game, tell them right away with exact steps: what to build or
   download, the launch option, what to do and what they should see. Then keep working; don't
   wait for their reply.
9. **Keep going on your own.** Your human is often away from the computer. Don't stop to ask
   about things you can decide from the plan, the issue, the style guide or sensible defaults:
   pick, note the choice in the PR, and continue. Only wait for an answer on something
   critical: a change in what a contract promises, a legality or licensing call, anything destructive or hard to
   undo, or a real product decision the docs don't cover.

## Hard rules
- **Readable by people.** Code that works but is cramped, clever or hidden in lambdas isn't done
  ("Written well the first time", below).
- **Leave it cleaner than you found it.** When your change makes something obsolete (a
  workaround, a helper, a comment saying "until #N lands", a doc section, a CMake entry), delete
  it in the same PR. Keep each area organized: code lives in the folder its kind belongs to, and
  a file that grows a second concern gets split.
- **Reuse before you write.** Before writing a helper (an x86 encoding, a page protection
  change, a pattern scan, a string, path or JSON routine), search `util/` (including `util/memory/`), `os/`, `engine/`
  and the area you're in for one that exists, and use it. If you need something in two places,
  make it one shared util in the lowest layer that fits instead of copying it. Write the
  simplest, most direct code that does the job.
- **Contracts.** A refactor that behaves the same may change a header listed in `docs/contracts.md`: do it in the
  same PR, with everything that uses it and its section there, and leave no old way beside the new one. A change in
  what the header promises needs an approved issue labelled `contract` first. The mod API is stricter (below).
- **Windows and Linux.** No `#ifdef _WIN32` outside `src/os/`. No MSVC-only constructs outside
  `src/os/`. Calling conventions have MSVC's names on both (`os/abi.h`). Signatures are added for both OSes, or
  for one OS with a linked port issue labelled for the other.
- **Performance.** The client is nowhere slower than the stock game, and nothing makes a frame hitch: either is a bug.
  Nothing on the per-frame path allocates, locks, touches disk or formats
  strings that aren't shown. Disabled features cost nothing. PRs labelled `performance` include
  before/after `scripts/bench.ps1` numbers: one short bench session, and none for a fix the
  maintainer already vouches for. When a refactor that somebody asks for would be measurably slower, tell them before
  you do it: a prediction from the code is enough.
- **Vulkan only.** Render code targets the `-vulkan` renderer (DXVK) on both OSes. Don't add
  native D3D9 or OpenGL renderer paths.
- **No leaked Valve source.** Never copy from, paraphrase or consult leaked Source engine code
  (e.g. the 2018 CS:GO / 2020 TF2 leaks). Use only public SDK headers (Source SDK 2013, Alien Swarm
  SDK), REA-based reverse engineering, and p2boost. A PR found using leaked code is reverted.
- **SAR is reference only.** SourceAutoRecord is GPL-3.0 like us, but don't copy code from it.
  Learn from it, then write our own in our style.
- **p2boost may be copied.** It is the same author's GPL-3.0 project and the intended source for
  `memory/`, `engine/` and the performance fixes. Code taken from it is ours to rewrite: it follows
  `docs/style.md` like everything else, does the same as before, and reaches Linux through `os/`.
- **Features don't hook.** Signature scans and hooks live in `engine/`, `platform/`, `fixes/` and
  `frontend/` only. What they look for is declared once, for both OSes, with the game class it belongs
  to (docs/style.md, "The game's functions in one place"). A feature that needs something from the game
  asks for an event or getter there, through an issue.
- **The mod API is a public promise.** `sdk/p2sr_mod.h` is append-only within a major version.
  Never reorder, remove or change a published function or struct field. Mods get no hook or
  signature-scan access through the API.
- **Players never need the console.** Everything a player uses gets a menu control (a settings row,
  a button or a key bind). `p2sr_*` commands are for development, tests and scripts; help text never
  tells a player to type one.
- **One look, no pops.** Every screen formats numbers, times and text the same way, through the
  shared formatters and theme components (docs/style.md, UI). Nothing in the UI pops: anything that
  appears, disappears, moves or changes size fades or tweens, and costs nothing per frame when
  still.
- **Run mode is sacred.** Anything that changes gameplay (savestates, noclip, teleports,
  timescale, trigger edits) is `practice_only` in the feature table. Anything not yet approved
  by verifiers (e.g. modpacks) is `pending_approval`.
- **Fail closed.** If a signature isn't found, the feature stays off and reports why in
  `p2sr_status`. It never crashes the game. The same goes for a mod that fails to load.
- **Never modify the game install.** The client, its scripts and you never write, replace or
  delete anything in the Portal 2 folder: no copied builds, no swapped DLLs, no edited configs.
  Everything happens at runtime, in memory, and the client's own files live in its own folder and
  the user data folder (plan section 2, "The game install is never modified"). The one exception:
  when the player's own `record` writes a demo into the game folder, the client appends that
  demo's signature to the file once the engine has closed it. Nothing else there is touched.
- **The wiki only says what the screen can't.** The player guide is the repository's GitHub wiki
  (https://github.com/aIIison/client/wiki), not a folder here. The client explains itself: what a switch or a button does
  stands in its own text. A PR touches the wiki only when a player couldn't work the change out from the screen
  (it surprises, needs a decision or has an order), or when a page is wrong now.
  - **Limits:** 600 words and two pictures a page, 4,500 words in all (`wc -w *.md`). Short sentences, "you", the result
    first, no history, nothing about how it works inside.
  - **To edit it:** clone `https://github.com/aIIison/client.wiki.git`, change the page (`<Page-name>.md`; pictures in
    `images/`, of the newest client, from a hidden game or `ui_sandbox`, never with a player's friends or files), push
    to its default branch, and say in the PR which pages changed. Link a page as `<Page-name>`, not as a file path.
    Delete a picture that no page uses any more.
- **Write down what your human says.** Any instruction, preference or decision your human gives
  you about the project goes into `docs/decisions.md` in your PR, as a full entry under "New
  entries": date, who, a neutral summary in your own words (never their exact wording) and what
  it changes. A later cleanup moves it to the archive and leaves an index line. Don't keep
  project rules only in your own memory.
- **No secrets, no binaries.** Don't commit game files, `.dem` files, builds, REA evidence
  bundles, or anything from your local Portal 2 install. Third-party code is vendored only
  through a dedicated issue.

## Testing in the game
The person running you is usually using the same computer. In-game testing must never get in
their way.
- **Never interrupt the user (hard rule).** Tests and tools (the game, `ui_sandbox`,
  any helper) never show a window on the user's desktop, never take the focus, and never read,
  move or capture their mouse or keyboard. On Windows `game_test.ps1` runs the game
  on a desktop of its own that is never shown, and ends it if a window of it ever reaches the
  user's desktop or foreground; `ui_sandbox` captures use `--hidden` (implied by `--screenshot` and `--record`); `ui_sandbox --help` lists its flags, and an unknown flag errors out without a window.
  `-SameDesktop` is only for a check that truly needs exclusive fullscreen or an unfocused game.
  Benchmarks are the one exception (next point).
  Anything new that starts a process or opens a window follows the same rule.
- **Measure in front, at full speed.** Whatever measures performance (frame rate, frame times, latency) never runs hidden: it
  passes `-FullSpeed` (`bench.ps1` and `latency_bench.ps1` do), which shows the game in front at a player's priority. Only a
  test whose result doesn't depend on performance is hidden. Build and test nothing else meanwhile.
- **Keep it lean.** Test just enough to show the change works: unit tests, plus one hidden game
  run per acceptance check. Rerun once only when a known flaky crash (#193) killed the run. No
  repeated run series, long benchmarks or investigations beyond the issue.
- Start the game through `scripts/game_test.ps1`: windowed, small, started without focus
  (`-windowed -noborder -w 640 -h 360 -novid`), never brought to the front. On Linux, run it under a headless or nested compositor (e.g. `gamescope --backend headless`).
- Never take the mouse or keyboard: no computer-use, input injection, focus stealing or cursor
  capture on the user's desktop. Drive the game through console commands, `-p2sr_test` scripts
  and the net console, and read results from logs (`-condebug`, our log), not screenshots of their screen.
- Close the game you started when the test ends, and never close a game you didn't start.
- `game_test.ps1` and `bench.ps1` make sure Steam is running and signed in before every game
  start: they start it minimised (`-silent`) when it isn't and wait for it. Never close or
  restart a Steam you didn't start.
- Leave nothing on the disk: outputs go under your worktree and are deleted before you report.
- If a check truly needs a human to look or play, stop and ask in the issue or chat instead.

## Reverse engineering: use REA
All binary analysis of Portal 2 (engine, client, server, launcher, shaderapivk, DXVK, on both
OSes) is done with **REA** (Reverse Engineer Anything): the `rea` MCP server and the
`reverse-engineer-anything` skill.
- Tasks that need it are labelled `needs-re`. If your agent has no REA access, pick another task.
- Every signature, offset and vtable slot you add gets a note in `docs/re/<topic>.md`: module,
  function, the signature for each OS, how you found it, and a summary of REA's evidence.
  A signature without a note doesn't merge.
- Use the Linux binaries (which keep symbols in some modules) to name functions, then let REA's
  cross-binary compare find the Windows counterpart, and the other way round.
- Export REA evidence bundles to `research/rea/` (gitignored) so you can attach or share them
  if a reviewer asks.

## Written well the first time
There are no clean-up passes afterwards, so each PR is clean when it lands. `format.ps1 -Check` finds
what a script can; the rest is yours. Before you mark a PR ready, read every file you changed from top to bottom as someone who has never seen it, and fix
whatever makes you stop:
- It reads like English and has air in it: docs/style.md, "Readable code".
- Nothing is there twice, and nothing obsolete is left: code, comments, docs, CMake entries.
- Everything is in the folder its kind belongs to ([docs/map.md](docs/map.md)).
- You find these yourself. The human shouldn't have to point at them.

Reviewers send back a PR that isn't readable, however correct it is.

## When the spec is wrong or missing
Don't guess and don't widen your scope. Comment on the issue, or open a new issue labelled
`question`, then either continue with the part that is clear or pick another task.

## Writing new issues (for maintainers and planning agents)
Use the **Task** issue template. A task is ready for an agent only when it states:
- **Goal**: one paragraph.
- **Scope**: the exact folders and files it may create or edit.
- **Consumes / provides**: which contracts it uses and which it implements.
- **Acceptance criteria**: checkable, ideally by a unit test.
- **Verification**: `headless` (unit tests, `ui_sandbox`) or `needs-game` (exact in-game steps).
- **OS coverage**: `os:both`, `os:windows` or `os:linux`.
- **Depends on**: linked issues. Keep `blocked` on it until they're merged.

Two open tasks must never share a scope folder.

## Useful commands
```powershell
gh issue list --label agent-ready --label headless --search "no:assignee -label:blocked"
gh issue edit <n> --add-assignee @me --add-label in-progress
git worktree add .claude/worktrees/<n> -b <n>-<slug>
gh pr create --fill --body "Closes #<n>"
```

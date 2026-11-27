# Working on P2SR Client with an AI agent

This file is for any AI coding agent (Claude, Codex, Gemini, Cursor, Copilot, …) and the
human running it. Read it fully before touching anything. `CLAUDE.md` and
`.github/copilot-instructions.md` point here, so this is the only source of truth.

## Read first, every time
1. [docs/plan.md](docs/plan.md): what we're building, the waves, the architecture.
2. [docs/style.md](docs/style.md): code style. Matches p2boost exactly.
3. `docs/contracts.md`: the frozen shared interfaces. It is written by task 0.3 and doesn't
   exist before Wave 0 lands.
4. The GitHub issue you're working on. It is your spec.

## The loop
1. **Pick** an open issue labelled `agent-ready` and not `blocked` or `in-progress`.
   Prefer the lowest wave. If you have no Portal 2 install, pick one labelled `headless`.
2. **Claim** it: assign yourself and add `in-progress` (`gh issue edit <n> --add-assignee @me --add-label in-progress`).
3. **Branch** from up-to-date `main`: `<issue-number>-<short-slug>`, e.g. `12-cm-timer-core`.
   Running several agents on one machine? Give each its own worktree:
   `git worktree add ../client-12 -b 12-cm-timer-core`.
4. **Stay in scope.** Each issue lists the folders you may touch. Don't edit anything else.
   If you truly must, stop and comment on the issue first.
5. **Build, test, format** before every push:
   `scripts/build.ps1`, then `ctest --preset release`, then `scripts/format.ps1 -Check`.
6. **Open a PR** that says `Closes #<n>`, fills in the template, and stays small.
   One issue per PR.
7. **Verify** against the issue's acceptance criteria and say exactly how you verified each one.
   If something needs the game and you couldn't run it, say so plainly. Never claim untested
   behavior.

## Hard rules
- **Frozen contracts.** Never change a header listed in `docs/contracts.md` inside a feature PR.
  Open an issue labelled `contract` describing the change and wait for approval.
- **No leaked Valve source.** Never copy from, paraphrase or consult leaked Source engine code
  (e.g. the 2018 CS:GO / 2020 TF2 leaks). Use only public SDK headers (Source SDK 2013, Alien Swarm
  SDK), our own reverse engineering, and p2boost. A PR found using leaked code is reverted.
- **SAR is reference only.** SourceAutoRecord is GPL-3.0 like us, but don't copy code from it.
  Learn from it, then write our own in our style.
- **Features don't hook.** Signature scans and hooks live in `engine/` and `platform/` only.
  A feature that needs something from the game asks for an event or getter there, through an issue.
- **Run mode is sacred.** Anything that changes gameplay (savestates, noclip, teleports,
  timescale, trigger edits) must be marked not-allowed-in-Run-mode in the feature table.
- **Fail closed.** If a signature isn't found, the feature stays off and reports why in
  `p2sr_status`. It never crashes the game.
- **No secrets, no binaries.** Don't commit game files, `.dem` files, builds, or anything from
  your local Portal 2 install. Third-party code is vendored only through a dedicated issue.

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
- **Depends on**: linked issues. Keep `blocked` on it until they're merged.

Two open tasks must never share a scope folder.

## Useful commands
```powershell
gh issue list --label agent-ready --label headless --search "no:assignee"
gh issue edit <n> --add-assignee @me --add-label in-progress
git worktree add ../client-<n> -b <n>-<slug>
gh pr create --fill --body "Closes #<n>"
```

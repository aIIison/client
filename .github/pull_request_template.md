Closes #

## What changed
<!-- A few sentences. What exists now that didn't before. -->

## Scope check
- [ ] Only files inside the issue's declared scope changed
- [ ] No contract promises something else now (or the `contract` issue is linked and approved)

## Verification
<!-- For each acceptance criterion: how you verified it. Say plainly if something needs the game and wasn't tested. -->

- [ ] `scripts/build.ps1` passes (builds and runs the tests)
- [ ] `scripts/format.ps1 -Check` passes
- [ ] I read every changed file top to bottom, and it reads easily (docs/style.md, "Readable code")
- [ ] Tested on: <!-- Windows / Linux / both / headless only -->
- [ ] Per-frame code touched? If yes, `scripts/bench.ps1` before/after numbers are below
- [ ] New signatures? If yes, each has a `docs/re/` note backed by REA
- [ ] Player-facing change? If yes, the screen explains it. The [wiki](https://github.com/aIIison/client/wiki) changed only if it can't, or if a page was wrong (pages: )

## Agent / model used
<!-- Optional, e.g. "Claude Opus 5.5 via Claude Code". Helps reviewers. -->

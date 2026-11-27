# Contributing

Thanks for helping build P2SR Client. Most of the work is done by people running their own AI
coding agents in parallel. The process below keeps that fast and conflict-free.

## Quick start
1. Ask for access. The repository is private.
2. Read [docs/plan.md](docs/plan.md), [docs/style.md](docs/style.md) and [AGENTS.md](AGENTS.md).
3. Pick an `agent-ready` issue from the lowest open wave and claim it.
4. Point your agent at the issue. `AGENTS.md` tells it everything else.
5. Open a small PR that closes exactly one issue.

## Requirements
- Windows, Visual Studio 2022 (Desktop C++ workload), CMake 3.24 or newer, PowerShell.
- Portal 2 only for `needs-game` tasks. Most tasks are `headless`.

## Build
These scripts arrive with Wave 0 task 0.1.
```powershell
./scripts/build.ps1
ctest --preset release
./scripts/format.ps1 -Check
```

## Pull requests
- One issue per PR, and stay inside the issue's declared scope.
- CI must be green: format check, build and tests.
- Describe how you verified each acceptance criterion. If you couldn't test in-game, say so.
- Commit messages follow [docs/style.md](docs/style.md#commits): short imperative sentence, no
  trailing period, no type prefixes.

## Changing shared interfaces
Headers in `docs/contracts.md` are frozen. To change one, open an issue labelled `contract`
explaining what and why, and wait for a maintainer to approve it before writing code.

## Questions
Open an issue labelled `question`.

# Contributing

Thanks for helping build P2SR Client. Most of the work is done by people running their own AI
coding agents in parallel. The process below keeps that fast and conflict-free.

## Quick start
1. Ask for access. The repository is private.
2. Find your way in the code with [docs/map.md](docs/map.md).
3. Read [docs/plan.md](docs/plan.md), [docs/style.md](docs/style.md) and [AGENTS.md](AGENTS.md).
4. Pick an `agent-ready` issue from the lowest open wave and claim it.
5. Point your agent at the issue. `AGENTS.md` tells it everything else.
6. Open a small PR that closes exactly one issue.

## Requirements
- **Windows:** Visual Studio 2022 (Desktop C++ workload, with its default C++ CMake tools, which
  bring Ninja), CMake 3.24 or newer, PowerShell 7 (`pwsh`).
- **Linux:** Clang (or GCC) with 32-bit multilib support, Ninja, CMake 3.24 or newer, PowerShell 7 (`pwsh`).
- Portal 2 only for `needs-game` tasks. Most tasks are `headless`.
- REA (Reverse Engineer Anything) for `needs-re` tasks.

## Build
The scripts work the same on both OSes. `build.ps1` picks the preset for your OS
(`vs2022-x86` or `linux-x86`, both Ninja), builds and runs the tests; pass `-Configuration Debug`
for a debug build. On Windows it sets up Visual Studio 2022's x86 build environment itself, so a
plain terminal works.
```powershell
pwsh scripts/build.ps1
pwsh scripts/format.ps1 -Check
pwsh scripts/install.ps1
```

`install.ps1` copies the client into its own folder (never into the game) and adds the desktop and
Start menu shortcuts (applications menu entries on Linux) that start it. `-NoShortcuts` skips
them; `-Uninstall` removes the shortcuts and the client folder.

## Writing mods instead
If what you want isn't something every speedrunner needs, it probably belongs in a mod, not in
the client. Start with [docs/modding.md](docs/modding.md).

## Pull requests
- One issue per PR, and stay inside the issue's declared scope.
- The format check, build and tests pass. CI runs only for changes that need it ([AGENTS.md](AGENTS.md), step 5).
- Describe how you verified each acceptance criterion. If you couldn't test in-game, say so.
- Commit messages follow [docs/style.md](docs/style.md#commits): short imperative sentence, no
  trailing period, no type prefixes.

## Changing shared interfaces
Headers in `docs/contracts.md` are frozen. To change one, open an issue labelled `contract`
explaining what and why, and wait for a maintainer to approve it before writing code.

## License of contributions
By contributing you agree that your work is licensed under the GPL-3.0 with the additional
permission for mods at the end of [LICENSE](LICENSE), and that anything you add to `sdk/` is also
under the MIT license in [sdk/LICENSE](sdk/LICENSE). See
[docs/licensing-mods.md](docs/licensing-mods.md).

## Questions
Open an issue labelled `question`.

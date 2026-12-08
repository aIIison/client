# Releasing

Testers install the client from a package instead of building it (#384). Packages are built by
CI from a version tag and attached to a draft GitHub release that a maintainer checks and
publishes.

## The version

The version has one source: the tag. Tag `v1.2.3` builds version `1.2.3`; a suffix makes a
pre-release (`v0.2.0-rc.1`). The release workflow hands it to CMake as `P2SR_VERSION`, which
refuses anything that isn't `<number>.<number>.<number>` with an optional `-suffix`. Any other
build (a PR, a local build) is `0.0.0-dev.<commit count>+<short hash>`, with `.dirty` when tracked
files have changes (`cmake/version.cmake`, worked out on every build; plain `0.0.0-dev` outside a
git checkout); set `P2SR_VERSION` in the environment (or pass
`-DP2SR_VERSION=...` to CMake) to build a given version locally.

The version is compiled in (`core/version.h`) and shows in `p2sr_status`'s first line, on the main
menu, in *Settings > About*, in the client's HTTP User-Agent and to mods (`m_client_version`). The
build also writes it to `version.txt` next to the binaries, which names the packages. The boot
binary refuses a core from another version, so a half-updated install says so instead of
crashing.

## What a package holds

| File | What |
|---|---|
| `p2sr-client-<version>-win32.zip` | `p2sr.exe`, `p2sr_core.dll`, `ui/`, `triggers/`, `mods/`, `dxvk/` (DXVK 3.0.2's `d3d9.dll` with its zlib license, #383), `saves/` (the approved Vault and Container Ride saves, #398), `version.txt`, `README.md`, `LICENSE.txt`, `THIRD_PARTY_NOTICES.md`, `p2sr.png`, `install.ps1` and `Install.cmd` |
| `p2sr-client-<version>-linux-x86.tar.gz` | the same for Linux (`p2sr`, `p2sr_core.so`, `saves/` too), without `dxvk/` (#389), with `install.sh` in place of `install.ps1` and `Install.cmd`; a tarball, so `p2sr` and `install.sh` stay executable |
| `p2sr-sdk-<version>.zip` | `sdk/`, the example mods `hud_theme` and `hud_value`, `docs/modding.md` and `docs/licensing-mods.md` |
| `SHA256SUMS.txt` | every file's SHA-256, for `sha256sum -c SHA256SUMS.txt` |

`Install.cmd` runs `install.ps1` from the extracted package: it copies the client into
`%LOCALAPPDATA%\Programs\P2SR Client` (an update replaces the old files in place), unblocks the
downloaded files and adds a desktop shortcut and a Start menu folder (the client, its safe mode
and its uninstaller, `Uninstall.cmd`, which it writes into the client folder). On Linux,
`install.sh` copies the package into `~/.local/share/p2sr-client` and adds the applications menu
entries. Neither writes anything to the game folder or to Steam, and both refuse a destination
inside the Portal 2 install. The same `install.ps1` installs a build from the repository
(`scripts/install.ps1`; on Linux it calls `install.sh` for the entries).

`scripts/package.ps1` makes the packages from a build into `out/`; nothing it makes is committed.

## How players hear about a release

The client checks for a newer release itself (#385, `features/update_check/`). At most once a day,
on the leaderboard's network worker, it reads `update_check::releases_url` (GitHub's
`releases/latest` for this repository), sending only the `P2SR-Client/<version>` User-Agent, and
compares the release's `tag_name` with its own version by semver precedence. A newer one shows
one quiet toast per version and a line in *Settings > About* with a button that opens the
release's `html_url` in the browser. It never downloads or installs anything. The answer is kept
in `<user data>/update_check.json`, so the line still shows offline. A request that fails
(offline, or the 404 GitHub answers while the repository is private) counts as the day's check,
shows no toast, and the About line says the releases couldn't be reached. `releases/latest`
skips pre-releases, so only published releases are announced. A development build (`0.0.0-dev…`)
never asks, and *Settings > General > Updates > Check for updates* turns the check off. When releases move
to a public endpoint, change `releases_url`; the answer needs `tag_name` and `html_url`.

## Cutting a release

1. Make sure `main` has what should ship and its CI passed.
2. Optional dry run: *Actions > Release > Run workflow*, with the version to try. It builds and
   tests on both OSes, packages both and uploads the release's files and notes as the
   `release-dry-run-<version>` workflow artifact. Nothing is published.
3. Tag `main` and push the tag:
   ```
   git tag v0.2.0 origin/main
   git push origin v0.2.0
   ```
4. The *Release* workflow builds, tests and packages both OSes and makes a **draft** release for
   the tag with the packages, `SHA256SUMS.txt` and install notes (a pre-release when the version
   has a suffix).
5. Open the draft under *Releases*, download the Windows zip, install it and boot the game once.
   Edit the notes if needed, then *Publish release*.

A tag whose build fails makes no release: fix it on `main`, delete the tag
(`git push origin :refs/tags/v0.2.0`, `git tag -d v0.2.0`) and tag again.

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

## The demo signing key

Every demo the client records ends with a seal (#980, `src/features/demos/stamp_format.h`): the
stamp fields (the build, the run badge's worst level and its reasons, test mode, the native
mods), an Ed25519 signature over them and over the SHA-256 of the demo before them, then
SourceAutoRecord's CRC-32 frame as before. A release build signs with the **release key**; any
other build signs with a development key whose seed is the SHA-256 of public text
(`demo_signature.cpp`), so its demos read "development build" and never count as signed.

- The private key never goes in the repository. The release workflow reads it from the
  repository secret `P2SR_DEMO_SIGNING_KEY` (the 32-byte Ed25519 seed as 64 hex digits) for tag
  builds only, and `cmake/demo_key.cmake` compiles it in masked (each byte XORed with a mask
  drawn at configure time) as the generated `p2sr_demo_key.h`. A dry run doesn't get it.
- The public key is committed: `release_public_key` in `src/features/demos/demo_signature.cpp`.
  Until it is set, no demo verifies as a release build's.
- A tag build without the secret stops at *Check the demo signing key*. A tag build whose secret
  doesn't match the committed public key fails the tests (`demos stamp signature`), so a release
  can't ship signing with a key nobody can check.

**Be honest about what this buys.** The key ships inside every release binary; masking only keeps
it from being one plain run of bytes. Someone determined can dig it out and sign an edited demo.
It stops casual editing (changing a byte, or re-computing the CRC after an edit), the same limit
SourceAutoRecord's signature has.

### Making the key (once, by a maintainer)

On a machine you trust, in Git Bash (Git for Windows ships `openssl` and `xxd`) or any Linux
shell, outside the repository:

1. Make the key pair:
   ```
   openssl genpkey -algorithm ed25519 -out p2sr-demo-signing.pem
   ```
2. Print the private seed, the value of the secret (keep it out of shell history and chat):
   ```
   openssl pkey -in p2sr-demo-signing.pem -outform DER | tail -c 32 | xxd -p -c 64
   ```
3. Print the public key, 64 hex digits:
   ```
   openssl pkey -in p2sr-demo-signing.pem -pubout -outform DER | tail -c 32 | xxd -p -c 64
   ```
4. Add the secret: *Settings > Secrets and variables > Actions > New repository secret*, name
   `P2SR_DEMO_SIGNING_KEY`, value the 64 digits from step 2. Or, from the shell, pipe step 2's
   command into `gh secret set P2SR_DEMO_SIGNING_KEY --repo aIIison/client` so the value never
   shows on screen.
5. Commit the public key: set `release_public_key` in `src/features/demos/demo_signature.cpp`
   to the 64 digits from step 3, in a PR of its own.
6. Keep `p2sr-demo-signing.pem` offline (a password manager or an encrypted drive), never in the
   repository or a shared folder. The next tag build signs with it; `p2sr_demo_verify` on a demo
   from that release says "signature: valid (release build)".

**Changing the key** (if it leaks): make a new pair, replace the secret and the committed public
key. Demos signed with the old key then read "invalid"; keep a list of old public keys in
`trusted_keys( )` first if they should still verify.

## Cutting a release

1. Make sure `main` has what should ship and its CI passed, and that the demo signing key is set
   up (above).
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

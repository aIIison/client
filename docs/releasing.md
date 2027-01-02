# Releasing

Players install the client from a package instead of building it (#384). Packages are built by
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
menu, in *Settings > General*, in the client's HTTP User-Agent and to mods (`m_client_version`). The
build also writes it to `version.txt` next to the binaries, which names the packages. The boot
binary refuses a core from another version, so a half-updated install says so instead of
crashing.

## What a package holds

| File | What |
|---|---|
| `p2sr-client-<version>-setup.exe` | the Windows setup: the zip's files, installed with a double-click (below) |
| `Install-P2SR-Client.desktop` | Linux: a double-click runs `scripts/get.sh`, which installs the newest tarball (below). The same file in every release |
| `p2sr-client-<version>-win32.zip` | `p2sr.exe`, `p2sr_core.dll`, `ui/` (with the pictures behind the menus, #2349), `triggers/`, `mods/`, `viewsnaps/`, `dxvk/` (DXVK 3.0.2's `dxvk_d3d9.dll` with its zlib license, #383), `saves/` (the approved Vault and Container Ride saves, #398), `p2sr_splash.exe` and `splash/` (the startup film, #2107), `version.txt`, `README.md`, `LICENSE.txt`, `THIRD_PARTY_NOTICES.md`, `p2sr.png`, `install.ps1` and `Install.cmd` |
| `p2sr-client-<version>-linux-x86.tar.gz` | the same for Linux (`p2sr`, `p2sr_core.so`, `p2sr_splash`, `saves/` and `splash/` too), with DXVK-native's `libdxvk_d3d9.so` in `dxvk/` (#389) and `install.sh` in place of `install.ps1` and `Install.cmd`; a tarball, so `p2sr`, `p2sr_splash` and `install.sh` stay executable |
| `p2sr-sdk-<mod API version>.zip` | named after the API in `sdk/p2sr_mod.h`, e.g. 1.2, so the name changes only when that does: `sdk/`, the example mods `hud_theme` and `hud_value`, `docs/modding.md` and `docs/licensing-mods.md` |
| `SHA256SUMS.txt` | every file's SHA-256, for `sha256sum -c SHA256SUMS.txt` |
| `SHA256SUMS.txt.sig` | the release key's signature of `SHA256SUMS.txt` (tag builds only), which automatic updates check |

**The Windows setup** (#1986) is made with Inno Setup, which `scripts/lib/inno.ps1` downloads, pinned by its hash, into
`.tools/inno/`. `scripts/setup.iss` installs what `install.ps1` installs, into the same folder and with the same
shortcuts, without admin rights, and gives the client an entry in Windows' list of apps. Either one can replace the
other's install, and the client updates itself after both. The setup asks the player to close a running game, and never
closes one. A new folder in the package has to be added to its two delete lists. It isn't signed, so Windows
warns about an unknown publisher. `scripts/test_setup.ps1` checks all of it on the last packed client, under another
name; the release workflow and its dry run do that too.

**The Linux one-step install** is `scripts/get.sh`, run from `main` with `curl … | sh`. It downloads the newest full
release's tarball, or the newest pre-release's while there is no full release, checks it against the release's
`SHA256SUMS.txt` and runs its `install.sh`. A change to it reaches players with the merge, not with a release.
`scripts/test_get.sh` checks it (a unit test on Linux).

The zip and the tarball are what the client's own updates install, so they always stay in a release. By hand,
`Install.cmd` runs `install.ps1` from the extracted package: it copies the client into
`%LOCALAPPDATA%\Programs\P2SR Client` (an update replaces the old files in place), unblocks the
downloaded files and adds a desktop shortcut and a Start menu folder (the client, its safe mode
and its uninstaller, `Uninstall.cmd`, which it writes into the client folder). On Linux,
`install.sh` copies the package into `~/.local/share/p2sr-client` and adds the applications menu
entries. Neither writes anything to the game folder or to Steam, and both refuse a destination
inside the Portal 2 install. The same `install.ps1` installs a build from the repository
(`scripts/install.ps1`; on Linux it calls `install.sh` for the entries).

`scripts/package.ps1` makes the packages from a build into `out/`; nothing it makes is committed.

## The build players get

`scripts/build.ps1 -Player` leaves out the in-game test mode ([testing.md](testing.md)). Every package is made from such a
build, a release candidate for somebody to try too: `package.ps1` refuses a core with the test mode in it.
`-AllowTestMode` packs one anyway, for a game test of the extracted package (`game_test.ps1 -Build <its folder>`).

So the hidden game tests can't run on the very file that players get. Three things make up for it:

- **The test core.** After the packages the Release workflow switches the test mode on in the same build folder. Only
  `tests/in_game/` and the signing key's file are compiled, and the core is linked once more: every other object file is the
  package's. It is the workflow artifact `test-core-win32` or `test-core-linux-x86`, never part of a release. To use it,
  extract the package into a folder of its own, put this core over the one in it, and give `game_test.ps1` that folder as
  `-Build`. It doesn't have the release key, so its demos say "development build".
- **The smoke run.** `pwsh scripts/smoke_player.ps1 -Build <the extracted package>` starts the package itself, hidden,
  with a data folder of its own. Over the game's net console it starts a chamber, restarts it and quits, and it fails when
  `p2sr_status` lists a problem or not everything was saved. It takes about a minute.
- **The maintainer's own look** at the draft, before it is published (below).

## How players get a release

The client updates itself (#385, #1028, `features/update_check/`). At every start it reads
`update_check::releases_url` (GitHub's list of this
repository's releases), sending only the `P2SR-Client/<version>` User-Agent, and takes the newest
release by semver precedence that isn't a draft. Pre-releases only count while *Settings > General >
Updates > Test versions too* is on. It is off by default since 1.0.0; the betas before it had it on. The
answer is kept in `<user data>/cache/update_check.json`, so the About line still shows offline, and
the list itself in `cache/update_releases.json`: the next start asks with its ETag, and GitHub's
"not modified" doesn't count against the 60 unauthenticated requests an hour a network gets (a
403 or 429 once they are used up says so in *Settings > General* and `p2sr_status`). A
request that fails (offline, or the 404 GitHub answers while the repository is private) keeps the
last answer and shows no toast. A development build (`0.0.0-dev…`) never asks, downloads or
installs, and *Check for updates* turns all of it off.

That happens twice, with the same code behind it:

- **Under the startup film** (#2134, `boot/boot_film.h`): `p2sr` asks before it looks for the game and starts the film
  (on Linux once the film plays), waits for the answer until a second after that, and does steps 1 to 4 below before the
  core is loaded. A line of text on the film says so. The new `p2sr` goes on under the same film, so the player gets the
  new version without another start. After 30 seconds, or when anything fails, this version starts instead.
- **While the game runs**, on the leaderboard's network worker: whatever the first one didn't get done. The update then
  goes in at the next start.

When the newest release is newer than the client and *Install by itself* is on (the
default):

1. **Download.** The client fetches `SHA256SUMS.txt.sig`, `SHA256SUMS.txt` and this OS's
   package, only from the release's own asset URLs under
   `https://github.com/aIIison/client/releases/download/`, or `p2sr/client` once the repository has
   moved there (`os::http_get` follows GitHub's redirect to its asset host). Nothing runs per frame.
2. **Checks.** The signature must be the release key's (below) over the message
   `p2sr-update-v1 <SHA-256 of SHA256SUMS.txt as 64 lowercase hex digits>`, stored as 128 hex
   digits. The prefix keeps an update signature and a demo signature from passing for each
   other, and the development key's signature never counts. Then the package's SHA-256 must be
   the one `SHA256SUMS.txt` lists, its entries' CRC-32s must hold, no path in it may leave the
   folder, and its `version.txt` must be the release's version with the boot binary and core in
   it. A release without `SHA256SUMS.txt.sig` (v0.1.0-beta.1 and anything before #1028) is
   announced as before, never installed.
3. **Staging.** The package is unpacked into `<client folder>/update/staged/` and marked with
   `update/staged.txt` last: its version, and a second line `chosen` when the player picked it on a
   development build. Nothing is installed without that mark. When a worker staged it during the game, a toast says
   "Update <version> downloaded: it installs the next time you start", and *Settings > General*
   says so too. Closing the game mid-download makes the next start try again.
4. **Installing.** Behind the film, or at the next start, the boot binary (`boot/boot_update.h`) swaps the staged
   files in before it loads anything: each top-level item of the package replaces the client
   folder's item of that name (a whole folder at once), except `mods/`, `triggers/` and
   `viewsnaps/`, where each item inside replaces its namesake so the player's own files there stay
   (on Linux the client folder is also the user data folder). Old items move to
   `update/backup/` first, under a journal (`update/applying.txt`); any failure moves everything
   back, and a start after a crash mid-swap puts the old files back first. A film that plays holds the files in
   `splash/` open, so files that are the same stay where they are; an update with another film waits for the next
   start, where it goes in before the film. The boot binary then
   starts the new `p2sr` with the same command line (Windows: a child process it waits for,
   tied to it by a job object; Linux: `exec`), so the new boot step runs with the new core. The
   outcome goes into `update/result.txt`: the new client's toast says "Updated to version
   <version>.", or a toast says that it couldn't be installed, and *Settings > General* says why (it
   tries again at the next start). When the update folder can't be written, neither can `result.txt`:
   the failure then goes to the core in the environment (`P2SR_UPDATE_RESULT`). A running game is never
   restarted for the player, and the Portal 2 folder is never touched.

With *Install by itself* off, a newer release shows one quiet toast per version and a
line in *Settings > General* with a button that opens the release's `html_url` in the browser, as
before #1028. When releases move to a public endpoint, change `releases_url`; each release needs
`tag_name`, `html_url`, `draft`, `prerelease` and `assets` (`name`, `browser_download_url`).

## The demo signing key

The release key also signs every release's `SHA256SUMS.txt` for automatic updates (#1028,
above): the release workflow's *Sign the checksums* step writes `SHA256SUMS.txt.sig` with it and
checks the signature against the committed public key before the release is drafted. Nothing more
is needed for that than the secret below.

Every demo the game records ends with one PLUGIN_SIGNATURE block in the moderators' Plugin Demo
Data format (#980, #1018, `src/features/demos/stamp_format.h`, docs/verification.md): the
libraries the file saw with their BLAKE3, the client binaries' CRC-32 and an Ed25519 signature
over every byte of the file before it. A release build signs with the **release key**; any
other build signs with a development key whose seed is the SHA-256 of public text
(`demo_signature.cpp`), so its demos read "development build" and never count as signed.

- The private key never goes in the repository. The release workflow reads it from the
  repository secret `P2SR_DEMO_SIGNING_KEY` (the 32-byte Ed25519 seed as 64 hex digits) for tag
  builds only, and `cmake/demo_key.cmake` compiles it in masked (each byte XORed with a mask
  drawn at configure time) as the generated `p2sr_demo_key.h`. A dry run doesn't get it.
- The public key is committed: `release_public_key` in `src/features/demos/demo_signature.cpp`.
  Until it is set, no demo verifies as a release build's.
- A tag build without the secret stops at *Check the demo signing key*. A tag build whose secret
  doesn't match the committed public key fails the tests (`demos stamp signature keys`), so a release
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

## Moving the repository

It is going to move to the `p2sr` organization (#2406). GitHub moves issues, pull requests, releases, the wiki and the
secrets along, and sends the old address on to the new one.

- **Not before 1.0.0 is out.** Older clients take updates from `aIIison/client` only: they see a new version after the
  move, but the player has to download it by hand once.
- **The name stays `client`.** Installed clients take updates from `aIIison/client` and `p2sr/client`, nowhere else.
- **Never make a repository `aIIison/client` again.** That ends GitHub's forwarding, and with it every client's updates.
- **Whoever moves it** needs the right to create repositories in the organization, and *Admin* on this one afterwards.
- **Afterwards:** check that `P2SR_DEMO_SIGNING_KEY` is still there, that Actions may run and that `betsruner` can still
  push; then replace `aIIison/client` in the code, scripts, docs and wiki. A test version shows that updates still arrive.

## CI builds and the compiler cache

The Build workflow (`.github/workflows/build.yml`) and the Release workflow build with
`scripts/build.ps1`, as a contributor does: Ninja on both OSes, with Visual Studio 2022's x86 MSVC
on Windows (the script sets up its developer environment) and Clang `-m32` on Linux. RmlUi
compiles in unity batches (`third_party/CMakeLists.txt`).

The Build workflow compiles through **ccache** on both OSes and keeps the cache in the Actions
cache (#1156):
- **The key** is `ccache-<OS>-<compiler version>-<hash of the CMake files>-<run>`. A run starts
  from the newest cache with the same compiler and CMake files, else the newest with the same
  compiler; never from another compiler's. A cache can't make a build wrong: ccache hashes each
  compile's compiler, full command line, source and every header it reads, and reuses an object
  only for the identical compile. The key only picks which saved cache a run starts from.
- **Relative names:** `CCACHE_BASEDIR` is the checkout's folder, so the compiler gets its files by
  relative names, and `__FILE__` is one too. Tests take a file's path from `fixture_path( )`, which
  makes it whole.
- **Which cache a run sees:** a PR reads its own and main's. So each merge builds main once, without the
  tests, and saves main's anew: with a cache from the day before, a PR compiled three quarters of the files again
  (15 minutes on Windows). Nobody starts one by hand after a merge.
- **Size:** at most 500 MB per cache (`CCACHE_MAXSIZE`), and each run drops the entries it hasn't
  used for a week before it saves. GitHub drops caches unused for a week, and the least recently
  used ones once the repository's 10 GB is full.
- **Releases don't use it.** The Release workflow builds every tag from scratch, so no cached
  object goes into a package, and the build that compiles in the demo signing key never writes a
  cache.
- **Clearing it:** delete the `ccache-` entries under *Actions > Caches*, or
  `gh cache list --key ccache-` and `gh cache delete <key>` (`gh cache delete --all` clears every
  cache). The next run is then a cold build, about as long as one without a cache, and saves a
  new one. Correctness never needs it; it is for a cache suspected of a problem, or to time a cold
  build.

Locally, `scripts/build.ps1` uses a compiler cache too when `CMAKE_C_COMPILER_LAUNCHER` and
`CMAKE_CXX_COMPILER_LAUNCHER` are set to `ccache` in the environment of the first configure.
Without one, the standard library's headers are precompiled instead (`p2sr_precompile_headers` in
`CMakeLists.txt`), which takes a third off a build on Windows and a fifth on Linux.

## The oldest Linux it runs on

The client starts on systems with glibc 2.35 or newer: Ubuntu 22.04, Linux Mint 21, Debian 12, and everything newer.
A program asks for the glibc it was built against, and an older system's loader refuses it before our first line runs,
so the player sees nothing at all. That is why CI doesn't build against its own system's libraries (#2012):

- `scripts/linux_sysroot.sh` unpacks the 32-bit C and C++ libraries of Ubuntu 22.04 into a folder. The build takes it
  from the variable `P2SR_SYSROOT` (`CMakePresets.json`). The compiler stays the CI system's.
- The CTest `oldest_glibc` (`scripts/check_glibc.sh`) fails when `p2sr`, `p2sr_core.so`, `p2sr_splash` or `livesplit.so` asks for a
  newer glibc, in CI and in a release.
- CI then starts `p2sr` with nothing but those libraries around it, up to "Portal 2 wasn't found".

Without `P2SR_SYSROOT`, `scripts/build.ps1` builds against the system's own libraries. Such a build is for that system.

## Cutting a release

1. Make sure `main` has what should ship and its CI passed, and that the demo signing key is set
   up (above).
2. Optional dry run: *Actions > Release > Run workflow*, with the version to try. It builds and
   tests on both OSes, packages both and uploads the release's files and notes as the
   `release-dry-run-<version>` workflow artifact. Nothing is published.
3. Give `## Unreleased` in `CHANGELOG.md` the version (`## 0.2.0`), and compare it with
   `git log --oneline <last tag>..origin/main`: one short line per change a player would notice, as **New**,
   **Changed** and **Fixed**. Merge it to `main`; the release notes have it right after the install steps, and a tag
   without a section fails the release.
4. Tag `main` and push the tag. The tagged commit's message must not have `[skip ci]` in it, or GitHub
   doesn't start the Release workflow; merge the changelog last, without the mark:
   ```
   git tag v0.2.0 origin/main
   git push origin v0.2.0
   ```
5. The *Release* workflow builds players' builds of both OSes, tests and packages them, and makes a **draft** release for
   the tag with the packages, `SHA256SUMS.txt`, its signature `SHA256SUMS.txt.sig` and install
   notes (a pre-release when the version has a suffix). Clients see it, and install it, only once
   it is published; a published pre-release reaches every client that includes pre-releases.
6. Open the draft under *Releases*, download the Windows zip and run `scripts/smoke_player.ps1` on it (above). Then
   download the setup, install it and boot the game once.
   Edit the notes if needed, then *Publish release*.

### Publishing at a set time

The *Publish* workflow ([#2379](https://github.com/aIIison/client/issues/2379)) publishes a draft at a given moment, whether or
not anybody is at a computer. Start it in the last five hours, once the draft was tried and the maintainer said yes:

```
gh workflow run publish.yml -f tag=v1.0.0 -f at=2027-01-01T00:00:00Z -f dry_run=false
```

It checks the draft's files at once, waits, publishes and checks that GitHub names it as the latest release. Cancel the run
to call it off. Without `dry_run=false` it only checks and waits.

To keep `main` and its README as they are until then, tag the release branch's commit instead of `main` in step 4,
and merge the branch once the release is out.

### What waits for a release

What only belongs to a coming release, such as 1.0.0's README and its switch for submitting runs, is **one commit** on a
branch named `release-<version>`. Everything else, the changelog's lines too, goes to `main` as always. The commit always
stands on top of the newest `main`: rebase and amend it, and never merge `main` into the branch.

A tag whose build fails makes no release: fix it on `main`, delete the tag
(`git push origin :refs/tags/v0.2.0`, `git tag -d v0.2.0`) and tag again.

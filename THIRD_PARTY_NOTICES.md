# Third-party notices

P2SR Client is licensed under the GNU General Public License v3.0 (see `LICENSE`).

It bundles the third-party code below, vendored unmodified from the official release archives
into `third_party/` and built by `third_party/CMakeLists.txt`. Only the files needed to build
are vendored: no tests, samples, documentation, CI files or upstream build systems. Every
library is under a license compatible with GPL-3.0. The full license texts ship next to the code,
in the files named in each section.

| Library | Version | Folder | License |
|---|---|---|---|
| RmlUi | 6.3 | `third_party/rmlui/` | MIT |
| FreeType | 2.15.0 | `third_party/freetype/` | FreeType License (FTL) |
| SQLite | 3.54.1 | `third_party/sqlite/` | Public domain |
| stb_image | 2.34, commit `6b5799b` | `third_party/stb/` | Public domain or MIT (dual) |
| Monocypher | 4.0.3 | `third_party/monocypher/` | BSD-2-Clause or CC0-1.0 (dual) |
| DXVK-native headers | DXVK v3.0.2 | `third_party/dxvk_native_headers/` | zlib (DXVK), LGPL-2.1-or-later (D3D9 headers) |
| DXVK (binary, Windows) | 3.0.2 | fetched by `scripts/lib/dxvk.ps1`, never committed; ships as `dxvk/` | zlib |
| DXVK-native (binary, Linux) | 3.0.2 | fetched by `scripts/lib/dxvk.ps1`, never committed; ships as `dxvk/`, its SONAME altered | zlib |
| Inno Setup (binary, Windows) | 7.1.1 | fetched by `scripts/lib/inno.ps1`, never committed; its installer code is in the setup | Inno Setup License |
| ChocolateLoading (adapted code) | commit `5a47744` | `src/engine/savestates/` | MIT |
| Barlow Condensed (font) | 1.408 | `src/ui/theme/fonts/` | SIL Open Font License 1.1 |
| Inter (font) | 4.1 | `src/ui/theme/fonts/` | SIL Open Font License 1.1 |
| JetBrains Mono (font) | 2.304 | `src/ui/theme/fonts/` | SIL Open Font License 1.1 |
| portal2-mtriggers (data) | commit `a3c5992` | `src/features/triggers/base/` | Unlicense (public domain) |
| srconfigs viewsnap routes (data) | commit `e27e63b` | `src/features/viewsnaps/base/` | Unlicense (public domain) |
| srconfigs console filter (data) | commit `e27e63b` | `src/features/console/known_messages.h` | Unlicense (public domain) |
| Chamber pictures (images) | P2SR wiki, 2026-12-28 | `src/ui/theme/chambers/` | Portal 2 screenshots: content by Valve, not under the GPL |
| Crosshair places (images) | our own screenshots, 2027-01 | `src/ui/theme/crosshair/` | Portal 2 screenshots: content by Valve, not under the GPL |
| Run saves (data) | Vault Save (Mlugg), Container Ride Save (Canteven) | fetched by `scripts/lib/run_saves.ps1`, never committed; ships as `saves/` | save files from speedrun.com's Portal 2 resources, approved for runs |
| Menu pictures (images) | Portal 2's own, made larger 2026-12-31 | fetched by `scripts/lib/menu_pictures.ps1`, never committed; ships as `ui/theme/game/` | content by Valve, not under the GPL |
| Startup film (video, sound) | made for the client, 2026-12 | fetched by `scripts/lib/startup_film.ps1`, never committed; ships as `splash/` | shows models and plays sounds of Portal 2: content by Valve, not under the GPL |

To update a library, download the new official archive, verify it the same way, replace the
folder's files with the same selection, and update its section here.

---

## RmlUi 6.3

- **Source:** https://github.com/mikke89/RmlUi/archive/refs/tags/6.3.tar.gz (tag `6.3`,
  commit `ba95ffe8bfb6370efb2cdcca927eaad4710c5413`)
- **SHA-256 of the archive:** `d977298bb6147610e5984d5db85ddf284020d655a8713913f6982074f1dbdede`
- **Verified:** RmlUi publishes no checksum for its source archive. The commit id embedded in
  the archive matches the commit the `6.3` tag points to on GitHub.
- **Vendored:** `Include/RmlUi/{Config,Core,Debugger}`, `Include/RmlUi/{Core,Debugger}.h`,
  `Source/Core` (including `Elements`, `Layout` and `FontEngineDefault`) and `Source/Debugger`,
  without their `CMakeLists.txt` files. Not vendored: Lua bindings, the SVG and Lottie plugins,
  backends, samples, tests and the CMake build.
- **Built as:** static libraries `rmlui` (Core with the default FreeType font engine) and
  `rmlui_debugger`.
- **License:** MIT, `third_party/rmlui/LICENSE.txt`. RmlUi Core includes the MIT-licensed
  robin_hood and itlib containers, `third_party/rmlui/Include/RmlUi/Core/Containers/LICENSE.txt`.
  The debugger embeds the Courier Prime Code font under the SIL Open Font License 1.1,
  `third_party/rmlui/Source/Debugger/LICENSE.txt`.

## FreeType 2.15.0

- **Source:** https://download.savannah.gnu.org/releases/freetype/freetype-2.15.0.tar.xz
- **SHA-256 of the archive:** `93cd47eb719c325107f2d3cf087d06299e944c3b48a40b55537302304dea1dd5`
- **Verified:** the detached signature `freetype-2.15.0.tar.xz.sig` from the same folder is a
  good signature by Werner Lemberg's release key, fingerprint
  `E306 7470 7856 409F F194 8010 BE6C 3AAC 63AD 8E3F`.
- **Vendored:** `include/` (the public and internal headers, without `include/dlg`), `src/base`
  (the files the build below compiles or includes), and the `autofit`, `psnames`, `sfnt`,
  `smooth` and `truetype` modules. `LICENSE.TXT`, `docs/FTL.TXT` and `docs/GPLv2.TXT` are kept
  for the license. Nothing from `builds/`.
- **Module choice:** RmlUi's font engine only opens faces, reads metrics, kerning, the OS/2
  table and variable-font axes, and renders anti-aliased glyph bitmaps (grey or colour). That
  needs the TrueType driver (`truetype`) with the SFNT table loader (`sfnt`) and glyph names
  (`psnames`), the auto-hinter (`autofit`) and the anti-aliasing renderer (`smooth`), plus
  `ftbbox`, `ftbitmap` and `ftmm` from `base`. These cover `.ttf`, `.ttc` and OpenType fonts
  with TrueType outlines, including variable fonts, COLR/CPAL colour glyphs and
  uncompressed embedded bitmaps (PNG-based colour bitmaps would need libpng, which isn't built).
  Not built: CFF (`.otf` with PostScript outlines), Type 1, CID, BDF, PCF, PFR, Windows FNT,
  the monochrome, SDF and SVG renderers, gzip/LZW/bzip2/Brotli decompression (so no WOFF/WOFF2)
  and the cache subsystem. The fonts we ship must therefore be TrueType-outline fonts; if a
  CFF `.otf` is ever needed, add `cff`, `psaux` and `pshinter`.
- **Configuration:** our own `third_party/freetype/p2sr_config/p2sr_ftmodule.h` lists the
  modules above, and `p2sr_ftoption.h` includes the stock `ftoption.h` unchanged and only turns
  off the options those missing modules would serve (zlib, LZW, SVG), Mac resource-fork fonts
  and the `FREETYPE_PROPERTIES` environment variable.
- **License:** FreeType is dual-licensed; P2SR Client uses it under the FreeType License (FTL),
  `third_party/freetype/docs/FTL.TXT` (see also `third_party/freetype/LICENSE.TXT`). As the FTL
  asks:

  Portions of this software are copyright © 2026 The FreeType Project (https://freetype.org).
  All rights reserved.

## SQLite 3.54.1

- **Source:** https://sqlite.org/2026/sqlite-amalgamation-3540100.zip
  (`SQLITE_SOURCE_ID` `2026-10-16 14:45:20 555e07ef33f69a0957d24d8e555b702464a131d6f1607f4c3c1e4551e8e6ca76`)
- **SHA3-256 of the archive:** `92281c86e2957f9b9305890f9ac04204caa7b677cc868dc326d942689df28e30`,
  matching the hash and size (2,990,966 bytes) published on https://sqlite.org/download.html
- **SHA-256 of the archive:** `0a9c8e34352dad46006aa82836d5383bff9dc6bc9ce5a60553c05aa30e6ad1f9`
- **Vendored:** the amalgamation's `sqlite3.c` and `sqlite3.h`. Not vendored: the shell and
  `sqlite3ext.h` (loadable extensions are compiled out).
- **Built as:** static library `sqlite3` with `SQLITE_DQS=0`, `SQLITE_DEFAULT_MEMSTATUS=0`,
  `SQLITE_DEFAULT_WAL_SYNCHRONOUS=1`, `SQLITE_LIKE_DOESNT_MATCH_BLOBS`,
  `SQLITE_OMIT_SHARED_CACHE`, `SQLITE_OMIT_DEPRECATED` and `SQLITE_OMIT_LOAD_EXTENSION`
  (sqlite.org's recommended options that the amalgamation supports). Threading stays at the
  default (serialized).
- **License:** public domain. SQLite's authors disclaim copyright; the source carries this
  blessing in place of a legal notice:

  > May you do good and not evil.
  > May you find forgiveness for yourself and forgive others.
  > May you share freely, never taking more than you give.

## stb_image 2.34

- **Source:** https://github.com/nothings/stb, `stb_image.h` at commit
  `6b5799bae8a1fe3792691ef4b72ae26434c3e799` (stb has no release archives; the file is taken from
  that commit).
- **SHA-256 of upstream's `stb_image.h`:** `dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020`
  (278,442 bytes)
- **Vendored:** `stb_image.h` with one condition changed (marked `P2SR:`): upstream skips a progressive JPEG's last
  blocks once it has read the marker after them, and then refuses some whole pictures (#2348). `stb_image.c` is ours: it
  holds the implementation.
- **Built as:** static library `stb_image` with `STBI_ONLY_PNG`, `STBI_ONLY_JPEG`, `STBI_NO_STDIO`,
  `STBI_NO_HDR`, `STBI_NO_LINEAR`, `STBI_MAX_DIMENSIONS=8192` and `STBI_NO_FAILURE_STRINGS`. The
  crosshair and quickhud images (#781) and the Workshop page's pictures (#1906) use it.
- **License:** the end of `stb_image.h`: public domain (Unlicense) or MIT, at the user's choice.

## Monocypher 4.0.3

- **Source:** https://monocypher.org/download/monocypher-4.0.3.tar.gz
- **SHA-512 of the archive:** `40904ada5c7ee4f7741733e38b69a30a4b0561cbffba5ffe7c2dce16136d540251ec0d9056ff606510d3b5b708fb8a40db7e0870d4a0b2dc17ba2bfb880f8965`
  (940,390 bytes)
- **Verified:** the archive's SHA-512 matches the `monocypher-4.0.3.tar.gz.sha512` published next
  to it on https://monocypher.org/download/.
- **Vendored:** `src/monocypher.c`, `src/monocypher.h`, `src/optional/monocypher-ed25519.c` and
  `src/optional/monocypher-ed25519.h` (into `monocypher/` and `monocypher/optional/`), and
  `LICENCE.md`, unmodified. Not vendored: the tests, the documentation and the makefile.
- **Built as:** static library `monocypher`. Only the demo signature (#980,
  `src/features/demos/demo_signature.cpp`) uses it: RFC 8032 Ed25519 from the optional file.
- **License:** `third_party/monocypher/LICENCE.md`: BSD-2-Clause or CC0-1.0, at the user's choice.

## DXVK-native headers (DXVK v3.0.2)

Used on Linux only, through the `dxvk_native_headers` interface target, so that `<d3d9.h>`
and the Windows types it needs resolve there the way the Windows SDK provides them on Windows.
The target is empty on Windows. v3.0.2 is the version string found in the `bin/dxvk_d3d9.dll`
of the Portal 2 install the task was done on.

- **Source (DXVK):** https://github.com/doitsujin/dxvk/archive/refs/tags/v3.0.2.tar.gz (tag
  `v3.0.2`, commit `6b20f622a77b87b2921fe5d2c1774d2f2ba3e9b7`)
- **SHA-256 of the archive:** `03ad9dc888238f325af0ca5a74e2f6d2ade4492ad14017152758c614e2073e22`
- **Source (D3D9 headers):** DXVK takes its DirectX headers from the `include/native/directx`
  submodule, pinned at v3.0.2 to commit `9df86f2341616ef1888ae59919feaa6d4fad693d` of
  https://github.com/misyltoad/mingw-directx-headers (formerly `Joshua-Ashton/mingw-directx-headers`),
  a copy of the MinGW-w64 DirectX headers. GitHub's tag archive omits submodules, so the
  headers come from
  https://github.com/misyltoad/mingw-directx-headers/archive/9df86f2341616ef1888ae59919feaa6d4fad693d.tar.gz
- **SHA-256 of the archive:** `9c1b8bbfd2d6c758fac4d93c2808a46bc1eee429fe656b4f21b29e02615aa8aa`
- **Verified:** DXVK publishes no checksum for source archives. The commit ids embedded in both
  archives match the `v3.0.2` tag and the submodule commit it pins.
- **Vendored:** DXVK's `include/native/windows/*.h` (into `windows/`), and `d3d9.h`,
  `d3d9types.h` and `d3d9caps.h` from the headers repository (into `directx/`). Nothing else from
  DXVK: no other DirectX versions, no WSI headers, no sources.
- **License:** the `windows/` headers are DXVK's, under the zlib/libpng license,
  `third_party/dxvk_native_headers/LICENSE`. The three D3D9 headers come from Wine via
  MinGW-w64 and are under the GNU LGPL 2.1 or later,
  `third_party/dxvk_native_headers/directx/COPYING.LGPLv2.1` (the text published at
  https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt, SHA-256
  `20e50fe7aae3e56378ebf0417d9de904f55a0e61e4df315333e632a4d3555d95`), with MinGW-w64's licensing
  notes in `third_party/dxvk_native_headers/directx/COPYING.MinGW-w64.txt`. LGPL-2.1-or-later is
  compatible with GPL-3.0, and MinGW-w64 notes that these headers contain only data structure
  definitions, short macros and short inline functions.

## DXVK 3.0.2 (binary, Windows)

What the client draws the game through (#383): p2boost's tested build, loaded by the client from its
own folder instead of the game's `bin/dxvk_d3d9.dll`, which is never replaced
([docs/performance.md](docs/performance.md#the-clients-dxvk)). It is the one third-party
binary the client ships, and it isn't in the repository: `scripts/lib/dxvk.ps1` downloads it
when `scripts/install.ps1` or `scripts/package.ps1` runs.

- **Source:** https://github.com/doitsujin/dxvk/releases/download/v3.0.2/dxvk-3.0.2.tar.gz, the
  official release archive, built by DXVK's project from the `v3.0.2` tag (commit
  `6b20f622a77b87b2921fe5d2c1774d2f2ba3e9b7`)
- **SHA-256 of the archive:** `9c538924110a7cdef871ca36dee218c0774124374ffdeb38af4b76be55bdf7c2`
- **SHA-256 of `x32/d3d9.dll`:** `44a2e749694128710cce3a545c954bd9d986dd6a8ea61bb08d931c2ef0190488`,
  the one replacement p2boost accepts and measured
- **Verified:** DXVK publishes no checksum. The script refuses an archive or DLL whose hash
  differs from the two above; the DLL hash is the one p2boost's release checks.
- **Shipped:** the archive's `x32/d3d9.dll`, byte-for-byte, as `dxvk/dxvk_d3d9.dll` in the
  client folder, with DXVK's license as `dxvk/LICENSE.txt`. Nothing else from the archive.
- **License:** zlib/libpng license. The release archive has no license text, so the script copies
  DXVK's `LICENSE` from the same tag, which is already vendored as
  `third_party/dxvk_native_headers/LICENSE` (SHA-256
  `a5cb1a6ded7d2d7e92d550ba28edd21be2d1d4044662b399887351023e30ce64`). The zlib license is
  compatible with GPL-3.0 and only asks that the notice stay with the binary.

## DXVK-native 3.0.2 (binary, Linux)

The same on Linux (#389): the same release's DXVK-native build, loaded by
the client from its own folder instead of the game's `bin/linux32/libdxvk_d3d9.so`, which is
never replaced. Like the Windows DLL it isn't in the repository: `scripts/lib/dxvk.ps1`
downloads it when `scripts/install.ps1` or `scripts/package.ps1` runs on Linux.

- **Source:** https://github.com/doitsujin/dxvk/releases/download/v3.0.2/dxvk-native-3.0.2-steamrt-sniper.tar.gz,
  the official release asset built by DXVK's project from the `v3.0.2` tag for the Steam Runtime
  (sniper)
- **SHA-256 of the archive:** `4a11ccf93b2d325f44d710ae86eb630721d3c232a3c333e76581adc4913112d3`
- **SHA-256 of `usr/lib32/libdxvk_d3d9.so.0.30002`:** `1d6e2ad75e8af66a4292d04555e9dba8ae3bc3b50b78f564c1ff42b617e0ab8d`
- **Verified:** GitHub publishes the release asset's digest, and it is the archive hash above.
  The script refuses an archive or library whose hash differs from the two above.
- **Shipped:** the archive's `usr/lib32/libdxvk_d3d9.so.0.30002` as `dxvk/libdxvk_d3d9.so`,
  with DXVK's license as `dxvk/LICENSE.txt`. Nothing else from the archive.
- **Altered:** one string. The library's SONAME, `libdxvk_d3d9.so.0` in its dynamic string
  table, is rewritten in place to `libdxvk_d3d9.so` and padded with NULs, so that the dynamic
  loader gives the game's `shaderapivk.so` this copy (docs/re/renderer.md, "The bundled
  DXVK-native"). Nothing else changes. The zlib license allows altered copies when they are
  marked as such, which this entry does.
- **License:** zlib/libpng license, the same `LICENSE` as the Windows build above.

## Inno Setup 7.1.1 (binary, Windows)

Makes the Windows setup (`scripts/setup.iss`, #1986). Copyright (C) 1997-2026 Jordan Russell, portions
Copyright (C) 2000-2026 Martijn Laan. https://jrsoftware.org/isinfo.php

- **Fetched from:** https://github.com/jrsoftware/issrc/releases/tag/is-7_1_1, `innosetup-7.1.1-x64.exe`
  (14,336,568 bytes, SHA-256 `8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0`, which matches the
  digest GitHub publishes for it).
- **Verified:** `scripts/lib/inno.ps1` pins the hash and refuses a file that doesn't match.
- **Bundled:** never committed. The setup and the uninstaller it leaves in the client folder are Inno Setup's own
  programs around the client's files; the client itself has none of its code.
- **License:** the Inno Setup License, https://jrsoftware.org/files/is/license.txt: free for any use, with its copyright
  notice kept.

## Barlow Condensed 1.408 (font)

The UI typeface, bundled with the theme rather than vendored in `third_party/`, because the
client loads it at runtime from its UI folder.

- **Source:** https://github.com/jpt/barlow, version 1.408
- **Bundled:** `BarlowCondensed-Regular.ttf`, `BarlowCondensed-Medium.ttf` and `BarlowCondensed-SemiBold.ttf`. Changed:
  `scripts/even_digits.py` gave their digits one width. Nothing else differs.
- **License:** SIL Open Font License 1.1, `src/ui/theme/fonts/BarlowCondensed-OFL.txt`. No Reserved Font Name is
  declared, so the changed files may keep the name.

## Inter 4.1 (font)

The fallback for letters Barlow Condensed doesn't have (Cyrillic, Greek), bundled the same way.

- **Source:** https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip (tag `v4.1`,
  commit `e3a3d4c57d5ecc01453a575621882a384c1995a3`)
- **SHA-256 of the archive:** `9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e`
- **Verified:** the project publishes no checksum; the archive is the release asset attached to
  the `v4.1` tag by the project's own account.
- **Bundled:** `extras/ttf/Inter-Medium.ttf`, byte-for-byte, and `LICENSE.txt` as `Inter-LICENSE.txt`.
- **License:** SIL Open Font License 1.1, `src/ui/theme/fonts/Inter-LICENSE.txt`. No Reserved
  Font Name is declared. The file is unmodified.

## JetBrains Mono 2.304 (font)

The console's typeface, bundled the same way.

- **Source:** https://github.com/JetBrains/JetBrainsMono/releases/download/v2.304/JetBrainsMono-2.304.zip
  (tag `v2.304`, commit `cd5227bd1f61dff3bbd6c814ceaf7ffd95e947d9`)
- **SHA-256 of the archive:** `6f6376c6ed2960ea8a963cd7387ec9d76e3f629125bc33d1fdcd7eb7012f7bbf`
- **Verified:** the project publishes no checksum; the archive is the release asset attached to
  the `v2.304` tag by the project's own account.
- **Bundled:** `fonts/ttf/JetBrainsMono-Medium.ttf`, byte-for-byte, and `OFL.txt` as `JetBrainsMono-OFL.txt`.
- **License:** SIL Open Font License 1.1, `src/ui/theme/fonts/JetBrainsMono-OFL.txt`. No
  Reserved Font Name is declared. The file is unmodified.

## portal2-mtriggers (data)

The community's base split triggers, shipped converted rather than vendored in `third_party/`,
because the client installs them at runtime into the user data folder (`docs/triggers.md`).

- **Source:** https://github.com/p2sr/portal2-mtriggers at commit
  `a3c59926a35e083271286e23db6c06e631f98f05` (the p2sr/srconfigs submodule).
- **Bundled:** every category file (`*.cfg` except the `mtriggers.cfg` loaders), converted by the
  client's own importer (`scripts/triggers_base.ps1`, `tools/triggers_import/`) into one
  `<map>.triggers.json` per map. Each file names the upstream repository, the commit and the
  source file in its `source`. The full-set test checks that the conversion loses nothing.
- **License:** the Unlicense, a public-domain dedication with no conditions; the text is the
  `UNLICENSE` file at that commit and https://unlicense.org/.

## srconfigs viewsnap routes (data)

The built-in viewsnap routes, shipped converted rather than vendored: srconfigs itself isn't
shipped or read at runtime (docs/viewsnaps-plan.md).

- **Source:** https://github.com/p2sr/srconfigs at commit `e27e63b`, file `viewsnap.cfg`
  (the copy in `tests/fixtures/sar_import/srconfigs/srconfigs/`).
- **Bundled:** its routes, converted once by the client's own reader (`tools/viewsnaps_import/`)
  into one `<map>.viewsnaps.json` per map, each crediting srconfigs in its `credit`, with an
  `upstream.json` naming the commit. A test checks the shipped files are exactly what the
  converter makes of that file. Unless the player turns it off, the client fetches a newer
  commit's `viewsnap.cfg` once a day and keeps only its converted routes in user data.
- **License:** the Unlicense, a public-domain dedication with no conditions;
  https://unlicense.org/.

## srconfigs console filter (data)

The lines the client's console leaves out.

- **Source:** https://github.com/p2sr/srconfigs at commit `e27e63b`, file `con_filter.cfg`
  (the copy in `tests/fixtures/sar_import/srconfigs/srconfigs/`).
- **Bundled:** its rules for Portal 2, as a table. A test checks that it has exactly those of that file.
- **License:** the Unlicense, a public-domain dedication with no conditions;
  https://unlicense.org/.

## Chamber pictures (images)

The menus' chamber backgrounds (#228). These aren't code and aren't covered by the client's
GPL-3.0 license.

- **Source:** 108 screenshots of Portal 2's challenge mode chambers, one per chamber, from the P2SR wiki
  (https://wiki.portal2.sr, `File:Map_<map>.jpg`), used with its operators' permission as the maintainer
  states. The originals are not in the repository.
- **Content:** Portal 2 and everything shown in it are by Valve Corporation.
- **Bundled:** `src/ui/theme/chambers/<board id>.jpg`, each at 1920x1080, colour graded and with a lens's
  blur, by `scripts/chamber_images.py`; the script is the only way they are made.

## Crosshair places (images)

The places behind the crosshair's preview in Settings (#2512). These aren't code and aren't covered by the client's GPL-3.0
license.

- **Source:** our own screenshots of Portal 2 at 2560x1440, without HUD, weapon or crosshair: `bright.jpg` of
  `sp_a4_laser_platform`, `metal.jpg` of `mp_coop_tbeam_maze` and `dark.jpg` of `sp_a4_finale2`.
- **Content:** Portal 2 and everything shown in it are by Valve Corporation.
- **Changed:** cut so that a plain piece of wall is in the middle, and made smaller: `bright.jpg` to 1104x744, the others to 552x360.
- **Bundled:** `src/ui/theme/crosshair/`.

## Menu pictures (images)

The pictures behind the menus (#2349). These aren't code and aren't covered by the client's GPL-3.0 license.

- **Source:** 11 stills Portal 2 shows in its menu and while it loads, from the game's `pak01`. They and everything
  shown in them are by Valve Corporation.
- **Changed:** `scripts/menu_pictures.py` makes them larger with Kandinsky ImageSR 2.0 Flash (commit `f811922`, MIT, a tool that
  isn't part of the client), sets the words on one monitor again and grades their colours.
- **Fetched from:** this repository's prerelease `startup-film`, `menu_pictures_2.zip`; `scripts/lib/menu_pictures.ps1` pins its
  SHA-256 and refuses another file.
- **Bundled:** never committed; `scripts/package.ps1` and `scripts/install.ps1` put them into the client folder's
  `ui/theme/game/`.

## ChocolateLoading (adapted code)

- **Source:** https://github.com/Blenderiste09/ChocolateLoading, commit `5a47744`.
- **Used:** rewritten for the client's instant savestates (#619): `src/engine/savestates/`,
  `src/engine/bridge/savestate_service.*` and `src/os/snapshot_memory*`. It isn't vendored unmodified like the
  libraries above.
- **License:** MIT, for the adapted parts:

```text
MIT License

Copyright (c) 2026 Blenderiste09

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Run saves (data)

The Vault and Container Ride saves a single player run may start from (#398). They are save
files, not code, and aren't covered by the client's GPL-3.0 license. The maintainer approved
shipping them on 2026-12-01: they are the ones speedrun.com's Portal 2 resources publish and
verifiers accept.

- **Vault Save**, by Mlugg. Original: https://www.speedrun.com/portal_2/resources (resource
  `azdcg`), https://www.speedrun.com/static/resource/azdcg.zip?v=a398542
  (`vault_save_47a447f3.zip`). Ships as `saves/p2sr_vault.sav`, the zip's `vault.sav`
  (1,052,578 bytes).
- **Container Ride Save**, by Canteven. Original: https://www.speedrun.com/portal_2/resources
  (resource `kmkjv`), which links https://bit.ly/2CSJgWf, a Google Drive file
  (`1ZwhBdnYNeFi2pVEvhlAq_EU1OD1WFS8k`). Ships as `saves/p2sr_containerride.sav`, the zip's
  `containerridesave.sav` (1,016,751 bytes); its demo is left out.
- **Fetched from:** this repository's prerelease `run-saves`, which holds the two original
  downloads unchanged, since speedrun.com refuses scripts: `vault_save.zip` (219,693 bytes,
  SHA-256 `923cbe217807a95368cdb514af94799d2329da1087a62ad73a470505b44b45a0`) and
  `containerride_save.zip` (1,368,470 bytes, SHA-256
  `45aca1e3a8433f5c96103fec1cb15d37a7b9f8200c05d066c3f4d38af7c10fcf`).
- **Verified:** `scripts/lib/run_saves.ps1` pins both hashes and refuses a file that doesn't
  match.
- **Bundled:** never committed; `scripts/package.ps1` (so the release workflow) and
  `scripts/install.ps1` (for a repository build) fetch them through that script and put them in
  the client folder's `saves/`, with a `README.txt` that names each original and author.

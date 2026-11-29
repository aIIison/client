# Licensing for mods

The client is GPL-3.0. Mods don't have to be: approved by the copyright holders on 2026-11-28
(#49, see [decisions.md](decisions.md)). This page explains what that means for mod authors.
It is a summary, not legal advice; the texts in `LICENSE` and `sdk/LICENSE` are what count.

## In short

- **The SDK is MIT-licensed.** Everything in `sdk/` (`p2sr_mod.h`, `mod.schema.json`, the CMake
  helper `p2sr_mod.cmake` and its README) is under the MIT license ([`sdk/LICENSE`](../sdk/LICENSE))
  as well as being part of the client. Copy it into any project, under any license, and keep the
  MIT notice. The example mods `examples/mods/hud_theme` and `examples/mods/hud_value` are MIT
  too, each with its own `LICENSE`, so they can be the start of a mod under any license.
- **Your mod can use any license, closed ones included.** `LICENSE` ends with an additional
  permission under GPL-3.0 section 7: a mod that talks to the client only through the mod API,
  and contains no client code outside `sdk/`, is not covered by the client's GPL, even though
  the client loads it into its own process.
- **Content mods** (RML, RCSS, fonts, images, a manifest) are covered by the same permission.

## What stays GPL

- The client itself and every modified version of it.
- Code copied out of the client (anything outside `sdk/`) into a mod.
- The permission doesn't allow a closed fork of the client. Someone who modifies the client may
  keep the permission for their version or delete it.

Third-party code (RmlUi, FreeType, SQLite, the fonts) keeps its own license; see
`THIRD_PARTY_NOTICES.md`. None of it is in `sdk/`, and a mod doesn't link it through the API.

Whether a mod is allowed in a run is a separate question, answered by the Run-mode badge
(plan section 4), not by its license.

## Why this approach

Under the GPL's usual reading, a native library loaded into a GPL program's process and called
through function pointers may be a work based on that program, which would force every native
mod to be GPL-3.0. The plan wants mod authors free to choose their own license and the SDK usable
anywhere. GPL-3.0 section 7 allows extra permissions like this one; they only ever give
recipients more rights. The alternatives considered were GPL-only mods (a grey area for closed
or permissive mods), an LGPL `sdk/` (little gain for a header-only C API) and relicensing the
client (out of proportion).

## For contributors

Contributions to the client are made under the GPL-3.0 with this additional permission, and
contributions to `sdk/` under the MIT license as well (see `CONTRIBUTING.md`).

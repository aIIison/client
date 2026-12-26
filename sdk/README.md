# P2SR Client mod SDK

Everything needed to write a mod for P2SR Client, MIT-licensed ([LICENSE](LICENSE)); a mod that
only uses this API may use any license ([docs/licensing-mods.md](../docs/licensing-mods.md)).

| File | What it is |
|---|---|
| [`p2sr_mod.h`](p2sr_mod.h) | The C API a native mod is built against. Every function and field says what it does, who owns the memory and which thread may call it |
| [`mod.schema.json`](mod.schema.json) | The `mod.json` manifest every mod has, as a JSON schema |
| [`p2sr_mod.cmake`](p2sr_mod.cmake) | `p2sr_add_mod( )`: builds a 32-bit mod with the right flags and lays out its folder |

The guide is [docs/modding.md](../docs/modding.md). Two examples build with the helper and are a
good start:

- [`examples/mods/hud_theme`](../examples/mods/hud_theme): a content mod, a large timer bound to
  the HUD's own values. No code.
- [`examples/mods/hud_value`](../examples/mods/hud_value): a native mod that publishes the
  attempt's top speed for its HUD element.

Build one on its own:

```sh
cmake -S examples/mods/hud_value -B build/hud_value -A Win32   # Windows; leave out -A Win32 on Linux
cmake --build build/hud_value --config Release
```

Then copy the laid-out folder (`build/hud_value/Release/mods/hud_value` on Windows,
`build/hud_value/mods/hud_value` on Linux) into `<user data>/mods/` and start the game through
`p2sr`. The Mods page in Settings and `p2sr_status` show whether it loaded.

The release's `p2sr-sdk-<mod API version>.zip` (`scripts/package.ps1`) holds this folder, the two examples and the
two docs, in the same layout as the repository.

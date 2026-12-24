# Reverse-engineering notes

Every signature, offset, vtable slot and binary fact the client depends on has a note here.
A signature without a note doesn't merge (AGENTS.md, plan section 6). One file per topic:
`renderer.md`, `loader.md`, and so on.

All analysis is done with REA. Clean sources only: public SDK headers (Source SDK 2013,
Alien Swarm SDK), REA on the shipped binaries, and p2boost. Never leaked Valve code. SAR is
reference only.

## Binaries

Each topic file starts with a table of the exact binaries it was checked against. A note is
only valid for those hashes. When Steam updates a file, the note is re-checked and the table
updated.

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/engine.dll` | all 64 hex digits | anything unusual about this copy |

**Windows build 27196539** (the files of 2026-12-07) was checked against build 23973718 as a
whole (#1634), so a Windows note whose table still names the older hashes holds on both, though its
addresses in `engine.dll`, `client.dll` and `server.dll` are the older build's:

- Every Windows signature matches as often as before. Only `GetBaseLocalClient`'s
  ([coop_spawn.md](coop_spawn.md)) had stopped matching. The functions the others are in are the
  same instructions with the same offsets.
- In these three modules every class (by RTTI) has the same vtables of the same length, and no
  class the client reads has moved fields. Of the slots the client uses in them, only
  `CEngineClient`'s 108 differs, by a source line number it pushes.
- `materialsystem`, `matchmaking`, `vguimatsurface`, `datacache`, `studiorender`, `shaderapivk`,
  `vstdlib` and `tier0` have the same code. `inputsystem`, `filesystem_stdio`, `vgui2` and
  `vaudio_miles` (no older copy to compare) have every noted slot at its noted address.

The comparison is a plain disassembly (capstone) of both builds' files, addresses masked, not REA.

Analyse copies, never the files in the game folder. Copy them to `research/rea/bin/`
(gitignored) and open the copies, so no tool can write next to the game.

## After a game update

`python scripts/check_signatures.py` looks for every signature of the client in the game's files, without starting the
game, and names each one that is gone or fits more than once, at the address the file is made for or at any other the
module can be loaded at. It takes about 15 seconds and only reads the game's folder.

1. Copy the modules of before the update to `research/rea/bin/<build>/` while you still have them. They can keep their
   folders (`bin/`, `portal2/bin/`) or lie side by side.
2. Run it on both systems. `--os linux --game <folder>` checks copies of the Linux modules on Windows, and the other
   way round.
3. For what broke, run it with `--old research/rea/bin/<build>`: it finds the function in the old module, looks for the
   closest one in the new module, and prints its address and a signature that is unique there. That is a suggestion.
   Confirm it with REA, put the marks back in, and update the note.
4. It lists the files whose slots and offsets it can't check, for each module that changed, and the exports it doesn't
   look up. Those need REA too: a clean report says nothing about them.
5. Once nothing is broken and the game works, run it with `--accept` on each system. That keeps the build's hashes and
   the place of every signature in [signatures.json](signatures.json), which the next check compares with. Never edit
   that file by hand. A new signature needs no entry.

A few patterns name no module: they are looked for in a part of a function that the client has found
(`src/fixes/visuals/hold_fov.cpp`), or in two modules (`src/fixes/visuals/help_text.h`). For those the script says when
one no longer fits in a module it did in the last good build.

## Note format

Each fact gets one section in this shape. Leave nothing out. When a field doesn't apply,
write "n/a" and why.

```markdown
### <the game's name of the function, slot or variable, or a short one of ours>

- **Declared in:** the header or source file that has the signature, slot or offset
  (`src/source_sdk/client/hud.h`).
- **Module:** `shaderapivk.dll` (Windows), `shaderapivk.so` (Linux)
- **Function:** what the code is, in our own words (for example "shader device init, creates
  the D3D9 device"). Give the address in the analysed build as `0x10023260` (preferred image
  base) and the RVA.
- **Used by:** the code that consumes it (`src/engine/portal2_context.cpp: find_dxvk_device`)
  and the issue that added it.
- **Signature (Windows):** `53 8B CE E8 ? ? ? ? ...`.
- **Signature (Linux):** the same, or "none yet, port issue #NN", or "unverified".
- **What it leads to:** each address or offset that is read out of the signature's code, and how far
  into it that is on each OS.
- **Matches:** how many times each signature matches in each analysed binary. It must be
  exactly one.
- **How found:** the path from a string, import, export or symbol to this code, step by step,
  so someone else can redo it.
- **Evidence:** the REA operations and Evidence IDs that show it (first 12 hex digits are
  enough), and the bundle file in `research/rea/` they were exported to.
- **Confidence:** `observed` (seen directly in the binary), `inferred` (follows from what was
  seen, with the reasoning) or `assumed` (not checked; say what would check it).
- **Status:** `verified` (static facts checked in REA on this OS), `verified in game`
  (also seen at runtime, say how), or `unverified: <what is missing>`.
- **Risks:** what breaks it (a game update, a DXVK swap, a second caller) and what the code
  does when it fails (it must fail closed).
```

## Rules

- **Say which OS.** A fact checked on Windows says nothing about Linux. Mark every Linux claim
  that wasn't checked against the Linux binary as `unverified: needs the Linux binaries`, and
  list the exact REA checks that would confirm it.
- **Static is not runtime.** REA reads the binary; it doesn't run the game. Anything that
  depends on what happens at runtime (which thread calls a function, whether a path is taken)
  is `inferred` until it has been seen in the game.
- **Pseudocode is not source.** Quote decompiler output only as far as needed to make the point,
  and describe it in our own words. Names like `FUN_10023260` are the analyser's, not Valve's.
- **Signatures are unique.** Check each signature against the whole module and record the match
  count. A wildcard covers every relocated address and every call or jump displacement.
- **Byte scans.** REA's Ghidra provider has no pattern-search operation. A plain byte scan of the
  copied file may be used to count matches, but every hit is then opened and checked in REA, and
  the note says so.
- **Evidence stays local.** Export bundles with `export_evidence_bundle` to `research/rea/`.
  Never commit them; attach them to the PR or share them when a reviewer asks.

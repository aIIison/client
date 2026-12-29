# VScript: the texts the game compiles its scripts from

Each demo names the scripts the game compiled (#2204, [verification.md](../verification.md), *Scripts*). The code is
`src/engine/bridge/script_compiler.cpp`. There is no signature: the interfaces are declared in the public Alien Swarm SDK
(`vscript/ivscript.h`), and the client reaches them by name and slot (`src/source_sdk/vscript/ivscript.h`).

The slots were read with a plain disassembly (capstone) of copies of these files, build 27196539, and the interface's name
with REA (`ev_01e815498dbd`). No Linux copy was at hand.

| OS | File | SHA-256 |
|---|---|---|
| Windows | `bin/vscript.dll` | `cb47e0e778de425262b239185c9d64fab15ffb03e9bb52dc517a115587a2ad14` |
| Windows | `portal2/bin/server.dll` | `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad` |
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` |

## The script manager

`VScriptManager009` of `vscript`, vtable `0x10086528`. Slots 0 to 7 are `IAppSystem`'s.

| Method | Windows | Linux |
|---|---|---|
| `CreateVM( language )` | 8 (`0x10025d30`) | 8 |
| `DestroyVM( vm )` | 9 (`0x10025f00`) | 9 |

The server makes a machine for each level and destroys it with the level (`0x10297942`, `0x10295689`), and so does the
client (`0x101f4357`, `0x101f4149`). The client tells the two apart by the module the call comes from. The server's can be
destroyed and made again before the demo's file of the old level is closed, so a text goes by its machine and not by the level.

## A script machine

`CSquirrelVM`, vtable `0x10086aec` (RTTI `.?AVCSquirrelVM@@`).

| Method | Windows | Linux |
|---|---|---|
| `GetLanguageName( )`: `Squirrel` | 5 (`0x100289d0`) | 5 |
| `Run( text, wait )`: compiles a text and runs it, without a name | 10 (`0x10028a60`) | 8 |
| `CompileScript( text, name )` | 11 (`0x10028b50`) | 9 |

- **Overloads.** `Run` has three. MSVC puts them in the reverse of the header's order, so the text's is the last of 8 to 10
  on Windows and the first on Linux.
- **Who calls them.** The server's script loader calls `CompileScript` (`0x1029a4b2`) with the file's name (`glados.nut`).
  A line of text an entity runs has a name of the game's too (`InputRunScript`, seen in a recorded level). `Run( text )`
  is called for the `script` console command and for lines without a name.
- **What doesn't come through.** `Init` compiles the machine's own few scripts, which are part of `vscript.dll`, with
  inner functions (`0x10028ef0`).
- **Every machine has the same vtable**, so the client changes it once, at the first machine, when that one's language is
  `Squirrel`. The text is taken before the compiler gets it: a script can compile others as it runs, and the order is the
  order they came in.

**Confidence:** the Windows slots are observed. The Linux ones follow from the header's order and the way GCC lays out a
vtable, and `tests/game/demo_stamps.ps1` got the texts of a level's load through them in the Linux game.
`tests/test_script_inputs.cpp` declares the public classes and reaches each method through the client's slots, which checks
the count on both compilers.
When the machine isn't `Squirrel` by its slot 5, or a slot isn't in the module, nothing is hooked and the demo says that
the scripts weren't observed.

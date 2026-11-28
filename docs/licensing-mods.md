# Licensing for mods (draft)

> **Status: draft for the maintainer to approve (task 1.7, #20).** Nothing here is in effect
> until the maintainer approves it and the steps under [Applying it](#applying-it) are done.
> `LICENSE` is unchanged. This is a proposal written for a project decision, not legal advice.

## The problem

P2SR Client is licensed under the GPL-3.0. A native mod is a library the client loads into its
own process and calls through function pointers. Under the GPL's usual reading, a program
combined with GPL code like that may be a work based on the client, which would oblige every
native mod to be GPL-3.0 too. The plan (section 4) wants mod authors free to pick their own
license, including closed ones, and the mod SDK usable in any project.

Content mods (RML, RCSS, fonts, images, a manifest) are data the client reads; they are not
derived from the client's code. The permission below covers them too, so nobody has to argue
the point.

## The proposal

Two parts:

1. **The SDK is MIT-licensed.** Everything in `sdk/` (today `p2sr_mod.h` and `mod.schema.json`)
   is offered under the MIT license as well as being part of the GPL-licensed client. A mod
   author can copy the header into any project, under any license, keeping the MIT notice.
2. **An additional permission under GPL-3.0 section 7.** The client's copyright holders state
   that a mod which talks to the client only through the mod API is not covered by the client's
   GPL, whatever its license. Section 7 of the GPL-3.0 allows exactly this kind of extra
   permission; it only ever gives recipients more rights, never fewer.

What stays as it is: the client itself, and any modified version of it, remains GPL-3.0. Code
copied out of the client (anything outside `sdk/`) into a mod stays under the GPL. The
permission doesn't let anyone ship a closed fork of the client.

### Proposed text for `LICENSE`

To be appended after the GPL-3.0 text:

```text
Additional permission under GNU GPL version 3 section 7

The copyright holders of P2SR Client give you the following additional
permission.

"Mod API" means the files in the sdk/ directory of P2SR Client and the
interfaces they describe: the function table, structures and constants
of sdk/p2sr_mod.h, the mod.json manifest described by
sdk/mod.schema.json, and the document, stylesheet, font and image formats
P2SR Client loads from a mod folder.

"Mod" means a work that interacts with P2SR Client only through the Mod
API, and that contains no part of P2SR Client other than files from the
sdk/ directory.

You may create, use and distribute a Mod, in source or object form, under
terms of your choice. A Mod is not a work based on P2SR Client merely
because it uses the Mod API, or because P2SR Client loads and runs it in
the same process. You must still follow the license of the sdk/ files
you include in the Mod (the MIT license).

This permission does not apply to P2SR Client itself or to any modified
version of it, which remain under the GNU GPL version 3, and it does not
apply to code copied from P2SR Client outside the sdk/ directory.

If you modify P2SR Client, you may extend this permission to your
version, but you are not obliged to do so. If you do not wish to, delete
this permission from your version.
```

### Proposed `sdk/LICENSE`

```text
MIT License

Copyright (c) 2026 The P2SR Client contributors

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

## Things the maintainer should know before approving

- **Only copyright holders can grant this.** The permission is a statement by everyone who owns
  copyright in the client. Today that is the maintainer and the contributors whose work is
  merged. Approving it means each of them agrees, ideally on the approving PR. After that,
  `CONTRIBUTING.md` should say that contributions are made under the GPL-3.0 with this
  permission, so new code is covered automatically.
- **Third-party code is unaffected.** RmlUi, FreeType, SQLite and the fonts keep their own
  licenses (`THIRD_PARTY_NOTICES.md`). None of them is in `sdk/`, and a mod doesn't link them
  through the API.
- **p2boost code in the client.** p2boost is the same author's GPL-3.0 project. If the
  maintainer owns all of p2boost's copyright, the permission covers the copied code as part of
  the client. If anyone else owns parts of it, they need to agree as well.
- **Why "only through the Mod API".** A native mod can still do whatever native code can,
  including hooking the game itself; that is a run-legality matter, handled by the Run-mode
  badge (plan section 4), not a licensing one. The permission just doesn't extend to a mod that
  copies the client's own code.
- **Alternatives**, if this isn't wanted:
  - *GPL-only mods*: no exception. Simplest, but closed or permissively licensed native mods
    would be in a grey area, and some authors won't write them.
  - *LGPL-style API*: put `sdk/` under the LGPL instead of MIT. Changes to the header itself
    would have to stay open, but a header-only C API gains little from that and is awkward to
    comply with.
  - *Relicense the client*: out of proportion for this.

## Applying it

Once approved, in one PR:

1. Append the permission text to `LICENSE`.
2. Add `sdk/LICENSE` with the MIT text.
3. Mention both in `README.md` and in `CONTRIBUTING.md` (contributions are under GPL-3.0 with
   the additional permission; `sdk/` under MIT).
4. Turn this page into the final explanation for mod authors and drop the draft banner.
5. Record the decision in `docs/decisions.md`.

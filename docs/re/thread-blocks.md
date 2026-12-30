# Thread-local storage on Linux

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Linux | `ld-linux.so.2` | `691b5ee744bb05bb0c051b0a415d6697f25af190dd4a0e06f67cdbc46b4bf877` | Ubuntu i386 glibc 2.43-2ubuntu2.8, loaded in Steam scout |

This uses the public i386 GNU TLS ABI and the existing Linux import helper. There are no game signatures, code
addresses or private loader fields to find. Windows has a different ABI and needs no change.

## Why keep the block

In the stock profile of #2263 the loader took a quarter of the main thread's user CPU time. Its matching Ubuntu
debug symbols put the two busiest samples just after XSAVEC and XRSTOR in `_____tls_get_addr_xsavec`. The register
entry `___tls_get_addr` resolves to this wrapper on the test machine. The stack entry `__tls_get_addr` calls it
too. Both took about 130 ns per call on a warm block in a standalone 32-bit test. See #2329 for the measurements.

The caller puts the address of a module number and byte offset in eax. Each thread has its own block for that
module. Only the first call on that thread needs glibc to find or allocate it. The core is preloaded, so its own
table uses initial-exec TLS. A hit reads the block through gs and adds the offset. The code must preserve the
other integer registers and leave x87 and vector state alone, even when the caller holds live values across a call.

## Which blocks

A temporary counter in the client measured 1,485,381 lookups in 1,500 frames of sp_a3_jump_intro. The engine,
material system and physics used their own blocks. The engine, data cache, client, server and tier0 used tier0's.
The loader's init and fini trace showed all seven libraries staying loaded across a level change, a disconnect
and a second session. A module number can be reused after unload, so only those four owners qualify. All other
blocks, including ones belonging to mods, still go through glibc.

The watch runs while the game loads its libraries, before any savestate. At the first frame the loader supplies
the owners' module numbers. Until then the calls go straight through. The cache belongs to the core, outside the
game modules a savestate restores. It holds block addresses, never the values in those blocks. A fresh thread
starts empty. Shutdown or another load of a watched library stops the cache.

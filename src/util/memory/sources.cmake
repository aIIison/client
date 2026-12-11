# util/memory/: hooks, patterns, VMT and image parsing, seeded from p2boost (task 0.2).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
# everything OS-specific goes through os/, so the same files build on both OSes.
list(APPEND P2SR_LIBRARY_SOURCES
  src/util/memory/detour.cpp
  src/util/memory/hook.cpp
)

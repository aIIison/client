# memory/: hooks, patterns, VMT and image parsing, seeded from p2boost (task 0.2).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
# the seeded code is Windows-only until #17 ports it, so it and its tests are
# gated here; tests/test_memory.cpp compiles its table only with P2SR_MEMORY_TESTS.
if(WIN32)
  list(APPEND P2SR_LIBRARY_SOURCES
    src/memory/hook.cpp
  )
  set_source_files_properties(tests/test_memory.cpp PROPERTIES COMPILE_DEFINITIONS P2SR_MEMORY_TESTS)
endif()

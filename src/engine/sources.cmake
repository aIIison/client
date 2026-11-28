# engine/: interfaces, console, game state, events from the engine (tasks 0.2, 1.3).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
# the per-OS signature files are portable and build on both OSes.
list(APPEND P2SR_LIBRARY_SOURCES
  src/engine/signatures_windows.cpp
  src/engine/signatures_linux.cpp
)

# the seeded code is Windows-only until #17 ports it, so it and its tests are
# gated here; tests/test_engine.cpp compiles its table only with P2SR_ENGINE_TESTS.
if(WIN32)
  list(APPEND P2SR_LIBRARY_SOURCES
    src/engine/console.cpp
    src/engine/console_commands.cpp
    src/engine/game_profile.cpp
    src/engine/portal2_context.cpp
  )
  set_source_files_properties(tests/test_engine.cpp PROPERTIES COMPILE_DEFINITIONS P2SR_ENGINE_TESTS)
endif()

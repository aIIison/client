# core/: library entry, Client, feature table, events, file and text helpers, SHA-256, BLAKE3, the job queue, test mode, version.
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/core/blake3.cpp
  src/core/client.cpp
  src/core/client_commands.cpp
  src/core/client_engine.cpp
  src/core/client_menu.cpp
  src/core/client_run.cpp
  src/core/client_screens.cpp
  src/core/client_status.cpp
  src/core/core_start.cpp
  src/core/events.cpp
  src/core/files.cpp
  src/core/frame_metrics.cpp
  src/core/job_queue.cpp
  src/core/overlay_shapes.cpp
  src/core/sha256.cpp
  src/core/test_mode.cpp
  src/core/version.cpp
)

# the shared library's entry point, one file per OS.
list(APPEND P2SR_CORE_ENTRY_SOURCES
  src/core/library_entry_windows.cpp
  src/core/library_entry_linux.cpp
)

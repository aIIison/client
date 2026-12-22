# core/: library entry, Client, feature table, events, test mode, version.
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/core/client.cpp
  src/core/client/client_commands.cpp
  src/core/client/client_engine.cpp
  src/core/client/client_import.cpp
  src/core/client/client_menu.cpp
  src/core/client/client_run.cpp
  src/core/client/client_restart.cpp
  src/core/client/client_screens.cpp
  src/core/client/client_status.cpp
  src/core/core_start.cpp
  src/core/events.cpp
  src/core/frame_metrics.cpp
  src/core/frame_summary.cpp
  src/core/latency_rows.cpp
  src/core/overlay_shapes.cpp
  src/core/test_mode.cpp
  src/core/version.cpp
)

# the shared library's entry point, one file per OS.
list(APPEND P2SR_CORE_ENTRY_SOURCES
  src/core/library_entry_windows.cpp
  src/core/library_entry_linux.cpp
)

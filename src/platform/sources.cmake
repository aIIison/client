# platform/: renderer chain check, present hook, window and input (task 1.2).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/platform/render_hook.cpp
  src/platform/signatures_windows.cpp
  src/platform/signatures_linux.cpp
)

# platform/: renderer chain check, present hook, window and input (task 1.2),
# the display adjustments (#497) and the raw mouse thread (#1162).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/platform/display_adjustments.cpp
  src/platform/mouse_message_count_windows.cpp
  src/platform/mouse_message_count_linux.cpp
  src/platform/raw_mouse.cpp
  src/platform/render_hook.cpp
  src/platform/signatures_windows.cpp
  src/platform/signatures_linux.cpp
)

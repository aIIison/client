# platform/: renderer chain check, present hook, window and input (task 1.2),
# the display adjustments (#497), the raw mouse thread (#1162) and the
# present path p2sr_status shows (#1167) and the client's Vulkan layer (#1177).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/platform/display_adjustments.cpp
  src/platform/latency_vendor.cpp
  src/platform/mouse_message_count_windows.cpp
  src/platform/mouse_message_count_linux.cpp
  src/platform/raw_mouse.cpp
  src/platform/present_path.cpp
  src/platform/render_hook.cpp
  src/platform/signatures_windows.cpp
  src/platform/signatures_linux.cpp
  src/platform/vulkan_layer.cpp
)

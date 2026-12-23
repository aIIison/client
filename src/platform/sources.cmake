# platform/: renderer chain check, present hook, window and input, the display
# adjustments, the raw mouse thread, the present path p2sr_status shows and the
# client's Vulkan layer.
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
  src/platform/vulkan_layer_device.cpp
  src/platform/vulkan_layer_latency.cpp
)

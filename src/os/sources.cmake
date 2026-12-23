# os/: the only OS-specific layer (task 0.6).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/os/os_windows.cpp
  src/os/os_linux.cpp
  src/os/file_sync_windows.cpp
  src/os/file_sync_linux.cpp
  src/os/http_windows.cpp
  src/os/http_linux.cpp
  src/os/text_windows.cpp
  src/os/user_data_windows.cpp
  src/os/user_data_linux.cpp
  src/os/window_windows.cpp
  src/os/window_linux.cpp
  src/os/window_sdl.cpp
  src/os/shell_windows.cpp
  src/os/shell_linux.cpp
  src/os/desktop_linux.cpp
  src/os/file_picker_windows.cpp
  src/os/file_picker_linux.cpp
  src/os/display_windows.cpp
  src/os/display_linux.cpp
  src/os/folder_watch_windows.cpp
  src/os/folder_watch_linux.cpp
  src/os/raw_input_windows.cpp
  src/os/raw_input_linux.cpp
  src/os/precise_wait_windows.cpp
  src/os/precise_wait_linux.cpp
  src/os/dxvk_windows.cpp
  src/os/dxvk_linux.cpp
  src/os/snapshot_memory_windows.cpp
  src/os/snapshot_memory_linux.cpp
  src/os/elf_imports_linux.cpp
  src/os/relaunch_windows.cpp
  src/os/relaunch_linux.cpp
  src/os/restart_cover_windows.cpp
  src/os/restart_cover_linux.cpp
)

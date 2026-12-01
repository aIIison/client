# boot/: the boot executable that starts the game with the core loaded first.
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_BOOT_SOURCES
  src/boot/boot_launch.cpp
  src/boot/boot_hooks_windows.cpp
  src/boot/boot_log_windows.cpp
  src/boot/boot_log_linux.cpp
  src/boot/main_windows.cpp
  src/boot/main_linux.cpp
  src/core/files.cpp
  src/os/os_windows.cpp
  src/os/os_linux.cpp
  src/os/text_windows.cpp
  src/os/user_data_windows.cpp
  src/os/user_data_linux.cpp
)

# the boot step's portable logic (command line, Steam library files) also goes
# into the static library, so the tests run it without the game. the core
# loads the bundled DXVK from there while p2sr.exe starts.
list(APPEND P2SR_LIBRARY_SOURCES
  src/boot/boot_launch.cpp
  src/boot/bundled_dxvk.cpp
)

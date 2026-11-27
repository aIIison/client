# boot/: the boot executable that starts the game with the core loaded first.
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_BOOT_SOURCES
  src/boot/main_windows.cpp
  src/boot/main_linux.cpp
)

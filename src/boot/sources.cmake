# boot/: the boot executable that starts the game with the core loaded first.
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_BOOT_SOURCES
  src/boot/boot_film.cpp
  src/boot/boot_launch.cpp
  src/boot/boot_instant.cpp
  src/boot/boot_update.cpp
  src/boot/boot_hooks_windows.cpp
  src/boot/boot_log_windows.cpp
  src/boot/boot_log_linux.cpp
  src/boot/main_windows.cpp
  src/boot/main_linux.cpp
  src/core/version.cpp
  src/util/cfg_text.cpp
  src/util/ed25519.cpp
  src/util/files.cpp
  src/util/folders.cpp
  src/util/json.cpp
  src/util/sha256.cpp
  src/util/zip.cpp
  src/features/demos/demo_signature.cpp
  src/features/update_check/release_check.cpp
  src/features/update_check/semver.cpp
  src/features/update_check/update_package.cpp
  src/os/http_windows.cpp
  src/os/http_linux.cpp
  src/os/os_windows.cpp
  src/os/os_linux.cpp
  src/os/file_sync_windows.cpp
  src/os/file_sync_linux.cpp
  src/os/text_windows.cpp
  src/os/user_data_windows.cpp
  src/os/user_data_linux.cpp
  src/os/process_windows.cpp
  src/os/relaunch_windows.cpp
  src/os/restart_cover_windows.cpp
  src/os/restart_cover_linux.cpp
  src/os/restart_cover_picture.cpp
  src/os/relaunch_linux.cpp
  src/os/splash_windows.cpp
  src/os/splash_linux.cpp
  src/os/taskbar_windows.cpp
  src/os/taskbar_linux.cpp
  src/os/dialog_windows.cpp
  src/os/dialog_linux.cpp
  src/os/desktop_linux.cpp
  src/features/loading/instant_launch.cpp
  src/features/loading/startup_film.cpp
  src/data/config_file.cpp
)

# the boot step's portable logic (command line, Steam library files, a
# staged update's swap) also goes into the static library, so the tests run
# it without the game. the core loads the bundled DXVK from there while
# p2sr.exe starts, and stages updates for it.
list(APPEND P2SR_LIBRARY_SOURCES
  src/boot/boot_launch.cpp
  src/boot/boot_update.cpp
  src/boot/bundled_dxvk.cpp
  src/boot/vulkan_layer_env.cpp
)

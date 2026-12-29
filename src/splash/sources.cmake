# splash/: p2sr_splash, the startup film in a program of its own.
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
set(P2SR_SPLASH_SOURCES
  src/splash/film.cpp
  src/splash/caption.cpp
  src/splash/ffmpeg_linux.cpp
  src/splash/game_windows_linux.cpp
  src/splash/main_windows.cpp
  src/splash/main_linux.cpp
  src/splash/media_reader_windows.cpp
  src/splash/media_reader_linux.cpp
  src/splash/painter_linux.cpp
  src/splash/player_windows.cpp
  src/splash/player_linux.cpp
  src/splash/runtime_library_linux.cpp
  src/splash/sound_windows.cpp
  src/splash/sound_linux.cpp
  src/splash/window_windows.cpp
  src/splash/window_linux.cpp
  src/splash/x11_linux.cpp
  src/ui/render/ui_blur.cpp
  src/util/files.cpp
  src/os/file_sync_windows.cpp
  src/os/file_sync_linux.cpp
  src/os/text_windows.cpp
  src/os/user_data_linux.cpp
)

# the Linux player uses the boot program's Steam library list.
if(NOT WIN32)
  list(APPEND P2SR_SPLASH_SOURCES src/boot/boot_launch.cpp)
endif()

# the order of the film's parts and the text over it, for the tests.
list(APPEND P2SR_LIBRARY_SOURCES
  src/splash/film.cpp
  src/splash/caption.cpp
)

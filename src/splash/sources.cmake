# splash/: p2sr_splash.exe, the startup film in a program of its own (Windows only so far).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
set(P2SR_SPLASH_SOURCES
  src/splash/film.cpp
  src/splash/main_windows.cpp
  src/splash/media_reader_windows.cpp
  src/splash/player_windows.cpp
  src/splash/sound_windows.cpp
  src/splash/window_windows.cpp
)

# the order of the film's parts, for the tests.
list(APPEND P2SR_LIBRARY_SOURCES
  src/splash/film.cpp
)

# features/: timer, cm, demos, hud, practice, fullgame, menu, settings (waves 2 and 3).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/features/demos/demos.cpp
  src/features/hud/hud.cpp
  src/features/timer/timer.cpp
  src/features/triggers/trigger_json.cpp
  src/features/triggers/triggers_file.cpp
  src/features/triggers/triggers_matcher.cpp
  src/features/triggers/triggers_model.cpp
  src/features/triggers/triggers_sar.cpp
)

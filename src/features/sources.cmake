# features/: timer, cm, demos, hud, practice, fullgame, menu, settings (waves 2 and 3).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/features/attempts/attempts.cpp
  src/features/demos/demos.cpp
  src/features/demos/engine_demo_recorder.cpp
  src/features/hotkeys/hotkeys.cpp
  src/features/ghost/ghost.cpp
  src/features/ghost/ghost_format.cpp
  src/features/hud/hud.cpp
  src/features/menu/menu_model.cpp
  src/features/menu/menu_screen.cpp
  src/features/run_mode/run_mode.cpp
  src/features/restart/restart.cpp
  src/features/settings/settings_keys.cpp
  src/features/settings/settings_model.cpp
  src/features/settings/settings_screen.cpp
  src/features/timer/timer.cpp
  src/features/triggers/triggers_base.cpp
  src/features/triggers/triggers_file.cpp
  src/features/triggers/triggers_matcher.cpp
  src/features/triggers/triggers_model.cpp
  src/features/triggers/triggers_sar.cpp
  src/features/fullgame/fullgame.cpp
  src/features/fullgame/fullgame_hud.cpp
  src/features/cm/cm_model.cpp
  src/features/cm/cm_screen.cpp
  src/features/fullgame_screen/fullgame_screen.cpp
  src/features/practice_screen/practice_screen.cpp
  src/features/demos_screen/demos_screen.cpp
  src/features/triggers/triggers_update.cpp
  src/features/game_options/game_options_model.cpp
  src/features/game_options/game_options_screen.cpp
)

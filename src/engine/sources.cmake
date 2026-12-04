# engine/: interfaces, console, game state, events from the engine (tasks 0.2, 1.3).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
# everything OS-specific goes through os/; the per-OS facts are in the
# signature files.
list(APPEND P2SR_LIBRARY_SOURCES
  src/engine/asset_mounts.cpp
  src/engine/bridge_logic.cpp
  src/engine/console.cpp
  src/engine/console_capture.cpp
  src/engine/console_log.cpp
  src/engine/console_commands.cpp
  src/engine/debug_commands.cpp
  src/engine/demo_player.cpp
  src/engine/demo_recorder_data.cpp
  src/engine/coop_bridge.cpp
  src/engine/coop_logic.cpp
  src/engine/engine_bridge.cpp
  src/engine/game_profile.cpp
  src/engine/key_values.cpp
  src/engine/map_entities.cpp
  src/engine/mod_console.cpp
  src/engine/model_reload.cpp
  src/engine/player_model.cpp
  src/engine/sound_reload.cpp
  src/engine/world_draw.cpp
  src/engine/world_view.cpp
  src/engine/portal2_context.cpp
  src/engine/save_redirect.cpp
  src/engine/scene_depth.cpp
  src/engine/signatures_windows.cpp
  src/engine/signatures_linux.cpp
  src/engine/steam_user.cpp
)

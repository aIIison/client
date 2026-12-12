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
  src/engine/key_releases.cpp
  src/engine/key_values.cpp
  src/engine/map_entities.cpp
  src/engine/mixgroup_mute.cpp
  src/engine/mod_console.cpp
  src/engine/model_reload.cpp
  src/engine/player_model.cpp
  src/engine/sound_reload.cpp
  src/engine/world_draw.cpp
  src/engine/world_view.cpp
  src/engine/portal2_context.cpp
  src/engine/save_redirect.cpp
  src/engine/savestate_service.cpp
  src/engine/scene_depth.cpp
  src/engine/savestates/address_space_windows.cpp
  src/engine/savestates/address_space_linux.cpp
  src/engine/savestates/allocator_hook_windows.cpp
  src/engine/savestates/allocator_hook_linux.cpp
  src/engine/savestates/arena.cpp
  src/engine/savestates/call_site_windows.cpp
  src/engine/savestates/call_site_linux.cpp
  src/engine/savestates/copy_pool.cpp
  src/engine/savestates/early.cpp
  src/engine/savestates/file_hooks_windows.cpp
  src/engine/savestates/file_hooks_linux.cpp
  src/engine/savestates/guard_d3d.cpp
  src/engine/savestates/guard_files.cpp
  src/engine/savestates/guard_media.cpp
  src/engine/savestates/guard_steam.cpp
  src/engine/savestates/guards.cpp
  src/engine/savestates/patches.cpp
  src/engine/savestates/patches_windows.cpp
  src/engine/savestates/patches_linux.cpp
  src/engine/savestates/snapshots.cpp
  src/engine/savestates/waits_windows.cpp
  src/engine/savestates/waits_linux.cpp
  src/engine/signatures_windows.cpp
  src/engine/signatures_linux.cpp
  src/engine/steam_user.cpp
)

# core/: library entry, Client, feature table, events, test mode, version.
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/core/client.cpp
  src/core/client/client_shutdown.cpp
  src/core/client/client_status.cpp
  src/core/client/coop_commands.cpp
  src/core/client/coop_lobby.cpp
  src/core/client/coop_part.cpp
  src/core/client/coop_partner.cpp
  src/core/client/coop_workshop.cpp
  src/core/client/demos_commands.cpp
  src/core/client/demos_part.cpp
  src/core/client/demos_play.cpp
  src/core/client/demos_stamps.cpp
  src/core/client/game_commands.cpp
  src/core/client/game_display.cpp
  src/core/client/game_part.cpp
  src/core/client/hud_commands.cpp
  src/core/client/hud_part.cpp
  src/core/client/import_commands.cpp
  src/core/client/import_part.cpp
  src/core/client/loading_part.cpp
  src/core/client/loading_restart.cpp
  src/core/client/loading_splash.cpp
  src/core/client/menus_browser.cpp
  src/core/client/menus_checklist.cpp
  src/core/client/menus_commands.cpp
  src/core/client/menus_console.cpp
  src/core/client/menus_fullgame.cpp
  src/core/client/menus_part.cpp
  src/core/client/menus_pause.cpp
  src/core/client/menus_preflight.cpp
  src/core/client/menus_submit.cpp
  src/core/client/menus_workshop.cpp
  src/core/client/mods_commands.cpp
  src/core/client/mods_part.cpp
  src/core/client/run_commands.cpp
  src/core/client/run_part.cpp
  src/core/client/run_instant.cpp
  src/core/client/run_start.cpp
  src/core/client/run_takeover.cpp
  src/core/client/settings_commands.cpp
  src/core/client/settings_game_config.cpp
  src/core/client/settings_options.cpp
  src/core/client/settings_pages.cpp
  src/core/client/settings_part.cpp
  src/core/client/tools_commands.cpp
  src/core/client/tools_part.cpp
  src/core/client/tools_practice.cpp
  src/core/client/tools_viewsnaps.cpp
  src/core/core_start.cpp
  src/core/events.cpp
  src/core/frame_metrics.cpp
  src/core/frame_summary.cpp
  src/core/latency_rows.cpp
  src/core/overlay_shapes.cpp
  src/core/test_mode.cpp
  src/core/version.cpp
)

# the shared library's entry point, one file per OS.
list(APPEND P2SR_CORE_ENTRY_SOURCES
  src/core/library_entry_windows.cpp
  src/core/library_entry_linux.cpp
)

# ui_sandbox: runs the client's UI in a plain window with fake data (task 1.2).
# *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_UI_SANDBOX_SOURCES
  tools/ui_sandbox/main_windows.cpp
  tools/ui_sandbox/main_linux.cpp
  tools/ui_sandbox/sample_hud.cpp
  tools/ui_sandbox/sample_hud_editor.cpp
  tools/ui_sandbox/sample_menu.cpp
  tools/ui_sandbox/sample_player.cpp
  tools/ui_sandbox/sample_mods.cpp
  tools/ui_sandbox/sample_modpacks.cpp
  tools/ui_sandbox/sample_custom_actions.cpp
  tools/ui_sandbox/sample_viewsnaps.cpp
  tools/ui_sandbox/sample_sar_import.cpp
  tools/ui_sandbox/sample_settings.cpp
  tools/ui_sandbox/sandbox_common.cpp
  tools/ui_sandbox/sandbox_options.cpp
  tools/ui_sandbox/sandbox_start.cpp
  tools/ui_sandbox/sample_fullgame.cpp
  tools/ui_sandbox/sample_cm.cpp
  tools/ui_sandbox/sample_cm_finish.cpp
  tools/ui_sandbox/sample_workshop_finish.cpp
  tools/ui_sandbox/sample_fullgame_menu.cpp
  tools/ui_sandbox/sample_partner.cpp
  tools/ui_sandbox/sample_practice.cpp
  tools/ui_sandbox/sample_demos.cpp
  tools/ui_sandbox/sample_workshop.cpp
  tools/ui_sandbox/sample_game_options.cpp
  tools/ui_sandbox/sample_triggers.cpp
  tools/ui_sandbox/sample_pause.cpp
  tools/ui_sandbox/sample_loading.cpp
  tools/ui_sandbox/sample_coop_lobby.cpp
  tools/ui_sandbox/sample_chat.cpp
  tools/ui_sandbox/sample_console.cpp
  tools/ui_sandbox/timeline.cpp
  tools/ui_sandbox/jump_check.cpp
)

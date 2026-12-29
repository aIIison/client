# features/: one folder a topic, each with a sources.cmake that lists its files explicitly;
# *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/features/display_format.cpp
)
foreach(topic IN ITEMS
  board_submit
  boards
  challenge_mode
  console
  coop
  custom_actions
  demo_files
  demos
  fullgame
  game_options
  hud
  import
  loading
  menus
  modpacks
  partner_screen
  partner_session
  partner_sets
  practice
  recorded_partner
  run
  settings
  subtitles
  takeover
  triggers
  update_check
  viewsnaps
  workshop
)
  include("${CMAKE_CURRENT_LIST_DIR}/${topic}/sources.cmake")
endforeach()

# frontend/: hiding the stock front end, the client's menus in place of the stock ones, the load hooks,
# the coop lobby's match session, the boot screen's stages and the leaderboard guard.
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/frontend/chat_takeover.cpp
  src/frontend/console_takeover.cpp
  src/frontend/hide_cm_popup.cpp
  src/frontend/leaderboard_guard.cpp
  src/frontend/hide_stock_menu.cpp
  src/frontend/load_hooks.cpp
  src/frontend/map_from_challenge.cpp
  src/frontend/match_lobby.cpp
  src/frontend/match_lobby_steam.cpp
  src/frontend/menu_cursor.cpp
  src/frontend/noclip_guard.cpp
  src/frontend/pause_takeover.cpp
  src/frontend/signatures_windows.cpp
  src/frontend/startup_picture.cpp
  src/frontend/startup_stages.cpp
  src/frontend/signatures_linux.cpp
)

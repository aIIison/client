# frontend/: front-end trims (task 2.6) and the menu cursor (#177).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/frontend/hide_stock_menu.cpp
  src/frontend/menu_cursor.cpp
  src/frontend/pause_takeover.cpp
  src/frontend/signatures_windows.cpp
  src/frontend/signatures_linux.cpp
)

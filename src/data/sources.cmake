# data/: SQLite store, config file and the CM map tables (task 1.4).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/data/board_maps.cpp
  src/data/cm_maps.cpp
  src/data/config.cpp
  src/data/config_file.cpp
  src/data/game_maps.cpp
  src/data/checkpoints.cpp
  src/data/store.cpp
  src/data/store_cache.cpp
  src/data/store_database.cpp
  src/data/store_imports.cpp
  src/data/store_worker.cpp
)

# data/: the SQLite store, the settings files and the map tables.
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/data/board_maps.cpp
  src/data/checkpoints.cpp
  src/data/cm_maps.cpp
  src/data/config.cpp
  src/data/config_file.cpp
  src/data/config_storage.cpp
  src/data/game_maps.cpp
  src/data/partner_segments.cpp
  src/data/store.cpp
  src/data/store_cache.cpp
  src/data/store_database.cpp
  src/data/store_imports.cpp
  src/data/store_runs.cpp
  src/data/store_worker.cpp
)

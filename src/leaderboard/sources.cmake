# leaderboard/: board client, cache and demo downloads (task 2.10).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/leaderboard/board.cpp
  src/leaderboard/leaderboard.cpp
  src/leaderboard/leaderboard_demos.cpp
)

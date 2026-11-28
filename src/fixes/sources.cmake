# fixes/: performance fixes ported from p2boost (task 2.7).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/fixes/signatures_windows.cpp
  src/fixes/signatures_linux.cpp
)

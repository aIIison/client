# util/: general helpers that don't know the client: colours, files, folders, SHA-256, BLAKE3, Ed25519, JSON, zip, the
# job queue, upstream data set updates.
# util depends only on os/ and the standard library; util/memory/ lists its own files.
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/util/blake3.cpp
  src/util/cfg_text.cpp
  src/util/colour.cpp
  src/util/ed25519.cpp
  src/util/files.cpp
  src/util/folders.cpp
  src/util/job_queue.cpp
  src/util/json.cpp
  src/util/run_id.cpp
  src/util/sha256.cpp
  src/util/upstream.cpp
  src/util/zip.cpp
)

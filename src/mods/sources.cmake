# mods/: mod loader and API implementation (task 2.9) and the Mods page (task 3.10).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/mods/mod_api_check.c
  src/mods/mod_loader.cpp
  src/mods/mod_manifest.cpp
  src/mods/mod_platform_windows.cpp
  src/mods/mod_platform_linux.cpp
  src/mods/mods_screen.cpp
)

# the public mod API must stay plain C: compile its check as strict C99
# (C11 on MSVC, which has no C99 mode) with pedantic errors.
set_source_files_properties(src/mods/mod_api_check.c PROPERTIES COMPILE_OPTIONS
  "$<$<C_COMPILER_ID:MSVC>:/std:c11>;$<$<NOT:$<C_COMPILER_ID:MSVC>>:-std=c99;-pedantic-errors>"
)

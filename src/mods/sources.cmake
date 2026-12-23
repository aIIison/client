# mods/: mod loader and API implementation (task 2.9) and the Mods page (task 3.10).
# list every file explicitly.
list(APPEND P2SR_LIBRARY_SOURCES
  src/mods/approved_content_mods.cpp
  src/mods/client_ids.cpp
  src/mods/content_files.cpp
  src/mods/mod_api_check.c
  src/mods/mod_api.cpp
  src/mods/mod_loader.cpp
  src/mods/mod_manifest.cpp
  src/mods/mod_status.cpp
  src/mods/mods_screen.cpp
)

# the OS a mod's manifest is checked against: a build define, not a per-OS file.
if(WIN32)
  set(P2SR_MOD_PLATFORM windows)
else()
  set(P2SR_MOD_PLATFORM linux)
endif()
set_source_files_properties(src/mods/mod_manifest.cpp PROPERTIES COMPILE_DEFINITIONS "P2SR_MOD_PLATFORM=\"${P2SR_MOD_PLATFORM}\"")
# the public mod API must stay plain C: compile its check as strict C99
# (C11 on MSVC, which has no C99 mode) with pedantic errors.
set_source_files_properties(src/mods/mod_api_check.c PROPERTIES COMPILE_OPTIONS
  "$<$<C_COMPILER_ID:MSVC>:/std:c11>;$<$<NOT:$<C_COMPILER_ID:MSVC>>:-std=c99;-pedantic-errors>"
)

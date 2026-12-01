# builds the hud_value example with the SDK's helper. On its own:
#   cmake -S . -B build -A Win32 && cmake --build build --config Release   (Windows)
#   cmake -S . -B build && cmake --build build                             (Linux)
# then copy build/mods/hud_value (Windows: build/Release/mods/hud_value) into <user data>/mods/.
cmake_minimum_required(VERSION 3.24)
project(hud_value C)

include("${CMAKE_CURRENT_LIST_DIR}/../../../sdk/p2sr_mod.cmake")

p2sr_add_mod(hud_value
  MANIFEST mod.json
  SOURCES hud_value.c
  FILES top_speed.rml LICENSE
  # the client's build lays the examples out apart from its own mods/ folder;
  # built on their own, they go to the helper's default.
  OUTPUT ${P2SR_EXAMPLE_MODS_OUTPUT}
)
# sqrtf comes from libm on Linux.
if(NOT WIN32)
  target_link_libraries(hud_value PRIVATE m)
endif()

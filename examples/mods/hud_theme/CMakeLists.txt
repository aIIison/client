# lays out the hud_theme example with the SDK's helper: a content mod has no
# code, so the target only copies its files into build/mods/hud_theme.
cmake_minimum_required(VERSION 3.24)
project(hud_theme NONE)

include("${CMAKE_CURRENT_LIST_DIR}/../../../sdk/p2sr_mod.cmake")

p2sr_add_mod(hud_theme
  MANIFEST mod.json
  FILES big_timer.rml LICENSE
  # the client's build lays the examples out apart from its own mods/ folder;
  # built on their own, they go to the helper's default.
  OUTPUT ${P2SR_EXAMPLE_MODS_OUTPUT}
)

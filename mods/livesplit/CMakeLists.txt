# the LiveSplit bridge (task 3.8), the client's first-party mod, built with
# the SDK's helper like any other mod. The client's build adds it; on its own:
#   cmake -S . -B build -A Win32 && cmake --build build --config Release   (Windows)
#   cmake -S . -B build && cmake --build build                             (Linux)
cmake_minimum_required(VERSION 3.24)
project(livesplit C)

include("${CMAKE_CURRENT_LIST_DIR}/../../sdk/p2sr_mod.cmake")

# the build picks the OS file; no other source knows the platform.
if(WIN32)
  set(P2SR_LIVESPLIT_OS src/livesplit_os_windows.c)
else()
  set(P2SR_LIVESPLIT_OS src/livesplit_os_linux.c)
endif()

p2sr_add_mod(livesplit
  MANIFEST mod.json
  SOURCES src/livesplit.c src/livesplit_bridge.c src/livesplit_protocol.c ${P2SR_LIVESPLIT_OS}
  FILES README.md
)
set_target_properties(livesplit PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
if(WIN32)
  target_link_libraries(livesplit PRIVATE ws2_32)
  target_compile_definitions(livesplit PRIVATE WIN32_LEAN_AND_MEAN)
  target_compile_options(livesplit PRIVATE /W4 /WX)
else()
  target_link_libraries(livesplit PRIVATE pthread)
  target_compile_options(livesplit PRIVATE -Wall -Wextra -Werror)
endif()

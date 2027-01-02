cmake_minimum_required(VERSION 3.24)
project(p2sr_client LANGUAGES C CXX)

# the client's version: a release build's comes from its tag, as the release
# workflow builds tag v1.2.3 with P2SR_VERSION=1.2.3 (as -D or in the
# environment). Any other build is 0.0.0-dev.<commits>+<short hash>, .dirty
# with local changes (#822), worked out by cmake/version.cmake on every build
# (the p2sr_version target). It is compiled in from the generated
# p2sr_version.h (core/version.h) and written next to the binaries as
# version.txt, which scripts/package.ps1 names the packages after.
if(NOT P2SR_VERSION AND DEFINED ENV{P2SR_VERSION} AND NOT "$ENV{P2SR_VERSION}" STREQUAL "")
  set(P2SR_VERSION "$ENV{P2SR_VERSION}")
endif()
if(P2SR_VERSION AND NOT P2SR_VERSION MATCHES "^[0-9]+[.][0-9]+[.][0-9]+(-[0-9A-Za-z.]+)?$")
  message(FATAL_ERROR "P2SR_VERSION '${P2SR_VERSION}' isn't a version like 1.2.3 or 1.2.3-rc.1")
endif()
set(P2SR_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
# the demo signing key: a release build's from the P2SR_DEMO_SIGNING_KEY
# secret, compiled in masked as p2sr_demo_key.h; any other build signs with
# the development key (#980, docs/releasing.md).
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/demo_key.cmake")

if(NOT WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "P2SR Client targets Portal 2 on Windows and Linux")
endif()
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Portal 2 is 32-bit; use the vs2022-x86 or linux-x86 preset")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# the areas' folders, for #include.
set(P2SR_AREAS
  os
  boot
  splash
  util
  util/memory
  core
  engine
  platform
  ui
  data
  features
  fixes
  frontend
  mods
  leaderboard
)

set(P2SR_INCLUDE_DIRECTORIES "${P2SR_GENERATED_DIR}")
foreach(area IN LISTS P2SR_AREAS)
  list(APPEND P2SR_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/src/${area}")
endforeach()
# the game's own classes.
list(APPEND P2SR_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/src/source_sdk")

# the version, again on every build: the header changes only with it.
add_custom_target(p2sr_version ALL
  COMMAND ${CMAKE_COMMAND} "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}" "-DHEADER=${P2SR_GENERATED_DIR}/p2sr_version.h"
          "-DTEXT=${P2SR_GENERATED_DIR}/version.txt" "-DRELEASE=${P2SR_VERSION}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.cmake"
  BYPRODUCTS "${P2SR_GENERATED_DIR}/p2sr_version.h" "${P2SR_GENERATED_DIR}/version.txt"
  COMMENT "P2SR Client version"
  VERBATIM
)

# a new file is built without being listed anywhere: the ones below src/ are the core library's, which the
# tests link too. src/boot/ and src/splash/ are the two other programs', but for these, which the library has.
set(P2SR_SHARED_PROGRAM_SOURCES
  src/boot/boot_launch.cpp
  src/boot/boot_update.cpp
  src/boot/bundled_dxvk.cpp
  src/boot/vulkan_layer_env.cpp
  src/splash/caption.cpp
  src/splash/film.cpp
  src/splash/letters.cpp
  src/splash/menu_sound.cpp
  src/splash/question.cpp
)
function(p2sr_find_sources list_name)
  file(GLOB_RECURSE found CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" ${ARGN})
  set(${list_name} ${found} PARENT_SCOPE)
endfunction()
p2sr_find_sources(P2SR_LIBRARY_SOURCES src/*.cpp src/*.c)
list(FILTER P2SR_LIBRARY_SOURCES EXCLUDE REGEX "^src/(boot|splash)/|/library_entry_")
list(APPEND P2SR_LIBRARY_SOURCES ${P2SR_SHARED_PROGRAM_SOURCES})
# the core library's entry point.
p2sr_find_sources(P2SR_CORE_ENTRY_SOURCES src/core/library_entry_*.cpp)
p2sr_find_sources(P2SR_BOOT_SOURCES src/boot/*.cpp)
p2sr_find_sources(P2SR_SPLASH_SOURCES src/splash/*.cpp)
list(REMOVE_ITEM P2SR_BOOT_SOURCES ${P2SR_SHARED_PROGRAM_SOURCES})
list(REMOVE_ITEM P2SR_SPLASH_SOURCES ${P2SR_SHARED_PROGRAM_SOURCES})
p2sr_find_sources(P2SR_UI_SANDBOX_SOURCES tools/ui_sandbox/*.cpp)
p2sr_find_sources(P2SR_TEST_SOURCES tests/test_*.cpp tests/fake_game/*.cpp)
p2sr_find_sources(P2SR_BRIDGE_TEST_SOURCES tests/bridge/*.cpp)
list(REMOVE_ITEM P2SR_TEST_SOURCES ${P2SR_BRIDGE_TEST_SOURCES})

# what talks to the running game: the files of the class EngineBridge. tests/fake_game/fake_game.cpp has every one of its
# functions too, and takes their place in the unit tests and ui_sandbox.
set(P2SR_GAME_SOURCES ${P2SR_LIBRARY_SOURCES})
list(FILTER P2SR_GAME_SOURCES INCLUDE REGEX "^src/engine/bridge/(bridge_[a-z_]+|[a-z_]+_bridge)[.]cpp$")
list(REMOVE_ITEM P2SR_GAME_SOURCES src/engine/bridge/bridge_logic.cpp)
list(REMOVE_ITEM P2SR_LIBRARY_SOURCES ${P2SR_GAME_SOURCES})

# the in-game test mode (docs/testing.md). the unit tests always have it, the core only when it is asked for, so that a
# build nobody thought about is one for players.
option(P2SR_IN_GAME_TESTS "Build the in-game test mode into p2sr_core" OFF)
p2sr_find_sources(P2SR_IN_GAME_SOURCES tests/in_game/*.cpp)
list(REMOVE_ITEM P2SR_TEST_SOURCES ${P2SR_IN_GAME_SOURCES})

# *_windows and *_linux files are picked by the OS being built for.
if(WIN32)
  set(P2SR_OTHER_OS_PATTERN "_linux\\.(cpp|c|S)$")
else()
  set(P2SR_OTHER_OS_PATTERN "_windows\\.(cpp|c|asm)$")
endif()
foreach(list_name P2SR_LIBRARY_SOURCES P2SR_CORE_ENTRY_SOURCES P2SR_BOOT_SOURCES P2SR_SPLASH_SOURCES P2SR_UI_SANDBOX_SOURCES P2SR_TEST_SOURCES P2SR_IN_GAME_SOURCES)
  list(FILTER ${list_name} EXCLUDE REGEX "${P2SR_OTHER_OS_PATTERN}")
endforeach()

# one place for the flags every first-party target uses.
function(p2sr_configure_target target)
  target_include_directories(${target} PRIVATE ${P2SR_INCLUDE_DIRECTORIES})
  add_dependencies(${target} p2sr_version)
  if(MSVC)
    target_compile_definitions(${target} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0601)
    target_compile_options(${target} PRIVATE /W4 /WX /permissive- /Zc:__cplusplus /utf-8 /external:W0)
    # keep EBP frames: the savestates walk the stack through our hooks with
    # RtlCaptureStackBackTrace, which follows them on x86 (#1202). /O2 drops
    # them; the Visual Studio generator used to add /Oy- itself.
    target_compile_options(${target} PRIVATE /Oy-)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -fvisibility=hidden)
    # float math in SSE2, as MSVC does it: x87 keeps extra digits wherever a value stays in a register,
    # so the same formula could round differently from one build to the next.
    target_compile_options(${target} PRIVATE -msse2 -mfpmath=sse)
    # Linux calls everything as cdecl, so MSVC's words for the other conventions are nothing there (src/os/abi.h).
    target_compile_definitions(${target} PRIVATE __thiscall= __stdcall= __fastcall=)
    # the game ships its own runtime libraries; ours must never clash with them.
    target_link_options(${target} PRIVATE -static-libstdc++ -static-libgcc)
  endif()
endfunction()

# the standard library's headers, compiled once for a target instead of once for each file: a build
# takes a third less time on Windows, a fifth less on Linux. off with a compiler launcher (ccache),
# which may reuse less with them: so CI still finds a missing standard #include. none of our own
# headers belong here, as a change to one would rebuild everything.
set(P2SR_PRECOMPILED_HEADERS
  algorithm array atomic chrono cmath cstddef cstdint cstdio cstdlib cstring
  filesystem iterator memory mutex string system_error thread utility vector
)
function(p2sr_precompile_headers target)
  if(CMAKE_CXX_COMPILER_LAUNCHER)
    return()
  endif()
  foreach(header IN LISTS P2SR_PRECOMPILED_HEADERS)
    target_precompile_headers(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:<${header}$<ANGLE-R>>")
  endforeach()
endfunction()

add_subdirectory(third_party)

# the static library holds every area so the tests can link it without the
# game; the shared library adds the bridge to the game and the per-OS entry
# point.
add_library(p2sr_core_lib STATIC ${P2SR_LIBRARY_SOURCES})
p2sr_configure_target(p2sr_core_lib)
p2sr_precompile_headers(p2sr_core_lib)
# the store (src/data/) is the only user of SQLite.
target_link_libraries(p2sr_core_lib PRIVATE sqlite3)
# the UI (task 1.2): RmlUi, and DXVK-native's <d3d9.h> on Linux. public, so
# ui_sandbox and the tests include the UI headers the same way.
target_link_libraries(p2sr_core_lib PUBLIC rmlui dxvk_native_headers)
# the world overlay's labels (#388) and the startup film's text rasterise the
# theme's font with the FreeType RmlUi uses.
target_link_libraries(p2sr_core_lib PRIVATE freetype)
# PNG and JPEG pictures (ui_png.cpp): stb_image.
target_link_libraries(p2sr_core_lib PRIVATE stb_image)
# the demo signature (demos/demo_signature.cpp, #980): Ed25519.
target_link_libraries(p2sr_core_lib PRIVATE monocypher)
target_include_directories(p2sr_core_lib PUBLIC ${P2SR_INCLUDE_DIRECTORIES})
if(MSVC)
  target_compile_options(p2sr_core_lib PRIVATE /guard:cf)
endif()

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

# the bridge to the running game. it and the core library call each other, which two archives can't do with every linker:
# so this is no archive, and its object files go straight into each program that names it.
add_library(p2sr_game_lib OBJECT ${P2SR_GAME_SOURCES})
p2sr_configure_target(p2sr_game_lib)
p2sr_precompile_headers(p2sr_game_lib)
target_link_libraries(p2sr_game_lib PUBLIC rmlui dxvk_native_headers)
if(MSVC)
  target_compile_options(p2sr_game_lib PRIVATE /guard:cf)
endif()

add_library(p2sr_core SHARED ${P2SR_CORE_ENTRY_SOURCES})
p2sr_configure_target(p2sr_core)
# the whole library: what adds itself (src/core/component.h) is named by nothing that a linker would follow.
target_link_libraries(p2sr_core PRIVATE p2sr_game_lib "$<LINK_LIBRARY:WHOLE_ARCHIVE,p2sr_core_lib>")
set_target_properties(p2sr_core PROPERTIES OUTPUT_NAME p2sr_core PREFIX "")
if(P2SR_IN_GAME_TESTS)
  target_sources(p2sr_core PRIVATE ${P2SR_IN_GAME_SOURCES})
endif()
if(MSVC)
  target_compile_options(p2sr_core PRIVATE /guard:cf)
  target_link_options(p2sr_core PRIVATE /guard:cf /DEBUG:FULL)
  set_target_properties(p2sr_core PROPERTIES
    PDB_NAME p2sr_core
    PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>"
  )
else()
  # the game loads the core first. hide even the static runtime and the templates from its headers
  # so the game's modules keep using their own C++ library.
  set(P2SR_CORE_EXPORTS "${CMAKE_CURRENT_BINARY_DIR}/p2sr_core.map")
  file(CONFIGURE OUTPUT "${P2SR_CORE_EXPORTS}" CONTENT [=[
{
  global:
    __libc_start_main;
    p2sr_core_version;
    vkNegotiateLoaderLayerInterfaceVersion;
  local: *;
};
]=])
  set_property(TARGET p2sr_core APPEND PROPERTY LINK_DEPENDS "${P2SR_CORE_EXPORTS}")
  target_link_options(p2sr_core PRIVATE -Wl,--no-undefined "-Wl,--version-script=${P2SR_CORE_EXPORTS}")
  target_link_libraries(p2sr_core PRIVATE ${CMAKE_DL_LIBS} pthread)
endif()

add_executable(p2sr ${P2SR_BOOT_SOURCES})
p2sr_configure_target(p2sr)
set_target_properties(p2sr PROPERTIES OUTPUT_NAME p2sr)
# what it shares with the client. only what it uses of that is linked.
target_link_libraries(p2sr PRIVATE p2sr_core_lib)
if(MSVC)
  # the boot executable starts a GUI game; it must not open a console window.
  set_target_properties(p2sr PROPERTIES WIN32_EXECUTABLE ON)
  target_compile_options(p2sr PRIVATE /guard:cf)
  # the process is the game's: like portal2.exe it must be large-address-aware,
  # or the 32-bit game gets 2 GB instead of 4 and -vulkan runs out of address
  # space loading a map (docs/re/loader.md, "The executable's header").
  target_link_options(p2sr PRIVATE /guard:cf /DEBUG:FULL /LARGEADDRESSAWARE)
  # the client's icon (res/p2sr.ico) on the executable.
  target_sources(p2sr PRIVATE src/boot/p2sr.rc)
else()
  target_link_libraries(p2sr PRIVATE ${CMAKE_DL_LIBS} pthread)
endif()

# the startup film (src/splash/). whatever the system has to have for it is only this program's: p2sr starts without. on
# Linux it finds all of that when it runs.
add_executable(p2sr_splash ${P2SR_SPLASH_SOURCES})
p2sr_configure_target(p2sr_splash)
if(WIN32)
  set_target_properties(p2sr_splash PROPERTIES WIN32_EXECUTABLE ON)
  target_compile_options(p2sr_splash PRIVATE /guard:cf)
  target_link_options(p2sr_splash PRIVATE /guard:cf)
  target_link_libraries(p2sr_splash PRIVATE p2sr_core_lib freetype d3d11 dcomp dxgi mf mfplat mfreadwrite mfuuid xaudio2)
  target_sources(p2sr_splash PRIVATE src/boot/p2sr.rc)
else()
  target_link_libraries(p2sr_splash PRIVATE p2sr_core_lib freetype ${CMAKE_DL_LIBS} pthread)
endif()

add_executable(ui_sandbox ${P2SR_UI_SANDBOX_SOURCES} tests/fake_game/fake_game.cpp)
p2sr_configure_target(ui_sandbox)
target_link_libraries(ui_sandbox PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,p2sr_core_lib>")
# its Sandbox, every sample screen by value, takes more of main's stack than
# the 1 MB a Windows main thread has; give it the 8 MB a Linux one has.
if(MSVC)
  target_link_options(ui_sandbox PRIVATE /STACK:8388608)
endif()

# the UI's documents and theme sit next to the binaries in ui/, where the core
# looks for them (Client: <core folder>/ui).
add_custom_command(TARGET p2sr_core POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/theme" "$<TARGET_FILE_DIR:p2sr_core>/ui/theme"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/test" "$<TARGET_FILE_DIR:p2sr_core>/ui/test"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/screens" "$<TARGET_FILE_DIR:p2sr_core>/ui/screens"
  # the shipped base trigger sets, installed into user data at startup.
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/src/features/triggers/base" "$<TARGET_FILE_DIR:p2sr_core>/triggers/base"
  # the shipped base viewsnap routes, read where they ship.
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/src/features/viewsnaps/base" "$<TARGET_FILE_DIR:p2sr_core>/viewsnaps/base"
  VERBATIM
)
add_custom_command(TARGET p2sr_core POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${P2SR_GENERATED_DIR}/version.txt" "$<TARGET_FILE_DIR:p2sr_core>/version.txt"
  VERBATIM
)

# converts a portal2-mtriggers checkout into those sets (scripts/triggers_base.ps1).
add_executable(triggers_import tools/triggers_import/main.cpp)
p2sr_configure_target(triggers_import)
target_link_libraries(triggers_import PRIVATE p2sr_game_lib p2sr_core_lib)

# converts srconfigs' viewsnap.cfg into the base viewsnap routes (src/features/viewsnaps/base).
add_executable(viewsnaps_import tools/viewsnaps_import/main.cpp)
p2sr_configure_target(viewsnaps_import)
target_link_libraries(viewsnaps_import PRIVATE p2sr_game_lib p2sr_core_lib)

# checks demos against the moderators' Plugin Demo Data format (docs/verification.md).
add_executable(demo_validator tools/demo_validator/main.cpp)
p2sr_configure_target(demo_validator)
target_link_libraries(demo_validator PRIVATE p2sr_game_lib p2sr_core_lib)

# compares a session demo's recorded partner with its run.
add_executable(partner_check tools/partner_check/main.cpp tools/partner_check/compare.cpp)
p2sr_configure_target(partner_check)
target_link_libraries(partner_check PRIVATE p2sr_game_lib p2sr_core_lib)

# chooses the recorded partner's All Main Courses segments from speedrun.com.
set(P2SR_PARTNER_SEGMENT_SOURCES
  tools/partner_segments/picker.cpp
  tools/partner_segments/reading.cpp
  tools/partner_segments/writing.cpp
)
add_executable(partner_segments tools/partner_segments/main.cpp ${P2SR_PARTNER_SEGMENT_SOURCES})
p2sr_configure_target(partner_segments)
target_link_libraries(partner_segments PRIVATE p2sr_game_lib p2sr_core_lib)

enable_testing()

add_executable(p2sr_tests ${P2SR_TEST_SOURCES} ${P2SR_IN_GAME_SOURCES} ${P2SR_PARTNER_SEGMENT_SOURCES}
  tools/partner_check/compare.cpp)
target_include_directories(p2sr_tests PRIVATE tests tools)
p2sr_configure_target(p2sr_tests)
p2sr_precompile_headers(p2sr_tests)
target_link_libraries(p2sr_tests PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,p2sr_core_lib>" sqlite3)
# the client tests keep whole Clients (half a megabyte each) on the stack;
# give Windows the 8 MB a Linux main thread has instead of its 1 MB.
if(MSVC)
  target_link_options(p2sr_tests PRIVATE /STACK:8388608)
endif()
add_test(NAME p2sr_tests COMMAND p2sr_tests)

# the few tests of the real bridge, in a process without the game.
add_executable(p2sr_bridge_tests ${P2SR_BRIDGE_TEST_SOURCES} tests/test_main.cpp)
target_include_directories(p2sr_bridge_tests PRIVATE tests)
p2sr_configure_target(p2sr_bridge_tests)
target_link_libraries(p2sr_bridge_tests PRIVATE p2sr_game_lib "$<LINK_LIBRARY:WHOLE_ARCHIVE,p2sr_core_lib>" sqlite3)
if(MSVC)
  target_link_options(p2sr_bridge_tests PRIVATE /STACK:8388608)
endif()
add_test(NAME p2sr_bridge_tests COMMAND p2sr_bridge_tests)

# updating with scripts/install.ps1 keeps a player's own mods and triggers (#509).
find_program(P2SR_POWERSHELL NAMES pwsh powershell)
if(P2SR_POWERSHELL)
  add_test(NAME install_script
    COMMAND ${P2SR_POWERSHELL} -NoProfile -File ${CMAKE_SOURCE_DIR}/scripts/test_install.ps1)
endif()

# scripts/get.sh installs the newest Linux package and refuses a damaged one (#1986).
if(UNIX)
  add_test(NAME boot_script COMMAND sh ${CMAKE_SOURCE_DIR}/scripts/test_boot.sh $<TARGET_FILE:p2sr> $<TARGET_FILE:p2sr_core>)
  add_test(NAME get_script COMMAND sh ${CMAKE_SOURCE_DIR}/scripts/test_get.sh)
  add_test(NAME linux_exports COMMAND sh ${CMAKE_SOURCE_DIR}/scripts/check_exports.sh
    $<TARGET_FILE:p2sr_core> $<TARGET_FILE:p2sr> $<TARGET_FILE:test_mod> $<TARGET_FILE:hud_value> $<TARGET_FILE:livesplit>)
endif()

# what CI builds starts on systems with this glibc or a newer one (scripts/linux_sysroot.sh). a build
# against the system's own libraries runs on that system, so it isn't checked.
if(UNIX AND CMAKE_SYSROOT)
  add_test(NAME oldest_glibc COMMAND sh ${CMAKE_SOURCE_DIR}/scripts/check_glibc.sh 2.35
    $<TARGET_FILE:p2sr> $<TARGET_FILE:p2sr_splash> $<TARGET_FILE:p2sr_core> $<TARGET_FILE:livesplit>)
endif()

# the native mod the mod loader's tests load (examples/mods/test_mod, task 2.9).
add_library(test_mod MODULE examples/mods/test_mod/test_mod.c)
set_target_properties(test_mod PROPERTIES PREFIX "" C_STANDARD 99 C_STANDARD_REQUIRED ON)
target_include_directories(test_mod PRIVATE sdk)
add_dependencies(p2sr_tests test_mod p2sr p2sr_core p2sr_splash)
target_compile_definitions(p2sr_tests PRIVATE
  P2SR_BOOT_PROGRAM="$<TARGET_FILE:p2sr>"
  P2SR_CORE_LIBRARY="$<TARGET_FILE:p2sr_core>"
  P2SR_SPLASH_PROGRAM="$<TARGET_FILE:p2sr_splash>"
  P2SR_TEST_MOD_LIBRARY="$<TARGET_FILE:test_mod>"
  P2SR_TEST_MOD_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/examples/mods/test_mod"
)

# the made-up fast mouse tests/game/mouse_cost.ps1 preloads into its hidden game (#1165).
if(UNIX)
  add_library(mouse_feed MODULE tests/game/mouse_feed_linux.cpp)
  p2sr_configure_target(mouse_feed)
  set_target_properties(mouse_feed PROPERTIES PREFIX "")
  target_link_libraries(mouse_feed PRIVATE ${CMAKE_DL_LIBS})
endif()

# the example mods (examples/mods, task 3.10), built with the SDK's helper the
# way any mod is; the mod tests load the folders it lays out. They go to
# example_mods/, not mods/: the client loads every mod in its own mods/ folder
# as first-party (#174), and that is only the LiveSplit bridge.
get_property(P2SR_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(P2SR_MULTI_CONFIG)
  set(P2SR_EXAMPLE_MODS_OUTPUT "${CMAKE_BINARY_DIR}/$<CONFIG>/example_mods")
else()
  set(P2SR_EXAMPLE_MODS_OUTPUT "${CMAKE_BINARY_DIR}/example_mods")
endif()
add_subdirectory(examples/mods/hud_theme)
add_subdirectory(examples/mods/hud_value)
add_dependencies(p2sr_tests hud_theme hud_value)
target_compile_definitions(p2sr_tests PRIVATE
  P2SR_HUD_THEME_FOLDER="$<GENEX_EVAL:$<TARGET_PROPERTY:hud_theme,P2SR_MOD_FOLDER>>"
  P2SR_HUD_VALUE_FOLDER="$<GENEX_EVAL:$<TARGET_PROPERTY:hud_value,P2SR_MOD_FOLDER>>"
)

# the LiveSplit bridge (mods/livesplit, task 3.8), the client's first-party
# mod, built with the SDK's helper into the client's mods/ folder, where the
# loader finds it (#174). The tests compile its protocol and socket
# code directly and load the folder the helper lays out.
add_subdirectory(mods/livesplit)
add_dependencies(p2sr_tests livesplit)
if(WIN32)
  target_sources(p2sr_tests PRIVATE mods/livesplit/src/livesplit_protocol.c mods/livesplit/src/livesplit_os_windows.c)
  target_link_libraries(p2sr_tests PRIVATE ws2_32)
else()
  target_sources(p2sr_tests PRIVATE mods/livesplit/src/livesplit_protocol.c mods/livesplit/src/livesplit_os_linux.c)
  target_link_libraries(p2sr_tests PRIVATE pthread)
endif()
target_compile_definitions(p2sr_tests PRIVATE
  P2SR_LIVESPLIT_FOLDER="$<GENEX_EVAL:$<TARGET_PROPERTY:livesplit,P2SR_MOD_FOLDER>>"
)

# the first-party mods the build ships (#979), each by the SHA-256 of the
# library it just made: only a mod whose library hashes to its entry is
# first-party, wherever it sits. The list is compiled into the client
# (src/mods/first_party_mods.h), so a development build's list holds its own
# libraries and the demos' checksum of the client covers it.
set(P2SR_FIRST_PARTY_MODS livesplit)
if(P2SR_MULTI_CONFIG)
  set(P2SR_FIRST_PARTY_SOURCE "${P2SR_GENERATED_DIR}/$<CONFIG>/first_party_mods.cpp")
else()
  set(P2SR_FIRST_PARTY_SOURCE "${P2SR_GENERATED_DIR}/first_party_mods.cpp")
endif()
set(P2SR_FIRST_PARTY_ARGUMENTS)
foreach(mod IN LISTS P2SR_FIRST_PARTY_MODS)
  # the mod's folder is <output>/<id>.
  get_target_property(mod_folder ${mod} P2SR_MOD_FOLDER)
  get_filename_component(mod_id "${mod_folder}" NAME)
  list(APPEND P2SR_FIRST_PARTY_ARGUMENTS "${mod_id}" "$<TARGET_FILE:${mod}>")
endforeach()
add_custom_command(OUTPUT "${P2SR_FIRST_PARTY_SOURCE}"
  COMMAND ${CMAKE_COMMAND} "-DOUTPUT=${P2SR_FIRST_PARTY_SOURCE}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/first_party_mods.cmake" ${P2SR_FIRST_PARTY_ARGUMENTS}
  DEPENDS ${P2SR_FIRST_PARTY_MODS} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/first_party_mods.cmake"
  COMMENT "First-party mod hashes"
  VERBATIM
)
target_sources(p2sr_core_lib PRIVATE "${P2SR_FIRST_PARTY_SOURCE}")

# P2SR Client mod SDK: one CMake function that builds a mod and lays out its
# folder, ready to copy into <user data>/mods/. MIT-licensed like the rest of
# sdk/ (see sdk/LICENSE). Needs CMake 3.24 or newer.
#
#   include(path/to/sdk/p2sr_mod.cmake)
#   p2sr_add_mod(<target>
#     MANIFEST <path to mod.json>
#     [SOURCES <C or C++ files>...]    # a native mod; leave out for a content mod
#     [FILES <files next to mod.json>...]
#     [OUTPUT <folder>])
#
# The mod folder is <OUTPUT>/<id>/, with the id read from mod.json. OUTPUT
# defaults to <build>/mods, or <build>/<config>/mods with a multi-config
# generator. mod.json and every file in FILES (relative to mod.json's folder,
# subfolders kept) are copied there on every build. With SOURCES the target is
# a 32-bit shared library placed at the path mod.json names for this OS under
# "native"; without, the target only lays out the folder. Either way the
# target's P2SR_MOD_FOLDER property is the mod folder (it may hold $<CONFIG>: read it through $<GENEX_EVAL:...>).
include_guard(GLOBAL)

set(P2SR_SDK_DIR "${CMAKE_CURRENT_LIST_DIR}" CACHE INTERNAL "The P2SR Client mod SDK folder")

function(p2sr_add_mod target)
  cmake_parse_arguments(PARSE_ARGV 1 mod "" "MANIFEST;OUTPUT" "SOURCES;FILES")
  if(NOT mod_MANIFEST)
    message(FATAL_ERROR "p2sr_add_mod(${target}): MANIFEST names the mod's mod.json")
  endif()
  get_filename_component(manifest "${mod_MANIFEST}" ABSOLUTE)
  get_filename_component(folder "${manifest}" DIRECTORY)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")

  file(READ "${manifest}" text)
  string(JSON id ERROR_VARIABLE problem GET "${text}" id)
  if(problem)
    message(FATAL_ERROR "p2sr_add_mod(${target}): ${manifest} has no id (${problem})")
  endif()

  if(NOT mod_OUTPUT)
    get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(multi_config)
      set(mod_OUTPUT "${CMAKE_BINARY_DIR}/$<CONFIG>/mods")
    else()
      set(mod_OUTPUT "${CMAKE_BINARY_DIR}/mods")
    endif()
  endif()
  set(layout "${mod_OUTPUT}/${id}")

  # mod.json and the files, copied whenever the target builds.
  set(copy COMMAND ${CMAKE_COMMAND} -E make_directory "${layout}"
           COMMAND ${CMAKE_COMMAND} -E copy_if_different "${manifest}" "${layout}/mod.json")
  foreach(file IN LISTS mod_FILES)
    get_filename_component(subfolder "${file}" DIRECTORY)
    list(APPEND copy COMMAND ${CMAKE_COMMAND} -E make_directory "${layout}/${subfolder}"
                     COMMAND ${CMAKE_COMMAND} -E copy_if_different "${folder}/${file}" "${layout}/${file}")
  endforeach()

  if(NOT mod_SOURCES)
    add_custom_target(${target} ALL ${copy} VERBATIM)
    set_target_properties(${target} PROPERTIES P2SR_MOD_FOLDER "${layout}")
    return()
  endif()

  # a native mod: the library goes where mod.json says, for this OS.
  if(WIN32)
    set(platform windows)
  else()
    set(platform linux)
  endif()
  string(JSON library ERROR_VARIABLE problem GET "${text}" native ${platform})
  if(problem)
    message(FATAL_ERROR "p2sr_add_mod(${target}): ${manifest} names no native library for ${platform}")
  endif()

  add_library(${target} MODULE ${mod_SOURCES})
  target_include_directories(${target} PRIVATE "${P2SR_SDK_DIR}")
  set_target_properties(${target} PROPERTIES
    P2SR_MOD_FOLDER "${layout}"
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden
    # the static runtime: players don't need a redistributable for the mod.
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
  )
  # Portal 2 is 32-bit, so the mod is too.
  if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    if(MSVC)
      message(FATAL_ERROR "p2sr_add_mod(${target}): Portal 2 is 32-bit; configure with -A Win32")
    endif()
    target_compile_options(${target} PRIVATE -m32)
    target_link_options(${target} PRIVATE -m32)
  endif()
  # the game ships its own runtime libraries; the mod's must never clash with them.
  if(NOT WIN32)
    target_link_options(${target} PRIVATE -static-libgcc $<$<LINK_LANGUAGE:CXX>:-static-libstdc++>)
  endif()

  add_custom_target(${target}_files ALL ${copy} VERBATIM)
  add_dependencies(${target} ${target}_files)
  get_filename_component(library_folder "${layout}/${library}" DIRECTORY)
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${library_folder}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${target}>" "${layout}/${library}"
    VERBATIM
  )
endfunction()

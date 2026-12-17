# The R36 SDK for CMake. In a game's CMakeLists.txt:
#
#   cmake_minimum_required(VERSION 3.20)
#   project(mygame C CXX)                  # C and C++ (C++20) both work
#   include(${R36_SDK}/cmake/r36.cmake)    # the r36 tool passes -DR36_SDK=...
#   r36_game(SOURCES src/main.c)
#
# R36_TARGET selects where the game runs: desktop (laptop window), r36 (the console) or web (browser).
# The playable result goes to <build dir>/dist: game.toml, icon.png, assets/ and either the `game` executable
# or index.html + index.js + index.wasm (+ index.data with the assets) for the web.
include_guard(GLOBAL)

get_filename_component(R36_SDK_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(R36_TARGET "desktop" CACHE STRING "Where the game runs: desktop, r36 or web")
set_property(CACHE R36_TARGET PROPERTY STRINGS desktop r36 web)
if(EMSCRIPTEN)
  set(R36_TARGET "web" CACHE STRING "" FORCE)
endif()
if(NOT R36_TARGET MATCHES "^(desktop|r36|web)$")
  message(FATAL_ERROR "R36_TARGET must be desktop, r36 or web (got '${R36_TARGET}')")
endif()
if(NOT CMAKE_BUILD_TYPE)
  if(R36_TARGET STREQUAL "web")
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)          # small download
  else()
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)   # backtraces and gdb on the console
  endif()
endif()

include("${CMAKE_CURRENT_LIST_DIR}/raylib.cmake")

add_library(r36 STATIC
  "${R36_SDK_DIR}/src/r36.c" "${R36_SDK_DIR}/src/skin.c" "${R36_SDK_DIR}/src/batch.c" "${R36_SDK_DIR}/src/sfx.c"
  "${R36_SDK_DIR}/src/synth.c" "${R36_SDK_DIR}/src/sounds.c"
  "${R36_SDK_DIR}/src/vibrate.c" "${R36_SDK_DIR}/src/world2d.c" "${R36_SDK_DIR}/src/tilemap.c"
  "${R36_SDK_DIR}/third_party/cjson/cJSON.c")
target_include_directories(r36 PUBLIC "${R36_SDK_DIR}/include")
target_include_directories(r36 PUBLIC "${R36_SDK_DIR}/third_party/cjson")   # games and tests may use cJSON too
target_link_libraries(r36 PUBLIC raylib)
set_target_properties(r36 PROPERTIES C_STANDARD 11 C_EXTENSIONS ON)
target_compile_options(r36 PRIVATE -Wall -Wextra -Wno-missing-field-initializers -Wno-unused-parameter)
string(TOUPPER "${R36_TARGET}" _t)
if(_t STREQUAL "R36")
  set(_t CONSOLE)
endif()
target_compile_definitions(r36 PRIVATE R36_TARGET_${_t})

# Flecs (ECS games, r36_ecs.hpp): built once, only for games that ask for it (r36_game ECS).
function(_r36_ecs_library)
  if(TARGET r36_ecs)
    return()
  endif()
  add_library(r36_flecs STATIC "${R36_SDK_DIR}/third_party/flecs/flecs.c")
  target_include_directories(r36_flecs SYSTEM PUBLIC "${R36_SDK_DIR}/third_party/flecs")
  # Only the addons games use: no REST server, HTTP, scripts, stats or alerts (smaller, and no sockets).
  # FLECS_MULTI_WORLD: C++ component ids are kept per world, so worlds that import modules in different orders can
  # live in one program (tests make a world each; without it the second world can give two types the same id).
  target_compile_definitions(r36_flecs PUBLIC FLECS_CUSTOM_BUILD FLECS_CPP FLECS_MODULE FLECS_SYSTEM
    FLECS_PIPELINE FLECS_PREFAB FLECS_CACHED_QUERIES FLECS_CONSTRAINT_TRAITS FLECS_LOG FLECS_OS_API_IMPL FLECS_META FLECS_JSON
    FLECS_QUERY_DSL FLECS_TIMER FLECS_DOC FLECS_MULTI_WORLD "ecs_ftime_t=double")
  target_compile_definitions(r36_flecs PRIVATE FLECS_KEEP_ASSERT)
  set_target_properties(r36_flecs PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
  target_compile_options(r36_flecs PRIVATE -w)
  if(NOT R36_TARGET STREQUAL "web")
    target_link_libraries(r36_flecs PUBLIC pthread)
  endif()
  add_library(r36_ecs STATIC "${R36_SDK_DIR}/src/ecs.cpp")
  target_link_libraries(r36_ecs PUBLIC r36 r36_flecs)
  target_include_directories(r36_ecs PRIVATE "${R36_SDK_DIR}/src")
  set_target_properties(r36_ecs PROPERTIES CXX_STANDARD 20)
  target_compile_options(r36_ecs PRIVATE -Wall -Wextra -Wno-missing-field-initializers -Wno-unused-parameter)
endfunction()

# Box2D physics (r36_box2d.hpp): Box2D v3 (C), vphysics (its Flecs module) and r36's layer in pixels, built
# only for games that ask for it (r36_game BOX2D). Box2D and vphysics compile without multiply-add contraction,
# so the laptop, the console and the browser compute the same results for the same steps.
function(_r36_box2d_library)
  if(TARGET r36_box2d)
    return()
  endif()
  _r36_ecs_library()
  set(b "${R36_SDK_DIR}/third_party/box2d")
  file(GLOB _box2d_sources CONFIGURE_DEPENDS "${b}/src/*.c")
  add_library(r36_box2d_c STATIC ${_box2d_sources})
  target_include_directories(r36_box2d_c SYSTEM PUBLIC "${b}/include")
  target_include_directories(r36_box2d_c PRIVATE "${b}/src")
  set_target_properties(r36_box2d_c PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
  target_compile_options(r36_box2d_c PRIVATE -ffp-contract=off -w)
  if(R36_TARGET STREQUAL "web")
    target_compile_options(r36_box2d_c PRIVATE -msimd128 -msse2)   # Box2D maps WebAssembly onto its SSE2 path
  endif()
  set(v "${R36_SDK_DIR}/third_party/vphysics")
  add_library(r36_vphysics STATIC "${v}/src/bodies.cpp" "${v}/src/components.cpp" "${v}/src/extent.cpp"
    "${v}/src/module.cpp" "${v}/src/queries.cpp" "${v}/src/snapshot.cpp")
  target_include_directories(r36_vphysics PUBLIC "${v}/include" PRIVATE "${v}/src")
  target_link_libraries(r36_vphysics PUBLIC r36_flecs PRIVATE r36_box2d_c)
  set_target_properties(r36_vphysics PROPERTIES CXX_STANDARD 20)
  target_compile_options(r36_vphysics PRIVATE -ffp-contract=off)
  add_library(r36_box2d STATIC "${R36_SDK_DIR}/src/box2d.cpp")
  target_link_libraries(r36_box2d PUBLIC r36_ecs r36_vphysics)
  set_target_properties(r36_box2d PROPERTIES CXX_STANDARD 20)
  target_compile_options(r36_box2d PRIVATE -Wall -Wextra -Wno-missing-field-initializers -Wno-unused-parameter)
endfunction()

# r36_game([SOURCES files...] [ECS] [BOX2D] [RULES files...] [TESTS files...]): the game executable (called
# `game`) plus its data files in dist/.
#   ECS    the game uses Flecs (r36_ecs.hpp)
#   BOX2D  the game uses Box2D physics too (r36_box2d.hpp; implies ECS)
#   RULES  sources of the game's rules (no drawing): built into the game and into the tests
#   TESTS  GoogleTest files: with -DR36_TESTS=ON (desktop only, `r36 test`) they become the `tests` program,
#          linked with the RULES and r36_ecs, run without a window from the game's folder (so assets/ load)
# GoogleTest (vendored), built once per build folder for the tests.
function(_r36_gtest_library)
  if(TARGET r36_gtest)
    return()
  endif()
  set(g "${R36_SDK_DIR}/third_party/googletest")
  add_library(r36_gtest STATIC "${g}/src/gtest-all.cc")
  target_include_directories(r36_gtest SYSTEM PUBLIC "${g}/include")
  target_include_directories(r36_gtest PRIVATE "${g}")
  set_target_properties(r36_gtest PROPERTIES CXX_STANDARD 20)
  find_package(Threads REQUIRED)
  target_link_libraries(r36_gtest PUBLIC Threads::Threads)
endfunction()

function(r36_game)
  cmake_parse_arguments(G "ECS;BOX2D" "" "SOURCES;RULES;TESTS" ${ARGN})
  set(dist "${CMAKE_BINARY_DIR}/dist")
  add_executable(game ${G_SOURCES} ${G_RULES})
  target_link_libraries(game PRIVATE r36)
  target_include_directories(game PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")   # "rules/x.h", as in the tests
  if(G_ECS OR G_RULES OR G_TESTS OR G_BOX2D)
    _r36_ecs_library()
    target_link_libraries(game PRIVATE r36_ecs)
  endif()
  if(G_BOX2D)
    _r36_box2d_library()
    target_link_libraries(game PRIVATE r36_box2d)
  endif()
  if(R36_TESTS AND G_TESTS AND R36_TARGET STREQUAL "desktop")
    _r36_gtest_library()
    add_executable(tests ${G_TESTS} ${G_RULES} "${R36_SDK_DIR}/src/test_main.cpp")
    target_compile_definitions(tests PRIVATE "R36_GAME_SOURCE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\"")
    target_link_libraries(tests PRIVATE r36_ecs r36_gtest)
    if(G_BOX2D)
      target_link_libraries(tests PRIVATE r36_box2d)
    endif()
    target_include_directories(tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    set_target_properties(tests PROPERTIES CXX_STANDARD 20 RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    target_compile_options(tests PRIVATE -Wall -Wextra -Wno-missing-field-initializers -Wno-unused-parameter)
  endif()
  set_target_properties(game PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${dist}" C_STANDARD 11 C_EXTENSIONS ON
    CXX_STANDARD 20)
  target_compile_options(game PRIVATE -Wall -Wextra -Wno-missing-field-initializers -Wno-unused-parameter)
  target_compile_definitions(game PRIVATE R36_TARGET_${_t})

  set(src "${CMAKE_CURRENT_SOURCE_DIR}")
  if(R36_TARGET STREQUAL "web")
    set_target_properties(game PROPERTIES OUTPUT_NAME index SUFFIX ".html")
    target_link_options(game PRIVATE "--shell-file=${R36_SDK_DIR}/web/shell.html")
    set_property(TARGET game APPEND PROPERTY LINK_DEPENDS "${R36_SDK_DIR}/web/shell.html")
    if(EXISTS "${src}/assets")
      target_link_options(game PRIVATE "--preload-file=${src}/assets@assets")
      file(GLOB_RECURSE _assets CONFIGURE_DEPENDS "${src}/assets/*")
      set_property(TARGET game APPEND PROPERTY LINK_DEPENDS ${_assets})
    endif()
  else()
    # Debug info stays in the binary (small games): crash backtraces and gdb work on the console.
    target_link_options(game PRIVATE -rdynamic)
    if(R36_TARGET STREQUAL "r36")
      target_compile_options(game PRIVATE -mcpu=cortex-a35)
    endif()
  endif()
  # assets/, game.toml and icon.png go next to the game. Their own build step runs whenever one of them changes
  # (not only when the game relinks), and assets/ is copied fresh, so deleted or renamed files do not linger.
  # (Web builds pack assets/ into the page instead: LINK_DEPENDS above.)
  set(_files "")
  set(_copy "")
  if(NOT R36_TARGET STREQUAL "web" AND EXISTS "${src}/assets")
    file(GLOB_RECURSE _assets CONFIGURE_DEPENDS "${src}/assets/*")
    list(APPEND _files ${_assets})
    list(APPEND _copy COMMAND "${CMAKE_COMMAND}" -E remove_directory "${dist}/assets"
                      COMMAND "${CMAKE_COMMAND}" -E copy_directory "${src}/assets" "${dist}/assets")
  endif()
  foreach(f game.toml icon.png)
    if(EXISTS "${src}/${f}")
      list(APPEND _files "${src}/${f}")
      list(APPEND _copy COMMAND "${CMAKE_COMMAND}" -E copy "${src}/${f}" "${dist}/${f}")
    endif()
  endforeach()
  if(_copy)
    set(_stamp "${CMAKE_CURRENT_BINARY_DIR}/game-files.stamp")
    # The list of files, rewritten only when it changes: a deleted or renamed asset changes it, which reruns the
    # copy (the remaining files alone are older than the stamp and would not).
    string(JOIN "\n" _list ${_files})
    set(_listFile "${CMAKE_CURRENT_BINARY_DIR}/game-files.list")
    file(CONFIGURE OUTPUT "${_listFile}" CONTENT "${_list}")
    add_custom_command(OUTPUT "${_stamp}"
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${dist}"
      ${_copy}
      COMMAND "${CMAKE_COMMAND}" -E touch "${_stamp}"
      DEPENDS ${_files} "${_listFile}" VERBATIM)
    add_custom_target(game_files ALL DEPENDS "${_stamp}")
    add_dependencies(game game_files)
  endif()
endfunction()

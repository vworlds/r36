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
  "${R36_SDK_DIR}/src/vibrate.c")
target_include_directories(r36 PUBLIC "${R36_SDK_DIR}/include")
target_link_libraries(r36 PUBLIC raylib)
set_target_properties(r36 PROPERTIES C_STANDARD 11 C_EXTENSIONS ON)
target_compile_options(r36 PRIVATE -Wall -Wextra -Wno-missing-field-initializers -Wno-unused-parameter)
string(TOUPPER "${R36_TARGET}" _t)
if(_t STREQUAL "R36")
  set(_t CONSOLE)
endif()
target_compile_definitions(r36 PRIVATE R36_TARGET_${_t})

# r36_game([SOURCES files...]): the game executable (called `game`) plus its data files in dist/.
function(r36_game)
  cmake_parse_arguments(G "" "" "SOURCES" ${ARGN})
  set(dist "${CMAKE_BINARY_DIR}/dist")
  add_executable(game ${G_SOURCES})
  target_link_libraries(game PRIVATE r36)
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
    if(EXISTS "${src}/assets")
      add_custom_command(TARGET game POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${src}/assets" "${dist}/assets" VERBATIM)
    endif()
  endif()
  foreach(f game.toml icon.png)
    if(EXISTS "${src}/${f}")
      add_custom_command(TARGET game POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy "${src}/${f}" "${dist}/${f}" VERBATIM)
    endif()
  endforeach()
endfunction()

# The r36 SDK's own tests (Flecs modules, Box2D): `r36 test sdk/tests` from studio/. Built like a game's tests,
# so they check the SDK the way games use it. src/main.cpp is only there because r36_game() needs a game.
cmake_minimum_required(VERSION 3.20)
project(sdk_tests C CXX)
include(${R36_SDK}/cmake/r36.cmake)
r36_game(ECS BOX2D
  SOURCES src/main.cpp
  TESTS worlds_test.cpp sound_test.cpp tiled_test.cpp objects_test.cpp keyboard_test.cpp mouse_test.cpp lights_test.cpp
        layer2d_test.cpp arcade_test.cpp music_test.cpp character_test.cpp skeleton_test.cpp power_test.cpp simwindow_test.cpp
        skin_test.cpp online_test.cpp)
if(TARGET tests)
  target_compile_definitions(tests PRIVATE R36_SDK_DIR="${R36_SDK_DIR}")   # sound_test reads sounds/arcade.ini
endif()

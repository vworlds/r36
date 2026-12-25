cmake_minimum_required(VERSION 3.20)
project(snails_vs_slugs C CXX)
include(${R36_SDK}/cmake/r36.cmake)
r36_game(ECS BOX2D
  SOURCES src/main.cpp
  RULES src/rules/rules.cpp src/rules/menu.cpp
  TESTS tests/rules_test.cpp tests/menu_test.cpp)

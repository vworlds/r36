cmake_minimum_required(VERSION 3.20)
project(platformer C CXX)
include(${R36_SDK}/cmake/r36.cmake)
r36_game(ECS
  SOURCES src/main.cpp
  RULES src/rules/rules.cpp
  TESTS tests/rules_test.cpp)

cmake_minimum_required(VERSION 3.20)
project(game C CXX)
include(${R36_SDK}/cmake/r36.cmake)
r36_game(SOURCES src/main.cpp src/r2d.cpp)

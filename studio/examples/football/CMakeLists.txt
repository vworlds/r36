cmake_minimum_required(VERSION 3.20)
project(football C)
include(${R36_SDK}/cmake/r36.cmake)
r36_game(SOURCES src/main.c)

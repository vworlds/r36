# The sound board: plays a game's assets/sounds.ini, one row per sound with its options (name.1, name.2, ...).
# Started by `r36 sound board` from a game folder; see docs/sound.md.
cmake_minimum_required(VERSION 3.20)
project(soundboard C)
include(${R36_SDK}/cmake/r36.cmake)
r36_game(SOURCES src/main.c)
target_include_directories(game PRIVATE "${R36_SDK_DIR}/src")   # synth.h: names, about texts, samples

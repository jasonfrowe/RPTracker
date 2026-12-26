cmake_minimum_required(VERSION 3.28)

include(${CMAKE_CURRENT_LIST_DIR}/tools/rp6502.cmake)

project(RPTracker C CXX ASM)

add_executable(RPTracker)
rp6502_asset(RPTracker help src/main.hlp)
rp6502_executable(RPTracker DATA default RESET default)

# For size: -O3, CMake's own choice for Release, is 46 KB too big.
target_compile_options(RPTracker PRIVATE $<$<COMPILE_LANGUAGE:C>:-Oz -fno-unroll-loops -Wall -Wextra>)
target_link_options(RPTracker PRIVATE -Oz -Wl,-mllvm,-inline-threshold=0)

target_sources(RPTracker PRIVATE
    src/main.c
    src/input.c
    src/instruments.c
    src/midi.c
    src/opl.c
    src/effects.c
    src/sequencer.c
    src/player.c
    src/export.c
    src/screen.c
    src/song.c
    src/undo.c
    src/block.c
    src/files.c
    src/patch.c
)

# What plays every frame, and draws the grid, for speed
set_source_files_properties(src/opl.c src/effects.c src/sequencer.c src/screen.c PROPERTIES COMPILE_OPTIONS "-O2")

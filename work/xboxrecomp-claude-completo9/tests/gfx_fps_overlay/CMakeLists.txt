cmake_minimum_required(VERSION 3.20)
project(gfx_fps_overlay_test C)
set(CMAKE_C_STANDARD 11)
# The test includes src/kernel/nv2a_gpu_tt_shims.c itself: no runtime needed.
add_executable(gfx_fps_overlay_test test_main.c)
target_include_directories(gfx_fps_overlay_test PRIVATE ../../src/kernel)
target_link_libraries(gfx_fps_overlay_test PRIVATE gdi32 user32)
enable_testing()
add_test(NAME gfx_fps_overlay_test COMMAND gfx_fps_overlay_test)

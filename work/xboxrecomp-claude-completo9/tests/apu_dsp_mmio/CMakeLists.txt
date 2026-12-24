cmake_minimum_required(VERSION 3.20)
project(apu_dsp_mmio_test C)
# The GP's memories read and written by a title thread while the frame thread
# runs the GP: no wait on the frame thread's lock (issues #17 and #18).
set(CMAKE_C_STANDARD 11)
add_subdirectory(../.. runtime)
add_executable(apu_dsp_mmio_test test_main.c)
target_include_directories(apu_dsp_mmio_test PRIVATE ../../src ../../src/apu)
# test_main.c defines every xa2_* function, so no host audio device is opened.
target_link_libraries(apu_dsp_mmio_test PRIVATE xboxrecomp)
enable_testing()
add_test(NAME apu_dsp_mmio COMMAND apu_dsp_mmio_test)

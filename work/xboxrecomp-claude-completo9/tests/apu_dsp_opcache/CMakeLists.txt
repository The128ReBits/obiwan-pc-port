cmake_minimum_required(VERSION 3.20)
project(apu_dsp_opcache_test C)
# The GP interpreter's decode cache must not run a decode made for a P word
# that is no longer in P memory (0.5.6).
set(CMAKE_C_STANDARD 11)
add_subdirectory(../.. runtime)
add_executable(apu_dsp_opcache_test test_main.c)
target_include_directories(apu_dsp_opcache_test PRIVATE ../../src ../../src/apu ../../src/apu/dsp)
target_link_libraries(apu_dsp_opcache_test PRIVATE xboxrecomp)
enable_testing()
add_test(NAME apu_dsp_opcache COMMAND apu_dsp_opcache_test)

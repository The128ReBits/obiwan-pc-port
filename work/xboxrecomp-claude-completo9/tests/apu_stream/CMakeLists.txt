cmake_minimum_required(VERSION 3.20)
project(apu_stream_test C)
if(NOT WIN32)
    message(FATAL_ERROR "The VOICE_OFF lock check uses Windows threads")
endif()
set(CMAKE_C_STANDARD 11)
add_subdirectory(../.. runtime)
# test_main.c compiles apu_vp.c itself, to reach fe_method and the fetch, and
# stands in for the little it uses from the rest of the APU.
add_executable(apu_stream_test test_main.c)
target_include_directories(apu_stream_test PRIVATE ../../src ../../src/apu)
target_compile_definitions(apu_stream_test PRIVATE _USE_MATH_DEFINES)
enable_testing()
add_test(NAME apu_stream COMMAND apu_stream_test)
# The switch off must bring the old behaviour back, and the checks must see it.
add_test(NAME apu_stream_switch_off COMMAND apu_stream_test --old)
set_tests_properties(apu_stream_switch_off PROPERTIES
                     ENVIRONMENT "RECOMP_FIX_STREAM_OFF=0")

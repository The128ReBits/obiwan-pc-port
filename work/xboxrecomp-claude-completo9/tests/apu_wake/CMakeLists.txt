cmake_minimum_required(VERSION 3.20)
project(apu_wake_test C)
if(NOT WIN32)
    message(FATAL_ERROR "The idle wake is a Windows event")
endif()
# The frame thread answers a VOICE_OFF at once (RECOMP_FIX_APU_IDLE_WAKE) and
# runs a frame for a waiting GP command (RECOMP_FIX_APU_GP_PROMPT), and the
# number of frames a second stays the same.
set(CMAKE_C_STANDARD 11)
add_subdirectory(../.. runtime)
add_executable(apu_wake_test test_main.c)
target_include_directories(apu_wake_test PRIVATE ../../src ../../src/apu)
# test_main.c defines every xa2_* function, so no host audio device is opened.
target_link_libraries(apu_wake_test PRIVATE xboxrecomp)
enable_testing()
add_test(NAME apu_wake COMMAND apu_wake_test)
add_test(NAME apu_wake_switch_off COMMAND apu_wake_test --old)
set_tests_properties(apu_wake PROPERTIES ENVIRONMENT "RECOMP_FIX_APU_GP_PROMPT=1")
set_tests_properties(apu_wake_switch_off PROPERTIES
    ENVIRONMENT "RECOMP_FIX_APU_IDLE_WAKE=0;RECOMP_FIX_APU_GP_PROMPT=0")
# Both measure times.
set_tests_properties(apu_wake apu_wake_switch_off PROPERTIES RUN_SERIAL TRUE)

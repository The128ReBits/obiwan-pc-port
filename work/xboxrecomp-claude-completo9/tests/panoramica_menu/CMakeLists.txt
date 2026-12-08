cmake_minimum_required(VERSION 3.20)
project(panoramica_menu_test C)
if(NOT WIN32)
    message(FATAL_ERROR "xbox_frontend_hint exists only in the Windows build")
endif()
set(CMAKE_C_STANDARD 11)
# test_main.c compiles the port's panoramica.c and desbloqueo.c itself over a
# fake guest memory; this folder's recomp_types.h stands in for the generated
# one.
add_executable(panoramica_menu_test test_main.c)
target_include_directories(panoramica_menu_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(panoramica_menu_test PRIVATE _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
enable_testing()
add_test(NAME panoramica_menu COMMAND panoramica_menu_test)
# Both switches off must bring 0.5.0 back, and the checks must see it.
add_test(NAME panoramica_menu_switch_off COMMAND panoramica_menu_test --old)
set_tests_properties(panoramica_menu_switch_off PROPERTIES
                     ENVIRONMENT "RECOMP_FIX_MENU_CAMERA=0;RECOMP_FIX_BOOT_MENU=0")

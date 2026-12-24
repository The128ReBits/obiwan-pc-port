cmake_minimum_required(VERSION 3.20)
project(tas_test C)
if(NOT WIN32)
    message(FATAL_ERROR "the recorder exists only in the Windows build")
endif()
set(CMAKE_C_STANDARD 11)
# test_main.c compiles the port's tas.c itself over a fake guest memory; this
# folder's recomp_types.h stands in for the generated one.
add_executable(tas_test test_main.c)
target_include_directories(tas_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
                           ${CMAKE_CURRENT_SOURCE_DIR}/../../../obiwan-claude-completo/src)
target_compile_definitions(tas_test PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(tas_test PRIVATE dbghelp)
enable_testing()
add_test(NAME tas COMMAND tas_test)

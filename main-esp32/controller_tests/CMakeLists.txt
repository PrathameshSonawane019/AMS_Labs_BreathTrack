cmake_minimum_required(VERSION 3.20)
project(breathtrack_controller_tests C)

enable_testing()

add_executable(
    breathtrack_controller_tests
    test_controller.c
    ../src/controller_core.c
    ../../shared/protocol/src/breathtrack_can.c
)

target_include_directories(
    breathtrack_controller_tests
    PRIVATE
    ../include
    ../../shared/protocol/include
)

set_target_properties(
    breathtrack_controller_tests
    PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
    C_EXTENSIONS NO
)

if(MSVC)
    target_compile_options(breathtrack_controller_tests PRIVATE /W4 /WX)
else()
    target_compile_options(
        breathtrack_controller_tests
        PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Werror
    )
endif()

add_test(NAME breathtrack_controller_tests COMMAND breathtrack_controller_tests)

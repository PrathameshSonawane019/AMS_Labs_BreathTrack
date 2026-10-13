cmake_minimum_required(VERSION 3.20)
project(breathtrack_hub_tests C)

enable_testing()

add_executable(
    breathtrack_hub_tests
    test_hub.c
    ../Core/Src/hub_core.c
    ../Core/Src/bno_shtp.c
    ../../shared/protocol/src/breathtrack_can.c
)

target_include_directories(
    breathtrack_hub_tests
    PRIVATE
    ../Core/Inc
    ../../shared/protocol/include
)

set_target_properties(
    breathtrack_hub_tests
    PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
    C_EXTENSIONS NO
)

if(MSVC)
    target_compile_options(breathtrack_hub_tests PRIVATE /W4 /WX)
else()
    target_compile_options(
        breathtrack_hub_tests
        PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Werror
    )
endif()

add_test(NAME breathtrack_hub_tests COMMAND breathtrack_hub_tests)

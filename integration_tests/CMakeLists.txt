cmake_minimum_required(VERSION 3.20)
project(breathtrack_system_integration_tests C)

enable_testing()

add_executable(
    breathtrack_system_integration_tests
    test_system.c
    ../main-esp32/src/controller_core.c
    ../hub-stm32g0/Core/Src/hub_core.c
    ../shared/protocol/src/breathtrack_can.c
)

target_include_directories(
    breathtrack_system_integration_tests
    PRIVATE
    ../main-esp32/include
    ../hub-stm32g0/Core/Inc
    ../shared/protocol/include
)

set_target_properties(
    breathtrack_system_integration_tests
    PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
    C_EXTENSIONS NO
)

if(MSVC)
    target_compile_options(breathtrack_system_integration_tests PRIVATE /W4 /WX)
else()
    target_compile_options(
        breathtrack_system_integration_tests
        PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Werror
    )
endif()

add_test(
    NAME breathtrack_system_integration_tests
    COMMAND breathtrack_system_integration_tests
)

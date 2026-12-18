cmake_minimum_required(VERSION 3.20)

project(finroute VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(FINROUTE_ENABLE_COVERAGE "Build with gcov instrumentation for coverage reports" OFF)

add_library(finroute_core STATIC
    src/model.cpp
    src/csv.cpp
    src/service.cpp
    src/report.cpp
    src/cli.cpp
)
target_include_directories(finroute_core
    PUBLIC include
)
target_include_directories(finroute_core SYSTEM PUBLIC third_party)

if(MSVC)
    target_compile_options(finroute_core PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(finroute_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
endif()

if(FINROUTE_ENABLE_COVERAGE AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(finroute_core PUBLIC --coverage -O0 -g)
    target_link_options(finroute_core PUBLIC --coverage)
endif()

add_executable(finroute src/main.cpp)
target_link_libraries(finroute PRIVATE finroute_core)
if(NOT MSVC)
    target_compile_options(finroute PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(finroute_tests
        tests/test_main.cpp
        tests/test_csv.cpp
        tests/test_fee.cpp
        tests/test_routing.cpp
        tests/test_report.cpp
        tests/test_cli.cpp
    )
    target_link_libraries(finroute_tests PRIVATE finroute_core)
    target_include_directories(finroute_tests PRIVATE tests)
    target_include_directories(finroute_tests SYSTEM PRIVATE third_party/doctest)
    target_compile_definitions(finroute_tests PRIVATE FINROUTE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    if(NOT MSVC)
        target_compile_options(finroute_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME finroute_tests COMMAND finroute_tests)
endif()

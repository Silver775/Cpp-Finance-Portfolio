cmake_minimum_required(VERSION 3.20)

project(risklens VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(RISKLENS_ENABLE_COVERAGE "Build with gcov instrumentation for coverage reports" OFF)

find_package(Threads REQUIRED)

add_library(risklens_core STATIC
    src/domain.cpp
    src/config.cpp
    src/rules.cpp
    src/crypto.cpp
    src/repository.cpp
    src/service.cpp
    src/api.cpp
    src/http.cpp
    src/demo.cpp
)
target_include_directories(risklens_core PUBLIC include)
target_include_directories(risklens_core SYSTEM PUBLIC third_party)
target_link_libraries(risklens_core PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(risklens_core PUBLIC ws2_32)
endif()

if(MSVC)
    target_compile_options(risklens_core PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(risklens_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
endif()

if(RISKLENS_ENABLE_COVERAGE AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(risklens_core PUBLIC --coverage -O0 -g)
    target_link_options(risklens_core PUBLIC --coverage)
endif()

add_executable(risklens src/main.cpp)
target_link_libraries(risklens PRIVATE risklens_core)
if(NOT MSVC)
    target_compile_options(risklens PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(risklens_tests
        tests/test_main.cpp
        tests/test_rules.cpp
        tests/test_crypto.cpp
        tests/test_config.cpp
        tests/test_repository.cpp
        tests/test_service.cpp
        tests/test_api.cpp
        tests/test_http.cpp
        tests/test_demo.cpp
    )
    target_link_libraries(risklens_tests PRIVATE risklens_core)
    target_include_directories(risklens_tests PRIVATE tests)
    target_include_directories(risklens_tests SYSTEM PRIVATE third_party/doctest)
    target_compile_definitions(risklens_tests PRIVATE RISKLENS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    if(NOT MSVC)
        target_compile_options(risklens_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME risklens_tests COMMAND risklens_tests)
endif()

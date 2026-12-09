cmake_minimum_required(VERSION 3.20)
project(cortex LANGUAGES CXX)
 
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
 
# Default to Debug so sanitizers are on unless you ask otherwise.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()
 
add_compile_options(-Wall -Wextra -Wpedantic)
 
# Sanitizers: Debug only. Both compile AND link options are required.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_compile_options(-fsanitize=address,undefined
                      -fno-omit-frame-pointer
                      -fno-sanitize-recover=all)
  add_link_options(-fsanitize=address,undefined)
endif()
 
# --- Engine library: every future .cpp lives here ---
add_library(cortex_core STATIC
  src/version.cpp
)
target_include_directories(cortex_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
 
# --- CLI ---
add_executable(cortex src/main.cpp)
target_link_libraries(cortex PRIVATE cortex_core)
 
# --- Tests ---
enable_testing()
 
include(FetchContent)
FetchContent_Declare(googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG        v1.15.2
  GIT_SHALLOW    TRUE
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)
 
add_executable(cortex_tests tests/smoke_test.cpp)
target_link_libraries(cortex_tests PRIVATE cortex_core GTest::gtest_main)
 
include(GoogleTest)
gtest_discover_tests(cortex_tests)

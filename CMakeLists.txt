cmake_minimum_required(VERSION 3.20)
project(cortex LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Export compile commands so clangd sees exact include paths and compiler flags.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Default to Debug so sanitizers are enabled unless specified otherwise.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)

# Sanitizers: Debug only (both compile and link flags required).
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_compile_options(
    -fsanitize=address,undefined
    -fno-omit-frame-pointer
    -fno-sanitize-recover=all
  )
  add_link_options(-fsanitize=address,undefined)
endif()

# --- Engine library: add every engine .cpp file here ---

add_library(cortex_core STATIC
  src/version.cpp
  src/page.cpp
  src/crc32c.cpp
  src/disk_manager.cpp
  src/slotted_page.cpp
  src/lru_replacer.cpp
  src/buffer_pool_manager.cpp
)


# Expose <project>/include as a header search root for cortex_core and any dependent targets.
target_include_directories(cortex_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# --- CLI executable ---
add_executable(cortex
  src/main.cpp
)
target_link_libraries(cortex PRIVATE cortex_core)

# --- Unit tests ---
enable_testing()

include(FetchContent)
FetchContent_Declare(googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG        v1.15.2
  GIT_SHALLOW    TRUE
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(cortex_tests
  tests/smoke_test.cpp
  tests/storage_test.cpp
  tests/slotted_page_test.cpp
  tests/lru_replacer_test.cpp
  tests/buffer_pool_test.cpp
)
target_link_libraries(cortex_tests PRIVATE
  cortex_core
  GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(cortex_tests)

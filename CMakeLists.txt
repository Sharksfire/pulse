cmake_minimum_required(VERSION 3.20)
project(Pulse VERSION 0.6.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(pulse_core src/core.cpp)
target_include_directories(pulse_core PUBLIC include)
# Single source of truth for the version string (project(... VERSION x.y.z) above).
target_compile_definitions(pulse_core PUBLIC PULSE_VERSION="${PROJECT_VERSION}")
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
  target_compile_definitions(pulse_core PUBLIC _QNX_SOURCE)
endif()
target_compile_options(pulse_core PRIVATE -Wall -Wextra)

add_executable(pulse src/main.cpp)
target_link_libraries(pulse PRIVATE pulse_core)
target_compile_options(pulse PRIVATE -Wall -Wextra)

add_executable(pulse_tests tests/core_tests.cpp)
target_link_libraries(pulse_tests PRIVATE pulse_core)

enable_testing()
add_test(NAME core COMMAND pulse_tests)
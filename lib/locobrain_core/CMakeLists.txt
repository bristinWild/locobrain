cmake_minimum_required(VERSION 3.14)
project(locobrain_core LANGUAGES CXX)

# locobrain_core: LocoBrain's engine. Plain C++20: no Qt, no Logos SDK.
# Built into the module by the top-level CMakeLists.txt, and on its own by
# scripts/test-core.sh (with LOCOBRAIN_CORE_TESTS=ON).

add_library(locobrain_core STATIC
    src/info.cpp
)
target_include_directories(locobrain_core PUBLIC include)
target_compile_features(locobrain_core PUBLIC cxx_std_20)
set_target_properties(locobrain_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

option(LOCOBRAIN_CORE_TESTS "Build locobrain_core's unit tests" OFF)
if(LOCOBRAIN_CORE_TESTS)
    enable_testing()
    add_executable(locobrain_core_tests tests/main.cpp)
    target_link_libraries(locobrain_core_tests PRIVATE locobrain_core)
    add_test(NAME locobrain_core_tests COMMAND locobrain_core_tests)
endif()

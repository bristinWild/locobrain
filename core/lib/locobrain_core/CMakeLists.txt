cmake_minimum_required(VERSION 3.14)
project(locobrain_core LANGUAGES CXX)

# locobrain_core: LocoBrain's engine. Plain C++20 + SQLCipher (SQLite with encryption at rest): no Qt, no Logos SDK.
# Built into the module by the top-level CMakeLists.txt, and on its own by
# scripts/test-core.sh (with LOCOBRAIN_CORE_TESTS=ON).

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_LIST_DIR}/cmake)
find_package(SQLCipher REQUIRED)

add_library(locobrain_core STATIC
    src/info.cpp
    src/db.cpp
    src/crypt.cpp
    src/migrations.cpp
    src/store.cpp
    src/prompt.cpp
    src/text.cpp
    src/turns.cpp
    src/memory.cpp
    src/importer.cpp
    src/ollama.cpp
    src/facts.cpp
    src/map.cpp
    src/access.cpp
)
target_include_directories(locobrain_core PUBLIC include)
target_compile_features(locobrain_core PUBLIC cxx_std_20)
target_link_libraries(locobrain_core PUBLIC SQLCipher::SQLCipher)
set_target_properties(locobrain_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

option(LOCOBRAIN_CORE_TESTS "Build locobrain_core's unit tests" OFF)
if(LOCOBRAIN_CORE_TESTS)
    enable_testing()
    add_executable(locobrain_core_tests
        tests/main.cpp
        tests/test_store.cpp
        tests/test_prompt.cpp
        tests/test_text.cpp
        tests/test_turns.cpp
        tests/test_memory.cpp
        tests/test_importer.cpp
        tests/test_meaning.cpp
        tests/test_facts.cpp
        tests/test_map.cpp
        tests/test_crypt.cpp
        tests/test_access.cpp
    )
    target_link_libraries(locobrain_core_tests PRIVATE locobrain_core)
    add_test(NAME locobrain_core_tests COMMAND locobrain_core_tests)
endif()

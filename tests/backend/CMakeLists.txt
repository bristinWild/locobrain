# Tests for LocoBrain's backend pieces that don't need the Logos SDK:
# src/gateway.* (AI Gateway client, against a fake) and src/data_location.*
# (data folder + one-time database move). Needs Qt 6 Core and SQLite.
#   scripts/test-backend.sh
cmake_minimum_required(VERSION 3.16)
project(locobrain_backend_tests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core)
set(REPO ${CMAKE_CURRENT_SOURCE_DIR}/../..)
add_subdirectory(${REPO}/core/lib/locobrain_core ${CMAKE_CURRENT_BINARY_DIR}/locobrain_core)

add_executable(gateway_test gateway_test.cpp ${REPO}/core/src/gateway.cpp ${REPO}/core/src/gateway.h)
target_include_directories(gateway_test PRIVATE ${REPO}/core/src)
target_link_libraries(gateway_test PRIVATE Qt6::Core)

add_executable(data_location_test data_location_test.cpp ${REPO}/core/src/data_location.cpp)
target_include_directories(data_location_test PRIVATE ${REPO}/core/src)
target_link_libraries(data_location_test PRIVATE Qt6::Core locobrain_core)

add_executable(server_settings_test server_settings_test.cpp ${REPO}/core/src/server_settings.cpp)
target_include_directories(server_settings_test PRIVATE ${REPO}/core/src)
target_link_libraries(server_settings_test PRIVATE Qt6::Core)

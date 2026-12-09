# LocoBrain Core: a universal module. Only the impl class is written; the Qt
# plugin glue is generated from src/locobrain_core_impl.h.

cmake_minimum_required(VERSION 3.14)
project(LocobrainCorePlugin LANGUAGES CXX)

if(DEFINED ENV{LOGOS_MODULE_BUILDER_ROOT})
    include($ENV{LOGOS_MODULE_BUILDER_ROOT}/cmake/LogosModule.cmake)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/LogosModule.cmake")
    include(cmake/LogosModule.cmake)
else()
    message(FATAL_ERROR "LogosModule.cmake not found")
endif()

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/metadata.json" METADATA_JSON)
string(JSON MODULE_NAME GET ${METADATA_JSON} name)
string(JSON MODULE_VERSION GET ${METADATA_JSON} version)

# The engine: plain C++20 + SQLCipher, no Qt, no Logos SDK. Lives in this
# folder (core/lib/locobrain_core) so the module's own build can see it.
add_subdirectory(lib/locobrain_core)

logos_module(
    NAME ${MODULE_NAME}
    SOURCES
        src/locobrain_core_impl.h
        src/locobrain_core_impl.cpp
        src/engine.h
        src/engine.cpp
        src/engine_props.h
        src/gateway.h
        src/gateway.cpp
        src/logos_gateway_transport.h
        src/logos_gateway_transport.cpp
        src/logos_storage_transport.h
        src/logos_storage_transport.cpp
        src/data_location.h
        src/data_location.cpp
        src/server_settings.h
        src/server_settings.cpp
        src/backup.h
        src/backup.cpp
        src/mcp.h
        src/mcp.cpp
        src/mcp_server.h
        src/mcp_server.cpp
    INCLUDE_DIRS
        src
    LINK_LIBRARIES
        locobrain_core
)

target_compile_definitions(${MODULE_NAME}_module_plugin PRIVATE
    LOCOBRAIN_VERSION="${MODULE_VERSION}")

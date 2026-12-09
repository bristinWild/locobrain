cmake_minimum_required(VERSION 3.14)
project(LocoBrainPlugin LANGUAGES CXX)

if(DEFINED ENV{LOGOS_MODULE_BUILDER_ROOT})
    include($ENV{LOGOS_MODULE_BUILDER_ROOT}/cmake/LogosModule.cmake)
else()
    message(FATAL_ERROR "LogosModule.cmake not found. Set LOGOS_MODULE_BUILDER_ROOT (run the build through nix).")
endif()

# Name and version come from metadata.json: the single source of truth.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/metadata.json" METADATA_JSON)
string(JSON MODULE_NAME GET ${METADATA_JSON} name)
string(JSON MODULE_VERSION GET ${METADATA_JSON} version)

# locobrain_core: LocoBrain's own engine (projects, chats, messages, prompt
# assembly; memory later). No Qt, no Logos SDK, so it is unit-testable on its
# own (scripts/test-core.sh).
add_subdirectory(lib/locobrain_core)

# Universal UI module: we write the .rep contract and the *Backend class;
# REP_FILE runs repc, and the generated *Plugin glue is compiled automatically.
logos_module(
    NAME ${MODULE_NAME}
    REP_FILE src/locobrain.rep
    SOURCES
        src/locobrain_backend.h
        src/locobrain_backend.cpp
        src/gateway.h
        src/gateway.cpp
        src/logos_gateway_transport.h
        src/logos_gateway_transport.cpp
        src/core_probe.h
        src/core_probe.cpp
        src/data_location.h
        src/data_location.cpp
        src/backup.h
        src/backup.cpp
        src/logos_storage_transport.h
        src/logos_storage_transport.cpp
        src/mcp.h
        src/mcp.cpp
        src/mcp_server.h
        src/mcp_server.cpp
    INCLUDE_DIRS
        src
    LINK_LIBRARIES
        locobrain_core
)

# The backend publishes this to the view (Settings shows "LocoBrain 0.1.3").
# (With "backend": "module" the builder also builds this from a copy named
# locobrain_backend; MODULE_NAME follows it.)
target_compile_definitions(${MODULE_NAME}_module_plugin PRIVATE
    LOCOBRAIN_VERSION="${MODULE_VERSION}")

# The helper an agent starts is a small shell script LocoBrain writes into its data folder
# (the packager only ships libraries); tools/locobrain-mcp.cpp is a compiled equivalent for development.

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

# Universal UI module: we write the .rep contract and the *Backend class;
# REP_FILE runs repc, and the generated *Plugin glue is compiled automatically.
logos_module(
    NAME ${MODULE_NAME}
    REP_FILE src/locobrain.rep
    SOURCES
        src/locobrain_backend.h
        src/locobrain_backend.cpp
    INCLUDE_DIRS
        src
)

# The backend publishes this to the view (Settings shows "LocoBrain 0.1.3").
# (With "backend": "module" the builder also builds this from a copy named
# locobrain_backend; MODULE_NAME follows it.)
target_compile_definitions(${MODULE_NAME}_module_plugin PRIVATE
    LOCOBRAIN_VERSION="${MODULE_VERSION}")

# The helper an agent starts is a small shell script LocoBrain writes into its data folder
# (the packager only ships libraries); tools/locobrain-mcp.cpp is a compiled equivalent for development.

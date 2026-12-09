#pragma once

namespace locobrain_core {

// "locobrain_core schema <n>": logged by the backend at startup.
const char* engine_name();

// The database schema version this build migrates to (migrations.cpp).
int schema_version();

}  // namespace locobrain_core

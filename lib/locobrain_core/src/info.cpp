#include "locobrain_core/info.h"

#include "locobrain_core/migrations.h"

namespace locobrain_core {

const char* engine_name() { return "locobrain_core schema 1"; }

int schema_version() { return latest_schema_version(); }

}  // namespace locobrain_core

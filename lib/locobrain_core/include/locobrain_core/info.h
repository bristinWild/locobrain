#pragma once

// Identity of the engine. The skeleton's only piece of locobrain_core; the
// stores (db, migrations, projects, chats, prompt) arrive in milestone 1.2.

namespace locobrain_core {

// "locobrain_core <schema version>": logged by the backend at startup.
const char* engine_name();

// The database schema version this build expects (0 = no database yet).
int schema_version();

}  // namespace locobrain_core

#pragma once

// 0.4.0 skeleton (docs/0.4.0-plan.md, step 1): the app talks to locobrain_core
// through the typed wrapper the builder generates from contracts/locobrain_core.lidl.
// Logs only. Removed once the engine moves into the core (step 2).

class LogosModuleContext;

// Calls ping() and guarded(), and subscribes to the core's `tick` event.
// Lines are prefixed "[locobrain] core ..." in Basecamp's log.
void probeCore(LogosModuleContext& ctx);

#pragma once

#include <string>
#include "logos_module_context.h"

/*
 * LocobrainCoreImpl: the skeleton of LocoBrain's core module (0.4.0, step 1).
 *
 * It holds nothing of LocoBrain yet. It exists to answer four questions on a
 * real Basecamp before the engine moves in (docs/0.4.0-plan.md):
 *   1. Does Basecamp run an app and the core it depends on?       ping()
 *   2. Does the core keep running after the window closes?        heartbeat file
 *   3. Can the core tell who is calling, and refuse the rest?     whoCalled(), guarded()
 *   4. Does an event from the core reach the app?                 tick
 *
 * Public methods are the module API. Returns are JSON text, like every other
 * LocoBrain call. Never log or return user content (there is none here).
 */
class LocobrainCoreImpl : public LogosModuleContext
{
public:
    /// {"ok":true,"pid":..,"seq":..,"uptimeSeconds":..}; also emits `tick`.
    std::string ping();

    /// Who the host says is calling: {"kind":"module","name":"..."} and so on.
    std::string whoCalled();

    /// Answers only when the caller is LocoBrain's app backend; refuses the rest.
    std::string guarded();

    /// Where the heartbeat file is (the module's data folder), and its latest line.
    std::string heartbeat();

protected:
    void onContextReady() override;

logos_events:
    /// Emitted by ping() with {"seq":..,"pid":..}. The app subscribes.
    void tick(const std::string& payloadJson);
};

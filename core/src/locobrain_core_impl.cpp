#include "locobrain_core_impl.h"

#include "logos_caller.h"

#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>

#include <unistd.h>

namespace {

// The app's backend runs as the module "locobrain_backend" (docs/DEVELOPMENT.md,
// section 9). It is the only module the core answers.
constexpr const char* kAppBackend = "locobrain_backend";

std::atomic<long> g_seq{0};
const auto g_started = std::chrono::steady_clock::now();
std::string g_heartbeatPath;

long secondsSinceStart() {
    return (long)std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::steady_clock::now() - g_started).count();
}

long nowEpoch() {
    return (long)std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string callerJson(const logos::LogosCaller& c) {
    const char* kind = "unknown";
    switch (c.kind) {
        case logos::CallerKind::Host:     kind = "host"; break;
        case logos::CallerKind::Module:   kind = "module"; break;
        case logos::CallerKind::Derived:  kind = "derived"; break;
        case logos::CallerKind::Operator: kind = "operator"; break;
        default: break;
    }
    std::ostringstream o;
    o << "{\"kind\":\"" << kind << "\"";
    if (c.isModule() || c.isOperator()) o << ",\"name\":\"" << c.name << "\"";
    o << "}";
    return o.str();
}

}  // namespace

void LocobrainCoreImpl::onContextReady() {
    // A heartbeat in the module's data folder: if its time keeps moving after
    // the app's window is closed, the core is still running.
    g_heartbeatPath = instancePersistencePath() + "/heartbeat.txt";
    std::thread([] {
        for (;;) {
            std::ofstream f(g_heartbeatPath, std::ios::trunc);
            f << nowEpoch() << " pid=" << ::getpid() << " up=" << secondsSinceStart() << "\n";
            f.close();
            std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    }).detach();
    std::cerr << "[locobrain_core] ready pid=" << ::getpid() << "\n";
}

std::string LocobrainCoreImpl::ping() {
    const long seq = ++g_seq;
    std::ostringstream payload;
    payload << "{\"seq\":" << seq << ",\"pid\":" << ::getpid() << "}";
    tick(payload.str());
    std::ostringstream o;
    o << "{\"ok\":true,\"pid\":" << ::getpid() << ",\"seq\":" << seq
      << ",\"uptimeSeconds\":" << secondsSinceStart() << "}";
    return o.str();
}

std::string LocobrainCoreImpl::whoCalled() {
    const auto c = logos::currentCaller();
    std::cerr << "[locobrain_core] whoCalled: " << callerJson(c) << "\n";
    return callerJson(c);
}

std::string LocobrainCoreImpl::guarded() {
    const auto c = logos::currentCaller();
    if (!c.isModule(kAppBackend)) {
        std::cerr << "[locobrain_core] guarded: refused " << callerJson(c) << "\n";
        return "{\"ok\":false,\"error\":\"not allowed\",\"caller\":" + callerJson(c) + "}";
    }
    return "{\"ok\":true,\"caller\":" + callerJson(c) + "}";
}

std::string LocobrainCoreImpl::heartbeat() {
    std::ifstream f(g_heartbeatPath);
    std::string line;
    std::getline(f, line);
    return "{\"ok\":true,\"path\":\"" + g_heartbeatPath + "\",\"line\":\"" + line + "\"}";
}

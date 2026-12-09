#pragma once

// The real GatewayTransport: AI Gateway's core through the typed wrapper the
// builder generates from contracts/ai_gateway_core.lidl
// (modules().ai_gateway_core.<method>AsyncResult). The only file that needs
// the generated logos_sdk.h, so everything else builds and tests without it.

#include <functional>

#include <QString>

#include "gateway.h"

class LogosModuleContext;
class QObject;

class LogosGatewayTransport : public GatewayTransport {
public:
  // `owner` is the backend: replies are delivered on its thread.
  // `thread` is the Engine: replies are delivered on its thread.
  LogosGatewayTransport(LogosModuleContext* ctx, QObject* thread);
  void call(const QString& method, const QStringList& args, int timeoutMs, Done done) override;

private:
  LogosModuleContext* ctx_;
  QObject* thread_;
};

// Subscribes to AI Gateway's events: jobUpdate(watchId, …) and modelsChanged.
// Subscriptions arm when AI Gateway becomes reachable.
void subscribeGatewayEvents(LogosModuleContext& ctx, std::function<void(const QString& watchId)> onJobUpdate,
                            std::function<void()> onModelsChanged);

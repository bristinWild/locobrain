#include "logos_gateway_transport.h"

#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include "logos_module_context.h"
#include "logos_sdk.h"   // generated: LogosModules with ai_gateway_core

namespace {

QString errorText(const logos::CallError& e) {
  if (e.ok()) return {};
  QString t = QString::fromStdString(e.code);
  if (!e.message.empty()) t += QStringLiteral(": ") + QString::fromStdString(e.message);
  return t;
}

std::string s(const QString& q) { return q.toStdString(); }

}  // namespace

LogosGatewayTransport::LogosGatewayTransport(LogosModuleContext* ctx, QObject* thread)
    : ctx_(ctx), thread_(thread) {}

void LogosGatewayTransport::call(const QString& method, const QStringList& args, int timeoutMs, Done done) {
  // Deliver every reply on the backend's thread, exactly once.
  QPointer<QObject> target(thread_);
  auto deliver = [target, done](bool ok, const QString& value, const QString& error) {
    if (!target) return;
    QMetaObject::invokeMethod(target.data(), [done, ok, value, error] { done(ok, value, error); }, Qt::QueuedConnection);
  };
  auto cb = [deliver](logos::AsyncResult<std::string> r) {
    deliver(r.ok(), QString::fromStdString(r.value), errorText(r.error));
  };
  const int t = timeoutMs;
  auto& gw = ctx_->modules().ai_gateway_core;

  if (method == QLatin1String("models")) gw.modelsAsyncResult(cb, t);
  else if (method == QLatin1String("connectors")) gw.connectorsAsyncResult(cb, t);
  else if (method == QLatin1String("settings")) gw.settingsAsyncResult(cb, t);
  else if (method == QLatin1String("refreshModels")) gw.refreshModelsAsyncResult(cb, t);
  else if (method == QLatin1String("chat")) gw.chatAsyncResult(s(args.value(0)), s(args.value(1)), cb, t);
  else if (method == QLatin1String("job")) gw.jobAsyncResult(s(args.value(0)), cb, t);
  else if (method == QLatin1String("cancel")) gw.cancelAsyncResult(s(args.value(0)), cb, t);
  else deliver(false, QString(), QStringLiteral("unknown method ") + method);
}

void subscribeGatewayEvents(LogosModuleContext& ctx, std::function<void(const QString&)> onJobUpdate,
                            std::function<void()> onModelsChanged) {
  auto& gw = ctx.modules().ai_gateway_core;
  // Events carry no text (any module can see them): jobUpdate says "this
  // watch changed", so the Gateway polls job() at once. The wrapper keeps the
  // subscriptions for as long as the module lives.
  gw.onJobUpdate([onJobUpdate](const std::string& watchId, const std::string&) {
    onJobUpdate(QString::fromStdString(watchId));
  });
  gw.onModelsChanged([onModelsChanged](const std::string&) { onModelsChanged(); });
}

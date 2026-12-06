#include "logos_gateway_transport.h"

#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>

#include "logos_module_context.h"
#include "logos_sdk.h"   // generated: LogosModules with ai_gateway_core

namespace {

QString errorText(const logos::CallError& e) {
  if (e.ok()) return {};
  QString t = QString::fromStdString(e.code);
  if (!e.message.empty()) t += QStringLiteral(": ") + QString::fromStdString(e.message);
  return t;
}

}  // namespace

LogosGatewayTransport::LogosGatewayTransport(LogosModuleContext* owner)
    : ctx_(owner), thread_(dynamic_cast<QObject*>(owner)) {}

void LogosGatewayTransport::call(const QString& method, const QStringList& args, int timeoutMs, Done done) {
  // Deliver every reply on the backend's thread, exactly once.
  QPointer<QObject> target(thread_);
  auto deliver = [target, done](bool ok, const QString& value, const QString& error) {
    if (!target) return;
    QMetaObject::invokeMethod(target.data(), [done, ok, value, error] { done(ok, value, error); }, Qt::QueuedConnection);
  };
  auto cb = [deliver](logos::AsyncResult<QString> r) { deliver(r.ok(), r.value, errorText(r.error)); };
  const Timeout t(timeoutMs);
  auto& gw = ctx_->modules().ai_gateway_core;

  if (method == QLatin1String("models")) gw.modelsAsyncResult(cb, t);
  else if (method == QLatin1String("connectors")) gw.connectorsAsyncResult(cb, t);
  else if (method == QLatin1String("settings")) gw.settingsAsyncResult(cb, t);
  else if (method == QLatin1String("refreshModels")) gw.refreshModelsAsyncResult(cb, t);
  else if (method == QLatin1String("chat")) gw.chatAsyncResult(args.value(0), args.value(1), cb, t);
  else if (method == QLatin1String("job")) gw.jobAsyncResult(args.value(0), cb, t);
  else if (method == QLatin1String("cancel")) gw.cancelAsyncResult(args.value(0), cb, t);
  else deliver(false, QString(), QStringLiteral("unknown method ") + method);
}

void subscribeGatewayEvents(LogosModuleContext& ctx, std::function<void(const QString&)> onJobUpdate,
                            std::function<void()> onModelsChanged) {
  auto& gw = ctx.modules().ai_gateway_core;
  // Events carry no text (any module can see them): jobUpdate says "this
  // watch changed", so the Gateway polls job() at once.
  gw.on(QStringLiteral("jobUpdate"), [onJobUpdate](const QVariantList& a) {
    onJobUpdate(a.value(0).toString());
  });
  gw.on(QStringLiteral("modelsChanged"), [onModelsChanged](const QVariantList&) { onModelsChanged(); });
}

#include "logos_storage_transport.h"

#include <optional>
#include <QJsonDocument>
#include <QMetaObject>
#include <QObject>
#include <QPointer>

#include "logos_module_context.h"
#include "logos_sdk.h"     // generated: LogosModules with storage_module
#include "logos_types.h"   // LogosResult

LogosStorageTransport::LogosStorageTransport(LogosModuleContext* owner)
    : ctx_(owner), thread_(dynamic_cast<QObject*>(owner)) {
  // Storage's events carry a JSON payload as their one argument. Hand each to
  // the backend's thread.
  auto& st = ctx_->modules().storage_module;
  QPointer<QObject> target(thread_);
  for (const char* name : {"storageUploadProgress", "storageUploadDone", "storageDownloadProgress",
                           "storageDownloadDone", "storageNamePublishDone"}) {
    const QString event = QString::fromLatin1(name);
    st.on(event, [this, target, event](const QVariantList& a) {
      const auto doc = QJsonDocument::fromJson(a.value(0).toString().toUtf8());
      if (!target || !doc.isObject()) return;
      const QJsonObject payload = doc.object();
      QMetaObject::invokeMethod(target.data(), [this, event, payload] { emitEvent(event, payload); },
                                Qt::QueuedConnection);
    });
  }
}

void LogosStorageTransport::call(const QString& method, const QVariantList& args, Done done) {
  QPointer<QObject> target(thread_);
  auto deliver = [target, done](bool ok, const QString& value, const QString& error) {
    if (!target) return;
    QMetaObject::invokeMethod(target.data(), [done, ok, value, error] { done(ok, value, error); },
                              Qt::QueuedConnection);
  };
  // LogosResult::getError() throws on a success and getString() on a failure.
  auto cb = [deliver](LogosResult r) {
    if (r.success) deliver(true, r.value.toString(), QString());
    else deliver(false, QString(), r.getError());
  };
  auto& st = ctx_->modules().storage_module;

  if (method == QLatin1String("peerId")) st.peerIdAsync(cb);
  else if (method == QLatin1String("uploadUrl")) st.uploadUrlAsync(args.value(0).toString(), args.value(1).toInt(), args.value(2).toBool(), cb);
  else if (method == QLatin1String("downloadToUrl"))
    st.downloadToUrlAsync(args.value(0).toString(), args.value(1).toString(), args.value(2).toBool(), args.value(3).toInt(),
                          args.value(4).toBool(), args.value(5).toBool(), cb);
  else if (method == QLatin1String("namePublish")) st.namePublishAsync(args.value(0).toString(), args.value(1).toString(), std::nullopt, cb);
  else if (method == QLatin1String("remove")) st.removeAsync(args.value(0).toString(), cb);
  else deliver(false, QString(), QStringLiteral("unknown method ") + method);
}

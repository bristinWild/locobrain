#include "logos_storage_transport.h"

#include <cstdint>
#include <optional>
#include <QJsonObject>
#include <QJsonDocument>
#include <QMetaObject>
#include <QObject>
#include <QPointer>

#include "logos_module_context.h"
#include "logos_sdk.h"     // generated: LogosModules with storage_module
#include "logos_result.h"  // StdLogosResult

LogosStorageTransport::LogosStorageTransport(LogosModuleContext* ctx, QObject* thread)
    : ctx_(ctx), thread_(thread) {
  // Storage's events carry a JSON payload as their one argument. They arrive
  // on the host's threads; hand each to the engine's thread.
  auto& st = ctx_->modules().storage_module;
  QPointer<QObject> target(thread_);
  auto handler = [this, target](const char* name) {
    const QString event = QString::fromLatin1(name);
    return [this, target, event](const std::string& payload) {
      const auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(payload));
      if (!target || !doc.isObject()) return;
      const QJsonObject obj = doc.object();
      QMetaObject::invokeMethod(target.data(), [this, event, obj] { emitEvent(event, obj); }, Qt::QueuedConnection);
    };
  };
  st.onStorageUploadProgress(handler("storageUploadProgress"));
  st.onStorageUploadDone(handler("storageUploadDone"));
  st.onStorageDownloadProgress(handler("storageDownloadProgress"));
  st.onStorageDownloadDone(handler("storageDownloadDone"));
  st.onStorageNamePublishDone(handler("storageNamePublishDone"));
}

void LogosStorageTransport::call(const QString& method, const QVariantList& args, Done done) {
  QPointer<QObject> target(thread_);
  auto deliver = [target, done](bool ok, const QString& value, const QString& error) {
    if (!target) return;
    QMetaObject::invokeMethod(target.data(), [done, ok, value, error] { done(ok, value, error); },
                              Qt::QueuedConnection);
  };
  auto cb = [deliver](logos::AsyncResult<StdLogosResult> r) {
    if (!r.ok()) { deliver(false, QString(), QString::fromStdString(r.error.code + ": " + r.error.message)); return; }
    const StdLogosResult& v = r.value;
    if (!v.success) { deliver(false, QString(), QString::fromStdString(v.error)); return; }
    const std::string text = v.value.is_string() ? v.value.get<std::string>() : v.value.dump();
    deliver(true, QString::fromStdString(text), QString());
  };
  auto& st = ctx_->modules().storage_module;
  auto str = [&](int i) { return args.value(i).toString().toStdString(); };
  auto num = [&](int i) { return static_cast<int64_t>(args.value(i).toLongLong()); };

  if (method == QLatin1String("peerId")) st.peerIdAsyncResult(cb);
  else if (method == QLatin1String("uploadUrl")) st.uploadUrlAsyncResult(str(0), num(1), args.value(2).toBool(), cb);
  else if (method == QLatin1String("downloadToUrl"))
    st.downloadToUrlAsyncResult(str(0), str(1), args.value(2).toBool(), num(3), args.value(4).toBool(), args.value(5).toBool(), cb);
  else if (method == QLatin1String("namePublish")) st.namePublishAsyncResult(str(0), str(1), LogosMap(), cb);
  else if (method == QLatin1String("remove")) st.removeAsyncResult(str(0), cb);
  else deliver(false, QString(), QStringLiteral("unknown method ") + method);
}

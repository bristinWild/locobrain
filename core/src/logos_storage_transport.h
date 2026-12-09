#pragma once

// The real StorageTransport: Logos Storage's core through the typed wrapper the
// builder generates from contracts/storage_module.lidl
// (modules().storage_module.<method>Async). With logos_gateway_transport.cpp,
// the only code that needs the generated logos_sdk.h.

#include "backup.h"

class LogosModuleContext;
class QObject;

class LogosStorageTransport : public StorageTransport {
public:
  // `owner` is the backend: replies and events are delivered on its thread.
  LogosStorageTransport(LogosModuleContext* ctx, QObject* thread);
  void call(const QString& method, const QVariantList& args, Done done) override;

private:
  LogosModuleContext* ctx_;
  QObject* thread_;
};

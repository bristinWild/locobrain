#include "core_probe.h"

#include <iostream>

#include <QString>
#include <QVariantList>

#include "logos_module_context.h"
#include "logos_sdk.h"   // generated: LogosModules with locobrain_core

void probeCore(LogosModuleContext& ctx) {
  auto& core = ctx.modules().locobrain_core;

  // Subscribe first, so the tick that ping() causes is not missed.
  core.on(QStringLiteral("tick"), [](const QVariantList& a) {
    std::cerr << "[locobrain] core event tick " << a.value(0).toString().toStdString() << std::endl;
  });

  core.pingAsyncResult([](logos::AsyncResult<QString> r) {
    std::cerr << "[locobrain] core ping ok=" << r.ok() << " " << r.value.toStdString() << std::endl;
  }, Timeout(15000));

  core.guardedAsyncResult([](logos::AsyncResult<QString> r) {
    std::cerr << "[locobrain] core guarded ok=" << r.ok() << " " << r.value.toStdString() << std::endl;
  }, Timeout(15000));
}

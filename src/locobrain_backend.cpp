#include "locobrain_backend.h"

#include <iostream>

#include <QJsonDocument>
#include <QJsonObject>

#include "locobrain_core/info.h"

#ifndef LOCOBRAIN_VERSION
#define LOCOBRAIN_VERSION "dev"
#endif

namespace {

QString toJson(const QJsonObject& o) {
  return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

}  // namespace

LocobrainBackend::LocobrainBackend() {
  setAppVersion(QStringLiteral(LOCOBRAIN_VERSION));
  setStatus(QStringLiteral("Starting…"));
  std::cerr << "[locobrain] backend created, version " << LOCOBRAIN_VERSION << std::endl;
}

LocobrainBackend::~LocobrainBackend() {
  std::cerr << "[locobrain] backend stopped" << std::endl;
}

void LocobrainBackend::onContextReady() {
  // 1.2: open $LOGOS_USER_DIR/module_data/locobrain/locobrain.sqlite3 here,
  // run migrations, and only then report ready.
  setReady(true);
  setStatus(QStringLiteral("Ready"));
  std::cerr << "[locobrain] started (" << locobrain_core::engine_name() << ")" << std::endl;
}

QString LocobrainBackend::hello() {
  return toJson(QJsonObject{
      {QStringLiteral("ok"), true},
      {QStringLiteral("version"), appVersion()},
      {QStringLiteral("ready"), ready()},
      {QStringLiteral("status"), status()},
  });
}

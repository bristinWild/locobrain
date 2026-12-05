#include "locobrain_backend.h"

#include <exception>
#include <iostream>

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include "locobrain_core/info.h"
#include "locobrain_core/store.h"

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
  store_.reset();
  std::cerr << "[locobrain] backend stopped" << std::endl;
}

QString LocobrainBackend::dataDir() {
  // Basecamp gives each instance a data folder in LOGOS_USER_DIR; modules keep
  // their files in module_data/<name>. Without it, use the same layout under
  // the system's data folder (~/Library/Application Support on macOS,
  // ~/.local/share on Linux), which is where Basecamp keeps it by default.
  QString base = qEnvironmentVariable("LOGOS_USER_DIR");
  if (base.isEmpty())
    base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QStringLiteral("/Logos/LogosBasecamp");
  return QDir(base).filePath(QStringLiteral("module_data/locobrain"));
}

void LocobrainBackend::openStore() {
  const QString dir = dataDir();
  if (!QDir().mkpath(dir)) {
    setStatus(QStringLiteral("Couldn't create the data folder"));
    std::cerr << "[locobrain] can't create data folder" << std::endl;
    return;
  }
  QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  dataPath_ = QDir(dir).filePath(QStringLiteral("locobrain.sqlite3"));

  try {
    store_ = std::make_unique<locobrain_core::Store>(dataPath_.toStdString());
    const int recovered = store_->recover_interrupted();
    const auto projects = store_->list_projects().size();
    std::cerr << "[locobrain] database open: schema " << locobrain_core::schema_version() << ", " << projects
              << " project(s)";
    if (recovered) std::cerr << ", " << recovered << " interrupted answer(s) marked stopped";
    std::cerr << std::endl;
    setReady(true);
    setStatus(QStringLiteral("Ready"));
  } catch (const std::exception& e) {
    store_.reset();
    setReady(false);
    setStatus(QStringLiteral("Couldn't open the database: ") + QString::fromUtf8(e.what()));
    std::cerr << "[locobrain] database error: " << e.what() << std::endl;
  }
}

void LocobrainBackend::onContextReady() {
  openStore();
  std::cerr << "[locobrain] started (" << locobrain_core::engine_name() << ")" << std::endl;
}

QString LocobrainBackend::hello() {
  return toJson(QJsonObject{
      {QStringLiteral("ok"), true},
      {QStringLiteral("version"), appVersion()},
      {QStringLiteral("ready"), ready()},
      {QStringLiteral("status"), status()},
      {QStringLiteral("schema"), locobrain_core::schema_version()},
  });
}

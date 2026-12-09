#include "server_settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

#include <sys/stat.h>
#include <unistd.h>

namespace server_settings {

namespace {

// lstat: a symlink is reported as one, never followed.
bool ownedPrivateFile(const QString& path, bool allowGroupOtherRead, QString* error) {
  struct stat st {};
  const QByteArray p = QFile::encodeName(path);
  if (::lstat(p.constData(), &st) != 0) { *error = QStringLiteral("not found"); return false; }
  if (S_ISLNK(st.st_mode)) { *error = QStringLiteral("is a symlink"); return false; }
  if (!S_ISREG(st.st_mode)) { *error = QStringLiteral("is not a file"); return false; }
  if (st.st_uid != ::getuid()) { *error = QStringLiteral("is owned by another user"); return false; }
  if (st.st_mode & (S_IWGRP | S_IWOTH)) { *error = QStringLiteral("can be changed by other users"); return false; }
  if (!allowGroupOtherRead && (st.st_mode & (S_IRGRP | S_IROTH | S_IXGRP | S_IXOTH))) {
    *error = QStringLiteral("can be read by other users (chmod 600)");
    return false;
  }
  return true;
}

}  // namespace

Settings load(const QString& dir) {
  Settings s;
  const QString path = QDir(dir).filePath(QStringLiteral("server.json"));
  if (!QFileInfo::exists(path) && !QFileInfo(path).isSymLink()) return s;
  s.present = true;
  QString why;
  if (!ownedPrivateFile(path, /*allowGroupOtherRead=*/true, &why)) {
    s.error = QStringLiteral("server.json ") + why;
    return s;
  }
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    s.error = QStringLiteral("server.json can't be read");
    return s;
  }
  QJsonParseError pe{};
  const QJsonDocument doc = QJsonDocument::fromJson(f.read(64 * 1024), &pe);
  if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
    s.error = QStringLiteral("server.json is not a JSON object");
    return s;
  }
  const QJsonObject o = doc.object();
  const QString pf = o.value(QStringLiteral("passphraseFile")).toString().trimmed();
  if (!pf.isEmpty()) {
    if (QDir::isRelativePath(pf)) s.error = QStringLiteral("passphraseFile must be an absolute path");
    else s.passphraseFile = pf;
  }
  s.ollama = o.value(QStringLiteral("ollama")).toString().trimmed();
  return s;
}

QString readPassphrase(const QString& path, QString* error) {
  QString why;
  if (!ownedPrivateFile(path, /*allowGroupOtherRead=*/false, &why)) {
    *error = QStringLiteral("the passphrase file ") + why;
    return {};
  }
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    *error = QStringLiteral("the passphrase file can't be read");
    return {};
  }
  QString pass = QString::fromUtf8(f.read(4096));
  while (pass.endsWith(QLatin1Char('\n')) || pass.endsWith(QLatin1Char('\r'))) pass.chop(1);
  if (pass.isEmpty()) *error = QStringLiteral("the passphrase file is empty");
  return pass;
}

}  // namespace server_settings

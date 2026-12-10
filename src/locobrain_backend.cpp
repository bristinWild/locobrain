#include "locobrain_backend.h"

#include <iostream>

#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QVariantList>

#include "logos_sdk.h"   // generated: LogosModules with locobrain_core

namespace {

constexpr int kCallTimeoutMs = 60 * 1000;   // the core answers at once; a search may embed a question first
constexpr int kFlushMs = 25;                // changes arriving together are read together (answer text)

QString unreachable() {
  return QStringLiteral("{\"ok\":false,\"error\":\"LocoBrain's core isn't responding\"}");
}

}  // namespace

LocobrainBackend::LocobrainBackend() {
  flushTimer_.setSingleShot(true);
  QObject::connect(&flushTimer_, &QTimer::timeout, this, [this] { flush(); });
  std::cerr << "[locobrain] app backend created, version " << LOCOBRAIN_VERSION << std::endl;
}

LocobrainBackend::~LocobrainBackend() {
  std::cerr << "[locobrain] app backend stopped" << std::endl;
}

template <typename F>
QString LocobrainBackend::forward(F&& call) {
  logos::CallError err;
  QString out = call(&err, Timeout(kCallTimeoutMs));
  if (!err.ok()) {
    // The first call after the app reopens can meet a token Basecamp is still
    // exchanging with the (already running) core; one more try gets through.
    logos::CallError again;
    out = call(&again, Timeout(kCallTimeoutMs));
    if (!again.ok()) {
      std::cerr << "[locobrain] core call failed: " << again.code << std::endl;
      return unreachable();
    }
  }
  return out;
}

void LocobrainBackend::onContextReady() {
  auto& core = modules().locobrain_core;
  // Events carry only the name of what changed; read it, a moment later, on this thread.
  core.on(QStringLiteral("changed"), [this](const QVariantList& a) {
    const QString name = a.value(0).toString();
    QMetaObject::invokeMethod(this, [this, name] {
      dirty_.insert(name);
      if (!flushTimer_.isActive()) flushTimer_.start(kFlushMs);
    }, Qt::QueuedConnection);
  });
  pullAll();
  std::cerr << "[locobrain] app backend started" << std::endl;
}

LogosShutdown LocobrainBackend::aboutToUnload() {
  // The core keeps running after the window closes: it locks unless the
  // owner's passphrase file unlocked it (then agents keep working).
  logos::CallError err;
  modules().locobrain_core.windowClosed(&err, Timeout(5000));
  std::cerr << "[locobrain] window closed" << (err.ok() ? "" : ": core not reached") << std::endl;
  return LogosShutdown::Synchronous;
}

void LocobrainBackend::pullAll() {
  logos::CallError err;
  const QString json = modules().locobrain_core.snapshot(&err, Timeout(kCallTimeoutMs));
  if (!err.ok()) {
    // Same token exchange as above: keep trying for ~20 s before giving up.
    if (++pullTries_ <= 40) {
      setStatus(QStringLiteral("Connecting to LocoBrain's core..."));
      QTimer::singleShot(500, this, [this] { pullAll(); });
    } else {
      setStatus(QStringLiteral("LocoBrain's core isn't responding"));
    }
    return;
  }
  pullTries_ = 0;
  const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
  for (auto it = o.begin(); it != o.end(); ++it) applyProp(it.key(), it.value().toString());
}

void LocobrainBackend::flush() {
  const QSet<QString> names = dirty_;
  dirty_.clear();
  for (const QString& name : names) {
    logos::CallError err;
    const QString v = modules().locobrain_core.prop(name, &err, Timeout(kCallTimeoutMs));
    if (err.ok()) applyProp(name, v);
  }
}

void LocobrainBackend::applyProp(const QString& name, const QString& v) {
  if (name == QLatin1String("appVersion")) setAppVersion(v);
  else if (name == QLatin1String("ready")) setReady(v == QLatin1String("true"));
  else if (name == QLatin1String("status")) setStatus(v);
  else if (name == QLatin1String("dataPath")) setDataPath(v);
  else if (name == QLatin1String("encrypted")) setEncrypted(v == QLatin1String("true"));
  else if (name == QLatin1String("locked")) setLocked(v == QLatin1String("true"));
  else if (name == QLatin1String("unattended")) setUnattended(v == QLatin1String("true"));
  else if (name == QLatin1String("projectsJson")) setProjectsJson(v);
  else if (name == QLatin1String("defaultModel")) setDefaultModel(v);
  else if (name == QLatin1String("theme")) setTheme(v);
  else if (name == QLatin1String("gatewayJson")) setGatewayJson(v);
  else if (name == QLatin1String("streamJson")) setStreamJson(v);
  else if (name == QLatin1String("importJson")) setImportJson(v);
  else if (name == QLatin1String("embedJson")) setEmbedJson(v);
  else if (name == QLatin1String("learnJson")) setLearnJson(v);
  else if (name == QLatin1String("backupJson")) setBackupJson(v);
  else if (name == QLatin1String("agentJson")) setAgentJson(v);
}

QString LocobrainBackend::hello() {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.hello(e, t); });
}

QString LocobrainBackend::chooseDefaultModel(QString model) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.chooseDefaultModel(model, e, t); });
}

QString LocobrainBackend::chooseTheme(QString theme) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.chooseTheme(theme, e, t); });
}

QString LocobrainBackend::createProject(QString name) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.createProject(name, e, t); });
}

QString LocobrainBackend::renameProject(QString id, QString name) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.renameProject(id, name, e, t); });
}

QString LocobrainBackend::setProjectInstructions(QString id, QString instructions) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.setProjectInstructions(id, instructions, e, t); });
}

QString LocobrainBackend::setProjectModel(QString id, QString model) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.setProjectModel(id, model, e, t); });
}

QString LocobrainBackend::deleteProject(QString id) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.deleteProject(id, e, t); });
}

QString LocobrainBackend::listConversations(QString projectId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.listConversations(projectId, e, t); });
}

QString LocobrainBackend::createConversation(QString projectId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.createConversation(projectId, e, t); });
}

QString LocobrainBackend::renameConversation(QString id, QString title) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.renameConversation(id, title, e, t); });
}

QString LocobrainBackend::deleteConversation(QString id) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.deleteConversation(id, e, t); });
}

QString LocobrainBackend::listMessages(QString conversationId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.listMessages(conversationId, e, t); });
}

QString LocobrainBackend::startTurn(QString conversationId, QString text, QString model) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.startTurn(conversationId, text, model, e, t); });
}

QString LocobrainBackend::retryTurn(QString assistantMessageId, QString model) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.retryTurn(assistantMessageId, model, e, t); });
}

QString LocobrainBackend::stopAnswer() {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.stopAnswer(e, t); });
}

QString LocobrainBackend::checkGateway() {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.checkGateway(e, t); });
}

QString LocobrainBackend::listSources(QString projectId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.listSources(projectId, e, t); });
}

QString LocobrainBackend::getSource(QString id) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.getSource(id, e, t); });
}

QString LocobrainBackend::addNote(QString projectId, QString title, QString body) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.addNote(projectId, title, body, e, t); });
}

QString LocobrainBackend::updateNote(QString id, QString title, QString body) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.updateNote(id, title, body, e, t); });
}

QString LocobrainBackend::deleteSource(QString id) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.deleteSource(id, e, t); });
}

QString LocobrainBackend::importFolder(QString projectId, QString path) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.importFolder(projectId, path, e, t); });
}

QString LocobrainBackend::refreshSource(QString id) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.refreshSource(id, e, t); });
}

QString LocobrainBackend::projectOpened(QString projectId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.projectOpened(projectId, e, t); });
}

QString LocobrainBackend::cancelImport() {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.cancelImport(e, t); });
}

QString LocobrainBackend::browseFolder(QString path) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.browseFolder(path, e, t); });
}

QString LocobrainBackend::searchMemory(QString projectId, QString query) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.searchMemory(projectId, query, e, t); });
}

QString LocobrainBackend::checkEmbeddings() {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.checkEmbeddings(e, t); });
}

QString LocobrainBackend::listFacts(QString projectId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.listFacts(projectId, e, t); });
}

QString LocobrainBackend::addFact(QString projectId, QString text) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.addFact(projectId, text, e, t); });
}

QString LocobrainBackend::updateFact(QString id, QString text) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.updateFact(id, text, e, t); });
}

QString LocobrainBackend::setFactStatus(QString id, QString status) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.setFactStatus(id, status, e, t); });
}

QString LocobrainBackend::deleteFact(QString id) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.deleteFact(id, e, t); });
}

QString LocobrainBackend::setProjectLearning(QString projectId, QString mode) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.setProjectLearning(projectId, mode, e, t); });
}

QString LocobrainBackend::memoryMap(QString projectId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.memoryMap(projectId, e, t); });
}

QString LocobrainBackend::sourcePassages(QString sourceId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.sourcePassages(sourceId, e, t); });
}

QString LocobrainBackend::unlock(QString passphrase) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.unlock(passphrase, e, t); });
}

QString LocobrainBackend::enableEncryption(QString passphrase) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.enableEncryption(passphrase, e, t); });
}

QString LocobrainBackend::changePassphrase(QString current, QString next) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.changePassphrase(current, next, e, t); });
}

QString LocobrainBackend::lockNow() {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.lockNow(e, t); });
}

QString LocobrainBackend::grantRead(QString connectionId, QString projectId, int days) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.grantRead(connectionId, projectId, days, e, t); });
}

QString LocobrainBackend::revokeGrant(QString connectionId, QString projectId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.revokeGrant(connectionId, projectId, e, t); });
}

QString LocobrainBackend::rotateOwnerKey() {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.rotateOwnerKey(e, t); });
}

QString LocobrainBackend::checkBackup() {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.checkBackup(e, t); });
}

QString LocobrainBackend::backupNow() {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.backupNow(e, t); });
}

QString LocobrainBackend::restoreBackup(QString passphrase) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.restoreBackup(passphrase, e, t); });
}

QString LocobrainBackend::restoreBackupFrom(QString cid, QString passphrase) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.restoreBackupFrom(cid, passphrase, e, t); });
}

QString LocobrainBackend::setBackupShare(bool on) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.setBackupShare(on, e, t); });
}

QString LocobrainBackend::setBackupAuto(bool on) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.setBackupAuto(on, e, t); });
}

QString LocobrainBackend::setProjectPrivacy(QString projectId, QString mode) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.setProjectPrivacy(projectId, mode, e, t); });
}

QString LocobrainBackend::createConnection(QString projectId, QString label, QString access, int days) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.createConnection(projectId, label, access, days, e, t); });
}

QString LocobrainBackend::listConnections(QString projectId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.listConnections(projectId, e, t); });
}

QString LocobrainBackend::revokeConnection(QString connectionId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.revokeConnection(connectionId, e, t); });
}

QString LocobrainBackend::removeConnection(QString connectionId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.removeConnection(connectionId, e, t); });
}

QString LocobrainBackend::listAccess(QString projectId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.listAccess(projectId, e, t); });
}

QString LocobrainBackend::clearAccessLog(QString projectId) {
  return forward([&](logos::CallError* e, Timeout t) { return modules().locobrain_core.clearAccessLog(projectId, e, t); });
}

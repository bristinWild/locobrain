#include "locobrain_core_impl.h"

#include "engine.h"
#include "logos_caller.h"

#include <iostream>

#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QThread>

namespace {

// The only module the core answers: the app's backend (docs/DEVELOPMENT.md, section 9).
constexpr const char* kAppBackend = "locobrain_backend";

QString q(const std::string& s) { return QString::fromStdString(s); }

std::string refused() { return "{\"ok\":false,\"error\":\"not allowed\"}"; }
std::string starting() { return "{\"ok\":false,\"error\":\"LocoBrain is starting\"}"; }

// Runs f on the engine's thread (the store and the workers belong to it) and waits.
// The calls arrive on the host's threads.
template <typename F>
std::string onEngine(Engine* e, F&& f) {
    if (QThread::currentThread() == e->thread()) return f();
    std::string out;
    QMetaObject::invokeMethod(e, [&] { out = f(); }, Qt::BlockingQueuedConnection);
    return out;
}

}  // namespace

// Read at the top of every handler: the caller is only known during the dispatch.
#define LB_GUARD()                                                          \
    do {                                                                    \
        if (!logos::currentCaller().isModule(kAppBackend)) {                \
            std::cerr << "[locobrain_core] refused a call" << std::endl;    \
            return refused();                                               \
        }                                                                   \
        if (!engine_) return starting();                                    \
    } while (0)

std::string LocobrainCoreImpl::hello() {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->hello().toStdString(); });
}

std::string LocobrainCoreImpl::chooseDefaultModel(const std::string& model) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->chooseDefaultModel(q(model)).toStdString(); });
}

std::string LocobrainCoreImpl::chooseTheme(const std::string& theme) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->chooseTheme(q(theme)).toStdString(); });
}

std::string LocobrainCoreImpl::createProject(const std::string& name) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->createProject(q(name)).toStdString(); });
}

std::string LocobrainCoreImpl::renameProject(const std::string& id, const std::string& name) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->renameProject(q(id), q(name)).toStdString(); });
}

std::string LocobrainCoreImpl::setProjectInstructions(const std::string& id, const std::string& instructions) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->setProjectInstructions(q(id), q(instructions)).toStdString(); });
}

std::string LocobrainCoreImpl::setProjectModel(const std::string& id, const std::string& model) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->setProjectModel(q(id), q(model)).toStdString(); });
}

std::string LocobrainCoreImpl::deleteProject(const std::string& id) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->deleteProject(q(id)).toStdString(); });
}

std::string LocobrainCoreImpl::listConversations(const std::string& projectId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->listConversations(q(projectId)).toStdString(); });
}

std::string LocobrainCoreImpl::createConversation(const std::string& projectId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->createConversation(q(projectId)).toStdString(); });
}

std::string LocobrainCoreImpl::renameConversation(const std::string& id, const std::string& title) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->renameConversation(q(id), q(title)).toStdString(); });
}

std::string LocobrainCoreImpl::deleteConversation(const std::string& id) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->deleteConversation(q(id)).toStdString(); });
}

std::string LocobrainCoreImpl::listMessages(const std::string& conversationId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->listMessages(q(conversationId)).toStdString(); });
}

std::string LocobrainCoreImpl::startTurn(const std::string& conversationId, const std::string& text, const std::string& model) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->startTurn(q(conversationId), q(text), q(model)).toStdString(); });
}

std::string LocobrainCoreImpl::retryTurn(const std::string& assistantMessageId, const std::string& model) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->retryTurn(q(assistantMessageId), q(model)).toStdString(); });
}

std::string LocobrainCoreImpl::stopAnswer() {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->stopAnswer().toStdString(); });
}

std::string LocobrainCoreImpl::checkGateway() {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->checkGateway().toStdString(); });
}

std::string LocobrainCoreImpl::listSources(const std::string& projectId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->listSources(q(projectId)).toStdString(); });
}

std::string LocobrainCoreImpl::getSource(const std::string& id) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->getSource(q(id)).toStdString(); });
}

std::string LocobrainCoreImpl::addNote(const std::string& projectId, const std::string& title, const std::string& body) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->addNote(q(projectId), q(title), q(body)).toStdString(); });
}

std::string LocobrainCoreImpl::updateNote(const std::string& id, const std::string& title, const std::string& body) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->updateNote(q(id), q(title), q(body)).toStdString(); });
}

std::string LocobrainCoreImpl::deleteSource(const std::string& id) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->deleteSource(q(id)).toStdString(); });
}

std::string LocobrainCoreImpl::importFolder(const std::string& projectId, const std::string& path) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->importFolder(q(projectId), q(path)).toStdString(); });
}

std::string LocobrainCoreImpl::refreshSource(const std::string& id) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->refreshSource(q(id)).toStdString(); });
}

std::string LocobrainCoreImpl::projectOpened(const std::string& projectId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->projectOpened(q(projectId)).toStdString(); });
}

std::string LocobrainCoreImpl::cancelImport() {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->cancelImport().toStdString(); });
}

std::string LocobrainCoreImpl::browseFolder(const std::string& path) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->browseFolder(q(path)).toStdString(); });
}

std::string LocobrainCoreImpl::searchMemory(const std::string& projectId, const std::string& query) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->searchMemory(q(projectId), q(query)).toStdString(); });
}

std::string LocobrainCoreImpl::checkEmbeddings() {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->checkEmbeddings().toStdString(); });
}

std::string LocobrainCoreImpl::listFacts(const std::string& projectId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->listFacts(q(projectId)).toStdString(); });
}

std::string LocobrainCoreImpl::addFact(const std::string& projectId, const std::string& text) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->addFact(q(projectId), q(text)).toStdString(); });
}

std::string LocobrainCoreImpl::updateFact(const std::string& id, const std::string& text) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->updateFact(q(id), q(text)).toStdString(); });
}

std::string LocobrainCoreImpl::setFactStatus(const std::string& id, const std::string& status) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->setFactStatus(q(id), q(status)).toStdString(); });
}

std::string LocobrainCoreImpl::deleteFact(const std::string& id) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->deleteFact(q(id)).toStdString(); });
}

std::string LocobrainCoreImpl::setProjectLearning(const std::string& projectId, const std::string& mode) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->setProjectLearning(q(projectId), q(mode)).toStdString(); });
}

std::string LocobrainCoreImpl::memoryMap(const std::string& projectId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->memoryMap(q(projectId)).toStdString(); });
}

std::string LocobrainCoreImpl::sourcePassages(const std::string& sourceId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->sourcePassages(q(sourceId)).toStdString(); });
}

std::string LocobrainCoreImpl::unlock(const std::string& passphrase) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->unlock(q(passphrase)).toStdString(); });
}

std::string LocobrainCoreImpl::enableEncryption(const std::string& passphrase) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->enableEncryption(q(passphrase)).toStdString(); });
}

std::string LocobrainCoreImpl::changePassphrase(const std::string& current, const std::string& next) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->changePassphrase(q(current), q(next)).toStdString(); });
}

std::string LocobrainCoreImpl::lockNow() {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->lockNow().toStdString(); });
}

std::string LocobrainCoreImpl::checkBackup() {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->checkBackup().toStdString(); });
}

std::string LocobrainCoreImpl::backupNow() {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->backupNow().toStdString(); });
}

std::string LocobrainCoreImpl::restoreBackup(const std::string& passphrase) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->restoreBackup(q(passphrase)).toStdString(); });
}

std::string LocobrainCoreImpl::restoreBackupFrom(const std::string& cid, const std::string& passphrase) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->restoreBackupFrom(q(cid), q(passphrase)).toStdString(); });
}

std::string LocobrainCoreImpl::setBackupShare(bool on) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->setBackupShare(on).toStdString(); });
}

std::string LocobrainCoreImpl::setBackupAuto(bool on) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->setBackupAuto(on).toStdString(); });
}

std::string LocobrainCoreImpl::setProjectPrivacy(const std::string& projectId, const std::string& mode) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->setProjectPrivacy(q(projectId), q(mode)).toStdString(); });
}

std::string LocobrainCoreImpl::createConnection(const std::string& projectId, const std::string& label, const std::string& access, int64_t days) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->createConnection(q(projectId), q(label), q(access), days).toStdString(); });
}

std::string LocobrainCoreImpl::listConnections(const std::string& projectId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->listConnections(q(projectId)).toStdString(); });
}

std::string LocobrainCoreImpl::revokeConnection(const std::string& connectionId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->revokeConnection(q(connectionId)).toStdString(); });
}

std::string LocobrainCoreImpl::removeConnection(const std::string& connectionId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->removeConnection(q(connectionId)).toStdString(); });
}

std::string LocobrainCoreImpl::listAccess(const std::string& projectId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->listAccess(q(projectId)).toStdString(); });
}

std::string LocobrainCoreImpl::clearAccessLog(const std::string& projectId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->clearAccessLog(q(projectId)).toStdString(); });
}

std::string LocobrainCoreImpl::grantRead(const std::string& connectionId, const std::string& projectId, int64_t days) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->grantRead(q(connectionId), q(projectId), static_cast<int>(days)).toStdString(); });
}

std::string LocobrainCoreImpl::revokeGrant(const std::string& connectionId, const std::string& projectId) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->revokeGrant(q(connectionId), q(projectId)).toStdString(); });
}

std::string LocobrainCoreImpl::rotateOwnerKey() {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->rotateOwnerKey().toStdString(); });
}

std::string LocobrainCoreImpl::windowClosed() {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->windowClosed().toStdString(); });
}

std::string LocobrainCoreImpl::prop(const std::string& name) {
    LB_GUARD();
    return onEngine(engine_, [&] { return engine_->propValue(q(name)).toStdString(); });
}

std::string LocobrainCoreImpl::snapshot() {
    LB_GUARD();
    return onEngine(engine_, [&] {
        QJsonObject o;
        for (const char* const* n = EngineProps::propNames(); *n; ++n)
            o.insert(QString::fromLatin1(*n), engine_->propValue(QString::fromLatin1(*n)));
        return QJsonDocument(o).toJson(QJsonDocument::Compact).toStdString();
    });
}

void LocobrainCoreImpl::onContextReady() {
    // This thread has the event loop the engine's timers and queued calls need.
    engine_ = new Engine();
    engine_->onChanged = [this](const char* name) { changed(std::string(name)); };
    engine_->start(this);
    std::cerr << "[locobrain_core] ready" << std::endl;
}

LogosShutdown LocobrainCoreImpl::aboutToUnload() {
    if (engine_) engine_->aboutToUnload();
    return LogosShutdown::Synchronous;
}

#pragma once

#include <atomic>
#include <memory>
#include <thread>

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include "logos_module_context.h"
#include "rep_locobrain_source.h"

namespace locobrain_core {
class Store;
}
class Gateway;
class GatewayTransport;

/*
 * LocobrainBackend: LocoBrain's C++ side in Basecamp.
 *
 * Runs as the core module locobrain_backend ("backend": "module", 1.7) and is
 * the Qt Remote Objects source for the contract in src/locobrain.rep; the QML
 * view holds a replica and has no other route into Logos.
 *
 * Owns the SQLite store (projects, chats, messages, settings) through
 * locobrain_core, assembles prompts, and runs answers in AI Gateway through
 * its Gateway (src/gateway.*), saving them as they arrive.
 *
 * Data: the host's per-module data folder (instancePersistencePath), with the
 * pre-1.7 database copied in once (src/data_location.*); folder 0700, file
 * 0600. Logs go to std::cerr prefixed "[locobrain]". Never log user content:
 * ids, counts, sizes and states only.
 */
class LocobrainBackend : public LocobrainSimpleSource, public LogosModuleContext {
public:
  LocobrainBackend();
  ~LocobrainBackend() override;

  // ── .rep SLOTs ─────────────────────────────────────────────────────────────
  QString hello() override;
  QString createProject(QString name) override;
  QString renameProject(QString id, QString name) override;
  QString setProjectInstructions(QString id, QString instructions) override;
  QString setProjectModel(QString id, QString model) override;
  QString deleteProject(QString id) override;
  QString listConversations(QString projectId) override;
  QString chooseDefaultModel(QString model) override;
  QString chooseTheme(QString theme) override;
  QString createConversation(QString projectId) override;
  QString renameConversation(QString id, QString title) override;
  QString deleteConversation(QString id) override;
  QString listMessages(QString conversationId) override;
  QString startTurn(QString conversationId, QString text, QString model) override;
  QString retryTurn(QString assistantMessageId, QString model) override;
  QString stopAnswer() override;
  QString checkGateway() override;
  // Memory (2.1)
  QString listSources(QString projectId) override;
  QString getSource(QString id) override;
  QString addNote(QString projectId, QString title, QString body) override;
  QString updateNote(QString id, QString title, QString body) override;
  QString deleteSource(QString id) override;
  QString importFolder(QString projectId, QString path) override;
  QString refreshSource(QString id) override;
  QString cancelImport() override;
  QString browseFolder(QString path) override;
  QString searchMemory(QString projectId, QString query) override;

  // Tests only: wait for a running import to end (then its result is queued
  // to this thread: process events to see it in importJson).
  void waitForImport();

  // Tests only: run without the Logos host, on a fake AI Gateway, in `dir`.
  void startForTests(GatewayTransport* transport, const QString& dir);

protected:
  // Fired once the host has wired the module: opens (and if needed moves)
  // the database, subscribes to AI Gateway's events, starts checking it.
  void onContextReady() override;
  // Closing the app: stop a running answer so it is saved as "stopped".
  LogosShutdown aboutToUnload() override;

private:
  void openStore(const QString& dir);
  void startGateway(GatewayTransport* transport);
  // Republishes projectsJson from the store.
  void refreshProjects();
  // Starts the answer for a turn the store just recorded.
  void beginAnswer(const QString& messageId, const QString& conversationId, const QString& model,
                   const QJsonArray& prompt);
  void onAnswerProgress(const QString& messageId, const QString& text);
  void onAnswerEnded(const QString& messageId, const QString& state, const QString& text, const QString& model,
                     const QString& error);
  void publishStream(const QString& status, const QString& text, const QString& model, const QString& error);

  // Runs a folder import or refresh on its own thread, with its own Store
  // (SQLite connection); progress and the result come back queued.
  QString startImport(const QString& projectId, const QString& path, const QString& refreshId);
  void publishImport(const QJsonObject& o);
  void stopImport();
  bool importBusyFor(const QString& projectId, const QString& sourceId) const;

  std::unique_ptr<locobrain_core::Store> store_;
  QString dataPath_;
  std::unique_ptr<GatewayTransport> transport_;   // the real one (owned) when hosted
  std::unique_ptr<Gateway> gateway_;
  // The answer being written
  QString streamMessageId_;
  QString streamConversationId_;
  QString streamModel_;
  qint64 lastSaveAt_ = 0;
  // The import (one at a time)
  std::thread importThread_;
  std::atomic<bool> importCancel_{false};
  std::atomic<bool> importRunning_{false};
  QString importProjectId_;
  QString importSourceId_;
};

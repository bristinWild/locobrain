#pragma once

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QTimer>

#include "locobrain_core/turns.h"
#include "engine_props.h"

class LogosModuleContext;
namespace locobrain_core {
class Store;
}
class Gateway;
class GatewayTransport;
class StorageTransport;
class Backup;
class McpServer;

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
class Engine : public QObject, public EngineProps {
public:
  Engine();
  ~Engine();

  // ── .rep SLOTs ─────────────────────────────────────────────────────────────
  QString hello();
  QString createProject(QString name);
  QString renameProject(QString id, QString name);
  QString setProjectInstructions(QString id, QString instructions);
  QString setProjectModel(QString id, QString model);
  QString deleteProject(QString id);
  QString listConversations(QString projectId);
  QString chooseDefaultModel(QString model);
  QString chooseTheme(QString theme);
  QString createConversation(QString projectId);
  QString renameConversation(QString id, QString title);
  QString deleteConversation(QString id);
  QString listMessages(QString conversationId);
  QString startTurn(QString conversationId, QString text, QString model);
  QString retryTurn(QString assistantMessageId, QString model);
  QString stopAnswer();
  QString checkGateway();
  // Memory (2.1)
  QString listSources(QString projectId);
  QString getSource(QString id);
  QString addNote(QString projectId, QString title, QString body);
  QString updateNote(QString id, QString title, QString body);
  QString deleteSource(QString id);
  QString importFolder(QString projectId, QString path);
  QString refreshSource(QString id);
  QString cancelImport();
  QString browseFolder(QString path);
  QString searchMemory(QString projectId, QString query);
  QString unlock(QString passphrase);
  QString enableEncryption(QString passphrase);
  QString changePassphrase(QString current, QString next);
  QString lockNow();
  QString rotateOwnerKey();
  // The app's window closed: lock, unless the passphrase file unlocked it
  // (then it stays open without a window). Not part of the .rep.
  QString windowClosed();
  QString checkBackup();
  QString setProjectPrivacy(QString projectId, QString mode);
  QString createConnection(QString projectId, QString label, QString access, int days);
  QString listConnections(QString projectId);
  QString revokeConnection(QString connectionId);
  QString removeConnection(QString connectionId);
  QString grantRead(QString connectionId, QString projectId, int days);
  QString revokeGrant(QString connectionId, QString projectId);
  QString listAccess(QString projectId);
  QString clearAccessLog(QString projectId);
  QString backupNow();
  QString restoreBackup(QString passphrase);
  QString restoreBackupFrom(QString cid, QString passphrase);
  QString setBackupShare(bool on);
  QString setBackupAuto(bool on);
  QString checkEmbeddings();
  QString projectOpened(QString projectId);
  QString listFacts(QString projectId);
  QString addFact(QString projectId, QString text);
  QString updateFact(QString id, QString text);
  QString setFactStatus(QString id, QString status);
  QString deleteFact(QString id);
  QString setProjectLearning(QString projectId, QString mode);
  QString memoryMap(QString projectId);
  QString sourcePassages(QString sourceId);

  // Tests only: wait until the learner has nothing queued or running.
  void waitForLearning(int timeoutMs);

  // Tests only: wait for a running import to end (then its result is queued
  // to this thread: process events to see it in importJson).
  void waitForImport();
  // Automatic refresh (2.3): every imported folder is re-checked this often
  // (tests shorten it), and a project's folders when it is opened.
  int autoRefreshMs = 5 * 60 * 1000;
  int openRecheckMs = 60 * 1000;   // not again within this after opening
  // Tests only: the embedding model in use ("" = none yet).
  std::string embeddingModel();

  // Tests only: run without the Logos host, on a fake AI Gateway, in `dir`.
  void startForTests(GatewayTransport* transport, const QString& dir, StorageTransport* storage = nullptr);
  // Tests only: runs the nightly check now.
  void backupTick() { backupTick(false); }
  int backupEveryMs = 15 * 60 * 1000;     // how often the nightly check runs
  qint64 backupMinGapMs = 24LL * 3600 * 1000;

  // Called by the core module once the host has wired it: opens (and if
  // needed moves) the database, subscribes to AI Gateway's events, starts
  // checking it, opens the agent door.
  void start(LogosModuleContext* ctx);
  // The core is unloading: stop a running answer so it is saved as "stopped".
  void aboutToUnload();

private:
  LogosModuleContext* ctx_ = nullptr;
  void openStore(const QString& dir);
  // 2.4: closes the database and stops everything that holds a connection.
  void closeStore();
  void startBackup(StorageTransport* transport);
  // 3.1: listens for agents while unlocked and some project is Connectable; closes the door otherwise.
  void syncMcp();
  void stopMcp();
  void publishAgents();
  void publishBackup();
  void backupTick(bool);
  QString runBackup(bool automatic);
  void finishRestore(const QString& file, const std::string& passphrase);
  QString startRestore(const QString& cid, const QString& passphrase);
  void backupResult(const QString& kind, bool ok, const QString& message, bool automatic);
  void wipeKey();
  // Opens it again (with dbKey_) and restarts the workers.
  void reopenStore();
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
  QString startImport(const QString& projectId, const QString& path, const QString& refreshId, bool automatic = false);
  // Queues the folders of one project ("" = all) for a quiet refresh.
  void queueAutoRefresh(const QString& projectId);
  void runAutoRefresh();
  void publishImport(const QJsonObject& o);
  void stopImport();
  bool importBusyFor(const QString& projectId, const QString& sourceId) const;

  // Meaning search (2.2): a background thread embeds passages through Ollama
  // (its own Store); questions are embedded on this thread just before a turn.
  void startEmbedder();
  void stopEmbedder();
  void wakeEmbedder();
  void embedLoop(const std::string& dbPath, const std::string& key);
  void publishEmbed(const QJsonObject& o);
  std::optional<locobrain_core::QueryVector> queryVector(const std::string& projectId, const std::string& text,
                                                         int timeoutMs);

  // A turn (2.2): stored at once, then, if the project has meaning search,
  // its question is embedded on queryThread_ (the "searching" phase) before
  // the prompt is built and the answer started on this thread.
  bool answerBusy() const;
  void launchTurn(locobrain_core::Turn t, const QString& model, const std::string& queryText, bool retry);
  void finishTurn(locobrain_core::Turn t, const QString& model,
                  const std::optional<locobrain_core::QueryVector>& query, bool retry);
  // Ends the searching phase early (Stop, chat deleted, closing).
  void cancelSearch();

  // Learning (2.3): after a complete answer, a job goes to learnThread_,
  // which asks a local model in Ollama for facts (its own Store).
  struct LearnJob {
    std::string projectId, conversationId, answerId;
  };
  void startLearner();
  void stopLearner();
  void queueLearning(const QString& answerId);
  void learnLoop(const std::string& dbPath, const std::string& key);
  void learnOne(locobrain_core::Store& store, const LearnJob& job);

  std::unique_ptr<locobrain_core::Store> store_;
  QString dataPath_;
  bool serverMode_ = false;          // server.json present: the door opens even with no Connectable project
  // Writes a new owner key to owner.key; makes one if there is none (or the file is gone).
  void ensureOwnerKey(bool replace);
  bool gatewaySubscribed_ = false;  // AI Gateway events subscribed (once it answered)
  QString dir_;                  // the data folder
  std::string dbKey_;            // the passphrase while unlocked ("" = not encrypted or locked)
  std::unique_ptr<GatewayTransport> transport_;   // the real one (owned) when hosted
  std::unique_ptr<Gateway> gateway_;
  // The answer being written
  QString streamMessageId_;
  QString streamConversationId_;
  QString streamModel_;
  QString streamStage_;            // "searching" while the question is embedded
  QJsonArray streamCitations_;     // the answer's memory passages
  qint64 lastSaveAt_ = 0;
  // The turn waiting for its question's embedding
  std::optional<locobrain_core::Turn> pendingTurn_;
  QString pendingModel_;
  bool pendingRetry_ = false;
  std::thread queryThread_;
  std::atomic<bool> queryCancel_{false};
  // The import (one at a time)
  std::thread importThread_;
  std::atomic<bool> importCancel_{false};
  std::atomic<bool> importRunning_{false};
  QString importProjectId_;
  QString importSourceId_;
  bool importAuto_ = false;
  quint64 importSeq_ = 0;         // results of a cancelled import are ignored
  QTimer autoTimer_;
  // Backup to Logos Storage (2.6)
  std::unique_ptr<StorageTransport> storageTransport_;
  std::unique_ptr<Backup> backup_;
  std::unique_ptr<McpServer> mcp_;
  qint64 agentSeq_ = 0;
  QTimer backupTimer_;
  QJsonObject backupResult_;
  QString backupPhase_;           // "snapshot" | "restoring" while the backend itself works
  quint64 backupSeq_ = 0;
  bool backupAuto_ = false;
  bool backupShare_ = false;
  QStringList autoQueue_;         // folder source ids waiting for a quiet refresh
  QHash<QString, qint64> openedAt_;
  // The embedder
  std::thread embedThread_;
  std::mutex embedMx_;
  std::condition_variable embedCv_;
  bool embedWake_ = false;
  std::atomic<bool> embedStop_{false};
  std::string embedModel_;        // guarded by embedMx_
  // The learner
  std::thread learnThread_;
  std::mutex learnMx_;
  std::condition_variable learnCv_;
  std::vector<LearnJob> learnQueue_;   // guarded by learnMx_
  bool learnBusy_ = false;             // guarded by learnMx_
  std::atomic<bool> learnStop_{false};
  quint64 learnSeq_ = 0;
};

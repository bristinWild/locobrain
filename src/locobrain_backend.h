#pragma once

#include <memory>

#include <QString>

#include "logos_ui_plugin_context.h"
#include "rep_locobrain_source.h"

namespace locobrain_core {
class Store;
}

/*
 * LocobrainBackend: LocoBrain's C++ side in Basecamp.
 *
 * Runs in its own ui-host process and is the Qt Remote Objects source for
 * the contract in src/locobrain.rep; the QML view holds a replica.
 *
 * Owns the SQLite store (projects, chats, messages, settings) through
 * locobrain_core, and assembles prompts. It never talks to a model: the QML
 * Model client (src/qml/GatewayClient.qml) does that (docs/DEVELOPMENT.md §3).
 *
 * Data: $LOGOS_USER_DIR/module_data/locobrain/locobrain.sqlite3 (folder 0700,
 * file 0600). Logs go to std::cerr prefixed "[locobrain]". Never log user
 * content: ids, counts, sizes and states only.
 */
class LocobrainBackend : public LocobrainSimpleSource, public LogosUiPluginContext {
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
  QString saveReply(QString messageId, QString content, QString status, QString model, QString error) override;

protected:
  // Fired once the plugin context is wired: opens and migrates the database.
  void onContextReady() override;

private:
  // The folder LocoBrain keeps its data in (created if missing).
  static QString dataDir();
  void openStore();
  // Republishes projectsJson from the store.
  void refreshProjects();

  std::unique_ptr<locobrain_core::Store> store_;
  QString dataPath_;
};

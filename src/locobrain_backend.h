#pragma once

#include <QHash>
#include <QSet>
#include <QString>
#include <QTimer>

#include "logos_module_context.h"
#include "rep_locobrain_source.h"

/*
 * LocobrainBackend: the app's side of LocoBrain since 0.4.0. It holds no data and does no
 * work: every SLOT of src/locobrain.rep is forwarded to the core module locobrain_core
 * (which holds the database, the memory, chat, backups and the agent door), and the core's
 * properties are copied into this source's PROPs as the core announces changes.
 * Generated from the .rep by 0.4.0's split.py; edit the generator or this file, not both.
 */
class LocobrainBackend : public LocobrainSimpleSource, public LogosModuleContext {
public:
  LocobrainBackend();
  ~LocobrainBackend() override;

  QString hello() override;
  QString chooseDefaultModel(QString model) override;
  QString chooseTheme(QString theme) override;
  QString createProject(QString name) override;
  QString renameProject(QString id, QString name) override;
  QString setProjectInstructions(QString id, QString instructions) override;
  QString setProjectModel(QString id, QString model) override;
  QString deleteProject(QString id) override;
  QString listConversations(QString projectId) override;
  QString createConversation(QString projectId) override;
  QString renameConversation(QString id, QString title) override;
  QString deleteConversation(QString id) override;
  QString listMessages(QString conversationId) override;
  QString startTurn(QString conversationId, QString text, QString model) override;
  QString retryTurn(QString assistantMessageId, QString model) override;
  QString stopAnswer() override;
  QString checkGateway() override;
  QString listSources(QString projectId) override;
  QString getSource(QString id) override;
  QString addNote(QString projectId, QString title, QString body) override;
  QString updateNote(QString id, QString title, QString body) override;
  QString deleteSource(QString id) override;
  QString importFolder(QString projectId, QString path) override;
  QString refreshSource(QString id) override;
  QString projectOpened(QString projectId) override;
  QString cancelImport() override;
  QString browseFolder(QString path) override;
  QString searchMemory(QString projectId, QString query) override;
  QString checkEmbeddings() override;
  QString listFacts(QString projectId) override;
  QString addFact(QString projectId, QString text) override;
  QString updateFact(QString id, QString text) override;
  QString setFactStatus(QString id, QString status) override;
  QString deleteFact(QString id) override;
  QString setProjectLearning(QString projectId, QString mode) override;
  QString memoryMap(QString projectId) override;
  QString sourcePassages(QString sourceId) override;
  QString unlock(QString passphrase) override;
  QString enableEncryption(QString passphrase) override;
  QString changePassphrase(QString current, QString next) override;
  QString lockNow() override;
  QString rotateOwnerKey() override;
  QString grantRead(QString connectionId, QString projectId, int days) override;
  QString revokeGrant(QString connectionId, QString projectId) override;
  QString checkBackup() override;
  QString backupNow() override;
  QString restoreBackup(QString passphrase) override;
  QString restoreBackupFrom(QString cid, QString passphrase) override;
  QString setBackupShare(bool on) override;
  QString setBackupAuto(bool on) override;
  QString setProjectPrivacy(QString projectId, QString mode) override;
  QString createConnection(QString projectId, QString label, QString access, int days) override;
  QString listConnections(QString projectId) override;
  QString revokeConnection(QString connectionId) override;
  QString removeConnection(QString connectionId) override;
  QString listAccess(QString projectId) override;
  QString clearAccessLog(QString projectId) override;

protected:
  // The host has wired the module: listen for the core's changes, read its state once.
  void onContextReady() override;
  // The window closed: lock an encrypted database, as closing the app always did.
  LogosShutdown aboutToUnload() override;

private:
  // Calls the core; a failure to reach it is reported as the usual JSON error.
  template <typename F>
  QString forward(F&& call);
  // Reads every property from the core (the first time, and after it came back).
  void pullAll();
  void applyProp(const QString& name, const QString& value);
  void flush();

  int pullTries_ = 0;
  QSet<QString> dirty_;
  QTimer flushTimer_;
};

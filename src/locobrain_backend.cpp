#include "locobrain_backend.h"

#include <exception>
#include <optional>
#include <iostream>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>

#include "data_location.h"
#include "gateway.h"
#include "logos_gateway_transport.h"
#include "locobrain_core/info.h"
#include "locobrain_core/store.h"
#include "locobrain_core/turns.h"

#ifndef LOCOBRAIN_VERSION
#define LOCOBRAIN_VERSION "dev"
#endif

namespace {

QString toJson(const QJsonObject& o) {
  return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

QString q(const std::string& s) { return QString::fromStdString(s); }
std::string s(const QString& q) { return q.toStdString(); }

QJsonObject projectJson(const locobrain_core::Project& p) {
  return QJsonObject{
      {QStringLiteral("id"), q(p.id)},
      {QStringLiteral("name"), q(p.name)},
      {QStringLiteral("instructions"), q(p.instructions)},
      {QStringLiteral("defaultModel"), p.default_model ? QJsonValue(q(*p.default_model)) : QJsonValue()},
      {QStringLiteral("privacyMode"), q(p.privacy_mode)},
      {QStringLiteral("createdAt"), static_cast<double>(p.created_at)},
      {QStringLiteral("updatedAt"), static_cast<double>(p.updated_at)},
      {QStringLiteral("chatCount"), p.conversation_count},
  };
}

QJsonValue nullable(const std::optional<std::string>& v) { return v ? QJsonValue(q(*v)) : QJsonValue(); }

QJsonObject conversationJson(const locobrain_core::Conversation& c) {
  return QJsonObject{
      {QStringLiteral("id"), q(c.id)},
      {QStringLiteral("projectId"), q(c.project_id)},
      {QStringLiteral("title"), q(c.title)},
      {QStringLiteral("preview"), q(c.preview)},
      {QStringLiteral("createdAt"), static_cast<double>(c.created_at)},
      {QStringLiteral("updatedAt"), static_cast<double>(c.updated_at)},
  };
}

QJsonObject messageJson(const locobrain_core::Message& m) {
  return QJsonObject{
      {QStringLiteral("id"), q(m.id)},
      {QStringLiteral("role"), q(m.role)},
      {QStringLiteral("content"), q(m.content)},
      {QStringLiteral("model"), nullable(m.model)},
      {QStringLiteral("status"), q(m.status)},
      {QStringLiteral("error"), nullable(m.error)},
      {QStringLiteral("createdAt"), static_cast<double>(m.created_at)},
  };
}

QJsonObject turnJson(const locobrain_core::Turn& t) {
  return QJsonObject{
      {QStringLiteral("userMessage"), messageJson(t.user)},
      {QStringLiteral("assistantMessage"), messageJson(t.assistant)},
  };
}

QJsonArray promptJson(const locobrain_core::Turn& t) {
  QJsonArray prompt;
  for (const auto& m : t.prompt)
    prompt.append(QJsonObject{{QStringLiteral("role"), q(m.role)}, {QStringLiteral("content"), q(m.content)}});
  return prompt;
}

constexpr const char* kDefaultModelKey = "default_model";
constexpr const char* kThemeKey = "theme";

bool validTheme(const QString& t) {
  return t == QLatin1String("light") || t == QLatin1String("dark") || t == QLatin1String("system");
}

QString ok(QJsonObject o = {}) {
  o.insert(QStringLiteral("ok"), true);
  return toJson(o);
}

QString fail(const QString& error) {
  return toJson(QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), error}});
}

// Runs one store operation for a SLOT. StoreError messages are written for the
// user and returned as they are; database failures are logged and reported
// generically (their text can mention SQL, never user content).
template <typename F>
QString storeCall(bool storeOpen, F&& body) {
  if (!storeOpen) return fail(QStringLiteral("Storage isn't ready yet"));
  try {
    return body();
  } catch (const locobrain_core::StoreError& e) {
    return fail(QString::fromUtf8(e.what()));
  } catch (const std::exception& e) {
    std::cerr << "[locobrain] database error: " << e.what() << std::endl;
    return fail(QStringLiteral("Something went wrong saving your data"));
  }
}

}  // namespace



LocobrainBackend::LocobrainBackend() {
  setAppVersion(QStringLiteral(LOCOBRAIN_VERSION));
  setStatus(QStringLiteral("Starting…"));
  std::cerr << "[locobrain] backend created, version " << LOCOBRAIN_VERSION << std::endl;
}

LocobrainBackend::~LocobrainBackend() {
  if (gateway_ && gateway_->busy()) gateway_->stop();   // saved as "stopped"
  gateway_.reset();
  transport_.reset();
  store_.reset();
  std::cerr << "[locobrain] backend stopped" << std::endl;
}

void LocobrainBackend::openStore(const QString& dir) {
  if (!QDir().mkpath(dir)) {
    setStatus(QStringLiteral("Couldn't create the data folder"));
    std::cerr << "[locobrain] can't create data folder" << std::endl;
    return;
  }
  QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  // 1.7: the backend moved to its own data folder; bring the old database once.
  const auto moved = data_location::migrateIfNeeded(dir, data_location::legacyDirs());
  if (moved.copied) std::cerr << "[locobrain] database copied from the pre-1.7 folder" << std::endl;
  else if (!moved.error.isEmpty()) std::cerr << "[locobrain] couldn't copy the pre-1.7 database: " << moved.error.toStdString() << std::endl;
  dataPath_ = QDir(dir).filePath(QStringLiteral("locobrain.sqlite3"));
  setDataPath(dataPath_);

  try {
    store_ = std::make_unique<locobrain_core::Store>(dataPath_.toStdString());
    const int recovered = store_->recover_interrupted();
    const auto projects = store_->list_projects().size();
    std::cerr << "[locobrain] database open: schema " << locobrain_core::schema_version() << ", " << projects
              << " project(s)";
    if (recovered) std::cerr << ", " << recovered << " interrupted answer(s) marked stopped";
    std::cerr << std::endl;
    refreshProjects();
    setDefaultModel(q(store_->get_setting(kDefaultModelKey).value_or("")));
    const QString theme = q(store_->get_setting(kThemeKey).value_or("light"));
    setTheme(validTheme(theme) ? theme : QStringLiteral("light"));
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
  openStore(data_location::chooseDir(QString::fromStdString(instancePersistencePath())));
  auto* transport = new LogosGatewayTransport(this);
  startGateway(transport);
  transport_.reset(transport);
  // AI Gateway's events reach us on the host's thread; handle them on ours.
  subscribeGatewayEvents(
      *this,
      [this](const QString& watchId) {
        QMetaObject::invokeMethod(this, [this, watchId] { if (gateway_) gateway_->onJobUpdate(watchId); }, Qt::QueuedConnection);
      },
      [this] {
        QMetaObject::invokeMethod(this, [this] { if (gateway_) gateway_->onModelsChanged(); }, Qt::QueuedConnection);
      });
  std::cerr << "[locobrain] started (" << locobrain_core::engine_name() << ")" << std::endl;
}

void LocobrainBackend::startForTests(GatewayTransport* transport, const QString& dir) {
  openStore(dir);
  startGateway(transport);
}

void LocobrainBackend::startGateway(GatewayTransport* transport) {
  gateway_ = std::make_unique<Gateway>(transport);
  QObject::connect(gateway_.get(), &Gateway::statusChanged, this, [this](const QJsonObject& st) {
    setGatewayJson(toJson(st));
  });
  QObject::connect(gateway_.get(), &Gateway::answerProgress, this,
                   [this](const QString& id, const QString& text) { onAnswerProgress(id, text); });
  QObject::connect(gateway_.get(), &Gateway::answerEnded, this,
                   [this](const QString& id, const QString& st, const QString& text, const QString& model,
                          const QString& error) { onAnswerEnded(id, st, text, model, error); });
  gateway_->start();
}

LogosShutdown LocobrainBackend::aboutToUnload() {
  if (gateway_ && gateway_->busy()) {
    std::cerr << "[locobrain] closing: stopping the answer being written" << std::endl;
    gateway_->stop();
  }
  return LogosShutdown::Synchronous;
}

QString LocobrainBackend::hello() {
  return toJson(QJsonObject{
      {QStringLiteral("ok"), true},
      {QStringLiteral("version"), appVersion()},
      {QStringLiteral("ready"), ready()},
      {QStringLiteral("status"), status()},
      {QStringLiteral("schema"), locobrain_core::schema_version()},
      {QStringLiteral("dataPath"), dataPath()},
  });
}

void LocobrainBackend::refreshProjects() {
  QJsonArray arr;
  if (store_) {
    for (const auto& p : store_->list_projects()) arr.append(projectJson(p));
  }
  setProjectsJson(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
}

QString LocobrainBackend::createProject(QString name) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto p = store_->create_project(s(name));
    refreshProjects();
    std::cerr << "[locobrain] project created " << p.id << std::endl;
    return ok({{QStringLiteral("project"), projectJson(p)}});
  });
}

QString LocobrainBackend::renameProject(QString id, QString name) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    store_->rename_project(s(id), s(name));
    refreshProjects();
    return ok({{QStringLiteral("project"), projectJson(*store_->get_project(s(id)))}});
  });
}

QString LocobrainBackend::setProjectInstructions(QString id, QString instructions) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    store_->set_project_instructions(s(id), s(instructions));
    refreshProjects();
    return ok({{QStringLiteral("project"), projectJson(*store_->get_project(s(id)))}});
  });
}

QString LocobrainBackend::setProjectModel(QString id, QString model) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    std::optional<std::string> m;
    if (!model.trimmed().isEmpty()) m = s(model.trimmed());
    store_->set_project_model(s(id), m);
    refreshProjects();
    return ok({{QStringLiteral("project"), projectJson(*store_->get_project(s(id)))}});
  });
}

QString LocobrainBackend::deleteProject(QString id) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (gateway_ && gateway_->busy()) {
      const auto c = store_->get_conversation(s(streamConversationId_));
      if (c && c->project_id == s(id)) gateway_->stop();
    }
    store_->delete_project(s(id));
    refreshProjects();
    std::cerr << "[locobrain] project deleted " << s(id) << std::endl;
    return ok();
  });
}

QString LocobrainBackend::listConversations(QString projectId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    QJsonArray arr;
    for (const auto& c : store_->list_conversations(s(projectId))) arr.append(conversationJson(c));
    return ok({{QStringLiteral("conversations"), arr}});
  });
}

// ── Chats (1.4) ──────────────────────────────────────────────────────────────

QString LocobrainBackend::createConversation(QString projectId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (!store_->get_project(s(projectId))) throw locobrain_core::StoreError("project not found");
    const auto c = store_->create_conversation(s(projectId));
    refreshProjects();  // chat counts
    std::cerr << "[locobrain] chat created " << c.id << std::endl;
    return ok({{QStringLiteral("conversation"), conversationJson(c)}});
  });
}

QString LocobrainBackend::renameConversation(QString id, QString title) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    store_->rename_conversation(s(id), s(title));
    return ok({{QStringLiteral("conversation"), conversationJson(*store_->get_conversation(s(id)))}});
  });
}

QString LocobrainBackend::deleteConversation(QString id) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (gateway_ && gateway_->busy() && streamConversationId_ == id) gateway_->stop();
    store_->delete_conversation(s(id));
    refreshProjects();
    std::cerr << "[locobrain] chat deleted " << s(id) << std::endl;
    return ok();
  });
}

QString LocobrainBackend::listMessages(QString conversationId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto c = store_->get_conversation(s(conversationId));
    if (!c) throw locobrain_core::StoreError("chat not found");
    QJsonArray arr;
    for (const auto& m : store_->list_messages(c->id)) arr.append(messageJson(m));
    return ok({{QStringLiteral("conversation"), conversationJson(*c)}, {QStringLiteral("messages"), arr}});
  });
}

QString LocobrainBackend::startTurn(QString conversationId, QString text, QString model) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (gateway_ && gateway_->busy()) throw locobrain_core::StoreError("Wait for the current answer to finish");
    const auto t = locobrain_core::start_turn(*store_, s(conversationId), s(text), s(model));
    refreshProjects();  // activity order
    std::cerr << "[locobrain] turn started in chat " << s(conversationId) << ": " << t.prompt.size()
              << " message(s) to the model" << std::endl;
    beginAnswer(q(t.assistant.id), conversationId, model, promptJson(t));
    auto o = turnJson(t);
    o.insert(QStringLiteral("conversation"), conversationJson(*store_->get_conversation(s(conversationId))));
    return ok(o);
  });
}

QString LocobrainBackend::retryTurn(QString assistantMessageId, QString model) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (gateway_ && gateway_->busy()) throw locobrain_core::StoreError("Wait for the current answer to finish");
    const auto t = locobrain_core::retry_turn(*store_, s(assistantMessageId), s(model));
    refreshProjects();
    std::cerr << "[locobrain] turn retried in chat " << t.assistant.conversation_id << std::endl;
    beginAnswer(q(t.assistant.id), q(t.assistant.conversation_id), model, promptJson(t));
    auto o = turnJson(t);
    o.insert(QStringLiteral("conversation"), conversationJson(*store_->get_conversation(t.assistant.conversation_id)));
    return ok(o);
  });
}

QString LocobrainBackend::stopAnswer() {
  if (gateway_ && gateway_->busy()) gateway_->stop();
  return ok();
}

QString LocobrainBackend::checkGateway() {
  if (gateway_) gateway_->check(true);
  return ok();
}

// ── Answers ──────────────────────────────────────────────────────────────────

void LocobrainBackend::beginAnswer(const QString& messageId, const QString& conversationId, const QString& model,
                                   const QJsonArray& prompt) {
  streamMessageId_ = messageId;
  streamConversationId_ = conversationId;
  streamModel_ = model;
  lastSaveAt_ = QDateTime::currentMSecsSinceEpoch();
  publishStream(QStringLiteral("streaming"), QString(), model, QString());
  if (!gateway_ || !gateway_->startAnswer(messageId, model, prompt))
    onAnswerEnded(messageId, QStringLiteral("error"), QString(), model,
                  QStringLiteral("Another answer is still being written"));
}

void LocobrainBackend::publishStream(const QString& status, const QString& text, const QString& model,
                                     const QString& error) {
  setStreamJson(toJson(QJsonObject{
      {QStringLiteral("messageId"), streamMessageId_},
      {QStringLiteral("conversationId"), streamConversationId_},
      {QStringLiteral("content"), text},
      {QStringLiteral("model"), model},
      {QStringLiteral("status"), status},
      {QStringLiteral("error"), error},
  }));
}

void LocobrainBackend::onAnswerProgress(const QString& messageId, const QString& text) {
  if (messageId != streamMessageId_) return;
  publishStream(QStringLiteral("streaming"), text, streamModel_, QString());
  // Saved every 1.5 s while it streams: a crash loses at most that.
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (store_ && now - lastSaveAt_ > 1500) {
    lastSaveAt_ = now;
    try {
      store_->update_message(s(messageId), s(text), "streaming");
    } catch (const std::exception& e) {
      std::cerr << "[locobrain] couldn't save an answer in progress: " << e.what() << std::endl;
    }
  }
}

void LocobrainBackend::onAnswerEnded(const QString& messageId, const QString& state, const QString& text,
                                     const QString& model, const QString& error) {
  const QString status = state == QLatin1String("done")        ? QStringLiteral("complete")
                         : state == QLatin1String("cancelled") ? QStringLiteral("stopped")
                                                               : QStringLiteral("error");
  const QString err = status == QLatin1String("error") ? (error.isEmpty() ? QStringLiteral("The model couldn't answer") : error)
                                                       : QString();
  if (store_) {
    try {
      std::optional<std::string> e;
      if (!err.isEmpty()) e = s(err);
      std::optional<std::string> mod;
      if (!model.trimmed().isEmpty()) mod = s(model.trimmed());
      store_->update_message(s(messageId), s(text), s(status), e, mod);
      refreshProjects();
    } catch (const std::exception& ex) {
      // The chat may have been deleted while it was being answered.
      std::cerr << "[locobrain] couldn't save the answer: " << ex.what() << std::endl;
    }
  }
  std::cerr << "[locobrain] answer " << s(messageId) << " " << s(status) << ", " << text.size() << " chars" << std::endl;
  if (messageId == streamMessageId_) publishStream(status, text, model, err);
}

QString LocobrainBackend::chooseDefaultModel(QString model) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const QString m = model.trimmed();
    if (m.size() > 200) throw locobrain_core::StoreError("Model name is too long");
    store_->set_setting(kDefaultModelKey, s(m));
    setDefaultModel(m);
    std::cerr << "[locobrain] default model " << (m.isEmpty() ? std::string("cleared") : "set") << std::endl;
    return ok({{QStringLiteral("defaultModel"), m}});
  });
}

QString LocobrainBackend::chooseTheme(QString theme) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (!validTheme(theme)) throw locobrain_core::StoreError("Unknown theme");
    store_->set_setting(kThemeKey, s(theme));
    setTheme(theme);
    std::cerr << "[locobrain] theme " << s(theme) << std::endl;
    return ok({{QStringLiteral("theme"), theme}});
  });
}

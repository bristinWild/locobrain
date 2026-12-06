#include "locobrain_backend.h"

#include <chrono>
#include <exception>
#include <optional>
#include <iostream>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>

#include "data_location.h"
#include "gateway.h"
#include "logos_gateway_transport.h"
#include "locobrain_core/importer.h"
#include "locobrain_core/info.h"
#include "locobrain_core/memory.h"
#include "locobrain_core/ollama.h"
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

QJsonArray citationsJson(const std::string& text) {
  if (text.empty()) return {};
  return QJsonDocument::fromJson(QByteArray::fromStdString(text)).array();
}

QJsonObject sourceJson(const locobrain_core::Source& src, bool withBody = false) {
  QJsonObject o{
      {QStringLiteral("id"), q(src.id)},
      {QStringLiteral("projectId"), q(src.project_id)},
      {QStringLiteral("kind"), q(src.kind)},
      {QStringLiteral("title"), q(src.title)},
      {QStringLiteral("path"), src.kind == "folder" ? q(src.path_or_ref) : QString()},
      {QStringLiteral("bytes"), static_cast<double>(src.bytes)},
      {QStringLiteral("status"), q(src.status)},
      {QStringLiteral("error"), src.error ? QJsonValue(q(*src.error)) : QJsonValue()},
      {QStringLiteral("files"), src.file_count},
      {QStringLiteral("passages"), src.passage_count},
      {QStringLiteral("createdAt"), static_cast<double>(src.created_at)},
      {QStringLiteral("updatedAt"), static_cast<double>(src.updated_at)},
  };
  if (withBody && src.kind == "note") o.insert(QStringLiteral("body"), q(src.body));
  return o;
}

QJsonObject hitJson(const locobrain_core::SearchHit& h, int maxText) {
  QString text = q(h.text);
  if (text.size() > maxText) text = text.left(maxText) + QStringLiteral("…");
  return QJsonObject{
      {QStringLiteral("label"), q(locobrain_core::passage_label(h))},
      {QStringLiteral("title"), q(h.root_title)},
      {QStringLiteral("kind"), q(h.kind)},
      {QStringLiteral("path"), q(h.path)},
      {QStringLiteral("heading"), q(h.heading)},
      {QStringLiteral("lineStart"), h.line_start},
      {QStringLiteral("lineEnd"), h.line_end},
      {QStringLiteral("text"), text},
      {QStringLiteral("sourceId"), q(h.source_id)},
      {QStringLiteral("rootId"), q(h.root_id)},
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
      {QStringLiteral("citations"), citationsJson(m.citations)},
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
  cancelSearch();
  stopImport();
  stopEmbedder();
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
    const int imports = locobrain_core::recover_imports(*store_);
    const auto projects = store_->list_projects().size();
    std::cerr << "[locobrain] database open: schema " << locobrain_core::schema_version() << ", " << projects
              << " project(s)";
    if (recovered) std::cerr << ", " << recovered << " interrupted answer(s) marked stopped";
    if (imports) std::cerr << ", " << imports << " interrupted import(s) marked to refresh";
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
  startEmbedder();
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
  startEmbedder();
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
  if (importRunning_) std::cerr << "[locobrain] closing: cancelling the import" << std::endl;
  stopImport();
  stopEmbedder();
  cancelSearch();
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
    for (const auto& p : store_->list_projects()) {
      auto o = projectJson(p);
      o.insert(QStringLiteral("sourceCount"), static_cast<int>(locobrain_core::list_sources(*store_, p.id).size()));
      o.insert(QStringLiteral("passageCount"), static_cast<double>(locobrain_core::passage_count(*store_, p.id)));
      arr.append(o);
    }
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
    if (importBusyFor(id, QString()))
      throw locobrain_core::StoreError("A folder is being imported into this project. Cancel it first.");
    if (answerBusy()) {
      const auto c = store_->get_conversation(s(streamConversationId_));
      if (c && c->project_id == s(id)) {
        cancelSearch();
        if (gateway_ && gateway_->busy()) gateway_->stop();
      }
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
    if (answerBusy() && streamConversationId_ == id) {
      cancelSearch();
      if (gateway_ && gateway_->busy()) gateway_->stop();
    }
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
    if (answerBusy()) throw locobrain_core::StoreError("Wait for the current answer to finish");
    // What to search memory by (a follow-up borrows the question before it).
    const std::string queryText = locobrain_core::memory_query(*store_, s(conversationId), s(text));
    auto t = locobrain_core::begin_turn(*store_, s(conversationId), s(text), s(model));
    refreshProjects();  // activity order
    auto o = turnJson(t);
    o.insert(QStringLiteral("conversation"), conversationJson(*store_->get_conversation(s(conversationId))));
    launchTurn(std::move(t), model, queryText, false);
    return ok(o);
  });
}

QString LocobrainBackend::retryTurn(QString assistantMessageId, QString model) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (answerBusy()) throw locobrain_core::StoreError("Wait for the current answer to finish");
    auto t = locobrain_core::begin_retry(*store_, s(assistantMessageId), s(model));
    refreshProjects();
    auto o = turnJson(t);
    o.insert(QStringLiteral("conversation"), conversationJson(*store_->get_conversation(t.assistant.conversation_id)));
    const std::string queryText = t.user.content;
    launchTurn(std::move(t), model, queryText, true);
    return ok(o);
  });
}

QString LocobrainBackend::stopAnswer() {
  if (pendingTurn_) cancelSearch();
  else if (gateway_ && gateway_->busy()) gateway_->stop();
  return ok();
}

bool LocobrainBackend::answerBusy() const { return pendingTurn_.has_value() || (gateway_ && gateway_->busy()); }

void LocobrainBackend::launchTurn(locobrain_core::Turn t, const QString& model, const std::string& queryText,
                                  bool retry) {
  streamMessageId_ = q(t.assistant.id);
  streamConversationId_ = q(t.assistant.conversation_id);
  streamModel_ = model;
  streamCitations_ = QJsonArray();
  streamStage_.clear();
  const std::string embedModel = embeddingModel();
  const auto conv = store_->get_conversation(t.assistant.conversation_id);
  const bool meaning = conv && !embedModel.empty() && locobrain_core::worth_meaning_search(queryText) &&
                       locobrain_core::has_embeddings(*store_, conv->project_id, embedModel);
  if (!meaning) {
    finishTurn(std::move(t), model, std::nullopt, retry);
    return;
  }
  // Searching: embed the question off this thread. Ollama may first have to
  // load the embedding model again (it can unload it to make room for the
  // chat model), which takes a few seconds.
  if (queryThread_.joinable()) queryThread_.join();
  queryCancel_ = false;
  const std::string id = t.assistant.id;
  pendingTurn_ = std::move(t);
  pendingModel_ = model;
  pendingRetry_ = retry;
  streamStage_ = QStringLiteral("searching");
  publishStream(QStringLiteral("streaming"), QString(), model, QString());
  queryThread_ = std::thread([this, embedModel, queryText, id] {
    std::string error;
    const auto v = locobrain_core::Ollama().embed(embedModel, {locobrain_core::query_input(embedModel, queryText)},
                                                  &error, 30000, &queryCancel_);
    std::optional<locobrain_core::QueryVector> qv;
    if (v) qv = locobrain_core::QueryVector{embedModel, (*v)[0], locobrain_core::similarity_floor(embedModel)};
    else if (!queryCancel_) std::cerr << "[locobrain] question not embedded (" << error << "): keyword search only" << std::endl;
    QMetaObject::invokeMethod(
        this,
        [this, qv, id] {
          if (!pendingTurn_ || pendingTurn_->assistant.id != id) return;  // stopped meanwhile
          auto t = std::move(*pendingTurn_);
          pendingTurn_.reset();
          finishTurn(std::move(t), pendingModel_, qv, pendingRetry_);
        },
        Qt::QueuedConnection);
  });
}

void LocobrainBackend::finishTurn(locobrain_core::Turn t, const QString& model,
                                  const std::optional<locobrain_core::QueryVector>& query, bool retry) {
  streamStage_.clear();
  try {
    locobrain_core::prepare_turn(*store_, t, 3000, query ? &*query : nullptr);
  } catch (const std::exception& e) {
    // The chat may have been deleted meanwhile.
    std::cerr << "[locobrain] turn not started: " << e.what() << std::endl;
    onAnswerEnded(q(t.assistant.id), QStringLiteral("error"), QString(), model,
                  QStringLiteral("Couldn't prepare the answer"));
    return;
  }
  streamCitations_ = citationsJson(t.assistant.citations);
  std::cerr << "[locobrain] turn " << (retry ? "retried" : "started") << " in chat " << t.assistant.conversation_id
            << ": " << t.prompt.size() << " message(s) to the model, " << t.passages << " memory passage(s)"
            << (query ? " (keywords + meaning)" : "") << std::endl;
  beginAnswer(q(t.assistant.id), q(t.assistant.conversation_id), model, promptJson(t));
}

void LocobrainBackend::cancelSearch() {
  queryCancel_ = true;
  if (queryThread_.joinable()) queryThread_.join();
  if (!pendingTurn_) return;
  const QString id = q(pendingTurn_->assistant.id);
  const QString model = pendingModel_;
  pendingTurn_.reset();
  streamStage_.clear();
  onAnswerEnded(id, QStringLiteral("cancelled"), QString(), model, QString());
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
      {QStringLiteral("stage"), streamStage_},
      {QStringLiteral("citations"), streamCitations_},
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

// ── Memory (2.1) ─────────────────────────────────────────────────────────────

bool LocobrainBackend::importBusyFor(const QString& projectId, const QString& sourceId) const {
  if (!importRunning_) return false;
  if (!projectId.isEmpty() && projectId == importProjectId_) return true;
  return !sourceId.isEmpty() && sourceId == importSourceId_;
}

QString LocobrainBackend::listSources(QString projectId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (!store_->get_project(s(projectId))) throw locobrain_core::StoreError("project not found");
    QJsonArray arr;
    for (const auto& src : locobrain_core::list_sources(*store_, s(projectId))) arr.append(sourceJson(src));
    return ok({{QStringLiteral("sources"), arr}});
  });
}

QString LocobrainBackend::getSource(QString id) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto src = locobrain_core::get_source(*store_, s(id));
    if (!src) throw locobrain_core::StoreError("source not found");
    return ok({{QStringLiteral("source"), sourceJson(*src, true)}});
  });
}

QString LocobrainBackend::addNote(QString projectId, QString title, QString body) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto src = locobrain_core::add_note(*store_, s(projectId), s(title), s(body));
    refreshProjects();
    std::cerr << "[locobrain] note added " << src.id << ": " << src.passage_count << " passage(s)" << std::endl;
    wakeEmbedder();
    return ok({{QStringLiteral("source"), sourceJson(src, true)}});
  });
}

QString LocobrainBackend::updateNote(QString id, QString title, QString body) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    locobrain_core::update_note(*store_, s(id), s(title), s(body));
    refreshProjects();
    wakeEmbedder();
    return ok({{QStringLiteral("source"), sourceJson(*locobrain_core::get_source(*store_, s(id)), true)}});
  });
}

QString LocobrainBackend::deleteSource(QString id) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto src = locobrain_core::get_source(*store_, s(id));
    if (!src) throw locobrain_core::StoreError("source not found");
    if (importBusyFor(src->kind == "folder" ? q(src->project_id) : QString(), id))
      throw locobrain_core::StoreError("This folder is being imported. Cancel the import first.");
    locobrain_core::delete_source(*store_, s(id));
    refreshProjects();
    std::cerr << "[locobrain] source deleted " << s(id) << std::endl;
    return ok();
  });
}

QString LocobrainBackend::importFolder(QString projectId, QString path) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto project = store_->get_project(s(projectId));
    if (!project) throw locobrain_core::StoreError("project not found");
    // Quick checks here so the dialog can say what's wrong; the import
    // repeats them (and more) on its thread.
    QString p = path.trimmed();
    if (p.startsWith(QLatin1String("file://"))) p = p.mid(7);
    if (p == QLatin1String("~") || p.startsWith(QLatin1String("~/"))) p = QDir::homePath() + p.mid(1);
    if (p.isEmpty()) throw locobrain_core::StoreError("Choose a folder to import");
    const QFileInfo fi(p);
    if (!fi.isAbsolute()) throw locobrain_core::StoreError("Use the folder's full path");
    if (!fi.exists()) throw locobrain_core::StoreError("Folder not found");
    if (!fi.isDir()) throw locobrain_core::StoreError("That's a file, not a folder");
    return startImport(projectId, p, QString());
  });
}

QString LocobrainBackend::refreshSource(QString id) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto src = locobrain_core::get_source(*store_, s(id));
    if (!src || src->kind != "folder") throw locobrain_core::StoreError("Only imported folders can be refreshed");
    return startImport(q(src->project_id), q(src->path_or_ref), id);
  });
}

QString LocobrainBackend::cancelImport() {
  if (importRunning_) importCancel_ = true;
  return ok();
}

void LocobrainBackend::waitForImport() {
  if (importThread_.joinable()) importThread_.join();
}

void LocobrainBackend::stopImport() {
  importCancel_ = true;
  if (importThread_.joinable()) importThread_.join();
}

void LocobrainBackend::publishImport(const QJsonObject& o) { setImportJson(toJson(o)); }

QString LocobrainBackend::startImport(const QString& projectId, const QString& path, const QString& refreshId) {
  if (importRunning_) throw locobrain_core::StoreError("An import is already running. Wait for it or cancel it.");
  if (importThread_.joinable()) importThread_.join();  // the last one, already finished
  if (dataPath_.isEmpty()) throw locobrain_core::StoreError("Storage isn't ready yet");

  importCancel_ = false;
  importRunning_ = true;
  importProjectId_ = projectId;
  importSourceId_ = refreshId;
  const QString title = QFileInfo(path).fileName();
  QJsonObject base{
      {QStringLiteral("projectId"), projectId},
      {QStringLiteral("sourceId"), refreshId},
      {QStringLiteral("title"), title},
      {QStringLiteral("state"), QStringLiteral("scanning")},
      {QStringLiteral("filesTotal"), 0},
      {QStringLiteral("filesDone"), 0},
      {QStringLiteral("error"), QString()},
  };
  publishImport(base);
  std::cerr << "[locobrain] import started in project " << s(projectId) << (refreshId.isEmpty() ? "" : " (refresh)")
            << std::endl;

  const std::string db = s(dataPath_), project = s(projectId), folder = s(path), refresh = s(refreshId);
  importThread_ = std::thread([this, db, project, folder, refresh, base]() {
    QJsonObject result = base;
    try {
      locobrain_core::Store worker(db);  // this thread's own connection
      auto progress = [this, base](const locobrain_core::ImportProgress& pr) {
        QJsonObject o = base;
        o.insert(QStringLiteral("state"), q(pr.stage));
        o.insert(QStringLiteral("filesTotal"), static_cast<double>(pr.files_total));
        o.insert(QStringLiteral("filesDone"), static_cast<double>(pr.files_done));
        QMetaObject::invokeMethod(this, [this, o] { if (importRunning_) publishImport(o); }, Qt::QueuedConnection);
      };
      const auto report = refresh.empty()
                              ? locobrain_core::import_folder(worker, project, folder, {}, progress, &importCancel_)
                              : locobrain_core::refresh_folder(worker, refresh, {}, progress, &importCancel_);
      result.insert(QStringLiteral("sourceId"), q(report.source_id));
      result.insert(QStringLiteral("state"), report.cancelled ? QStringLiteral("cancelled") : QStringLiteral("done"));
      result.insert(QStringLiteral("added"), static_cast<double>(report.added));
      result.insert(QStringLiteral("updated"), static_cast<double>(report.updated));
      result.insert(QStringLiteral("unchanged"), static_cast<double>(report.unchanged));
      result.insert(QStringLiteral("removed"), static_cast<double>(report.removed));
      result.insert(QStringLiteral("skipped"),
                    static_cast<double>(report.skipped_not_text + report.skipped_too_large +
                                        report.skipped_over_limit + report.skipped_unreadable));
      result.insert(QStringLiteral("passages"), static_cast<double>(report.passages));
      result.insert(QStringLiteral("truncated"), report.truncated);
      const size_t files = report.added + report.updated + report.unchanged;
      result.insert(QStringLiteral("filesTotal"), static_cast<double>(files));
      result.insert(QStringLiteral("filesDone"), static_cast<double>(files));
      std::cerr << "[locobrain] import " << (report.cancelled ? "cancelled" : "done") << " (" << report.source_id
                << "): " << report.added << " added, " << report.updated << " updated, " << report.unchanged
                << " unchanged, " << report.removed << " removed, "
                << (report.skipped_not_text + report.skipped_too_large + report.skipped_over_limit +
                    report.skipped_unreadable)
                << " skipped, " << report.passages << " passage(s)" << std::endl;
    } catch (const locobrain_core::StoreError& e) {
      result.insert(QStringLiteral("state"), QStringLiteral("error"));
      result.insert(QStringLiteral("error"), QString::fromUtf8(e.what()));
      std::cerr << "[locobrain] import refused" << std::endl;  // the reason may name the folder
    } catch (const std::exception& e) {
      result.insert(QStringLiteral("state"), QStringLiteral("error"));
      result.insert(QStringLiteral("error"), QStringLiteral("The import failed"));
      std::cerr << "[locobrain] import failed: " << e.what() << std::endl;
    }
    QMetaObject::invokeMethod(
        this,
        [this, result] {
          importRunning_ = false;
          importSourceId_.clear();
          publishImport(result);
          refreshProjects();
          wakeEmbedder();
        },
        Qt::QueuedConnection);
  });
  return ok({{QStringLiteral("sourceId"), refreshId}});
}

QString LocobrainBackend::browseFolder(QString path) {
  QString p = path.trimmed();
  if (p.startsWith(QLatin1String("file://"))) p = p.mid(7);
  if (p.isEmpty() || p == QLatin1String("~")) p = QDir::homePath();
  else if (p.startsWith(QLatin1String("~/"))) p = QDir::homePath() + p.mid(1);
  const QFileInfo fi(p);
  if (!fi.isAbsolute() || !fi.exists() || !fi.isDir()) return fail(QStringLiteral("Folder not found"));
  const QString canonical = fi.canonicalFilePath();
  QDir dir(canonical);
  // Hidden folders and symlinks are left out (the import skips them too).
  const auto entries = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks,
                                         QDir::Name | QDir::IgnoreCase);
  QJsonArray folders;
  constexpr int kMax = 1000;
  for (const auto& e : entries) {
    if (folders.size() >= kMax) break;
    folders.append(QJsonObject{{QStringLiteral("name"), e.fileName()}, {QStringLiteral("path"), e.absoluteFilePath()}});
  }
  QString parent;
  QDir up(canonical);
  if (up.cdUp() && up.absolutePath() != canonical) parent = up.absolutePath();
  return ok({
      {QStringLiteral("path"), canonical},
      {QStringLiteral("parent"), parent},
      {QStringLiteral("home"), QDir::homePath()},
      {QStringLiteral("folders"), folders},
      {QStringLiteral("truncated"), entries.size() > kMax},
  });
}

QString LocobrainBackend::searchMemory(QString projectId, QString query) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (!store_->get_project(s(projectId))) throw locobrain_core::StoreError("project not found");
    const auto qv = queryVector(s(projectId), s(query), 15000);
    const auto hits = locobrain_core::search_hybrid(*store_, s(projectId), s(query), qv ? &*qv : nullptr, 12);
    QJsonArray arr;
    for (const auto& h : hits) arr.append(hitJson(h, 600));
    return ok({{QStringLiteral("results"), arr}});
  });
}

// ── Meaning search (2.2) ─────────────────────────────────────────────────────

void LocobrainBackend::publishEmbed(const QJsonObject& o) { setEmbedJson(toJson(o)); }

std::string LocobrainBackend::embeddingModel() {
  std::lock_guard<std::mutex> lock(embedMx_);
  return embedModel_;
}

void LocobrainBackend::startEmbedder() {
  if (dataPath_.isEmpty() || embedThread_.joinable()) return;
  embedStop_ = false;
  publishEmbed({{QStringLiteral("state"), QStringLiteral("checking")},
                {QStringLiteral("model"), QString()},
                {QStringLiteral("address"), q(locobrain_core::ollama_address())}});
  const std::string db = s(dataPath_);
  embedThread_ = std::thread([this, db] { embedLoop(db); });
}

void LocobrainBackend::stopEmbedder() {
  {
    std::lock_guard<std::mutex> lock(embedMx_);
    embedStop_ = true;
    embedWake_ = true;
  }
  embedCv_.notify_all();
  if (embedThread_.joinable()) embedThread_.join();
}

void LocobrainBackend::wakeEmbedder() {
  {
    std::lock_guard<std::mutex> lock(embedMx_);
    embedWake_ = true;
  }
  embedCv_.notify_all();
}

QString LocobrainBackend::checkEmbeddings() {
  wakeEmbedder();
  return ok();
}

void LocobrainBackend::embedLoop(const std::string& dbPath) {
  using namespace std::chrono_literals;
  const locobrain_core::Ollama ollama;
  const QString address = q(ollama.address());
  std::unique_ptr<locobrain_core::Store> store;
  try {
    store = std::make_unique<locobrain_core::Store>(dbPath);  // this thread's own connection
  } catch (const std::exception& e) {
    std::cerr << "[locobrain] meaning search off: " << e.what() << std::endl;
    return;
  }
  std::string lastState;
  auto publish = [&](const QString& state, const std::string& model, const locobrain_core::EmbeddingProgress& p,
                     const std::string& error) {
    QJsonObject o{
        {QStringLiteral("state"), state},
        {QStringLiteral("model"), q(model)},
        {QStringLiteral("done"), static_cast<double>(p.done)},
        {QStringLiteral("total"), static_cast<double>(p.total)},
        {QStringLiteral("address"), address},
        {QStringLiteral("error"), q(error)},
    };
    QMetaObject::invokeMethod(this, [this, o] { publishEmbed(o); }, Qt::QueuedConnection);
    // Logs: state changes only, counts and model names, never text.
    const std::string key = s(state) + "|" + model + "|" + error;
    if (key != lastState) {
      lastState = key;
      if (state == QLatin1String("offline"))
        std::cerr << "[locobrain] meaning search off: Ollama not reachable at " << ollama.address() << " (" << error << ")" << std::endl;
      else if (state == QLatin1String("noModel"))
        std::cerr << "[locobrain] meaning search off: no embedding model in Ollama" << std::endl;
      else if (state == QLatin1String("indexing"))
        std::cerr << "[locobrain] meaning search: indexing with " << model << ", " << p.done << " of " << p.total << " passage(s) done" << std::endl;
      else if (state == QLatin1String("ready"))
        std::cerr << "[locobrain] meaning search on: " << model << ", " << p.done << " passage(s)" << std::endl;
      else if (state == QLatin1String("error"))
        std::cerr << "[locobrain] meaning search: embedding failed (" << error << ")" << std::endl;
    }
  };
  auto setModel = [&](const std::string& m) {
    std::lock_guard<std::mutex> lock(embedMx_);
    embedModel_ = m;
  };
  // Waits until woken (new passages, Check again) or the time passes.
  auto rest = [&](std::chrono::seconds d) {
    std::unique_lock<std::mutex> lock(embedMx_);
    embedCv_.wait_for(lock, d, [&] { return embedWake_ || embedStop_.load(); });
    embedWake_ = false;
  };

  while (!embedStop_) {
    std::string error;
    const auto installed = ollama.models(&error, 3000, &embedStop_);
    if (embedStop_) break;
    if (!installed) {
      setModel("");
      publish(QStringLiteral("offline"), "", {}, error);
      rest(30s);
      continue;
    }
    const auto model = locobrain_core::pick_embedding_model(*installed);
    if (!model) {
      setModel("");
      publish(QStringLiteral("noModel"), "", {}, "");
      rest(30s);
      continue;
    }
    setModel(*model);
    bool failed = false;
    try {
      while (!embedStop_) {
        const auto batch = locobrain_core::passages_to_embed(*store, *model, 16);
        const auto progress = locobrain_core::embedding_progress(*store, *model);
        if (batch.empty()) {
          publish(QStringLiteral("ready"), *model, progress, "");
          break;
        }
        publish(QStringLiteral("indexing"), *model, progress, "");
        std::vector<std::string> inputs;
        for (const auto& p : batch) inputs.push_back(locobrain_core::passage_input(*model, p.heading, p.text));
        const auto vectors = ollama.embed(*model, inputs, &error, 120000, &embedStop_);
        if (embedStop_) break;
        if (!vectors) {
          publish(QStringLiteral("error"), *model, progress, error);
          failed = true;
          break;
        }
        locobrain_core::Transaction tx(store->db());
        for (size_t k = 0; k < batch.size(); ++k)
          locobrain_core::store_embedding(*store, batch[k].id, *model, (*vectors)[k]);
        tx.commit();
      }
    } catch (const std::exception& e) {
      publish(QStringLiteral("error"), *model, {}, "couldn't save embeddings");
      std::cerr << "[locobrain] meaning search: database error: " << e.what() << std::endl;
      failed = true;
    }
    if (embedStop_) break;
    rest(failed ? 30s : 120s);
  }
}

std::optional<locobrain_core::QueryVector> LocobrainBackend::queryVector(const std::string& projectId,
                                                                          const std::string& text, int timeoutMs) {
  const std::string model = embeddingModel();
  if (model.empty() || !store_ || !locobrain_core::worth_meaning_search(text)) return std::nullopt;
  if (!locobrain_core::has_embeddings(*store_, projectId, model)) return std::nullopt;
  std::string error;
  // On this thread (the memory search box): on failure, keywords only.
  const auto v = locobrain_core::Ollama().embed(model, {locobrain_core::query_input(model, text)}, &error, timeoutMs);
  if (!v) {
    std::cerr << "[locobrain] question not embedded (" << error << "): keyword search only" << std::endl;
    return std::nullopt;
  }
  return locobrain_core::QueryVector{model, std::move((*v)[0]), locobrain_core::similarity_floor(model)};
}

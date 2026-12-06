#include "locobrain_backend.h"

#include <exception>
#include <optional>
#include <iostream>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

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
  QJsonArray prompt;
  for (const auto& m : t.prompt)
    prompt.append(QJsonObject{{QStringLiteral("role"), q(m.role)}, {QStringLiteral("content"), q(m.content)}});
  return QJsonObject{
      {QStringLiteral("userMessage"), messageJson(t.user)},
      {QStringLiteral("assistantMessage"), messageJson(t.assistant)},
      {QStringLiteral("prompt"), prompt},
  };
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
  store_.reset();
  std::cerr << "[locobrain] backend stopped" << std::endl;
}

QString LocobrainBackend::dataDir() {
  // A UI plugin gets no data folder from the host (logos_ui_plugin_context.h:
  // no instancePersistencePath), so follow Forumer's rule:
  //  - Basecamp gives each instance its own data tree and exports it to child
  //    processes as LOGOS_USER_DIR: modules keep files in module_data/<name>.
  //  - Without it, AppDataLocation is keyed off the host process's name, so a
  //    standalone dev run (`nix run`) never shares data with an installed
  //    Basecamp.
  const QString userDir = qEnvironmentVariable("LOGOS_USER_DIR");
  if (!userDir.isEmpty()) return QDir(userDir).filePath(QStringLiteral("module_data/locobrain"));
  return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
      .filePath(QStringLiteral("module_data/locobrain"));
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
    const auto t = locobrain_core::start_turn(*store_, s(conversationId), s(text), s(model));
    refreshProjects();  // activity order
    std::cerr << "[locobrain] turn started in chat " << s(conversationId) << ": " << t.prompt.size()
              << " message(s) to the model" << std::endl;
    auto o = turnJson(t);
    o.insert(QStringLiteral("conversation"), conversationJson(*store_->get_conversation(s(conversationId))));
    return ok(o);
  });
}

QString LocobrainBackend::retryTurn(QString assistantMessageId, QString model) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto t = locobrain_core::retry_turn(*store_, s(assistantMessageId), s(model));
    refreshProjects();
    std::cerr << "[locobrain] turn retried in chat " << t.assistant.conversation_id << std::endl;
    auto o = turnJson(t);
    o.insert(QStringLiteral("conversation"), conversationJson(*store_->get_conversation(t.assistant.conversation_id)));
    return ok(o);
  });
}

QString LocobrainBackend::saveReply(QString messageId, QString content, QString status, QString model,
                                    QString error) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto m = store_->get_message(s(messageId));
    if (!m || m->role != "assistant") throw locobrain_core::StoreError("answer not found");
    std::optional<std::string> err;
    if (!error.isEmpty()) err = s(error);
    std::optional<std::string> mod;
    if (!model.trimmed().isEmpty()) mod = s(model.trimmed());
    store_->update_message(m->id, s(content), s(status), err, mod);
    if (status != QLatin1String("streaming"))
      std::cerr << "[locobrain] answer " << m->id << " " << s(status) << ", " << content.size() << " chars"
                << std::endl;
    return ok();
  });
}

// ── Settings (1.5) ───────────────────────────────────────────────────────────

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

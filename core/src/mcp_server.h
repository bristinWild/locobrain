#pragma once

// The local door for agents (3.1): a Unix socket only this user can open,
// open only while LocoBrain is unlocked. The `locobrain-mcp` helper connects
// to it on behalf of an agent (the agent talks stdio to the helper).
//
// Protocol on the socket, one JSON object per line:
//   helper -> {"token": "lbk_...", "project": "forumer"}     the first line
//   server -> {"ok": true, ...} | {"ok": false, "error": "..."}   (then it closes)
//   then MCP JSON-RPC lines both ways (see mcp.h)
//
// Requests are answered on one worker thread with its own database
// connection, so a slow meaning search never holds up the window.

#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include <QByteArray>
#include <QHash>
#include <QLocalServer>
#include <QObject>

#include "mcp.h"

class QLocalSocket;

class McpServer : public QObject {
  Q_OBJECT
 public:
  using ModelFn = std::function<std::string()>;   // the embedding model in use ("" = none)
  explicit McpServer(QObject* parent = nullptr);
  ~McpServer() override;

  // Listens on socketPath and starts the worker. Returns "" or what went wrong.
  QString start(const QString& socketPath, const std::string& dbPath, const std::string& key, ModelFn model,
                McpEngine::EmbedFn embedOverride = nullptr);
  void stop();
  bool running() const { return running_; }
  QString socketPath() const { return path_; }

  // The folder for the socket: a private folder (0700, ours) under the temp folder.
  static QString defaultSocketPath();
  // The helper an agent starts. LOCOBRAIN_MCP_HELPER overrides (tests); otherwise LocoBrain writes a small
  // shell script called locobrain-mcp into `dir` (the packager only ships libraries, so nothing is bundled).
  // Returns the path, or "" if it couldn't be written.
  static QString helperPath(const QString& dir);

 signals:
  void activity();   // an agent did something (the access log changed)

 private:
  struct Task {
    quint64 client = 0;
    QByteArray line;
    bool first = false;
    bool close = false;
  };
  void onNewConnection();
  void onReadyRead(quint64 id);
  void drop(quint64 id);
  void deliver(quint64 id, const QByteArray& reply, bool close);
  void push(Task t);
  void work(std::string dbPath, std::string key, ModelFn model, McpEngine::EmbedFn embedOverride);

  QLocalServer server_;
  QString path_;
  bool running_ = false;
  quint64 next_ = 0;
  QHash<quint64, QLocalSocket*> sockets_;
  QHash<quint64, QByteArray> buffers_;
  QHash<quint64, bool> greeted_;
  std::thread worker_;
  std::mutex mx_;
  std::condition_variable cv_;
  std::deque<Task> queue_;
  bool stopping_ = false;
};

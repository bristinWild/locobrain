#include "mcp_server.h"

#include <unistd.h>

#include <chrono>
#include <iostream>

#include <QDir>
#include <QSaveFile>
#include <QFile>
#include <QFileInfo>
#include <QLocalSocket>
#include <QMetaObject>
#include <QTimer>

#include "locobrain_core/memory.h"
#include "locobrain_core/ollama.h"
#include "locobrain_core/store.h"

namespace {
constexpr int kMaxClients = 16;
constexpr int kMaxLine = 1 << 20;        // 1 MiB
constexpr int kHelloTimeoutMs = 10000;
constexpr int kEmbedTimeoutMs = 4000;
}  // namespace

McpServer::McpServer(QObject* parent) : QObject(parent) {
  server_.setSocketOptions(QLocalServer::UserAccessOption);
  connect(&server_, &QLocalServer::newConnection, this, &McpServer::onNewConnection);
}

McpServer::~McpServer() { stop(); }

QString McpServer::defaultSocketPath() {
  const QString name = QStringLiteral("locobrain-%1").arg(static_cast<unsigned>(::getuid()));
  QString dir = QDir::tempPath() + QLatin1Char('/') + name;
  // A Unix socket path must fit in 104 bytes (macOS).
  if (QString(dir + QStringLiteral("/mcp.sock")).toUtf8().size() > 100) dir = QStringLiteral("/tmp/") + name;
  return dir + QStringLiteral("/mcp.sock");
}

static const char kHelperScript[] = R"SH(#!/bin/sh
# locobrain-mcp: lets an MCP agent (Claude Code and others) use a LocoBrain project's memory.
# The agent starts this and speaks MCP on stdin/stdout; it is passed to LocoBrain over a Unix
# socket only you can open, after showing the connection's token. No network port is used.
#   locobrain-mcp --socket /path/mcp.sock [--project name]   (token in $LOCOBRAIN_TOKEN)
#   locobrain-mcp --socket /path/mcp.sock --token-file FILE   (a file only you can read)
# LocoBrain writes this file itself and rewrites it when it changes. Needs sh, sed, and one of:
# nc with -U (OpenBSD netcat: macOS, Debian, Ubuntu), socat, or python3.
usage() { echo "usage: locobrain-mcp --socket PATH [--token-file FILE | --token TOKEN] [--project NAME]  (or LOCOBRAIN_TOKEN=...)" >&2; }
sock=""; token="${LOCOBRAIN_TOKEN:-}"; tokenfile=""; project=""
while [ $# -gt 0 ]; do
  case "$1" in
    --socket) sock="$2"; shift 2 ;;
    --token) token="$2"; shift 2 ;;
    --token-file) tokenfile="$2"; shift 2 ;;
    --project) project="$2"; shift 2 ;;
    -h|--help) usage; exit 0 ;;
    *) echo "locobrain-mcp: unknown option $1" >&2; usage; exit 2 ;;
  esac
done
if [ -n "$tokenfile" ]; then
  if [ ! -f "$tokenfile" ] || [ ! -r "$tokenfile" ]; then echo "locobrain-mcp: can't read the token file $tokenfile" >&2; exit 2; fi
  case "$(ls -ln "$tokenfile" | cut -c5-10)" in
    ------) ;;
    *) echo "locobrain-mcp: the token file must be readable only by you (chmod 600 $tokenfile)" >&2; exit 2 ;;
  esac
  token=$(tr -d ' \t\r\n' < "$tokenfile")
fi
if [ -z "$sock" ] || [ -z "$token" ]; then usage; exit 2; fi
if [ ! -S "$sock" ]; then
  echo "locobrain-mcp: can't reach LocoBrain. Open Basecamp, unlock LocoBrain, and make sure the project is Connectable." >&2
  exit 1
fi
# How to reach a Unix socket: nc -U, else socat, else python3.
via=""
if command -v nc >/dev/null 2>&1 && nc -h 2>&1 | grep -q -- '-U'; then via=nc
elif command -v socat >/dev/null 2>&1; then via=socat
elif command -v python3 >/dev/null 2>&1; then via=python3
else
  echo "locobrain-mcp: this needs one of: nc with -U (OpenBSD netcat), socat, or python3." >&2
  exit 1
fi
connect() {
  case "$via" in
    nc) exec nc -U "$sock" ;;
    socat) exec socat - "UNIX-CONNECT:$sock" ;;
    python3) exec python3 -c '
import os, socket, sys, threading
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1])
def up():
    while True:
        b = os.read(0, 65536)
        if not b: break
        s.sendall(b)
threading.Thread(target=up, daemon=True).start()
while True:
    b = s.recv(65536)
    if not b: break
    os.write(1, b)
' "$sock" ;;
  esac
}
esc() { printf '%s' "$1" | sed -e 's/\\/\\\\/g' -e 's/"/\\"/g'; }
hello="{\"token\":\"$(esc "$token")\",\"quiet\":true"
if [ -n "$project" ]; then hello="$hello,\"project\":\"$(esc "$project")\""; fi
hello="$hello}"
token=""
# The connection stays open after its input ends, so the agent's end of the pipe closing would
# leave this running. Feed it through a private fifo; when the agent closes stdin, give the
# last reply a moment to arrive, then stop.
dir=$(mktemp -d "${TMPDIR:-/tmp}/locobrain-mcp.XXXXXX") || exit 1
fifo="$dir/in"; mkfifo -m 600 "$fifo" || { rmdir "$dir"; exit 1; }
ncpid=""; watch=""; writer=""
cleanup() {
  for p in "$watch" "$writer" "$ncpid"; do [ -n "$p" ] && kill "$p" 2>/dev/null; done
  rm -f "$fifo"; rmdir "$dir" 2>/dev/null
}
trap cleanup EXIT
trap 'exit 0' INT TERM HUP PIPE
connect < "$fifo" &
ncpid=$!
# The agent's input, kept on fd 3 (a background job's stdin would be /dev/null).
exec 3<&0
( printf '%s\n' "$hello"; exec cat <&3 ) > "$fifo" &
writer=$!
exec 3<&-
# LocoBrain closed the connection (a wrong token, LocoBrain quit): stop too.
me=$$
( while kill -0 "$ncpid" 2>/dev/null; do sleep 0.2; done; kill "$me" 2>/dev/null ) >/dev/null 2>&1 &
watch=$!
wait "$writer"
# The agent closed its input: give the last reply a moment to arrive, then stop.
i=0
while kill -0 "$ncpid" 2>/dev/null && [ "$i" -lt 30 ]; do sleep 0.1; i=$((i + 1)); done
)SH";

QString McpServer::helperPath(const QString& dir) {
  const QByteArray over = qgetenv("LOCOBRAIN_MCP_HELPER");
  if (!over.isEmpty()) return QString::fromLocal8Bit(over);
  if (dir.isEmpty()) return {};
  const QString path = QDir(dir).filePath(QStringLiteral("locobrain-mcp"));
  const QByteArray want(kHelperScript);
  QFile cur(path);
  if (cur.open(QIODevice::ReadOnly) && cur.readAll() == want && (QFileInfo(path).permissions() & QFileDevice::ExeOwner))
    return path;
  cur.close();
  QSaveFile f(path);
  if (!f.open(QIODevice::WriteOnly)) return {};
  f.write(want);
  if (!f.commit()) return {};
  QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  return path;
}

QString McpServer::start(const QString& socketPath, const std::string& dbPath, const std::string& key, ModelFn model,
                         McpEngine::EmbedFn embedOverride) {
  if (running_) return {};
  const QFileInfo sock(socketPath);
  const QString dir = sock.absolutePath();
  QDir().mkpath(dir);
  QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  const QFileInfo di(dir);
  // The folder must be ours and a real folder, so nobody else can plant a socket there.
  if (di.isSymLink() || !di.isDir() || di.ownerId() != ::getuid())
    return QStringLiteral("The folder for the agent socket isn't private to you.");
  QLocalServer::removeServer(socketPath);
  if (!server_.listen(socketPath)) return server_.errorString();
  QFile::setPermissions(socketPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  path_ = socketPath;
  {
    std::lock_guard<std::mutex> lock(mx_);
    stopping_ = false;
    queue_.clear();
  }
  worker_ = std::thread([this, dbPath, key, model, embedOverride] { work(dbPath, key, model, embedOverride); });
  running_ = true;
  return {};
}

void McpServer::stop() {
  if (!running_) return;
  running_ = false;
  server_.close();   // removes the socket file
  for (auto it = sockets_.begin(); it != sockets_.end(); ++it) {
    it.value()->disconnect(this);
    it.value()->abort();
    it.value()->deleteLater();
  }
  sockets_.clear();
  buffers_.clear();
  greeted_.clear();
  {
    std::lock_guard<std::mutex> lock(mx_);
    stopping_ = true;
  }
  cv_.notify_all();
  if (worker_.joinable()) worker_.join();
  path_.clear();
}

void McpServer::onNewConnection() {
  while (QLocalSocket* sock = server_.nextPendingConnection()) {
    if (sockets_.size() >= kMaxClients) {
      sock->write("{\"ok\":false,\"error\":\"Too many agents are connected.\"}\n");
      sock->disconnectFromServer();
      sock->deleteLater();
      continue;
    }
    const quint64 id = ++next_;
    sockets_.insert(id, sock);
    greeted_.insert(id, false);
    connect(sock, &QLocalSocket::readyRead, this, [this, id] { onReadyRead(id); });
    connect(sock, &QLocalSocket::disconnected, this, [this, id] { drop(id); });
    QTimer::singleShot(kHelloTimeoutMs, this, [this, id] {
      if (sockets_.contains(id) && !greeted_.value(id)) drop(id);
    });
  }
}

void McpServer::onReadyRead(quint64 id) {
  QLocalSocket* sock = sockets_.value(id, nullptr);
  if (!sock) return;
  QByteArray& buf = buffers_[id];
  buf += sock->readAll();
  for (;;) {
    const int nl = buf.indexOf('\n');
    if (nl < 0) break;
    const QByteArray line = buf.left(nl).trimmed();
    buf.remove(0, nl + 1);
    if (line.isEmpty()) continue;
    Task t;
    t.client = id;
    t.line = line;
    t.first = !greeted_.value(id);
    greeted_[id] = true;
    push(std::move(t));
  }
  if (buf.size() > kMaxLine) drop(id);
}

void McpServer::drop(quint64 id) {
  if (QLocalSocket* sock = sockets_.take(id)) {
    sock->disconnect(this);
    sock->abort();
    sock->deleteLater();
  }
  buffers_.remove(id);
  greeted_.remove(id);
  Task t;
  t.client = id;
  t.close = true;
  push(std::move(t));
}

void McpServer::push(Task t) {
  {
    std::lock_guard<std::mutex> lock(mx_);
    queue_.push_back(std::move(t));
  }
  cv_.notify_one();
}

void McpServer::deliver(quint64 id, const QByteArray& reply, bool close) {
  QLocalSocket* sock = sockets_.value(id, nullptr);
  emit activity();
  if (!sock) return;
  if (!reply.isEmpty()) sock->write(reply);
  if (close) {
    sock->flush();
    sock->disconnectFromServer();
  }
}

void McpServer::work(std::string dbPath, std::string key, ModelFn model, McpEngine::EmbedFn embedOverride) {
  std::unique_ptr<locobrain_core::Store> store;
  std::unique_ptr<McpEngine> engine;
  std::map<quint64, McpSession> sessions;
  try {
    store = std::make_unique<locobrain_core::Store>(dbPath, locobrain_core::Store::Clock{}, key);
  } catch (const std::exception& e) {
    std::cerr << "[locobrain] agent door: couldn't open the database: " << e.what() << std::endl;
  }
  if (store) {
    locobrain_core::Store* st = store.get();
    McpEngine::EmbedFn embed = embedOverride ? embedOverride
                                             : McpEngine::EmbedFn([st, model](const std::string& projectId, const std::string& text)
                                                   -> std::optional<locobrain_core::QueryVector> {
      const std::string m = model ? model() : std::string();
      if (m.empty() || !locobrain_core::worth_meaning_search(text) || !locobrain_core::has_embeddings(*st, projectId, m)) return std::nullopt;
      std::string error;
      const auto v = locobrain_core::Ollama().embed(m, {locobrain_core::query_input(m, text)}, &error, kEmbedTimeoutMs);
      if (!v) return std::nullopt;
      return locobrain_core::QueryVector{m, (*v)[0], locobrain_core::similarity_floor(m)};
    });
    engine = std::make_unique<McpEngine>(*store, std::move(embed));
    engine->setDoor(path_.toStdString(), QDir(QFileInfo(QString::fromStdString(dbPath)).absolutePath())
                                             .filePath(QStringLiteral("locobrain-mcp")).toStdString());
  }
  for (;;) {
    Task t;
    {
      std::unique_lock<std::mutex> lock(mx_);
      cv_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
      if (stopping_) return;
      t = std::move(queue_.front());
      queue_.pop_front();
    }
    if (t.close) { sessions.erase(t.client); continue; }
    QByteArray reply;
    bool close = false;
    if (!engine) {
      reply = "{\"ok\":false,\"error\":\"LocoBrain couldn't open its memory.\"}\n";
      close = true;
    } else if (t.first) {
      McpSession session;
      reply = engine->connect(t.line, session);
      if (!session.active()) close = true; else sessions[t.client] = session;
    } else {
      auto it = sessions.find(t.client);
      if (it == sessions.end()) { close = true; }
      else {
        try {
          reply = engine->handle(t.line, it->second);
        } catch (const std::exception&) {
          reply = "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32603,\"message\":\"Internal error\"}}\n";
        }
        close = it->second.closeAfterReply;
      }
    }
    const quint64 client = t.client;
    QMetaObject::invokeMethod(this, [this, client, reply, close] { deliver(client, reply, close); }, Qt::QueuedConnection);
  }
}

#pragma once

// MCP (3.1): what an external agent can do with a Connectable project.
//
// McpEngine speaks MCP's JSON-RPC 2.0 for ONE connection: initialize,
// tools/list, tools/call, ping. Tools: recall, get_project_context,
// list_memories (read) and remember (write; the fact lands as a candidate
// for the user to review). Every call re-checks the connection (revoked,
// expired, project switched back to Private) and is written to the access
// log (3.2). It has no Qt event loop or socket: a line in, a line out, so it
// is tested without a transport.

#include <functional>
#include <optional>
#include <string>

#include <QByteArray>

#include "locobrain_core/memory.h"
#include "locobrain_core/store.h"

struct McpSession {
  std::string connectionId;
  std::string projectId;
  std::string label;
  bool initialized = false;
  bool closeAfterReply = false;   // the connection is no longer allowed
};

class McpEngine {
 public:
  // Embeds a question for meaning search; nullopt = keywords only.
  using EmbedFn = std::function<std::optional<locobrain_core::QueryVector>(const std::string& projectId,
                                                                          const std::string& text)>;
  McpEngine(locobrain_core::Store& store, EmbedFn embed) : store_(store), embed_(std::move(embed)) {}

  // The first line of a connection: {"token": "...", "project": "..."} (project optional: a name or
  // id that must match the token's). Returns {"ok": true, "project": name, "access": ...} or
  // {"ok": false, "error": "..."}; fills `session` when ok.
  QByteArray connect(const QByteArray& line, McpSession& session);

  // One JSON-RPC message. Returns the reply line ("" for a notification).
  QByteArray handle(const QByteArray& line, McpSession& session);

 private:
  locobrain_core::Store& store_;
  EmbedFn embed_;
};

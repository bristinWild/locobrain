#pragma once

// Agent access (3.1, 3.2): who may reach a Connectable project from outside
// the app, and the record of what they did.
//
// A connection is one agent's permission for ONE project: read-only or
// read-write, expiring, revocable. Its token is shown once when it is made;
// only a SHA-256 hash is kept. A Private project refuses every connection
// whatever its token (checked at each call, so switching a project back to
// Private shuts the door at once). Every call is written to the access log.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "locobrain_core/store.h"

namespace locobrain_core {

constexpr size_t kMaxConnectionLabel = 60;   // bytes
constexpr size_t kMaxLogDetail = 200;        // bytes of a query or fact kept in the log
constexpr int kKeepLogEntries = 5000;        // per project

struct Connection {
  std::string id;
  std::string project_id;
  std::string label;                         // "Claude Code", "my laptop"
  std::string access;                        // read | read_write
  std::optional<int64_t> expires_at;
  int64_t created_at = 0;
  std::optional<int64_t> last_used_at;
  std::optional<int64_t> revoked_at;
  bool can_write() const { return access == "read_write"; }
};

struct NewConnection {
  Connection connection;
  std::string token;                         // shown once, never stored
};

// Throws StoreError for an empty or too long label, an unknown access or a
// missing project. The project must be Connectable.
NewConnection create_connection(Store& store, const std::string& project_id, const std::string& label,
                                const std::string& access, std::optional<int64_t> expires_at);
std::vector<Connection> list_connections(Store& store, const std::string& project_id);  // newest first
std::optional<Connection> get_connection(Store& store, const std::string& id);
void revoke_connection(Store& store, const std::string& id);   // keeps the entry, ends access
void delete_connection(Store& store, const std::string& id);   // forgets it (its log stays)

struct Auth {
  bool ok = false;
  std::string reason;                        // when !ok: a sentence for the agent
  Connection connection;                     // when ok
};

// By token (at connect time) or by connection id (at each call).
Auth authenticate(Store& store, std::string_view token);
Auth recheck(Store& store, const std::string& connection_id);
void touch_connection(Store& store, const std::string& id);

// ── Read grants (0.4.0, #5) ──────────────────────────────────────────────────
// A connection may also READ other projects than its own: each grant names one
// project, has its own expiry and can be revoked. Writing (remember) stays in
// the home project. A granted project must be Connectable at every call, like
// the home project; the connection itself must still be valid too.

struct Grant {
  std::string connection_id;
  std::string project_id;
  std::optional<int64_t> expires_at;
  int64_t created_at = 0;
  std::optional<int64_t> revoked_at;
};

// Grants (or renews) read access. Throws StoreError: unknown connection or
// project, the connection's own project, a Private project.
void grant_read(Store& store, const std::string& connection_id, const std::string& project_id,
                std::optional<int64_t> expires_at);
void revoke_grant(Store& store, const std::string& connection_id, const std::string& project_id);
std::vector<Grant> list_grants(Store& store, const std::string& connection_id);         // newest first
std::vector<Grant> grants_on_project(Store& store, const std::string& project_id);      // newest first

struct ReadCheck {
  bool ok = false;
  bool home = false;          // the connection's own project
  std::string reason;         // when !ok: a sentence for the agent
};
// May this (already authenticated) connection read `project_id` now?
ReadCheck can_read(Store& store, const Connection& connection, const std::string& project_id);

// ── Access log ───────────────────────────────────────────────────────────────

struct AccessEntry {
  int64_t id = 0;
  std::string project_id;
  std::optional<std::string> connection_id;
  std::string label;
  std::string action;                        // connect | recall | get_project_context | list_memories | remember
  std::string detail;                        // the query or text (clipped), "" for none
  std::string outcome;                       // ok | denied | error
  int64_t at = 0;
};

void log_access(Store& store, const std::string& project_id, const std::optional<std::string>& connection_id,
                const std::string& label, const std::string& action, const std::string& detail,
                const std::string& outcome);
std::vector<AccessEntry> list_access(Store& store, const std::string& project_id, size_t limit = 200);  // newest first
void clear_access_log(Store& store, const std::string& project_id);

// ── Helpers (exposed for tests) ──────────────────────────────────────────────
std::string sha256_hex(std::string_view data);
std::string random_token();                  // "lbk_" + 48 hex characters from the system's random source

// ── Owner key (0.4.0) ────────────────────────────────────────────────────────
// One key that may manage everything through the agent door: create projects,
// make them Connectable, create and revoke connections, read the log. "lbo_"
// + 48 hex characters; like a token, only its hash is kept (setting
// "owner_key_hash"). Making a new one ends the old one.
std::string create_owner_key(Store& store);
bool has_owner_key(Store& store);
bool check_owner_key(Store& store, std::string_view key);
bool is_owner_key(std::string_view key);     // has the owner prefix (not checked)
std::string clip_utf8(std::string_view text, size_t max_bytes);   // never cuts inside a character

}  // namespace locobrain_core

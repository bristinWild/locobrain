#include "locobrain_core/access.h"

#include <array>
#include <cstdio>
#include <cstring>

#include "locobrain_core/text.h"

namespace locobrain_core {

namespace {

// ── SHA-256 (FIPS 180-4) ─────────────────────────────────────────────────────
constexpr std::array<uint32_t, 64> kK = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

void block(std::array<uint32_t, 8>& h, const unsigned char* p) {
  uint32_t w[64];
  for (int i = 0; i < 16; ++i)
    w[i] = (uint32_t(p[4 * i]) << 24) | (uint32_t(p[4 * i + 1]) << 16) | (uint32_t(p[4 * i + 2]) << 8) | p[4 * i + 3];
  for (int i = 16; i < 64; ++i) {
    const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
    const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
  for (int i = 0; i < 64; ++i) {
    const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
    const uint32_t ch = (e & f) ^ (~e & g);
    const uint32_t t1 = hh + S1 + ch + kK[i] + w[i];
    const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
    const uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
    const uint32_t t2 = S0 + mj;
    hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
  }
  h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

Connection read_connection(const Stmt& st) {
  Connection c;
  c.id = st.text(0);
  c.project_id = st.text(1);
  c.label = st.text(2);
  c.access = st.text(3);
  if (!st.is_null(4)) c.expires_at = st.integer(4);
  c.created_at = st.integer(5);
  if (!st.is_null(6)) c.last_used_at = st.integer(6);
  if (!st.is_null(7)) c.revoked_at = st.integer(7);
  return c;
}

constexpr const char* kConnColumns = "id, project_id, label, access, expires_at, created_at, last_used_at, revoked_at";

Auth judge(Store& store, const Connection& c) {
  Auth a;
  if (c.revoked_at) { a.reason = "This connection was revoked in LocoBrain."; return a; }
  if (c.expires_at && *c.expires_at <= store.now()) { a.reason = "This connection has expired. Make a new one in LocoBrain."; return a; }
  auto project = store.get_project(c.project_id);
  if (!project) { a.reason = "This project no longer exists."; return a; }
  if (project->privacy_mode != "connectable") { a.reason = "This project is Private in LocoBrain, so agents can't use it."; return a; }
  a.ok = true;
  a.connection = c;
  return a;
}

}  // namespace

std::string sha256_hex(std::string_view data) {
  std::array<uint32_t, 8> h = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  const auto* p = reinterpret_cast<const unsigned char*>(data.data());
  size_t n = data.size();
  size_t i = 0;
  for (; i + 64 <= n; i += 64) block(h, p + i);
  unsigned char tail[128] = {};
  const size_t rest = n - i;
  if (rest) std::memcpy(tail, p + i, rest);
  tail[rest] = 0x80;
  const size_t total = rest + 1 + 8 <= 64 ? 64 : 128;
  const uint64_t bits = uint64_t(n) * 8;
  for (int k = 0; k < 8; ++k) tail[total - 1 - k] = static_cast<unsigned char>(bits >> (8 * k));
  for (size_t off = 0; off < total; off += 64) block(h, tail + off);
  char out[65];
  for (int k = 0; k < 8; ++k) std::snprintf(out + 8 * k, 9, "%08x", h[k]);
  return std::string(out, 64);
}

std::string random_token() {
  unsigned char bytes[24];
  std::FILE* f = std::fopen("/dev/urandom", "rb");
  if (!f || std::fread(bytes, 1, sizeof bytes, f) != sizeof bytes) {
    if (f) std::fclose(f);
    throw StoreError("No secure random source is available");
  }
  std::fclose(f);
  std::string out = "lbk_";
  char two[3];
  for (unsigned char b : bytes) { std::snprintf(two, sizeof two, "%02x", b); out += two; }
  return out;
}

namespace {
constexpr const char* kOwnerKeyHash = "owner_key_hash";
}  // namespace

std::string create_owner_key(Store& store) {
  std::string key = random_token();
  key.replace(0, 4, "lbo_");
  store.set_setting(kOwnerKeyHash, sha256_hex(key));
  return key;
}

bool has_owner_key(Store& store) {
  return !store.get_setting(kOwnerKeyHash).value_or("").empty();
}

bool is_owner_key(std::string_view key) { return key.rfind("lbo_", 0) == 0; }

bool check_owner_key(Store& store, std::string_view key) {
  if (!is_owner_key(key) || key.size() != 52) return false;
  const std::string want = store.get_setting(kOwnerKeyHash).value_or("");
  if (want.size() != 64) return false;
  const std::string got = sha256_hex(key);
  unsigned char diff = 0;   // compare without stopping early
  for (size_t i = 0; i < 64; ++i) diff |= static_cast<unsigned char>(got[i] ^ want[i]);
  return diff == 0;
}

std::string clip_utf8(std::string_view text, size_t max_bytes) {
  if (text.size() <= max_bytes) return std::string(text);
  size_t cut = max_bytes;
  while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;
  return std::string(text.substr(0, cut));
}

NewConnection create_connection(Store& store, const std::string& project_id, const std::string& label_in,
                                const std::string& access, std::optional<int64_t> expires_at) {
  std::string label = clip_utf8(label_in, kMaxConnectionLabel + 1);
  // trim
  const auto b = label.find_first_not_of(" \t\r\n");
  const auto e = label.find_last_not_of(" \t\r\n");
  label = b == std::string::npos ? "" : label.substr(b, e - b + 1);
  if (label.empty()) throw StoreError("Give the agent a name.");
  if (label.size() > kMaxConnectionLabel) throw StoreError("That name is too long.");
  if (access != "read" && access != "read_write") throw StoreError("Unknown access");
  auto project = store.get_project(project_id);
  if (!project) throw StoreError("project not found");
  if (project->privacy_mode != "connectable") throw StoreError("Make the project Connectable first.");
  NewConnection out;
  out.token = random_token();
  const std::string id = new_id();
  const int64_t now = store.now();
  auto st = store.db().prepare(
      "INSERT INTO connections(id, project_id, label, token_hash, access, expires_at, created_at) "
      "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7)");
  st.bind(1, id).bind(2, project_id).bind(3, label).bind(4, sha256_hex(out.token)).bind(5, access);
  if (expires_at) st.bind(6, *expires_at); else st.bind_null(6);
  st.bind(7, now).run();
  out.connection = *get_connection(store, id);
  return out;
}

std::vector<Connection> list_connections(Store& store, const std::string& project_id) {
  auto st = store.db().prepare(std::string("SELECT ") + kConnColumns +
                               " FROM connections WHERE project_id = ?1 ORDER BY created_at DESC, id");
  st.bind(1, project_id);
  std::vector<Connection> out;
  while (st.step()) out.push_back(read_connection(st));
  return out;
}

std::optional<Connection> get_connection(Store& store, const std::string& id) {
  auto st = store.db().prepare(std::string("SELECT ") + kConnColumns + " FROM connections WHERE id = ?1");
  st.bind(1, id);
  if (!st.step()) return std::nullopt;
  return read_connection(st);
}

void revoke_connection(Store& store, const std::string& id) {
  if (!get_connection(store, id)) throw StoreError("connection not found");
  store.db().prepare("UPDATE connections SET revoked_at = ?2 WHERE id = ?1 AND revoked_at IS NULL")
      .bind(1, id).bind(2, store.now()).run();
}

void delete_connection(Store& store, const std::string& id) {
  store.db().prepare("DELETE FROM connections WHERE id = ?1").bind(1, id).run();
  if (store.db().changes() == 0) throw StoreError("connection not found");
}

namespace {

Grant read_grant(const Stmt& st) {
  Grant g;
  g.connection_id = st.text(0);
  g.project_id = st.text(1);
  if (!st.is_null(2)) g.expires_at = st.integer(2);
  g.created_at = st.integer(3);
  if (!st.is_null(4)) g.revoked_at = st.integer(4);
  return g;
}

constexpr const char* kGrantColumns = "connection_id, project_id, expires_at, created_at, revoked_at";

}  // namespace

void grant_read(Store& store, const std::string& connection_id, const std::string& project_id,
                std::optional<int64_t> expires_at) {
  const auto c = get_connection(store, connection_id);
  if (!c) throw StoreError("connection not found");
  if (c->revoked_at) throw StoreError("This connection was revoked.");
  if (c->project_id == project_id) throw StoreError("That is the connection's own project.");
  const auto p = store.get_project(project_id);
  if (!p) throw StoreError("project not found");
  if (p->privacy_mode != "connectable") throw StoreError("Make that project Connectable first.");
  auto st = store.db().prepare(
      "INSERT INTO connection_grants(connection_id, project_id, expires_at, created_at, revoked_at) "
      "VALUES(?1, ?2, ?3, ?4, NULL) "
      "ON CONFLICT(connection_id, project_id) DO UPDATE SET expires_at = excluded.expires_at, "
      "created_at = excluded.created_at, revoked_at = NULL");
  st.bind(1, connection_id).bind(2, project_id);
  if (expires_at) st.bind(3, *expires_at); else st.bind_null(3);
  st.bind(4, store.now()).run();
}

void revoke_grant(Store& store, const std::string& connection_id, const std::string& project_id) {
  store.db().prepare("UPDATE connection_grants SET revoked_at = ?3 WHERE connection_id = ?1 AND project_id = ?2 "
                     "AND revoked_at IS NULL")
      .bind(1, connection_id).bind(2, project_id).bind(3, store.now()).run();
  if (store.db().changes() == 0) throw StoreError("grant not found");
}

std::vector<Grant> list_grants(Store& store, const std::string& connection_id) {
  auto st = store.db().prepare(std::string("SELECT ") + kGrantColumns +
                               " FROM connection_grants WHERE connection_id = ?1 ORDER BY created_at DESC, project_id");
  st.bind(1, connection_id);
  std::vector<Grant> out;
  while (st.step()) out.push_back(read_grant(st));
  return out;
}

std::vector<Grant> grants_on_project(Store& store, const std::string& project_id) {
  auto st = store.db().prepare(std::string("SELECT ") + kGrantColumns +
                               " FROM connection_grants WHERE project_id = ?1 ORDER BY created_at DESC, connection_id");
  st.bind(1, project_id);
  std::vector<Grant> out;
  while (st.step()) out.push_back(read_grant(st));
  return out;
}

ReadCheck can_read(Store& store, const Connection& c, const std::string& project_id) {
  ReadCheck r;
  if (project_id == c.project_id) {
    const auto a = judge(store, c);
    r.ok = a.ok;
    r.home = true;
    r.reason = a.reason;
    return r;
  }
  const auto p = store.get_project(project_id);
  if (!p) { r.reason = "There is no such project."; return r; }
  auto st = store.db().prepare(std::string("SELECT ") + kGrantColumns +
                               " FROM connection_grants WHERE connection_id = ?1 AND project_id = ?2");
  st.bind(1, c.id).bind(2, project_id);
  if (!st.step()) { r.reason = "This connection may not read \"" + p->name + "\"."; return r; }
  const Grant g = read_grant(st);
  if (g.revoked_at) { r.reason = "Reading \"" + p->name + "\" was revoked in LocoBrain."; return r; }
  if (g.expires_at && *g.expires_at <= store.now()) { r.reason = "Reading \"" + p->name + "\" has expired."; return r; }
  if (p->privacy_mode != "connectable") { r.reason = "\"" + p->name + "\" is Private in LocoBrain."; return r; }
  r.ok = true;
  return r;
}

Auth authenticate(Store& store, std::string_view token) {
  Auth none;
  none.reason = "That token isn't valid.";
  if (token.size() < 8 || token.size() > 200) return none;
  auto st = store.db().prepare(std::string("SELECT ") + kConnColumns + " FROM connections WHERE token_hash = ?1");
  st.bind(1, sha256_hex(token));
  if (!st.step()) return none;
  return judge(store, read_connection(st));
}

Auth recheck(Store& store, const std::string& connection_id) {
  auto c = get_connection(store, connection_id);
  if (!c) { Auth a; a.reason = "This connection was removed in LocoBrain."; return a; }
  return judge(store, *c);
}

void touch_connection(Store& store, const std::string& id) {
  store.db().prepare("UPDATE connections SET last_used_at = ?2 WHERE id = ?1").bind(1, id).bind(2, store.now()).run();
}

void log_access(Store& store, const std::string& project_id, const std::optional<std::string>& connection_id,
                const std::string& label, const std::string& action, const std::string& detail,
                const std::string& outcome) {
  store.db()
      .prepare("INSERT INTO access_log(project_id, connection_id, label, action, detail, outcome, at) "
               "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7)")
      .bind(1, project_id)
      .bind_optional(2, connection_id)
      .bind(3, label)
      .bind(4, action)
      .bind(5, clip_utf8(detail, kMaxLogDetail))
      .bind(6, outcome)
      .bind(7, store.now())
      .run();
  const int64_t rowid = store.db().last_insert_rowid();
  if (rowid % 100 == 0)
    store.db()
        .prepare("DELETE FROM access_log WHERE project_id = ?1 AND id <= "
                 "(SELECT id FROM access_log WHERE project_id = ?1 ORDER BY id DESC LIMIT 1 OFFSET ?2)")
        .bind(1, project_id)
        .bind(2, static_cast<int64_t>(kKeepLogEntries))
        .run();
}

std::vector<AccessEntry> list_access(Store& store, const std::string& project_id, size_t limit) {
  auto st = store.db().prepare(
      "SELECT id, project_id, connection_id, label, action, detail, outcome, at FROM access_log "
      "WHERE project_id = ?1 ORDER BY id DESC LIMIT ?2");
  st.bind(1, project_id).bind(2, static_cast<int64_t>(limit));
  std::vector<AccessEntry> out;
  while (st.step()) {
    AccessEntry e;
    e.id = st.integer(0);
    e.project_id = st.text(1);
    e.connection_id = st.optional_text(2);
    e.label = st.text(3);
    e.action = st.text(4);
    e.detail = st.text(5);
    e.outcome = st.text(6);
    e.at = st.integer(7);
    out.push_back(std::move(e));
  }
  return out;
}

void clear_access_log(Store& store, const std::string& project_id) {
  store.db().prepare("DELETE FROM access_log WHERE project_id = ?1").bind(1, project_id).run();
}

}  // namespace locobrain_core

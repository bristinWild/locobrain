// Agent access (3.1, 3.2): token hashing, connections, per-call checks, the log.
#include <string>

#include "check.h"
#include "locobrain_core/access.h"
#include "locobrain_core/facts.h"
#include "locobrain_core/store.h"

using namespace locobrain_core;

namespace {

struct Clock {
  int64_t t = 1'000'000;
  Store::Clock fn() { return [this] { return t; }; }
};

void test_hash_and_token() {
  // FIPS 180-4 / NIST examples.
  CHECK_EQ(sha256_hex(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
  CHECK_EQ(sha256_hex("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  CHECK_EQ(sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
           std::string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
  CHECK_EQ(sha256_hex(std::string(1000000, 'a')), std::string("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
  // Lengths around the padding boundaries stay stable and distinct.
  std::string seen;
  for (size_t n : {55u, 56u, 63u, 64u, 65u, 119u, 120u}) {
    const std::string h = sha256_hex(std::string(n, 'x'));
    CHECK_EQ(h.size(), size_t(64));
    CHECK(h != seen);
    seen = h;
  }
  const std::string a = random_token(), b = random_token();
  CHECK_EQ(a.size(), size_t(4 + 48));
  CHECK(a.rfind("lbk_", 0) == 0 && a != b);
  CHECK(is_owner_key("lbo_x") && !is_owner_key(a));
  // clip never cuts inside a character
  CHECK_EQ(clip_utf8("héllo", 2), std::string("h"));
  CHECK_EQ(clip_utf8("héllo", 3), std::string("hé"));
  CHECK_EQ(clip_utf8("abc", 10), std::string("abc"));
}

void test_connections() {
  Clock clock;
  Store s(":memory:", clock.fn());
  auto p = s.create_project("Forumer");
  CHECK_EQ(p.privacy_mode, std::string("private"));

  // A Private project can't be connected.
  bool threw = false;
  try { create_connection(s, p.id, "Claude Code", "read", std::nullopt); } catch (const StoreError&) { threw = true; }
  CHECK(threw);
  threw = false;
  try { s.set_project_privacy(p.id, "public"); } catch (const StoreError&) { threw = true; }
  CHECK(threw);
  s.set_project_privacy(p.id, "connectable");
  CHECK_EQ(s.get_project(p.id)->privacy_mode, std::string("connectable"));

  for (const char* bad : {"", "   "}) {
    threw = false;
    try { create_connection(s, p.id, bad, "read", std::nullopt); } catch (const StoreError&) { threw = true; }
    CHECK(threw);
  }
  threw = false;
  try { create_connection(s, p.id, "x", "admin", std::nullopt); } catch (const StoreError&) { threw = true; }
  CHECK(threw);

  auto made = create_connection(s, p.id, "  Claude Code ", "read", clock.t + 1000);
  CHECK_EQ(made.connection.label, std::string("Claude Code"));
  CHECK(!made.connection.can_write());
  CHECK(made.token.rfind("lbk_", 0) == 0);
  // Only the hash is stored.
  {
    auto st = s.db().prepare("SELECT token_hash FROM connections");
    CHECK(st.step());
    CHECK_EQ(st.text(0), sha256_hex(made.token));
    CHECK(st.text(0).find(made.token) == std::string::npos);
  }

  auto ok = authenticate(s, made.token);
  CHECK(ok.ok && ok.connection.id == made.connection.id && ok.connection.project_id == p.id);
  CHECK(!authenticate(s, "lbk_" + std::string(48, '0')).ok);
  CHECK(!authenticate(s, "").ok);
  CHECK(!authenticate(s, std::string(500, 'a')).ok);

  // Switching to Private shuts the door at once; back again opens it.
  s.set_project_privacy(p.id, "private");
  auto closed = recheck(s, made.connection.id);
  CHECK(!closed.ok && closed.reason.find("Private") != std::string::npos);
  CHECK(!authenticate(s, made.token).ok);
  s.set_project_privacy(p.id, "connectable");
  CHECK(recheck(s, made.connection.id).ok);

  // Expiry.
  clock.t += 2000;
  auto expired = recheck(s, made.connection.id);
  CHECK(!expired.ok && expired.reason.find("expired") != std::string::npos);

  // Revoking.
  auto rw = create_connection(s, p.id, "Laptop", "read_write", std::nullopt);
  CHECK(rw.connection.can_write() && !rw.connection.expires_at);
  CHECK(recheck(s, rw.connection.id).ok);
  touch_connection(s, rw.connection.id);
  CHECK(get_connection(s, rw.connection.id)->last_used_at.has_value());
  revoke_connection(s, rw.connection.id);
  auto revoked = recheck(s, rw.connection.id);
  CHECK(!revoked.ok && revoked.reason.find("revoked") != std::string::npos);
  CHECK(!authenticate(s, rw.token).ok);
  CHECK_EQ(list_connections(s, p.id).size(), size_t(2));
  delete_connection(s, rw.connection.id);
  CHECK_EQ(list_connections(s, p.id).size(), size_t(1));
  CHECK(!recheck(s, rw.connection.id).ok);
  threw = false;
  try { revoke_connection(s, "nope"); } catch (const StoreError&) { threw = true; }
  CHECK(threw);

  // A deleted project takes its connections and log with it.
  log_access(s, p.id, made.connection.id, "Claude Code", "recall", "q", "ok");
  s.delete_project(p.id);
  CHECK(!recheck(s, made.connection.id).ok);
  CHECK(list_access(s, p.id).empty());
}

void test_log_and_author() {
  Clock clock;
  Store s(":memory:", clock.fn());
  auto p = s.create_project("Forumer");
  auto q = s.create_project("Other");
  s.set_project_privacy(p.id, "connectable");
  auto c = create_connection(s, p.id, "Claude Code", "read_write", std::nullopt);

  log_access(s, p.id, c.connection.id, "Claude Code", "recall", "what did we decide about video", "ok");
  clock.t += 10;
  log_access(s, p.id, c.connection.id, "Claude Code", "remember", std::string(500, 'é'), "denied");
  log_access(s, q.id, std::nullopt, "unknown", "connect", "", "denied");
  auto log = list_access(s, p.id);
  CHECK_EQ(log.size(), size_t(2));
  CHECK(log[0].action == "remember" && log[0].outcome == "denied" && log[1].action == "recall");   // newest first
  CHECK(log[0].detail.size() <= kMaxLogDetail && log[0].detail.size() % 2 == 0);                   // whole characters
  CHECK_EQ(list_access(s, q.id).size(), size_t(1));
  CHECK_EQ(list_access(s, p.id, 1).size(), size_t(1));
  clear_access_log(s, p.id);
  CHECK(list_access(s, p.id).empty());
  CHECK_EQ(list_access(s, q.id).size(), size_t(1));

  // The log keeps only the newest entries.
  for (int i = 0; i < kKeepLogEntries + 250; ++i) log_access(s, p.id, std::nullopt, "a", "recall", "q", "ok");
  const size_t n = list_access(s, p.id, 100000).size();
  CHECK(n >= size_t(kKeepLogEntries) && n <= size_t(kKeepLogEntries + 100));

  // A fact proposed by an agent carries its author; user facts don't.
  auto f = add_fact(s, p.id, "Forumer uses Logos Storage for video", "candidate", "manual", std::nullopt, std::nullopt, "Claude Code");
  CHECK(f && f->author && *f->author == "Claude Code" && f->status == "candidate");
  auto g = add_fact(s, p.id, "Another fact", "active", "manual");
  CHECK(g && !g->author);
}

}  // namespace

void test_owner_key() {
  Clock clock;
  Store store(":memory:", clock.fn());
  CHECK(!has_owner_key(store));
  CHECK(!check_owner_key(store, "lbo_" + std::string(48, '0')));
  const std::string k1 = create_owner_key(store);
  CHECK(k1.rfind("lbo_", 0) == 0 && k1.size() == 52);
  CHECK(has_owner_key(store));
  CHECK(check_owner_key(store, k1));
  CHECK(!check_owner_key(store, k1.substr(0, 51) + (k1.back() == '0' ? "1" : "0")));
  CHECK(!check_owner_key(store, "lbk_" + k1.substr(4)));       // an agent-looking token never passes
  CHECK(store.get_setting("owner_key_hash").value_or("") != k1);   // only the hash is stored
  const std::string k2 = create_owner_key(store);
  CHECK(k2 != k1 && check_owner_key(store, k2) && !check_owner_key(store, k1));   // rotation ends the old key
}

void test_grants() {
  Clock clock;
  Store s(":memory:", clock.fn());
  auto home = s.create_project("Home");
  auto other = s.create_project("Other");
  auto hidden = s.create_project("Hidden");
  s.set_project_privacy(home.id, "connectable");
  auto made = create_connection(s, home.id, "agent", "read", std::nullopt);
  const auto& c = made.connection;

  CHECK(can_read(s, c, home.id).ok && can_read(s, c, home.id).home);
  CHECK(!can_read(s, c, other.id).ok);                        // no grant
  bool threw = false;
  try { grant_read(s, c.id, other.id, std::nullopt); } catch (const StoreError&) { threw = true; }
  CHECK(threw);                                               // Private projects can't be granted
  threw = false;
  try { grant_read(s, c.id, home.id, std::nullopt); } catch (const StoreError&) { threw = true; }
  CHECK(threw);                                               // nor the home project

  s.set_project_privacy(other.id, "connectable");
  grant_read(s, c.id, other.id, clock.t + 1000);
  CHECK(can_read(s, c, other.id).ok && !can_read(s, c, other.id).home);
  CHECK(!can_read(s, c, hidden.id).ok);
  CHECK_EQ(list_grants(s, c.id).size(), size_t(1));
  CHECK_EQ(grants_on_project(s, other.id).size(), size_t(1));

  s.set_project_privacy(other.id, "private");                // Private shuts reading at once
  CHECK(!can_read(s, c, other.id).ok);
  s.set_project_privacy(other.id, "connectable");
  clock.t += 2000;                                            // the grant expires on its own
  CHECK(!can_read(s, c, other.id).ok);
  grant_read(s, c.id, other.id, std::nullopt);                // renewed, no expiry
  CHECK(can_read(s, c, other.id).ok);
  revoke_grant(s, c.id, other.id);
  CHECK(!can_read(s, c, other.id).ok);
  CHECK(list_grants(s, c.id)[0].revoked_at.has_value());

  revoke_connection(s, c.id);                                 // a revoked connection gets no new grants
  threw = false;
  try { grant_read(s, c.id, other.id, std::nullopt); } catch (const StoreError&) { threw = true; }
  CHECK(threw);
}

void test_access() {
  test_hash_and_token();
  test_grants();
  test_owner_key();
  test_connections();
  test_log_and_author();
}

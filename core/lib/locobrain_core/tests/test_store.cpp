#include <cstdio>
#include <filesystem>
#include <string>

#include "check.h"
#include "locobrain_core/db.h"
#include "locobrain_core/migrations.h"
#include "locobrain_core/store.h"
#include "locobrain_core/text.h"

using namespace locobrain_core;

namespace {

// A clock the test moves by hand, so ordering by time is deterministic.
struct FakeClock {
  int64_t t = 1'000'000;
  Store::Clock fn() {
    return [this] { return t; };
  }
};

void test_migrations() {
  Db db(":memory:");
  CHECK_EQ(current_schema_version(db), 0);
  migrate(db);
  CHECK_EQ(current_schema_version(db), latest_schema_version());
  migrate(db);  // running again changes nothing
  CHECK_EQ(current_schema_version(db), latest_schema_version());

  // A database from a newer LocoBrain is refused, not touched.
  db.exec("UPDATE meta SET value = '999' WHERE key = 'schema_version'");
  CHECK_THROWS(DbError, migrate(db));
}

void test_projects() {
  FakeClock clock;
  Store s(":memory:", clock.fn());

  CHECK_THROWS(StoreError, s.create_project("   "));
  CHECK_THROWS(StoreError, s.create_project(std::string(81, 'a')));

  Project a = s.create_project("  Forumer  ");
  CHECK_EQ(a.name, std::string("Forumer"));
  CHECK_EQ(a.privacy_mode, std::string("private"));
  CHECK(!a.default_model.has_value());
  CHECK_EQ(a.conversation_count, 0);

  clock.t += 10;
  Project b = s.create_project("Solizone");
  auto list = s.list_projects();
  CHECK_EQ(list.size(), size_t(2));
  CHECK_EQ(list[0].id, b.id);  // most recently active first

  clock.t += 10;
  s.rename_project(a.id, "Forumer app");
  s.set_project_instructions(a.id, "  Answer in plain English.  ");
  s.set_project_model(a.id, std::string("qwen2.5:0.5b"));
  auto got = s.get_project(a.id);
  CHECK(got.has_value());
  CHECK_EQ(got->name, std::string("Forumer app"));
  CHECK_EQ(got->instructions, std::string("Answer in plain English."));
  CHECK(got->default_model == std::optional<std::string>("qwen2.5:0.5b"));
  CHECK_EQ(s.list_projects()[0].id, a.id);  // renaming counts as activity

  s.set_project_model(a.id, std::nullopt);
  CHECK(!s.get_project(a.id)->default_model.has_value());
  s.set_project_model(a.id, std::string("  "));
  CHECK(!s.get_project(a.id)->default_model.has_value());

  CHECK_THROWS(StoreError, s.rename_project("nope", "x"));
  CHECK_THROWS(StoreError, s.set_project_instructions(a.id, std::string(9 * 1024, 'a')));
  CHECK_THROWS(StoreError, s.delete_project("nope"));
}

void test_conversations_and_messages() {
  FakeClock clock;
  Store s(":memory:", clock.fn());
  Project p = s.create_project("Forumer");
  CHECK_THROWS(StoreError, s.create_conversation("nope"));

  clock.t += 10;
  Conversation c1 = s.create_conversation(p.id);
  CHECK(c1.title.empty());
  clock.t += 10;
  Conversation c2 = s.create_conversation(p.id, "Video posts design");
  CHECK_EQ(s.get_project(p.id)->conversation_count, 2);

  // First user message titles an untitled chat; later ones don't.
  clock.t += 10;
  Message u1 = s.add_message(c1.id, "user", "Draft release notes for 0.3.0");
  CHECK_EQ(s.get_conversation(c1.id)->title, std::string("Draft release notes for 0.3.0"));
  s.add_message(c1.id, "user", "Something else");
  CHECK_EQ(s.get_conversation(c1.id)->title, std::string("Draft release notes for 0.3.0"));
  // An explicit title is kept.
  s.add_message(c2.id, "user", "Same path as images");
  CHECK_EQ(s.get_conversation(c2.id)->title, std::string("Video posts design"));

  CHECK_THROWS(StoreError, s.add_message(c1.id, "user", "   "));
  CHECK_THROWS(StoreError, s.add_message(c1.id, "robot", "hi"));
  CHECK_THROWS(StoreError, s.add_message("nope", "user", "hi"));

  // Streaming answer: placeholder, updates, then done.
  clock.t += 10;
  Message a1 = s.add_message(c1.id, "assistant", "", "streaming", std::string("qwen2.5:0.5b"));
  CHECK_EQ(a1.status, std::string("streaming"));
  s.update_message(a1.id, "You can now share", "streaming");
  s.update_message(a1.id, "You can now share videos.", "complete");
  auto a1b = s.get_message(a1.id);
  CHECK_EQ(a1b->content, std::string("You can now share videos."));
  CHECK_EQ(a1b->status, std::string("complete"));
  CHECK(a1b->model == std::optional<std::string>("qwen2.5:0.5b"));  // kept when not given

  // Most recently active chat first; preview is the last message.
  auto convs = s.list_conversations(p.id);
  CHECK_EQ(convs.size(), size_t(2));
  CHECK_EQ(convs[0].id, c1.id);
  CHECK_EQ(convs[0].preview, std::string("You can now share videos."));

  // Order and paging.
  auto msgs = s.list_messages(c1.id);
  CHECK_EQ(msgs.size(), size_t(3));
  CHECK_EQ(msgs.front().id, u1.id);
  CHECK_EQ(msgs.back().id, a1.id);
  auto last_two = s.list_messages(c1.id, 2);
  CHECK_EQ(last_two.size(), size_t(2));
  CHECK_EQ(last_two.back().id, a1.id);
  auto older = s.list_messages(c1.id, 10, last_two.front().seq);
  CHECK_EQ(older.size(), size_t(1));
  CHECK_EQ(older.front().id, u1.id);

  // Crash recovery: an answer still streaming becomes stopped.
  Message a2 = s.add_message(c1.id, "assistant", "half an answ", "streaming");
  CHECK_EQ(s.recover_interrupted(), 1);
  CHECK_EQ(s.get_message(a2.id)->status, std::string("stopped"));
  CHECK_EQ(s.get_message(a2.id)->content, std::string("half an answ"));
  CHECK_EQ(s.recover_interrupted(), 0);

  // Retry removes the old answer.
  s.delete_message(a2.id);
  CHECK(!s.get_message(a2.id).has_value());

  // Rename / delete chat.
  s.rename_conversation(c2.id, "  Videos  ");
  CHECK_EQ(s.get_conversation(c2.id)->title, std::string("Videos"));
  CHECK_THROWS(StoreError, s.rename_conversation(c2.id, " "));
  s.delete_conversation(c2.id);
  CHECK(!s.get_conversation(c2.id).has_value());
  CHECK_EQ(s.list_conversations(p.id).size(), size_t(1));

  // Deleting a project deletes its chats and messages (real deletes).
  s.delete_project(p.id);
  CHECK(!s.get_conversation(c1.id).has_value());
  CHECK(!s.get_message(u1.id).has_value());
  auto count = s.db().prepare("SELECT COUNT(*) FROM messages");
  count.step();
  CHECK_EQ(count.integer(0), int64_t(0));
}

void test_settings() {
  Store s(":memory:");
  CHECK(!s.get_setting("default_model").has_value());
  s.set_setting("default_model", "qwen2.5:0.5b");
  s.set_setting("default_model", "llama3.2:3b");
  CHECK(s.get_setting("default_model") == std::optional<std::string>("llama3.2:3b"));
}

void test_on_disk() {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / ("locobrain-test-" + new_id());
  fs::create_directories(dir);
  const std::string path = (dir / "locobrain.sqlite3").string();
  std::string pid;
  {
    Store s(path);
    pid = s.create_project("Persisted").id;
  }
  {
    Store s(path);  // reopen: data survives, migrations are a no-op
    CHECK(s.get_project(pid).has_value());
  }
  // A new database file is owner read/write only.
  const auto perms = fs::status(path).permissions();
  CHECK((perms & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);
  fs::remove_all(dir);
}

}  // namespace

void test_store() {
  test_migrations();
  test_projects();
  test_conversations_and_messages();
  test_settings();
  test_on_disk();
}

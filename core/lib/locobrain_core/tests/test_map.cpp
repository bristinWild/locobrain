// The memory map (2.3): grouping, names, links, facts and layout.
#include <cmath>
#include <string>

#include "check.h"
#include "locobrain_core/facts.h"
#include "locobrain_core/map.h"
#include "locobrain_core/memory.h"
#include "locobrain_core/text.h"
#include "locobrain_core/store.h"

using namespace locobrain_core;

namespace {

bool overlaps(const MapTopic& a, const MapTopic& b) {
  return std::hypot(a.x - b.x, a.y - b.y) < a.r + b.r;
}

void test_meaning_map() {
  Store s(":memory:");
  auto p = s.create_project("Forumer");
  CHECK_EQ(build_memory_map(s, p.id, "").mode, std::string("empty"));

  // Two subjects; vectors say which is which.
  const char* relay[] = {"Relay gossip delivers posts to peers", "Peers relay gossip messages",
                         "Gossip relay floods posts", "Delivery relay peers gossip"};
  const char* money[] = {"Payments need wallet fees", "Wallet payments and fees",
                         "Fees make payments costly", "Private payments wallet"};
  for (int i = 0; i < 4; ++i) {
    add_note(s, p.id, "Relay note " + std::to_string(i), relay[i]);
    add_note(s, p.id, "Money note " + std::to_string(i), money[i]);
  }
  const std::string model = "m";
  for (const auto& pp : passages_to_embed(s, model, 100)) {
    const bool r = pp.text.find("elay") != std::string::npos || pp.text.find("ossip") != std::string::npos;
    store_embedding(s, pp.id, model, r ? std::vector<float>{1, 0.1f * static_cast<float>(pp.id % 3), 0}
                                       : std::vector<float>{0, 0.1f * static_cast<float>(pp.id % 3), 1});
  }
  auto f = add_fact(s, p.id, "Payments were dropped for wallet fees.", "active", "user");
  store_fact_embedding(s, f->id, model, {0, 0, 1});
  add_fact(s, p.id, "A candidate fact is not on the map.", "candidate", "answer");

  auto m = build_memory_map(s, p.id, model);
  CHECK_EQ(m.mode, std::string("meaning"));
  CHECK_EQ(m.docs.size(), size_t(8));
  CHECK_EQ(m.topics.size(), size_t(2));
  // Each topic holds one subject, and is named by it.
  bool relay_ok = true, money_ok = true;
  for (const auto& d : m.docs) {
    CHECK(d.root_id.empty());  // notes
    const int t = d.topic;
    const bool is_relay = d.label.rfind("Relay", 0) == 0;
    const std::string& label = m.topics[static_cast<size_t>(t)].label;
    if (is_relay && label.find("Relay") == std::string::npos && label.find("Gossip") == std::string::npos &&
        label.find("Peers") == std::string::npos)
      relay_ok = false;
    if (!is_relay && label.find("Payments") == std::string::npos && label.find("Wallet") == std::string::npos &&
        label.find("Fees") == std::string::npos && label.find("Money") == std::string::npos)
      money_ok = false;
  }
  CHECK(relay_ok);
  CHECK(money_ok);
  CHECK(m.topics[0].label != m.topics[1].label);
  CHECK_EQ(m.topics[0].docs + m.topics[1].docs, 8);
  // Links: neighbours in meaning, within a subject here.
  CHECK(!m.links.empty());
  for (const auto& l : m.links)
    if (!l.topics) CHECK_EQ(m.docs[static_cast<size_t>(l.a)].topic, m.docs[static_cast<size_t>(l.b)].topic);
  // The fact sits with the money topic; the candidate isn't shown.
  CHECK_EQ(m.facts.size(), size_t(1));
  const auto& money_topic = m.topics[static_cast<size_t>(m.facts[0].topic)];
  CHECK(money_topic.label.find("Payments") != std::string::npos || money_topic.label.find("Wallet") != std::string::npos ||
        money_topic.label.find("Fees") != std::string::npos);
  // Layout: topics don't overlap; documents sit inside their topic; all in bounds.
  CHECK(!overlaps(m.topics[0], m.topics[1]));
  bool inside = true, bounded = true;
  for (const auto& d : m.docs) {
    const auto& t = m.topics[static_cast<size_t>(d.topic)];
    if (std::hypot(d.x - t.x, d.y - t.y) > t.r) inside = false;
    if (d.x < 0 || d.y < 0 || d.x > m.width || d.y > m.height) bounded = false;
  }
  CHECK(inside);
  CHECK(bounded);
  // The same memory gives the same map.
  auto again = build_memory_map(s, p.id, model);
  CHECK(again.topics[0].x == m.topics[0].x && again.docs[3].y == m.docs[3].y && again.topics[1].label == m.topics[1].label);
  // A cap on documents.
  auto capped = build_memory_map(s, p.id, model, 5);
  CHECK(capped.docs.size() == 5 && capped.hidden_docs == 3);
}

void test_folder_map() {
  Store s(":memory:");
  auto p = s.create_project("P");
  const std::string root = new_id();
  s.db().prepare("INSERT INTO sources(id, project_id, kind, title, path_or_ref, created_at, updated_at) "
                 "VALUES(?1, ?2, 'folder', 'forumer', '/tmp/forumer', 0, 0)")
      .bind(1, root).bind(2, p.id).run();
  auto add_file = [&](const std::string& path, const std::string& text) {
    const std::string id = new_id();
    s.db().prepare("INSERT INTO sources(id, project_id, parent_id, kind, title, path_or_ref, created_at, updated_at) "
                   "VALUES(?1, ?2, ?4, 'file', ?3, ?3, 0, 0)")
        .bind(1, id).bind(2, p.id).bind(3, path).bind(4, root).run();
    replace_passages(s, id, p.id, path, split_text(text, false));
  };
  add_file("src/a.cpp", "relay relay gossip");
  add_file("src/b.cpp", "relay gossip peers");
  add_file("docs/guide.md", "install install setup guide");
  add_note(s, p.id, "Plan", "launch plan launch");
  // No vectors: grouped by first folder, notes together.
  auto m = build_memory_map(s, p.id, "nomic-embed-text:latest");
  CHECK_EQ(m.mode, std::string("folders"));
  CHECK_EQ(m.topics.size(), size_t(3));
  CHECK_EQ(m.topics[0].label, std::string("src"));
  CHECK_EQ(m.topics[0].docs, 2);
  bool notes = false;
  for (const auto& t : m.topics) notes = notes || t.label == "Notes";
  CHECK(notes);
  CHECK(m.links.empty());
  // Files know their imported folder; notes have none.
  for (const auto& d : m.docs) {
    if (d.kind == "note") CHECK(d.root_id.empty());
    else CHECK(d.root_id == root && d.root_title == "forumer");
  }
  // Words for each group, without filler.
  bool src_terms = false;
  for (const auto& w : m.topics[0].terms) src_terms = src_terms || w == "relay";
  CHECK(src_terms);
}

}  // namespace

void test_map() {
  test_meaning_map();
  test_folder_map();
}

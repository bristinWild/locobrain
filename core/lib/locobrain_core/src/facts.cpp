#include "locobrain_core/facts.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

#include "locobrain_core/text.h"

namespace locobrain_core {

namespace {

// For "is this the same fact": lower case, words only.
std::string normal_form(std::string_view text) {
  std::string out;
  bool space = false;
  for (unsigned char c : text) {
    if (std::isalnum(c) || c >= 0x80) {
      if (space && !out.empty()) out += ' ';
      out += static_cast<char>(std::tolower(c));
      space = false;
    } else {
      space = true;
    }
  }
  return out;
}

Fact read_fact(const Stmt& st) {
  Fact f;
  f.id = st.text(0);
  f.project_id = st.text(1);
  f.text = st.text(2);
  f.status = st.text(3);
  f.origin = st.text(4);
  f.conversation_id = st.optional_text(5);
  f.message_id = st.optional_text(6);
  f.created_at = st.integer(7);
  f.updated_at = st.integer(8);
  f.author = st.optional_text(9);
  return f;
}

constexpr const char* kFactColumns =
    "id, project_id, text, status, origin, conversation_id, message_id, created_at, updated_at, author";

std::string clean_fact(const std::string& raw) {
  std::string t = collapse_whitespace(raw);
  if (t.size() < 3) throw StoreError("A fact needs a few words");
  if (t.size() > kMaxFact) throw StoreError("A fact is at most 500 characters");
  if (!is_valid_utf8(t)) throw StoreError("A fact must be text");
  return t;
}

bool valid_status(const std::string& s) { return s == "candidate" || s == "active" || s == "rejected"; }

void normalise(std::vector<float>& v) {
  double sum = 0;
  for (float x : v) sum += static_cast<double>(x) * x;
  const double n = std::sqrt(sum);
  if (n > 0)
    for (auto& x : v) x = static_cast<float>(x / n);
}

std::string lowered(std::string_view s) {
  std::string out(s);
  for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

}  // namespace

std::optional<Fact> add_fact(Store& store, const std::string& project_id, const std::string& text,
                             const std::string& status, const std::string& origin,
                             const std::optional<std::string>& conversation_id,
                             const std::optional<std::string>& message_id,
                             const std::optional<std::string>& author) {
  const std::string t = clean_fact(text);
  if (!valid_status(status)) throw StoreError("unknown status");
  if (origin != "user" && origin != "answer" && origin != "manual") throw StoreError("unknown origin");
  if (!store.get_project(project_id)) throw StoreError("project not found");
  const std::string norm = normal_form(t);
  {
    auto st = store.db().prepare("SELECT text FROM facts WHERE project_id = ?1");
    st.bind(1, project_id);
    while (st.step())
      if (normal_form(st.text(0)) == norm) return std::nullopt;  // already known
  }
  const std::string id = new_id();
  const int64_t now = store.now();
  store.db()
      .prepare("INSERT INTO facts(id, project_id, text, status, origin, conversation_id, message_id, created_at, updated_at, author) "
               "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?8, ?9)")
      .bind(1, id)
      .bind(2, project_id)
      .bind(3, t)
      .bind(4, status)
      .bind(5, origin)
      .bind_optional(6, conversation_id)
      .bind_optional(7, message_id)
      .bind(8, now)
      .bind_optional(9, author)
      .run();
  return get_fact(store, id);
}

std::optional<Fact> get_fact(Store& store, const std::string& id) {
  auto st = store.db().prepare(std::string("SELECT ") + kFactColumns + " FROM facts WHERE id = ?1");
  st.bind(1, id);
  if (!st.step()) return std::nullopt;
  return read_fact(st);
}

std::vector<Fact> list_facts(Store& store, const std::string& project_id) {
  auto st = store.db().prepare(std::string("SELECT ") + kFactColumns +
                               " FROM facts WHERE project_id = ?1 AND status != 'rejected' "
                               "ORDER BY status = 'active', updated_at DESC, created_at DESC");
  st.bind(1, project_id);
  std::vector<Fact> out;
  while (st.step()) out.push_back(read_fact(st));
  return out;
}

void update_fact(Store& store, const std::string& id, const std::string& text) {
  const std::string t = clean_fact(text);
  store.db()
      .prepare("UPDATE facts SET text = ?2, updated_at = ?3, embedding = NULL, embedding_model = NULL WHERE id = ?1")
      .bind(1, id)
      .bind(2, t)
      .bind(3, store.now())
      .run();
  if (store.db().changes() == 0) throw StoreError("fact not found");
}

void set_fact_status(Store& store, const std::string& id, const std::string& status) {
  if (!valid_status(status)) throw StoreError("unknown status");
  store.db()
      .prepare("UPDATE facts SET status = ?2, updated_at = ?3 WHERE id = ?1")
      .bind(1, id)
      .bind(2, status)
      .bind(3, store.now())
      .run();
  if (store.db().changes() == 0) throw StoreError("fact not found");
}

void delete_fact(Store& store, const std::string& id) {
  store.db().prepare("DELETE FROM facts WHERE id = ?1").bind(1, id).run();
  if (store.db().changes() == 0) throw StoreError("fact not found");
}

FactCounts fact_counts(Store& store, const std::string& project_id) {
  auto st = store.db().prepare(
      "SELECT COALESCE(SUM(status = 'active'), 0), COALESCE(SUM(status = 'candidate'), 0) FROM facts WHERE project_id = ?1");
  st.bind(1, project_id);
  st.step();
  return {static_cast<int>(st.integer(0)), static_cast<int>(st.integer(1))};
}

std::vector<PendingFact> facts_to_embed(Store& store, const std::string& model, size_t limit) {
  auto st = store.db().prepare(
      "SELECT id, text FROM facts WHERE status != 'rejected' AND (embedding IS NULL OR embedding_model IS NOT ?1) "
      "ORDER BY created_at LIMIT ?2");
  st.bind(1, model).bind(2, static_cast<int64_t>(limit));
  std::vector<PendingFact> out;
  while (st.step()) out.push_back({st.text(0), st.text(1)});
  return out;
}

void store_fact_embedding(Store& store, const std::string& id, const std::string& model, std::vector<float> values) {
  if (values.empty()) return;
  normalise(values);
  store.db()
      .prepare("UPDATE facts SET embedding = ?2, embedding_model = ?3 WHERE id = ?1")
      .bind(1, id)
      .bind_blob(2, values.data(), values.size() * sizeof(float))
      .bind(3, model)
      .run();
}

std::vector<Fact> pick_facts(Store& store, const std::string& project_id, std::string_view question,
                             const QueryVector* query, size_t budget_tokens, size_t max_items) {
  // The project's own name is in every fact: it doesn't make one relevant.
  std::set<std::string> name_terms;
  if (auto p = store.get_project(project_id))
    for (const auto& t : query_terms(p->name)) name_terms.insert(term_stem(t));
  std::vector<std::string> stems;
  for (const auto& t : query_terms(question)) {
    const std::string st = term_stem(t);
    if (!name_terms.count(st)) stems.push_back(st);
  }
  std::vector<float> q;
  if (query && !query->values.empty()) {
    q = query->values;
    normalise(q);
  }

  std::vector<std::pair<double, Fact>> scored;
  auto st = store.db().prepare(
      "SELECT id, project_id, text, status, origin, conversation_id, message_id, created_at, updated_at, "
      "embedding, embedding_model FROM facts WHERE project_id = ?1 AND status = 'active'");
  st.bind(1, project_id);
  while (st.step()) {
    Fact f = read_fact(st);
    const std::string lower = lowered(f.text);
    size_t shared = 0;
    for (const auto& s : stems)
      if (lower.find(s) != std::string::npos) ++shared;
    double score = static_cast<double>(shared);
    if (!q.empty() && !st.is_null(9) && st.text(10) == query->model && st.blob_size(9) == q.size() * sizeof(float)) {
      const auto* v = static_cast<const float*>(st.blob(9));
      double dot = 0;
      for (size_t k = 0; k < q.size(); ++k) dot += static_cast<double>(q[k]) * v[k];
      if (dot >= query->floor) score += 2.0 * dot;
    }
    if (score > 0) scored.push_back({score, std::move(f)});
  }
  std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  std::vector<Fact> out;
  size_t used = 0;
  for (auto& [score, f] : scored) {
    if (out.size() >= max_items) break;
    const size_t cost = estimate_tokens(f.text);
    if (used + cost > budget_tokens) continue;
    used += cost;
    out.push_back(std::move(f));
  }
  return out;
}

// ── Learning ─────────────────────────────────────────────────────────────────

std::vector<ChatMessage> learning_prompt(const std::string& project_name, const std::vector<std::string>& known_facts,
                                         const std::string& user_text, const std::string& answer_text,
                                         const std::vector<std::string>& source_texts) {
  std::string system =
      "You keep the memory of a project called \"" + project_name +
      "\". Read one exchange between the user and an assistant and write down facts worth remembering for "
      "future questions about this project: decisions, names, versions, how things work, plans, the user's "
      "preferences.\n"
      "Rules:\n"
      "- At most 3 facts. Each is one short sentence that makes sense on its own: name things instead of "
      "saying \"it\" or \"this\".\n"
      "- Start each line with \"USER:\" for something the user said, or \"SOURCES:\" for something the "
      "assistant took from its numbered sources.\n"
      "- Never write down guesses, greetings, questions, or anything the assistant said without a source.\n"
      "- Skip anything already in the known facts.\n"
      "- Write what the user said as a statement, not as their question.\n"
      "- If there is nothing worth remembering, write only NONE.\n"
      "Write one fact per line and nothing else, like this (an example from another project):\n"
      "USER: The garden app stores plant photos on the phone only.\n"
      "SOURCES: The watering reminder runs every morning at 7.";
  std::string user;
  if (!known_facts.empty()) {
    user += "Known facts:\n";
    for (size_t i = 0; i < known_facts.size() && i < 30; ++i) user += "- " + known_facts[i] + "\n";
    user += "\n";
  }
  user += "User: " + utf8_prefix(user_text, 2000) + "\n\n";
  user += "Assistant: " + utf8_prefix(answer_text, 3000) + "\n";
  if (!source_texts.empty()) {
    user += "\nThe assistant's sources:\n";
    for (size_t i = 0; i < source_texts.size(); ++i)
      user += "[" + std::to_string(i + 1) + "] " + utf8_prefix(source_texts[i], 800) + "\n";
  } else {
    user += "\n(The assistant had no sources: only facts the user stated count.)\n";
  }
  return {{"system", system}, {"user", user}};
}

namespace {

// "we picked SQLite for local storage, why?" -> "we picked SQLite for local
// storage": a statement with a short question tacked on keeps the statement.
// Any other question isn't a fact ("" back).
std::string drop_question_tail(const std::string& text) {
  if (text.find('?') == std::string::npos) return text;
  const size_t q = text.find('?');
  if (q + 1 < text.size() && trim(text.substr(q + 1)).size() > 0) return "";  // more after the question
  for (const char* sep : {",", " - ", ";", ":"}) {
    const size_t at = text.rfind(sep, q);
    if (at == std::string::npos || at == 0) continue;
    const std::string tail = text.substr(at + std::string(sep).size(), q - at - std::string(sep).size());
    size_t words = 0;
    bool in_word = false;
    for (char c : tail) {
      const bool w = !std::isspace(static_cast<unsigned char>(c));
      if (w && !in_word) ++words;
      in_word = w;
    }
    if (words >= 1 && words <= 4) return trim(text.substr(0, at));
    return "";
  }
  return "";
}

// "**Thread safety**: All methods …" -> "All methods …"
std::string drop_label(std::string text) {
  size_t end = std::string::npos, skip = 0;
  if (text.rfind("**", 0) == 0) {
    const size_t close = text.find("**", 2);
    if (close != std::string::npos && close < 60) {
      end = close + 2;
      if (end < text.size() && text[end] == ':') skip = 1;
      else if (close > 2 && text[close - 1] == ':') skip = 0;
      else end = std::string::npos;
    }
  }
  if (end == std::string::npos) return text;
  std::string rest = trim(text.substr(end + skip));
  return rest.size() >= 12 ? rest : text;
}

}  // namespace

std::vector<LearnedFact> parse_learned(std::string_view reply) {
  std::vector<LearnedFact> out;
  std::set<std::string> seen;
  std::string section;  // a bare "SOURCES:" line tags the lines under it
  size_t start = 0;
  while (start <= reply.size() && out.size() < 3) {
    size_t end = reply.find('\n', start);
    if (end == std::string_view::npos) end = reply.size();
    std::string line = trim(reply.substr(start, end - start));
    start = end + 1;
    if (line.empty()) continue;
    // Bullets, numbers and markup a model may add.
    while (!line.empty() && line.rfind("**", 0) != 0 &&  // bold stays: "**Label**: text"
           (line[0] == '-' || line[0] == '*' || line[0] == '#' || line[0] == ' ' || line[0] == '>' || line[0] == '\t'))
      line.erase(0, 1);
    if (!line.empty() && std::isdigit(static_cast<unsigned char>(line[0]))) {
      size_t d = 0;
      while (d < line.size() && std::isdigit(static_cast<unsigned char>(line[d]))) ++d;
      if (d < line.size() && (line[d] == '.' || line[d] == ')')) line.erase(0, d + 1);
    }
    line = trim(line);
    std::string upper;
    for (char c : line.substr(0, std::min<size_t>(line.size(), 14))) upper += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    std::string origin;
    size_t cut = 0;
    for (const char* tag : {"**USER:**", "**SOURCES:**", "**SOURCE:**", "USER:", "SOURCES:", "SOURCE:"}) {
      const std::string t(tag);
      if (upper.rfind(t, 0) == 0) {
        origin = t.find("USER") != std::string::npos ? "user" : "answer";
        cut = t.size();
        break;
      }
    }
    std::string text;
    if (!origin.empty()) {
      text = trim(line.substr(cut));
      if (text.empty() || text == "**") {  // a heading for the lines below
        section = origin;
        continue;
      }
    } else if (!section.empty()) {
      origin = section;
      text = line;
    } else {
      continue;  // not a fact line (NONE, commentary)
    }
    if (upper.rfind("NONE", 0) == 0) continue;
    while (!text.empty() && (text.front() == '"' || text.front() == ' ')) text.erase(0, 1);
    text = drop_label(text);
    while (!text.empty() && (text.front() == '"' || text.front() == '*' || text.front() == ' ')) text.erase(0, 1);
    while (!text.empty() && (text.back() == '"' || text.back() == '*' || text.back() == ' ')) text.pop_back();
    // Source markers like "[1]" aren't part of the fact.
    for (size_t b; (b = text.find('[')) != std::string::npos;) {
      const size_t e = text.find(']', b);
      if (e == std::string::npos || e - b > 4) break;
      text.erase(b, e - b + 1);
    }
    text = collapse_whitespace(text);
    for (const char* gap : {" .", " ,", " ;", " :"})
      for (size_t at; (at = text.find(gap)) != std::string::npos;) text.erase(at, 1);
    text = drop_question_tail(text);
    while (!text.empty() && (text.back() == ',' || text.back() == ';' || text.back() == ':')) text.pop_back();
    if (text.size() < 12 || text.size() > 300) continue;
    if (text == "NONE" || text.rfind("NONE", 0) == 0) continue;
    // A sentence: capital first, full stop last.
    if (std::islower(static_cast<unsigned char>(text[0]))) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    if (std::isalnum(static_cast<unsigned char>(text.back())) || text.back() == ')' || text.back() == '`') text += ".";
    const std::string norm = normal_form(text);
    if (!seen.insert(norm).second) continue;
    out.push_back({origin, text});
  }
  return out;
}

double term_coverage(std::string_view text, std::string_view reference) {
  const auto terms = query_terms(text);
  if (terms.empty()) return 0;
  const std::string ref = lowered(reference);
  size_t found = 0;
  for (const auto& t : terms)
    if (ref.find(term_stem(t)) != std::string::npos) ++found;
  return static_cast<double>(found) / static_cast<double>(terms.size());
}

std::vector<LearnedFact> vet_learned(const std::vector<LearnedFact>& facts, const std::string& user_text,
                                     const std::vector<std::string>& source_texts) {
  std::string sources;
  for (const auto& s : source_texts) sources += s + "\n";
  std::vector<LearnedFact> out;
  for (const auto& f : facts) {
    if (f.origin == "user") {
      if (term_coverage(f.text, user_text) >= 0.6) out.push_back(f);
    } else if (!source_texts.empty() && term_coverage(f.text, sources) >= 0.6) {
      out.push_back(f);
    }
  }
  return out;
}

}  // namespace locobrain_core

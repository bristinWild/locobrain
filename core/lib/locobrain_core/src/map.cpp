#include "locobrain_core/map.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <random>
#include <set>
#include <unordered_map>

#include "locobrain_core/memory.h"

namespace locobrain_core {

namespace {

using Vec = std::vector<float>;

double dot(const Vec& a, const Vec& b) {
  double d = 0;
  for (size_t k = 0; k < a.size(); ++k) d += static_cast<double>(a[k]) * b[k];
  return d;
}

void normalise(Vec& v) {
  double s = 0;
  for (float x : v) s += static_cast<double>(x) * x;
  const double n = std::sqrt(s);
  if (n > 0)
    for (auto& x : v) x = static_cast<float>(x / n);
}

// Words that say nothing about a topic: English and code filler.
const std::set<std::string>& dull_words() {
  static const std::set<std::string> w = {
      "the", "and", "for", "with", "that", "this", "from", "are", "was", "were", "you", "your", "not", "but", "can",
      "will", "its", "has", "have", "had", "all", "any", "one", "two", "use", "used", "uses", "using", "into", "out",
      "per", "via", "than", "then", "when", "what", "which", "who", "how", "why", "where", "there", "here", "also",
      "only", "each", "every", "more", "most", "some", "such", "same", "other", "new", "now", "get", "set", "see",
      "make", "made", "may", "must", "should", "would", "could", "does", "did", "done", "just", "like", "over",
      "under", "about", "after", "before", "they", "them", "their", "our", "his", "her", "him", "she", "these",
      "those", "being", "been", "because", "while", "until", "both", "either", "else", "true", "false", "null",
      "nullptr", "void", "int", "auto", "const", "static", "return", "include", "std", "string", "bool", "size",
      "struct", "class", "public", "private", "protected", "namespace", "using", "import", "export", "let", "var",
      "function", "property", "readonly", "required", "signal", "override", "virtual", "inline", "template",
      "typename", "def", "self", "none", "elif", "lambda", "pass", "break", "continue", "case", "switch", "default",
      "try", "catch", "throw", "new", "delete", "this", "char", "double", "float", "long", "short", "unsigned",
      "qstring", "qstringliteral", "qjsonobject", "qjsonarray", "qobject", "qml", "text", "value", "type", "data",
      "name", "item", "items", "list", "id", "width", "height", "color", "font", "parent", "anchors", "left", "right",
      "top", "bottom", "margin", "margins", "fill", "visible", "true", "file", "files", "line", "lines", "code",
      "http", "https", "www", "com", "org", "json", "md", "cpp", "hpp", "txt", "src", "lib", "docs", "doc",
      "test", "tests", "todo", "note", "notes", "example", "first", "last", "next", "still", "even", "well",
      "very", "much", "many", "need", "needs", "want", "way", "thing", "things", "kind", "part", "time", "day",
      "yes", "no", "it", "is", "be", "to", "of", "in", "on", "at", "by", "or", "an", "as", "if", "so", "do", "we",
      "pixelsize", "family", "layout", "fillwidth", "theme", "modeldata", "onclicked", "rectangle", "implicitheight",
      "implicitwidth", "radius", "border", "spacing", "textformat", "plaintext", "wrapmode", "elide", "accessible",
      "sans", "mono", "pixel", "button", "verticalcenter", "horizontalcenter", "nullopt", "optional", "vector",
      "uint8", "uint16", "uint32", "uint64", "int64", "int32", "size_t", "tostdstring", "fromstdstring", "qvariant",
      "qbytearray", "qlatin1string", "emit", "slot", "signals", "slots", "connect", "qdebug", "cerr", "cout",
      "endl", "printf", "echo", "else", "elif", "fi", "done", "then", "esac", "local", "export", "unset", "self",
      "args", "arg", "argv", "argc", "err", "error", "errors", "result", "results", "ok", "len", "str", "obj",
      "tmp", "foo", "bar", "baz", "license", "copyright", "apache", "mit", "version", "build", "run", "main",
  };
  return w;
}

// The words of a text worth naming a topic by.
template <typename F>
void each_word(std::string_view text, F&& f) {
  std::string w;
  auto take = [&] {
    // At least one letter: not a number, not box-drawing or other symbols.
    // Long joined words are mostly identifiers (forumerbackend, secretbytes).
    if (w.size() >= 3 && w.size() <= 12 && !dull_words().count(w) &&
        std::any_of(w.begin(), w.end(), [](char c) { return c >= 'a' && c <= 'z'; }))
      f(w);
    w.clear();
  };
  for (unsigned char c : text) {
    if (std::isalpha(c) || std::isdigit(c) || c >= 0x80) w += static_cast<char>(std::tolower(c));
    else take();
  }
  take();
}

std::string title_case(std::string w) {
  if (!w.empty() && w[0] >= 'a' && w[0] <= 'z') w[0] = static_cast<char>(w[0] - 'a' + 'A');
  return w;
}

std::string first_folder(const std::string& path) {
  const auto slash = path.find('/');
  return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

// Spherical k-means with a fixed seed (k-means++ start).
std::vector<int> cluster(const std::vector<Vec>& v, int k) {
  const size_t n = v.size();
  std::vector<int> assign(n, 0);
  if (k <= 1 || n == 0) return assign;
  std::mt19937 rng(42);
  std::vector<Vec> c;
  c.push_back(v[0]);
  std::vector<double> best(n, 2.0);
  while (static_cast<int>(c.size()) < k) {
    double total = 0;
    for (size_t i = 0; i < n; ++i) {
      best[i] = std::min(best[i], 1.0 - dot(v[i], c.back()));
      total += best[i] * best[i];
    }
    if (total <= 0) break;
    std::uniform_real_distribution<double> pick(0, total);
    double r = pick(rng);
    size_t chosen = n - 1;
    for (size_t i = 0; i < n; ++i) {
      r -= best[i] * best[i];
      if (r <= 0) {
        chosen = i;
        break;
      }
    }
    c.push_back(v[chosen]);
  }
  k = static_cast<int>(c.size());
  for (int iter = 0; iter < 30; ++iter) {
    bool moved = false;
    for (size_t i = 0; i < n; ++i) {
      int bi = 0;
      double bd = -2;
      for (int j = 0; j < k; ++j) {
        const double d = dot(v[i], c[static_cast<size_t>(j)]);
        if (d > bd) bd = d, bi = j;
      }
      if (assign[i] != bi) assign[i] = bi, moved = true;
    }
    std::vector<Vec> sum(static_cast<size_t>(k), Vec(v[0].size(), 0.0f));
    std::vector<int> count(static_cast<size_t>(k), 0);
    for (size_t i = 0; i < n; ++i) {
      auto& s = sum[static_cast<size_t>(assign[i])];
      for (size_t d = 0; d < s.size(); ++d) s[d] += v[i][d];
      ++count[static_cast<size_t>(assign[i])];
    }
    for (int j = 0; j < k; ++j) {
      if (count[static_cast<size_t>(j)] == 0) continue;  // keeps its old centre
      c[static_cast<size_t>(j)] = sum[static_cast<size_t>(j)];
      normalise(c[static_cast<size_t>(j)]);
    }
    if (!moved && iter > 0) break;
  }
  // Renumber so topics without documents disappear and the biggest is first.
  std::vector<int> size(static_cast<size_t>(k), 0);
  for (int a : assign) ++size[static_cast<size_t>(a)];
  std::vector<int> order(static_cast<size_t>(k));
  for (int j = 0; j < k; ++j) order[static_cast<size_t>(j)] = j;
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return size[static_cast<size_t>(a)] > size[static_cast<size_t>(b)]; });
  std::vector<int> remap(static_cast<size_t>(k), 0);
  for (int j = 0; j < k; ++j) remap[static_cast<size_t>(order[static_cast<size_t>(j)])] = j;
  for (auto& a : assign) a = remap[static_cast<size_t>(a)];
  return assign;
}

}  // namespace

MemoryMap build_memory_map(Store& store, const std::string& project_id, const std::string& embed_model,
                           size_t max_docs) {
  MemoryMap map;

  // ── Documents ──
  std::vector<MapDoc> docs;
  {
    auto st = store.db().prepare(
        "SELECT s.id, s.kind, s.title, s.path_or_ref, COALESCE(p.title, s.title), "
        "  (SELECT COUNT(*) FROM chunks c WHERE c.source_id = s.id) AS n, "
        "  COALESCE(s.parent_id, '') "
        "FROM sources s LEFT JOIN sources p ON p.id = s.parent_id "
        "WHERE s.project_id = ?1 AND s.kind IN ('note', 'file') AND n > 0 "
        "ORDER BY n DESC, s.path_or_ref");
    st.bind(1, project_id);
    while (st.step()) {
      MapDoc d;
      d.id = st.text(0);
      d.kind = st.text(1);
      d.label = st.text(2);
      d.path = d.kind == "file" ? st.text(3) : st.text(2);
      d.root_title = st.text(4);
      d.passages = static_cast<int>(st.integer(5));
      d.root_id = st.text(6);
      docs.push_back(std::move(d));
    }
  }
  if (docs.size() > max_docs) {
    map.hidden_docs = static_cast<int>(docs.size() - max_docs);
    docs.resize(max_docs);
  }
  if (docs.empty()) {
    map.mode = "empty";
    return map;
  }
  std::unordered_map<std::string, size_t> index;
  for (size_t i = 0; i < docs.size(); ++i) index[docs[i].id] = i;

  // ── Vectors: the mean of each document's passage vectors ──
  std::vector<Vec> vec(docs.size());
  size_t with_vectors = 0;
  if (!embed_model.empty()) {
    auto st = store.db().prepare(
        "SELECT source_id, embedding FROM chunks WHERE project_id = ?1 AND embedding_model = ?2 AND embedding IS NOT NULL");
    st.bind(1, project_id).bind(2, embed_model);
    while (st.step()) {
      auto it = index.find(st.text(0));
      if (it == index.end()) continue;
      const size_t n = st.blob_size(1) / sizeof(float);
      const auto* f = static_cast<const float*>(st.blob(1));
      Vec& v = vec[it->second];
      if (v.empty()) v.assign(n, 0.0f);
      if (v.size() != n) continue;
      for (size_t k = 0; k < n; ++k) v[k] += f[k];
    }
    for (auto& v : vec)
      if (!v.empty()) normalise(v), ++with_vectors;
  }
  const bool meaning = with_vectors >= 2 && with_vectors * 10 >= docs.size() * 6;  // most documents have vectors
  map.mode = meaning ? "meaning" : "folders";

  // ── Topics ──
  std::vector<int> topic_of(docs.size(), 0);
  int topic_count = 1;
  std::vector<std::string> fixed_labels;
  if (meaning) {
    std::vector<size_t> have;
    std::vector<Vec> pts;
    for (size_t i = 0; i < docs.size(); ++i)
      if (!vec[i].empty()) have.push_back(i), pts.push_back(vec[i]);
    const int k = std::clamp(static_cast<int>(std::lround(std::sqrt(static_cast<double>(pts.size()) / 2.5))), 1, 9);
    const auto a = cluster(pts, std::min<int>(k, static_cast<int>(pts.size())));
    topic_count = 0;
    for (size_t j = 0; j < have.size(); ++j) {
      topic_of[have[j]] = a[j];
      topic_count = std::max(topic_count, a[j] + 1);
    }
    // Documents still waiting for vectors: a topic of their own.
    if (with_vectors < docs.size()) {
      for (size_t i = 0; i < docs.size(); ++i)
        if (vec[i].empty()) topic_of[i] = topic_count;
      fixed_labels.resize(static_cast<size_t>(topic_count) + 1);
      fixed_labels[static_cast<size_t>(topic_count)] = "Not indexed yet";
      ++topic_count;
    }
  } else {
    // By first folder (notes together); the 8 biggest, the rest as "Other".
    std::map<std::string, int> size;
    auto group = [](const MapDoc& d) {
      if (d.kind == "note") return std::string("Notes");
      const std::string f = first_folder(d.path);
      return f.empty() ? d.root_title : f;
    };
    for (const auto& d : docs) ++size[group(d)];
    std::vector<std::pair<int, std::string>> order;
    for (const auto& [g, n] : size) order.push_back({-n, g});
    std::sort(order.begin(), order.end());
    std::map<std::string, int> id;
    for (size_t j = 0; j < order.size() && j < 8; ++j) id[order[j].second] = static_cast<int>(j);
    topic_count = static_cast<int>(std::min<size_t>(order.size(), 8));
    const bool other = order.size() > 8;
    for (size_t i = 0; i < docs.size(); ++i) {
      auto it = id.find(group(docs[i]));
      topic_of[i] = it != id.end() ? it->second : topic_count;
    }
    fixed_labels.resize(static_cast<size_t>(topic_count + (other ? 1 : 0)));
    for (const auto& [g, j] : id) fixed_labels[static_cast<size_t>(j)] = g;
    if (other) fixed_labels[static_cast<size_t>(topic_count)] = "Other", ++topic_count;
  }
  for (size_t i = 0; i < docs.size(); ++i) docs[i].topic = topic_of[i];
  map.topics.resize(static_cast<size_t>(topic_count));
  for (const auto& d : docs) {
    auto& t = map.topics[static_cast<size_t>(d.topic)];
    ++t.docs;
    t.passages += d.passages;
  }

  // ── Topic names: words common in the topic and rare elsewhere ──
  {
    std::vector<std::map<std::string, double>> tf(static_cast<size_t>(topic_count));
    auto st = store.db().prepare("SELECT source_id, text, heading FROM chunks WHERE project_id = ?1");
    st.bind(1, project_id);
    while (st.step()) {
      auto it = index.find(st.text(0));
      if (it == index.end()) continue;
      auto& m = tf[static_cast<size_t>(docs[it->second].topic)];
      each_word(st.text(1), [&](const std::string& w) { m[w] += 1; });
    }
    for (const auto& d : docs) {  // file and note names say a lot
      auto& m = tf[static_cast<size_t>(d.topic)];
      const auto slash = d.path.rfind('/');
      each_word(slash == std::string::npos ? d.path : d.path.substr(slash + 1), [&](const std::string& w) { m[w] += 6; });
    }
    std::map<std::string, int> spread;
    for (const auto& m : tf)
      for (const auto& [w, n] : m)
        if (n >= 2) ++spread[w];
    std::set<std::string> used;  // a word names one topic only (biggest first)
    for (int j = 0; j < topic_count; ++j) {
      std::vector<std::pair<double, std::string>> scored;
      for (const auto& [w, n] : tf[static_cast<size_t>(j)]) {
        if (n < 2) continue;
        const double idf = std::log(1.0 + static_cast<double>(topic_count) / std::max(1, spread[w]));
        scored.push_back({-n * idf, w});
      }
      std::sort(scored.begin(), scored.end());
      auto& t = map.topics[static_cast<size_t>(j)];
      for (size_t k = 0; k < scored.size() && t.terms.size() < 6; ++k) t.terms.push_back(scored[k].second);
      if (static_cast<size_t>(j) < fixed_labels.size() && !fixed_labels[static_cast<size_t>(j)].empty())
        t.label = fixed_labels[static_cast<size_t>(j)];
      else {
        std::vector<std::string> name;
        for (const auto& w : t.terms)
          if (name.size() < 2 && !used.count(w)) name.push_back(w);
        for (const auto& w : t.terms)  // all taken: allow a repeat rather than nothing
          if (name.size() < 1) name.push_back(w);
        for (const auto& w : name) used.insert(w);
        if (name.size() >= 2) t.label = title_case(name[0]) + " & " + title_case(name[1]);
        else if (!name.empty()) t.label = title_case(name[0]);
        else t.label = "Topic " + std::to_string(j + 1);
      }
    }
  }

  // ── Links: each document's two closest neighbours in meaning ──
  if (meaning) {
    std::set<std::pair<int, int>> seen;
    std::map<std::pair<int, int>, double> between;
    for (size_t i = 0; i < docs.size(); ++i) {
      if (vec[i].empty()) continue;
      std::vector<std::pair<double, size_t>> near;
      for (size_t j = 0; j < docs.size(); ++j)
        if (j != i && !vec[j].empty()) near.push_back({dot(vec[i], vec[j]), j});
      std::partial_sort(near.begin(), near.begin() + static_cast<long>(std::min<size_t>(2, near.size())), near.end(),
                        [](const auto& a, const auto& b) { return a.first > b.first; });
      for (size_t k = 0; k < near.size() && k < 2; ++k) {
        if (near[k].first < 0.55) break;
        const int a = static_cast<int>(std::min(i, near[k].second)), b = static_cast<int>(std::max(i, near[k].second));
        if (!seen.insert({a, b}).second) continue;
        map.links.push_back({a, b, std::clamp((near[k].first - 0.55) / 0.4, 0.05, 1.0), false});
        const int ta = docs[static_cast<size_t>(a)].topic, tb = docs[static_cast<size_t>(b)].topic;
        if (ta != tb) between[{std::min(ta, tb), std::max(ta, tb)}] += 1;
      }
      if (map.links.size() >= 400) break;
    }
    double most = 1;
    for (const auto& [k, n] : between) most = std::max(most, n);
    for (const auto& [k, n] : between) map.links.push_back({k.first, k.second, n / most, true});
  }

  // ── Facts: in the topic closest in meaning ──
  {
    std::vector<Vec> centre(static_cast<size_t>(topic_count));
    for (size_t i = 0; i < docs.size(); ++i) {
      if (vec[i].empty()) continue;
      auto& c = centre[static_cast<size_t>(docs[i].topic)];
      if (c.empty()) c.assign(vec[i].size(), 0.0f);
      if (c.size() == vec[i].size())
        for (size_t d = 0; d < c.size(); ++d) c[d] += vec[i][d];
    }
    for (auto& c : centre)
      if (!c.empty()) normalise(c);
    auto st = store.db().prepare(
        "SELECT id, text, embedding, embedding_model FROM facts WHERE project_id = ?1 AND status = 'active' "
        "ORDER BY created_at LIMIT 200");
    st.bind(1, project_id);
    while (st.step()) {
      MapFact f;
      f.id = st.text(0);
      f.text = st.text(1);
      if (meaning && !st.is_null(2) && st.text(3) == embed_model) {
        const size_t n = st.blob_size(2) / sizeof(float);
        Vec v(static_cast<const float*>(st.blob(2)), static_cast<const float*>(st.blob(2)) + n);
        double best = -2;
        for (int j = 0; j < topic_count; ++j) {
          const auto& c = centre[static_cast<size_t>(j)];
          if (c.size() != n) continue;
          const double d = dot(v, c);
          if (d > best) best = d, f.topic = j;
        }
      }
      map.facts.push_back(std::move(f));
    }
  }

  // ── Layout ──
  std::vector<int> fact_count(static_cast<size_t>(topic_count), 0);
  for (const auto& f : map.facts) ++fact_count[static_cast<size_t>(f.topic)];
  for (int j = 0; j < topic_count; ++j) {
    auto& t = map.topics[static_cast<size_t>(j)];
    t.r = 70 + 26 * std::sqrt(static_cast<double>(t.docs + fact_count[static_cast<size_t>(j)]));
  }
  // Topics: start on a circle (biggest first), then push apart and pull
  // linked ones together.
  const double ring = 140 + 60 * topic_count;
  for (int j = 0; j < topic_count; ++j) {
    auto& t = map.topics[static_cast<size_t>(j)];
    constexpr double kPi = 3.14159265358979323846;
    const double angle = 2 * kPi * j / std::max(1, topic_count) - kPi / 2;
    t.x = (topic_count == 1 ? 0 : ring * std::cos(angle));
    t.y = (topic_count == 1 ? 0 : ring * 0.62 * std::sin(angle));
  }
  for (int iter = 0; iter < 500; ++iter) {
    std::vector<std::pair<double, double>> force(static_cast<size_t>(topic_count), {0, 0});
    for (int a = 0; a < topic_count; ++a)
      for (int b = a + 1; b < topic_count; ++b) {
        auto& ta = map.topics[static_cast<size_t>(a)];
        auto& tb = map.topics[static_cast<size_t>(b)];
        double dx = tb.x - ta.x, dy = tb.y - ta.y;
        double dist = std::sqrt(dx * dx + dy * dy);
        if (dist < 1e-6) dx = 1, dy = 0, dist = 1;
        const double want = ta.r + tb.r + 60;
        if (dist < want) {
          const double push = (want - dist) * 0.5;
          force[static_cast<size_t>(a)].first -= dx / dist * push;
          force[static_cast<size_t>(a)].second -= dy / dist * push;
          force[static_cast<size_t>(b)].first += dx / dist * push;
          force[static_cast<size_t>(b)].second += dy / dist * push;
        }
      }
    for (const auto& l : map.links) {
      if (!l.topics) continue;
      auto& ta = map.topics[static_cast<size_t>(l.a)];
      auto& tb = map.topics[static_cast<size_t>(l.b)];
      const double dx = tb.x - ta.x, dy = tb.y - ta.y;
      const double pull = 0.01 * l.weight;
      force[static_cast<size_t>(l.a)].first += dx * pull;
      force[static_cast<size_t>(l.a)].second += dy * pull;
      force[static_cast<size_t>(l.b)].first -= dx * pull;
      force[static_cast<size_t>(l.b)].second -= dy * pull;
    }
    for (int j = 0; j < topic_count; ++j) {  // a little gravity, wider than tall
      auto& t = map.topics[static_cast<size_t>(j)];
      force[static_cast<size_t>(j)].first -= t.x * 0.004;
      force[static_cast<size_t>(j)].second -= t.y * 0.012;
      t.x += force[static_cast<size_t>(j)].first;
      t.y += force[static_cast<size_t>(j)].second;
    }
  }
  // Documents (then facts) inside their topic, biggest innermost, on a
  // sunflower spiral around the name.
  std::vector<int> placed(static_cast<size_t>(topic_count), 0);
  auto place = [&](int topic, double& x, double& y) {
    const auto& t = map.topics[static_cast<size_t>(topic)];
    const int n = t.docs + fact_count[static_cast<size_t>(topic)];
    const int i = placed[static_cast<size_t>(topic)]++;
    // A ring: the middle is left for the topic's name.
    const double rad = t.r * (0.40 + 0.42 * std::sqrt((i + 0.5) / std::max(1, n)));
    const double ang = i * 2.399963229728653;  // the golden angle
    x = t.x + rad * std::cos(ang);
    y = t.y + rad * std::sin(ang);
  };
  for (auto& d : docs) {
    d.r = std::min(22.0, 5 + 2.2 * std::sqrt(static_cast<double>(d.passages)));
    place(d.topic, d.x, d.y);
  }
  for (auto& f : map.facts) place(f.topic, f.x, f.y);

  // Into positive coordinates with a margin.
  double minx = 1e18, miny = 1e18, maxx = -1e18, maxy = -1e18;
  for (const auto& t : map.topics) {
    minx = std::min(minx, t.x - t.r), maxx = std::max(maxx, t.x + t.r);
    miny = std::min(miny, t.y - t.r), maxy = std::max(maxy, t.y + t.r);
  }
  const double m = 60;
  auto shift = [&](double& x, double& y) { x = x - minx + m, y = y - miny + m; };
  for (auto& t : map.topics) shift(t.x, t.y);
  for (auto& d : docs) shift(d.x, d.y);
  for (auto& f : map.facts) shift(f.x, f.y);
  map.width = maxx - minx + 2 * m;
  map.height = maxy - miny + 2 * m;
  map.docs = std::move(docs);
  return map;
}

}  // namespace locobrain_core

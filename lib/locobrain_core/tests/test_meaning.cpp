// Meaning search (2.2): the Ollama client against a fake server on a local
// socket, embeddings storage, vector search and fusion.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <string>
#include <thread>

#include "check.h"
#include "locobrain_core/memory.h"
#include "locobrain_core/ollama.h"
#include "locobrain_core/store.h"
#include "locobrain_core/turns.h"

using namespace locobrain_core;

namespace {

// Answers each connection with handler(request) and closes it.
struct FakeServer {
  int fd = -1;
  int port = 0;
  std::thread thread;
  std::atomic<bool> stop{false};
  std::function<std::string(const std::string&)> handler;
  std::string last_request;

  explicit FakeServer(std::function<std::string(const std::string&)> h) : handler(std::move(h)) {
    fd = ::socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = 0;
    ::bind(fd, reinterpret_cast<sockaddr*>(&sa), sizeof sa);
    socklen_t len = sizeof sa;
    ::getsockname(fd, reinterpret_cast<sockaddr*>(&sa), &len);
    port = ntohs(sa.sin_port);
    ::listen(fd, 8);
    thread = std::thread([this] {
      while (!stop) {
        const int c = ::accept(fd, nullptr, nullptr);
        if (c < 0) break;
        std::string req;
        char buf[4096];
        // Read headers, then the body by Content-Length.
        while (req.find("\r\n\r\n") == std::string::npos) {
          const ssize_t n = ::recv(c, buf, sizeof buf, 0);
          if (n <= 0) break;
          req.append(buf, static_cast<size_t>(n));
        }
        const auto he = req.find("\r\n\r\n");
        const auto cl = req.find("Content-Length: ");
        if (he != std::string::npos && cl != std::string::npos) {
          const size_t want = std::strtoul(req.c_str() + cl + 16, nullptr, 10);
          while (req.size() < he + 4 + want) {
            const ssize_t n = ::recv(c, buf, sizeof buf, 0);
            if (n <= 0) break;
            req.append(buf, static_cast<size_t>(n));
          }
        }
        last_request = req;
        const std::string reply = handler(req);
        if (reply != "HANG") {
          size_t sent = 0;
          while (sent < reply.size()) {
            const ssize_t n = ::send(c, reply.data() + sent, reply.size() - sent, 0);
            if (n <= 0) break;
            sent += static_cast<size_t>(n);
          }
        } else {
          while (!stop) ::usleep(10000);
        }
        ::close(c);
      }
    });
  }
  ~FakeServer() {
    stop = true;
    ::shutdown(fd, SHUT_RDWR);
    ::close(fd);
    if (thread.joinable()) thread.join();
  }
  std::string address() const { return "127.0.0.1:" + std::to_string(port); }
};

std::string http(const std::string& body, bool chunked = false, int status = 200) {
  std::string head = "HTTP/1.1 " + std::to_string(status) + " OK\r\nContent-Type: application/json\r\n";
  if (!chunked) return head + "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
  std::string out = head + "Transfer-Encoding: chunked\r\n\r\n";
  for (size_t i = 0; i < body.size(); i += 7) {
    const std::string part = body.substr(i, 7);
    char hex[16];
    std::snprintf(hex, sizeof hex, "%zx", part.size());
    out += std::string(hex) + "\r\n" + part + "\r\n";
  }
  return out + "0\r\n\r\n";
}

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

void test_parsing() {
  auto names = parse_model_names(R"({"models":[{"name":"qwen2.5:3b","model":"qwen2.5:3b","details":{"family":"qwen2"}},
                                   {"name": "nomic-embed-text:latest","model":"nomic-embed-text:latest"}]})");
  CHECK_EQ(names.size(), size_t(2));
  CHECK_EQ(names[1], std::string("nomic-embed-text:latest"));
  CHECK(parse_model_names("{}").empty());

  auto e = parse_embeddings(R"({"model":"m","embeddings":[[0.5,-1.25e-1, 3],[1E2,0.0,-0]],"total_duration":5})");
  CHECK_EQ(e.size(), size_t(2));
  CHECK(e[0].size() == 3 && e[0][0] == 0.5f && e[0][1] == -0.125f && e[0][2] == 3.0f);
  CHECK(e[1][0] == 100.0f);
  CHECK(parse_embeddings(R"({"embeddings":[[0.5,"x"]]})").empty());
  CHECK(parse_embeddings(R"({"embeddings":[[0.5,0.1)").empty());   // truncated
  CHECK(parse_embeddings(R"({"error":"model not found"})").empty());
  CHECK(parse_embeddings(R"({"embeddings":[[]]})").empty());

  CHECK_EQ(*pick_embedding_model({"qwen2.5:3b", "all-minilm:latest", "nomic-embed-text:latest"}),
           std::string("nomic-embed-text:latest"));
  CHECK_EQ(*pick_embedding_model({"library/mxbai-embed-large:335m"}), std::string("library/mxbai-embed-large:335m"));
  CHECK(!pick_embedding_model({"qwen2.5:3b", "llama3.2:3b"}));
  CHECK_EQ(passage_input("nomic-embed-text:latest", "README.md", "Hello"), std::string("search_document: README.md\nHello"));
  CHECK_EQ(query_input("nomic-embed-text:latest", "Why?"), std::string("search_query: Why?"));
  CHECK_EQ(query_input("all-minilm", "Why?"), std::string("Why?"));

  // OLLAMA_HOST: only addresses on this computer are used.
  ::setenv("OLLAMA_HOST", "0.0.0.0:11500", 1);
  CHECK_EQ(ollama_address(), std::string("127.0.0.1:11500"));
  ::setenv("OLLAMA_HOST", "http://localhost:11434/", 1);
  CHECK_EQ(ollama_address(), std::string("127.0.0.1:11434"));
  ::setenv("OLLAMA_HOST", "192.168.1.20:11434", 1);
  CHECK_EQ(ollama_address(), std::string("127.0.0.1:11434"));
  ::setenv("OLLAMA_HOST", "evil.example.com", 1);
  CHECK_EQ(ollama_address(), std::string("127.0.0.1:11434"));
  ::unsetenv("OLLAMA_HOST");
  CHECK_EQ(ollama_address(), std::string("127.0.0.1:11434"));
}

void test_http() {
  const std::string tags = R"({"models":[{"name":"nomic-embed-text:latest"}]})";
  {
    FakeServer srv([&](const std::string&) { return http(tags); });
    auto r = http_request(srv.address(), "GET", "/api/tags", "", 2000);
    CHECK_EQ(r.status, 200);
    CHECK_EQ(r.body, tags);
    CHECK(contains(srv.last_request, "GET /api/tags HTTP/1.1"));
  }
  {
    FakeServer srv([&](const std::string&) { return http(tags, true); });  // chunked
    auto r = http_request(srv.address(), "GET", "/api/tags", "", 2000);
    CHECK_EQ(r.status, 200);
    CHECK_EQ(r.body, tags);
  }
  {
    FakeServer srv([&](const std::string&) { return "HTTP/1.1 200 OK\r\nContent-Length: 50\r\n\r\nshort"; });
    auto r = http_request(srv.address(), "GET", "/", "", 2000);
    CHECK_EQ(r.status, 0);  // cut short
  }
  {
    FakeServer srv([&](const std::string&) { return std::string("HANG"); });
    auto r = http_request(srv.address(), "GET", "/", "", 300);
    CHECK_EQ(r.status, 0);
    CHECK(contains(r.error, "timed out"));
  }
  {
    FakeServer srv([&](const std::string&) { return std::string("HANG"); });
    std::atomic<bool> cancel{false};
    std::thread later([&] { ::usleep(150000); cancel = true; });
    const auto t0 = std::chrono::steady_clock::now();
    auto r = http_request(srv.address(), "GET", "/", "", 30000, &cancel);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    later.join();
    CHECK_EQ(r.error, std::string("cancelled"));
    CHECK(ms < 1000);  // not the 30 s timeout
  }
  // Refused (nothing listening) and non-loopback addresses.
  {
    int port;
    {
      FakeServer srv([&](const std::string&) { return http("{}"); });
      port = srv.port;
    }
    auto r = http_request("127.0.0.1:" + std::to_string(port), "GET", "/", "", 1000);
    CHECK_EQ(r.status, 0);
  }
  CHECK(contains(http_request("10.0.0.1:11434", "GET", "/", "", 100).error, "only this computer"));
  CHECK(contains(http_request("example.com:80", "GET", "/", "", 100).error, "only this computer"));

  // Ollama client.
  {
    FakeServer srv([&](const std::string& req) {
      if (contains(req, "/api/tags")) return http(tags);
      return http(R"({"model":"nomic-embed-text:latest","embeddings":[[1,0],[0,1]]})", true);
    });
    Ollama o(srv.address());
    std::string err;
    auto m = o.models(&err);
    CHECK(m && m->size() == 1);
    auto v = o.embed("nomic-embed-text:latest", {"a \"quoted\"\nline", "b"}, &err);
    CHECK(v && v->size() == 2 && (*v)[1][1] == 1.0f);
    CHECK(contains(srv.last_request, "\"input\":[\"a \\\"quoted\\\"\\nline\",\"b\"]"));
    CHECK(contains(srv.last_request, "\"model\":\"nomic-embed-text:latest\""));
    // Count mismatch is an error.
    auto bad = o.embed("nomic-embed-text:latest", {"only one"}, &err);
    CHECK(!bad);
  }
  {
    FakeServer srv([&](const std::string&) { return http(R"({"error":"model not found"})", false, 404); });
    std::string err;
    CHECK(!Ollama(srv.address()).embed("x", {"a"}, &err));
    CHECK_EQ(err, std::string("model not found in Ollama"));
  }
}

struct FakeClock {
  int64_t t = 1'000'000;
  Store::Clock fn() {
    return [this] { return t; };
  }
};

void test_vectors() {
  FakeClock clock;
  Store s(":memory:", clock.fn());
  auto p = s.create_project("Forumer");
  auto other = s.create_project("Other");
  add_note(s, p.id, "Gossip", "Messages reach peers through Logos Delivery relay.");  // no shared words below
  add_note(s, p.id, "Payments", "Private payments were dropped.");
  add_note(s, other.id, "Elsewhere", "Something else entirely.");

  const std::string model = "nomic-embed-text:latest";
  auto pending = passages_to_embed(s, model, 100);
  CHECK_EQ(pending.size(), size_t(3));
  CHECK_EQ(embedding_progress(s, model).total, int64_t(3));
  CHECK_EQ(embedding_progress(s, model).done, int64_t(0));
  CHECK(!has_embeddings(s, p.id, model));

  // Fake 3-d meaning: gossip ~ (1,0,0), payments ~ (0,1,0), elsewhere ~ (1,0,0).
  for (const auto& pp : pending) {
    std::vector<float> v = {0, 0, 0};
    if (contains(pp.text, "Delivery") || contains(pp.text, "else")) v = {2, 0, 0.2f};  // normalised on store
    else v = {0, 3, 0};
    store_embedding(s, pp.id, model, v);
  }
  CHECK(passages_to_embed(s, model, 100).empty());
  CHECK_EQ(embedding_progress(s, model).done, int64_t(3));
  CHECK(has_embeddings(s, p.id, model));
  // Another model: everything is pending again for it.
  CHECK_EQ(passages_to_embed(s, "all-minilm", 100).size(), size_t(3));

  QueryVector q{model, {1, 0, 0}, 0.45f};
  auto hits = vector_search(s, p.id, q);
  CHECK_EQ(hits.size(), size_t(1));             // project-scoped, above the floor
  CHECK_EQ(hits[0].path, std::string("Gossip"));
  CHECK(hits[0].score < -0.9);
  QueryVector wrong_model{"all-minilm", {1, 0, 0}, 0.1f};
  CHECK(vector_search(s, p.id, wrong_model).empty());
  QueryVector wrong_dim{model, {1, 0}, 0.1f};
  CHECK(vector_search(s, p.id, wrong_dim).empty());

  // Hybrid: a question with no shared words still finds the passage.
  CHECK(search(s, p.id, "how do posts get to other people").empty());
  auto both = search_hybrid(s, p.id, "how do posts get to other people", &q);
  CHECK(!both.empty() && both[0].path == "Gossip");
  // Without a vector it is keyword search.
  CHECK_EQ(search_hybrid(s, p.id, "payments dropped", nullptr).size(), size_t(1));

  // A turn uses it, and records it as a citation.
  auto c = s.create_conversation(p.id);
  CHECK(worth_meaning_search("how do posts get to other people"));
  CHECK(!worth_meaning_search("hi"));
  auto t = start_turn(s, c.id, "how do posts get to other people", "m", 3000, &q);
  CHECK_EQ(t.passages, size_t(1));
  CHECK(contains(t.assistant.citations, "Gossip"));
  s.update_message(t.assistant.id, "Through Delivery.", "complete");
  CHECK_EQ(*retry_question(s, t.assistant.id), std::string("how do posts get to other people"));
  CHECK_EQ(memory_query(s, c.id, "and why?"), std::string("how do posts get to other people\nand why?"));
  CHECK_EQ(memory_query(s, c.id, "what about payments today"), std::string("what about payments today"));

  // Editing a note re-splits it: its new passages wait for embeddings.
  auto list = list_sources(s, p.id);
  for (const auto& src : list)
    if (src.title == "Payments") update_note(s, src.id, "Payments", "Payments came back in 0.3.");
  CHECK_EQ(passages_to_embed(s, model, 100).size(), size_t(1));
}

void test_fuse() {
  auto hit = [](int64_t id) {
    SearchHit h;
    h.passage_id = id;
    return h;
  };
  // 2 is second in both lists: it beats 1 (first in one) and 3 (first in the other).
  auto fused = fuse({hit(1), hit(2), hit(4)}, {hit(3), hit(2)}, 10);
  CHECK_EQ(fused.size(), size_t(4));
  CHECK_EQ(fused[0].passage_id, int64_t(2));
  CHECK(fused[0].score < fused[1].score);
  CHECK_EQ(fuse({hit(1)}, {}, 10).size(), size_t(1));
  CHECK_EQ(fuse({hit(1), hit(2), hit(3)}, {hit(4)}, 2).size(), size_t(2));
}

}  // namespace

void test_meaning() {
  test_parsing();
  test_http();
  test_vectors();
  test_fuse();
}

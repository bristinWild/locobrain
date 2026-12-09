#include "locobrain_core/ollama.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "locobrain_core/text.h"

namespace locobrain_core {

namespace {

using Clock = std::chrono::steady_clock;

int ms_left(Clock::time_point deadline) {
  const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
  return left > 0 ? static_cast<int>(left) : 0;
}

// poll() in 100 ms slices so `cancel` is noticed; >0 ready, 0 timeout, -1
// cancelled or error.
int wait_for(int fd, short events, Clock::time_point deadline, const std::atomic<bool>* cancel) {
  while (true) {
    if (cancel && cancel->load()) return -1;
    const int left = ms_left(deadline);
    if (left <= 0) return 0;
    pollfd p{fd, events, 0};
    const int r = ::poll(&p, 1, left < 100 ? left : 100);
    if (r > 0) return r;
    if (r < 0 && errno != EINTR) return -1;
  }
}

struct Address {
  bool v6 = false;
  int port = 0;
};

// "127.0.0.1:11434" / "[::1]:11434" → loopback address; nullopt otherwise.
std::optional<Address> parse_loopback(const std::string& address) {
  std::string host, port;
  if (!address.empty() && address[0] == '[') {
    const auto close = address.find(']');
    if (close == std::string::npos) return std::nullopt;
    host = address.substr(1, close - 1);
    if (close + 1 < address.size() && address[close + 1] == ':') port = address.substr(close + 2);
  } else {
    const auto colon = address.rfind(':');
    host = colon == std::string::npos ? address : address.substr(0, colon);
    if (colon != std::string::npos) port = address.substr(colon + 1);
  }
  Address a;
  if (host == "127.0.0.1") a.v6 = false;
  else if (host == "::1") a.v6 = true;
  else return std::nullopt;
  if (port.empty() || port.size() > 5) return std::nullopt;
  for (char c : port)
    if (!std::isdigit(static_cast<unsigned char>(c))) return std::nullopt;
  a.port = std::atoi(port.c_str());
  if (a.port <= 0 || a.port > 65535) return std::nullopt;
  return a;
}

int open_socket(const Address& a, Clock::time_point deadline, std::string* error, const std::atomic<bool>* cancel) {
  const int fd = ::socket(a.v6 ? AF_INET6 : AF_INET, SOCK_STREAM, 0);
  if (fd < 0) {
    *error = "couldn't create a socket";
    return -1;
  }
#ifdef SO_NOSIGPIPE
  int one = 1;
  ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
  ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  int rc;
  if (a.v6) {
    sockaddr_in6 sa{};
    sa.sin6_family = AF_INET6;
    sa.sin6_port = htons(static_cast<uint16_t>(a.port));
    sa.sin6_addr = in6addr_loopback;
    rc = ::connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof sa);
  } else {
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(static_cast<uint16_t>(a.port));
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    rc = ::connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof sa);
  }
  if (rc != 0 && errno != EINPROGRESS) {
    *error = errno == ECONNREFUSED ? "connection refused (is Ollama running?)" : "couldn't connect";
    ::close(fd);
    return -1;
  }
  if (rc != 0) {
    const int w = wait_for(fd, POLLOUT, deadline, cancel);
    if (w <= 0) {
      *error = w == 0 ? "timed out connecting" : "cancelled";
      ::close(fd);
      return -1;
    }
    int err = 0;
    socklen_t len = sizeof err;
    ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
    if (err != 0) {
      *error = err == ECONNREFUSED ? "connection refused (is Ollama running?)" : "couldn't connect";
      ::close(fd);
      return -1;
    }
  }
  return fd;
}

bool send_all(int fd, const std::string& data, Clock::time_point deadline, std::string* error,
              const std::atomic<bool>* cancel) {
  size_t sent = 0;
  while (sent < data.size()) {
    const int w = wait_for(fd, POLLOUT, deadline, cancel);
    if (w <= 0) {
      *error = w == 0 ? "timed out sending" : "cancelled";
      return false;
    }
#ifdef MSG_NOSIGNAL
    const ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
#else
    const ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, 0);
#endif
    if (n < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
      *error = "connection lost while sending";
      return false;
    }
    sent += static_cast<size_t>(n);
  }
  return true;
}

std::string lower(std::string s) {
  for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// Decodes a chunked body; nullopt if malformed or incomplete.
std::optional<std::string> dechunk(std::string_view in) {
  std::string out;
  size_t pos = 0;
  while (true) {
    const size_t eol = in.find("\r\n", pos);
    if (eol == std::string_view::npos) return std::nullopt;
    std::string size_hex(in.substr(pos, eol - pos));
    const auto semi = size_hex.find(';');
    if (semi != std::string::npos) size_hex.resize(semi);
    if (size_hex.empty() || size_hex.size() > 12) return std::nullopt;
    size_t size = 0;
    for (char c : size_hex) {
      const int v = std::isdigit(static_cast<unsigned char>(c)) ? c - '0'
                    : (c >= 'a' && c <= 'f')                     ? c - 'a' + 10
                    : (c >= 'A' && c <= 'F')                     ? c - 'A' + 10
                                                                 : -1;
      if (v < 0) return std::nullopt;
      size = size * 16 + static_cast<size_t>(v);
    }
    pos = eol + 2;
    if (size == 0) return out;
    if (pos + size + 2 > in.size()) return std::nullopt;
    out.append(in.substr(pos, size));
    pos += size + 2;
  }
}

// A JSON number at s[i] (locale-independent; strtod would follow the
// process locale, which Qt sets from the environment).
bool parse_number(std::string_view s, size_t& i, double& out) {
  bool neg = false;
  if (i < s.size() && (s[i] == '-' || s[i] == '+')) neg = s[i++] == '-';
  double mantissa = 0;
  int digits = 0, exp10 = 0;
  bool any_digit = false;
  while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
    any_digit = true;
    if (digits < 18) mantissa = mantissa * 10 + (s[i] - '0'), ++digits;
    else ++exp10;
    ++i;
  }
  if (i < s.size() && s[i] == '.') {
    ++i;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
      any_digit = true;
      if (digits < 18) mantissa = mantissa * 10 + (s[i] - '0'), ++digits, --exp10;
      ++i;
    }
  }
  if (!any_digit) return false;
  if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
    ++i;
    bool eneg = false;
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) eneg = s[i++] == '-';
    int e = 0;
    bool any = false;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
      if (e < 1000) e = e * 10 + (s[i] - '0');
      ++i;
      any = true;
    }
    if (!any) return false;
    exp10 += eneg ? -e : e;
  }
  out = mantissa * std::pow(10.0, exp10);
  if (neg) out = -out;
  return std::isfinite(out);
}

void skip_ws(std::string_view s, size_t& i) {
  while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) ++i;
}

// The position just after "key": (and spaces) at the top level of an object,
// searched simply (Ollama's replies don't nest the keys we read).
size_t find_key(std::string_view json, std::string_view key) {
  const std::string quoted = "\"" + std::string(key) + "\"";
  size_t at = json.find(quoted);
  while (at != std::string_view::npos) {
    size_t i = at + quoted.size();
    skip_ws(json, i);
    if (i < json.size() && json[i] == ':') {
      ++i;
      skip_ws(json, i);
      return i;
    }
    at = json.find(quoted, at + 1);
  }
  return std::string_view::npos;
}

void append_utf8(std::string& out, uint32_t cp) {
  if (cp < 0x80) out += static_cast<char>(cp);
  else if (cp < 0x800) {
    out += static_cast<char>(0xC0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += static_cast<char>(0xE0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
}

std::optional<uint32_t> hex4(std::string_view s, size_t at) {
  if (at + 4 > s.size()) return std::nullopt;
  uint32_t v = 0;
  for (size_t k = at; k < at + 4; ++k) {
    const char c = s[k];
    v <<= 4;
    if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
    else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
    else return std::nullopt;
  }
  return v;
}

// A JSON string at s[i] (i on the opening quote), escapes decoded.
std::optional<std::string> parse_string(std::string_view s, size_t& i) {
  if (i >= s.size() || s[i] != '"') return std::nullopt;
  ++i;
  std::string out;
  while (i < s.size() && s[i] != '"') {
    if (s[i] != '\\') {
      out += s[i++];
      continue;
    }
    if (i + 1 >= s.size()) return std::nullopt;
    const char e = s[i + 1];
    i += 2;
    switch (e) {
      case 'n': out += '\n'; break;
      case 't': out += '\t'; break;
      case 'r': out += '\r'; break;
      case 'b': out += '\b'; break;
      case 'f': out += '\f'; break;
      case 'u': {
        auto cp = hex4(s, i);
        if (!cp) return std::nullopt;
        i += 4;
        if (*cp >= 0xD800 && *cp <= 0xDBFF && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
          auto lo = hex4(s, i + 2);
          if (lo && *lo >= 0xDC00 && *lo <= 0xDFFF) {
            *cp = 0x10000 + ((*cp - 0xD800) << 10) + (*lo - 0xDC00);
            i += 6;
          }
        }
        if (*cp >= 0xD800 && *cp <= 0xDFFF) *cp = 0xFFFD;  // a lone surrogate
        append_utf8(out, *cp);
        break;
      }
      default: out += e;  // \" \\ \/
    }
  }
  if (i >= s.size()) return std::nullopt;
  ++i;
  return out;
}

bool starts_with(std::string_view s, std::string_view p) { return s.size() >= p.size() && s.substr(0, p.size()) == p; }

// "nomic-embed-text:latest" → "nomic-embed-text"
std::string base_name(const std::string& model) {
  std::string b = model;
  const auto colon = b.find(':');
  if (colon != std::string::npos) b.resize(colon);
  const auto slash = b.rfind('/');
  if (slash != std::string::npos) b = b.substr(slash + 1);
  return lower(b);
}

}  // namespace

namespace {
std::mutex g_address_mx;
std::string g_address;   // from the settings file; "" = not set
}  // namespace

void set_ollama_address(const std::string& address) {
  std::lock_guard<std::mutex> lock(g_address_mx);
  g_address = trim(address);
}

std::string ollama_address() {
  std::string v;
  {
    std::lock_guard<std::mutex> lock(g_address_mx);
    v = g_address;
  }
  if (v.empty()) {
    const char* env = std::getenv("OLLAMA_HOST");
    v = env ? trim(env) : "";
  }
  if (starts_with(v, "http://")) v = v.substr(7);
  while (!v.empty() && v.back() == '/') v.pop_back();
  if (v.empty()) return "127.0.0.1:11434";
  std::string host = v, port = "11434";
  if (v[0] == '[') {
    const auto close = v.find(']');
    if (close != std::string::npos) {
      host = v.substr(1, close - 1);
      if (close + 2 < v.size() && v[close + 1] == ':') port = v.substr(close + 2);
    }
  } else if (const auto colon = v.rfind(':'); colon != std::string::npos) {
    host = v.substr(0, colon);
    port = v.substr(colon + 1);
  }
  if (host == "::1") return "[::1]:" + port;
  if (host == "127.0.0.1" || host == "localhost" || host == "0.0.0.0" || host.empty()) {
    if (parse_loopback("127.0.0.1:" + port)) return "127.0.0.1:" + port;
  }
  return "127.0.0.1:11434";  // not this computer: ignored
}

HttpReply http_request(const std::string& address, const std::string& method, const std::string& path,
                       const std::string& body, int timeout_ms, const std::atomic<bool>* cancel) {
  HttpReply reply;
  const auto addr = parse_loopback(address);
  if (!addr) {
    reply.error = "only this computer's Ollama is used";
    return reply;
  }
  const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
  const int fd = open_socket(*addr, deadline, &reply.error, cancel);
  if (fd < 0) return reply;

  std::string req = method + " " + path + " HTTP/1.1\r\nHost: " + address +
                    "\r\nUser-Agent: LocoBrain\r\nAccept: application/json\r\nConnection: close\r\n";
  if (!body.empty() || method == "POST")
    req += "Content-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\n";
  req += "\r\n";
  req += body;
  if (!send_all(fd, req, deadline, &reply.error, cancel)) {
    ::close(fd);
    return reply;
  }

  std::string raw;
  constexpr size_t kMaxReply = 64 * 1024 * 1024;
  char buf[16384];
  while (true) {
    const int pr = wait_for(fd, POLLIN, deadline, cancel);
    if (pr <= 0) {
      reply.error = pr == 0 ? "timed out waiting for Ollama" : "cancelled";
      ::close(fd);
      return reply;
    }
    const ssize_t n = ::recv(fd, buf, sizeof buf, 0);
    if (n < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
      reply.error = "connection lost";
      ::close(fd);
      return reply;
    }
    if (n == 0) break;
    raw.append(buf, static_cast<size_t>(n));
    if (raw.size() > kMaxReply) {
      reply.error = "reply too large";
      ::close(fd);
      return reply;
    }
  }
  ::close(fd);

  const auto head_end = raw.find("\r\n\r\n");
  if (head_end == std::string::npos || !starts_with(raw, "HTTP/1.")) {
    reply.error = "not an HTTP reply";
    return reply;
  }
  const std::string head = lower(raw.substr(0, head_end));
  const auto sp = head.find(' ');
  reply.status = sp == std::string::npos ? 0 : std::atoi(head.c_str() + sp + 1);
  std::string_view rest(raw);
  rest.remove_prefix(head_end + 4);
  if (head.find("\r\ntransfer-encoding: chunked") != std::string::npos) {
    auto decoded = dechunk(rest);
    if (!decoded) {
      reply.status = 0;
      reply.error = "incomplete reply";
      return reply;
    }
    reply.body = std::move(*decoded);
  } else {
    reply.body.assign(rest);
    const auto cl = head.find("\r\ncontent-length:");
    if (cl != std::string::npos) {
      const size_t want = static_cast<size_t>(std::strtoull(head.c_str() + cl + 17, nullptr, 10));
      if (reply.body.size() < want) {
        reply.status = 0;
        reply.error = "incomplete reply";
        return reply;
      }
      reply.body.resize(want);
    }
  }
  return reply;
}

std::vector<std::string> parse_model_names(std::string_view json) {
  std::vector<std::string> out;
  size_t from = 0;
  const std::string key = "\"name\"";
  while ((from = json.find(key, from)) != std::string_view::npos) {
    size_t i = from + key.size();
    skip_ws(json, i);
    if (i < json.size() && json[i] == ':') {
      ++i;
      skip_ws(json, i);
      if (auto s = parse_string(json, i)) out.push_back(*s);
    }
    from = i > from ? i : from + 1;
  }
  return out;
}

std::vector<std::vector<float>> parse_embeddings(std::string_view json) {
  std::vector<std::vector<float>> out;
  size_t i = find_key(json, "embeddings");
  if (i == std::string_view::npos || i >= json.size() || json[i] != '[') return {};
  ++i;
  while (true) {
    skip_ws(json, i);
    if (i >= json.size()) return {};
    if (json[i] == ']') return out;
    if (json[i] == ',') {
      ++i;
      continue;
    }
    if (json[i] != '[') return {};
    ++i;
    std::vector<float> v;
    while (true) {
      skip_ws(json, i);
      if (i >= json.size()) return {};
      if (json[i] == ']') {
        ++i;
        break;
      }
      if (json[i] == ',') {
        ++i;
        continue;
      }
      double d;
      if (!parse_number(json, i, d)) return {};
      v.push_back(static_cast<float>(d));
    }
    if (v.empty()) return {};
    out.push_back(std::move(v));
  }
}

std::optional<std::string> pick_embedding_model(const std::vector<std::string>& installed) {
  static const char* const preferred[] = {"nomic-embed-text", "mxbai-embed-large", "bge-m3",
                                          "snowflake-arctic-embed2", "snowflake-arctic-embed", "embeddinggemma",
                                          "all-minilm"};
  for (const char* want : preferred)
    for (const auto& m : installed)
      if (base_name(m) == want) return m;
  return std::nullopt;
}

std::string passage_input(const std::string& model, const std::string& heading, const std::string& text) {
  const std::string body = heading.empty() ? text : heading + "\n" + text;
  const std::string b = base_name(model);
  if (b == "nomic-embed-text") return "search_document: " + body;
  if (b == "embeddinggemma") return "title: none | text: " + body;
  return body;
}

std::string query_input(const std::string& model, const std::string& question) {
  const std::string b = base_name(model);
  if (b == "nomic-embed-text") return "search_query: " + question;
  if (b == "mxbai-embed-large") return "Represent this sentence for searching relevant passages: " + question;
  if (b == "embeddinggemma") return "task: search result | query: " + question;
  return question;
}

float similarity_floor(const std::string& model) {
  const std::string b = base_name(model);
  if (b == "nomic-embed-text") return 0.45f;
  if (b == "all-minilm") return 0.30f;
  return 0.40f;
}

std::optional<std::vector<std::string>> Ollama::models(std::string* error, int timeout_ms,
                                                       const std::atomic<bool>* cancel) const {
  const auto r = http_request(address_, "GET", "/api/tags", "", timeout_ms, cancel);
  if (r.status != 200) {
    if (error) *error = r.status ? "Ollama answered " + std::to_string(r.status) : r.error;
    return std::nullopt;
  }
  return parse_model_names(r.body);
}

std::optional<std::vector<std::vector<float>>> Ollama::embed(const std::string& model,
                                                             const std::vector<std::string>& inputs,
                                                             std::string* error, int timeout_ms,
                                                             const std::atomic<bool>* cancel) const {
  std::string body = "{\"model\":" + json_quote(model) + ",\"truncate\":true,\"keep_alive\":\"10m\",\"input\":[";
  for (size_t k = 0; k < inputs.size(); ++k) {
    if (k) body += ",";
    body += json_quote(inputs[k]);
  }
  body += "]}";
  const auto r = http_request(address_, "POST", "/api/embed", body, timeout_ms, cancel);
  if (r.status != 200) {
    if (error) {
      if (!r.status) *error = r.error;
      else if (r.status == 404) *error = "model not found in Ollama";
      else *error = "Ollama answered " + std::to_string(r.status);
    }
    return std::nullopt;
  }
  auto vectors = parse_embeddings(r.body);
  if (vectors.size() != inputs.size()) {
    if (error) *error = "unexpected reply from Ollama";
    return std::nullopt;
  }
  const size_t dim = vectors[0].size();
  for (const auto& v : vectors)
    if (v.size() != dim) {
      if (error) *error = "unexpected reply from Ollama";
      return std::nullopt;
    }
  return vectors;
}

std::optional<std::string> parse_chat_content(std::string_view json) {
  size_t i = find_key(json, "message");
  if (i == std::string_view::npos || i >= json.size() || json[i] != '{') return std::nullopt;
  const size_t c = find_key(json.substr(i), "content");
  if (c == std::string_view::npos) return std::nullopt;
  size_t at = i + c;
  return parse_string(json, at);
}

std::optional<std::string> pick_chat_model(const std::vector<std::string>& installed, const std::string& preferred) {
  std::string want = preferred;
  if (want.rfind("ollama/", 0) == 0) want = want.substr(7);
  auto same = [](const std::string& a, const std::string& b) {
    return a == b || a == b + ":latest" || b == a + ":latest";
  };
  if (!want.empty())
    for (const auto& m : installed)
      if (same(m, want)) return m;
  for (const auto& m : installed)
    if (!pick_embedding_model({m}) && base_name(m).find("embed") == std::string::npos) return m;
  return std::nullopt;
}

std::optional<std::string> Ollama::chat(const std::string& model, const std::vector<ChatMessage>& messages,
                                        std::string* error, int timeout_ms, const std::atomic<bool>* cancel) const {
  std::string body = "{\"model\":" + json_quote(model) +
                     ",\"stream\":false,\"keep_alive\":\"10m\",\"options\":{\"temperature\":0},\"messages\":[";
  for (size_t k = 0; k < messages.size(); ++k) {
    if (k) body += ",";
    body += "{\"role\":" + json_quote(messages[k].role) + ",\"content\":" + json_quote(messages[k].content) + "}";
  }
  body += "]}";
  const auto r = http_request(address_, "POST", "/api/chat", body, timeout_ms, cancel);
  if (r.status != 200) {
    if (error) *error = r.status ? (r.status == 404 ? "model not found in Ollama" : "Ollama answered " + std::to_string(r.status)) : r.error;
    return std::nullopt;
  }
  auto content = parse_chat_content(r.body);
  if (!content && error) *error = "unexpected reply from Ollama";
  return content;
}

}  // namespace locobrain_core

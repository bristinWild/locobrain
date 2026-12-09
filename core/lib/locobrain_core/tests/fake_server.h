#pragma once
// Test helpers: a fake HTTP server on a local socket (stands in for Ollama).
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <thread>

namespace lbtest {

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

inline std::string http(const std::string& body, bool chunked = false, int status = 200) {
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

}  // namespace lbtest

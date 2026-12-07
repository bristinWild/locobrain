// locobrain-mcp: lets an MCP agent (Claude Code and others) use a LocoBrain
// project's memory. The agent starts this program and talks MCP to it over
// stdin/stdout; it passes everything on to LocoBrain over a Unix socket that
// only you can open, after showing LocoBrain the connection's token.
//
//   locobrain-mcp --socket /path/mcp.sock --token lbk_... [--project name]
//
// LocoBrain shows the exact command to paste when you connect an agent. No
// network port is used. One file, plain POSIX, no dependencies:
//   c++ -std=c++17 -O2 -o locobrain-mcp tools/locobrain-mcp.cpp

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

std::string json_string(const std::string& v) {
  std::string out = "\"";
  for (unsigned char c : v) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
        else out += static_cast<char>(c);
    }
  }
  return out + "\"";
}

bool write_all(int fd, const char* p, size_t n) {
  while (n) {
    const ssize_t w = ::write(fd, p, n);
    if (w < 0) { if (errno == EINTR) continue; return false; }
    p += w; n -= static_cast<size_t>(w);
  }
  return true;
}

// The text value of "error" in the server's one-line answer ({"ok":false,"error":"..."}).
std::string error_of(const std::string& line) {
  const auto k = line.find("\"error\"");
  if (k == std::string::npos) return "LocoBrain refused the connection.";
  auto q = line.find('"', line.find(':', k) + 1);
  std::string out;
  for (size_t i = q + 1; q != std::string::npos && i < line.size() && line[i] != '"'; ++i) {
    if (line[i] == '\\' && i + 1 < line.size()) ++i;
    out += line[i];
  }
  return out.empty() ? "LocoBrain refused the connection." : out;
}

std::string default_socket() {
  const char* tmp = std::getenv("TMPDIR");
  std::string dir = (tmp && *tmp) ? tmp : "/tmp";
  while (dir.size() > 1 && dir.back() == '/') dir.pop_back();
  const std::string name = "/locobrain-" + std::to_string(static_cast<unsigned>(::getuid()));
  if ((dir + name + "/mcp.sock").size() > 100) dir = "/tmp";
  return dir + name + "/mcp.sock";
}

}  // namespace

int main(int argc, char** argv) {
  std::string socket_path, token, project;
  if (const char* t = std::getenv("LOCOBRAIN_TOKEN")) token = t;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&](std::string& out) { if (i + 1 < argc) out = argv[++i]; };
    if (a == "--socket") next(socket_path);
    else if (a == "--token") next(token);
    else if (a == "--project") next(project);
    else if (a == "--help" || a == "-h") {
      std::fprintf(stderr, "usage: locobrain-mcp --socket PATH --token TOKEN [--project NAME]\n"
                           "(the token may also be given in LOCOBRAIN_TOKEN)\n");
      return 0;
    }
  }
  if (token.empty()) { std::fprintf(stderr, "locobrain-mcp: no token (use --token)\n"); return 2; }
  if (socket_path.empty()) socket_path = default_socket();

  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  if (socket_path.size() >= sizeof addr.sun_path) { std::fprintf(stderr, "locobrain-mcp: socket path too long\n"); return 2; }
  std::strncpy(addr.sun_path, socket_path.c_str(), sizeof addr.sun_path - 1);
  const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0 || ::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) {
    std::fprintf(stderr, "locobrain-mcp: can't reach LocoBrain. Open LocoBrain and unlock it, then try again.\n");
    return 1;
  }

  // Show the token, read the verdict.
  std::string hello = "{\"token\":" + json_string(token);
  if (!project.empty()) hello += ",\"project\":" + json_string(project);
  hello += "}\n";
  if (!write_all(fd, hello.data(), hello.size())) { std::fprintf(stderr, "locobrain-mcp: connection lost\n"); return 1; }
  std::string pending;
  for (;;) {
    char buf[4096];
    const ssize_t n = ::read(fd, buf, sizeof buf);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) { std::fprintf(stderr, "locobrain-mcp: LocoBrain closed the connection\n"); return 1; }
    pending.append(buf, static_cast<size_t>(n));
    if (pending.find('\n') != std::string::npos) break;
  }
  const auto nl = pending.find('\n');
  const std::string verdict = pending.substr(0, nl);
  pending.erase(0, nl + 1);
  if (verdict.find("\"ok\":true") == std::string::npos) {
    std::fprintf(stderr, "locobrain-mcp: %s\n", error_of(verdict).c_str());
    return 1;
  }

  // Bridge: stdin -> socket, socket -> stdout.
  if (!pending.empty()) write_all(STDOUT_FILENO, pending.data(), pending.size());
  bool stdin_open = true;
  for (;;) {
    pollfd fds[2] = {{fd, POLLIN, 0}, {STDIN_FILENO, static_cast<short>(stdin_open ? POLLIN : 0), 0}};
    if (::poll(fds, 2, -1) < 0) { if (errno == EINTR) continue; break; }
    char buf[65536];
    if (fds[0].revents & (POLLIN | POLLHUP)) {
      const ssize_t n = ::read(fd, buf, sizeof buf);
      if (n <= 0) break;                                   // LocoBrain closed it (revoked, locked, quit)
      if (!write_all(STDOUT_FILENO, buf, static_cast<size_t>(n))) break;
    }
    if (stdin_open && (fds[1].revents & (POLLIN | POLLHUP))) {
      const ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
      if (n <= 0) break;                                   // the agent is done
      if (!write_all(fd, buf, static_cast<size_t>(n))) break;
    }
  }
  ::close(fd);
  return 0;
}

#pragma once

// Ollama on this computer, for embeddings (2.2: meaning search).
//
// AI Gateway (core 0.1.10) has no embeddings method, so LocoBrain asks
// Ollama's local API directly: GET /api/tags (which models are installed)
// and POST /api/embed. Loopback only: the client refuses any other host, so
// passage text can't leave the machine this way.
//
// A small blocking HTTP/1.1 client over a socket (no Qt, no libraries), with
// timeouts. Content-Length and chunked replies are both understood.

#include <atomic>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "locobrain_core/prompt.h"

namespace locobrain_core {

struct HttpReply {
  int status = 0;          // 0 = no reply (see error)
  std::string body;
  std::string error;       // connection or protocol problem, for logs and Settings
};

// Ollama's address: OLLAMA_HOST if it names this computer (127.0.0.1,
// localhost, ::1, 0.0.0.0, any port), else 127.0.0.1:11434. Returned as
// "host:port" with host 127.0.0.1 or ::1.
std::string ollama_address();

// 0.4.0: an address from the server settings file, used before OLLAMA_HOST.
// The same rule applies: only this computer (loopback); anything else is ignored.
void set_ollama_address(const std::string& address);

// One HTTP request to a loopback address ("127.0.0.1:11434" or "[::1]:11434").
// Any other host is refused without connecting. `cancel`, if given, is
// checked every 100 ms: setting it ends the request ("cancelled").
HttpReply http_request(const std::string& address, const std::string& method, const std::string& path,
                       const std::string& body, int timeout_ms, const std::atomic<bool>* cancel = nullptr);

// The installed model names from /api/tags ("nomic-embed-text:latest", …).
std::vector<std::string> parse_model_names(std::string_view tags_json);

// The vectors from an /api/embed reply; empty on a malformed reply.
std::vector<std::vector<float>> parse_embeddings(std::string_view embed_json);

// The embedding model to use among the installed ones, best first:
// nomic-embed-text, mxbai-embed-large, bge-m3, snowflake-arctic-embed,
// embeddinggemma, all-minilm. nullopt if none is installed.
std::optional<std::string> pick_embedding_model(const std::vector<std::string>& installed);

// The text of an /api/chat reply ({"message": {"content": "…"}}); nullopt if
// malformed. JSON escapes, \u ones included, are decoded.
std::optional<std::string> parse_chat_content(std::string_view chat_json);

// A chat model in Ollama for background work (learning facts, 2.3): the one
// the chat used if Ollama has it ("ollama/qwen2.5:3b" → "qwen2.5:3b"), else
// the first installed model that isn't an embedding model.
std::optional<std::string> pick_chat_model(const std::vector<std::string>& installed, const std::string& preferred);

// What a model is given for a passage and for a question. Some models want a
// task prefix ("search_document: " / "search_query: " for nomic-embed-text).
std::string passage_input(const std::string& model, const std::string& heading, const std::string& text);
std::string query_input(const std::string& model, const std::string& question);

// The similarity below which a passage isn't related enough to the question
// to be given to the chat model (cosine, per model family).
float similarity_floor(const std::string& model);

class Ollama {
 public:
  explicit Ollama(std::string address = ollama_address()) : address_(std::move(address)) {}
  const std::string& address() const { return address_; }

  // Installed models, or nullopt if Ollama didn't answer (error set).
  std::optional<std::vector<std::string>> models(std::string* error, int timeout_ms = 3000,
                                                 const std::atomic<bool>* cancel = nullptr) const;

  // One vector per input, or nullopt (error set).
  // A whole reply (not streamed), or nullopt (error set). Temperature 0.
  std::optional<std::string> chat(const std::string& model, const std::vector<ChatMessage>& messages,
                                  std::string* error, int timeout_ms = 120000,
                                  const std::atomic<bool>* cancel = nullptr) const;

  std::optional<std::vector<std::vector<float>>> embed(const std::string& model, const std::vector<std::string>& inputs,
                                                       std::string* error, int timeout_ms = 60000,
                                                       const std::atomic<bool>* cancel = nullptr) const;

 private:
  std::string address_;
};

}  // namespace locobrain_core

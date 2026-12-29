#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace cyborg {

enum class WebError : uint8_t { None, Offline, NameNotFound, NoConnection, Insecure, Timeout, HttpStatus, TooLarge, NoMemory, Cancelled };
const char* describe(WebError error);

struct HttpRequest {
  std::string url;
  uint32_t timeoutMs = 12000;       // For connecting and for every pause between two pieces of data.
  size_t largestBody = 256 * 1024;  // Longer answers are refused, whatever the server claims.
};

struct HttpResult {
  WebError error = WebError::None;
  int status = 0;
  uint32_t retryAfterSeconds = 0;  // What the server asked for after "too many requests".
};

// Fetches one address. HTTPS servers must present a certificate signed by one of the authorities that come with the
// board support. Blocks, so it runs on the web task only.
class HttpClient {
 public:
  using Sink = std::function<bool(const uint8_t* data, size_t length)>;  // Returns false when the data has no place to go.

  static HttpResult fetch(const HttpRequest& request, const Sink& sink, const std::atomic<bool>& cancelled);
};

}  // namespace cyborg

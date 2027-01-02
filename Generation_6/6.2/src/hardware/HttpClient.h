#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace cyborg {

enum class WebError : uint8_t { None, Offline, NameNotFound, NoConnection, Insecure, Timeout, HttpStatus, TooLarge, NoMemory, Cancelled };
const char* describe(WebError error);

struct HttpRequest {
  std::string url;
  uint32_t timeoutMs = 12000;       // For connecting and for every pause between two pieces of data.
  uint32_t longestMs = 0;           // For the whole request; zero for no limit.
  size_t largestBody = 256 * 1024;  // Longer answers are refused, whatever the server claims.
  bool isPost = false;
  std::string body;                 // Of a POST request.
  std::vector<std::pair<std::string, std::string>> headers;
  bool followsRedirections = true;  // Otherwise the answer says where to go.
  bool acceptsPacked = false;       // Lets the server send gzip, which is unpacked before anyone sees it.
  bool isBackground = false;        // A long download, which must not hold up everything else.
  bool cutsLongBody = false;        // Ends a longer answer at largestBody, for data whose beginning is useful too.
  int attempts = 1;                 // More for what is worth asking for again when the trouble may have passed.
};

// What a server says about its answer before it sends it.
struct HttpHeaders {
  int status = 0;
  int64_t length = -1;              // Of the data as it travels; -1 when the server does not say.
  bool isPacked = false;            // Then the length says little.
  std::string contentType;
  std::string contentDisposition;
  std::string location;
  std::string cacheControl;
  std::string allowedOrigin;        // Which other sites' scripts may read the answer.
  std::vector<std::string> cookies;
};

struct HttpResult {
  WebError error = WebError::None;
  int status = 0;
  uint32_t retryAfterSeconds = 0;   // What the server asked for after "too many requests".
  bool isCut = false;               // See HttpRequest::cutsLongBody.
  std::string detail;               // More about a failed connection, for whoever looks into it.
};

// Fetches addresses one after the other. HTTPS servers must present a certificate signed by one of the authorities that
// come with the board support; there is no way around that. The connection stays open afterwards, which saves a second
// or so when the next request goes to the same server. Blocks, so it runs on web tasks only.
class HttpClient {
 public:
  using HeaderSink = std::function<bool(const HttpHeaders& headers)>;      // Returns false when the answer is not wanted.
  using Sink = std::function<bool(const uint8_t* data, size_t length)>;  // Returns false when the data has no place to go.

  HttpClient();
  ~HttpClient();
  HttpClient(const HttpClient&) = delete;
  HttpClient& operator=(const HttpClient&) = delete;

  HttpResult fetch(const HttpRequest& request, const HeaderSink& headerSink, const Sink& sink, const std::atomic<bool>& cancelled);
  void disconnect();
  const std::string& connectedTo() const { return origin; }  // "https://example.com", or empty.

 private:
  struct Connection;
  std::unique_ptr<Connection> connection;
  std::string origin;
};

}  // namespace cyborg

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "HttpClient.h"

namespace cyborg {

// An encrypted connection to a server that has proved who it is, for protocols other than HTTP. It is encrypted from the
// first byte; there is no way to start in the open. All calls block, and belong on a task with 10 KB of stack or more.
class SecureConnection {
 public:
  struct Target {
    std::string host;              // A name or a numeric address.
    int port = 0;
    std::string certificateName;   // Whom the certificate has to belong to. Empty for the host itself.
    uint32_t timeoutMs = 15000;
  };

  SecureConnection();
  ~SecureConnection();
  SecureConnection(const SecureConnection&) = delete;
  SecureConnection& operator=(const SecureConnection&) = delete;

  bool open(const Target& target);
  void close();
  bool isOpen() const;

  // As much as has arrived, waiting for the first of it. Zero when none came in time, or the connection ended.
  size_t read(void* buffer, size_t length, uint32_t timeoutMs, const std::atomic<bool>* cancelled = nullptr);
  bool write(const void* data, size_t length);

  WebError error() const { return problem; }          // Of the call that failed last.
  const std::string& detail() const { return more; }  // Often empty.

 private:
  bool fail(WebError reason, std::string explanation = "");

  struct Stack;
  std::unique_ptr<Stack> stack;
  WebError problem = WebError::None;
  std::string more;
};

}  // namespace cyborg

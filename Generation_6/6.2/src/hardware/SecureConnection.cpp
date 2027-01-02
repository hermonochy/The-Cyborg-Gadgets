#include "SecureConnection.h"

#include <esp_crt_bundle.h>
#include <esp_tls.h>
#include <esp_tls_errors.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509.h>
#include <sys/select.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "../core/Rtos.h"
#include "TlsSupport.h"

namespace cyborg {

namespace {

constexpr uint32_t sliceMs = 200;  // How long a wait may go on before it looks whether anybody still wants an answer.
constexpr size_t largestWrite = 4096;

bool wantsPatience(ssize_t result) { return result == ESP_TLS_ERR_SSL_WANT_READ || result == ESP_TLS_ERR_SSL_WANT_WRITE; }

}  // namespace

struct SecureConnection::Stack {
  esp_tls_t* session = nullptr;
  uint32_t timeoutMs = 0;
  ~Stack() {
    if (session) esp_tls_conn_destroy(session);
  }
};

SecureConnection::SecureConnection() = default;
SecureConnection::~SecureConnection() = default;

bool SecureConnection::isOpen() const { return stack != nullptr; }
void SecureConnection::close() { stack.reset(); }

bool SecureConnection::fail(WebError reason, std::string explanation) {
  problem = reason;
  more = std::move(explanation);
  close();
  return false;
}

bool SecureConnection::open(const Target& target) {
  close();
  problem = WebError::None;
  more.clear();
  tls::moveBuffersToLargeMemory();
  auto fresh = std::make_unique<Stack>();
  fresh->timeoutMs = target.timeoutMs;
  fresh->session = esp_tls_init();
  if (!fresh->session) return fail(WebError::NoMemory);
  esp_tls_cfg_t config = {};
  config.crt_bundle_attach = esp_crt_bundle_attach;
  config.timeout_ms = static_cast<int>(target.timeoutMs);
  if (!target.certificateName.empty()) config.common_name = target.certificateName.c_str();
  if (esp_tls_conn_new_sync(target.host.c_str(), static_cast<int>(target.host.size()), target.port, &config, fresh->session) == 1) {
    stack = std::move(fresh);
    return true;
  }
  int code = 0, flags = 0;
  esp_tls_error_handle_t errors = nullptr;
  esp_err_t reason = ESP_FAIL;
  if (esp_tls_get_error_handle(fresh->session, &errors) == ESP_OK && errors) reason = esp_tls_get_and_clear_last_error(errors, &code, &flags);
  if (flags != 0) return fail(WebError::Insecure, tls::describeCertificate(flags));
  char text[64];
  std::snprintf(text, sizeof(text), "%s, TLS -0x%04x", esp_err_to_name(reason), static_cast<unsigned>(std::abs(code)));
  if (std::abs(code) == std::abs(MBEDTLS_ERR_SSL_ALLOC_FAILED)) return fail(WebError::NoMemory, text);
  if (reason == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME) return fail(WebError::NameNotFound);
  if (reason == ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT) return fail(WebError::Timeout);
  if (std::abs(code) == std::abs(MBEDTLS_ERR_X509_CERT_VERIFY_FAILED)) return fail(WebError::Insecure, "Its certificate is for another name, out of date, or signed by nobody the watch knows.");
  if (reason == ESP_ERR_MBEDTLS_SSL_HANDSHAKE_FAILED) return fail(WebError::Insecure, text);
  return fail(WebError::NoConnection, text);
}

size_t SecureConnection::read(void* buffer, size_t length, uint32_t timeoutMs, const std::atomic<bool>* cancelled) {
  if (!stack) return 0;
  int socket = -1;
  if (esp_tls_get_conn_sockfd(stack->session, &socket) != ESP_OK || socket < 0) return fail(WebError::NoConnection), 0;
  const uint32_t startedAtMs = uptimeMs();
  for (;;) {
    if (cancelled && *cancelled) return fail(WebError::Cancelled), 0;
    if (esp_tls_get_bytes_avail(stack->session) <= 0) {
      const uint32_t passedMs = uptimeMs() - startedAtMs;
      if (passedMs >= timeoutMs) return problem = WebError::Timeout, 0;
      const uint32_t waitMs = std::min(sliceMs, timeoutMs - passedMs);
      fd_set waiting;
      FD_ZERO(&waiting);
      FD_SET(socket, &waiting);
      timeval wait{static_cast<time_t>(waitMs / 1000), static_cast<suseconds_t>(waitMs % 1000 * 1000)};
      const int ready = select(socket + 1, &waiting, nullptr, nullptr, &wait);
      if (ready < 0) return fail(WebError::NoConnection), 0;
      if (ready == 0) continue;
    }
    const ssize_t count = esp_tls_conn_read(stack->session, buffer, length);
    if (count > 0) return static_cast<size_t>(count);
    if (wantsPatience(count)) continue;
    return fail(WebError::NoConnection), 0;
  }
}

bool SecureConnection::write(const void* data, size_t length) {
  if (!stack) return false;
  const auto* bytes = static_cast<const uint8_t*>(data);
  const uint32_t startedAtMs = uptimeMs();
  uint32_t movedAtMs = startedAtMs;
  while (length > 0) {
    const ssize_t count = esp_tls_conn_write(stack->session, bytes, std::min(length, largestWrite));
    if (count > 0) {
      bytes += count;
      length -= static_cast<size_t>(count);
      movedAtMs = uptimeMs();
    } else if (!wantsPatience(count)) {
      return fail(WebError::NoConnection);
    } else if (uptimeMs() - movedAtMs > stack->timeoutMs) {
      return fail(WebError::Timeout);
    } else {
      sleepMs(5);
    }
  }
  return true;
}

}  // namespace cyborg

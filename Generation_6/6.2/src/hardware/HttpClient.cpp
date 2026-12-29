#include "HttpClient.h"

#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <esp_tls.h>
#include <mbedtls/platform.h>

#include <cstdlib>
#include <memory>
#include <strings.h>

#include "../config/Version.h"
#include "../core/Log.h"
#include "../core/Rtos.h"

namespace cyborg {

namespace {

constexpr int longestRedirection = 4;
constexpr int bufferBytes = 2048;

// A secure connection needs two 16 KB buffers. The library takes them from internal RAM, where such large pieces may
// not be left once Wi-Fi is running.
void moveTlsBuffersToLargeMemory() {
  static bool isDone = false;
  if (isDone) return;
  isDone = true;
  mbedtls_platform_set_calloc_free([](size_t count, size_t size) { return heap_caps_calloc_prefer(count, size, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_INTERNAL); },
                                   heap_caps_free);
}

struct ClientDeleter {
  void operator()(esp_http_client_handle_t client) const { esp_http_client_cleanup(client); }
};
using Client = std::unique_ptr<esp_http_client, ClientDeleter>;

WebError explain(esp_http_client_handle_t client, esp_err_t result) {
  int code = 0, flags = 0;
  const esp_err_t tls = esp_http_client_get_and_clear_last_tls_error(client, &code, &flags);
  if (flags != 0 || tls == ESP_ERR_MBEDTLS_SSL_HANDSHAKE_FAILED) return WebError::Insecure;
  if (tls == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME) return WebError::NameNotFound;
  if (tls == ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT || result == ESP_ERR_HTTP_EAGAIN || result == ESP_ERR_TIMEOUT) return WebError::Timeout;
  if (result == ESP_ERR_NO_MEM) return WebError::NoMemory;
  return WebError::NoConnection;
}

bool isRedirection(int status) { return status == 301 || status == 302 || status == 303 || status == 307 || status == 308; }

esp_err_t rememberRetryAfter(esp_http_client_event_t* event) {
  if (event->event_id == HTTP_EVENT_ON_HEADER && strcasecmp(event->header_key, "Retry-After") == 0) {
    static_cast<HttpResult*>(event->user_data)->retryAfterSeconds = static_cast<uint32_t>(std::max(0, std::atoi(event->header_value)));
  }
  return ESP_OK;
}

}  // namespace

HttpResult HttpClient::fetch(const HttpRequest& request, const Sink& sink, const std::atomic<bool>& cancelled) {
  moveTlsBuffersToLargeMemory();
  HttpResult result;
  esp_http_client_config_t config = {};
  config.url = request.url.c_str();
  config.timeout_ms = static_cast<int>(request.timeoutMs);
  config.buffer_size = bufferBytes;
  config.buffer_size_tx = bufferBytes;
  config.crt_bundle_attach = esp_crt_bundle_attach;
  config.user_agent = firmwareUserAgent;
  config.event_handler = rememberRetryAfter;
  config.user_data = &result;
  const Client client(esp_http_client_init(&config));
  if (!client) return {WebError::NoMemory};

  for (int hop = 0;; ++hop) {
    if (cancelled) return {WebError::Cancelled};
    const esp_err_t opened = esp_http_client_open(client.get(), 0);
    if (opened != ESP_OK) {
      result.error = explain(client.get(), opened);
      return result;
    }
    const int64_t length = esp_http_client_fetch_headers(client.get());
    result.status = esp_http_client_get_status_code(client.get());
    if (length < 0 && result.status <= 0) {
      result.error = length == -ESP_ERR_HTTP_EAGAIN ? WebError::Timeout : WebError::NoConnection;
      return result;
    }
    if (isRedirection(result.status) && hop < longestRedirection && esp_http_client_set_redirection(client.get()) == ESP_OK) {
      esp_http_client_flush_response(client.get(), nullptr);
      esp_http_client_close(client.get());
      continue;
    }
    if (length > static_cast<int64_t>(request.largestBody)) {
      result.error = WebError::TooLarge;
      return result;
    }
    break;
  }

  // The body of an error answer is delivered too: some services explain themselves there.
  const std::unique_ptr<uint8_t[]> buffer(new uint8_t[bufferBytes]);
  size_t received = 0;
  for (;;) {
    if (cancelled) return {WebError::Cancelled};
    const int count = esp_http_client_read(client.get(), reinterpret_cast<char*>(buffer.get()), bufferBytes);
    if (count == 0 && esp_http_client_is_complete_data_received(client.get())) break;
    if (count <= 0) {
      result.error = count == -ESP_ERR_HTTP_EAGAIN || count == 0 ? WebError::Timeout : WebError::NoConnection;
      return result;
    }
    received += static_cast<size_t>(count);
    if (received > request.largestBody || !sink(buffer.get(), static_cast<size_t>(count))) {
      result.error = received > request.largestBody ? WebError::TooLarge : WebError::NoMemory;
      return result;
    }
  }
  if (result.status < 200 || result.status >= 300) result.error = WebError::HttpStatus;
  return result;
}

}  // namespace cyborg

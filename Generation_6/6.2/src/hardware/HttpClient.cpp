#include "HttpClient.h"

#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <esp_tls.h>
#include <mbedtls/ssl.h>
#include <strings.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../config/Version.h"
#include "../core/Log.h"
#include "../core/Rtos.h"
#include "../media/Inflater.h"
#include "TlsSupport.h"

namespace cyborg {

struct HttpAnswer {
  HttpHeaders headers;
  uint32_t retryAfterSeconds = 0;
  bool staysOpen = true;
};

namespace {

constexpr int longestRedirection = 4;
constexpr int bufferBytes = 4096;  // Also the longest header line; some servers send cookies of this size.

WebError explain(esp_http_client_handle_t client, esp_err_t result, std::string& detail) {
  int code = 0, flags = 0;
  const esp_err_t tls = esp_http_client_get_and_clear_last_tls_error(client, &code, &flags);
  if (flags != 0) {
    detail = tls::describeCertificate(flags);
  } else if (tls != ESP_OK || code != 0 || result != ESP_OK) {
    char text[64];
    std::snprintf(text, sizeof(text), "%s, TLS -0x%04x, %d KB internal memory", esp_err_to_name(tls != ESP_OK ? tls : result), static_cast<unsigned>(std::abs(code)),
                  static_cast<int>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    detail = text;
  }
  if (code == -MBEDTLS_ERR_SSL_ALLOC_FAILED || code == MBEDTLS_ERR_SSL_ALLOC_FAILED) return WebError::NoMemory;
  if (flags != 0 || tls == ESP_ERR_MBEDTLS_SSL_HANDSHAKE_FAILED) return WebError::Insecure;
  if (tls == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME) return WebError::NameNotFound;
  if (tls == ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT || result == ESP_ERR_HTTP_EAGAIN || result == ESP_ERR_TIMEOUT) return WebError::Timeout;
  if (result == ESP_ERR_NO_MEM) return WebError::NoMemory;
  return WebError::NoConnection;
}

bool isRedirection(int status) { return status == 301 || status == 302 || status == 303 || status == 307 || status == 308; }

std::string originOf(const std::string& url) {
  const size_t start = url.find("://");
  return start == std::string::npos ? "" : url.substr(0, std::min(url.find_first_of("/?#", start + 3), url.size()));
}

esp_err_t readHeader(esp_http_client_event_t* event) {
  if (event->event_id != HTTP_EVENT_ON_HEADER || !event->user_data) return ESP_OK;
  auto& answer = *static_cast<HttpAnswer*>(event->user_data);
  const auto is = [event](const char* name) { return strcasecmp(event->header_key, name) == 0; };
  try {
    if (is("Retry-After")) answer.retryAfterSeconds = static_cast<uint32_t>(std::max(0, std::atoi(event->header_value)));
    if (is("Content-Type")) answer.headers.contentType = event->header_value;
    if (is("Content-Disposition")) answer.headers.contentDisposition = event->header_value;
    if (is("Content-Encoding")) answer.headers.isPacked = strcasestr(event->header_value, "gzip") || strcasestr(event->header_value, "deflate");
    if (is("Location")) answer.headers.location = event->header_value;
    if (is("Cache-Control")) answer.headers.cacheControl = event->header_value;
    if (is("Access-Control-Allow-Origin")) answer.headers.allowedOrigin = event->header_value;
    if (is("Connection") && strcasestr(event->header_value, "close")) answer.staysOpen = false;
    if (is("Set-Cookie") && answer.headers.cookies.size() < 30) answer.headers.cookies.emplace_back(event->header_value);
  } catch (const std::bad_alloc&) {
  }
  return ESP_OK;
}

}  // namespace

struct HttpClient::Connection {
  esp_http_client_handle_t client = nullptr;
  HttpAnswer answer;
  ~Connection() {
    if (client) esp_http_client_cleanup(client);
  }
};

HttpClient::HttpClient() = default;
HttpClient::~HttpClient() = default;

void HttpClient::disconnect() {
  connection.reset();
  origin.clear();
}

HttpResult HttpClient::fetch(const HttpRequest& request, const HeaderSink& headerSink, const Sink& sink, const std::atomic<bool>& cancelled) {
  tls::moveBuffersToLargeMemory();
  const uint32_t startedAtMs = uptimeMs();
  const auto isOverdue = [&] { return request.longestMs > 0 && uptimeMs() - startedAtMs > request.longestMs; };
  const auto fail = [this](WebError error, int status = 0, std::string detail = "") {
    disconnect();
    HttpResult failed;
    failed.error = error;
    failed.status = status;
    failed.detail = std::move(detail);
    return failed;
  };
  bool isReused = connection && origin == originOf(request.url);
  if (!isReused) disconnect();

  int64_t length = 0;
  bool wasRedirected = false;
  for (int hop = 0;; ++hop) {
    if (cancelled) return fail(WebError::Cancelled);
    if (!connection) {
      connection = std::make_unique<Connection>();
      esp_http_client_config_t config = {};
      config.url = request.url.c_str();
      config.timeout_ms = static_cast<int>(request.timeoutMs);
      config.buffer_size = bufferBytes;
      config.buffer_size_tx = bufferBytes;
      config.crt_bundle_attach = esp_crt_bundle_attach;
      config.user_agent = firmwareUserAgent;
      config.event_handler = readHeader;
      config.user_data = &connection->answer;
      config.keep_alive_enable = true;
      connection->client = esp_http_client_init(&config);
      if (!connection->client) return fail(WebError::NoMemory);
    } else if (hop == 0 && esp_http_client_set_url(connection->client, request.url.c_str()) != ESP_OK) {
      return fail(WebError::NoConnection);
    }
    esp_http_client_handle_t client = connection->client;
    connection->answer = {};
    esp_http_client_set_timeout_ms(client, static_cast<int>(request.timeoutMs));
    esp_http_client_set_method(client, request.isPost && hop == 0 ? HTTP_METHOD_POST : HTTP_METHOD_GET);
    for (const char* const name : {"Cookie", "Referer", "Content-Type", "Accept", "Accept-Language", "Accept-Encoding", "Range", "Content-Length"}) esp_http_client_delete_header(client, name);
    esp_http_client_set_header(client, "User-Agent", firmwareUserAgent);
    for (const auto& [name, value] : request.headers) esp_http_client_set_header(client, name.c_str(), value.c_str());
    if (request.acceptsPacked) esp_http_client_set_header(client, "Accept-Encoding", "gzip");

    const std::string& body = request.body;
    const bool sendsBody = request.isPost && hop == 0;
    esp_err_t opened = esp_http_client_open(client, sendsBody ? static_cast<int>(body.size()) : 0);
    if (opened == ESP_OK && sendsBody && esp_http_client_write(client, body.data(), static_cast<int>(body.size())) != static_cast<int>(body.size())) opened = ESP_FAIL;
    if (opened == ESP_OK) {
      length = esp_http_client_fetch_headers(client);
      if (length < 0 && esp_http_client_get_status_code(client) <= 0) opened = length == -ESP_ERR_HTTP_EAGAIN ? ESP_ERR_HTTP_EAGAIN : ESP_FAIL;
    }
    if (opened != ESP_OK) {
      // A server may have closed the idle connection in the meantime. A form is only sent again if it never got there.
      if (isReused && opened != ESP_ERR_HTTP_EAGAIN) {
        isReused = false;
        disconnect();
        --hop;
        continue;
      }
      std::string detail;
      const WebError error = explain(client, opened, detail);
      return fail(error, 0, std::move(detail));
    }
    origin = originOf(request.url);
    HttpHeaders& headers = connection->answer.headers;
    headers.status = esp_http_client_get_status_code(client);
    headers.length = esp_http_client_is_chunked_response(client) || length <= 0 ? -1 : length;
    if (request.followsRedirections && isRedirection(headers.status) && hop < longestRedirection && esp_http_client_set_redirection(client) == ESP_OK) {
      esp_http_client_flush_response(client, nullptr);
      esp_http_client_close(client);
      isReused = false;
      wasRedirected = true;
      continue;
    }
    break;
  }

  HttpAnswer& answer = connection->answer;
  HttpResult result;
  result.status = answer.headers.status;
  result.retryAfterSeconds = answer.retryAfterSeconds;
  if (headerSink && !headerSink(answer.headers)) return fail(WebError::Cancelled, result.status);
  if (!request.cutsLongBody && answer.headers.length > static_cast<int64_t>(request.largestBody)) return fail(WebError::TooLarge, result.status);

  // The body of an error answer is delivered too: some services explain themselves there.
  esp_http_client_handle_t client = connection->client;
  const HeapArray<uint8_t> buffer = allocateLarge<uint8_t>(bufferBytes);
  if (!buffer) return fail(WebError::NoMemory);
  size_t received = 0;
  Inflater inflater;
  const auto deliver = [&](const uint8_t* data, size_t count) {
    if (received + count > request.largestBody && request.cutsLongBody) {
      result.isCut = true;
      count = request.largestBody - received;
    }
    received += count;
    return received <= request.largestBody && sink(data, count) && !result.isCut;
  };
  for (;;) {
    if (cancelled) return fail(WebError::Cancelled, result.status);
    if (isOverdue()) return fail(WebError::Timeout, result.status);
    const int count = esp_http_client_read(client, reinterpret_cast<char*>(buffer.get()), bufferBytes);
    if (count == 0 && (esp_http_client_is_complete_data_received(client) || answer.headers.length < 0)) break;
    if (count <= 0) return fail(count == -ESP_ERR_HTTP_EAGAIN || count == 0 ? WebError::Timeout : WebError::NoConnection, result.status);
    const bool accepted = answer.headers.isPacked ? inflater.write(buffer.get(), static_cast<size_t>(count), deliver) : deliver(buffer.get(), static_cast<size_t>(count));
    if (result.isCut) {
      disconnect();
      return result;
    }
    if (!accepted) return fail(received > request.largestBody ? WebError::TooLarge : cancelled ? WebError::Cancelled : WebError::NoMemory, result.status);
  }
  if (!answer.staysOpen || wasRedirected) disconnect();
  if (result.status < 200 || result.status >= 300) result.error = WebError::HttpStatus;
  return result;
}

}  // namespace cyborg

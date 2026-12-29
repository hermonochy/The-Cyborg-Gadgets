#include "WebService.h"

#include <algorithm>
#include <cctype>
#include <utility>

#include "../core/Log.h"

namespace cyborg {

namespace {

constexpr TaskConfig webTask{"web", 10240, 2, Core::System};
constexpr uint32_t connectionWaitMs = 25000;
constexpr uint32_t defaultRestSeconds = 60;
constexpr uint32_t longestRestSeconds = 3600;
constexpr int tooManyRequests = 429;

std::string hostOf(const std::string& url) {
  const size_t start = url.find("://");
  if (start == std::string::npos) return url;
  const size_t end = url.find('/', start + 3);
  return url.substr(start + 3, end == std::string::npos ? std::string::npos : end - start - 3);
}

}  // namespace

const char* describe(WebError error) {
  switch (error) {
    case WebError::None:
      return "";
    case WebError::Offline:
      return "There is no Wi-Fi connection.";
    case WebError::NameNotFound:
      return "The server was not found. Is the network connected to the internet?";
    case WebError::NoConnection:
      return "The connection to the server failed.";
    case WebError::Insecure:
      return "The server could not prove its identity. Check the date and time.";
    case WebError::Timeout:
      return "The server took too long to answer.";
    case WebError::HttpStatus:
      return "The server reported a problem.";
    case WebError::TooLarge:
      return "The answer is too large for the watch.";
    case WebError::NoMemory:
      return "There is not enough memory.";
    case WebError::Cancelled:
      return "Cancelled.";
  }
  return "";
}

std::string urlEncode(const std::string& text) {
  static constexpr const char* digits = "0123456789ABCDEF";
  std::string encoded;
  for (const char character : text) {
    const auto byte = static_cast<uint8_t>(character);
    if (std::isalnum(byte) || character == '-' || character == '_' || character == '.' || character == '~') {
      encoded += character;
    } else {
      encoded += {'%', digits[byte >> 4], digits[byte & 15]};
    }
  }
  return encoded;
}

WebService::Ticket& WebService::Ticket::operator=(Ticket&& other) noexcept {
  if (this != &other) {
    cancel();
    cancelled = std::move(other.cancelled);
  }
  return *this;
}

void WebService::Ticket::cancel() {
  if (cancelled) *cancelled = true;
  cancelled = nullptr;
}

void WebService::begin() {
  subscription = events.subscribe([this](const Event& event) {
    if (event.type == EventType::WifiChanged || event.type == EventType::TimeChanged || event.type == EventType::MinuteChanged) advance();
  });
}

WebService::Ticket WebService::get(HttpRequest request, Handler whenDone) {
  Ticket ticket;
  ticket.cancelled = std::make_shared<std::atomic<bool>>(false);
  queue.push_back(std::make_shared<Job>(Job{std::move(request), std::move(whenDone), ticket.cancelled, uptimeMs()}));
  loop.post([this] { advance(); });  // Later, so that the caller has stored its ticket before anything is answered.
  return ticket;
}

void WebService::finish(const Job& job, WebResponse& response) {
  if (*job.cancelled) return;
  if (response.error != WebError::None) logWarning("web", "%s: %s (%d)", hostOf(job.request.url).c_str(), describe(response.error), response.status);
  *job.cancelled = true;  // Tells the ticket that this is over.
  job.whenDone(response);
}

void WebService::advance() {
  while (!running && !queue.empty()) {
    const std::shared_ptr<Job> job = queue.front();
    if (*job->cancelled) {
      queue.pop_front();
      continue;
    }
    const auto resting = restingUntilMs.find(hostOf(job->request.url));
    if (resting != restingUntilMs.end() && static_cast<int32_t>(resting->second - uptimeMs()) > 0) {
      queue.pop_front();
      WebResponse response;
      response.error = WebError::HttpStatus;
      response.status = tooManyRequests;
      finish(*job, response);
      continue;
    }
    if (!wifi.isConnected()) {
      const bool mayConnect = wifi.isEnabled() && wifi.state() != WifiState::Off && uptimeMs() - job->queuedAtMs < connectionWaitMs && wifi.problem().empty();
      if (mayConnect) return;  // WifiChanged brings us back.
      queue.pop_front();
      WebResponse response;
      response.error = WebError::Offline;
      finish(*job, response);
      continue;
    }
    // Certificates carry dates, so a clock that was never set would reject every server. It is being set right now.
    if (!time.isTrusted() && time.syncState() == TimeSyncState::Running && uptimeMs() - job->queuedAtMs < connectionWaitMs) return;
    queue.pop_front();
    running = true;
    awake = power.keepAwake(AwakeLock::System);
    const auto response = std::make_shared<WebResponse>();
    const auto done = [this, job, response] {
      loop.post([this, job, response] {
        running = false;
        if (queue.empty()) awake.release();
        if (response->status == tooManyRequests) {
          restingUntilMs[hostOf(job->request.url)] = uptimeMs() + (response->retryAfterSeconds > 0 ? std::min(response->retryAfterSeconds, longestRestSeconds) : defaultRestSeconds) * 1000;
        }
        finish(*job, *response);
        advance();
      });
    };
    const bool started = startTask(webTask, [job, response, done] {
      try {
        const HttpResult result = HttpClient::fetch(
            job->request,
            [&response](const uint8_t* data, size_t length) {
              response->body.insert(response->body.end(), data, data + length);
              return true;
            },
            *job->cancelled);
        response->error = result.error;
        response->status = result.status;
        response->retryAfterSeconds = result.retryAfterSeconds;
      } catch (const std::bad_alloc&) {
        response->body = {};
        response->error = WebError::NoMemory;
      }
      done();
    });
    if (!started) {
      response->error = WebError::NoMemory;
      done();
    }
  }
}

}  // namespace cyborg

#include "WebService.h"

#include <algorithm>
#include <cctype>
#include <utility>

#include "../core/Log.h"

namespace cyborg {

namespace {

constexpr TaskConfig webTask{"web", 12288, 2, Core::System, true};
constexpr uint32_t connectionWaitMs = 25000;
constexpr uint32_t idleConnectionMs = 8000;
constexpr uint32_t defaultRestSeconds = 60;
constexpr uint32_t longestRestSeconds = 3600;
constexpr int tooManyRequests = 429;
constexpr uint32_t firstPauseMs = 800, longestPauseMs = 10000;  // Between two attempts.

std::string hostOf(const std::string& url) {
  const size_t start = url.find("://");
  if (start == std::string::npos) return url;
  const size_t end = url.find('/', start + 3);
  return url.substr(start + 3, end == std::string::npos ? std::string::npos : end - start - 3);
}

bool mayPass(const HttpResult& result) {
  if (result.error == WebError::HttpStatus) return result.status == tooManyRequests || result.status == 502 || result.status == 503 || result.status == 504;
  return result.error == WebError::Timeout || result.error == WebError::NoConnection || result.error == WebError::NameNotFound || result.error == WebError::NoMemory;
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

WebService::Ticket WebService::stream(HttpRequest request, WebStream receiver, Handler whenDone) {
  Ticket ticket;
  ticket.cancelled = std::make_shared<std::atomic<bool>>(false);
  queue.push_back(std::make_shared<Job>(Job{std::move(request), std::move(receiver), std::move(whenDone), ticket.cancelled, uptimeMs()}));
  if (!radio) radio = wifi.use();
  loop.post([this] { advance(); });  // Later, so that the caller has stored its ticket before anything is answered.
  return ticket;
}

void WebService::finish(const Job& job, WebResponse& response) {
  if (*job.cancelled) return;
  if (response.error != WebError::None) logWarning("web", "%s: %s (%d)", hostOf(job.request.url).c_str(), describe(response.error), response.status);
  if (!response.detail.empty()) logWarning("web", "%s", response.detail.c_str());
  *job.cancelled = true;  // Tells the ticket that this is over.
  job.whenDone(response);
}

bool WebService::answerWithoutNetwork(const std::shared_ptr<Job>& job, bool& mustWait) {
  mustWait = false;
  WebResponse response;
  const auto resting = restingUntilMs.find(hostOf(job->request.url));
  if (resting != restingUntilMs.end() && static_cast<int32_t>(resting->second - uptimeMs()) > 0) {
    response.error = WebError::HttpStatus;
    response.status = tooManyRequests;
    finish(*job, response);
    return true;
  }
  if (!wifi.isConnected()) {
    mustWait = wifi.isEnabled() && wifi.state() != WifiState::Off && uptimeMs() - job->queuedAtMs < connectionWaitMs && wifi.problem().empty();
    if (mustWait) return false;  // WifiChanged brings us back.
    response.error = WebError::Offline;
    finish(*job, response);
    return true;
  }
  // Certificates carry dates, so a clock that was never set would reject every server. It is being set right now.
  mustWait = !time.isTrusted() && time.syncState() == TimeSyncState::Running && uptimeMs() - job->queuedAtMs < connectionWaitMs;
  return false;
}

void WebService::advance() {
  for (size_t index = 0; index < queue.size() && running + runningDownloads < static_cast<int>(workers.size());) {
    const std::shared_ptr<Job> job = queue[index];
    if (job->request.isBackground ? runningDownloads >= parallelDownloads : running >= parallel) {
      ++index;
      continue;
    }
    queue.erase(queue.begin() + static_cast<std::ptrdiff_t>(index));
    bool mustWait = false;
    if (*job->cancelled || answerWithoutNetwork(job, mustWait)) continue;
    if (mustWait) {
      queue.insert(queue.begin() + static_cast<std::ptrdiff_t>(index), job);
      return;
    }
    if (start(job)) continue;
    WebResponse response;
    response.error = WebError::NoMemory;
    finish(*job, response);
  }
  if (running + runningDownloads > 0 || !queue.empty()) return;
  awake.release();
  radio.reset();
}

bool WebService::start(const std::shared_ptr<Job>& job) {
  const std::string origin = job->request.url.substr(0, job->request.url.find('/', job->request.url.find("://") + 3));
  Worker* chosen = nullptr;
  for (Worker& worker : workers) {
    if (worker.isBusy) continue;
    if (!chosen || worker.origin == origin || (chosen->origin != origin && worker.origin.empty())) chosen = &worker;
  }
  if (!chosen) return false;
  chosen->job = job;
  if (!chosen->hasTask) {
    chosen->hasTask = true;
    if (!startTask(webTask, [this, chosen] { work(*chosen); })) {
      chosen->hasTask = false;
      chosen->job = nullptr;
      return false;
    }
  }
  chosen->isBusy = true;
  ++(job->request.isBackground ? runningDownloads : running);
  awake = power.keepAwake(AwakeLock::System);
  chosen->wake.send(1);
  return true;
}

// Asks again when the trouble may pass, as long as nobody has seen any of the answer.
HttpResult WebService::fetch(HttpClient& client, const Job& job, WebResponse& response) {
  uint32_t pauseMs = firstPauseMs;
  for (int attemptsLeft = job.request.attempts - 1;; --attemptsLeft) {
    bool isSeen = false, isSpoilt = false;
    const auto headers = [&](const HttpHeaders& arrived) {
      isSpoilt = attemptsLeft > 0 && mayPass({WebError::HttpStatus, arrived.status});
      if (isSpoilt) return true;
      isSeen = true;
      response.headers = arrived;
      return !job.receiver.onHeaders || job.receiver.onHeaders(arrived);
    };
    const auto data = [&](const uint8_t* bytes, size_t length) {
      if (isSpoilt) return true;
      if (job.receiver.onData) return job.receiver.onData(bytes, length);
      response.body.insert(response.body.end(), bytes, bytes + length);
      return true;
    };
    HttpResult result;
    try {
      result = client.fetch(job.request, headers, data, *job.cancelled);
    } catch (const std::bad_alloc&) {
      client.disconnect();
      response.body = {};
      result.error = WebError::NoMemory;
    }
    if (attemptsLeft <= 0 || isSeen || !mayPass(result) || *job.cancelled) return result;
    const uint32_t wanted = result.retryAfterSeconds > 0 ? result.retryAfterSeconds * 1000 : pauseMs;
    if (wanted > longestPauseMs) return result;
    for (const uint32_t startedAtMs = uptimeMs(); uptimeMs() - startedAtMs < wanted && !*job.cancelled;) sleepMs(50);
    pauseMs *= 3;
  }
}

void WebService::work(Worker& worker) {
  int signal;
  while (worker.wake.receive(signal, idleConnectionMs)) {
    const std::shared_ptr<Job> job = std::move(worker.job);
    const auto response = std::make_shared<WebResponse>();
    HttpResult result = fetch(worker.client, *job, *response);
    response->error = result.error;
    response->status = result.status;
    response->retryAfterSeconds = result.retryAfterSeconds;
    response->isCut = result.isCut;
    response->detail = std::move(result.detail);
    loop.post([this, &worker, job, response, origin = worker.client.connectedTo()] {
      worker.isBusy = false;
      worker.origin = origin;
      --(job->request.isBackground ? runningDownloads : running);
      if (response->status == tooManyRequests) {
        restingUntilMs[hostOf(job->request.url)] = uptimeMs() + (response->retryAfterSeconds > 0 ? std::min(response->retryAfterSeconds, longestRestSeconds) : defaultRestSeconds) * 1000;
      }
      finish(*job, *response);
      advance();
    });
  }
  worker.client.disconnect();
  // Work that arrived at the very moment the wait ended would otherwise be left lying.
  loop.post([this, &worker] {
    worker.origin.clear();
    worker.hasTask = false;
    if (!worker.isBusy) return;
    int pending;
    worker.wake.receive(pending, 0);
    worker.hasTask = startTask(webTask, [this, &worker] { work(worker); });
    worker.wake.send(1);
  });
}

}  // namespace cyborg

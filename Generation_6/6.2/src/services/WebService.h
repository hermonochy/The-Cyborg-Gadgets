#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "../core/EventBus.h"
#include "../core/Memory.h"
#include "../hardware/HttpClient.h"
#include "PowerService.h"
#include "WifiService.h"

namespace cyborg {

struct WebResponse {
  WebError error = WebError::None;
  int status = 0;
  LargeVector<char> body;       // Empty when the request was streamed.
  uint32_t retryAfterSeconds = 0;
  bool isCut = false;           // At the request's limit.
  std::string detail;           // More about a failure than its kind says.
  HttpHeaders headers;
};

// For answers that should be used while they arrive. Both functions run on a web task, never at the same time.
struct WebStream {
  HttpClient::HeaderSink onHeaders = nullptr;
  HttpClient::Sink onData = nullptr;
};

// Fetches web addresses for every application, a few at a time, on tasks that exist only while there is work.
// Requests wait a while for a Wi-Fi connection that is being made, and keep the radio on until they are done.
class WebService {
 public:
  using Handler = std::function<void(const WebResponse&)>;  // Runs on the interface task.

  // Cancels its request when it is destroyed or replaced. The handler is then never called.
  class Ticket {
   public:
    Ticket() = default;
    Ticket(Ticket&&) noexcept = default;
    Ticket& operator=(Ticket&& other) noexcept;
    ~Ticket() { cancel(); }
    void cancel();
    bool isPending() const { return cancelled && !*cancelled; }

   private:
    friend class WebService;
    std::shared_ptr<std::atomic<bool>> cancelled;
  };

  WebService(MainLoop& mainLoop, EventBus& eventBus, TimeService& timeService, WifiService& wifiService, PowerService& powerService)
      : loop(mainLoop), events(eventBus), time(timeService), wifi(wifiService), power(powerService) {}

  static constexpr int mostParallel = 3, mostDownloads = 2;

  void begin();
  [[nodiscard]] Ticket get(HttpRequest request, Handler whenDone) { return stream(std::move(request), {}, std::move(whenDone)); }
  [[nodiscard]] Ticket stream(HttpRequest request, WebStream receiver, Handler whenDone);
  void setParallel(int requests, int downloads) {
    parallel = std::clamp(requests, 1, mostParallel);
    parallelDownloads = std::clamp(downloads, 1, mostDownloads);
  }
  bool isBusy() const { return !queue.empty() || running + runningDownloads > 0; }

 private:
  struct Job {
    HttpRequest request;
    WebStream receiver;
    Handler whenDone;
    std::shared_ptr<std::atomic<bool>> cancelled;
    uint32_t queuedAtMs;
  };

  // A task with one connection, which it keeps for a few seconds in case more is wanted from the same server.
  struct Worker {
    HttpClient client;
    std::string origin;  // Of its open connection, as the interface task knows it.
    bool isBusy = false;
    MessageQueue<int> wake{1};
    std::shared_ptr<Job> job;
    std::atomic<bool> hasTask{false};
  };

  void advance();
  bool answerWithoutNetwork(const std::shared_ptr<Job>& job, bool& mustWait);
  bool start(const std::shared_ptr<Job>& job);
  void work(Worker& worker);
  static HttpResult fetch(HttpClient& client, const Job& job, WebResponse& response);
  void finish(const Job& job, WebResponse& response);

  MainLoop& loop;
  EventBus& events;
  TimeService& time;
  WifiService& wifi;
  PowerService& power;
  EventBus::Subscription subscription;
  std::array<Worker, 4> workers;
  int parallel = 2, parallelDownloads = 1;
  std::deque<std::shared_ptr<Job>> queue;
  std::map<std::string, uint32_t> restingUntilMs;  // Servers that asked for fewer requests, by host name.
  PowerService::KeepAwake awake;
  WifiService::Use radio;
  int running = 0, runningDownloads = 0;
};

std::string urlEncode(const std::string& text);  // For one path segment or query value.

}  // namespace cyborg

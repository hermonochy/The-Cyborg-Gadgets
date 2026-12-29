#pragma once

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
  LargeVector<char> body;
  uint32_t retryAfterSeconds = 0;
};

// Fetches web addresses for every application, one at a time, on a task that exists only while there is work.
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

  void begin();
  [[nodiscard]] Ticket get(HttpRequest request, Handler whenDone);
  bool isBusy() const { return !queue.empty() || running; }

 private:
  struct Job {
    HttpRequest request;
    Handler whenDone;
    std::shared_ptr<std::atomic<bool>> cancelled;
    uint32_t queuedAtMs;
  };

  void advance();
  void finish(const Job& job, WebResponse& response);

  MainLoop& loop;
  EventBus& events;
  TimeService& time;
  WifiService& wifi;
  PowerService& power;
  EventBus::Subscription subscription;
  std::deque<std::shared_ptr<Job>> queue;
  std::map<std::string, uint32_t> restingUntilMs;  // Servers that asked for fewer requests, by host name.
  PowerService::KeepAwake awake;
  bool running = false;
};

std::string urlEncode(const std::string& text);  // For one path segment or query value.

}  // namespace cyborg

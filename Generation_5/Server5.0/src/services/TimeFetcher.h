#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "../core/MainLoop.h"
#include "../hardware/UdpQuery.h"
#include "NetworkTask.h"
#include "ServerClock.h"
#include "Settings.h"

namespace cyborg {

// Sets the clock from time servers on the internet, one after the other until one answers.
class TimeFetcher : public NetworkTask {
 public:
  TimeFetcher(MainLoop& loop, ServerClock& clock, const Settings& settings) : loop(loop), clock(clock), settings(settings) {}

  const char* name() const override { return "time"; }
  bool isDue() const override;
  void start() override;
  State state() override { return current; }
  void stop() override;

  void request() { isRequested = true; }  // Even if it is not due yet.

 private:
  void askNext();

  MainLoop& loop;
  ServerClock& clock;
  const Settings& settings;
  UdpQuery query;
  std::vector<std::string> servers;
  size_t next = 0;
  uint64_t nonce = 0;
  int64_t sentUs = 0;
  uint32_t round = 0;  // Answers to earlier questions are ignored.
  int timer = 0;
  State current = State::Done;
  bool isRequested = false;
};

}  // namespace cyborg

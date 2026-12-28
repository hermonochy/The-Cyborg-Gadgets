#pragma once

#include <functional>

namespace cyborg {

// SNTP client. Once started it sets the system clock whenever a server answers.
class NetworkTime {
 public:
  static void start(std::function<void()> whenSynchronised);  // The callback runs on a network task.
  static void stop();
};

}  // namespace cyborg

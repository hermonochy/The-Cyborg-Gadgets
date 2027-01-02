#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "../core/MainLoop.h"
#include "../hardware/WifiRadio.h"
#include "NetworkTask.h"
#include "SavedNetworks.h"
#include "ServerClock.h"
#include "Settings.h"

namespace cyborg {

// Goes online now and then: listens for networks, joins the best saved one if something needs the internet, lets the
// network tasks do their work, and switches the radio off again. Nothing else depends on it succeeding.
class WifiManager {
 public:
  enum class State : uint8_t { Off, Scanning, Joining, GettingAddress, Online, Pausing, Hosting };

  WifiManager(MainLoop& loop, WifiRadio& radio, SavedNetworks& networks, ServerClock& clock, const Settings& settings)
      : loop(loop), radio(radio), networks(networks), clock(clock), settings(settings) {}

  void begin();
  void add(NetworkTask& task) { tasks.push_back(&task); }

  std::function<void()> changed;
  std::function<bool()> isRadioNeededElsewhere;  // Large transfers over Bluetooth come first.

  bool isDue() const;
  int64_t nextDueUs() const;  // On the server's clock.
  // One cycle. When asked for by somebody it goes through even if nothing is due, and joins a network.
  void start(bool isWanted);
  void stop();
  // Only listens and reports. whenDone gets the networks in reach.
  bool scanFor(std::function<void(const std::vector<WifiNetwork>&)> whenDone);

  // Opens a network of the server's own, until stop(). Ends what is going on and takes it up again later.
  bool host(const std::string& name, const std::string& password);
  bool isScanningForSomebody() const { return onlyScans; }

  State state() const { return current; }
  bool isBusy() const { return current != State::Off; }
  WifiTrouble lastTrouble() const { return trouble; }
  const std::string& networkName() const { return joined; }

 private:
  void on(WifiRadio::Event event, WifiTrouble reason);
  void change(State state, uint32_t limitMs);
  void tooLate();
  void scanned();
  void tryNext();
  void join();
  void failed(WifiTrouble reason);
  void online();
  void startDueTasks();
  void watchTasks();
  void finish(bool isGood);
  bool hasWork() const;

  struct Candidate {
    SavedNetwork network;
    WifiNetwork seen;
    bool isSeen = false;
  };

  MainLoop& loop;
  WifiRadio& radio;
  SavedNetworks& networks;
  ServerClock& clock;
  const Settings& settings;
  std::vector<NetworkTask*> tasks, running;
  std::vector<Candidate> candidates;
  size_t candidate = 0;
  uint32_t attempt = 0;
  State current = State::Off;
  WifiTrouble trouble = WifiTrouble::None;
  std::string joined;
  RadioAddress address{};
  std::function<void(const std::vector<WifiNetwork>&)> scanDone;
  bool isWanted = false, onlyScans = false, hasTaskFailed = false;
  int timer = 0;
  uint32_t onlineSinceMs = 0;
  uint32_t cycle = 0;
};

const char* textOf(WifiManager::State state);

}  // namespace cyborg

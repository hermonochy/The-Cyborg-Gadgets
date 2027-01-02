#pragma once

#include <atomic>
#include <map>
#include <memory>
#include <string>

#include "../core/EventBus.h"
#include "../core/JobRunner.h"
#include "../core/Scheduler.h"
#include "../hardware/NameResolver.h"
#include "../hardware/SecureConnection.h"
#include "SettingsService.h"

namespace cyborg {

class TimeService;

struct LookupProvider {
  const char* name;
  const char* certificateName;
  const char* addresses[2];
  const char* description;
};
const LookupProvider* providerOf(NameLookup choice);  // nullptr for the network's own server.

// Asks for the addresses of servers over an encrypted connection (DNS over TLS), so that neither the network nor the
// internet provider reads which servers the watch talks to from its questions. Every part of the system uses it
// without knowing. A server's name can still be seen while a connection to it is made.
class NameLookupService {
 public:
  enum class State : uint8_t { Unused, Private, Unreachable };

  NameLookupService(MainLoop& mainLoop, EventBus& eventBus, Scheduler& deadlineScheduler, SettingsService& settingsService, TimeService& timeService);

  void begin();
  names::Answer resolve(const std::string& name, uint32_t& address);  // From any task but the interface's. Blocks.
  State state() const { return current; }
  void forget();  // What it has been asked.

 private:
  struct Request;
  struct Known {
    uint32_t address = 0;
    uint32_t untilMs = 0;
    bool exists = true;
  };

  names::Answer ask(const LookupProvider& provider, const std::string& name, Known& found);  // On the lookup task.

  EventBus& events;
  Scheduler& scheduler;
  SettingsService& settings;
  TimeService& time;
  JobRunner jobs;
  EventBus::Subscription subscription;
  SecureConnection connection;       // Belongs to the lookup task, as does the next one.
  const LookupProvider* connectedTo = nullptr;
  std::atomic<const LookupProvider*> chosen{nullptr};
  std::atomic<bool> asksNetworkInstead{true};
  std::atomic<State> current{State::Unused};
  std::atomic<uint32_t> unreachableUntilMs{0};
  std::atomic<uint32_t> lastAskedMs{0};
  std::atomic<bool> isConnected{false};
  Mutex mutex;
  std::map<std::string, Known> known;
};

}  // namespace cyborg

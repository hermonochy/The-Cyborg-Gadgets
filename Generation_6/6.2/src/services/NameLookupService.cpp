#include "NameLookupService.h"

#include <algorithm>

#include "../core/Log.h"
#include "../hardware/SystemInfo.h"
#include "../web/DnsMessage.h"
#include "TimeService.h"

namespace cyborg {

namespace {

constexpr TaskConfig lookupTask{"lookup", 12288, 3, Core::System, true};
constexpr LookupProvider providers[] = {
    {"Quad9", "dns.quad9.net", {"9.9.9.9", "149.112.112.112"}, "A foundation in Switzerland. Also refuses names known for malware."},
    {"Digitale Gesellschaft", "dns.digitale-gesellschaft.ch", {"185.95.218.42", "185.95.218.43"}, "A digital rights society in Switzerland. Refuses nothing."},
};
constexpr int lookupPort = 853;
constexpr uint32_t connectTimeoutMs = 4000, answerTimeoutMs = 4000;
constexpr uint32_t longestWaitMs = 15000;          // For callers, whatever happens.
constexpr uint32_t avoidUnreachableForMs = 120000;
constexpr uint32_t idleConnectionMs = 15000;
constexpr uint32_t rememberMissingMs = 60000;
constexpr size_t mostKnown = 64;

bool isAhead(uint32_t momentMs) { return static_cast<int32_t>(momentMs - uptimeMs()) > 0; }

}  // namespace

struct NameLookupService::Request {
  Signal done;
  names::Answer answer = names::Answer::Failed;
  Known found;
};

const LookupProvider* providerOf(NameLookup choice) {
  const int index = static_cast<int>(choice) - 1;
  return index < 0 || index >= static_cast<int>(sizeof(providers) / sizeof(providers[0])) ? nullptr : &providers[index];
}

NameLookupService::NameLookupService(MainLoop& mainLoop, EventBus& eventBus, Scheduler& deadlineScheduler, SettingsService& settingsService, TimeService& timeService)
    : events(eventBus), scheduler(deadlineScheduler), settings(settingsService), time(timeService), jobs(mainLoop, lookupTask) {}

void NameLookupService::begin() {
  const auto readSettings = [this] {
    const LookupProvider* wanted = providerOf(settings.get().nameLookup);
    asksNetworkInstead = settings.get().asksNetworkInstead;
    if (chosen.exchange(wanted) == wanted) return;
    unreachableUntilMs = uptimeMs();
    current = State::Unused;
    forget();
  };
  readSettings();
  subscription = events.subscribe([this, readSettings](const Event& event) {
    if (event.type == EventType::SettingsChanged) readSettings();
    if (event.type == EventType::WifiChanged) unreachableUntilMs = uptimeMs();
  });
  scheduler.add([this](int64_t nowMs) { return isConnected ? nowMs + std::max<int32_t>(1000, static_cast<int32_t>(lastAskedMs + idleConnectionMs - uptimeMs())) : noDeadline; },
                [this](int64_t) {
                  if (!isConnected || uptimeMs() - lastAskedMs < idleConnectionMs) return;
                  jobs.submit([this] {
                    connection.close();
                    isConnected = false;
                  });
                },
                false);
  names::setResolver([this](const char* name, uint32_t& address) { return resolve(name, address); });
}

void NameLookupService::forget() {
  LockGuard guard(mutex);
  known.clear();
}

names::Answer NameLookupService::resolve(const std::string& name, uint32_t& address) {
  const LookupProvider* provider = chosen;
  if (!provider || web::isLocalName(name)) return names::Answer::Unasked;
  {
    LockGuard guard(mutex);
    const auto entry = known.find(name);
    if (entry != known.end() && isAhead(entry->second.untilMs)) {
      address = entry->second.address;
      return entry->second.exists ? names::Answer::Found : names::Answer::Unknown;
    }
  }
  const names::Answer otherwise = asksNetworkInstead ? names::Answer::Unasked : names::Answer::Failed;
  if (asksNetworkInstead && isAhead(unreachableUntilMs)) return otherwise;

  const auto request = std::make_shared<Request>();
  jobs.submit([this, provider, name, request] {
    request->answer = ask(*provider, name, request->found);
    request->done.give();
  });
  if (!request->done.take(longestWaitMs) || request->answer == names::Answer::Failed) {
    current = State::Unreachable;
    unreachableUntilMs = uptimeMs() + avoidUnreachableForMs;
    logWarning("lookup", "%s did not answer", provider->name);
    return otherwise;
  }
  current = State::Private;
  address = request->found.address;
  LockGuard guard(mutex);
  if (known.size() >= mostKnown) {
    known.erase(std::min_element(known.begin(), known.end(), [](const auto& a, const auto& b) { return static_cast<int32_t>(a.second.untilMs - b.second.untilMs) < 0; }));
  }
  known[name] = request->found;
  return request->answer;
}

names::Answer NameLookupService::ask(const LookupProvider& provider, const std::string& name, Known& found) {
  uint16_t number = 0;
  systeminfo::fillRandom(&number, sizeof(number));
  const std::string question = web::dnsQuestion(name, number);
  if (question.empty()) return names::Answer::Unknown;
  if (asksNetworkInstead && isAhead(unreachableUntilMs)) return names::Answer::Failed;  // Found out while this one was waiting.
  lastAskedMs = uptimeMs();
  if (connectedTo != &provider) connection.close();
  // A connection that was kept may have been closed by the other side, so there is always one new one to try.
  for (int attempt = connection.isOpen() ? 0 : 1; attempt < 3; ++attempt) {
    if (!connection.isOpen()) {
      SecureConnection::Target target;
      target.host = provider.addresses[attempt - 1];
      target.port = lookupPort;
      target.certificateName = provider.certificateName;
      target.timeoutMs = connectTimeoutMs;
      if (!connection.open(target)) {
        logWarning("lookup", "%s: %s %s", target.host.c_str(), describe(connection.error()), connection.detail().c_str());
        // Where one of its servers cannot be reached, the network does not want them to be, and the next would cost as much time.
        if (asksNetworkInstead && connection.error() == WebError::Timeout) break;
        continue;
      }
      connectedTo = &provider;
      isConnected = true;
      scheduler.invalidate();
    }
    const uint32_t askedAtMs = uptimeMs();
    std::string received;
    if (connection.write(question.data(), question.size())) {
      while (uptimeMs() - askedAtMs < answerTimeoutMs) {
        const size_t wanted = received.size() < 2 ? 2 : 2 + (static_cast<size_t>(static_cast<uint8_t>(received[0])) << 8 | static_cast<uint8_t>(received[1]));
        if (received.size() >= 2 && received.size() >= wanted) break;
        char buffer[512];
        const size_t count = connection.read(buffer, std::min(sizeof(buffer), wanted - received.size()), answerTimeoutMs);
        if (count == 0) break;
        received.append(buffer, count);
      }
    }
    lastAskedMs = uptimeMs();
    const web::DnsAnswer answer = web::readDnsAnswer(received.size() > 2 ? std::string_view(received).substr(2) : "", name, number);
    switch (answer.kind) {
      case web::DnsAnswer::Kind::Found:
        found = {answer.address, uptimeMs() + std::max<uint32_t>(answer.seconds, 30) * 1000, true};
        return names::Answer::Found;
      case web::DnsAnswer::Kind::NoSuchName:
        found = {0, uptimeMs() + rememberMissingMs, false};
        return names::Answer::Unknown;
      case web::DnsAnswer::Kind::Refused:
      case web::DnsAnswer::Kind::Damaged:
        connection.close();
        break;
    }
  }
  isConnected = connection.isOpen();
  return names::Answer::Failed;
}

}  // namespace cyborg

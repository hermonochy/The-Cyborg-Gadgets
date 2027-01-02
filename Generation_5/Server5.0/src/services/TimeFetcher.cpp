#include "TimeFetcher.h"

#include <array>
#include <cstring>

#include "../core/Log.h"
#include "../hardware/SystemClock.h"
#include "NtpPacket.h"

namespace cyborg {

namespace {

constexpr uint32_t answerWithinMs = 3'000;
constexpr int rounds = 2;

}  // namespace

bool TimeFetcher::isDue() const {
  return isRequested || clock.state() != link::TimeState::Valid || clock.source() != link::TimeSource::Network ||
         clock.secondsSinceSync() >= settings.get().timeSyncHours * 3600;
}

void TimeFetcher::start() {
  stop();
  const Config& config = settings.get();
  servers.clear();
  for (int index = 0; index < rounds; ++index) {
    for (const std::string* server : {&config.timeServer1, &config.timeServer2, &config.timeServer3}) {
      if (!server->empty()) servers.push_back(*server);
    }
  }
  next = 0;
  current = State::Working;
  askNext();
}

void TimeFetcher::stop() {
  query.stop();
  loop.cancel(timer);
  ++round;
}

void TimeFetcher::askNext() {
  stop();
  if (next >= servers.size()) {
    current = State::Failed;
    return;
  }
  const std::string& server = servers[next++];
  fillRandom(&nonce, sizeof(nonce));
  const uint32_t thisRound = round;
  timer = loop.after(answerWithinMs, [this] {
    timer = 0;
    askNext();
  });
  const bool isAsked = query.start(
      server, ntp::port,
      [this](uint8_t* packet, size_t) {
        sentUs = systemclock::nowUs();
        return ntp::makeRequest(packet, nonce);
      },
      [this, thisRound](const uint8_t* data, size_t length) {
        const int64_t receivedUs = systemclock::nowUs();
        std::array<uint8_t, ntp::packetSize> packet{};
        std::memcpy(packet.data(), data, std::min(length, packet.size()));
        loop.post([this, thisRound, packet, length, receivedUs] {
          if (thisRound != round || current != State::Working) return;
          int64_t offsetUs = 0, delayUs = 0;
          const ntp::Verdict verdict = ntp::readAnswer(packet.data(), length, nonce, sentUs, receivedUs, offsetUs, delayUs);
          if (verdict == ntp::Verdict::Invalid) return;  // Perhaps the real answer is still coming.
          if (verdict == ntp::Verdict::Unwilling) return askNext();
          stop();
          logInfo("time", "answer from %s after %ld ms", servers[next - 1].c_str(), static_cast<long>(delayUs / 1000));
          clock.set(systemclock::nowUs() + offsetUs, link::TimeSource::Network);
          isRequested = false;
          current = State::Done;
        });
      });
  if (!isAsked) loop.cancel(timer), timer = loop.after(1, [this] { askNext(); });
}

}  // namespace cyborg

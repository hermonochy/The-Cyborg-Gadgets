#include "LockService.h"

#include <Preferences.h>

#include <algorithm>
#include <memory>
#include <utility>

#include "../core/Sha256.h"
#include "../hardware/SystemInfo.h"

namespace cyborg {

namespace {

constexpr const char* storageNamespace = "lock";
constexpr size_t saltBytes = 16;
constexpr int rounds = 15000;  // About a third of a second.
constexpr uint16_t freeFailures = 5;
constexpr uint32_t waits[] = {30, 60, 300, 900};  // Seconds after the fifth, sixth, ... wrong PIN.

}  // namespace

void LockService::begin() {
  Preferences preferences;
  if (!preferences.begin(storageNamespace, true)) return;
  isSet = preferences.isKey("digest") && preferences.isKey("salt") && preferences.getBytesLength("digest") == sizeof(Digest) && preferences.getBytesLength("salt") == saltBytes;
  if (isSet) failures = preferences.getUShort("failures");
  preferences.end();
  locked = isSet;
  setWait();
}

void LockService::setPin(const std::string& pin, std::function<void()> whenDone) {
  std::string salt(saltBytes, '\0');
  systeminfo::fillRandom(salt.data(), salt.size());
  const auto digest = std::make_shared<Digest>();
  jobs.submit([pin, salt, digest] { *digest = slowDigest(pin, salt, rounds); }, [this, salt, digest, whenDone = std::move(whenDone)] {
    Preferences preferences;
    if (!preferences.begin(storageNamespace, false)) return;
    preferences.putBytes("salt", salt.data(), salt.size());
    preferences.putBytes("digest", digest->data(), digest->size());
    preferences.putUShort("failures", 0);
    preferences.end();
    isSet = true;
    failures = 0;
    mustWait = false;
    whenDone();
  });
}

void LockService::removePin() {
  Preferences preferences;
  if (preferences.begin(storageNamespace, false)) preferences.clear();
  preferences.end();
  isSet = locked = mustWait = false;
  failures = 0;
  events.post({EventType::LockChanged});
}

void LockService::lock() {
  if (!isSet || locked) return;
  locked = true;
  events.post({EventType::LockChanged});
}

void LockService::noteScreenOff() {
  isScreenOff = true;
  screenOffAtMs = uptimeMs();
}

void LockService::lockIfDue() {
  if (!std::exchange(isScreenOff, false)) return;
  if (uptimeMs() - screenOffAtMs >= settings.get().lockAfterSeconds * 1000u) lock();
}

uint32_t LockService::secondsToWait() const {
  const int32_t left = static_cast<int32_t>(waitUntilMs - uptimeMs());
  return mustWait && left > 0 ? static_cast<uint32_t>(left + 999) / 1000 : 0;
}

void LockService::setWait() {
  mustWait = failures >= freeFailures;
  constexpr size_t steps = sizeof(waits) / sizeof(waits[0]);
  if (mustWait) waitUntilMs = uptimeMs() + waits[std::min<size_t>(failures - freeFailures, steps - 1)] * 1000;
}

void LockService::saveFailures() const {
  Preferences preferences;
  if (preferences.begin(storageNamespace, false)) preferences.putUShort("failures", failures);
  preferences.end();
}

void LockService::tryPin(const std::string& pin, std::function<void(bool)> whenDone) {
  if (checking || secondsToWait() > 0) return;
  checking = true;
  // Counted before the answer is known, so that cutting the power at the right moment gains nothing.
  ++failures;
  saveFailures();
  std::string salt(saltBytes, '\0'), stored(sizeof(Digest), '\0');
  Preferences preferences;
  const bool isReadable = preferences.begin(storageNamespace, true) && preferences.getBytes("salt", salt.data(), salt.size()) == salt.size() &&
                          preferences.getBytes("digest", stored.data(), stored.size()) == stored.size();
  preferences.end();
  const auto digest = std::make_shared<Digest>();
  jobs.submit([pin, salt, digest] { *digest = slowDigest(pin, salt, rounds); }, [this, isReadable, stored, digest, whenDone = std::move(whenDone)] {
    checking = false;
    Digest wanted;
    std::copy(stored.begin(), stored.end(), wanted.begin());
    const bool isRight = isReadable && isSame(wanted, *digest);
    if (isRight) {
      failures = 0;
      saveFailures();
      if (std::exchange(locked, false)) events.post({EventType::LockChanged});
    }
    setWait();
    whenDone(isRight);
  });
}

}  // namespace cyborg

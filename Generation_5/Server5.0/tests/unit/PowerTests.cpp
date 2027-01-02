#include <random>

#include "../Bench.h"
#include "../../src/config/Version.h"

using namespace cyborg;

TEST(nothingImportantIsEverSleptAway) {
  Config config;
  std::mt19937 random(1);
  int sleeps = 0;
  for (int turn = 0; turn < 200'000; ++turn) {
    const uint32_t bits = random();
    PowerFacts facts;
    facts.connections = (bits & 3) == 0;
    facts.isProcessing = (bits >> 2 & 7) == 0;
    facts.isTransferring = (bits >> 5 & 7) == 0;
    facts.isUpdating = (bits >> 8 & 7) == 0;
    facts.isWifiBusy = (bits >> 11 & 7) == 0;
    facts.isOnline = (bits >> 14 & 7) == 0;
    facts.isMaintenance = (bits >> 17 & 7) == 0;
    facts.isUsbConnected = (bits >> 20 & 7) == 0;
    facts.isButtonPressed = (bits >> 23 & 7) == 0;
    facts.isOnTrial = (bits >> 26 & 7) == 0;
    facts.isMemoryLow = (bits >> 29) == 0;
    facts.isStreaming = random() % 8 == 0;
    facts.quietMs = random() % 10'000'000;
    facts.dueInMs = random() % 100'000;
    const PowerDecision decision = decidePower(facts, config);
    if (decision.sleep == PowerDecision::Sleep::None) continue;
    ++sleeps;
    CHECK(facts.connections == 0 && !facts.isProcessing && !facts.isTransferring && !facts.isUpdating && !facts.isWifiBusy && !facts.isOnline);
    CHECK(!facts.isMaintenance && !facts.isUsbConnected && !facts.isButtonPressed && !facts.isOnTrial && !facts.isStreaming);
    CHECK(decision.sleepMs <= facts.dueInMs && decision.sleepMs > 0);
    if (checksFailed > 5) return;
  }
  CHECK(sleeps > 1'000);
}

TEST(aLonelyServerSleepsMostOfTheTime) {
  Bench bench;
  EQUAL(bench.app->settings.set("power.deepafter", "30"), Status::Ok);
  bench.run(29 * 60'000);
  EQUAL(bench.deepSleeps, 0);
  CHECK(host::lightSleeps > 100);
  bench.run(60 * 60'000);
  CHECK(bench.deepSleeps > 60);
  EQUAL(bench.app->system.startReason, WakeReason::Timer);
  // How much of a deep-sleep hour is awake: a window and the start.
  const uint64_t before = bench.deepSleptUs, startedAt = host::nowUs();
  const int sleepsBefore = bench.deepSleeps;
  bench.run(60 * 60'000);
  const double share = 1 - static_cast<double>(bench.deepSleptUs - before) / static_cast<double>(host::nowUs() - startedAt);
  printf("  awake %.1f %% of the time in deep sleep, %d windows an hour\n", 100 * share, bench.deepSleeps - sleepsBefore);
  CHECK(share < 0.05);
  // Still found, by a gadget that is patient enough.
  Gadget gadget(bench);
  EQUAL(gadget.pair(), Status::Ok);
}

TEST(usbKeepsTheServerAwake) {
  Bench bench;
  host::isUsbConnected = true;
  bench.run(3 * 3'600'000);
  EQUAL(host::lightSleeps + bench.deepSleeps, 0);
}

TEST(aTouchIsOneTouch) {
  Bench bench;
  bench.run(10'000);
  bench.touch(150);
  EQUAL(host::scans, 0);  // Nothing to look for without a saved network,
  CHECK(host::air.isListening);  // but gadgets are.
  bench.run(20'000);
  // However long it is held, it is one long touch.
  bench.touch(9'000);
  CHECK(bench.app->system.isMaintenance);
  CHECK(host::air.advertisement.flags & 16);
  bench.touch(3'000);
  CHECK(!bench.app->system.isMaintenance);
  // Bouncing contacts.
  for (int bounce = 0; bounce < 5; ++bounce) {
    host::setButton(true);
    bench.run(8);
    host::setButton(false);
    bench.run(8);
  }
  CHECK(!bench.app->system.isMaintenance);
  // Maintenance ends by itself.
  bench.touch(3'000);
  CHECK(bench.app->system.isMaintenance);
  bench.run(4 * 60'000);
  CHECK(!bench.app->system.isMaintenance);
}

TEST(aTouchWakesTheServer) {
  for (const uint64_t hours : {0, 4}) {  // From light and from deep sleep.
    Bench bench;
    bench.run(120'000 + hours * 3'600'000);
    CHECK(hours == 0 ? host::lightSleeps > 0 : bench.deepSleeps > 0);
    // Even one that is over before the server has started.
    host::setButton(true);
    bench.turn();
    bench.run(5);
    host::setButton(false);
    bench.run(500);
    bench.touch(150);
    CHECK(host::air.isAdvertising);
    const int sleeps = host::lightSleeps + bench.deepSleeps;
    bench.run(20'000);
    EQUAL(host::lightSleeps + bench.deepSleeps, sleeps);  // Attentive for a while.
  }
}

TEST(aBagOnTheButtonDoesNotEmptyTheBattery) {
  Bench bench;
  host::setButton(true);
  bench.run(6 * 3'600'000);
  const uint64_t slept = host::lightSleptUs + bench.deepSleptUs;
  CHECK(slept > 5 * 3'600'000'000ULL);
  CHECK(!bench.app->system.isMaintenance);
  host::setButton(false);
  bench.run(60'000);
  bench.touch(2'500);  // And afterwards it works as before.
  CHECK(bench.app->system.isMaintenance);
}

TEST(aTransferOutlastsEveryTimer) {
  Bench bench;
  Gadget gadget(bench);
  EQUAL(gadget.pair(), Status::Ok);
  RemoteFile file;
  EQUAL(gadget.server.open("/slow", link::OpenMode::Write, file), Status::Ok);
  for (int piece = 0; piece < 20; ++piece) {
    EQUAL(file.write("0123456789", 10), 10u);
    CHECK(file.flush());
    gadget.server.poll(20'000);
  }
  EQUAL(file.close(), Status::Ok);
  EQUAL(bench.contents("/slow").size(), 200u);
  EQUAL(host::lightSleeps + bench.deepSleeps, 0);
}

TEST(theServerCanBeFoundWhileItNaps) {
  Bench bench;
  Gadget gadget(bench);
  EQUAL(gadget.pair(), Status::Ok);
  for (int turn = 0; turn < 20; ++turn) {
    gadget.server.disconnect();
    bench.run(100'000 + static_cast<uint64_t>(turn) * 777);
    EQUAL(gadget.connect(), Status::Ok);
  }
  CHECK(host::lightSleeps > 20);
  gadget.server.disconnect();
  host::air.longestSilenceUs = 0;
  bench.run(8 * 60'000);
  const double napping = static_cast<double>(host::air.longestSilenceUs) / 1e6;
  bench.run(3 * 3'600'000);
  CHECK(bench.deepSleeps > 0);
  const double deep = static_cast<double>(host::air.longestSilenceUs) / 1e6;
  printf("  not to be found for %.1f s at a time while napping, %.1f s in deep sleep\n", napping, deep);
  CHECK(napping > 4 && napping < 6 && deep > 15 && deep < 22);  // Below the 25 s for which the library looks.
  EQUAL(gadget.connect(), Status::Ok);
  // The card is still usable after all that.
  EQUAL(gadget.server.writeFile("/f", "x"), Status::Ok);
}

TEST(weeksPassWithoutTrace) {
  Bench bench;
  Gadget gadget(bench);
  EQUAL(gadget.pair(), Status::Ok);
  host::networks = {{"N", "password"}};
  EQUAL(gadget.server.saveNetwork("N", "password"), Status::Ok);
  gadget.server.disconnect();
  // Past the 49.7 days after which a 32-bit millisecond counter begins anew.
  EQUAL(bench.app->settings.set("power.deepafter", "0"), Status::Ok);
  EQUAL(bench.app->settings.set("wifi.scan", "60"), Status::Ok);
  EQUAL(bench.app->settings.set("power.nap", "60"), Status::Ok);
  for (int day = 0; day < 52; ++day) {
    bench.run(24 * 3'600'000ULL);
    EQUAL(gadget.connect(), Status::Ok);
    ServerTime time;
    EQUAL(gadget.server.getTime(time), Status::Ok);
    CHECK(std::llabs(time.utcUs - host::trueUtcUs()) < 200'000);
    EQUAL(gadget.server.appendFile("/log", "day\n"), Status::Ok);
    gadget.server.disconnect();
  }
  EQUAL(bench.boots, 1);
  EQUAL(bench.contents("/log").size(), 52u * 4);
  EQUAL(bench.damage(), std::string());
}

// ---- Firmware ----

namespace {

std::string image(size_t length = 200'000) {
  std::string text = pattern(length, 77);
  text[0] = '\xE9';
  text[12] = 5;
  text[13] = 0;
  return text.replace(150'000, std::string(firmwareMark).size(), firmwareMark);
}

std::array<uint8_t, 32> digestOf(const std::string& text) {
  Sha256 sha;
  sha.add(text.data(), text.size());
  return sha.finish();
}

ServerClient::Source from(const std::string& text) {
  return [&text](uint32_t offset, uint8_t* buffer, size_t room) {
    const size_t part = std::min(room, text.size() - offset);
    std::copy_n(text.data() + offset, part, buffer);
    return part;
  };
}

}  // namespace

TEST(firmwareUpdatesNeedTheRightImageAndTheButton) {
  Bench bench;
  Gadget gadget(bench);
  EQUAL(gadget.pair(), Status::Ok);
  const std::string good = image();
  const auto send = [&](const std::string& text, const std::string& hashed) { return gadget.server.updateFirmware(static_cast<uint32_t>(text.size()), digestOf(hashed), from(text)); };
  EQUAL(send(good, good), Status::FirmwareLocked);  // Nobody has touched the server.
  bench.touch(2'500);
  std::string damaged = good, foreign = good, otherChip = good, notAnImage = good;
  damaged[100'000] ^= 1;
  foreign[150'003] ^= 1;
  otherChip[12] = 9;  // An ESP32-S3.
  notAnImage[0] = 0;
  EQUAL(send(damaged, good), Status::ChecksumMismatch);
  EQUAL(send(foreign, foreign), Status::FirmwareRejected);
  EQUAL(send(otherChip, otherChip), Status::FirmwareRejected);
  EQUAL(send(notAnImage, notAnImage), Status::FirmwareRejected);
  EQUAL(send(good.substr(0, 1000), good.substr(0, 1000)), Status::FirmwareRejected);
  CHECK(!host::isFirmwareSelected);
  EQUAL(gadget.server.updateFirmware(3'000'000, {}, from(good)), Status::TooLarge);
  // Broken off in the middle and continued.
  gadget.link.framesUntilLoss = 200;
  gadget.link.frames = 0;
  EQUAL(send(good, good), Status::Ok);
  CHECK(gadget.link.frames < 680);  // 590 without the loss.
  CHECK(host::isFirmwareSelected && host::receivedFirmware == std::vector<uint8_t>(good.begin(), good.end()));
  const int boots = bench.boots;
  host::isOnTrial = true;
  bench.run(3'000);
  EQUAL(bench.boots, boots + 1);  // Started by itself.
  CHECK(host::isOnTrial);
  bench.run(30'000);
  CHECK(!host::isOnTrial);
}

TEST(onlyOwnersUpdate) {
  Bench bench;
  Gadget owner(bench, 1), other(bench, 2);
  EQUAL(owner.pair(), Status::Ok);
  bench.touch(2'500);
  EQUAL(other.pair(), Status::Ok);
  const std::string good = image();
  EQUAL(other.server.updateFirmware(static_cast<uint32_t>(good.size()), digestOf(good), from(good)), Status::PermissionDenied);
  EQUAL(owner.server.changeSetting("update.allowed", "off"), Status::Ok);
  EQUAL(owner.server.updateFirmware(static_cast<uint32_t>(good.size()), digestOf(good), from(good)), Status::FirmwareLocked);
}

TEST(aRadioThatDoesNotStartLeadsToANewBeginning) {
  Bench bench;
  bench.run(60'000);
  host::air.failsToStart = true;
  const int boots = bench.boots;
  bench.runUntil([&] { return bench.boots > boots; }, 60'000);
  CHECK(bench.boots > boots);
  CHECK(bench.say("info").find("Server 5.0") != std::string::npos);  // The serial port still answers.
  host::air.failsToStart = false;
  bench.run(15'000);
  CHECK(host::air.isAdvertising || host::lightSleeps > 0);
}

TEST(littleMemoryLeadsToANewBeginning) {
  Bench bench;
  bench.run(60'000);
  EQUAL(bench.deepSleeps, 0);
  host::largestFreeBlock = 20'000;
  bench.run(20'000);
  CHECK(bench.deepSleeps > 0);
  host::largestFreeBlock = 100'000;
}

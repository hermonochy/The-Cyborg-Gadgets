#include "../../src/hardware/SystemInfo.h"
#include "../../src/services/DocumentCache.h"
#include "../../src/services/WebService.h"
#include "../host/HostState.h"
#include "Bench.h"
#include "Check.h"

using namespace cyborg;

namespace {

WifiService& newWifi(Bench& bench) {
  host::state().networks = {{"Home", -50, WifiSecurity::Wpa2, 6}, {"Cafe", -70, WifiSecurity::Open, 1}};
  host::state().wifiPassword = "secret123";
  host::state().wifiAnswers = true;
  auto* wifi = new WifiService(bench.loop, bench.events, bench.jobs, bench.scheduler, bench.settings, bench.time, bench.identity);
  wifi->begin();
  if (wifi->isEnabled()) wifi->setEnabled(false);
  wifi->forgetAll();
  wifi->setEnabled(true);
  bench.pump(20);
  return *wifi;
}

}  // namespace

TEST(silentNetworkIsGivenUp) {
  Bench& bench = newBench();
  WifiService& wifi = newWifi(bench);
  host::state().wifiAnswers = false;
  wifi.connect("Home", "secret123");
  bench.pump(20);
  CHECK(wifi.state() == WifiState::Connecting);
  host::state().clockOffsetUs += 21000000;
  bench.pump(20);
  CHECK(wifi.state() == WifiState::Idle);
  EQUAL(wifi.problem(), "No answer from the network");
  CHECK(!wifi.isSaved("Home"));
  wifi.setEnabled(false);
}

TEST(missingNetworkIsExplained) {
  Bench& bench = newBench();
  WifiService& wifi = newWifi(bench);
  wifi.connect("Nowhere", "secret123");
  bench.pump(40);
  CHECK(wifi.state() == WifiState::Idle);
  EQUAL(wifi.problem(), "This network is out of range");
  wifi.setEnabled(false);
}

TEST(lostConnectionComesBackByItself) {
  Bench& bench = newBench();
  WifiService& wifi = newWifi(bench);
  wifi.connect("Home", "secret123");
  bench.pump(60);
  CHECK(wifi.isConnected());
  EQUAL(wifi.linkInfo().address, "192.168.1.57");
  for (int round = 0; round < 3; ++round) {
    host::dropWifi();
    bench.pump(5);
    CHECK(!wifi.isConnected());
    host::state().clockOffsetUs += 3000000;
    bench.pump(80);
    CHECK(wifi.isConnected());
  }
  // While the network is away, attempts become rarer instead of piling up.
  host::state().networks.clear();
  host::dropWifi();
  for (int minute = 0; minute < 10; ++minute) {
    host::state().clockOffsetUs += 60000000;
    bench.pump(20);
    CHECK(wifi.state() == WifiState::Idle);
  }
  wifi.setEnabled(false);
}

TEST(clockJumpsDoNotDisturbWifi) {
  Bench& bench = newBench();
  WifiService& wifi = newWifi(bench);
  host::state().wifiAnswers = false;
  wifi.connect("Home", "secret123");
  bench.pump(10);
  host::state().utcOffsetSeconds += 40LL * 365 * 86400;  // Network time arrives on a watch whose clock was never set.
  bench.scheduler.invalidate();
  bench.pump(10);
  CHECK(wifi.state() == WifiState::Connecting);  // Still within its twenty seconds.
  host::state().utcOffsetSeconds -= 40LL * 365 * 86400;
  bench.scheduler.invalidate();
  host::state().clockOffsetUs += 21000000;
  bench.pump(20);
  CHECK(wifi.state() == WifiState::Idle);
  wifi.setEnabled(false);
}

TEST(lateScanResultsDoNotCancelTheNextAttempt) {
  Bench& bench = newBench();
  WifiService& wifi = newWifi(bench);
  wifi.connect("Home", "secret123");
  bench.pump(60);
  CHECK(wifi.isConnected());
  wifi.setEnabled(false);
  bench.pump(5);
  wifi.setEnabled(true);
  for (int wait = 0; wait < 50 && !wifi.isScanning(); ++wait) bench.pump(1);
  CHECK(wifi.isScanning());
  host::state().clockOffsetUs += 16000000;  // The scan takes too long and is given up,
  bench.pump(60);                           // and then its results arrive after all.
  CHECK(!wifi.isConnected());
  host::state().clockOffsetUs += 3000000;
  bench.pump(100);
  CHECK(wifi.isConnected());
  wifi.setEnabled(false);
  bench.pump(20);
}

TEST(repeatedSwitchingLeavesNoAttemptBehind) {
  Bench& bench = newBench();
  WifiService& wifi = newWifi(bench);
  wifi.connect("Home", "secret123");
  bench.pump(60);
  for (int round = 0; round < 20; ++round) {
    wifi.setEnabled(false);
    bench.pump(round % 4);
    wifi.setEnabled(true);
    bench.pump(round % 3);
    if (round % 5 == 0) wifi.scan();
    if (round % 7 == 0) wifi.connect("Home", "secret123");
  }
  host::state().clockOffsetUs += 21000000;
  bench.pump(100);
  host::state().clockOffsetUs += 21000000;
  bench.pump(100);
  CHECK(wifi.isConnected());
  wifi.setEnabled(false);
  bench.pump(20);
  CHECK(wifi.state() == WifiState::Off);
}

TEST(addressesAreEncoded) {
  EQUAL(urlEncode("ice cream"), "ice%20cream");
  EQUAL(urlEncode("a/b?c=d&e"), "a%2Fb%3Fc%3Dd%26e");
  EQUAL(urlEncode("naïve"), "na%C3%AFve");
}

TEST(documentCacheKeepsTheMostUseful) {
  Bench& bench = newBench();
  DocumentCache cache(bench.store, bench.time, "cachetest", 3);
  cache.begin();
  cache.clear(true);
  JsonDocument document;
  for (const char* key : {"one", "two", "three"}) {
    document["value"] = key;
    cache.save(key, document);
  }
  bench.pump(30);
  cache.setProtected("one", true);
  JsonDocument loaded;
  CHECK(cache.load("two", loaded));
  document["value"] = "four";
  cache.save("four", document);  // "three" has waited longest; "one" is protected.
  bench.pump(30);
  CHECK(cache.contains("one") && cache.contains("two") && cache.contains("four") && !cache.contains("three"));
  DocumentCache again(bench.store, bench.time, "cachetest", 3);
  again.begin();
  CHECK(again.load("four", loaded));
  EQUAL(std::string(loaded["value"] | ""), "four");
  again.clear();
  EQUAL(again.count(), 1u);
}

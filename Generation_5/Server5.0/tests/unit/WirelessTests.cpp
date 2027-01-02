#include <set>

#include "../Bench.h"

using namespace cyborg;

namespace {

struct Travelling : Bench {
  Travelling() : gadget(*this) {
    EQUAL(gadget.pair(), Status::Ok);
    server.changeSetting("wifi.scan", "5");
  }
  void leave() {
    gadget.server.disconnect();
    run(500);
  }
  bool goOnline() {
    EQUAL(server.synchroniseTime(), Status::Ok);  // Only starts it.
    CHECK(runUntil([&] { return !app->wifi.isBusy(); }, 120'000));
    return app->wifi.lastTrouble() == WifiTrouble::None;
  }
  void comeBack() { EQUAL(gadget.connect(), Status::Ok); }
  Gadget gadget;
  ServerClient& server = gadget.server;
};

}  // namespace

TEST(theServerFindsItsWayOnline) {
  Travelling bench;
  host::networks = {{"Café", "coffee and cake"}, {"Home", "secret 1", -70}, {"Phone", "secret 2", -40}};
  std::vector<VisibleNetwork> visible;
  EQUAL(bench.server.scanNetworks(visible), Status::Ok);
  EQUAL(visible.size(), 3u);
  CHECK(visible[0].name == "Phone" && visible[0].signal == -40 && !visible[0].isOpen);
  CHECK(!host::isWifiOn);
  EQUAL(bench.server.saveNetwork("Home", "secret 1", 5), Status::Ok);
  EQUAL(bench.server.saveNetwork("Phone", "secret 2", 1), Status::Ok);
  bench.leave();
  CHECK(bench.runUntil([&] { return bench.app->clock.state() == link::TimeState::Valid; }, 6 * 60'000));
  EQUAL(host::joinings.front().name, std::string("Home"));  // Priority before signal, and never the unknown one.
  for (const host::Joining& joining : host::joinings) CHECK(joining.name != "Café");
  bench.run(3'000);
  CHECK(!host::isWifiOn);
  CHECK(std::llabs(systemclock::nowUs() - host::trueUtcUs()) < 60'000);
  CHECK(bench.app->clock.source() == link::TimeSource::Network);

  bench.comeBack();
  ServerTime time;
  EQUAL(bench.server.getTime(time), Status::Ok);
  CHECK(time.state == link::TimeState::Valid && std::llabs(time.utcUs - host::trueUtcUs()) < 80'000);
  // Among equal priorities the stronger one.
  EQUAL(bench.server.changeNetwork("Phone", 5), Status::Ok);  // Keeps its password.
  host::joinings.clear();
  CHECK(bench.goOnline());
  EQUAL(host::joinings.size(), 1u);
  EQUAL(host::joinings.front().name, std::string("Phone"));
}

TEST(troubleWithNetworksHasNames) {
  struct Case {
    host::Network network;
    WifiTrouble expected;
    size_t attempts;
  };
  host::Network refuses{"N", "password"}, noDhcp{"N", "password"}, silent{"N", "password"}, noInternet{"N", "password"}, wrong{"N", "another one"}, twin{"N", ""}, elsewhere{"M", "password"};
  refuses.refuses = noDhcp.hasNoDhcp = silent.answersNothing = noInternet.hasNoInternet = true;
  const Case cases[] = {{refuses, WifiTrouble::AccessRefused, 1}, {noDhcp, WifiTrouble::NoAddress, 2}, {silent, WifiTrouble::AssociationTimeout, 2},
                        {noInternet, WifiTrouble::NoInternet, 1}, {wrong, WifiTrouble::WrongPassword, 1}, {twin, WifiTrouble::NotFound, 0}, {elsewhere, WifiTrouble::NotFound, 0}};
  for (const Case& item : cases) {
    Travelling bench;
    host::networks = {item.network};
    EQUAL(bench.server.saveNetwork("N", "password"), Status::Ok);
    CHECK(!bench.goOnline());
    EQUAL(bench.app->wifi.lastTrouble(), item.expected);
    EQUAL(host::joinings.size(), item.attempts);
    // Everything else goes on.
    EQUAL(bench.server.writeFile("/f", "x", overwrite), Status::Ok);
    ServerReport report;
    EQUAL(bench.server.getReport(report), Status::Ok);
    EQUAL(int{report.wifiTrouble}, static_cast<int>(item.expected));
    bench.run(2'000);
    CHECK(!host::isWifiOn);
  }
}

TEST(triesBecomeRarer) {
  Travelling bench;
  host::Network network{"N", "password"};
  network.hasNoInternet = true;
  host::networks = {network};
  EQUAL(bench.server.saveNetwork("N", "password"), Status::Ok);
  bench.leave();
  bench.run(24 * 3'600'000);
  const size_t tries = host::joinings.size();
  CHECK(tries >= 3 && tries <= 30);
  // The moment it works again, that is over soon enough.
  host::networks[0].hasNoInternet = false;
  bench.touch(200);  // Somebody asks for it.
  CHECK(bench.runUntil([&] { return bench.app->clock.state() == link::TimeState::Valid; }, 30'000));
  bench.run(2'000);
  EQUAL(int{retained().wifiFailures}, 0);
}

TEST(aRefusalIsRespected) {
  Travelling bench;
  host::Network network{"N", "password"};
  network.refuses = true;
  host::networks = {network};
  EQUAL(bench.server.saveNetwork("N", "password", 0, static_cast<uint8_t>(AddressRule::EveryTime)), Status::Ok);
  bench.leave();
  bench.run(23 * 3'600'000);
  EQUAL(host::joinings.size(), 1u);  // Not again for a day, whatever its address would be.
  bench.run(4 * 3'600'000);
  CHECK(host::joinings.size() <= 2);
}

TEST(addressesFollowTheirRule) {
  Travelling bench;
  host::networks = {{"A", "password"}, {"B", "password"}};
  const auto join = [&](const std::string& name, AddressRule rule) {
    EQUAL(bench.server.saveNetwork(name, "password", 9, static_cast<uint8_t>(rule)), Status::Ok);
    EQUAL(bench.server.saveNetwork(name == "A" ? "B" : "A", "password", 1, static_cast<uint8_t>(rule)), Status::Ok);
    host::joinings.clear();
    CHECK(bench.goOnline());
    EQUAL(host::joinings.back().name, name);
    return host::joinings.back().address;
  };
  const RadioAddress a = join("A", AddressRule::PerNetwork), b = join("B", AddressRule::PerNetwork);
  CHECK(isRandomAddress(a) && isRandomAddress(b) && a != b);
  CHECK(join("A", AddressRule::PerNetwork) == a);
  std::set<RadioAddress> all;
  for (int turn = 0; turn < 5; ++turn) all.insert(join("A", AddressRule::EveryTime));
  EQUAL(all.size(), 5u);
  const RadioAddress today = join("A", AddressRule::Daily);
  CHECK(join("A", AddressRule::Daily) == today);
  bench.run(25 * 3'600'000);
  CHECK(join("A", AddressRule::Daily) != today);
  const RadioAddress factory = join("A", AddressRule::Factory);
  CHECK(factory == RadioAddress{} || !isRandomAddress(factory));
  // Every try of one connection uses the same one.
  host::networks[0].hasNoDhcp = true;
  host::networks[1].isHidden = true;
  EQUAL(bench.server.changeNetwork("A", 9, static_cast<uint8_t>(AddressRule::EveryTime)), Status::Ok);
  host::joinings.clear();
  CHECK(!bench.goOnline());
  EQUAL(host::joinings.size(), 2u);
  CHECK(host::joinings[0].address == host::joinings[1].address);
}

TEST(passwordsStayInside) {
  Travelling bench;
  EQUAL(bench.server.saveNetwork("Home", "extremely secret"), Status::Ok);
  // Everything that can be asked for, by the owner, as raw bytes.
  std::string all;
  for (uint8_t service = 1; service < 9; ++service) {
    for (uint8_t operation = 1; operation < 24; ++operation) {
      if (service == 1 && (operation == link::op::Restart || operation == link::op::Discover)) continue;
      if (service == 4 && operation == link::op::RemoveNetwork) continue;
      bench.server.call(service, operation, nullptr, [&](link::ByteReader& in) { all.append(reinterpret_cast<const char*>(in.position()), in.remaining()); });
      all += bench.server.lastError();
    }
  }
  std::vector<RemoteNetwork> networks;
  EQUAL(bench.server.listNetworks(networks), Status::Ok);
  CHECK(networks.size() == 1 && networks[0].hasPassword);
  CHECK(all.find("extremely secret") == std::string::npos);
  CHECK(host::serialOutput.find("extremely secret") == std::string::npos);
  CHECK(all.size() > 100);
  EQUAL(bench.server.removeNetwork("Home"), Status::Ok);
  EQUAL(bench.server.removeNetwork("Home"), Status::NotFound);
  for (const auto& [space, items] : host::flash) {
    for (const auto& [key, item] : items) CHECK(std::string(item.bytes.begin(), item.bytes.end()).find("extremely secret") == std::string::npos);
  }
}

TEST(networksHaveLimits) {
  Travelling bench;
  for (int number = 0; number < SavedNetworks::most; ++number) EQUAL(bench.server.saveNetwork("N" + std::to_string(number), "password"), Status::Ok);
  CHECK(bench.server.saveNetwork("One more", "password") != Status::Ok);
  EQUAL(bench.server.saveNetwork("N3", "changed 1"), Status::Ok);
  CHECK(bench.app->networks.find("N3")->password == "changed 1");
  EQUAL(bench.server.saveNetwork(std::string(33, 'x'), "password"), Status::InvalidRequest);
  EQUAL(bench.server.saveNetwork("", "password"), Status::InvalidRequest);
  EQUAL(bench.server.saveNetwork("N1", std::string(65, 'p')), Status::InvalidRequest);
  bench.cutPower();
  EQUAL(bench.app->networks.all().size(), static_cast<size_t>(SavedNetworks::most));
}

// ---- Time ----

TEST(theTimeSurvivesSleepButNotAPowerCut) {
  Travelling bench;
  ServerTime time;
  EQUAL(bench.server.getTime(time), Status::TimeInvalid);
  EQUAL(bench.server.setTime(host::trueUtcUs()), Status::Ok);
  EQUAL(bench.server.getTime(time), Status::Ok);
  CHECK(time.source == link::TimeSource::Gadget && time.state == link::TimeState::Valid);
  bench.leave();
  host::sleepErrorPpm = -8'000;  // The oscillator runs slow.
  bench.run(2 * 3'600'000);
  CHECK(bench.deepSleeps > 10);
  bench.comeBack();
  EQUAL(bench.server.getTime(time), Status::Ok);
  const int64_t errorMs = std::llabs(time.utcUs - host::trueUtcUs()) / 1000;
  CHECK(errorMs > 1'000);             // It cannot know better yet,
  CHECK(errorMs < time.errorMs);      // but it says so honestly.
  EQUAL(time.state, link::TimeState::Uncertain);
  bench.cutPower();
  EQUAL(bench.gadget.connect(), Status::Ok);
  EQUAL(bench.server.getTime(time), Status::TimeInvalid);
}

TEST(theServerLearnsHowItsClockDrifts) {
  for (const double ppm : {-8'000.0, 5'000.0, 0.0}) {
    Travelling bench;
    host::networks = {{"N", "password"}};
    EQUAL(bench.server.saveNetwork("N", "password"), Status::Ok);
    EQUAL(bench.server.changeSetting("time.sync", "6"), Status::Ok);
    bench.leave();
    host::sleepErrorPpm = ppm;
    bench.run(20 * 3'600'000);
    CHECK(retained().rateIsKnown == 1);
    CHECK(std::abs(retained().sleepRatePpm + ppm) < 400);
    host::networks.clear();
    bench.run(5 * 3'600'000);
    const int64_t errorMs = std::llabs(systemclock::nowUs() - host::trueUtcUs()) / 1000;
    CHECK(errorMs < 10'000);  // Without learning it would be 144 seconds at 8000 ppm.
    CHECK(errorMs < bench.app->clock.estimatedErrorMs());
  }
}

TEST(wrongAnswersDoNotSetTheClock) {
  Travelling bench;
  host::networks = {{"N", "password"}};
  host::networks[0].isTimeWrong = true;
  EQUAL(bench.server.saveNetwork("N", "password"), Status::Ok);
  CHECK(!bench.goOnline());
  EQUAL(bench.app->wifi.lastTrouble(), WifiTrouble::NoInternet);
  EQUAL(bench.app->clock.state(), link::TimeState::Unknown);
  CHECK(bench.server.setTime(1'000'000) != Status::Ok);  // 1970.
  CHECK(bench.server.setTime(-1) != Status::Ok);
  EQUAL(bench.app->clock.state(), link::TimeState::Unknown);
}

TEST(timeEventsArrive) {
  Travelling bench;
  host::networks = {{"N", "password"}};
  int changes = 0;
  EQUAL(bench.server.listenTo({2}, [&](uint8_t service, uint8_t event, link::ByteReader&) { changes += service == 2 && event == link::timeChanged; }), Status::Ok);
  EQUAL(bench.server.saveNetwork("N", "password"), Status::Ok);
  CHECK(bench.goOnline());
  bench.server.poll(100);
  EQUAL(changes, 1);
}

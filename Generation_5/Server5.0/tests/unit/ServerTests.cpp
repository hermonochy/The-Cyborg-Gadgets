// The whole server and the real client library, end to end.

#include "../Bench.h"
#include "../../src/config/Version.h"
#include "../../src/storage/Paths.h"

using namespace cyborg;

TEST(aGadgetPairsAndIsRemembered) {
  Bench bench;
  Gadget gadget(bench);
  EQUAL(gadget.connect(111'111), Status::PairingFailed);
  EQUAL(gadget.pair(), Status::Ok);
  CHECK(gadget.server.server().access == link::Access::Owner);  // The first one.
  EQUAL(gadget.server.server().name, std::string("Server 5.0"));
  std::vector<TrustedPeer> list;
  EQUAL(gadget.server.listGadgets(list), Status::Ok);
  EQUAL(list.size(), 1u);
  CHECK(list[0].name == "Tester" && list[0].isThisGadget && list[0].isConnected && list[0].access == link::Access::Owner);
  gadget.server.disconnect();
  bench.run(1000);
  EQUAL(bench.app->sessions.count(), 0);

  // Without a code from now on, also after the power was gone.
  bench.cutPower();
  EQUAL(gadget.connect(), Status::Ok);
  CHECK(gadget.server.server().access == link::Access::Owner);
}

TEST(strangersStayOutside) {
  Bench bench;
  Gadget owner(bench, 1), other(bench, 2);
  EQUAL(owner.pair(), Status::Ok);
  owner.server.disconnect();
  bench.run(500);
  // With a trusted gadget the server no longer lets others in by itself, not even with the right code.
  EQUAL(other.connect(bench.app->gadgets.code()), Status::PairingFailed);
  EQUAL(other.connect(), Status::Ok);
  CHECK(other.server.server().access == link::Access::Visitor);
  std::string text;
  std::vector<RemoteEntry> entries;
  ServerReport report;
  EQUAL(other.server.listDirectory("/", entries), Status::NotPaired);
  EQUAL(other.server.writeFile("/x", "y"), Status::NotPaired);
  EQUAL(other.server.getReport(report), Status::NotPaired);
  EQUAL(other.server.changeSetting("name", "Mine"), Status::NotPaired);
  // The time and what services there are is no secret.
  ServerTime time;
  EQUAL(other.server.getTime(time), Status::TimeInvalid);
  std::vector<ServiceSummary> services;
  EQUAL(other.server.listServices(services), Status::Ok);
  EQUAL(services.size(), 8u);
  // A stranger who only sits there is sent away.
  bench.run(25'000);
  CHECK(!other.server.isConnected());

  bench.touch(2'500);
  CHECK(bench.app->system.isMaintenance);
  EQUAL(other.pair(), Status::Ok);
  CHECK(other.server.server().access == link::Access::Gadget);
  EQUAL(other.server.writeFile("/x", "y"), Status::Ok);
  EQUAL(other.server.changeSetting("name", "Mine"), Status::PermissionDenied);
  EQUAL(other.server.restartServer(), Status::PermissionDenied);
}

TEST(guessingTheCodeClosesTheDoor) {
  Bench bench;
  Gadget owner(bench, 1), other(bench, 2);
  EQUAL(owner.pair(), Status::Ok);
  owner.server.disconnect();
  bench.touch(2'500);
  for (int attempt = 0; attempt < 3; ++attempt) EQUAL(other.connect(100'000), Status::PairingFailed);
  EQUAL(other.pair(), Status::PairingFailed);
  bench.touch(2'500);  // Out of maintenance,
  bench.touch(2'500);  // and in again.
  EQUAL(other.pair(), Status::Ok);
}

TEST(anOwnerManagesGadgets) {
  Bench bench;
  Gadget owner(bench, 1), other(bench, 2);
  EQUAL(owner.pair(), Status::Ok);
  uint32_t code = 0;
  EQUAL(owner.server.openPairing(60, &code), Status::Ok);
  EQUAL(code, bench.app->gadgets.code());
  EQUAL(other.connect(code, "Watch"), Status::Ok);
  std::vector<TrustedPeer> list;
  EQUAL(owner.server.listGadgets(list), Status::Ok);
  EQUAL(list.size(), 2u);
  EQUAL(other.server.changeSetting("light", "off"), Status::PermissionDenied);
  EQUAL(owner.server.setAccess(list[1].id, link::Access::Owner), Status::Ok);
  EQUAL(other.server.changeSetting("light", "off"), Status::Ok);
  EQUAL(owner.server.forgetGadget(list[1].id), Status::Ok);
  bench.run(1000);
  CHECK(!other.server.isConnected());
  EQUAL(other.connect(), Status::PairingFailed);  // It still believes in its keys.
  EQUAL(bench.app->gadgets.count(), 1);
}

TEST(theListOfGadgetsHasAnEnd) {
  Bench bench;
  for (uint8_t number = 1; number <= 12; ++number) {
    bench.app->gadgets.openWindow(600);
    Gadget gadget(bench, number);
    EQUAL(gadget.pair(), Status::Ok);
    gadget.server.disconnect();
    bench.run(300);
  }
  bench.app->gadgets.openWindow(600);
  Gadget late(bench, 13);
  EQUAL(late.pair(), Status::PairingFailed);
  EQUAL(bench.app->gadgets.count(), 12);
  bench.cutPower();
  EQUAL(bench.app->gadgets.count(), 12);
}

TEST(servicesDescribeThemselves) {
  Bench bench;
  Gadget gadget(bench);
  EQUAL(gadget.pair(), Status::Ok);
  std::vector<ServiceSummary> services;
  EQUAL(gadget.server.listServices(services), Status::Ok);
  for (const ServiceSummary& item : services) {
    ServiceDetails details;
    EQUAL(gadget.server.describeService(item.id, details), Status::Ok);
    EQUAL(details.name, item.name);
    EQUAL(details.operations.size(), size_t{item.operations});
    CHECK(!details.capabilities.empty());
  }
  ServiceDetails files;
  EQUAL(gadget.server.describeService(3, files), Status::Ok);
  for (const char* name : {"LIST", "STAT", "EXISTS", "READ", "WRITE", "APPEND", "CREATE", "DELETE", "MKDIR", "RMDIR", "RENAME", "MOVE", "COPY", "SPACE"}) {
    CHECK(std::any_of(files.operations.begin(), files.operations.end(), [&](const auto& operation) { return operation.name == name; }));
  }
  EQUAL(gadget.server.describeService(99, files), Status::UnknownService);
  EQUAL(gadget.server.call(99, 1, nullptr), Status::UnknownService);
  EQUAL(gadget.server.call(3, 200, nullptr), Status::UnsupportedOperation);
  EQUAL(gadget.server.call(3, link::op::Rename, nullptr), Status::InvalidRequest);

  ServerReport report;
  EQUAL(gadget.server.getReport(report), Status::Ok);
  EQUAL(report.firmware, std::string(firmwareVersion));
  CHECK(report.storage == link::StorageState::Ready && report.storageTotal > 250'000'000 && report.storageFree < report.storageTotal);
  EQUAL(int{report.connections}, 1);
}

TEST(aServiceOfOnesOwnNeedsNothingElse) {
  class Greeter : public Service {
   public:
    Greeter() : Service(128, 1, "Greeter", "politeness") {}
    std::span<const Operation> operations() const override {
      static constexpr Operation table[] = {{1, "GREET", link::Access::Gadget, calls<&Greeter::greet>}};
      return table;
    }

   private:
    void greet(Call& call) {
      const std::string_view name = call.in.text();
      if (call.isComplete()) call.out.text("Hello " + std::string(name));
    }
  };
  Bench bench;
  static Greeter greeter;
  bench.app->add(greeter);
  Gadget gadget(bench);
  EQUAL(gadget.pair(), Status::Ok);
  std::string answer;
  EQUAL(gadget.server.call(128, 1, [](link::ByteWriter& out) { out.text("Ada"); }, [&](link::ByteReader& in) { answer = in.text(); }), Status::Ok);
  EQUAL(answer, std::string("Hello Ada"));
}

TEST(damagedAndMissingFramesAreNoticed) {
  Bench bench;
  Gadget gadget(bench);
  EQUAL(gadget.pair(), Status::Ok);
  const std::string text = pattern(60'000);
  EQUAL(gadget.server.writeFile("/a.bin", text), Status::Ok);
  // The library begins anew by itself, and what arrives in the end is right.
  for (int64_t SimulatedLink::*fault : {&SimulatedLink::framesUntilDamage, &SimulatedLink::framesUntilGap, &SimulatedLink::framesUntilLoss}) {
    for (const int64_t when : {3, 17, 61, 90}) {
      gadget.link.*fault = when;
      std::string got;
      EQUAL(gadget.server.download("/a.bin", [&](const uint8_t* data, size_t length) { return got.append(reinterpret_cast<const char*>(data), length), true; }), Status::Ok);
      CHECK(got == text);
      gadget.link.*fault = when;
      const std::string next = pattern(50'000, static_cast<uint32_t>(when) + 7);
      EQUAL(gadget.server.writeFile("/b.bin", next, overwrite), Status::Ok);
      CHECK(bench.contents("/b.bin") == next);
      gadget.link.*fault = -1;
    }
  }
  EQUAL(bench.damage(), std::string());
}

TEST(manyGadgetsAtOnce) {
  Bench bench;
  std::vector<std::unique_ptr<Gadget>> gadgets;
  for (uint8_t number = 1; number <= 3; ++number) {
    bench.app->gadgets.openWindow(60);
    gadgets.push_back(std::make_unique<Gadget>(bench, number));
    EQUAL(gadgets.back()->pair(), Status::Ok);
  }
  EQUAL(bench.app->sessions.count(), 3);
  CHECK(!host::air.isAdvertising);  // Full.
  // Three uploads, piece by piece in turn.
  std::array<RemoteFile, 3> files;
  std::array<std::string, 3> texts;
  for (size_t index = 0; index < 3; ++index) {
    texts[index] = pattern(30'000, static_cast<uint32_t>(index) + 1);
    EQUAL(gadgets[index]->server.open("/part" + std::to_string(index), link::OpenMode::Write, files[index]), Status::Ok);
  }
  for (size_t at = 0; at < 30'000; at += 1'000) {
    for (size_t index = 0; index < 3; ++index) EQUAL(files[index].write(texts[index].data() + at, 1'000), 1'000u);
  }
  for (size_t index = 0; index < 3; ++index) EQUAL(files[index].close(), Status::Ok);
  for (size_t index = 0; index < 3; ++index) CHECK(bench.contents("/part" + std::to_string(index)) == texts[index]);
}

TEST(aSilentGadgetDoesNotStopTheOthers) {
  Bench bench;
  Gadget silent(bench, 1), other(bench, 2);
  EQUAL(silent.pair(), Status::Ok);
  EQUAL(silent.server.writeFile("/big", pattern(40'000)), Status::Ok);
  bench.app->gadgets.openWindow(60);
  EQUAL(other.pair(), Status::Ok);
  host::air.links[static_cast<size_t>(silent.link.slot)].room = 0;
  silent.server.answerWithinMs = 1'000;
  std::string text;
  EQUAL(silent.server.readFile("/big", text, 100'000), Status::TimedOut);
  const uint64_t before = host::nowUs();
  EQUAL(other.server.writeFile("/other", "quick"), Status::Ok);
  CHECK(host::nowUs() - before < 200'000);
  bench.run(20'000);
  CHECK(!silent.link.isConnected());
  EQUAL(other.server.writeFile("/other2", "still here"), Status::Ok);
}

TEST(unusedConnectionsEndAndComeBack) {
  Bench bench;
  Gadget gadget(bench);
  EQUAL(gadget.pair(), Status::Ok);
  bench.run(5'000);
  CHECK(host::air.links[static_cast<size_t>(gadget.link.slot)].pace == LinkPace::Relaxed);
  bench.run(70'000);
  CHECK(!gadget.link.isConnected());
  EQUAL(gadget.server.writeFile("/a.txt", "back again"), Status::Ok);  // By itself.
  CHECK(host::air.links[static_cast<size_t>(gadget.link.slot)].pace == LinkPace::Fast);
  // One that listens for events may stay.
  int events = 0;
  EQUAL(gadget.server.listenTo({3}, [&](uint8_t service, uint8_t event, link::ByteReader& data) { events += service == 3 && event == link::storageChanged && data.u8() == 0; }), Status::Ok);
  bench.run(200'000);
  CHECK(gadget.link.isConnected());
  host::card.isPresent = false;
  bench.run(1'000);
  std::vector<RemoteEntry> entries;
  EQUAL(gadget.server.listDirectory("/", entries), Status::StorageUnavailable);
  EQUAL(events, 1);
}

TEST(settingsAreKeptAndChecked) {
  Bench bench;
  Gadget gadget(bench);
  EQUAL(gadget.pair(), Status::Ok);
  std::vector<RemoteSetting> settings;
  EQUAL(gadget.server.listSettings(settings), Status::Ok);
  EQUAL(settings.size(), static_cast<size_t>(Settings::count()));
  EQUAL(gadget.server.changeSetting("name", "Bag"), Status::Ok);
  EQUAL(gadget.server.changeSetting("power.nap", "10"), Status::Ok);
  EQUAL(gadget.server.changeSetting("power.nap", "301"), Status::InvalidRequest);
  EQUAL(gadget.server.changeSetting("power.nap", "-1"), Status::InvalidRequest);
  EQUAL(gadget.server.changeSetting("power.nap", ""), Status::InvalidRequest);
  EQUAL(gadget.server.changeSetting("name", std::string(21, 'x')), Status::InvalidRequest);
  EQUAL(gadget.server.changeSetting("nonsense", "1"), Status::NotFound);
  bench.cutPower();
  EQUAL(bench.app->settings.get().serverName, std::string("Bag"));
  EQUAL(bench.app->settings.get().napSeconds, 10u);
  const uint64_t id = bench.app->settings.serverId();
  bench.app->settings.reset();
  EQUAL(bench.app->settings.get().serverName, std::string("Server 5.0"));
  bench.cutPower();
  EQUAL(bench.app->settings.serverId(), id);
}

TEST(theConsoleSetsTheServerUp) {
  Bench bench;
  CHECK(bench.say("help").find("wifi add") != std::string::npos);
  char code[8];
  std::snprintf(code, sizeof(code), "%06u", bench.app->gadgets.code());
  CHECK(bench.say("code").find(code) != std::string::npos);
  CHECK(bench.say("wifi add").find("Name") != std::string::npos);
  CHECK(bench.say("My network").find("Password") != std::string::npos);
  const std::string saved = bench.say("very secret");
  CHECK(saved.find("Saved") != std::string::npos);
  CHECK(bench.say("wifi").find("My network") != std::string::npos);
  EQUAL(bench.app->networks.all().size(), 1u);
  EQUAL(bench.app->networks.all()[0].password, std::string("very secret"));
  // Whatever is asked, the password does not come out.
  bench.say("log on");
  host::networks = {{"My network", "very secret"}};
  bench.say("wifi connect");
  bench.run(8'000);
  std::string all = host::serialOutput;
  for (const char* command : {"info", "wifi", "settings", "log", "gadgets", "time"}) all += bench.say(command);
  CHECK(all.find("very secret") == std::string::npos);
  CHECK(all.find("valid") != std::string::npos);
  CHECK(bench.say("set power.nap 7").find("Done") != std::string::npos);
  CHECK(bench.say("set power.nap 9999").find("Outside") != std::string::npos);
  CHECK(bench.say("rubbish").find("Unknown") != std::string::npos);
  CHECK(bench.say("wifi remove My network").find("Done") != std::string::npos);
  CHECK(bench.app->networks.all().empty());
}

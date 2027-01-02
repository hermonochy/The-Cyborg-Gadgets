#include <random>
#include <set>

#include "../../client/CyborgServerClient/src/MediaStream.h"
#include "../../src/services/HttpRequest.h"
#include "../Bench.h"

using namespace cyborg;
using link::StreamNetwork;

namespace {

// A gadget's Wi-Fi.
class SimulatedWifi : public StreamLink {
 public:
  explicit SimulatedWifi(Bench& bench) : bench(bench) {}
  bool join(const std::string& network, const std::string& password) override {
    ++joinings;
    bench.run(2'000);
    return host::ownNetwork && host::ownNetwork->name == network && host::ownNetwork->password == password;
  }
  bool connect(const std::string& host, uint16_t port, uint32_t withinMs) override {
    close();
    CHECK(port == 80 && (host == "192.168.4.1" || host == "192.168.0.23"));
    connection = isOutOfReach ? nullptr : host::call();
    if (!connection) bench.run(withinMs);
    ++connects;
    return connection != nullptr;
  }
  bool send(const void* data, size_t length, uint32_t) override {
    if (!connection || connection->isOver) return false;
    connection->toServer.append(static_cast<const char*>(data), length);
    return true;
  }
  int receive(void* target, size_t room, uint32_t waitMs) override {
    if (!connection) return broken;
    if (isOutOfReach) return bench.run(waitMs), 0;
    if (waitMs > 0) bench.runUntil([&] { return !connection->toGadget.empty() || connection->isOver; }, waitMs);
    if (connection->toGadget.empty()) return connection->isOver ? broken : 0;
    size_t count = std::min(room, connection->toGadget.size());
    if (bytesUntilLoss >= 0) count = std::min(count, static_cast<size_t>(bytesUntilLoss) + 1);
    std::memcpy(target, connection->toGadget.data(), count);
    connection->toGadget.erase(0, count);
    bytes += count;
    if (bytesUntilLoss >= 0 && (bytesUntilLoss -= static_cast<int64_t>(count)) < 0) {
      bytesUntilLoss = -1;
      close();
    }
    return static_cast<int>(count);
  }
  void close() override {
    if (connection) connection->isLeft = true;
    connection.reset();
  }
  uint32_t nowMs() const override { return static_cast<uint32_t>(host::nowUs() / 1000); }
  void rest(uint32_t ms) override { bench.run(ms); }

  int joinings = 0, connects = 0;
  uint64_t bytes = 0;
  int64_t bytesUntilLoss = -1;
  bool isOutOfReach = false;

 private:
  Bench& bench;
  std::shared_ptr<host::Connection> connection;
};

struct Answer {
  int code = 0;
  std::string head, body;
  bool isOver = false;
  bool has(const std::string& field) const { return head.find("\r\n" + field + "\r\n") != std::string::npos; }
};

struct Cinema : Bench {
  Cinema() : gadget(*this) {
    put("/Music/song.mp3", song);
    put("/Music/Long title of a concert.wav", concert);
    put("/Notes/list.txt", "milk, bread");
    EQUAL(gadget.pair(), Status::Ok);
  }
  StreamAddress open(const std::string& path = "/Music/song.mp3", StreamNetwork network = StreamNetwork::Own) {
    StreamAddress stream;
    EQUAL(server.openStream(path, stream, network), Status::Ok);
    return stream;
  }
  // A request as any player would make it.
  Answer ask(const std::string& text, uint64_t withinMs = 30'000) {
    Answer answer;
    const auto connection = host::call();
    if (!connection) return answer;
    connection->toServer = text;
    std::string all;
    runUntil([&] {
      all += connection->toGadget;
      connection->toGadget.clear();
      return connection->isOver;
    }, withinMs);
    answer.isOver = connection->isOver;
    connection->isLeft = true;
    const size_t end = all.find("\r\n\r\n");
    if (end == std::string::npos) return answer;
    answer.head = all.substr(0, end + 2);
    answer.body = all.substr(end + 4);
    answer.code = std::atoi(all.c_str() + 9);
    return answer;
  }
  Answer get(const StreamAddress& stream, const std::string& fields = "", const std::string& method = "GET") {
    return ask(method + " " + stream.target + " HTTP/1.1\r\nHost: " + stream.host + "\r\n" + fields + "\r\n");
  }
  // Without Bluetooth and everything that keeps the server awake otherwise.
  void leave() {
    server.disconnect();
    run(500);
  }

  const std::string song = pattern(700'001), concert = pattern(1'000'000, 7);
  Gadget gadget;
  ServerClient& server = gadget.server;
};

}  // namespace

TEST(aFileCanBeFetchedOverTheServersOwnNetwork) {
  Cinema bench;
  const StreamAddress stream = bench.open();
  CHECK(host::ownNetwork && host::ownNetwork->name == stream.networkName && host::ownNetwork->password == stream.password);
  CHECK(stream.password.size() == 20 && stream.target.size() == 1 + 32 + 4 && stream.target.ends_with(".mp3"));
  CHECK(isRandomAddress(host::ownNetwork->address));
  EQUAL(stream.url(), "http://192.168.4.1" + stream.target);
  EQUAL(stream.type, std::string("audio/mpeg"));
  EQUAL(stream.size, 700'001u);
  EQUAL(stream.idleSeconds, 120);

  const Answer whole = bench.get(stream);
  EQUAL(whole.code, 200);
  CHECK(whole.has("Content-Length: 700001") && whole.has("Content-Type: audio/mpeg") && whole.has("Accept-Ranges: bytes") && whole.has("Connection: close"));
  CHECK(whole.body == bench.song);
  const Answer head = bench.get(stream, "", "HEAD");
  CHECK(head.code == 200 && head.has("Content-Length: 700001") && head.body.empty());

  // The address of a stream stays the same while it is open, and its contents, too.
  const StreamAddress again = bench.open("/music/SONG.MP3");
  CHECK(again.id == stream.id && again.target == stream.target && again.password == stream.password);
  EQUAL(bench.server.writeFile("/Music/song.mp3", "other", overwrite), Status::InUse);
  EQUAL(bench.server.rename("/Music", "Sounds"), Status::InUse);
  std::string text;
  EQUAL(bench.server.readFile("/Notes/list.txt", text), Status::Ok);  // All the rest goes on over Bluetooth.
  std::vector<RemoteStream> streams;
  EQUAL(bench.server.listStreams(streams), Status::Ok);
  CHECK(streams.size() == 1 && streams[0].id == stream.id && streams[0].path == "/Music/song.mp3" && streams[0].sentBytes == 700'001 && streams[0].isOfThisGadget && !streams[0].isBeingFetched);

  EQUAL(bench.server.closeStream(stream.id), Status::Ok);
  EQUAL(bench.server.closeStream(stream.id), Status::NotFound);
  EQUAL(bench.get(stream).code, 404);
  CHECK(host::isWifiOn);  // For the next title.
  const StreamAddress next = bench.open("/Music/Long title of a concert.wav");
  CHECK(next.networkName == stream.networkName && next.target != stream.target);
  CHECK(bench.get(next).body == bench.concert);
  EQUAL(bench.server.closeStream(next.id), Status::Ok);
  bench.run(11'000);
  CHECK(!host::isWifiOn && !host::isServerListening && !host::ownNetwork);
  EQUAL(bench.server.writeFile("/Music/song.mp3", "other", overwrite), Status::Ok);
  // The next network has nothing in common with the last one.
  const StreamAddress later = bench.open();
  CHECK(later.networkName != stream.networkName && later.password != stream.password);
  EQUAL(host::timesHosted, 2);
  CHECK(bench.get(later).body == "other");
  bench.put("/Music/silence.wav", "");
  const StreamAddress silence = bench.open("/Music/silence.wav");
  CHECK(bench.get(silence).code == 200 && bench.get(silence).body.empty());
  EQUAL(bench.get(silence, "Range: bytes=0-\r\n").code, 416);
}

TEST(partsOfAFileAreAnsweredAsAskedFor) {
  Cinema bench;
  const StreamAddress stream = bench.open();
  struct Case {
    const char* range;
    int code;
    uint32_t first, last;
  };
  const Case cases[] = {
      {"bytes=0-", 206, 0, 700'000},          {"bytes=0-0", 206, 0, 0},          {"bytes=100-199", 206, 100, 199},  {"bytes=699999-", 206, 699'999, 700'000},
      {"bytes=700000-900000", 206, 700'000, 700'000}, {"bytes=-1", 206, 700'000, 700'000}, {"bytes=-5000", 206, 695'001, 700'000}, {"bytes=-99999999999999999999", 206, 0, 700'000},
      {"BYTES=5-6", 206, 5, 6},               {"bytes=700001-", 416, 0, 0},      {"bytes=99999999999999999999-", 416, 0, 0}, {"bytes=-0", 416, 0, 0},
      {"bytes=5-4", 200, 0, 700'000},         {"bytes=1-2,5-6", 200, 0, 700'000}, {"bytes=a-b", 200, 0, 700'000},   {"bytes=-", 200, 0, 700'000},
      {"lines=1-2", 200, 0, 700'000},         {"", 200, 0, 700'000},             {"bytes=1", 200, 0, 700'000},      {"bytes-=1", 200, 0, 700'000},
  };
  for (const Case& item : cases) {
    const Answer answer = bench.get(stream, std::string("rAnGe:  ") + item.range + " \r\n");
    EQUAL(std::string(item.range) + " " + std::to_string(answer.code), std::string(item.range) + " " + std::to_string(item.code));
    if (item.code == 416) {
      CHECK(answer.body.empty() && answer.has("Content-Range: bytes */700001"));
      continue;
    }
    CHECK(answer.body == bench.song.substr(item.first, item.last - item.first + 1));
    const std::string place = std::to_string(item.first) + "-" + std::to_string(item.last) + "/700001";
    EQUAL(answer.has("Content-Range: bytes " + place), item.code == 206);
  }
  EQUAL(bench.get(stream, "Range: bytes=5-6\r\nIf-Range: \"x\"\r\n").code, 200);
  std::mt19937 random(3);
  for (int round = 0; round < 60; ++round) {
    const uint32_t first = random() % 700'001, last = std::min<uint32_t>(first + random() % 30'000, 700'000);
    const Answer answer = bench.get(stream, "Range: bytes=" + std::to_string(first) + "-" + std::to_string(last) + "\r\n");
    CHECK(answer.code == 206 && answer.body == bench.song.substr(first, last - first + 1));
  }
}

TEST(onlySoundAndVideoAreStreamed) {
  Cinema bench;
  bench.put("/Music/noending", "x");
  bench.put("/Film.MKV", "moving");
  StreamAddress stream;
  const auto refused = [&](const std::string& path, Status status) {
    EQUAL(bench.server.openStream(path, stream), status);
    CHECK(!host::isWifiOn);
  };
  refused("/Notes/list.txt", Status::InvalidRequest);
  refused("/Music/noending", Status::InvalidRequest);
  refused("/Music/nothing.mp3", Status::NotFound);
  refused("/Music", Status::IsADirectory);
  refused("/Music/../../song.mp3", Status::InvalidPath);
  refused("/CYBORG.SYS/PARTIAL/x.mp3", Status::NotFound);
  refused("/Music/LONGTI~1.WAV", Status::InvalidPath);
  EQUAL(bench.server.call(8, link::op::OpenStream, [](link::ByteWriter& out) { out.text("/Film.MKV").u8(2); }), Status::InvalidRequest);
  EQUAL(bench.server.call(8, link::op::OpenStream, [](link::ByteWriter& out) { out.text("/Film.MKV"); }), Status::InvalidRequest);
  EQUAL(bench.open("/Film.MKV").type, std::string("video/x-matroska"));
}

TEST(strangeRequestsGetNothing) {
  Cinema bench;
  const StreamAddress stream = bench.open();
  for (const std::string& target : {std::string("/"), std::string("/Music/song.mp3"), stream.target.substr(0, 33), stream.target + "x", stream.target + "/..", std::string("/") + std::string(32, '0') + ".mp3"}) {
    const Answer answer = bench.ask("GET " + target + " HTTP/1.1\r\n\r\n");
    CHECK(answer.code == 404 && answer.body.empty());
  }
  for (const char* method : {"POST", "PUT", "OPTIONS", "get"}) EQUAL(bench.get(stream, "", method).code, 405);
  for (const char* text : {"rubbish\r\n\r\n", "GET /\r\n\r\n", "GET / HTTP/2.0\r\n\r\n", "GET /\n"  "x\n\n"}) EQUAL(bench.ask(text).code, 400);
  EQUAL(bench.ask("GET /" + std::string(5'000, 'a') + " HTTP/1.1\r\n\r\n").code, 400);
  EQUAL(bench.ask("GET " + stream.target + " HTTP/1.1\r\n" + std::string(9'000, 'a')).code, 400);
  // Long lines that do not matter are none of its business.
  EQUAL(bench.get(stream, "Cookie: " + std::string(3'000, 'c') + "\r\nRange: bytes=0-3\r\n").body, bench.song.substr(0, 4));
  // Whoever says nothing has to go.
  const Answer silent = bench.ask("GET /", 20'000);
  CHECK(silent.isOver && silent.code == 0);

  std::mt19937 random(11);
  const std::string words[] = {"GET ", "HEAD ", "DELETE ", "HTTP/1.1", "\r\n", "\n", "Range: bytes=", "-", "99", ":", " ", stream.target.substr(0, 20), std::string(1, '\0'), "\xff"};
  for (int round = 0; round < 2'000; ++round) {
    HttpRequest request;
    HttpRequest::Range range;
    for (int part = 0; part < 30; ++part) {
      const std::string& word = words[random() % std::size(words)];
      if (request.take(word.data(), word.size()) == HttpRequest::State::Complete) break;
    }
    const uint32_t size = random() % 100;
    if (request.extent(size, range) == HttpRequest::Extent::Part) CHECK(range.first <= range.last && range.last < size);
  }
  CHECK(bench.get(stream).body == bench.song);
}

TEST(aStreamOutlivesTheBluetoothConnection) {
  Cinema bench;
  const StreamAddress stream = bench.open();
  bench.leave();
  CHECK(!bench.gadget.link.isConnected());
  const int naps = host::lightSleeps;
  // Three hours of music in small pieces, as a player fetches them.
  for (uint32_t second = 0; second < 3 * 3'600; second += 60) {
    bench.run(59'000);
    const uint32_t first = second * 64 % 600'000;
    CHECK(bench.get(stream, "Range: bytes=" + std::to_string(first) + "-" + std::to_string(first + 999) + "\r\n").body == bench.song.substr(first, 1'000));
  }
  EQUAL(bench.app->system.powerState, PowerState::Streaming);
  CHECK(host::lightSleeps == naps && bench.deepSleeps == 0 && bench.boots == 1);
  CHECK(host::air.isAdvertising && host::air.advertisement.intervalMs == 500);
  // Others still find the server.
  Gadget other(bench, 2);
  EQUAL(other.connect(), Status::Ok);
  other.server.disconnect();
  // Nobody listens any more.
  bench.run(119'000);
  CHECK(host::isWifiOn);
  CHECK(bench.runUntil([&] { return !host::isWifiOn; }, 15'000));
  CHECK(bench.runUntil([&] { return bench.deepSleeps > 0; }, 60'000));  // After hours without Bluetooth.
  EQUAL(bench.gadget.connect(), Status::Ok);
  EQUAL(bench.server.writeFile("/Music/song.mp3", "free again", overwrite), Status::Ok);
}

TEST(aGadgetThatLeavesTooEarlyLeavesNothingBehind) {
  Cinema bench;
  host::networks = {{"Home", "secret 1"}};
  EQUAL(bench.server.saveNetwork("Home", "secret 1"), Status::Ok);
  bench.gadget.link.framesUntilLoss = 1;  // The request arrives, the answer does not.
  ConnectOptions once;
  once.gadgetName = "Tester";
  once.reconnects = false;
  StreamAddress stream;
  bench.server.connect(once);
  bench.gadget.link.framesUntilLoss = 1;
  CHECK(bench.server.openStream("/Music/song.mp3", stream, StreamNetwork::Shared) != Status::Ok);
  bench.run(3'000);
  EQUAL(bench.app->streams.count(), 0u);
  CHECK(bench.runUntil([&] { return !host::isWifiOn; }, 60'000));
}

TEST(aStreamCanUseASavedNetwork) {
  Cinema bench;
  StreamAddress stream;
  EQUAL(bench.server.openStream("/Music/song.mp3", stream, StreamNetwork::Shared), Status::WifiUnavailable);  // None is saved.
  host::networks = {{"Home", "secret 1"}};
  EQUAL(bench.server.saveNetwork("Home", "secret 1"), Status::Ok);
  stream = bench.open("/Music/song.mp3", StreamNetwork::Shared);
  CHECK(stream.network == StreamNetwork::Shared && stream.networkName == "Home" && stream.password.empty() && stream.host == "192.168.0.23");
  CHECK(!host::ownNetwork);
  CHECK(bench.get(stream).body == bench.song);
  bench.leave();
  // Much longer than any other work online may take, and the other work still gets done.
  host::joinings.clear();
  for (int minute = 0; minute < 13 * 60; ++minute) {
    bench.run(60'000);
    EQUAL(bench.get(stream, "Range: bytes=7-8\r\n").code, 206);
  }
  CHECK(host::joinings.empty());
  CHECK(bench.app->clock.secondsSinceSync() < 2 * 3'600);

  // The network goes away for a moment.
  const auto connection = host::call();
  connection->toServer = "GET " + stream.target + " HTTP/1.1\r\n\r\n";
  bench.run(50);
  CHECK(!connection->toGadget.empty());
  host::loseWifi();
  bench.run(100);
  CHECK(connection->isOver);
  CHECK(bench.runUntil([&] { return host::isServerListening; }, 20'000));
  CHECK(bench.get(stream).body == bench.song);

  // And now for good.
  host::networks.clear();
  host::loseWifi();
  CHECK(bench.runUntil([&] { return bench.app->streams.count() == 0; }, 120'000));
  CHECK(bench.runUntil([&] { return !host::isWifiOn; }, 30'000));
  EQUAL(bench.gadget.connect(), Status::Ok);
  EQUAL(bench.server.openStream("/Music/song.mp3", stream, StreamNetwork::Shared), Status::WifiUnavailable);
  CHECK(bench.server.lastError().find("reach") != std::string::npos);
  CHECK(bench.get(bench.open()).body == bench.song);  // The other way still works.
}

TEST(onlyOneKindOfNetworkAtATime) {
  Cinema bench;
  host::networks = {{"Home", "secret 1"}};
  EQUAL(bench.server.saveNetwork("Home", "secret 1"), Status::Ok);
  const StreamAddress own = bench.open();
  StreamAddress other;
  EQUAL(bench.server.openStream("/Music/song.mp3", other, StreamNetwork::Shared), Status::InUse);
  EQUAL(bench.server.connectWifi(), Status::Busy);
  std::vector<VisibleNetwork> visible;
  EQUAL(bench.server.scanNetworks(visible), Status::Busy);
  EQUAL(bench.server.closeStream(own.id), Status::Ok);
  // The own network still lingers. It makes room at once, in both directions.
  const StreamAddress shared = bench.open("/Music/song.mp3", StreamNetwork::Shared);
  CHECK(!host::ownNetwork && shared.networkName == "Home" && bench.get(shared).body == bench.song);
  EQUAL(bench.server.closeStream(shared.id), Status::Ok);
  const StreamAddress again = bench.open();
  CHECK(host::ownNetwork && again.networkName == host::ownNetwork->name && bench.get(again).body == bench.song);
  // Whatever Wi-Fi was needed for is made up for afterwards.
  EQUAL(bench.server.synchroniseTime(), Status::Ok);
  EQUAL(bench.server.closeStream(again.id), Status::Ok);
  const int64_t before = bench.app->clock.syncedAtUs();
  CHECK(bench.runUntil([&] { return bench.app->clock.syncedAtUs() > before; }, 30'000));
  // A scan that somebody waits for is not taken away from him.
  bool isScanned = false;
  bench.runUntil([&] { return !bench.app->wifi.isBusy(); }, 60'000);
  CHECK(bench.app->wifi.scanFor([&](const std::vector<WifiNetwork>& networks) { isScanned = networks.size() == 1; }));
  CHECK(bench.get(bench.open()).body == bench.song && isScanned);
  // An owner can end it all.
  EQUAL(bench.server.call(4, link::op::Disconnect, nullptr), Status::Ok);
  bench.run(300);
  CHECK(!host::isWifiOn && bench.app->streams.count() == 0);
}

TEST(wifiTroubleLeavesTheRestAlone) {
  Cinema bench;
  StreamAddress stream;
  host::failsToHost = true;
  EQUAL(bench.server.openStream("/Music/song.mp3", stream), Status::WifiUnavailable);
  CHECK(!host::isWifiOn && bench.app->streams.count() == 0);
  host::failsToHost = false;
  host::largestFreeBlock = 20'000;
  EQUAL(bench.server.openStream("/Music/song.mp3", stream), Status::Busy);
  host::largestFreeBlock = 100'000;
  for (const char* key : {"wifi.on", "stream.on"}) {
    EQUAL(bench.server.changeSetting(key, "0"), Status::Ok);
    EQUAL(bench.server.openStream("/Music/song.mp3", stream), Status::WifiUnavailable);
    EQUAL(bench.server.changeSetting(key, "1"), Status::Ok);
    stream = bench.open();
    EQUAL(bench.server.changeSetting(key, "0"), Status::Ok);
    bench.run(300);
    CHECK(!host::isWifiOn && bench.app->streams.count() == 0);
    EQUAL(bench.server.changeSetting(key, "1"), Status::Ok);
  }
  host::networks = {{"Home", "another one"}};
  EQUAL(bench.server.saveNetwork("Home", "secret 1"), Status::Ok);
  EQUAL(bench.server.openStream("/Music/song.mp3", stream, StreamNetwork::Shared), Status::WifiUnavailable);
  CHECK(bench.server.lastError().find("password") != std::string::npos);
  std::string text;
  EQUAL(bench.server.readFile("/Notes/list.txt", text), Status::Ok);
  EQUAL(text, std::string("milk, bread"));

  // The card fails, or is pulled out.
  int closed = 0;
  Status reason = Status::Ok;
  EQUAL(bench.server.listenTo({8}, [&](uint8_t service, uint8_t event, link::ByteReader& data) {
    CHECK(service == 8 && event == link::streamClosed);
    data.u32();
    reason = static_cast<Status>(data.u8());
    ++closed;
  }), Status::Ok);
  stream = bench.open();
  const auto connection = host::call();
  connection->toServer = "GET " + stream.target + " HTTP/1.1\r\n\r\n";
  bench.run(20);
  host::card.isPresent = false;
  bench.runUntil([&] {
    connection->toGadget.clear();
    return connection->isOver;
  }, 20'000);
  CHECK(connection->isOver);
  bench.server.poll(500);
  CHECK(closed == 1 && (reason == Status::StorageUnavailable || reason == Status::StorageError));
  EQUAL(bench.server.openStream("/Music/song.mp3", stream), Status::StorageUnavailable);
  host::card.isPresent = true;
  bench.run(20'000);
  CHECK(bench.get(bench.open()).body == bench.song);
}

TEST(severalGadgetsStreamAtOnce) {
  Cinema bench;
  Gadget second(bench, 2);
  bench.app->gadgets.openWindow(60);
  EQUAL(second.pair(), Status::Ok);
  const StreamAddress one = bench.open();
  StreamAddress two;
  EQUAL(second.server.openStream("/Music/Long title of a concert.wav", two), Status::Ok);
  CHECK(one.networkName == two.networkName && one.target != two.target);
  const auto begin = [&](const StreamAddress& stream, const std::string& fields = "") {
    auto connection = host::call();
    connection->toServer = "GET " + stream.target + " HTTP/1.1\r\n" + fields + "\r\n";
    return connection;
  };
  auto first = begin(one), other = begin(two);
  std::string firstText, otherText;
  const auto drink = [&](host::Connection& connection, std::string& text) {
    text += connection.toGadget;
    connection.toGadget.clear();
  };
  CHECK(bench.runUntil([&] {
    drink(*first, firstText);
    drink(*other, otherText);
    return firstText.size() > 200'000 && otherText.size() > 200'000;  // Side by side.
  }, 60'000));
  CHECK(!first->isOver && !other->isOver);
  // A third one has to wait. A new request for the same stream takes the place of the old one.
  const StreamAddress three = bench.open("/Music/Long title of a concert.wav");
  EQUAL(bench.get(three).code, 503);
  EQUAL(bench.get(one, "Range: bytes=9-9\r\n").body, bench.song.substr(9, 1));
  CHECK(first->isOver && !other->isOver);
  CHECK(bench.runUntil([&] {
    drink(*other, otherText);
    return other->isOver;
  }, 60'000));
  CHECK(otherText.substr(otherText.find("\r\n\r\n") + 4) == bench.concert);
  CHECK(bench.get(three).body == bench.concert);

  // Somebody who does not read on holds up nobody and is sent away in the end.
  auto lazy = begin(one);
  CHECK(bench.get(two).body == bench.concert);
  bench.run(115'000);
  CHECK(!lazy->isOver && lazy->toGadget.size() == lazy->room);
  CHECK(bench.get(three, "Range: bytes=0-0\r\n").code == 206);  // His gadget is still there.
  bench.run(10'000);
  CHECK(lazy->isOver);
  EQUAL(bench.get(one, "Range: bytes=0-0\r\n").code, 206);

  EQUAL(second.connect(), Status::Ok);
  EQUAL(second.server.closeStream(one.id), Status::PermissionDenied);
  EQUAL(second.server.openStream("/Music/Long title of a concert.wav", two), Status::Ok);
  EQUAL(bench.server.closeStream(two.id), Status::Ok);  // The owner may.
  EQUAL(second.server.openStream("/Music/Long title of a concert.wav", two), Status::Ok);
  std::vector<TrustedPeer> gadgets;
  EQUAL(bench.server.listGadgets(gadgets), Status::Ok);
  for (const TrustedPeer& item : gadgets) {
    if (!item.isThisGadget) EQUAL(bench.server.forgetGadget(item.id), Status::Ok);
  }
  EQUAL(bench.get(two).code, 404);

  for (int number = 0; number < 8; ++number) bench.put("/Album/" + std::to_string(number) + ".mp3", "x");
  EQUAL(bench.app->streams.count(), 2u);
  for (int number = 0; number < 6; ++number) bench.open("/Album/" + std::to_string(number) + ".mp3");
  StreamAddress tooMany;
  EQUAL(bench.server.openStream("/Album/6.mp3", tooMany), Status::Busy);
}

TEST(theStreamPasswordGoesToNobodyElse) {
  Cinema bench;
  const StreamAddress stream = bench.open();
  std::string all;
  for (uint8_t service = 1; service < 9; ++service) {
    for (uint8_t operation = 1; operation < 24; ++operation) {
      if (service == 1 && (operation == link::op::Restart || operation == link::op::Discover)) continue;
      if (service == 4 && operation == link::op::Disconnect) continue;
      bench.server.call(service, operation, nullptr, [&](link::ByteReader& in) { all.append(reinterpret_cast<const char*>(in.position()), in.remaining()); });
      all += bench.server.lastError();
    }
  }
  for (const char* command : {"info", "wifi", "log", "settings"}) all += bench.say(command);
  CHECK(all.find(stream.networkName) != std::string::npos && all.size() > 1'000);
  for (const std::string& secret : {stream.password, stream.target.substr(1, 32)}) {
    CHECK(all.find(secret) == std::string::npos);
    for (const auto& [space, items] : host::flash) {
      for (const auto& [key, item] : items) CHECK(std::string(item.bytes.begin(), item.bytes.end()).find(secret) == std::string::npos);
    }
  }
}

// ---- The library's side ----

TEST(theLibraryReadsAStreamLikeAFile) {
  Cinema bench;
  SimulatedWifi wifi(bench);
  MediaStream song(wifi);
  CHECK(song.isOver() && song.read() == -1 && !song.seek(0) && song.status() == Status::NotConnected);
  StreamAddress address = bench.open();
  bench.leave();
  EQUAL(song.begin(address), Status::Ok);
  EQUAL(song.size(), 700'001u);
  EQUAL(song.peek(), static_cast<uint8_t>(bench.song[0]));
  EQUAL(song.read(), static_cast<uint8_t>(bench.song[0]));
  std::string got(1, bench.song[0]);
  std::mt19937 random(5);
  std::vector<uint8_t> piece(9'000);
  while (!song.isOver()) {
    const size_t wanted = 1 + random() % piece.size();
    const size_t count = random() % 2 ? song.readBytes(piece.data(), wanted) : song.read(piece.data(), wanted);
    got.append(reinterpret_cast<char*>(piece.data()), count);
    if (random() % 8 == 0) bench.run(random() % 100);
  }
  CHECK(got == bench.song && song.status() == Status::Ok && wifi.connects == 1);

  // Jumping about.
  for (int round = 0; round < 80; ++round) {
    const uint32_t place = round % 3 == 0 ? std::min<uint32_t>(song.position() + random() % 40'000, song.size()) : random() % 700'002;
    CHECK(song.seek(place));
    const size_t count = song.readBytes(piece.data(), 1 + random() % piece.size());
    CHECK(std::string(reinterpret_cast<char*>(piece.data()), count) == bench.song.substr(place, count));
    CHECK(count > 0 || place == song.size());
  }
  CHECK(!song.seek(700'002));
  song.end();
  CHECK(bench.runUntil([&] { return bench.app->streams.count() == 0; }, 1'000));
  CHECK(host::isWifiOn);
  EQUAL(song.begin(address), Status::NotFound);

  // The next title, in the same network.
  EQUAL(bench.gadget.connect(), Status::Ok);
  EQUAL(song.begin(bench.open("/Music/Long title of a concert.wav")), Status::Ok);
  EQUAL(host::timesHosted, 1);
  got.clear();
  while (!song.isOver()) got.append(reinterpret_cast<char*>(piece.data()), song.readBytes(piece.data(), 4'000));
  CHECK(got == bench.concert);
  EQUAL(song.type(), std::string("audio/wav"));
  song.end();
  CHECK(bench.runUntil([&] { return !host::isWifiOn; }, 15'000));
  EQUAL(song.begin(StreamAddress()), Status::InvalidRequest);
}

TEST(theLibraryGoesOnAfterALoss) {
  Cinema bench;
  SimulatedWifi wifi(bench);
  const StreamAddress address = bench.open();
  bench.leave();
  std::mt19937 random(9);
  std::vector<uint8_t> piece(3'000);
  int losses = 0;
  for (int round = 0; round < 12; ++round) {
    MediaStream song(wifi, 4'096 + random() % 20'000);
    EQUAL(song.begin(address), Status::Ok);
    std::string got;
    while (!song.isOver()) {
      if (wifi.bytesUntilLoss < 0 && random() % 10 == 0) wifi.bytesUntilLoss = random() % 50'000, ++losses;
      got.append(reinterpret_cast<char*>(piece.data()), song.readBytes(piece.data(), piece.size()));
    }
    CHECK(got == bench.song && song.status() == Status::Ok);
    wifi.bytesUntilLoss = -1;
  }
  CHECK(losses > 50);

  // Out of reach for a while, in the middle.
  MediaStream song(wifi);
  EQUAL(song.begin(address), Status::Ok);
  std::string got(100'000, '\0');
  song.setTimeout(30'000);
  EQUAL(song.readBytes(got.data(), got.size()), got.size());
  wifi.isOutOfReach = true;
  bench.run(1'000);
  song.setTimeout(8'000);
  const size_t rest = song.readBytes(got.data(), got.size());
  CHECK(rest < got.size() && song.status() == Status::Ok && !song.isOver());
  wifi.isOutOfReach = false;
  std::string more(100'000, '\0');
  song.setTimeout(30'000);
  EQUAL(song.readBytes(more.data(), more.size()), more.size());
  CHECK(more == bench.song.substr(100'000 + rest, 100'000));
  // A long break: the server has ended the connection, but not the stream, because its gadget listens to another one.
  bench.gadget.connect();
  const StreamAddress other = bench.open("/Music/Long title of a concert.wav");
  for (int round = 0; round < 5; ++round) {
    bench.run(50'000);
    EQUAL(bench.get(other, "Range: bytes=0-0\r\n").code, 206);
  }
  EQUAL(song.readBytes(more.data(), more.size()), more.size());
  CHECK(more == bench.song.substr(200'000 + rest, 100'000));
  // For ever.
  wifi.isOutOfReach = true;
  song.setTimeout(60'000);
  CHECK(song.readBytes(more.data(), more.size()) < more.size());
  EQUAL(song.status(), Status::LinkLost);
  CHECK(song.isOver());
  wifi.isOutOfReach = false;
  CHECK(song.seek(5) && song.status() == Status::Ok && song.read() == static_cast<uint8_t>(bench.song[5]));
  // The server starts again and knows nothing of it.
  bench.cutPower();
  song.setTimeout(60'000);
  song.readBytes(more.data(), more.size());
  EQUAL(song.status(), Status::LinkLost);
  wifi.close();
}

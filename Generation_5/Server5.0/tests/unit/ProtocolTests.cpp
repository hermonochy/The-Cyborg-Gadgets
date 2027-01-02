#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <sstream>

#include "../Bench.h"
#include "../../src/services/NtpPacket.h"

using namespace cyborg;

namespace {

std::vector<uint8_t> message(link::Header header, const std::string& payload) {
  std::vector<uint8_t> bytes(link::longestMessage);
  header.length = static_cast<uint16_t>(payload.size());
  std::copy(payload.begin(), payload.end(), bytes.begin() + link::headerSize);
  bytes.resize(link::sealMessage(bytes.data(), header));
  return bytes;
}

std::string fileText(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream text;
  text << in.rdbuf();
  return text.str();
}

}  // namespace

TEST(messagesSurviveBeingCutUp) {
  std::mt19937 random(2);
  for (size_t longest = 20; longest <= 512; longest += 1 + longest / 7) {
    link::FrameCutter cutter;
    link::FrameCollector collector;
    std::vector<uint8_t> target(link::longestMessage);
    collector.provide(target.data(), target.size());
    for (int turn = 0; turn < 30; ++turn) {
      link::Header header;
      header.id = static_cast<uint16_t>(turn);
      const std::vector<uint8_t> bytes = message(header, pattern(random() % (link::longestPayload + 1), random()));
      auto result = link::FrameCollector::Result::NeedsMore;
      for (size_t offset = 0; offset < bytes.size();) {
        uint8_t frame[512];
        const size_t length = cutter.next(bytes.data(), bytes.size(), offset, frame, longest);
        CHECK(length <= longest);
        CHECK(result == link::FrameCollector::Result::NeedsMore);
        result = collector.add(frame, length);
      }
      CHECK(result == link::FrameCollector::Result::Complete);
      CHECK(collector.size() == bytes.size() && std::equal(bytes.begin(), bytes.end(), target.begin()));
      CHECK(link::isIntact(target.data(), collector.size()));
      collector.restart();
    }
  }
}

TEST(everyDamageIsNoticed) {
  link::Header header;
  header.service = 3;
  const std::vector<uint8_t> bytes = message(header, pattern(300));
  for (size_t bit = 0; bit < bytes.size() * 8; ++bit) {
    std::vector<uint8_t> damaged = bytes;
    damaged[bit / 8] ^= static_cast<uint8_t>(1 << bit % 8);
    CHECK(!link::isIntact(damaged.data(), damaged.size()));
  }
  for (size_t length = 0; length < bytes.size(); ++length) CHECK(!link::isIntact(bytes.data(), length));
}

TEST(rubbishDoesNoHarm) {
  Bench bench;
  Gadget gadget(bench);
  EQUAL(gadget.pair(), Status::Ok);
  EQUAL(gadget.server.writeFile("/keep", "safe"), Status::Ok);
  std::mt19937 random(9);
  for (int turn = 0; turn < 3'000; ++turn) {
    if (!gadget.server.isConnected()) EQUAL(gadget.connect(), Status::Ok);
    // Any bytes as frames, valid frames with any payload, and any operation with any payload.
    if (turn % 3 == 0) {
      const std::string frame = pattern(random() % 200, random());
      host::air.handlers->received(static_cast<uint16_t>(gadget.link.slot), reinterpret_cast<const uint8_t*>(frame.data()), frame.size());
      bench.run(5);
      continue;
    }
    const uint8_t service = static_cast<uint8_t>(random() % 9), operation = static_cast<uint8_t>(random() % 24);
    if (service == 7 && operation == link::op::Forget) continue;
    if (service == 7 && operation == link::op::SetAccess) continue;
    if (service == 1 && operation == link::op::Listen) continue;
    if (service == 3 && operation == link::op::Delete) continue;
    std::string payload = pattern(random() % 80, random());
    if (turn % 3 == 1 && payload.size() > 8) {  // Closer to the real thing: a path first.
      payload[0] = static_cast<char>(1 + random() % 4);
      payload[1] = '/';
      for (int index = 2; index < 6; ++index) payload[static_cast<size_t>(index)] = static_cast<char>('a' + random() % 3);
    }
    gadget.server.answerWithinMs = 60'000;
    gadget.server.call(service, operation, [&](link::ByteWriter& out) { out.bytes(payload.data(), payload.size()); });
  }
  if (!gadget.server.isConnected()) EQUAL(gadget.connect(), Status::Ok);
  std::string text;
  EQUAL(gadget.server.readFile("/keep", text), Status::Ok);
  EQUAL(text, std::string("safe"));
  EQUAL(bench.damage(), std::string());
}

TEST(timePacketsAreChecked) {
  using ntp::Verdict;
  uint8_t request[48], answer[48] = {};
  const uint64_t nonce = 0x1122334455667788;
  EQUAL(ntp::makeRequest(request, nonce), 48u);
  answer[0] = 0x24;  // Version 4, from a server.
  answer[1] = 2;
  std::copy_n(request + 40, 8, answer + 24);
  const uint32_t seconds = 3'990'000'000;
  for (int index = 0; index < 4; ++index) answer[32 + index] = answer[40 + index] = static_cast<uint8_t>(seconds >> (24 - 8 * index));
  int64_t offsetUs = 0, delayUs = 0;
  const auto read = [&](const uint8_t* packet, size_t length, uint64_t expected) { return ntp::readAnswer(packet, length, expected, 1'000'000, 1'040'000, offsetUs, delayUs); };
  CHECK(read(answer, 48, nonce) == Verdict::Good);
  EQUAL(offsetUs, (seconds - 2'208'988'800LL) * 1'000'000 - 1'020'000);
  EQUAL(delayUs, 40'000);
  CHECK(read(answer, 47, nonce) != Verdict::Good);
  CHECK(read(answer, 48, nonce + 1) != Verdict::Good);
  const auto changed = [&](size_t at, uint8_t value) {
    uint8_t copy[48];
    std::copy_n(answer, 48, copy);
    copy[at] = value;
    return read(copy, 48, nonce);
  };
  CHECK(changed(0, 0xE4) != Verdict::Good);  // The server's own clock is not right.
  CHECK(changed(0, 0x23) != Verdict::Good);  // From a client.
  CHECK(changed(1, 0) == Verdict::Unwilling);
  CHECK(changed(1, 16) != Verdict::Good);
  CHECK(changed(32, 1) != Verdict::Good && changed(40, 1) != Verdict::Good);
}

TEST(serverAndLibraryShareOneProtocol) {
  const std::filesystem::path root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
  int files = 0;
  for (const auto& item : std::filesystem::directory_iterator(root / "src/link")) {
    CHECK(fileText(item.path()) == fileText(root / "client/CyborgServerClient/src/link" / item.path().filename()));
    ++files;
  }
  CHECK(files >= 5);
}

namespace {

// Sends requests without waiting for answers, as many as wanted.
struct Eager {
  explicit Eager(Bench& bench, uint8_t number) : link(bench, number), bench(bench) {}
  void open() {
    bench.app->gadgets.openWindow(60);
    LinkOptions options;
    options.pairingCode = bench.app->gadgets.code();
    EQUAL(link.connect(options), Status::Ok);
    collector.provide(buffer.data(), buffer.size());
  }
  void send(link::Header header, const std::string& payload) {
    const std::vector<uint8_t> bytes = message(header, payload);
    for (size_t offset = 0; offset < bytes.size();) {
      uint8_t frame[512];
      const size_t length = cutter.next(bytes.data(), bytes.size(), offset, frame, link.longestFrame());
      link.send(frame, length);
    }
  }
  void request(uint16_t id, uint8_t service, uint8_t operation, const std::string& payload) {
    link::Header header;
    header.id = id;
    header.service = service;
    header.operation = operation;
    send(header, payload);
  }
  // Everything that comes within a while.
  std::vector<link::Header> answers(uint32_t forMs) {
    std::vector<link::Header> all;
    uint8_t frame[512];
    for (const uint32_t start = link.nowMs(); link.nowMs() - start < forMs;) {
      const size_t length = link.receive(frame, sizeof(frame), 20);
      if (length == 0 || collector.add(frame, length) != link::FrameCollector::Result::Complete) continue;
      CHECK(link::isIntact(buffer.data(), collector.size()));
      all.push_back(link::readHeader(buffer.data()));
      collector.restart();
    }
    return all;
  }
  SimulatedLink link;
  Bench& bench;
  link::FrameCutter cutter;
  link::FrameCollector collector;
  std::vector<uint8_t> buffer = std::vector<uint8_t>(link::longestMessage);
};

}  // namespace

TEST(threeRequestsOfThreeGadgetsAlwaysFit) {
  Bench bench;
  std::vector<std::unique_ptr<Eager>> gadgets;
  for (uint8_t number = 1; number <= 3; ++number) {
    gadgets.push_back(std::make_unique<Eager>(bench, number));
    gadgets.back()->open();
  }
  const std::string payload = pattern(2'000);
  uint16_t id = 0;
  for (int round = 0; round < 50; ++round) {
    for (int request = 0; request < 3; ++request) {
      ++id;
      for (auto& gadget : gadgets) gadget->request(id, 1, link::op::Echo, payload);
    }
    for (auto& gadget : gadgets) {
      const auto answers = gadget->answers(300);
      EQUAL(answers.size(), 3u);
      for (const link::Header& answer : answers) EQUAL(answer.status, Status::Ok);
    }
    if (checksFailed > 5) return;
  }
}

TEST(aFourthRequestIsTurnedAwayButACancellationIsNot) {
  Bench bench;
  Gadget owner(bench, 9);
  EQUAL(owner.pair(), Status::Ok);
  EQUAL(owner.server.writeFile("/big", pattern(3'000'000)), Status::Ok);
  owner.server.disconnect();
  bench.run(500);
  Eager gadget(bench, 1);
  gadget.open();
  for (uint16_t id = 1; id <= 5; ++id) gadget.request(id, 3, link::op::Checksum, std::string("\4/big\1", 6));
  std::map<int, Status> last;
  for (const link::Header& answer : gadget.answers(200)) last[answer.id] = answer.status;
  EQUAL(last[4], Status::Busy);
  EQUAL(last[5], Status::Busy);
  link::Header cancel;
  cancel.kind = link::Kind::Cancel;
  cancel.id = 2;
  gadget.send(cancel, "");
  for (const link::Header& answer : gadget.answers(20'000)) last[answer.id] = answer.status;
  EQUAL(last[1], Status::Ok);
  EQUAL(last[2], Status::Cancelled);
  EQUAL(last[3], Status::Ok);
  // And after that there is room again.
  gadget.request(6, 1, link::op::Echo, "hello");
  const auto answers = gadget.answers(200);
  CHECK(answers.size() == 1 && answers[0].id == 6 && answers[0].status == Status::Ok);
}

TEST(copiesAtTheSameTimeDoNotMix) {
  Bench bench;
  Gadget owner(bench, 9);
  EQUAL(owner.pair(), Status::Ok);
  const std::string first = pattern(700'000, 1), second = pattern(600'000, 2);
  EQUAL(owner.server.writeFile("/a", first), Status::Ok);
  EQUAL(owner.server.writeFile("/b", second), Status::Ok);
  owner.server.disconnect();
  bench.run(500);
  Eager gadget(bench, 1);
  gadget.open();
  gadget.request(1, 3, link::op::Copy, std::string("\2/a\3/a2\0", 8));
  gadget.request(2, 3, link::op::Copy, std::string("\2/b\3/b2\0", 8));
  int done = 0;
  for (const link::Header& answer : gadget.answers(20'000)) done += answer.status == Status::Ok;
  EQUAL(done, 2);
  CHECK(bench.contents("/a2") == first);
  CHECK(bench.contents("/b2") == second);
  EQUAL(bench.damage(), std::string());
}

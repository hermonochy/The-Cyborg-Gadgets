#include <set>

#include "../../src/core/Sha256.h"
#include "../../src/hardware/RadioAddress.h"
#include "../../src/services/LockService.h"
#include "../../src/services/NameLookupService.h"
#include "../../src/services/PrivacyLevel.h"
#include "../../src/web/Cookies.h"
#include "../../src/web/DnsMessage.h"
#include "../../src/web/Url.h"
#include "Bench.h"
#include "Check.h"

using namespace cyborg;

namespace {

std::string hex(const Digest& digest) {
  std::string text;
  char pair[3];
  for (const uint8_t byte : digest) {
    std::snprintf(pair, sizeof(pair), "%02x", byte);
    text += pair;
  }
  return text;
}

WifiService& wifiOf(Bench& bench) {
  host::state().networks = {{"Home", -50, WifiSecurity::Wpa2, 6}, {"Cafe", -70, WifiSecurity::Open, 1}};
  host::state().wifiPassword = "secret123";
  host::state().wifiAnswers = true;
  auto* wifi = new WifiService(bench.loop, bench.events, bench.jobs, bench.scheduler, bench.settings, bench.time, bench.identity);
  wifi->begin();
  return *wifi;
}

void join(Bench& bench, WifiService& wifi, const std::string& name, const std::string& password) {
  host::state().wifiPassword = password;
  wifi.connect(name, password);
  bench.pump(60);
  CHECK(wifi.isConnected());
}

std::string cleaned(const std::string& address) {
  web::Url url;
  web::parseUrl(address, url);
  return web::withoutTracking(url).text();
}

// Answers DNS questions over a pretend TLS connection.
class LookupPeer : public host::SecurePeer {
 public:
  static inline std::vector<std::string> asked;
  std::string receive(std::string_view bytes) override {
    input += bytes;
    std::string answer;
    while (input.size() >= 2) {
      const size_t length = static_cast<size_t>(static_cast<uint8_t>(input[0])) << 8 | static_cast<uint8_t>(input[1]);
      if (input.size() < length + 2) break;
      answer += reply(input.substr(2, length));
      input.erase(0, length + 2);
    }
    return answer;
  }

 private:
  static std::string reply(const std::string& question) {
    std::string name;
    size_t at = 12;
    while (question[at] != 0) {
      name += (name.empty() ? "" : ".") + question.substr(at + 1, static_cast<uint8_t>(question[at]));
      at += static_cast<uint8_t>(question[at]) + 1u;
    }
    asked.push_back(name);
    const std::string body = question.substr(12, at + 5 - 12);
    std::string message = question.substr(0, 2);
    if (name == "missing.example.org") {
      message += std::string("\x81\x83\0\1\0\0\0\0\0\0", 10) + body;
    } else {
      // First an alias, then the address behind it.
      message += std::string("\x81\x80\0\1\0\2\0\0\0\0", 10) + body + std::string("\xC0\x0C\0\5\0\1\0\0\1\0\0\7\4real\xC0\x0C", 19) + std::string("\4real\xC0\x0C\0\1\0\1\0\0\0\x78\0\4\x5D\xB8\xD8\x22", 21);
    }
    return std::string{static_cast<char>(message.size() >> 8), static_cast<char>(message.size())} + message;
  }
  std::string input;
};

}  // namespace

TEST(digestsMatchTheStandards) {
  Sha256 digest;
  digest.add("abc");
  EQUAL(hex(digest.finish()), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  Sha256 pieces;
  for (int count = 0; count < 1000; ++count) pieces.add(std::string(1000, 'a'));
  EQUAL(hex(pieces.finish()), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  EQUAL(hex(Sha256().finish()), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  EQUAL(hex(signedDigest("Jefe", "what do ya want for nothing?")), "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");  // RFC 4231
  EQUAL(hex(signedDigest(std::string(131, '\xAA'), "Test Using Larger Than Block-Size Key - Hash Key First")), "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
  EQUAL(hex(slowDigest("password", "salt", 2)), "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");
}

TEST(randomAddressesAreMarkedAndDiffer) {
  std::set<std::string> seen;
  for (int count = 0; count < 500; ++count) {
    const RadioAddress address = randomRadioAddress();
    CHECK((address.bytes[0] & 3) == 2);  // Made up, and of one device.
    CHECK(isMadeUp(address.text()));
    seen.insert(address.text());
  }
  EQUAL(seen.size(), 500u);
  CHECK(derivedRadioAddress("secret", "Home") == derivedRadioAddress("secret", "Home"));
  CHECK(!(derivedRadioAddress("secret", "Home") == derivedRadioAddress("secret", "Cafe")));
  CHECK(!(derivedRadioAddress("secret", "Home") == derivedRadioAddress("other", "Home")));
  CHECK(!isMadeUp("24:58:7C:0A:11:9E"));
}

TEST(networksSeeTheAddressTheRuleAsksFor) {
  Bench& bench = newBench();
  bench.setLocal(2026, 12, 30, 12, 0);
  WifiService& wifi = wifiOf(bench);
  wifi.setEnabled(true);
  bench.pump(20);
  auto& joins = host::state().wifiJoins;
  const auto rejoin = [&](const std::string& name, const std::string& password) {
    join(bench, wifi, name, password);
    return joins.back().address;
  };
  // A new one each day, and none that two networks could compare.
  const RadioAddress home = rejoin("Home", "secret123"), cafe = rejoin("Cafe", "");
  CHECK(!home.isFactory() && !(home == cafe));
  CHECK(home == rejoin("Home", "secret123"));
  EQUAL(host::state().wifiHostName, "");
  bench.setLocal(2026, 12, 31, 12, 0);
  CHECK(!(home == rejoin("Home", "secret123")));

  bench.settings.change([](SystemSettings& s) { s.wifiAddress = WifiAddressRule::PerNetwork; });
  const RadioAddress steady = rejoin("Home", "secret123");
  bench.setLocal(2027, 2, 1, 12, 0);
  CHECK(steady == rejoin("Home", "secret123"));
  bench.identity.renew();
  CHECK(!(steady == rejoin("Home", "secret123")));

  bench.settings.change([](SystemSettings& s) { s.wifiAddress = WifiAddressRule::EveryTime; });
  CHECK(!(rejoin("Home", "secret123") == rejoin("Home", "secret123")));

  bench.settings.change([](SystemSettings& s) { s.wifiAddress = WifiAddressRule::Factory, s.tellsNetworksName = true; });
  CHECK(rejoin("Home", "secret123").isFactory());
  wifi.restart();
  bench.pump(5);
  EQUAL(host::state().wifiHostName, "Cyborg Watch");
  CHECK(host::state().wifiAddress.isFactory());
  wifi.setEnabled(false);
}

TEST(aRefusedAddressMeansNoConnection) {
  Bench& bench = newBench();
  WifiService& wifi = wifiOf(bench);
  wifi.setEnabled(true);
  bench.pump(20);
  host::state().wifiRefusesAddress = true;
  wifi.connect("Home", "secret123");
  bench.pump(20);
  CHECK(!wifi.isConnected());
  EQUAL(wifi.problem(), "The radio did not take the random address");
  CHECK(host::state().wifiJoins.empty());
  wifi.setEnabled(false);
}

TEST(theSecretSurvivesARestart) {
  Bench& bench = newBench();
  bench.setLocal(2026, 12, 30, 12, 0);
  const RadioAddress before = bench.identity.wifiAddressFor("Home");
  RadioIdentity again(bench.settings, bench.time);
  CHECK(before == again.wifiAddressFor("Home"));
}

TEST(wifiRestsUntilItIsNeeded) {
  Bench& bench = newBench();
  bench.settings.change([](SystemSettings& s) { s.wifiOnlyWhenNeeded = true; });
  WifiService& wifi = wifiOf(bench);
  wifi.setEnabled(true);
  bench.pump(20);
  join(bench, wifi, "Home", "secret123");
  bench.advance(61);
  bench.pump(10);
  CHECK(wifi.isResting() && !host::state().wifiIsOn);
  {
    const WifiService::Use use = wifi.use();
    bench.pump(80);
    CHECK(wifi.isConnected());
    bench.advance(600);
    CHECK(wifi.isConnected());
  }
  bench.pump(5);
  CHECK(wifi.isConnected());  // More may be wanted in a moment.
  bench.advance(61);
  CHECK(wifi.isResting());

  // Asking for the time brings it back too.
  bench.settings.change([](SystemSettings& s) { s.automaticTime = false; });
  const int64_t lastAnswer = bench.time.lastSyncUtc();
  CHECK(wifi.isAvailable());
  wifi.syncTime();
  CHECK(wifi.timeSyncHint() == "Connecting...");
  bench.pump(80);
  CHECK(wifi.isConnected() && bench.time.syncState() == TimeSyncState::Succeeded && bench.time.lastSyncUtc() > lastAnswer);
  bench.advance(61);
  CHECK(wifi.isResting());

  // With the screen off it comes back for whoever needs it, and goes again soon.
  bench.settings.change([](SystemSettings& s) { s.wifiOnlyWhenNeeded = false; });
  bench.pump(80);
  CHECK(wifi.isConnected());
  bench.advance(60);
  wifi.suspend();
  bench.pump(5);
  CHECK(wifi.isResting());
  {
    const WifiService::Use use = wifi.use();
    bench.pump(80);
    CHECK(wifi.isConnected());
  }
  bench.advance(4);
  CHECK(wifi.isResting());
  wifi.resume();
  bench.pump(80);
  CHECK(wifi.isConnected());

  // Nobody can switch on what the user has switched off.
  wifi.setEnabled(false);
  const WifiService::Use use = wifi.use();
  bench.pump(80);
  CHECK(wifi.state() == WifiState::Off && !host::state().wifiIsOn);
}

TEST(impostorsAreNotJoined) {
  Bench& bench = newBench();
  WifiService& wifi = wifiOf(bench);
  wifi.setEnabled(true);
  bench.pump(20);
  join(bench, wifi, "Home", "secret123");
  // A network of the same name that asks for no password.
  host::state().networks = {{"Home", -40, WifiSecurity::Open, 6}};
  host::dropWifi();
  bench.advance(3);
  bench.pump(80);
  CHECK(!wifi.isConnected() && wifi.state() == WifiState::Idle);

  host::state().networks = {{"Cafe", -40, WifiSecurity::Open, 6}};
  join(bench, wifi, "Cafe", "");
  bench.settings.change([](SystemSettings& s) { s.joinsOpenNetworks = false; });
  wifi.restart();
  bench.pump(80);
  CHECK(!wifi.isConnected());
  wifi.connectSaved("Cafe");  // The user may.
  bench.pump(80);
  CHECK(wifi.isConnected());
  CHECK(host::state().scannedQuietly);
  wifi.setEnabled(false);
}

TEST(privacyLevelsAreRecognised) {
  SystemSettings settings;
  CHECK(privacyOf(settings) == PrivacyLevel::Balanced);
  for (const PrivacyLevel level : {PrivacyLevel::Open, PrivacyLevel::Strict, PrivacyLevel::Balanced}) {
    applyPrivacy(settings, level);
    CHECK(privacyOf(settings) == level);
  }
  settings.nameLookup = NameLookup::DigitaleGesellschaft;
  CHECK(privacyOf(settings) == PrivacyLevel::Balanced);  // Whom to ask is a matter of taste.
  settings.scansQuietly = false;
  CHECK(privacyOf(settings) == PrivacyLevel::Custom);
}

TEST(pinsLockAndMakeWait) {
  Bench& bench = newBench();
  LockService& lock = *new LockService(bench.events, bench.jobs, bench.settings);
  lock.begin();
  CHECK(!lock.hasPin() && !lock.isLocked());
  lock.lock();
  CHECK(!lock.isLocked());
  bool isDone = false;
  lock.setPin("2580", [&] { isDone = true; });
  for (int round = 0; round < 200 && !isDone; ++round) bench.pump(1);
  CHECK(isDone && lock.hasPin());
  lock.noteScreenOff();
  lock.lockIfDue();
  CHECK(lock.isLocked());

  const auto attempt = [&](LockService& service, const std::string& pin) {
    int answer = -1;
    service.tryPin(pin, [&](bool isRight) { answer = isRight; });
    for (int round = 0; round < 200 && service.isChecking(); ++round) bench.pump(1);
    return answer;
  };
  EQUAL(attempt(lock, "2580"), 1);
  CHECK(!lock.isLocked());
  lock.lock();
  for (int count = 0; count < 5; ++count) EQUAL(attempt(lock, "0000"), 0);
  EQUAL(lock.secondsToWait(), 30u);
  EQUAL(attempt(lock, "2580"), -1);  // Not even looked at.
  bench.advance(31);
  EQUAL(attempt(lock, "1111"), 0);
  CHECK(lock.secondsToWait() > 50);

  // Neither a restart nor a look into the storage helps.
  LockService& again = *new LockService(bench.events, bench.jobs, bench.settings);
  again.begin();
  CHECK(again.isLocked() && again.secondsToWait() > 50);
  for (const auto& [key, value] : Preferences::store()["lock"]) CHECK(value.find("2580") == std::string::npos);
  bench.advance(61);
  EQUAL(attempt(again, "2580"), 1);
  CHECK(!again.isLocked());

  // A delay leaves the watch open for a short look away.
  bench.settings.change([](SystemSettings& s) { s.lockAfterSeconds = 60; });
  again.noteScreenOff();
  bench.advance(20);
  again.lockIfDue();
  CHECK(!again.isLocked());
  again.noteScreenOff();
  bench.advance(70);
  again.lockIfDue();
  CHECK(again.isLocked());
  again.removePin();
  CHECK(!again.isLocked() && !again.hasPin());
}

TEST(trackingMarksAreTakenOutOfAddresses) {
  EQUAL(cleaned("https://shop.example/item?id=7&utm_source=mail&utm_campaign=x&fbclid=abc#top"), "https://shop.example/item?id=7#top");
  EQUAL(cleaned("https://shop.example/item?UTM_Source=mail"), "https://shop.example/item");
  EQUAL(cleaned("https://shop.example/item?q=utm_source&lang=en"), "https://shop.example/item?q=utm_source&lang=en");
  EQUAL(cleaned("https://shop.example/?gclid=1&a&b="), "https://shop.example/?a&b=");
  EQUAL(cleaned("https://shop.example/"), "https://shop.example/");
}

TEST(dnsMessagesAreBuiltAndRead) {
  const std::string question = web::dnsQuestion("Example.org.", 0x1234);
  EQUAL(question.size(), 130u);  // The length and one block, whatever the name.
  EQUAL(web::dnsQuestion("a-much-longer-name.with.many.parts.example.org", 1).size(), 130u);
  EQUAL(question.substr(2, 2), std::string("\x12\x34"));
  CHECK(question.find(std::string("\7example\3org\0\0\1\0\1", 17)) != std::string::npos);
  CHECK(web::dnsQuestion("", 1).empty() && web::dnsQuestion("a..b", 1).empty() && web::dnsQuestion(std::string(64, 'a') + ".org", 1).empty() && web::dnsQuestion(std::string(300, 'a'), 1).empty());

  const std::string head("\x12\x34\x81\x80\0\1\0\1\0\0\0\0", 12), name("\7example\3org\0\0\1\0\1", 17), record("\xC0\x0C\0\1\0\1\0\0\1\x2C\0\4\1\2\3\4", 16);
  const web::DnsAnswer answer = web::readDnsAnswer(head + name + record, "example.org", 0x1234);
  CHECK(answer.kind == web::DnsAnswer::Kind::Found);
  EQUAL(answer.address, 0x04030201u);
  EQUAL(answer.seconds, 300u);
  using Kind = web::DnsAnswer::Kind;
  CHECK(web::readDnsAnswer(head + name + record, "example.org", 0x1235).kind == Kind::Damaged);  // An answer to something else.
  CHECK(web::readDnsAnswer(head + name + record, "example.com", 0x1234).kind == Kind::Damaged);
  // Cut anywhere, bent anywhere: no crash, and never an address from nowhere.
  const std::string whole = head + name + record;
  for (size_t length = 0; length < whole.size(); ++length) CHECK(web::readDnsAnswer(whole.substr(0, length), "example.org", 0x1234).kind != Kind::Found);
  for (size_t at = 0; at < whole.size(); ++at) {
    for (int bit = 0; bit < 8; ++bit) {
      std::string bent = whole;
      bent[at] = static_cast<char>(bent[at] ^ 1 << bit);
      web::readDnsAnswer(bent, "example.org", 0x1234);
    }
  }
  std::string endless = head + std::string("\xC0\x0C\0\1\0\1", 6);  // A name that points to itself.
  CHECK(web::readDnsAnswer(endless, "example.org", 0x1234).kind == Kind::Damaged);
  CHECK(web::isLocalName("printer") && web::isLocalName("NAS.local") && web::isLocalName("fritz.box.lan") && !web::isLocalName("example.org"));
}

TEST(namesAreLookedUpInPrivate) {
  Bench& bench = newBench();
  bench.setLocal(2026, 12, 30, 12, 0);
  auto& lookup = *new NameLookupService(bench.loop, bench.events, bench.scheduler, bench.settings, bench.time);
  int connections = 0;
  bool isReachable = true;
  std::string certificate;
  std::shared_ptr<host::SecurePeer> last;
  host::state().secureServer = [&](const SecureConnection::Target& target, WebError& error) -> std::shared_ptr<host::SecurePeer> {
    ++connections;
    certificate = target.certificateName;
    EQUAL(target.port, 853);
    if (!isReachable) return error = WebError::Timeout, nullptr;
    return last = std::make_shared<LookupPeer>();
  };
  LookupPeer::asked.clear();
  lookup.begin();
  uint32_t address = 0;
  CHECK(lookup.resolve("www.example.org", address) == names::Answer::Found);
  EQUAL(address, 0x22D8B85Du);
  EQUAL(certificate, "dns.quad9.net");
  CHECK(lookup.state() == NameLookupService::State::Private);
  CHECK(lookup.resolve("www.example.org", address) == names::Answer::Found);  // Remembered.
  CHECK(lookup.resolve("missing.example.org", address) == names::Answer::Unknown);
  EQUAL(LookupPeer::asked.size(), 2u);
  EQUAL(connections, 1);
  CHECK(lookup.resolve("printer.local", address) == names::Answer::Unasked);
  EQUAL(LookupPeer::asked.size(), 2u);
  // The other side has ended the connection in the meantime.
  last->hasLeft = true;
  CHECK(lookup.resolve("a.example.org", address) == names::Answer::Found);
  EQUAL(connections, 2);

  // Out of reach: the network's own server may help, or nobody.
  last->hasLeft = true;
  isReachable = false;
  CHECK(lookup.resolve("b.example.org", address) == names::Answer::Unasked);
  CHECK(lookup.state() == NameLookupService::State::Unreachable);
  const int tried = connections;
  CHECK(lookup.resolve("c.example.org", address) == names::Answer::Unasked);
  EQUAL(connections, tried);  // Without losing time each time.
  bench.settings.change([](SystemSettings& s) { s.asksNetworkInstead = false; });
  bench.pump();
  CHECK(lookup.resolve("d.example.org", address) == names::Answer::Failed);
  bench.settings.change([](SystemSettings& s) { s.nameLookup = NameLookup::Network; });
  bench.pump();
  CHECK(lookup.resolve("d.example.org", address) == names::Answer::Unasked);
  host::state().secureServer = nullptr;
}

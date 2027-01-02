#include "Console.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <utility>

#include "config/Version.h"
#include "core/Log.h"
#include "core/Retained.h"
#include "hardware/SystemFacts.h"

namespace cyborg {

namespace {

constexpr size_t longestLine = 200;

std::string takeWord(std::string& text) {
  const size_t start = std::min(text.find_first_not_of(' '), text.size());
  const size_t end = std::min(text.find(' ', start), text.size());
  std::string word = text.substr(start, end - start);
  text.erase(0, std::min(text.find_first_not_of(' ', end), text.size()));
  return word;
}

std::string dateOf(int64_t utcUs) {
  const time_t seconds = static_cast<time_t>(utcUs / 1'000'000);
  tm parts{};
  gmtime_r(&seconds, &parts);
  char text[24];
  std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &parts);
  return text;
}

const char* textOf(link::Access access) { return access == link::Access::Owner ? "owner" : access == link::Access::Gadget ? "gadget" : "visitor"; }
const char* textOf(link::TimeState state) { return state == link::TimeState::Valid ? "valid" : state == link::TimeState::Uncertain ? "uncertain" : "unknown"; }
const char* textOf(link::StorageState state) {
  switch (state) {
    case link::StorageState::Missing: return "missing";
    case link::StorageState::Ready: return "ready";
    case link::StorageState::Unreadable: return "no FAT file system";
    case link::StorageState::Failing: return "failing";
  }
  return "";
}
const char* textOf(AddressRule rule) {
  switch (rule) {
    case AddressRule::Factory: return "factory";
    case AddressRule::PerNetwork: return "random for this network";
    case AddressRule::Daily: return "random every day";
    case AddressRule::EveryTime: return "random every time";
    case AddressRule::AsInSettings: return "as in wifi.address";
  }
  return "";
}

}  // namespace

void Console::say(const char* format, ...) {
  char text[256];
  va_list values;
  va_start(values, format);
  std::vsnprintf(text, sizeof(text) - 1, format, values);
  va_end(values);
  writeToSerial((std::string(text) + "\n").c_str());
}

void Console::poll() {
  for (int character = readFromSerial(); character >= 0; character = readFromSerial()) {
    if (character == '\r') continue;
    if (character != '\n') {
      if (line.size() < longestLine) line += static_cast<char>(character);
      continue;
    }
    const std::string complete = std::exchange(line, "");
    run(complete);
  }
}

void Console::ask(const char* question, Answer answer) {
  say("%s", question);
  expected = answer;
}

void Console::run(const std::string& text) {
  if (expected) return (this->*std::exchange(expected, nullptr))(text);
  std::string rest = text;
  const std::string command = takeWord(rest);
  if (command.empty()) return;
  if (command == "help") return help();
  if (command == "info") return info();
  if (command == "code") return say("Pairing code: %06lu", static_cast<unsigned long>(app.gadgets.code()));
  if (command == "pair") {
    app.setMaintenance(true);
    return say("Open for three minutes. Pairing code: %06lu", static_cast<unsigned long>(app.gadgets.code()));
  }
  if (command == "gadgets") return listGadgets();
  if (command == "gadget") return gadget(rest);
  if (command == "wifi") return wifi(rest);
  if (command == "settings") return listSettings();
  if (command == "set") return set(rest);
  if (command == "time") return listTime();
  if (command == "look") return app.discover();
  if (command == "card") return say("%s", link::textOf(app.volume.mount()));
  if (command == "log") {
    if (!rest.empty()) return say("%s", link::textOf(app.settings.set("log.detail", rest)));
    return writeToSerial(log::recentLines().c_str());
  }
  if (command == "restart") return app.restartSoon();
  say("Unknown. \"help\" lists the commands.");
}

void Console::help() {
  writeToSerial(
      "info                 how the server is doing\n"
      "pair                 let new gadgets in for three minutes, and allow updates\n"
      "code                 the pairing code\n"
      "gadgets              trusted gadgets\n"
      "gadget forget N      no longer trust number N\n"
      "gadget owner N       N may change settings; \"gadget user N\" takes that back\n"
      "wifi                 saved networks\n"
      "wifi add             save a network; asks for name and password\n"
      "wifi remove NAME\n"
      "wifi scan            networks in reach\n"
      "wifi connect         go online now\n"
      "time                 what the clock says, and how sure it is\n"
      "settings             all settings\n"
      "set KEY VALUE        change one\n"
      "look                 like a short touch of the button\n"
      "card                 try the SD card again\n"
      "log                  the last messages; \"log on\" shows every detail\n"
      "restart\n");
}

void Console::info() {
  const Retained& kept = retained();
  uint64_t total = 0, free = 0;
  app.volume.space(total, free);
  say("%s \"%s\", version %s, up %lu s, %s", firmwareName, app.settings.get().serverName.c_str(), firmwareVersion, static_cast<unsigned long>(uptimeMs() / 1000), cyborg::textOf(app.system.powerState));
  say("Card: %s, %lu of %lu MB free", textOf(app.volume.state()), static_cast<unsigned long>(free >> 20), static_cast<unsigned long>(total >> 20));
  say("Memory: %lu bytes free, lowest %lu, largest piece %lu", static_cast<unsigned long>(systemfacts::freeMemory()), static_cast<unsigned long>(systemfacts::lowestFreeMemory()),
      static_cast<unsigned long>(systemfacts::largestFreeBlock()));
  say("Gadgets: %d trusted, %d connected%s", app.gadgets.count(), app.sessions.count(), app.gadgets.mayPair() ? ", open for pairing" : "");
  say("Wi-Fi: %s, last trouble: %s", cyborg::textOf(app.wifi.state()), cyborg::textOf(app.wifi.lastTrouble()));
  if (app.streams.isStreaming()) say("Streams: %u open, over \"%s\"", static_cast<unsigned>(app.streams.count()), app.wifi.networkName().c_str());
  say("Slept: %lu times light, %lu times deep, %lu s; crashes: %lu", static_cast<unsigned long>(kept.lightSleeps), static_cast<unsigned long>(kept.deepSleeps),
      static_cast<unsigned long>(kept.asleepUs / 1'000'000), static_cast<unsigned long>(kept.crashes));
  if (const uint16_t battery = systemfacts::batteryMillivolts()) say("Battery: %u mV", battery);
  listTime();
}

void Console::listTime() {
  if (app.clock.state() == link::TimeState::Unknown) return say("Time: unknown since the power was connected");
  say("Time: %s UTC, %s, set %lu s ago, off by up to %lu ms", dateOf(app.clock.nowUtcUs()).c_str(), textOf(app.clock.state()), static_cast<unsigned long>(app.clock.secondsSinceSync()),
      static_cast<unsigned long>(app.clock.estimatedErrorMs()));
}

void Console::listGadgets() {
  if (app.gadgets.count() == 0) return say("None yet. The first one to pair becomes the owner. Code: %06lu", static_cast<unsigned long>(app.gadgets.code()));
  for (const TrustedGadget& item : app.gadgets.all()) say("%u  %s  %s \"%s\" %s", item.id, item.peer.text().c_str(), textOf(item.access), item.name.c_str(), item.kind.c_str());
}

void Console::gadget(const std::string& text) {
  std::string rest = text;
  const std::string what = takeWord(rest);
  char* end = nullptr;
  const long id = std::strtol(rest.c_str(), &end, 10);
  if (rest.empty() || *end != '\0' || id < 0 || id >= TrustedGadgets::most) return say("Give the number that \"gadgets\" shows");
  link::Status status = link::Status::InvalidRequest;
  PeerAddress peer;
  if (what == "forget") {
    status = app.gadgets.forget(static_cast<uint8_t>(id), &peer);
    if (status == link::Status::Ok) app.gadgetService.forgotten(peer);
  } else if (what == "owner" || what == "user") {
    status = app.gadgets.setAccess(static_cast<uint8_t>(id), what == "owner" ? link::Access::Owner : link::Access::Gadget);
    if (status == link::Status::Ok) app.gadgetService.accessChanged();
  }
  say("%s", link::textOf(status));
}

void Console::listNetworks() {
  if (app.networks.all().empty()) return say("None. \"wifi add\" saves one.");
  for (const SavedNetwork& item : app.networks.all()) {
    say("\"%s\"  priority %d, %s, address: %s%s, last trouble: %s", item.name.c_str(), item.priority, item.password.empty() ? "open" : "with password", textOf(item.addressRule), item.isHidden ? ", hidden" : "",
        cyborg::textOf(static_cast<WifiTrouble>(retained().networkTrouble[item.place])));
  }
}

void Console::wifi(const std::string& text) {
  std::string rest = text;
  const std::string what = takeWord(rest);
  if (what.empty()) return listNetworks();
  if (what == "add") return ask("Name of the network:", &Console::nameEntered);
  if (what == "remove") return say("%s", link::textOf(app.networks.remove(rest)));
  if (what == "connect") return app.networks.all().empty() ? say("No saved network") : app.wifi.start(true);
  if (what == "scan") {
    const bool isStarted = app.wifi.scanFor([this](const std::vector<WifiNetwork>& visible) {
      for (const WifiNetwork& network : visible) say("%4d dBm  channel %2u  %s \"%s\"", network.signal, network.channel, network.isOpen ? "open     " : "protected", network.name.c_str());
      say("%u networks", static_cast<unsigned>(visible.size()));
    });
    return say(isStarted ? "Listening..." : "Wi-Fi is in use");
  }
  say("Unknown. \"help\" lists the commands.");
}

void Console::nameEntered(const std::string& text) {
  networkName = text;
  if (text.empty()) return say("Nothing changed");
  ask("Password (empty for an open network). It will not be shown again:", &Console::passwordEntered);
}

void Console::passwordEntered(const std::string& text) {
  SavedNetwork network;
  if (const SavedNetwork* known = app.networks.find(networkName)) network = *known;
  network.name = networkName;
  network.password = text;
  const link::Status status = app.networks.save(std::move(network), true);
  say("%s", status == link::Status::Ok ? "Saved. \"wifi connect\" tries it." : status == link::Status::TooLarge ? "No room for another network" : "A name has 1 to 32 characters, a password 8 to 64");
}

void Console::listSettings() {
  for (int index = 0; index < Settings::count(); ++index) {
    const Settings::Item item = app.settings.item(index);
    if (item.type == Settings::Type::Number) {
      say("%-16s %s  (%lu to %lu)", item.key, item.value.c_str(), static_cast<unsigned long>(item.lowest), static_cast<unsigned long>(item.highest));
    } else {
      say("%-16s %s", item.key, item.type == Settings::Type::Switch ? (item.value == "1" ? "on" : "off") : ("\"" + item.value + "\"").c_str());
    }
  }
}

void Console::set(const std::string& text) {
  std::string value = text;
  const std::string key = takeWord(value);
  const link::Status status = app.settings.set(key, value);
  say("%s", status == link::Status::NotFound ? "No such setting" : status == link::Status::InvalidRequest ? "Outside of what is allowed" : link::textOf(status));
}

}  // namespace cyborg

#pragma once

// What surrounds the server in the tests: time that passes only when somebody waits, a card that can fail or lose power
// at any moment, networks, and other gadgets.

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../src/hardware/BleRadio.h"
#include "../../src/hardware/SleepControl.h"
#include "../../src/hardware/WifiRadio.h"

namespace host {

// ---- Time ----

uint64_t nowUs();
inline uint64_t bootedAtUs = 0;
void advance(uint64_t us, double errorPpm);
void pass(uint64_t us);  // Lets time go by, with everything that is due in it.
void schedule(uint64_t inUs, std::function<void()> event);

inline int64_t trueUtcAtStartUs = 1'798'700'000LL * 1'000'000;  // Late in December 2026.
int64_t trueUtcUs();
inline double sleepErrorPpm = 0, awakeErrorPpm = 0;  // Of the server's own clock.

// ---- The end of a run ----

struct Restart {};
struct DeepSleep {
  uint64_t durationUs;
  bool buttonMayWake;
};

inline cyborg::WakeReason startReason = cyborg::WakeReason::PowerOn;
inline bool isUsbConnected = false, isButtonPressed = false;
inline std::function<void()> buttonChanged;
void setButton(bool isPressed);
inline int lightSleeps = 0;
inline uint64_t lightSleptUs = 0;
inline uint32_t largestFreeBlock = 100'000;
inline bool isLightOn = false;
inline int lightFlashes = 0;

// ---- The card ----

class Card {
 public:
  static constexpr uint32_t sectorCount = 600'000;  // 300 MB, enough for FAT32.
  using Sector = std::array<uint8_t, 512>;

  bool isPresent = true, isFormatted = true;
  bool failsReading = false, failsWriting = false;
  int64_t writesUntilPowerCut = -1;
  bool hasNoPower = false;  // Nothing that the server does from here on can be seen from outside.
  uint64_t writes = 0, reads = 0;
  std::unordered_map<uint32_t, Sector> sectors;  // Those that are not all zero.

  void read(uint32_t sector, uint8_t* target);
  void write(uint32_t sector, const uint8_t* data);
  void format();
};
inline Card card;

// ---- Flash ----

struct Stored {
  uint8_t type;
  std::vector<uint8_t> bytes;
};
inline std::map<std::string, std::map<std::string, Stored>> flash;

// ---- Wi-Fi ----

struct Network {
  std::string name, password;
  int8_t signal = -50;
  bool isHidden = false, refuses = false, hasNoDhcp = false, hasNoInternet = false, answersNothing = false;
  bool isTimeWrong = false;
};
inline std::vector<Network> networks;
struct Joining {
  std::string name;
  cyborg::RadioAddress address;
};
inline std::vector<Joining> joinings;
inline int scans = 0;
inline bool isWifiOn = false;
inline const Network* joinedNetwork = nullptr;
inline std::function<void()> loseWifi;  // The access point is gone.
struct OwnNetwork {
  std::string name, password;
  cyborg::RadioAddress address{};
};
inline std::optional<OwnNetwork> ownNetwork;
inline bool failsToHost = false;
inline int timesHosted = 0;

// A TCP connection, seen from the side of a gadget.
struct Connection {
  std::string toServer, toGadget;
  size_t room = 5'744;  // How much the server can send ahead. That of the real one.
  bool isLeft = false;  // By the gadget.
  bool isOver = false;  // Ended by the server, or with its network.
};
inline std::vector<std::shared_ptr<Connection>> callers;  // Not taken in by the server yet.
inline std::map<int, std::shared_ptr<Connection>> connections;
inline bool isServerListening = false;
// Null if nobody listens.
inline std::shared_ptr<Connection> call() {
  if (!isServerListening || !(ownNetwork || joinedNetwork)) return nullptr;
  callers.push_back(std::make_shared<Connection>());
  return callers.back();
}

// ---- Firmware ----

inline std::vector<uint8_t> receivedFirmware;
inline bool isFirmwareSelected = false, isOnTrial = false;

// ---- Serial port ----

inline std::string serialOutput, serialInput;

// ---- Bluetooth ----

struct Air {
  cyborg::BleRadio* radio = nullptr;
  cyborg::BleRadio::Handlers* handlers = nullptr;
  cyborg::TrustedGadgets* trusted = nullptr;
  bool isOn = false, isAdvertising = false, isListening = false, failsToStart = false;
  cyborg::Advertisement advertisement;
  uint64_t advertisingSinceUs = 0, silentSinceUs = 0, longestSilenceUs = 0;
  int starts = 0;

  struct Link {
    bool isOpen = false;
    size_t mtu = 517;
    cyborg::LinkSecurity security;
    cyborg::LinkPace pace = cyborg::LinkPace::Relaxed;
    std::vector<std::vector<uint8_t>> toGadget;  // Not fetched yet.
    size_t room = 12;                            // Frames the radio takes before it says no.
    std::function<void()> ended;
  };
  std::array<Link, 8> links;
};
inline Air air;

}  // namespace host

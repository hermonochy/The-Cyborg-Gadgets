#pragma once

#include <memory>
#include <string>

#include "../client/CyborgServerClient/src/RemoteFile.h"
#include "../client/CyborgServerClient/src/ServerClient.h"
#include "../src/Console.h"
#include "../src/ServerApp.h"
#include "../src/core/Retained.h"
#include "../src/hardware/SystemClock.h"
#include "Check.h"
#include "host/World.h"

namespace cyborg {

// A whole server in the simulated world. It survives power cuts, restarts and deep sleep as the real one does: with
// nothing but its flash, its card and, except after a power cut, its retained memory.
class Bench {
 public:
  Bench();  // A new server with an empty card.
  ~Bench();

  void boot(WakeReason reason);
  void turn();             // One turn of the server's main loop, or whatever sleep comes of it.
  void run(uint64_t ms);
  template <typename Condition>
  bool runUntil(Condition condition, uint64_t limitMs) {
    for (const uint64_t end = host::nowUs() + limitMs * 1000; host::nowUs() < end; turn()) {
      if (condition()) return true;
    }
    return condition();
  }
  void cutPower(uint64_t offMs = 1000);
  void touch(uint64_t ms);
  std::string say(const std::string& command);  // Over the serial port; returns what came back.

  // Straight on the card, past the server.
  std::string contents(const std::string& path);
  void put(const std::string& path, const std::string& contents);
  bool isThere(const std::string& path);
  std::string damage();  // What is wrong with the file system; empty if nothing.

  std::unique_ptr<ServerApp> app;
  std::unique_ptr<Console> console;
  int boots = 0, deepSleeps = 0;
  uint64_t deepSleptUs = 0;

 private:
  void takeDown();
};

// A gadget's side of the connection.
class SimulatedLink : public ClientLink {
 public:
  explicit SimulatedLink(Bench& bench, uint8_t number = 1) : bench(bench) { address.bytes = {number, 2, 3, 4, 5, 0xC6}; }
  ~SimulatedLink() override { disconnect(); }

  link::Status connect(const LinkOptions& options) override;
  void disconnect() override;
  bool isConnected() const override { return slot >= 0; }
  size_t longestFrame() const override { return std::min<size_t>(mtu - 3, 512); }
  bool send(const uint8_t* frame, size_t length) override;
  size_t receive(uint8_t* frame, size_t room, uint32_t longestWaitMs) override;
  uint32_t nowMs() const override { return static_cast<uint32_t>(host::nowUs() / 1000); }
  uint64_t nowUs() const override { return host::nowUs(); }

  PeerAddress address{1, {}};
  size_t mtu = 517;
  bool hasKeys = false;
  int64_t framesUntilLoss = -1;    // Then the connection breaks.
  int64_t framesUntilDamage = -1;  // Then one bit is wrong.
  int64_t framesUntilGap = -1;     // Then one frame is missing.
  uint64_t frames = 0;
  int slot = -1;

 private:
  bool passes(std::vector<uint8_t>& frame);
  Bench& bench;
};

// The usual case: a gadget that owns the server.
struct Gadget {
  explicit Gadget(Bench& bench, uint8_t number = 1) : link(bench, number), server(link), bench(bench) {}
  Status connect(uint32_t code = 0, const std::string& name = "Tester");
  Status pair();  // With the right code.
  SimulatedLink link;
  ServerClient server;
  Bench& bench;
};

std::string pattern(size_t length, uint32_t seed = 1);

inline std::ostream& operator<<(std::ostream& out, PowerState state) { return out << textOf(state); }
inline std::ostream& operator<<(std::ostream& out, WifiTrouble trouble) { return out << textOf(trouble); }
inline std::ostream& operator<<(std::ostream& out, WakeReason reason) { return out << static_cast<int>(reason); }
namespace link {
inline std::ostream& operator<<(std::ostream& out, Status status) { return out << textOf(status); }
inline std::ostream& operator<<(std::ostream& out, TimeState state) { return out << static_cast<int>(state); }
}  // namespace link

}  // namespace cyborg

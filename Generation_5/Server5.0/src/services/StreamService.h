#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../server/Desk.h"
#include "../storage/PathLocks.h"
#include "../storage/Volume.h"
#include "MediaServer.h"
#include "NetworkTask.h"
#include "SavedNetworks.h"
#include "Settings.h"
#include "WifiManager.h"

namespace cyborg {

// Sound and video over Wi-Fi, for which Bluetooth is too slow. A gadget asks for a file here, over Bluetooth, and gets
// an address to fetch it from. The server switches Wi-Fi on for it: a network of its own that lasts as long as it is
// needed, or one of the saved ones.
class StreamService : public Service, private NetworkTask {
 public:
  StreamService(Desk& desk, Volume& volume, PathLocks& locks, SavedNetworks& networks, WifiManager& wifi, WifiRadio& radio, const Settings& settings);

  std::function<bool()> mustWait;  // Something else needs the server's strength.

  std::span<const Operation> operations() const override;
  void gadgetLeft(uint32_t session) override;
  bool isAtWork() const override { return !waiting.empty(); }

  // One turn. Returns after how many milliseconds the next one makes sense.
  uint32_t work();
  void closeAll(link::Status why);
  void closeThoseOf(const PeerAddress& owner);
  bool isStreaming() const { return !offers.empty() || isOpen(); }
  size_t count() const { return offers.size(); }
  NetworkTask& presence() { return *this; }  // What keeps the server online in a saved network.

 private:
  using Network = link::StreamNetwork;
  struct Waiting {
    Ticket ticket;
    uint32_t offer;
  };

  void open(Call& call);
  void close(Call& call);
  void list(Call& call);

  // Of the network task.
  const char* name() const override { return "streaming"; }
  bool isDue() const override { return network == Network::Shared && !offers.empty() && !isOpen(); }
  void start() override;
  State state() override;
  void stop() override;
  bool isPatient() const override { return true; }

  bool isOpen() const { return server.isOpen(); }
  bool isWanted() const { return !offers.empty() || linger.isAhead(); }
  void keepNetwork();
  void hostNetwork();
  void opened();
  void describe(const MediaOffer& offer, link::ByteWriter& out) const;
  MediaOffer* find(uint32_t id);
  void touch(const PeerAddress& owner);
  void end(uint32_t id, link::Status why);

  Desk& desk;
  Volume& volume;
  PathLocks& locks;
  SavedNetworks& networks;
  WifiManager& wifi;
  WifiRadio& radio;
  const Settings& settings;
  MediaServer server{volume};

  std::vector<MediaOffer> offers;
  std::vector<Waiting> waiting;  // For the network.
  Network network = Network::Own;
  std::string password;  // Of the server's own network. Kept nowhere else.
  Deadline linger;    // The network outlasts its last stream a little.
  Deadline progress;  // When to tell those who wait that it goes on.
  bool hasAskedForNetwork = false;
  uint32_t lastId = 0;
};

}  // namespace cyborg

#pragma once

#include <mutex>
#include <string>
#include <vector>

#include "../core/Platform.h"
#include "../hardware/BleRadio.h"
#include "../hardware/FlashStore.h"
#include "../link/Protocol.h"

namespace cyborg {

// A gadget that has been paired: its keys and what it may do.
struct TrustedGadget {
  uint8_t id = 0;  // Also the place in the flash.
  PeerAddress peer;
  link::Access access = link::Access::Gadget;
  std::string name, kind;
  uint32_t lastSeenUtc = 0;
  std::vector<uint8_t> ourKeys, theirKeys;  // As the Bluetooth stack wants them back.
};

// The list of trusted gadgets, and when new ones may join it. The stack of the Arduino core would remember no more
// than three. Used by the Bluetooth task and the main loop.
class TrustedGadgets {
 public:
  static constexpr int most = 12;
  enum class Side : uint8_t { Ours, Theirs };

  void load();
  std::vector<TrustedGadget> all() const;
  int count() const;
  bool hasRoomFor(const PeerAddress& peer) const;
  link::Access accessOf(const PeerAddress& peer) const;

  // For the Bluetooth stack.
  bool keepKeys(Side side, const PeerAddress& peer, const void* keys, size_t length);
  std::vector<uint8_t> keys(Side side, const PeerAddress& peer) const;
  std::vector<uint8_t> keysAt(Side side, int index) const;  // Empty past the end.
  void dropKeys(Side side, const PeerAddress& peer);

  void noteVisit(const PeerAddress& peer, const std::string& name, const std::string& kind, uint32_t nowUtc);
  link::Status setAccess(uint8_t id, link::Access access);
  link::Status forget(uint8_t id, PeerAddress* peer = nullptr);
  void clear();

  // Pairing takes the code and an open window. Without any trusted gadget the window is always open.
  bool mayPair() const;
  void openWindow(uint32_t seconds);
  void closeWindow();
  uint32_t windowSecondsLeft() const;
  void pairingFailed();  // The window closes after a few, or the code could be found by trying.
  uint32_t code() const { return pairingCode; }
  bool setCode(uint32_t code);

 private:
  TrustedGadget* find(const PeerAddress& peer);
  const TrustedGadget* find(const PeerAddress& peer) const;
  void save(const TrustedGadget& gadget);

  mutable std::mutex guard;
  mutable FlashStore store{"gadgets"};
  std::vector<TrustedGadget> gadgets;
  uint32_t pairingCode = 0;
  Deadline window;
  int failures = 0;
};

}  // namespace cyborg

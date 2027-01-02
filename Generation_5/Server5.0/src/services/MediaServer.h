#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "../core/Platform.h"
#include "../hardware/BleRadio.h"
#include "../hardware/NetSocket.h"
#include "../storage/PathLocks.h"
#include "../storage/Volume.h"
#include "HttpRequest.h"

namespace cyborg {

// A file that may be fetched under an address nobody can guess.
struct MediaOffer {
  uint32_t id = 0;
  PeerAddress owner;
  std::string target;  // The address without the server's own part.
  std::string path;
  const char* type = "";
  uint32_t size = 0;
  uint64_t sentBytes = 0;
  PathLock lock;
  Deadline unused;
  bool isKnown = false;  // The gadget has been told the address.
};

// Hands out the offered files by HTTP/1.1, in turns with everything else the server does.
class MediaServer {
 public:
  static constexpr uint16_t port = 80;

  explicit MediaServer(Volume& volume) : volume(volume) {}

  std::function<MediaOffer*(std::string_view target)> find;
  std::function<void(uint32_t offer, size_t bytes)> sent;
  std::function<void(uint32_t offer, link::Status why)> ended;  // The gadget wants no more, or the card gives no more.

  bool open();
  void close();
  bool isOpen() const { return listener.isOpen(); }
  void drop(uint32_t offer);
  bool isServing(uint32_t offer) const;
  // Milliseconds until it is worth another turn.
  uint32_t work(uint32_t longestPauseMs);

 private:
  static constexpr int mostStreams = 2;  // Each needs 8 KB for its file and its buffer.

  struct Connection {
    Connection(std::unique_ptr<NetSocket> socket, Volume& volume) : socket(std::move(socket)), file(volume) {}
    std::unique_ptr<NetSocket> socket;
    HttpRequest request;
    Deadline patience;
    std::string head;  // What has not been sent of it.
    bool isAnswering = false;
    uint32_t offer = 0;  // 0 without contents.
    CardFile file;
    uint32_t left = 0;  // To be read from the card.
    std::unique_ptr<uint8_t[]> buffer;
    size_t filled = 0, sent = 0;
  };
  enum class Turn : uint8_t { Ready, Waiting, Over };

  Turn listen(Connection& connection);
  Turn speak(Connection& connection, uint32_t longestPauseMs);
  void answer(Connection& connection);
  bool prepare(Connection& connection, const MediaOffer& offer, const HttpRequest::Range& range);

  Volume& volume;
  NetListener listener;
  std::array<std::unique_ptr<Connection>, mostStreams + 1> connections;  // One more to hear what somebody else wants.
};

}  // namespace cyborg

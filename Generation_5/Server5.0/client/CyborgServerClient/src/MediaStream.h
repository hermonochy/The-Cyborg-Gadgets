#pragma once

#include <Stream.h>

#include <memory>

#include "ServerClient.h"
#include "StreamLink.h"

namespace cyborg {

// Sound or video from the server, read while it arrives. It is used like an open file, by everything that reads from a
// Stream of the Arduino core. Each call also fetches what has come in meanwhile, so whoever plays from it should ask for
// small pieces and often. When the connection is lost, it makes a new one and goes on at the same place.
class MediaStream : public Stream {
 public:
  // The buffer bridges pauses of the radio: 32 KB are 0.2 s of uncompressed CD sound, or 2 s of an MP3 with 128 kbit/s.
  explicit MediaStream(StreamLink& link, size_t bufferSize = 32 * 1024) : net(link), room(bufferSize < smallestBuffer ? smallestBuffer : bufferSize) {}
  ~MediaStream() override { net.close(); }

  // Joins the server's own network if there is one, and waits for the first bytes.
  Status begin(const StreamAddress& stream);
  // Tells the server that the file is no longer needed, so that it can switch Wi-Fi off.
  void end();

  // What is there at the moment, perhaps nothing. Stream::readBytes() waits, as long as setTimeout() says.
  size_t read(uint8_t* target, size_t length);
  size_t readBytes(char* target, size_t length) override;
  size_t readBytes(uint8_t* target, size_t length) override { return readBytes(reinterpret_cast<char*>(target), length); }
  int read() override;
  int peek() override;
  int available() override;  // 0 may also mean that the radio is slow just now. See isOver().
  size_t write(uint8_t) override { return 0; }

  bool seek(uint32_t position);
  uint32_t position() const { return at; }
  uint32_t size() const { return address.size; }
  const std::string& type() const { return address.type; }
  bool isOver() const { return at >= address.size || trouble != Status::Ok; }  // All read, or nothing more will come.
  Status status() const { return trouble; }

 private:
  static constexpr size_t smallestBuffer = 4 * 1024;

  void fetch(uint32_t waitMs);
  bool ask();
  void store(const char* data, size_t length);
  void skip(size_t length);
  void startOver();
  void hangUp();

  StreamLink& net;
  const size_t room;
  StreamAddress address;
  std::unique_ptr<uint8_t[]> ring;
  size_t start = 0, filled = 0;
  uint32_t at = 0;          // In the file. What is in the ring begins here.
  bool isConnected = false;
  bool hasHeard = false;    // Something has come since the last request.
  uint32_t heardAtMs = 0, askedAtMs = 0, lostAtMs = 0;
  Status trouble = Status::NotConnected;
};

}  // namespace cyborg

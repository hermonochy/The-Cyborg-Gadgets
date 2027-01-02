#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <string>

#include "ServerClient.h"

namespace cyborg {

// An open file on the server. Reads ahead and writes behind, so that small pieces are as fast as large ones. What was
// written takes the place of an older file only when close() succeeds.
class RemoteFile {
 public:
  RemoteFile() = default;
  ~RemoteFile() { abandon(); }
  RemoteFile(const RemoteFile&) = delete;
  RemoteFile& operator=(const RemoteFile&) = delete;

  bool isOpen() const { return client != nullptr; }
  size_t read(void* buffer, size_t length);         // Less than asked for only at the end or after an error.
  size_t write(const void* data, size_t length);    // The same.
  bool seek(uint32_t position);                     // Only while reading.
  bool flush();                                     // Everything written has reached the server.
  uint32_t position() const { return at; }
  uint32_t size() const { return length; }
  uint32_t modifiedUtc() const { return modified; }

  // Writing: waits until the server has compared the checksum and put the file in its place.
  Status close(const ServerClient::Progress& progress = nullptr);
  void abandon();       // Leaves no trace of what was written.
  void keepForLater();  // Leaves it on the server, where opening with link::resumes goes on.

  Status status() const { return trouble; }

  // For going on with an upload: the checksum of what is already there.
  void continueWith(uint32_t crcOfBeginning) { crc = crcOfBeginning; }

 private:
  friend class ServerClient;
  struct Piece {
    uint16_t id;
    uint32_t offset;
    uint32_t length;
  };

  bool isUsable();
  bool requestPiece();
  bool takePiece();           // The next answer to a read.
  bool takeConfirmation();    // The next answer to a write.
  bool sendBuffer();
  void settle();              // Lets every answer under way come in.
  Status end(link::CloseAction action, const ServerClient::Progress& progress);
  void giveUp(Status status);

  ServerClient* client = nullptr;
  uint32_t linkNumber = 0;
  uint8_t handle = 0;
  link::OpenMode mode = link::OpenMode::Read;
  uint32_t at = 0, length = 0, modified = 0;
  uint32_t requested = 0;     // Up to here pieces have been asked for.
  uint32_t sent = 0, crc = 0;
  std::unique_ptr<uint8_t[]> buffer;
  uint32_t bufferOffset = 0;  // Of its first byte in the file.
  size_t bufferSize = 0;
  std::deque<Piece> underWay;
  Status trouble = Status::Ok;
};

}  // namespace cyborg

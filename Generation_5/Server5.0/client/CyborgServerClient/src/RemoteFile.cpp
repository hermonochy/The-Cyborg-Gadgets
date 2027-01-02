#include "RemoteFile.h"

#include <algorithm>
#include <cstring>

namespace cyborg {

namespace {

constexpr uint8_t fileService = static_cast<uint8_t>(link::ServiceId::Files);

}  // namespace

bool RemoteFile::isUsable() {
  if (!client || trouble != Status::Ok) return false;
  if (client->isConnected() && client->linkCount == linkNumber) return true;
  giveUp(Status::LinkLost);
  return false;
}

void RemoteFile::giveUp(Status status) {
  if (status == Status::DamagedMessage) {  // The rest of the file cannot follow a piece that is missing. A new connection takes it up again.
    client->disconnectForNow();
    status = Status::LinkLost;
  }
  trouble = status;
  bufferSize = 0;
  if (status == Status::LinkLost || status == Status::TimedOut) underWay.clear();
}

// ---- Reading ----

bool RemoteFile::requestPiece() {
  const uint32_t size = std::min<uint32_t>(link::longestData, length - requested);
  link::ByteWriter out = client->compose();
  out.u8(handle).u32(requested).u16(static_cast<uint16_t>(size));
  Piece piece{0, requested, size};
  if (const Status status = client->post(fileService, link::op::Pull, out, piece.id); status != Status::Ok) return giveUp(status), false;
  requested += size;
  underWay.push_back(piece);
  return true;
}

bool RemoteFile::takePiece() {
  const Piece piece = underWay.front();
  underWay.pop_front();
  link::ByteReader in;
  if (const Status status = client->await(piece.id, in); status != Status::Ok) return giveUp(status), false;
  bufferOffset = in.u32();
  bufferSize = in.remaining();
  if (bufferOffset != piece.offset || bufferSize != piece.length) return giveUp(Status::TransferInterrupted), false;  // The file has become shorter.
  std::memcpy(buffer.get(), in.position(), bufferSize);
  return true;
}

size_t RemoteFile::read(void* target, size_t wanted) {
  if (!isUsable() || mode != link::OpenMode::Read) return 0;
  uint8_t* to = static_cast<uint8_t*>(target);
  size_t done = 0;
  while (done < wanted && at < length) {
    if (at >= bufferOffset && at < bufferOffset + bufferSize) {
      const size_t inside = at - bufferOffset, part = std::min(wanted - done, bufferSize - inside);
      std::memcpy(to + done, buffer.get() + inside, part);
      done += part;
      at += static_cast<uint32_t>(part);
      continue;
    }
    if (!isUsable()) break;
    client->settleFiles(this);
    // One piece after opening or jumping; once it turns out that reading goes on, as many as may be under way.
    const bool isGoingOn = bufferSize > 0 && at == bufferOffset + bufferSize;
    if (underWay.empty() && requested != at) requested = at;
    const size_t most = isGoingOn ? client->window : 1;
    while (underWay.size() < most && requested < length) {
      if (!requestPiece()) return done;
    }
    if (underWay.empty() || !takePiece()) break;
  }
  return done;
}

bool RemoteFile::seek(uint32_t position) {
  if (!isUsable() || mode != link::OpenMode::Read || position > length) return false;
  if (position == at) return true;
  at = position;
  if (at >= bufferOffset && at < bufferOffset + bufferSize) return true;
  settle();
  bufferSize = 0;
  requested = at;
  return trouble == Status::Ok;
}

// ---- Writing ----

bool RemoteFile::takeConfirmation() {
  const Piece piece = underWay.front();
  underWay.pop_front();
  link::ByteReader in;
  if (const Status status = client->await(piece.id, in); status != Status::Ok) return giveUp(status), false;
  return true;
}

bool RemoteFile::sendBuffer() {
  if (!isUsable()) return false;
  client->settleFiles(this);
  while (underWay.size() >= client->window) {
    if (!takeConfirmation()) return false;
  }
  if (bufferSize == 0) return true;
  link::ByteWriter out = client->compose();
  out.u8(handle).u32(sent).bytes(buffer.get(), bufferSize);
  Piece piece{0, sent, static_cast<uint32_t>(bufferSize)};
  if (const Status status = client->post(fileService, link::op::Push, out, piece.id); status != Status::Ok) return giveUp(status), false;
  underWay.push_back(piece);
  sent += static_cast<uint32_t>(bufferSize);
  bufferSize = 0;
  return true;
}

size_t RemoteFile::write(const void* data, size_t size) {
  if (!isUsable() || mode == link::OpenMode::Read) return 0;
  const uint8_t* from = static_cast<const uint8_t*>(data);
  size_t done = 0;
  while (done < size) {
    if (bufferSize == link::longestData && !sendBuffer()) break;
    const size_t part = std::min(size - done, link::longestData - bufferSize);
    std::memcpy(buffer.get() + bufferSize, from + done, part);
    crc = link::crc32(from + done, part, crc);
    bufferSize += part;
    done += part;
    at += static_cast<uint32_t>(part);
  }
  length = std::max(length, at);
  return done;
}

bool RemoteFile::flush() {
  if (mode == link::OpenMode::Read) return true;
  if (!sendBuffer()) return false;
  settle();
  return trouble == Status::Ok;
}

// ---- Ending ----

void RemoteFile::settle() {
  if (!client || client->linkCount != linkNumber) underWay.clear();
  const bool wasReading = mode == link::OpenMode::Read && !underWay.empty();
  while (!underWay.empty()) {
    const Piece piece = underWay.front();
    underWay.pop_front();
    link::ByteReader in;
    const Status status = client->await(piece.id, in);
    if (status != Status::Ok && trouble == Status::Ok) giveUp(status);
  }
  if (wasReading) requested = std::max(at, bufferOffset + static_cast<uint32_t>(bufferSize));  // What was read ahead is thrown away.
}

Status RemoteFile::end(link::CloseAction action, const ServerClient::Progress& progress) {
  if (!client) return trouble == Status::Ok ? Status::InvalidHandle : trouble;
  const bool isUpload = mode == link::OpenMode::Write;
  if (action != link::CloseAction::Abandon && mode != link::OpenMode::Read && trouble == Status::Ok) sendBuffer();
  settle();
  Status status = trouble;
  if (client->isConnected() && client->linkCount == linkNumber) {
    // A file with something missing must not take the place of a good one.
    const link::CloseAction actual = trouble != Status::Ok && action == link::CloseAction::Finish ? link::CloseAction::Abandon : action;
    const Status closed = client->call(
        fileService, link::op::Close, [&](link::ByteWriter& out) { out.u8(handle).u8(static_cast<uint8_t>(actual)).u8(isUpload && actual == link::CloseAction::Finish).u32(crc); }, nullptr, progress);
    if (status == Status::Ok) status = closed;
  } else if (status == Status::Ok && mode != link::OpenMode::Read && action != link::CloseAction::Abandon) {
    status = Status::LinkLost;
  }
  if (trouble != Status::Ok && client->latest != trouble) client->fail(trouble);
  std::erase(client->files, this);
  client = nullptr;
  buffer.reset();
  bufferSize = 0;
  trouble = status;
  return status;
}

Status RemoteFile::close(const ServerClient::Progress& progress) { return end(link::CloseAction::Finish, progress); }

void RemoteFile::abandon() {
  if (client) end(link::CloseAction::Abandon, nullptr);
}

void RemoteFile::keepForLater() {
  if (client) end(link::CloseAction::KeepForLater, nullptr);
}

}  // namespace cyborg

#include "MediaServer.h"

#include <algorithm>
#include <new>
#include <utility>

#include "../hardware/SystemFacts.h"

namespace cyborg {

namespace {

constexpr size_t pieceSize = 4 * 1024;
constexpr int piecesAtOnce = 4;  // Then the others have a turn.
constexpr uint32_t memoryForAnother = 24 * 1024;  // Buffers, and what TCP holds until it is acknowledged.
constexpr uint32_t headWithinMs = 5'000;
constexpr uint32_t sendingTurnMs = 2, idleTurnMs = 20;

std::string headOf(const char* status, std::string_view fields, uint32_t length) {
  return std::string("HTTP/1.1 ") + status + "\r\nConnection: close\r\nContent-Length: " + std::to_string(length) + "\r\n" + std::string(fields) + "\r\n";
}

}  // namespace

bool MediaServer::open() { return listener.isOpen() || listener.open(port); }

void MediaServer::close() {
  for (auto& connection : connections) connection.reset();
  listener.close();
}

void MediaServer::drop(uint32_t offer) {
  for (auto& connection : connections) {
    if (connection && connection->offer == offer) connection.reset();
  }
}

bool MediaServer::isServing(uint32_t offer) const {
  return std::any_of(connections.begin(), connections.end(), [offer](const auto& connection) { return connection && connection->offer == offer; });
}

uint32_t MediaServer::work(uint32_t longestPauseMs) {
  if (!listener.isOpen()) return UINT32_MAX;
  bool isBusy = false, isReady = false;
  for (auto& connection : connections) {
    if (!connection) {
      auto socket = listener.accept();
      if (!socket) continue;
      connection.reset(new (std::nothrow) Connection(std::move(socket), volume));
      if (!connection) continue;
      connection->patience.set(headWithinMs);
    }
    const Turn turn = connection->isAnswering ? speak(*connection, longestPauseMs) : listen(*connection);
    if (turn == Turn::Over) connection.reset();
    isBusy |= turn != Turn::Over;
    isReady |= turn == Turn::Ready;
  }
  return isReady ? 0 : isBusy ? sendingTurnMs : idleTurnMs;
}

MediaServer::Turn MediaServer::listen(Connection& connection) {
  char data[256];
  const int got = connection.socket->receive(data, sizeof(data));
  if (got == NetSocket::broken) return Turn::Over;
  if (got == 0) return connection.patience.isAhead() ? Turn::Waiting : Turn::Over;
  switch (connection.request.take(data, static_cast<size_t>(got))) {
    case HttpRequest::State::Incomplete:
      return connection.patience.isAhead() ? Turn::Ready : Turn::Over;
    case HttpRequest::State::Malformed:
      connection.head = headOf("400 Bad Request", "", 0);
      break;
    case HttpRequest::State::Complete:
      answer(connection);
      break;
  }
  connection.isAnswering = true;
  connection.patience.set(headWithinMs);
  return Turn::Ready;
}

void MediaServer::answer(Connection& connection) {
  const HttpRequest& request = connection.request;
  const MediaOffer* offer = find(request.path());
  if (!offer) {
    connection.head = headOf("404 Not Found", "", 0);
    return;
  }
  if (request.method() == HttpRequest::Method::Other) {
    connection.head = headOf("405 Method Not Allowed", "Allow: GET, HEAD, DELETE\r\n", 0);
    return;
  }
  if (request.method() == HttpRequest::Method::Delete) {
    connection.head = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
    return ended(offer->id, link::Status::Ok);
  }
  const std::string size = std::to_string(offer->size);
  HttpRequest::Range range;
  const HttpRequest::Extent extent = request.extent(offer->size, range);
  if (extent == HttpRequest::Extent::Impossible) {
    connection.head = headOf("416 Range Not Satisfiable", "Content-Range: bytes */" + size + "\r\n", 0);
    return;
  }
  if (request.method() == HttpRequest::Method::Get && !prepare(connection, *offer, range)) {
    connection.head = headOf("503 Service Unavailable", "Retry-After: 1\r\n", 0);
    return;
  }
  std::string fields = std::string("Content-Type: ") + offer->type + "\r\nAccept-Ranges: bytes\r\nCache-Control: no-store\r\n";
  const bool isPart = extent == HttpRequest::Extent::Part;
  if (isPart) fields += "Content-Range: bytes " + std::to_string(range.first) + "-" + std::to_string(range.last) + "/" + size + "\r\n";
  connection.head = headOf(isPart ? "206 Partial Content" : "200 OK", fields, range.length());
}

bool MediaServer::prepare(Connection& connection, const MediaOffer& offer, const HttpRequest::Range& range) {
  drop(offer.id);  // Whoever asks again has jumped to another place and does not read on there.
  const auto count = std::count_if(connections.begin(), connections.end(), [](const auto& item) { return item && item->offer != 0; });
  if (count >= mostStreams || (count > 0 && systemfacts::freeMemory() < memoryForAnother)) return false;
  connection.buffer.reset(new (std::nothrow) uint8_t[pieceSize]);
  if (!connection.buffer || connection.file.open(offer.path, CardFile::Mode::Read) != link::Status::Ok || connection.file.seek(range.first) != link::Status::Ok) {
    connection.file.close();
    connection.buffer.reset();
    return false;
  }
  connection.offer = offer.id;
  connection.left = range.length();
  return true;
}

MediaServer::Turn MediaServer::speak(Connection& connection, uint32_t longestPauseMs) {
  for (int piece = 0; piece < piecesAtOnce; ++piece) {
    const bool isHead = !connection.head.empty();
    if (!isHead && connection.sent == connection.filled) {
      if (connection.left == 0) return Turn::Over;
      // Up to the next round place, from which the card can be read without a detour.
      const size_t wanted = std::min<size_t>(connection.left, pieceSize - connection.file.position() % pieceSize);
      size_t got = 0;
      const link::Status status = connection.file.read(connection.buffer.get(), wanted, got);
      if (status != link::Status::Ok || got != wanted) {
        ended(std::exchange(connection.offer, 0), status == link::Status::Ok ? link::Status::StorageError : status);
        return Turn::Over;
      }
      connection.left -= static_cast<uint32_t>(got);
      connection.filled = got;
      connection.sent = 0;
    }
    const size_t length = isHead ? connection.head.size() : connection.filled - connection.sent;
    const int taken = connection.socket->send(isHead ? static_cast<const void*>(connection.head.data()) : connection.buffer.get() + connection.sent, length);
    if (taken == NetSocket::broken) return Turn::Over;
    if (taken == 0) return connection.patience.isAhead() ? Turn::Waiting : Turn::Over;
    connection.patience.set(longestPauseMs);
    if (isHead) {
      connection.head.erase(0, static_cast<size_t>(taken));
    } else {
      connection.sent += static_cast<size_t>(taken);
      sent(connection.offer, static_cast<size_t>(taken));
    }
    if (static_cast<size_t>(taken) < length) return Turn::Waiting;
  }
  return Turn::Ready;
}

}  // namespace cyborg

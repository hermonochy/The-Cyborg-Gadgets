#include "MediaStream.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <new>
#include <utility>

namespace cyborg {

namespace {

constexpr uint32_t connectWithinMs = 2'000, answerWithinMs = 3'000;
constexpr uint32_t silenceMs = 3'000;     // Then the connection counts as lost.
constexpr uint32_t askAgainMs = 300;
constexpr uint32_t patienceMs = 20'000;   // Without a connection, before it gives up.
constexpr size_t longestHead = 1'024;

}  // namespace

Status MediaStream::begin(const StreamAddress& stream) {
  hangUp();
  address = stream;
  at = 0;
  startOver();
  if (!ring) ring.reset(new (std::nothrow) uint8_t[room]);
  if (!ring) return trouble = Status::TooLarge;
  if (address.target.empty()) return trouble = Status::InvalidRequest;
  if (address.network == link::StreamNetwork::Own && !net.join(address.networkName, address.password)) return trouble = Status::WifiUnavailable;
  trouble = Status::Ok;
  startOver();  // Joining took its time.
  while (filled == 0 && !isOver()) fetch(20);
  return trouble;
}

void MediaStream::end() {
  hangUp();
  const bool isKnown = trouble != Status::NotConnected && trouble != Status::NotFound && !address.target.empty();
  trouble = Status::NotConnected;
  filled = 0;
  if (!isKnown || !net.connect(address.host, address.port, connectWithinMs)) return;
  const std::string request = "DELETE " + address.target + " HTTP/1.1\r\nHost: " + address.host + "\r\nConnection: close\r\n\r\n";
  char answer[64];
  if (net.send(request.data(), request.size(), answerWithinMs)) net.receive(answer, sizeof(answer), answerWithinMs);
  net.close();
}

void MediaStream::startOver() {
  hangUp();
  start = filled = 0;
  lostAtMs = net.nowMs();
  askedAtMs = lostAtMs - askAgainMs;
}

void MediaStream::hangUp() {
  if (isConnected) net.close();
  isConnected = false;
  if (std::exchange(hasHeard, false)) lostAtMs = net.nowMs();
}

// ---- Reading ----

size_t MediaStream::read(uint8_t* target, size_t length) {
  fetch(0);
  length = std::min(length, filled);
  const size_t first = std::min(length, room - start);
  if (length > 0) std::memcpy(target, ring.get() + start, first);
  if (length > first) std::memcpy(target + first, ring.get(), length - first);
  skip(length);
  return length;
}

size_t MediaStream::readBytes(char* target, size_t length) {
  size_t got = 0;
  for (const uint32_t startedAtMs = net.nowMs(); got < length; fetch(5)) {
    got += read(reinterpret_cast<uint8_t*>(target) + got, length - got);
    if (got == length || isOver() || net.nowMs() - startedAtMs >= getTimeout()) break;
  }
  return got;
}

int MediaStream::read() {
  uint8_t byte = 0;
  return read(&byte, 1) == 1 ? byte : -1;
}

int MediaStream::peek() { return available() > 0 ? ring[start] : -1; }

int MediaStream::available() {
  fetch(0);
  return static_cast<int>(filled);
}

void MediaStream::skip(size_t length) {
  start = (start + length) % room;
  filled -= length;
  at += static_cast<uint32_t>(length);
}

bool MediaStream::seek(uint32_t position) {
  if (trouble == Status::NotConnected || position > address.size) return false;
  if (position >= at && position - at <= filled) {
    skip(position - at);
    return true;
  }
  at = position;
  startOver();
  if (trouble == Status::LinkLost) trouble = Status::Ok;  // Another chance.
  return true;
}

// ---- Fetching ----

void MediaStream::store(const char* data, size_t length) {
  const size_t end = (start + filled) % room, first = std::min(length, room - end);
  std::memcpy(ring.get() + end, data, first);
  std::memcpy(ring.get(), data + first, length - first);
  filled += length;
}

// Takes in what has arrived, as far as there is room. Waits only for the first of it.
void MediaStream::fetch(uint32_t waitMs) {
  while (trouble == Status::Ok && filled < room && at + filled < address.size) {
    const uint32_t now = net.nowMs();
    if (!isConnected) {
      if (now - lostAtMs > patienceMs) {
        if (filled == 0) trouble = Status::LinkLost;
        return;
      }
      if (now - askedAtMs < askAgainMs) {
        if (waitMs > 0) net.rest(waitMs);
        return;
      }
      askedAtMs = now;
      if (!ask()) return hangUp();
      heardAtMs = net.nowMs();
      continue;
    }
    const size_t end = (start + filled) % room;
    const int got = net.receive(ring.get() + end, end >= start ? room - end : start - end, waitMs);
    if (got == StreamLink::broken) {
      hangUp();
      continue;
    }
    if (got == 0) {
      if (now - heardAtMs > silenceMs) hangUp();
      return;
    }
    filled += static_cast<size_t>(got);
    heardAtMs = net.nowMs();
    hasHeard = true;
    waitMs = 0;
  }
}

// Requests the rest of the file, beginning behind what is there already.
bool MediaStream::ask() {
  const std::string place = std::to_string(at + filled);
  const std::string request = "GET " + address.target + " HTTP/1.1\r\nHost: " + address.host + "\r\nRange: bytes=" + place + "-\r\nConnection: close\r\n\r\n";
  if (!net.connect(address.host, address.port, connectWithinMs)) return false;
  isConnected = true;  // So that hangUp() ends it.
  if (!net.send(request.data(), request.size(), answerWithinMs)) return false;
  std::string head;
  size_t end = std::string::npos;
  for (const uint32_t sentAtMs = net.nowMs(); end == std::string::npos; end = head.find("\r\n\r\n")) {
    char piece[128];
    const int got = net.receive(piece, sizeof(piece), 100);
    if (got == StreamLink::broken || head.size() > longestHead || net.nowMs() - sentAtMs > answerWithinMs) return false;
    head.append(piece, static_cast<size_t>(got));
  }
  const int answer = head.compare(0, 7, "HTTP/1.") == 0 ? std::atoi(head.c_str() + 9) : 0;
  if (answer == 404) trouble = Status::NotFound;  // The server has closed the stream.
  if (answer != 206 || head.find("\r\nContent-Range: bytes " + place + "-") == std::string::npos) return false;
  const size_t left = head.size() - end - 4;
  if (left > room - filled) return false;
  store(head.data() + end + 4, left);
  hasHeard |= left > 0;
  return true;
}

}  // namespace cyborg

#include "Session.h"

#include <algorithm>
#include <utility>

#include "../core/Log.h"

namespace cyborg {

namespace {

constexpr size_t blocksForAnswers = 1;
constexpr uint32_t stuckAfterMs = 15'000;  // A gadget that takes nothing for so long is gone.
constexpr size_t largestFrame = 512;

}  // namespace

Session* Sessions::slotOf(uint16_t connection) {
  for (Session& session : slots) {
    if (session.connection == connection) return &session;
  }
  return nullptr;
}

bool Sessions::opened(uint16_t connection) {
  const std::lock_guard<std::mutex> lock(guard);
  Session* session = slotOf(BleRadio::noConnection);
  if (!session) return false;
  *session = Session();
  session->number = ++lastNumber;
  session->connection = connection;
  session->connectedAtMs = session->lastRequestMs = uptimeMs();
  loop.wake();
  return true;
}

void Sessions::closed(uint16_t connection) {
  const std::lock_guard<std::mutex> lock(guard);
  if (Session* session = slotOf(connection)) session->isClosing = true;
  loop.wake();
}

void Sessions::received(uint16_t connection, const uint8_t* frame, size_t length) {
  const std::lock_guard<std::mutex> lock(guard);
  Session* session = slotOf(connection);
  if (!session || session->isClosing) return;
  if (session->collector.isAtStart()) {
    // One more than the requests under way, because a cancellation must get through at all times.
    if (!session->incoming && session->answersOwed <= link::requestsInFlight) session->incoming = pool.take(blocksForAnswers);
    session->collector.provide(session->incoming.get(), session->incoming ? link::longestMessage : 0);
  }
  const auto result = session->collector.add(frame, length);
  if (result == link::FrameCollector::Result::NeedsMore) return;
  if (result == link::FrameCollector::Result::Broken) {
    // Frames do not get lost on a working link. Starting anew is the only safe thing.
    session->isClosing = true;
    loop.post([this, connection] { radio.disconnect(connection); });
    return;
  }
  if (session->collector.wasSkipped()) {
    if (session->collector.size() >= link::headerSize && session->turnedAway.size() < 8) session->turnedAway.push_back(link::readHeader(session->collector.start()));
  } else {
    const link::Header header = link::readHeader(session->incoming.get());
    const bool isCancellation = header.kind == link::Kind::Cancel;
    if (!isCancellation && session->answersOwed >= link::requestsInFlight) {
      if (session->turnedAway.size() < 8) session->turnedAway.push_back(header);
    } else {
      if (!isCancellation) ++session->answersOwed;
      session->inbox.push_back({std::move(session->incoming), session->collector.size()});
    }
  }
  session->collector.restart();
  loop.wake();
}

void Sessions::secured(uint16_t connection, const PeerAddress& peer, link::Access access) {
  const std::lock_guard<std::mutex> lock(guard);
  Session* session = slotOf(connection);
  if (!session) return;
  session->peer = peer;
  session->access = access;
}

Session* Sessions::find(uint32_t number) {
  for (Session& session : slots) {
    if (session.isOpen() && session.number == number) return &session;
  }
  return nullptr;
}

Session* Sessions::findConnection(uint16_t connection) { return connection == BleRadio::noConnection ? nullptr : slotOf(connection); }

int Sessions::count() const {
  return static_cast<int>(std::count_if(slots.begin(), slots.end(), [](const Session& session) { return session.isOpen(); }));
}

std::vector<uint32_t> Sessions::takeClosed() {
  const std::lock_guard<std::mutex> lock(guard);
  std::vector<uint32_t> numbers;
  for (Session& session : slots) {
    if (!session.isOpen() || !session.isClosing) continue;
    numbers.push_back(session.number);
    session = Session();
  }
  return numbers;
}

bool Sessions::takeRequest(Session& session, Message& into) {
  const std::lock_guard<std::mutex> lock(guard);
  if (session.inbox.empty()) return false;
  into = std::move(session.inbox.front());
  session.inbox.pop_front();
  return true;
}

std::vector<link::Header> Sessions::takeTurnedAway(Session& session) {
  const std::lock_guard<std::mutex> lock(guard);
  return std::exchange(session.turnedAway, {});
}

bool Sessions::dropRequest(Session& session, uint16_t id) {
  const std::lock_guard<std::mutex> lock(guard);
  const auto found = std::find_if(session.inbox.begin(), session.inbox.end(), [id](const Message& message) {
    return message.header().id == id && message.header().kind == link::Kind::Request;
  });
  if (found == session.inbox.end()) return false;
  session.inbox.erase(found);
  return true;
}

void Sessions::answered(Session& session) {
  const std::lock_guard<std::mutex> lock(guard);
  if (session.answersOwed > 0) --session.answersOwed;
}

void Sessions::queue(Session& session, Message message) { session.outbox.push_back(std::move(message)); }

bool Sessions::sendWaiting() {
  bool isWaiting = false;
  for (Session& session : slots) {
    if (!session.isOpen()) continue;
    uint8_t frame[largestFrame];
    const size_t longest = std::min(radio.longestFrame(session.connection), sizeof(frame));
    while (!session.outbox.empty() && longest > 1) {
      const Message& message = session.outbox.front();
      const size_t length = session.cutter.next(message.block.get(), message.length, session.sentOfFirst, frame, longest);
      if (!radio.send(session.connection, frame, length)) {
        session.cutter.undo(session.sentOfFirst, length);
        break;
      }
      session.stuckSinceUs = 0;
      if (session.sentOfFirst == message.length) {
        if (message.endsRequest) answered(session);
        session.outbox.pop_front();
        session.sentOfFirst = 0;
      }
    }
    if (session.outbox.empty()) continue;
    isWaiting = true;
    if (session.stuckSinceUs == 0) {
      session.stuckSinceUs = uptimeUs();
    } else if (uptimeUs() - session.stuckSinceUs > stuckAfterMs * 1000ULL) {
      logWarning("link", "gadget %u takes no data", static_cast<unsigned>(session.number));
      session.outbox.clear();
      session.sentOfFirst = 0;
      radio.disconnect(session.connection);
    }
  }
  return isWaiting;
}

bool Sessions::isBusy() const {
  const std::lock_guard<std::mutex> lock(guard);
  return std::any_of(slots.begin(), slots.end(), [](const Session& s) { return s.isOpen() && (s.answersOwed > 0 || !s.outbox.empty() || !s.collector.isAtStart()); });
}

}  // namespace cyborg

#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "../core/MainLoop.h"
#include "../core/Message.h"
#include "../hardware/BleRadio.h"

namespace cyborg {

// One connected gadget.
struct Session {
  uint32_t number = 0;  // Never used twice, unlike the connection.
  uint16_t connection = BleRadio::noConnection;
  link::Access access = link::Access::Visitor;
  PeerAddress peer;
  std::string gadgetName, gadgetKind;
  std::vector<uint8_t> listensTo;  // Services whose events it wants.
  uint32_t connectedAtMs = 0, lastRequestMs = 0;
  uint32_t requestCount = 0;
  LinkPace pace = LinkPace::Relaxed;

  // Under the guard of Sessions, because the Bluetooth task fills them.
  link::FrameCollector collector;
  MessagePool::Block incoming;
  std::deque<Message> inbox;
  std::vector<link::Header> turnedAway;
  int answersOwed = 0;  // Requests taken in whose last answer has not left yet.
  bool isClosing = false;

  // Only on the main loop.
  std::deque<Message> outbox;
  size_t sentOfFirst = 0;
  link::FrameCutter cutter;
  uint64_t stuckSinceUs = 0;

  bool isOpen() const { return connection != BleRadio::noConnection; }
};

// The connected gadgets and the messages on their way from and to them.
class Sessions {
 public:
  Sessions(MainLoop& loop, MessagePool& pool, BleRadio& radio) : loop(loop), pool(pool), radio(radio) {}

  // From the Bluetooth task.
  bool opened(uint16_t connection);
  void closed(uint16_t connection);
  void received(uint16_t connection, const uint8_t* frame, size_t length);
  // At once, so that a request that follows on the heels of the encryption finds the right level.
  void secured(uint16_t connection, const PeerAddress& peer, link::Access access);

  // From the main loop.
  Session* find(uint32_t number);
  Session* findConnection(uint16_t connection);
  std::array<Session, BleRadio::mostConnections>& all() { return slots; }
  int count() const;
  std::vector<uint32_t> takeClosed();                 // Numbers of sessions that have ended since.
  bool takeRequest(Session& session, Message& into);  // The oldest one waiting.
  std::vector<link::Header> takeTurnedAway(Session& session);
  bool dropRequest(Session& session, uint16_t id);    // One that waits. False if there is none.
  void answered(Session& session);
  void queue(Session& session, Message message);
  bool sendWaiting();  // As much as the radio takes. True while something is left.
  bool isBusy() const;

 private:
  Session* slotOf(uint16_t connection);

  MainLoop& loop;
  MessagePool& pool;
  BleRadio& radio;
  mutable std::mutex guard;
  std::array<Session, BleRadio::mostConnections> slots;
  uint32_t lastNumber = 0;
};

}  // namespace cyborg

#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string_view>

#include "../core/Message.h"
#include "Session.h"

namespace cyborg {

// Names a request that is answered later.
struct Ticket {
  uint32_t session = 0;
  uint16_t id = 0;
  uint8_t service = 0, operation = 0;
  bool operator==(const Ticket&) const = default;
};

// A request while a service deals with it. Whatever the service writes to out goes back with the status Ok, unless it
// calls fail() or later().
class Call {
 public:
  Call(Session& session, const link::Header& header, const uint8_t* payload, uint8_t* answer)
      : session(session), in(payload, header.length), out(answer, link::longestPayload), ticket{session.number, header.id, header.service, header.operation} {}

  Session& session;
  link::ByteReader in;
  link::ByteWriter out;

  // To be asked after all fields have been read and before anything is done.
  bool isComplete() {
    if (!in.ok()) fail(link::Status::InvalidRequest, "Fields are missing");
    return in.ok();
  }
  void fail(link::Status why, std::string_view detail = {}) {
    status = why;
    out.rewind(0);
    out.text(detail.empty() ? link::textOf(why) : detail);
  }
  // Fails for anything but Ok.
  bool succeeds(link::Status result) {
    if (result != link::Status::Ok) fail(result);
    return result == link::Status::Ok;
  }
  Ticket later() {
    isPostponed = true;
    return ticket;
  }

  link::Status result() const { return status; }
  bool isAnsweredLater() const { return isPostponed; }

 private:
  Ticket ticket;
  link::Status status = link::Status::Ok;
  bool isPostponed = false;
};

class Service;

struct Operation {
  uint8_t id;
  const char* name;
  link::Access access;  // The least that a gadget needs.
  void (*run)(Service&, Call&);
};

// One subject that gadgets can ask the server about. docs/ADDING_A_SERVICE.md shows how to write one.
class Service {
 public:
  Service(uint8_t id, uint8_t version, const char* name, const char* capabilities) : id(id), version(version), name(name), capabilities(capabilities) {}
  Service(link::ServiceId id, uint8_t version, const char* name, const char* capabilities) : Service(static_cast<uint8_t>(id), version, name, capabilities) {}
  virtual ~Service() = default;

  const uint8_t id;
  const uint8_t version;
  const char* const name;
  const char* const capabilities;  // Words for people and gadgets, separated by blanks.

  virtual std::span<const Operation> operations() const = 0;
  virtual void gadgetLeft(uint32_t /*session*/) {}
  // Something is going on that sleep would destroy.
  virtual bool isAtWork() const { return false; }

 protected:
  // Turns a member function into an entry of the table of operations.
  template <auto Method>
  static void calls(Service& service, Call& call) {
    invoke(service, call, Method);
  }

 private:
  template <typename Actual>
  static void invoke(Service& service, Call& call, void (Actual::*method)(Call&)) {
    (static_cast<Actual&>(service).*method)(call);
  }
};

}  // namespace cyborg

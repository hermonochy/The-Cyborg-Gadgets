#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "Job.h"
#include "Service.h"

namespace cyborg {

// Takes requests, finds the service they are for, and sees that each gets exactly one final answer.
class Desk {
 public:
  using Fill = std::function<void(link::ByteWriter&)>;

  Desk(Sessions& sessions, MessagePool& pool) : sessions(sessions), pool(pool) {}

  void add(Service& service) { services.push_back(&service); }
  const std::vector<Service*>& all() const { return services; }
  Service* find(uint8_t id) const;

  // One request of each gadget and one slice of a job. True when there is more to do.
  bool work();
  JobList jobs;

  // For requests that are answered later.
  void answer(const Ticket& ticket, link::Status status, const Fill& fill = nullptr);
  void fail(const Ticket& ticket, link::Status status, std::string_view detail = {});
  void progress(const Ticket& ticket, uint64_t done, uint64_t total);

  // Told to every gadget that asked for the events of this service.
  void announce(uint8_t service, uint8_t event, const Fill& fill);
  void announce(link::ServiceId service, uint8_t event, const Fill& fill) { announce(static_cast<uint8_t>(service), event, fill); }

  bool isAtWork() const;
  void sessionEnded(uint32_t session);

 private:
  bool serve(Session& session);
  void handle(Session& session, const Message& request);
  void cancel(Session& session, uint16_t id);
  void refuse(Session& session, const link::Header& request, link::Status status);
  void send(Session& session, MessagePool::Block block, link::Header header, link::Kind kind, link::Status status, size_t length);

  Sessions& sessions;
  MessagePool& pool;
  std::vector<Service*> services;
};

}  // namespace cyborg

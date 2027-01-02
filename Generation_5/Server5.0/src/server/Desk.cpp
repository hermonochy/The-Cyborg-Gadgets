#include "Desk.h"

#include <algorithm>
#include <new>
#include <utility>

#include "../core/Log.h"

namespace cyborg {

Service* Desk::find(uint8_t id) const {
  const auto found = std::find_if(services.begin(), services.end(), [id](const Service* service) { return service->id == id; });
  return found == services.end() ? nullptr : *found;
}

void Desk::send(Session& session, MessagePool::Block block, link::Header header, link::Kind kind, link::Status status, size_t length) {
  header.version = link::protocolVersion;
  header.kind = kind;
  header.status = status;
  header.length = static_cast<uint16_t>(length);
  const size_t whole = link::sealMessage(block.get(), header);
  sessions.queue(session, {std::move(block), whole, kind == link::Kind::Response && status != link::Status::Progress});
}

void Desk::refuse(Session& session, const link::Header& request, link::Status status) {
  MessagePool::Block block = pool.take();
  if (!block) return;
  link::ByteWriter out(block.get() + link::headerSize, link::longestPayload);
  out.text(link::textOf(status));
  send(session, std::move(block), request, link::Kind::Response, status, out.size());
}

bool Desk::work() {
  bool hasMore = false;
  for (Session& session : sessions.all()) {
    if (session.isOpen() && !session.isClosing) hasMore |= serve(session);
  }
  if (!jobs.isEmpty() && pool.available() > 0) {
    jobs.step();
    hasMore = true;
  }
  return hasMore;
}

bool Desk::serve(Session& session) {
  // A gadget that does not take its answers gets no new ones, and keeps nobody else from theirs.
  if (session.outbox.size() > 1 || pool.available() == 0) return false;
  for (const link::Header& header : sessions.takeTurnedAway(session)) {
    // Not counted among the requests under way, so the answer must not be either.
    MessagePool::Block block = pool.take();
    if (!block) break;
    link::Header answer = header;
    answer.kind = link::Kind::Response;
    answer.status = link::Status::Busy;
    answer.length = 0;
    const size_t whole = link::sealMessage(block.get(), answer);
    sessions.queue(session, {std::move(block), whole});
  }
  Message request;
  if (!sessions.takeRequest(session, request)) return false;
  session.lastRequestMs = uptimeMs();
  ++session.requestCount;
  handle(session, request);
  return true;
}

void Desk::handle(Session& session, const Message& request) {
  const link::Header header = request.header();
  if (!link::isIntact(request.block.get(), request.length)) return refuse(session, header, link::Status::DamagedMessage);
  if (header.version < link::oldestProtocolVersion || header.version > link::protocolVersion) return refuse(session, header, link::Status::UnsupportedVersion);
  if (header.kind == link::Kind::Cancel) return cancel(session, header.id);
  if (header.kind != link::Kind::Request) return refuse(session, header, link::Status::InvalidRequest);
  Service* service = find(header.service);
  if (!service) return refuse(session, header, link::Status::UnknownService);
  const auto known = service->operations();
  const auto operation = std::find_if(known.begin(), known.end(), [&](const Operation& item) { return item.id == header.operation; });
  if (operation == known.end()) return refuse(session, header, link::Status::UnsupportedOperation);
  if (operation->access > session.access) return refuse(session, header, session.access == link::Access::Visitor ? link::Status::NotPaired : link::Status::PermissionDenied);

  MessagePool::Block block = pool.take();
  if (!block) return refuse(session, header, link::Status::Busy);
  Call call(session, header, request.payload(), block.get() + link::headerSize);
  const uint32_t number = session.number;
  try {
    operation->run(*service, call);
  } catch (const std::bad_alloc&) {
    logError("server", "out of memory in %s %s", service->name, operation->name);
    call.fail(link::Status::Busy, "Out of memory");
  } catch (const std::exception& problem) {
    logError("server", "%s %s: %s", service->name, operation->name, problem.what());
    call.fail(link::Status::InternalError);
  }
  if (session.number != number || call.isAnsweredLater()) return;
  if (!call.out.ok()) call.fail(link::Status::TooLarge);
  if (call.result() != link::Status::Ok) logDetail("server", "%s %s: %s", service->name, operation->name, link::textOf(call.result()));
  send(session, std::move(block), header, link::Kind::Response, call.result(), call.out.size());
}

void Desk::cancel(Session& session, uint16_t id) {
  link::Header header;
  header.id = id;
  if (sessions.dropRequest(session, id)) return refuse(session, header, link::Status::Cancelled);
  if (jobs.stop({session.number, id, 0, 0})) return refuse(session, header, link::Status::Cancelled);
}

void Desk::answer(const Ticket& ticket, link::Status status, const Fill& fill) {
  Session* session = sessions.find(ticket.session);
  if (!session) return;
  MessagePool::Block block = pool.take();
  if (!block) {
    logError("server", "no room for an answer");
    return sessions.answered(*session);
  }
  link::ByteWriter out(block.get() + link::headerSize, link::longestPayload);
  if (fill) fill(out);
  link::Header header;
  header.id = ticket.id;
  header.service = ticket.service;
  header.operation = ticket.operation;
  send(*session, std::move(block), header, link::Kind::Response, status, out.size());
}

void Desk::fail(const Ticket& ticket, link::Status status, std::string_view detail) {
  answer(ticket, status, [&](link::ByteWriter& out) { out.text(detail.empty() ? link::textOf(status) : detail); });
}

void Desk::progress(const Ticket& ticket, uint64_t done, uint64_t total) {
  Session* session = sessions.find(ticket.session);
  if (!session || !session->outbox.empty() || pool.available() < 2) return;  // The next one will do.
  answer(ticket, link::Status::Progress, [&](link::ByteWriter& out) { out.u64(done).u64(total); });
}

void Desk::announce(uint8_t service, uint8_t event, const Fill& fill) {
  for (Session& session : sessions.all()) {
    const bool isWanted = std::find(session.listensTo.begin(), session.listensTo.end(), service) != session.listensTo.end();
    if (!session.isOpen() || !isWanted || pool.available() < 3) continue;
    MessagePool::Block block = pool.take();
    link::ByteWriter out(block.get() + link::headerSize, link::longestPayload);
    if (fill) fill(out);
    link::Header header;
    header.service = service;
    header.operation = event;
    send(session, std::move(block), header, link::Kind::Event, link::Status::Ok, out.size());
  }
}

bool Desk::isAtWork() const {
  return !jobs.isEmpty() || sessions.isBusy() || std::any_of(services.begin(), services.end(), [](const Service* service) { return service->isAtWork(); });
}

void Desk::sessionEnded(uint32_t session) {
  jobs.stopAllOf(session);
  for (Service* service : services) service->gadgetLeft(session);
}

}  // namespace cyborg

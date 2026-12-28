#include "EventBus.h"

#include <algorithm>
#include <utility>

namespace cyborg {

EventBus::Subscription& EventBus::Subscription::operator=(Subscription&& other) noexcept {
  if (this != &other) {
    reset();
    bus = std::exchange(other.bus, nullptr);
    id = std::exchange(other.id, 0);
  }
  return *this;
}

void EventBus::Subscription::reset() {
  if (bus) bus->unsubscribe(id);
  bus = nullptr;
}

EventBus::Subscription EventBus::subscribe(Handler handler) {
  entries.push_back({++lastId, std::move(handler)});
  return Subscription(this, lastId);
}

void EventBus::post(Event event) {
  loop.post([this, event] { dispatch(event); });
}

void EventBus::dispatch(const Event& event) {
  ++dispatchDepth;
  // Indexed because a handler may subscribe, and copied because a handler may unsubscribe itself.
  for (size_t index = 0; index < entries.size(); ++index) {
    const Handler handler = entries[index].handler;
    if (handler) handler(event);
  }
  if (--dispatchDepth == 0) {
    entries.erase(std::remove_if(entries.begin(), entries.end(), [](const Entry& entry) { return !entry.handler; }), entries.end());
  }
}

void EventBus::unsubscribe(uint32_t id) {
  const auto found = std::find_if(entries.begin(), entries.end(), [id](const Entry& entry) { return entry.id == id; });
  if (found == entries.end()) return;
  if (dispatchDepth > 0) {
    found->handler = nullptr;
  } else {
    entries.erase(found);
  }
}

}  // namespace cyborg

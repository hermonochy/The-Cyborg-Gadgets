#include "TcpLink.h"

#include <esp_timer.h>
#include <fcntl.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>

#include <cerrno>

namespace cyborg {

uint32_t TcpLink::nowMs() const { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void TcpLink::rest(uint32_t ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }

bool TcpLink::waitFor(bool isForSending, uint32_t longestMs) const {
  fd_set set;
  FD_ZERO(&set);
  FD_SET(handle, &set);
  timeval limit{static_cast<time_t>(longestMs / 1000), static_cast<suseconds_t>(longestMs % 1000 * 1000)};
  return lwip_select(handle + 1, isForSending ? nullptr : &set, isForSending ? &set : nullptr, nullptr, &limit) > 0;
}

bool TcpLink::connect(const std::string& host, uint16_t port, uint32_t withinMs) {
  close();
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  if (lwip_inet_pton(AF_INET, host.c_str(), &address.sin_addr) != 1) return false;
  handle = lwip_socket(AF_INET, SOCK_STREAM, 0);
  if (handle < 0) return false;
  int error = -1;
  socklen_t length = sizeof(error);
  const bool isStarted = lwip_fcntl(handle, F_SETFL, O_NONBLOCK) == 0 && (lwip_connect(handle, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0 || errno == EINPROGRESS);
  if (isStarted && waitFor(true, withinMs) && lwip_getsockopt(handle, SOL_SOCKET, SO_ERROR, &error, &length) == 0 && error == 0) return true;
  close();
  return false;
}

bool TcpLink::send(const void* data, size_t length, uint32_t withinMs) {
  const auto* next = static_cast<const uint8_t*>(data);
  for (const uint32_t startedAtMs = nowMs(); length > 0;) {
    const ssize_t taken = handle < 0 ? -1 : lwip_send(handle, next, length, MSG_DONTWAIT);
    if (taken < 0 && (handle < 0 || (errno != EAGAIN && errno != EWOULDBLOCK))) return false;
    if (taken > 0) {
      next += taken;
      length -= static_cast<size_t>(taken);
    } else if (nowMs() - startedAtMs > withinMs || !waitFor(true, withinMs)) {
      return false;
    }
  }
  return true;
}

int TcpLink::receive(void* target, size_t room, uint32_t waitMs) {
  if (handle < 0) return broken;
  if (waitMs > 0 && !waitFor(false, waitMs)) return 0;
  const ssize_t got = lwip_recv(handle, target, room, MSG_DONTWAIT);
  if (got > 0) return static_cast<int>(got);
  return got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) ? 0 : broken;
}

void TcpLink::close() {
  if (handle >= 0) lwip_close(handle);
  handle = -1;
}

}  // namespace cyborg

#include "NetSocket.h"

#include <fcntl.h>
#include <lwip/sockets.h>

#include <cerrno>
#include <new>

namespace cyborg {

namespace {

bool isPassing(int error) { return error == EAGAIN || error == EWOULDBLOCK || error == ENOBUFS || error == ENOMEM || error == EINPROGRESS; }

}  // namespace

NetSocket::~NetSocket() { lwip_close(handle); }

int NetSocket::receive(void* target, size_t room) {
  const ssize_t got = lwip_recv(handle, target, room, MSG_DONTWAIT);
  if (got > 0) return static_cast<int>(got);
  return got < 0 && isPassing(errno) ? 0 : broken;
}

int NetSocket::send(const void* data, size_t length) {
  const ssize_t taken = lwip_send(handle, data, length, MSG_DONTWAIT);
  if (taken >= 0) return static_cast<int>(taken);
  return isPassing(errno) ? 0 : broken;
}

bool NetListener::open(uint16_t port) {
  close();
  handle = lwip_socket(AF_INET, SOCK_STREAM, 0);
  if (handle < 0) return false;
  const int yes = 1;
  lwip_setsockopt(handle, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_ANY);
  constexpr int mostWaiting = 2;
  if (lwip_bind(handle, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0 && lwip_listen(handle, mostWaiting) == 0 &&
      lwip_fcntl(handle, F_SETFL, O_NONBLOCK) == 0) {
    return true;
  }
  close();
  return false;
}

void NetListener::close() {
  if (handle >= 0) lwip_close(handle);
  handle = -1;
}

std::unique_ptr<NetSocket> NetListener::accept() {
  const int connection = handle < 0 ? -1 : lwip_accept(handle, nullptr, nullptr);
  if (connection < 0) return nullptr;
  auto socket = std::unique_ptr<NetSocket>(new (std::nothrow) NetSocket(connection));
  if (!socket) lwip_close(connection);
  return socket;
}

}  // namespace cyborg

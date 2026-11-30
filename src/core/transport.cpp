#include <mutex>
#include <memory>
#include "core/transport.h"

#include <atomic>

#include <libssh2.h>

#include "core/ssh.h"

namespace fsc {
namespace {

Transport* from_handle(intptr_t handle) { return reinterpret_cast<Transport*>(handle); }

}  // namespace

int SocketTransport::read(char* buffer, int length) {
  const int got = socket_.recv_some(buffer, length);
  if (got >= 0) return got;
  const int error = WSAGetLastError();
  if (error == WSAEWOULDBLOCK || error == WSAEINPROGRESS) return -2;
  return -1;
}

int SocketTransport::write(const char* buffer, int length) {
  return socket_.send_all(buffer, length);
}

bool SocketTransport::wait_readable(int timeout_ms) {
  fd_set set;
  FD_ZERO(&set);
  FD_SET(socket_.handle(), &set);
  timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
  return select(0, &set, nullptr, nullptr, &tv) > 0;
}

void SocketTransport::close() { socket_.close(); }

bool SocketTransport::peer_closed() const {
  if (!socket_.valid()) return true;
  char byte = 0;
  const int result = recv(socket_.handle(), &byte, 1, MSG_PEEK);
  if (result == 0) return true;
  if (result > 0) return false;
  const int error = WSAGetLastError();
  return error != WSAEWOULDBLOCK && error != WSAEINPROGRESS;
}

ChannelTransport::ChannelTransport(std::shared_ptr<class SshSession> session,
                                   struct _LIBSSH2_CHANNEL* channel)
    : session_(std::move(session)), channel_(channel), handle_(next_handle()) {}

ChannelTransport::~ChannelTransport() { close(); }

intptr_t ChannelTransport::next_handle() {
  // Handles only need to be unique and non-zero: they are cast back to
  // Transport* by the callbacks.
  static std::atomic<intptr_t> counter{0x40000000};
  return counter.fetch_add(1);
}

void ChannelTransport::close() {
  if (!channel_) return;
  // The channel belongs to the parent session; only free it while that session
  // is still alive.
  if (session_ && session_->raw_session()) {
    std::lock_guard<std::mutex> lock(session_->io_mutex());
    libssh2_channel_close(channel_);
    libssh2_channel_free(channel_);
  }
  channel_ = nullptr;
}

int ChannelTransport::read(char* buffer, int length) {
  if (!channel_) return -1;
  for (;;) {
    const ssize_t got = libssh2_channel_read(channel_, buffer, static_cast<size_t>(length));
    if (got > 0) return static_cast<int>(got);
    if (got == 0) return 0;  // EOF
    if (got != LIBSSH2_ERROR_EAGAIN) return -1;
    if (!wait_readable(100)) return -2;  // retryable: still no data
  }
}

int ChannelTransport::write(const char* buffer, int length) {
  if (!channel_) return -1;
  int written = 0;
  while (written < length) {
    const ssize_t sent =
        libssh2_channel_write(channel_, buffer + written, static_cast<size_t>(length - written));
    if (sent > 0) {
      written += static_cast<int>(sent);
      continue;
    }
    if (sent != LIBSSH2_ERROR_EAGAIN) return -1;
    wait_writable(100);
  }
  return written;
}

bool ChannelTransport::wait_readable(int timeout_ms) {
  if (!channel_ || !session_ || !session_->raw_session()) return false;
  struct timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
  fd_set read_set;
  fd_set write_set;
  FD_ZERO(&read_set);
  FD_ZERO(&write_set);
  FD_SET(static_cast<SOCKET>(session_->socket_handle()), &read_set);
  if (libssh2_session_block_directions(session_->raw_session()) & LIBSSH2_SESSION_BLOCK_INBOUND) {
    FD_SET(static_cast<SOCKET>(session_->socket_handle()), &write_set);
  }
  const int ready = select(0, &read_set, &write_set, nullptr, &tv);
  return ready > 0;
}

ssize_t transport_send_callback(intptr_t socket, const void* buffer, size_t length, int flags,
                                void** abstract) {
  Transport* transport = from_handle(socket);
  if (!transport) return -1;
  const int sent = transport->write(static_cast<const char*>(buffer), static_cast<int>(length));
  return sent < 0 ? -1 : sent;
}

ssize_t transport_recv_callback(intptr_t socket, void* buffer, size_t length, int flags,
                                void** abstract) {
  Transport* transport = from_handle(socket);
  if (!transport) return -1;
  const int got = transport->read(static_cast<char*>(buffer), static_cast<int>(length));
  if (got == -2) return LIBSSH2_ERROR_EAGAIN;
  return got;
}

}  // namespace fsc

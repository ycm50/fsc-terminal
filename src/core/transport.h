// Byte pipe used by libssh2.
//
// A direct connection uses a plain Socket; going through jump hosts uses a
// channel (direct-tcpip) opened on the previous session, which turns the SSH
// stream into a byte pipe we can hand to libssh2 as if it were a socket, via
// its SEND/RECV callbacks.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "core/win.h"
#include "core/socket.h"

struct _LIBSSH2_SESSION;
struct _LIBSSH2_CHANNEL;

namespace fsc {

class Transport {
 public:
  virtual ~Transport() = default;

  // Reads up to \`length\` bytes. Returns >0, 0 on orderly close, <0 on error.
  virtual int read(char* buffer, int length) = 0;
  // Writes all bytes; returns bytes written or -1.
  virtual int write(const char* buffer, int length) = 0;
  // True when data (or EOF) is available within \`timeout_ms\`.
  virtual bool wait_readable(int timeout_ms) = 0;
  virtual void close() = 0;
  // True only when the underlying peer has sent TCP EOF/RST.
  virtual bool peer_closed() const { return false; }
  virtual bool set_nonblocking(bool enabled) { (void)enabled; return true; }
  // Waits until the pipe accepts more bytes (channels are always writable).
  virtual bool wait_writable(int timeout_ms) { return true; }
  // Opaque handle handed to libssh2 (SOCKET or a synthetic id).
  virtual intptr_t handle() const = 0;
  virtual bool is_socket() const { return false; }
};

// Direct TCP (optionally through a SOCKS/HTTP proxy).
class SocketTransport : public Transport {
 public:
  explicit SocketTransport(Socket socket) : socket_(std::move(socket)) {}
  int read(char* buffer, int length) override;
  int write(const char* buffer, int length) override;
  bool wait_readable(int timeout_ms) override;
  void close() override;
  bool peer_closed() const override;
  bool set_nonblocking(bool enabled) override { return socket_.set_nonblocking(enabled); }
  intptr_t handle() const override { return static_cast<intptr_t>(socket_.handle()); }
  bool is_socket() const override { return true; }

 private:
  Socket socket_;
};

// SSH channel used as a pipe (jump host / ProxyJump).
class ChannelTransport : public Transport {
 public:
  ChannelTransport(std::shared_ptr<class SshSession> session, struct _LIBSSH2_CHANNEL* channel);
  ~ChannelTransport() override;
  static intptr_t next_handle();  // synthetic, never a real socket value

  int read(char* buffer, int length) override;
  int write(const char* buffer, int length) override;
  bool wait_readable(int timeout_ms) override;
  void close() override;
  intptr_t handle() const override { return handle_; }

 private:
  std::shared_ptr<class SshSession> session_;
  struct _LIBSSH2_CHANNEL* channel_ = nullptr;
  intptr_t handle_ = 0;
};

// libssh2 SEND/RECV callbacks: the socket argument is the Transport*.
ssize_t transport_send_callback(intptr_t socket, const void* buffer, size_t length, int flags,
                                void** abstract);
ssize_t transport_recv_callback(intptr_t socket, void* buffer, size_t length, int flags,
                                void** abstract);

}  // namespace fsc

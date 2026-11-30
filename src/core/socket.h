// Blocking TCP socket with optional SOCKS/HTTP-CONNECT proxy support.
//
// The SSH layer needs complete control over when bytes are read and written,
// so libssh2 is driven in blocking mode over these sockets.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "core/win.h"

namespace fsc {

class Socket {
 public:
  Socket() = default;
  ~Socket();
  Socket(const Socket&) = delete;
  Socket& operator=(const Socket&) = delete;
  Socket(Socket&& other) noexcept;
  Socket& operator=(Socket&& other) noexcept;

  static bool startup(std::string* error = nullptr);

  // Connects to host:port, optionally through an HTTP CONNECT or SOCKS proxy.
  bool connect_to(const std::string& host, int port, int timeout_ms,
                  const std::string& proxy_type, const std::string& proxy_host, int proxy_port,
                  const std::string& proxy_user, const std::string& proxy_password,
                  bool remote_dns, std::string* error,
                  const std::shared_ptr<std::atomic<bool>>& cancelled = {},
                  const std::shared_ptr<std::atomic<SOCKET>>& active_socket = {});

  bool valid() const { return sock_ != INVALID_SOCKET; }
  SOCKET handle() const { return sock_; }
  void close();

  bool set_timeout(int timeout_ms);
  bool set_nonblocking(bool enabled);

  // Raw IO helpers (return bytes transferred, or -1 on error).
  int recv_some(char* buffer, int length);
  int send_all(const char* buffer, int length);

  std::string peer() const { return peer_; }

 private:
  bool handshake_http(const std::string& host, int port, const std::string& user,
                      const std::string& password, std::string* error);
  bool handshake_socks5(const std::string& host, int port, const std::string& user,
                        const std::string& password, bool remote_dns, std::string* error);
  bool handshake_socks4(const std::string& host, int port, bool remote_dns, std::string* error);

  SOCKET sock_ = INVALID_SOCKET;
  std::string peer_;
};

}  // namespace fsc

#include <cstdio>
#include <string>
#include "core/socket.h"

#include <cstdlib>
#include <cstring>
#include <vector>

#include "crypto/base64.h"

namespace fsc {
namespace {

// Winsock errors the user actually hits, spelled out instead of a bare code.
const char* describe_wsa(int code) {
  switch (code) {
    case WSAECONNREFUSED: return "目标端口没有服务在监听（连接被拒绝）";
    case WSAETIMEDOUT: return "连接超时（网络不通或防火墙拦截）";
    case WSAEHOSTUNREACH: return "主机不可达";
    case WSAENETUNREACH: return "网络不可达";
    case WSAENETDOWN: return "本机网络不可用";
    case WSAEADDRNOTAVAIL: return "地址不可用";
    case WSAHOST_NOT_FOUND: return "域名解析失败";
    case WSAECONNRESET: return "连接被对端重置";
    case WSAEACCES: return "权限不足（防火墙/安全软件拦截）";
    default: return nullptr;
  }
}

std::string wsa_message(const char* prefix, int code) {
  const char* text = describe_wsa(code);
  char buffer[256];
  if (text) {
    std::snprintf(buffer, sizeof(buffer), "%s：%s (错误码 %d)", prefix, text, code);
  } else {
    std::snprintf(buffer, sizeof(buffer), "%s（错误码 %d）", prefix, code);
  }
  return buffer;
}

std::string crypto_base64(const std::string& text) {
  return crypto::base64_encode(reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

bool resolve_ipv4(const std::string& host, sockaddr_in& out) {
  out = sockaddr_in{};
  out.sin_family = AF_INET;
  if (inet_pton(AF_INET, host.c_str(), &out.sin_addr) == 1) return true;
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* result = nullptr;
  if (getaddrinfo(host.c_str(), nullptr, &hints, &result) != 0 || !result) return false;
  out.sin_addr = reinterpret_cast<sockaddr_in*>(result->ai_addr)->sin_addr;
  freeaddrinfo(result);
  return true;
}

bool send_exact(SOCKET sock, const void* data, int length) {
  const char* cursor = static_cast<const char*>(data);
  int remaining = length;
  while (remaining > 0) {
    const int sent = ::send(sock, cursor, remaining, 0);
    if (sent <= 0) return false;
    cursor += sent;
    remaining -= sent;
  }
  return true;
}

bool recv_exact(SOCKET sock, void* data, int length) {
  char* cursor = static_cast<char*>(data);
  int remaining = length;
  while (remaining > 0) {
    const int got = ::recv(sock, cursor, remaining, 0);
    if (got <= 0) return false;
    cursor += got;
    remaining -= got;
  }
  return true;
}

}  // namespace

Socket::~Socket() { close(); }

Socket::Socket(Socket&& other) noexcept : sock_(other.sock_), peer_(std::move(other.peer_)) {
  other.sock_ = INVALID_SOCKET;
}

Socket& Socket::operator=(Socket&& other) noexcept {
  if (this != &other) {
    close();
    sock_ = other.sock_;
    peer_ = std::move(other.peer_);
    other.sock_ = INVALID_SOCKET;
  }
  return *this;
}

bool Socket::startup(std::string* error) {
  WSADATA data;
  if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
    if (error) *error = "WSAStartup failed";
    return false;
  }
  return true;
}

void Socket::close() {
  if (sock_ != INVALID_SOCKET) {
    closesocket(sock_);
    sock_ = INVALID_SOCKET;
  }
}

bool Socket::set_timeout(int timeout_ms) {
  if (sock_ == INVALID_SOCKET) return false;
  DWORD value = static_cast<DWORD>(timeout_ms);
  setsockopt(sock_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&value), sizeof(value));
  setsockopt(sock_, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&value), sizeof(value));
  return true;
}

bool Socket::set_nonblocking(bool enabled) {
  if (sock_ == INVALID_SOCKET) return false;
  u_long value = enabled ? 1 : 0;
  return ioctlsocket(sock_, FIONBIO, &value) == 0;
}

bool Socket::connect_to(const std::string& host, int port, int timeout_ms,
                        const std::string& proxy_type, const std::string& proxy_host,
                        int proxy_port, const std::string& proxy_user,
                        const std::string& proxy_password, bool remote_dns,
                        std::string* error,
                        const std::shared_ptr<std::atomic<bool>>& cancelled,
                        const std::shared_ptr<std::atomic<SOCKET>>& active_socket) {
  close();
  if (cancelled && cancelled->load()) {
    if (error) *error = "连接已取消";
    return false;
  }

  const bool via_proxy = !proxy_type.empty() && proxy_type != "none" && !proxy_host.empty();
  const std::string connect_host = via_proxy ? proxy_host : host;
  const int connect_port = via_proxy ? proxy_port : port;

  sockaddr_in address;
  if (!resolve_ipv4(connect_host, address)) {
    if (error) *error = "无法解析主机名 " + connect_host;
    return false;
  }
  address.sin_port = htons(static_cast<unsigned short>(connect_port));

  sock_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (active_socket) active_socket->store(sock_);
  if (cancelled && cancelled->load()) {
    close();
    if (active_socket) active_socket->store(INVALID_SOCKET);
    if (error) *error = "连接已取消";
    return false;
  }
  if (sock_ == INVALID_SOCKET) {
    if (active_socket) active_socket->store(INVALID_SOCKET);
    if (error) *error = "socket() failed";
    return false;
  }
  u_long nonblocking = 1;
  ioctlsocket(sock_, FIONBIO, &nonblocking);

  const int rc = ::connect(sock_, reinterpret_cast<sockaddr*>(&address), sizeof(address));
  if (rc != 0) {
    const int code = WSAGetLastError();
    if (code != WSAEWOULDBLOCK && code != WSAEINPROGRESS) {
      if (error) {
        *error = wsa_message(via_proxy ? "无法连接代理" : "无法连接主机", code);
      }
      close();
      if (active_socket) active_socket->store(INVALID_SOCKET);
      return false;
    }
    int ready = 0;
    const ULONGLONG deadline = GetTickCount64() + static_cast<ULONGLONG>(timeout_ms);
    do {
      if (cancelled && cancelled->load()) {
        if (error) *error = "连接已取消";
        close();
        if (active_socket) active_socket->store(INVALID_SOCKET);
        return false;
      }
      fd_set write_set;
      fd_set error_set;
      FD_ZERO(&write_set);
      FD_ZERO(&error_set);
      FD_SET(sock_, &write_set);
      FD_SET(sock_, &error_set);
      const ULONGLONG remaining = deadline > GetTickCount64() ? deadline - GetTickCount64() : 0;
      timeval slice{static_cast<long>(std::min<ULONGLONG>(remaining, 100) / 1000),
                    static_cast<long>((std::min<ULONGLONG>(remaining, 100) % 1000) * 1000)};
      ready = select(0, nullptr, &write_set, &error_set, &slice);
      if (ready != 0) break;
    } while (GetTickCount64() < deadline);
    if (ready <= 0) {
      if (error) {
        *error = ready == 0 ? std::string("连接超时（15 秒内没有响应）")
                            : wsa_message("等待连接时出错", WSAGetLastError());
      }
      close();
      if (active_socket) active_socket->store(INVALID_SOCKET);
      return false;
    }
    int so_error = 0;
    int length = sizeof(so_error);
    getsockopt(sock_, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_error), &length);
    if (so_error != 0) {
      if (error) {
        char prefix[96];
        std::snprintf(prefix, sizeof(prefix), "无法连接 %s:%d", connect_host.c_str(), connect_port);
        *error = wsa_message(prefix, so_error);
      }
      close();
      if (active_socket) active_socket->store(INVALID_SOCKET);
      return false;
    }
  }

  nonblocking = 0;
  ioctlsocket(sock_, FIONBIO, &nonblocking);
  set_timeout(timeout_ms);
  peer_ = connect_host + ":" + std::to_string(connect_port);

  if (!via_proxy) return true;

  bool ok = false;
  if (proxy_type == "http") {
    ok = handshake_http(host, port, proxy_user, proxy_password, error);
  } else if (proxy_type == "socks4") {
    ok = handshake_socks4(host, port, remote_dns, error);
  } else {
    ok = handshake_socks5(host, port, proxy_user, proxy_password, remote_dns, error);
  }
  return ok;
}

bool Socket::handshake_http(const std::string& host, int port, const std::string& user,
                            const std::string& password, std::string* error) {
  std::string request = "CONNECT " + host + ":" + std::to_string(port) + " HTTP/1.1\r\nHost: " + host +
                        ":" + std::to_string(port) + "\r\n";
  if (!user.empty()) {
    const std::string credentials = user + ":" + password;
    request += "Proxy-Authorization: Basic " + crypto_base64(credentials) + "\r\n";
  }
  request += "Proxy-Connection: Keep-Alive\r\n\r\n";
  if (!send_exact(sock_, request.data(), static_cast<int>(request.size()))) {
    if (error) *error = "proxy write failed";
    return false;
  }
  std::string response;
  char chunk = 0;
  while (response.find("\r\n\r\n") == std::string::npos && response.size() < 8192) {
    if (recv(sock_, &chunk, 1, 0) != 1) break;
    response.push_back(chunk);
  }
  if (response.rfind("HTTP/1.", 0) != 0) {
    if (error) *error = "invalid proxy response";
    return false;
  }
  const size_t space = response.find(' ');
  if (space == std::string::npos || response.size() < space + 4) {
    if (error) *error = "invalid proxy status line";
    return false;
  }
  const int status = std::atoi(response.c_str() + space + 1);
  if (status < 200 || status >= 300) {
    if (error) *error = "proxy refused CONNECT: " + std::to_string(status);
    return false;
  }
  return true;
}

bool Socket::handshake_socks5(const std::string& host, int port, const std::string& user,
                              const std::string& password, bool remote_dns, std::string* error) {
  const bool auth = !user.empty();
  unsigned char greeting[4] = {0x05, static_cast<unsigned char>(auth ? 2 : 1), 0x00,
                               static_cast<unsigned char>(auth ? 2 : 0)};
  if (!send_exact(sock_, greeting, auth ? 4 : 3)) {
    if (error) *error = "socks5 write failed";
    return false;
  }
  unsigned char reply[2] = {0, 0};
  if (!recv_exact(sock_, reply, 2) || reply[0] != 0x05) {
    if (error) *error = "socks5 greeting failed";
    return false;
  }
  if (reply[1] == 0x02) {
    if (!auth) {
      if (error) *error = "socks5 requires authentication";
      return false;
    }
    std::vector<unsigned char> auth_request;
    auth_request.push_back(0x01);
    auth_request.push_back(static_cast<unsigned char>(user.size()));
    auth_request.insert(auth_request.end(), user.begin(), user.end());
    auth_request.push_back(static_cast<unsigned char>(password.size()));
    auth_request.insert(auth_request.end(), password.begin(), password.end());
    if (!send_exact(sock_, auth_request.data(), static_cast<int>(auth_request.size()))) {
      if (error) *error = "socks5 auth write failed";
      return false;
    }
    unsigned char auth_reply[2] = {0, 0};
    if (!recv_exact(sock_, auth_reply, 2) || auth_reply[1] != 0x00) {
      if (error) *error = "socks5 authentication rejected";
      return false;
    }
  } else if (reply[1] != 0x00) {
    if (error) *error = "socks5 no acceptable auth method";
    return false;
  }

  std::vector<unsigned char> request = {0x05, 0x01, 0x00};
  sockaddr_in resolved;
  if (remote_dns || !resolve_ipv4(host, resolved)) {
    request.push_back(0x03);
    request.push_back(static_cast<unsigned char>(host.size()));
    request.insert(request.end(), host.begin(), host.end());
  } else {
    request.push_back(0x01);
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(&resolved.sin_addr);
    request.insert(request.end(), bytes, bytes + 4);
  }
  request.push_back(static_cast<unsigned char>((port >> 8) & 0xFF));
  request.push_back(static_cast<unsigned char>(port & 0xFF));
  if (!send_exact(sock_, request.data(), static_cast<int>(request.size()))) {
    if (error) *error = "socks5 connect write failed";
    return false;
  }

  unsigned char header[4] = {0, 0, 0, 0};
  if (!recv_exact(sock_, header, 4) || header[0] != 0x05) {
    if (error) *error = "socks5 connect reply failed";
    return false;
  }
  if (header[1] != 0x00) {
    if (error) *error = "socks5 connect rejected: " + std::to_string(header[1]);
    return false;
  }
  int skip = 0;
  if (header[3] == 0x01) skip = 4;
  else if (header[3] == 0x03) {
    unsigned char length = 0;
    if (!recv_exact(sock_, &length, 1)) return false;
    skip = length;
  } else if (header[3] == 0x04) {
    skip = 16;
  }
  std::vector<char> discard(static_cast<size_t>(skip) + 2);
  if (!recv_exact(sock_, discard.data(), static_cast<int>(discard.size()))) {
    if (error) *error = "socks5 reply truncated";
    return false;
  }
  return true;
}

bool Socket::handshake_socks4(const std::string& host, int port, bool remote_dns,
                              std::string* error) {
  sockaddr_in resolved;
  std::vector<unsigned char> request = {0x04, 0x01,
                                        static_cast<unsigned char>((port >> 8) & 0xFF),
                                        static_cast<unsigned char>(port & 0xFF)};
  if (remote_dns || resolve_ipv4(host, resolved)) {
    // SOCKS4 has no hostname form; resolve locally when possible, else fail.
    if (!resolve_ipv4(host, resolved)) {
      if (error) *error = "socks4 cannot resolve " + host;
      return false;
    }
  }
  const unsigned char* bytes = reinterpret_cast<const unsigned char*>(&resolved.sin_addr);
  request.insert(request.end(), bytes, bytes + 4);
  request.push_back(0x00);
  if (!send_exact(sock_, request.data(), static_cast<int>(request.size()))) {
    if (error) *error = "socks4 write failed";
    return false;
  }
  unsigned char reply[8];
  if (!recv_exact(sock_, reply, 8) || reply[1] != 0x5A) {
    if (error) *error = "socks4 connect rejected";
    return false;
  }
  return true;
}

int Socket::recv_some(char* buffer, int length) {
  if (sock_ == INVALID_SOCKET) return -1;
  const int got = ::recv(sock_, buffer, length, 0);
  return got;
}

int Socket::send_all(const char* buffer, int length) {
  if (sock_ == INVALID_SOCKET) return -1;
  if (!send_exact(sock_, buffer, length)) return -1;
  return length;
}

}  // namespace fsc

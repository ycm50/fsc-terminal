#include <string>
#include <mutex>
#include <thread>
#include <vector>
#include <memory>
#include "core/ssh.h"

#include <chrono>
#include <cstdlib>
#include <cstring>

#include <libssh2.h>
#include <openssl/evp.h>

#include "core/json.h"
#include "i18n/i18n.h"

namespace fsc {
namespace {

constexpr int kConnectTimeoutMs = 15000;

std::wstring wide(const std::string& text) {
  if (text.empty()) return {};
  const int needed =
      MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring out(static_cast<size_t>(needed), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), needed);
  return out;
}

std::string utf8(const std::wstring& text) {
  if (text.empty()) return {};
  const int needed = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<size_t>(needed), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), needed,
                      nullptr, nullptr);
  return out;
}

std::string last_error_text(LIBSSH2_SESSION* session) {
  char* message = nullptr;
  int length = 0;
  libssh2_session_last_error(session, &message, &length, 0);
  return message ? std::string(message, static_cast<size_t>(length)) : std::string("unknown error");
}

// libssh2 reports -18 (bad password / publickey rejected), -19 (publickey
// unverified) and -13 (method not allowed); the message string is often empty,
// so the errno is the only reliable signal.
std::string auth_error_text(LIBSSH2_SESSION* session, const ConnectSpec& spec,
                            const std::string& methods, const std::string& tried) {
  const int code = libssh2_session_last_errno(session);
  std::wstring text;
  switch (code) {
    case LIBSSH2_ERROR_AUTHENTICATION_FAILED:
      text = i18n::t("ssh.auth.failed");
      break;
    case LIBSSH2_ERROR_PUBLICKEY_UNVERIFIED:
      text = i18n::t("ssh.auth.pubkey_rejected");
      break;
    case LIBSSH2_ERROR_METHOD_NOT_SUPPORTED:
      text = i18n::t("ssh.auth.method_unsupported");
      break;
    case LIBSSH2_ERROR_SOCKET_TIMEOUT:
      text = i18n::t("ssh.auth.timeout");
      break;
    default: {
      const std::string raw = last_error_text(session);
      text = raw.empty() ? i18n::t("ssh.auth.failed") : wide(raw);
      break;
    }
  }
  std::wstring out = text;
  out += L"\n";
  out += wide(spec.user + "@" + spec.host + ":" + std::to_string(spec.port));
  if (!tried.empty()) out += L"\n" + i18n::t("ssh.auth.tried") + wide(tried);
  if (!methods.empty()) out += L"\n" + i18n::t("ssh.auth.allowed") + wide(methods);
  return utf8(out);
}

std::string known_host_key(const std::string& host, int port) {
  if (port == 22) return host;
  return "[" + host + "]:" + std::to_string(port);
}

}  // namespace

std::string ConnectSpec::label() const {
  return user + "@" + host + ":" + std::to_string(port);
}

ConnectSpec ConnectSpec::from_server(const Server& server) {
  ConnectSpec spec;
  spec.host = server.host;
  spec.port = server.port;
  spec.user = server.user;
  spec.auth = server.auth;
  spec.password = server.password;
  spec.key_path = server.key_path;
  spec.key_passphrase = server.key_passphrase;
  spec.terminal_type = server.terminal_type.empty() ? "xterm-256color" : server.terminal_type;
  return spec;
}

std::string ssh_fingerprint(const unsigned char* key, size_t length) {
  unsigned char digest[EVP_MAX_MD_SIZE];
  unsigned int digest_length = 0;
  EVP_Digest(key, length, digest, &digest_length, EVP_sha256(), nullptr);
  static const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string encoded;
  for (unsigned int i = 0; i < digest_length; i += 3) {
    const unsigned int remaining = digest_length - i;
    const uint32_t chunk = (digest[i] << 16) | (remaining > 1 ? digest[i + 1] << 8 : 0) |
                           (remaining > 2 ? digest[i + 2] : 0);
    encoded.push_back(alphabet[(chunk >> 18) & 0x3F]);
    encoded.push_back(alphabet[(chunk >> 12) & 0x3F]);
    encoded.push_back(remaining > 1 ? alphabet[(chunk >> 6) & 0x3F] : '=');
    encoded.push_back(remaining > 2 ? alphabet[chunk & 0x3F] : '=');
  }
  while (!encoded.empty() && encoded.back() == '=') encoded.pop_back();
  return "SHA256:" + encoded;
}

bool load_private_key(const std::string& path, std::string* pem, std::string* error) {
  const std::string text = read_text_file(path);
  if (text.empty()) {
    if (error) *error = "cannot read key file: " + path;
    return false;
  }
  *pem = text;
  return true;
}

SshSession::SshSession() = default;

SshSession::~SshSession() { close(); }

std::shared_ptr<SshSession> SshSession::open(
    const ConnectSpec& spec, HostKeyVerifier verifier, std::string* error,
    const std::shared_ptr<std::atomic<bool>>& cancelled,
    const std::shared_ptr<std::atomic<SOCKET>>& active_socket) {
  struct ActiveSocketReset {
    std::shared_ptr<std::atomic<SOCKET>> handle;
    ~ActiveSocketReset() {
      if (handle) handle->store(INVALID_SOCKET);
    }
  } active_socket_reset{active_socket};

  std::string detail;
  if (!Socket::startup(&detail)) {
    if (error) *error = detail;
    return nullptr;
  }
  if (libssh2_init(0) != 0) {
    if (error) *error = "libssh2_init failed";
    return nullptr;
  }

  // Jump chain: open each hop through the previous one, then tunnel the final
  // connection through the last hop (OpenSSH ProxyJump semantics).
  static thread_local std::vector<std::shared_ptr<SshSession>> chain;
  chain.clear();
  std::shared_ptr<SshSession> previous;
  for (size_t i = 0; i < spec.jumps.size(); ++i) {
    ConnectSpec hop_spec = ConnectSpec::from_server(spec.jumps[i].server);
    if (previous) {
      // Reach this hop through the previous session's direct-tcpip channel.
      std::lock_guard<std::mutex> lock(previous->io_mutex());
      LIBSSH2_CHANNEL* channel = libssh2_channel_direct_tcpip_ex(
          previous->session_, hop_spec.host.c_str(), hop_spec.port, "127.0.0.1", 0);
      if (!channel) {
        if (error) *error = "跳板机通道建立失败：" + last_error_text(previous->session_);
        return nullptr;
      }
      auto transport = std::make_shared<ChannelTransport>(previous, channel);
      auto hop = open_over(transport, hop_spec, verifier, &detail, cancelled);
      if (!hop) {
        if (error) *error = "第 " + std::to_string(i + 1) + " 级跳板机连接失败：" + detail;
        return nullptr;
      }
      previous = hop;
    } else {
      previous = open(hop_spec, verifier, &detail, cancelled, active_socket);
      if (!previous) {
        if (error) *error = "跳板机连接失败：" + detail;
        return nullptr;
      }
    }
    chain.push_back(previous);
  }

  std::shared_ptr<Transport> transport;
  if (previous) {
    std::lock_guard<std::mutex> lock(previous->io_mutex());
    LIBSSH2_CHANNEL* channel = libssh2_channel_direct_tcpip_ex(
        previous->session_, spec.host.c_str(), spec.port, "127.0.0.1", 0);
    if (!channel) {
      if (error) *error = "无法通过跳板机连接目标主机：" + last_error_text(previous->session_);
      return nullptr;
    }
    transport = std::make_shared<ChannelTransport>(previous, channel);
  } else {
    Socket socket;
    if (!socket.connect_to(spec.host, spec.port, kConnectTimeoutMs, spec.proxy_type,
                           spec.proxy_host, spec.proxy_port, spec.proxy_user, spec.proxy_password,
                           spec.proxy_remote_dns, &detail, cancelled, active_socket)) {
      if (error) *error = detail;
      return nullptr;
    }
    transport = std::make_shared<SocketTransport>(std::move(socket));
  }

  auto session = open_over(transport, spec, verifier, error, cancelled);
  if (active_socket) active_socket->store(INVALID_SOCKET);
  if (session) session->jump_sessions_ = chain;
  chain.clear();
  return session;
}

std::shared_ptr<SshSession> SshSession::open_over(
    std::shared_ptr<Transport> transport, const ConnectSpec& spec, HostKeyVerifier verifier,
    std::string* error, const std::shared_ptr<std::atomic<bool>>& cancelled) {
  std::string detail;
  auto session = std::shared_ptr<SshSession>(new SshSession());
  session->spec_ = spec;
  session->transport_ = std::move(transport);
  session->socket_handle_ = session->transport_->handle();

  session->session_ = libssh2_session_init();
  if (!session->session_) {
    if (error) *error = "libssh2_session_init failed";
    return nullptr;
  }
  // Channels are not real sockets, so libssh2 talks to them through callbacks.
  if (!session->transport_->is_socket()) {
    libssh2_session_callback_set2(session->session_, LIBSSH2_CALLBACK_SEND,
                                  reinterpret_cast<libssh2_cb_generic*>(transport_send_callback));
    libssh2_session_callback_set2(session->session_, LIBSSH2_CALLBACK_RECV,
                                  reinterpret_cast<libssh2_cb_generic*>(transport_recv_callback));
  }
  libssh2_session_set_blocking(session->session_, 1);
  libssh2_session_set_timeout(session->session_, kConnectTimeoutMs);

  if (cancelled && cancelled->load()) {
    if (error) *error = "连接已取消";
    return nullptr;
  }
  if (libssh2_session_handshake(session->session_, session->transport_->handle()) != 0) {
    if (error) *error = (cancelled && cancelled->load())
                            ? "连接已取消"
                            : "SSH 握手失败：" + last_error_text(session->session_);
    return nullptr;
  }
  if (cancelled && cancelled->load()) {
    if (error) *error = "连接已取消";
    return nullptr;
  }

  const char* banner = libssh2_session_banner_get(session->session_);
  session->banner_ = banner ? banner : "";

  // Host key check.
  size_t key_length = 0;
  int key_type = 0;
  const char* raw_key = libssh2_session_hostkey(session->session_, &key_length, &key_type);
  if (!raw_key || key_length == 0) {
    if (error) *error = "server presented no host key";
    return nullptr;
  }
  HostKeyInfo info;
  switch (key_type) {
    case LIBSSH2_HOSTKEY_TYPE_RSA: info.type = "ssh-rsa"; break;
    case LIBSSH2_HOSTKEY_TYPE_DSS: info.type = "ssh-dss"; break;
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_256: info.type = "ecdsa-sha2-nistp256"; break;
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_384: info.type = "ecdsa-sha2-nistp384"; break;
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_521: info.type = "ecdsa-sha2-nistp521"; break;
    case LIBSSH2_HOSTKEY_TYPE_ED25519: info.type = "ssh-ed25519"; break;
    default: info.type = "unknown";
  }
  info.base64.assign(raw_key, key_length);
  info.fingerprint = ssh_fingerprint(reinterpret_cast<const unsigned char*>(raw_key), key_length);
  info.known_host = known_host_key(spec.host, spec.port);
  if (verifier && !verifier(info, false, &detail)) {
    if (error) *error = detail.empty() ? "host key rejected" : detail;
    return nullptr;
  }

  const char* auth_list = libssh2_userauth_list(session->session_, spec.user.c_str(),
                                                static_cast<unsigned int>(spec.user.size()));
  const std::string methods = auth_list ? auth_list : "";

  // Record what was attempted so the failure message can list every method.
  std::wstring tried;
  auto note = [&](const std::wstring& text) {
    if (!tried.empty()) tried += L"、";
    tried += text;
  };

  bool authenticated = false;

  // One attempt by private key (no-op when no key path is configured).
  auto try_key = [&](const std::string& key_path, const std::string& passphrase) -> bool {
    if (key_path.empty()) return false;
    std::string pem;
    if (!load_private_key(key_path, &pem, &detail)) {
      note(i18n::t("ssh.auth.by_key"));
      return false;
    }
    const int rc = libssh2_userauth_publickey_frommemory(
        session->session_, spec.user.c_str(), static_cast<size_t>(spec.user.size()), nullptr, 0,
        pem.c_str(), pem.size(), passphrase.empty() ? nullptr : passphrase.c_str());
    if (rc == 0) return true;
    note(i18n::t("ssh.auth.by_key"));
    return false;
  };

  // One attempt by password (no-op when the password is blank).
  auto try_password = [&](const std::string& password) -> bool {
    if (password.empty()) return false;
    if (libssh2_userauth_password(session->session_, spec.user.c_str(), password.c_str()) == 0) {
      return true;
    }
    note(i18n::t("ssh.auth.by_password"));
    return false;
  };

  // One attempt through ssh-agent.
  auto try_agent = [&]() -> bool {
    const char* socket_path = std::getenv("SSH_AUTH_SOCK");
    if (!socket_path) return false;
    bool ok = false;
    struct libssh2_agent_publickey* identity = nullptr;
    struct libssh2_agent_publickey* previous = nullptr;
    LIBSSH2_AGENT* agent = libssh2_agent_init(session->session_);
    if (agent && libssh2_agent_connect(agent) == 0 && libssh2_agent_list_identities(agent) == 0) {
      for (;;) {
        const int rc = libssh2_agent_get_identity(agent, &identity, previous);
        if (rc != 0 || !identity) break;
        if (libssh2_agent_userauth(agent, spec.user.c_str(), identity) == 0) {
          ok = true;
          break;
        }
        previous = identity;
      }
    }
    if (agent) {
      libssh2_agent_disconnect(agent);
      libssh2_agent_free(agent);
    }
    if (!ok) note(i18n::t("ssh.auth.by_agent"));
    return ok;
  };

  // Preferred method first, then the remaining ones as a fallback — the same
  // order FinalShell uses, so a server configured with both key and password
  // still logs in when only one of them is valid.
  switch (spec.auth) {
    case Server::Auth::Key:
      authenticated = try_key(spec.key_path, spec.key_passphrase);
      if (!authenticated) authenticated = try_password(spec.password);
      if (!authenticated) authenticated = try_agent();
      break;
    case Server::Auth::Agent:
      authenticated = try_agent();
      if (!authenticated) authenticated = try_key(spec.key_path, spec.key_passphrase);
      if (!authenticated) authenticated = try_password(spec.password);
      break;
    case Server::Auth::Password:
    default:
      authenticated = try_password(spec.password);
      if (!authenticated) authenticated = try_key(spec.key_path, spec.key_passphrase);
      if (!authenticated) authenticated = try_agent();
      break;
  }

  if (!authenticated) {
    if (error) {
      *error = auth_error_text(session->session_, spec, methods, utf8(tried));
    }
    return nullptr;
  }
  if (spec.keepalive_seconds > 0) {
    libssh2_keepalive_config(session->session_, 1,
                             static_cast<unsigned int>(spec.keepalive_seconds));
  }
  session->connected_ = true;
  session->crypto_summary_ = std::string(libssh2_session_methods(session->session_,
                                                                 LIBSSH2_METHOD_CRYPT_CS)
                                             ? libssh2_session_methods(session->session_,
                                                                       LIBSSH2_METHOD_CRYPT_CS)
                                             : "");
  return session;
}

bool SshSession::start_shell(int columns, int rows, OutputSink output, StateSink state,
                             std::string* error) {
  if (!connected_ || !session_) {
    if (error) *error = "not connected";
    return false;
  }
  if (shell_open_) return true;

  std::lock_guard<std::mutex> lock(io_mutex_);
  channel_ = libssh2_channel_open_session(session_);
  if (!channel_) {
    if (error) *error = "cannot open channel: " + last_error_text(session_);
    return false;
  }
  if (libssh2_channel_request_pty_ex(channel_, spec_.terminal_type.c_str(),
                                     static_cast<unsigned int>(spec_.terminal_type.size()),
                                     nullptr, 0, columns, rows, 0, 0) != 0) {
    if (error) *error = "pty request failed: " + last_error_text(session_);
    libssh2_channel_free(channel_);
    channel_ = nullptr;
    return false;
  }
  if (libssh2_channel_shell(channel_) != 0) {
    if (error) *error = "shell request failed: " + last_error_text(session_);
    libssh2_channel_free(channel_);
    channel_ = nullptr;
    return false;
  }
  // The libssh2 packet driver expects nonblocking reads. A blocking TCP recv
  // here hides an EOF until SO_RCVTIMEO (15 s) expires when a peer reboots.
  if (!transport_->set_nonblocking(true)) {
    if (error) *error = "无法将 SSH socket 设为非阻塞模式";
    return false;
  }
  libssh2_session_set_blocking(session_, 0);

  output_ = std::move(output);
  state_ = std::move(state);
  shell_open_ = true;
  stopping_ = false;
  driver_ = std::thread([this] { driver_loop(); });
  return true;
}

void SshSession::send(const std::string& data) { send_raw(data.data(), data.size()); }

void SshSession::send_raw(const char* data, size_t length) {
  if (!shell_open_ || length == 0) return;
  {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    // Bounded queue: pasting megabytes into a stalled link must not grow the
    // heap without limit, the oldest keystrokes are dropped instead.
    constexpr size_t kMaxQueuedBytes = 4 * 1024 * 1024;
    queued_bytes_ += length;
    outbound_.emplace_back(data, length);
    while (queued_bytes_ > kMaxQueuedBytes && outbound_.size() > 1) {
      queued_bytes_ -= outbound_.front().size();
      outbound_.pop_front();
    }
  }
  queue_cv_.notify_one();
}

void SshSession::resize(int columns, int rows) {
  if (!shell_open_) return;
  {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    resize_pending_ = true;
    pending_columns_ = columns;
    pending_rows_ = rows;
  }
  queue_cv_.notify_one();
}

void SshSession::close() {
  stopping_ = true;
  queue_cv_.notify_all();
  // A direct TCP socket can be closed from the owner thread to wake select
  // immediately. Channel transports must stay under libssh2's driver thread.
  if (transport_ && transport_->is_socket()) transport_->close();
  if (driver_.joinable() && driver_.get_id() != std::this_thread::get_id()) {
    driver_.join();
  }
  if (session_) {
    libssh2_session_set_blocking(session_, 1);
    libssh2_session_set_timeout(session_, 3000);
    if (channel_) {
      libssh2_channel_close(channel_);
      libssh2_channel_free(channel_);
      channel_ = nullptr;
    }
    libssh2_session_disconnect(session_, "bye");
    libssh2_session_free(session_);
    session_ = nullptr;
  }
  shell_open_ = false;
  connected_ = false;
  if (transport_) transport_.reset();
  // Jump sessions are owned by this one; drop them last so their channels go
  // away before the parent sockets close.
  jump_sessions_.clear();
}

bool SshSession::wait_socket(int timeout_ms, bool want_write) {
  if (transport_ && !transport_->is_socket()) {
    return transport_->wait_readable(timeout_ms);
  }
  fd_set read_set;
  fd_set write_set;
  FD_ZERO(&read_set);
  FD_ZERO(&write_set);
  const SOCKET handle = static_cast<SOCKET>(socket_.handle());
  if (want_write) {
    FD_SET(handle, &write_set);
  } else {
    FD_SET(handle, &read_set);
  }
  timeval timeout{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
  return select(0, &read_set, want_write ? &write_set : nullptr, nullptr, &timeout) > 0;
}

bool SshSession::flush_queue() {
  std::deque<std::string> pending;
  bool do_resize = false;
  int columns = 0;
  int rows = 0;
  {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    pending.swap(outbound_);
    queued_bytes_ = 0;  // everything moved into pending
    do_resize = resize_pending_;
    columns = pending_columns_;
    rows = pending_rows_;
    resize_pending_ = false;
  }
  if (do_resize && channel_) {
    libssh2_channel_request_pty_size(channel_, columns, rows);
  }
  for (const auto& chunk : pending) {
    size_t offset = 0;
    while (offset < chunk.size()) {
      const ssize_t written =
          libssh2_channel_write(channel_, chunk.data() + offset, chunk.size() - offset);
      if (written == LIBSSH2_ERROR_EAGAIN) {
        wait_socket(20, true);
        continue;
      }
      if (written < 0) return false;
      offset += static_cast<size_t>(written);
    }
  }
  return true;
}

bool SshSession::pump_output(std::string* error) {
  if (transport_ && transport_->peer_closed()) {
    if (error) *error = "SSH 连接已关闭（远端断开）";
    return false;
  }
  char buffer[8192];
  bool produced = false;
  for (;;) {
    const ssize_t bytes = libssh2_channel_read(channel_, buffer, sizeof(buffer));
    if (bytes > 0) {
      produced = true;
      if (output_) output_(buffer, static_cast<size_t>(bytes), false);
      continue;
    }
    if (bytes == LIBSSH2_ERROR_EAGAIN) break;
    if (bytes < 0) {
      if (error) *error = last_error_text(session_);
      return false;
    }
    break;
  }
  for (;;) {
    const ssize_t bytes = libssh2_channel_read_stderr(channel_, buffer, sizeof(buffer));
    if (bytes > 0) {
      produced = true;
      if (output_) output_(buffer, static_cast<size_t>(bytes), true);
      continue;
    }
    if (bytes == LIBSSH2_ERROR_EAGAIN) break;
    if (bytes < 0) return false;
    break;
  }
  return produced || true;
}

void SshSession::driver_loop() {
  int idle_ticks = 0;
  bool terminal_state_reported = false;
  while (!stopping_) {
    std::string error;
    const bool alive = flush_queue() && pump_output(&error);

    if (!alive) {
      if (state_) state_("error", error.empty() ? "connection lost" : error);
      terminal_state_reported = true;
      break;
    }
    if (libssh2_channel_eof(channel_) == 1) {
      if (state_) state_("error", "SSH 连接已关闭（远端断开）");
      terminal_state_reported = true;
      break;
    }
    bool pending_work = false;
    {
      std::lock_guard<std::mutex> lock(queue_mutex_);
      pending_work = !outbound_.empty() || resize_pending_;
    }
    if (!pending_work) {
      wait_socket(15, false);
    }
    if (spec_.keepalive_seconds > 0 && ++idle_ticks > 60) {
      idle_ticks = 0;
      int seconds = 0;
      const int rc = libssh2_keepalive_send(session_, &seconds);
      if (rc != 0 && rc != LIBSSH2_ERROR_EAGAIN) {
        const std::string detail = last_error_text(session_);
        if (state_) state_("error", detail.empty() ? "SSH keepalive failed" : detail);
        break;
      }
    }
  }
  if (state_ && !stopping_ && !terminal_state_reported)
    state_("closed", "connection finished");
  shell_open_ = false;
}

bool SshSession::exec(const std::string& command, std::string* output, std::string* error,
                      int timeout_ms) {
  if (!session_) {
    if (error) *error = "not connected";
    return false;
  }
  std::lock_guard<std::mutex> lock(io_mutex_);
  libssh2_session_set_blocking(session_, 1);
  libssh2_session_set_timeout(session_, timeout_ms);
  LIBSSH2_CHANNEL* channel = libssh2_channel_open_session(session_);
  if (!channel) {
    if (error) *error = "cannot open channel: " + last_error_text(session_);
    return false;
  }
  if (libssh2_channel_exec(channel, command.c_str()) != 0) {
    if (error) *error = "exec failed: " + last_error_text(session_);
    libssh2_channel_free(channel);
    return false;
  }
  char buffer[8192];
  for (;;) {
    const ssize_t bytes = libssh2_channel_read(channel, buffer, sizeof(buffer));
    if (bytes > 0) {
      if (output) output->append(buffer, static_cast<size_t>(bytes));
      continue;
    }
    if (bytes == LIBSSH2_ERROR_EAGAIN) continue;
    break;
  }
  libssh2_channel_close(channel);
  libssh2_channel_free(channel);
  return true;
}

}  // namespace fsc

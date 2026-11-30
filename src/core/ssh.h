// libssh2 wrapper.
//
// Threading model
//   * A session used for an interactive shell owns a driver thread which is the
//     only thread touching the libssh2 handle; callers queue work through it.
//   * A session used for SFTP or one-shot exec commands (monitoring, import)
//     is driven synchronously by the caller thread under a mutex.
//
// This keeps libssh2's "one thread per session" rule while still letting the
// terminal stay responsive during file transfers (transfers use their own
// session).
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/models.h"
#include "core/socket.h"
#include "core/transport.h"

struct _LIBSSH2_SESSION;
struct _LIBSSH2_CHANNEL;

namespace fsc {

class SshSession;

struct ConnectSpec {
  std::string host;
  int port = 22;
  std::string user;
  Server::Auth auth = Server::Auth::Password;
  std::string password;
  std::string key_path;
  std::string key_passphrase;
  std::string terminal_type = "xterm-256color";
  int keepalive_seconds = 30;

  // Optional relay.
  std::string proxy_type;  // "" | socks5 | socks4 | http
  std::string proxy_host;
  int proxy_port = 1080;
  std::string proxy_user;
  std::string proxy_password;
  bool proxy_remote_dns = true;

  // Optional jump chain: each entry is opened in order, the next hop is reached
  // through a direct-tcpip channel on the previous one (OpenSSH ProxyJump -J).
  struct JumpHop {
    Server server;
    std::shared_ptr<class SshSession> session;  // filled while connecting
  };
  std::vector<JumpHop> jumps;
  // Kept for the single-hop case used by the UI before chains existed.
  std::shared_ptr<class SshSession> jump;
  std::string jump_host;
  int jump_port = 22;

  std::string label() const;
  static ConnectSpec from_server(const Server& server);
};

struct HostKeyInfo {
  std::string type;        // ssh-ed25519 / rsa-sha2-512 ...
  std::string base64;      // raw host key
  std::string fingerprint;  // "SHA256:..." (OpenSSH style, no padding)
  std::string known_host;  // "host" or "[host]:port"
};

// Return true to accept the host key.
using HostKeyVerifier = std::function<bool(const HostKeyInfo& info, bool changed, std::string* error)>;

class SshSession {
 public:
  using Ptr = std::shared_ptr<SshSession>;
  using OutputSink = std::function<void(const char* data, size_t length, bool is_stderr)>;
  using StateSink = std::function<void(const std::string& state, const std::string& detail)>;

  SshSession();
  ~SshSession();

  // Blocking connect + authentication. Returns nullptr on failure. When
  // spec.jumps is not empty the hops are opened first and the final connection
  // is tunnelled through them.
  static std::shared_ptr<SshSession> open(
      const ConnectSpec& spec, HostKeyVerifier verifier, std::string* error,
      const std::shared_ptr<std::atomic<bool>>& cancelled = {},
      const std::shared_ptr<std::atomic<SOCKET>>& active_socket = {});
  // Opens through an existing transport instead of a fresh socket.
  static std::shared_ptr<SshSession> open_over(
      std::shared_ptr<Transport> transport, const ConnectSpec& spec, HostKeyVerifier verifier,
      std::string* error, const std::shared_ptr<std::atomic<bool>>& cancelled = {});

  // Interactive shell. Starts the driver thread.
  bool start_shell(int columns, int rows, OutputSink output, StateSink state, std::string* error);

  void send(const std::string& data);
  void send_raw(const char* data, size_t length);
  void resize(int columns, int rows);
  void close();

  bool is_connected() const { return connected_; }
  bool shell_active() const { return shell_open_; }
  const ConnectSpec& spec() const { return spec_; }
  std::string server_banner() const { return banner_; }
  std::string negotiated_crypto() const { return crypto_summary_; }

  // Runs a command and collects output. Only valid before start_shell() or on a
  // session dedicated to exec/sftp use (caller must serialise).
  bool exec(const std::string& command, std::string* output, std::string* error,
            int timeout_ms = 15000);

  // Direct access for SftpClient; caller must hold exclusive use.
  struct _LIBSSH2_SESSION* raw_session() const { return session_; }
  std::mutex& io_mutex() { return io_mutex_; }
  // Underlying TCP handle of this session (used to poll a channel's socket).
  intptr_t socket_handle() const { return socket_handle_; }

 private:
  void driver_loop();
  bool pump_output(std::string* error);
  bool flush_queue();
  bool wait_socket(int timeout_ms, bool want_write);

  ConnectSpec spec_;
  std::shared_ptr<Transport> transport_;
  std::vector<std::shared_ptr<SshSession>> jump_sessions_;
  Socket socket_;
  intptr_t socket_handle_ = 0;
  struct _LIBSSH2_SESSION* session_ = nullptr;
  struct _LIBSSH2_CHANNEL* channel_ = nullptr;

  std::atomic<bool> connected_{false};
  std::atomic<bool> shell_open_{false};
  std::atomic<bool> stopping_{false};
  std::thread driver_;

  std::mutex queue_mutex_;
  std::condition_variable queue_cv_;
  std::deque<std::string> outbound_;
  size_t queued_bytes_ = 0;
  bool resize_pending_ = false;
  int pending_columns_ = 0;
  int pending_rows_ = 0;

  OutputSink output_;
  StateSink state_;
  std::string banner_;
  std::string crypto_summary_;
  std::mutex io_mutex_;
};

// Helper: read a private key into a libssh2-friendly form.
bool load_private_key(const std::string& path, std::string* pem, std::string* error);
std::string ssh_fingerprint(const unsigned char* key, size_t length);

}  // namespace fsc

// Application state: configuration, open sessions, and the notification bus
// between worker threads and the UI thread.
#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/win.h"

#include "core/config.h"
#include "core/monitor.h"
#include "core/sftp.h"
#include "core/ssh.h"
#include "terminal/screen.h"
#include "terminal/vt.h"

namespace fsc {

class TermView;

// Posted to the frame when a pending connection finishes. lParam points at a
// heap allocated SessionNotice that the frame owns.
constexpr UINT WM_APP_SESSION = WM_APP + 1;
// Posted when a background monitor sample finished (lParam = prepared notice).
constexpr UINT WM_APP_SAMPLE = WM_APP + 3;
// Posted when a worker thread needs the host key prompt. lParam points at an
// App::HostKeyRequest owned by the caller (SendMessage: synchronous).
constexpr UINT WM_APP_HOSTKEY = WM_APP + 2;

struct SampleNotice {
  std::string id;      // instance id of the session that produced it
  HostSample sample;
  bool ok = false;
  std::string message;
};

struct SessionNotice {
  std::string id;      // instance id
  std::string message;
  bool ok = false;
};

// One saved connection: interactive shell plus lazily created auxiliary session
// for SFTP and monitoring. Output from the SSH thread is queued here and
// rendered by the UI thread on a timer, so Screen is only touched by one thread.
class Session {
 public:
  enum class Phase { Pending, Connected, Failed, Closed };
  using ReadyFn = std::function<void(Session*, bool, const std::string&)>;

  Session(const Server& server, const std::string& server_id);
  ~Session();

  // Unique per open tab (two tabs may point at the same saved server).
  const std::string& instance_id() const { return instance_id_; }
  // Display name: server label plus a serial number when it is a duplicate.
  const std::wstring& title() const { return title_; }
  void set_title(std::wstring title) { title_ = std::move(title); }

  // Runs the blocking connect + login off the UI thread.
  void connect_async(ReadyFn ready);

  void stop();
  // Waits only for the connection worker, never for network I/O on the UI thread.
  void wait_for_connect();

  // --- shell ------------------------------------------------------------
  void write(const std::string& data);
  void resize(int columns, int rows);
  bool pump();  // drains queued output into the parser (UI thread)
  void clear_screen();
  void pump_keepalive();

  // --- identity ---------------------------------------------------------
  const std::string& id() const { return id_; }
  const Server& server() const { return server_; }
  bool connected() const { return connected_; }
  Phase phase() const { return phase_; }
  const std::string& last_error() const { return error_; }
  std::wstring state_text() const;

  Screen& screen() { return screen_; }
  VtParser& parser() { return parser_; }
  TermView* view() const { return view_; }
  void set_view(TermView* view) { view_ = view; }

  // --- sftp / monitor ---------------------------------------------------
  std::shared_ptr<SshSession> ensure_aux();
  SftpClient* sftp();
  void release_sftp();
  bool sample_host(HostSample* sample, std::string* error);
  // Samples off the UI thread and posts WM_APP_SAMPLE to the frame.
  void sample_host_async();
  const std::vector<HostSample>& history() const { return history_; }
  uint32_t history_next() const { return history_next_; }
  // Chronological view helper for graphs (index 0 = oldest).
  const HostSample& history_at(size_t index) const;

 private:
  bool start_shell_and_shell(std::string* error);
  bool start(std::string* error);
  void push_output(const char* data, size_t length);
  static void on_state(Session* self, const std::string& state, const std::string& detail);

  std::string id_;
  std::string instance_id_;
  std::wstring title_;
  Server server_;
  std::shared_ptr<SshSession> shell_;
  std::shared_ptr<SshSession> aux_;
  std::shared_ptr<SftpClient> sftp_;
  Screen screen_;
  VtParser parser_;
  TermView* view_ = nullptr;
  std::thread connect_thread_;
  std::shared_ptr<std::atomic<bool>> connect_cancelled_ =
      std::make_shared<std::atomic<bool>>(false);
  std::shared_ptr<std::atomic<SOCKET>> connect_socket_ =
      std::make_shared<std::atomic<SOCKET>>(INVALID_SOCKET);
  std::mutex connect_done_mutex_;
  std::condition_variable connect_done_cv_;
  bool connect_done_ = true;

  std::mutex queue_mutex_;
  std::deque<std::string> queue_;
  size_t queued_bytes_ = 0;
  bool dropped_ = false;
  std::atomic<bool> connected_{false};
  std::atomic<Phase> phase_{Phase::Pending};
  std::string error_;
  std::string aux_error_;
  std::wstring state_text_;
  mutable std::mutex state_mutex_;

  MonitorState monitor_;
  std::vector<HostSample> history_;
  uint32_t history_next_ = 0;
  std::atomic<bool> sampling_{false};
  size_t total_output_ = 0;  // bytes decoded, for the log/diagnostics
  int columns_ = 80;
  int rows_ = 24;
};

class App {
 public:
  static App& instance();

  bool startup(std::string* error);
  void shutdown();
  void set_ui_window(HWND hwnd) { ui_window_ = hwnd; }
  HWND ui_window() const { return ui_window_; }

  Config& config() { return config_; }
  const Config& config() const { return config_; }

  // Registers a session and starts connecting in the background. The caller
  // receives WM_APP_SESSION when the outcome is known. nullptr means the server
  // id was unknown.
  // force_new = true always opens a fresh connection (parallel tab).
  std::shared_ptr<Session> start_session(const std::string& server_id, bool force_new = false);
  Session* find_session(const std::string& server_id);
  Session* find_instance(const std::string& instance_id);
  void close_session(Session* session);
  const std::vector<std::shared_ptr<Session>>& sessions() const { return sessions_; }

  struct HostKeyRequest {
    HostKeyInfo info;
    bool mismatch = false;
    int result = IDCANCEL;
  };
  HostKeyVerifier make_host_key_verifier(HWND owner);

 private:
  void notify(Session* session, bool ok, const std::string& message);

  Config config_;
  std::vector<std::shared_ptr<Session>> sessions_;
  HWND ui_window_ = nullptr;
};

}  // namespace fsc

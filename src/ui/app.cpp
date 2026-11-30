#include <algorithm>
#include <string>
#include <mutex>
#include <thread>
#include <memory>
#include <cstdlib>
#include "ui/app.h"

#include <chrono>
#include <cstdio>
#include <condition_variable>

#include "core/log.h"
#include "core/monitor.h"
#include "ui/dialogs.h"
#include "ui/win32_util.h"

namespace fsc {

// ---------------------------------------------------------------- Session

Session::Session(const Server& server, const std::string& server_id)
    : id_(server_id), server_(server), screen_(80, 24), parser_(screen_) {
  history_.reserve(240);  // fixed ring buffer, allocated once
  instance_id_ = id_ + "#" + std::to_string(now_millis());
  title_ = ui::wide(server.label());
}

Session::~Session() {
  stop();
  if (connect_thread_.joinable()) {
    if (connect_thread_.get_id() == std::this_thread::get_id()) {
      connect_thread_.detach();
    } else {
      connect_thread_.join();
    }
  }
}

void Session::connect_async(ReadyFn ready) {
  {
    std::lock_guard<std::mutex> lock(connect_done_mutex_);
    connect_done_ = false;
  }
  log_msg("session[%s] connect start %s:%d auth=%s proxy=%s parent=%s", id_.c_str(),
          server_.host.c_str(), server_.port, Server::auth_name(server_.auth),
          server_.proxy_id.empty() ? "-" : server_.proxy_id.c_str(),
          server_.parent_id.empty() ? "-" : server_.parent_id.c_str());
  connect_thread_ = std::thread([this, ready = std::move(ready)]() {
    struct Completion {
      Session* self;
      ~Completion() {
        {
          std::lock_guard<std::mutex> lock(self->connect_done_mutex_);
          self->connect_done_ = true;
        }
        self->connect_done_cv_.notify_all();
      }
    } completion{this};
    std::string error;
    ConnectSpec spec = ConnectSpec::from_server(server_);
    const Proxy* declared = server_.has_inline_proxy ? &server_.inline_proxy : nullptr;
    if (const Proxy* proxy =
            App::instance().config().find_proxy(server_.proxy_id) ? App::instance().config().find_proxy(server_.proxy_id)
                                                                  : declared) {
      spec.proxy_type = Proxy::kind_name(proxy->kind);
      spec.proxy_host = proxy->host;
      spec.proxy_port = proxy->port;
      spec.proxy_user = proxy->user;
      spec.proxy_password = proxy->password;
      spec.proxy_remote_dns = proxy->remote_dns;
    }
    // Every id in the chain becomes a hop; the last one tunnels this server.
    for (const auto& hop_id : server_.jump_ids()) {
      const Server* hop = App::instance().config().find_server(hop_id);
      if (!hop) {
        log_msg("session[%s] jump hop %s not found, skipped", id_.c_str(), hop_id.c_str());
        continue;
      }
      spec.jumps.push_back(ConnectSpec::JumpHop{*hop, nullptr});
    }
    if (!spec.jumps.empty()) {
      log_msg("session[%s] jump chain: %zu hop(s)", id_.c_str(), spec.jumps.size());
    }

    auto shell = SshSession::open(spec, App::instance().make_host_key_verifier(nullptr), &error,
                                  connect_cancelled_, connect_socket_);
    if (!shell) {
      log_msg("session[%s] connect failed: %s", id_.c_str(), error.c_str());
      error_ = error;
      phase_ = connect_cancelled_->load() ? Phase::Closed : Phase::Failed;
      if (!connect_cancelled_->load() && ready) ready(this, false, error);
      return;
    }
    if (connect_cancelled_->load()) {
      shell->close();
      phase_ = Phase::Closed;
      return;
    }
    shell_ = shell;
    if (!start(&error)) {
      error_ = error;
      shell_->close();
      shell_.reset();
      phase_ = Phase::Failed;
      if (ready) ready(this, false, error);
      return;
    }
    phase_ = Phase::Connected;
    log_msg("session[%s] connected (%s)", id_.c_str(), shell->server_banner().c_str());
    if (ready) ready(this, true, std::string());
  });
}

void Session::wait_for_connect() {
  std::unique_lock<std::mutex> lock(connect_done_mutex_);
  connect_done_cv_.wait(lock, [this] { return connect_done_; });
  lock.unlock();
  if (connect_thread_.joinable() && connect_thread_.get_id() != std::this_thread::get_id()) {
    connect_thread_.join();
  }
}

bool Session::start(std::string* error) {
  if (!shell_) {
    if (error) *error = "no ssh session";
    return false;
  }
  const int columns = std::max(20, columns_);
  const int rows = std::max(5, rows_);
  screen_.resize(columns, rows);
  parser_.reset();

  const bool ok = shell_->start_shell(
      columns, rows,
      [this](const char* data, size_t length, bool /*stderr*/) { push_output(data, length); },
      [this](const std::string& state, const std::string& detail) { on_state(this, state, detail); },
      error);
  connected_ = ok;
  if (!ok) {
    error_ = error ? *error : "connect failed";
    state_text_ = ui::wide(error_);
  }
  return ok;
}

void Session::push_output(const char* data, size_t length) {
  {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    constexpr size_t kMaxQueuedBytes = 8 * 1024 * 1024;
    queued_bytes_ += length;
    queue_.emplace_back(data, length);
    while (queued_bytes_ > kMaxQueuedBytes && queue_.size() > 1) {
      queued_bytes_ -= queue_.front().size();
      queue_.pop_front();
      dropped_ = true;
    }
  }
}

void Session::on_state(Session* self, const std::string& state, const std::string& detail) {
  log_msg("session[%s] state=%s detail=%s", self->id_.c_str(), state.c_str(), detail.c_str());
  if (state == "error") {
    self->error_ = detail;
    self->phase_ = Phase::Failed;
    self->connected_ = false;
  } else if (state == "closed") {
    self->phase_ = Phase::Closed;
  }
  self->connected_ = state != "closed" && state != "error";
  {
    std::lock_guard<std::mutex> lock(self->state_mutex_);
    self->state_text_ = ui::wide(detail.empty() ? state : detail);
  }
  // Runtime disconnects happen after the initial connect notification. Post a
  // frame notice so it can mark the session offline and expose manual Reconnect.
  if ((state == "error" || state == "closed") && !self->connect_cancelled_->load()) {
    HWND target = App::instance().ui_window();
    if (target) {
      const std::string message = detail.empty() ? state : detail;
      auto* notice = new SessionNotice{self->instance_id_, message, false};
      PostMessageW(target, WM_APP_SESSION, 0, reinterpret_cast<LPARAM>(notice));
    }
  }
}

void Session::stop() {
  connected_ = false;
  connect_cancelled_->store(true);
  const SOCKET connecting = connect_socket_->exchange(INVALID_SOCKET);
  if (connecting != INVALID_SOCKET) {
    shutdown(connecting, SD_BOTH);
    closesocket(connecting);  // wake select/recv immediately; owner close is idempotent
  }
  if (phase_ == Phase::Pending) phase_ = Phase::Closed;
  release_sftp();
  if (shell_) {
    shell_->close();
    shell_.reset();
  }
}

void Session::write(const std::string& data) {
  if (!shell_) {
    log_msg("session[%s] write ignored (%zu bytes, no shell)", id_.c_str(), data.size());
    return;
  }
  shell_->send(data);
}

void Session::resize(int columns, int rows) {
  columns_ = std::max(20, columns);
  rows_ = std::max(5, rows);
  screen_.resize(columns_, rows_);
  if (shell_) shell_->resize(columns_, rows_);
}

bool Session::pump() {
  std::deque<std::string> chunks;
  size_t pumped = 0;
  {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    if (queue_.empty() && !dropped_) return false;
    chunks.swap(queue_);
    queued_bytes_ = 0;
    if (dropped_) {
      dropped_ = false;
      std::lock_guard<std::mutex> state_lock(state_mutex_);
      state_text_ = L"输出过快，已丢弃部分数据";
    }
  }
  for (const auto& chunk : chunks) {
    parser_.feed(chunk.data(), chunk.size());
    pumped += chunk.size();
  }
  total_output_ += pumped;
  return true;
}

void Session::pump_keepalive() {}

void Session::clear_screen() {
  screen_.erase_display(2);
  screen_.mark_dirty();
}

std::wstring Session::state_text() const {
  if (connected_) return L"已连接";
  if (phase_ == Phase::Pending) return L"正在连接…";
  std::lock_guard<std::mutex> lock(state_mutex_);
  return state_text_.empty() ? L"未连接" : state_text_;
}

std::shared_ptr<SshSession> Session::ensure_aux() {
  log_msg("session[%s] ensure_aux", id_.c_str());
  if (aux_ && aux_->is_connected()) return aux_;
  ConnectSpec spec = ConnectSpec::from_server(server_);
  if (const Proxy* proxy = App::instance().config().find_proxy(server_.proxy_id)) {
    spec.proxy_type = Proxy::kind_name(proxy->kind);
    spec.proxy_host = proxy->host;
    spec.proxy_port = proxy->port;
    spec.proxy_user = proxy->user;
    spec.proxy_password = proxy->password;
    spec.proxy_remote_dns = proxy->remote_dns;
  }
  std::string error;
  aux_ = SshSession::open(spec, App::instance().make_host_key_verifier(nullptr), &error);
  if (!aux_) aux_error_ = error;
  return aux_;
}

SftpClient* Session::sftp() {
  log_msg("session[%s] sftp() requested", id_.c_str());
  if (sftp_ && sftp_->valid()) return sftp_.get();
  auto aux = ensure_aux();
  if (!aux) return nullptr;
  auto client = std::make_shared<SftpClient>();
  std::string error;
  if (!client->attach(aux, &error)) {
    aux_error_ = error;
    return nullptr;
  }
  sftp_ = client;
  return sftp_.get();
}

void Session::release_sftp() {
  if (sftp_) {
    sftp_->detach();
    sftp_.reset();
  }
  if (aux_) {
    aux_->close();
    aux_.reset();
  }
  aux_error_.clear();
}

void Session::sample_host_async() {
  if (sampling_.exchange(true)) return;  // one outstanding sample per session
  std::thread([this]() {
    HostSample sample;
    std::string error;
    const bool ok = sample_host(&sample, &error);
    sampling_ = false;
    HWND target = App::instance().ui_window();
    if (!target) return;
    auto* notice = new SampleNotice{instance_id_, sample, ok, error};
    PostMessageW(target, WM_APP_SAMPLE, 0, reinterpret_cast<LPARAM>(notice));
  }).detach();
}

bool Session::sample_host(HostSample* sample, std::string* error) {
  // Sampled every 2 s: log only every 15th sample and every failure, otherwise
  // the log drowns out everything else.
  static thread_local int sample_counter = 0;
  const bool verbose = (++sample_counter % 15) == 0;
  auto aux = ensure_aux();
  if (!aux) {
    log_msg("session[%s] sample_host: no aux session (%s)", instance_id_.c_str(), aux_error_.c_str());
    if (error) *error = aux_error_.empty() ? "未连接" : aux_error_;
    return false;
  }
  std::string output;
  const int64_t started = now_millis();
  if (!aux->exec(MonitorParser::sample_command(), &output, error, 8000)) {
    log_msg("session[%s] sample_host failed: %s", instance_id_.c_str(), error ? error->c_str() : "?");
    return false;
  }
  sample->latency_ms = static_cast<int>(now_millis() - started);

  CpuTimes cpu;
  uint64_t mem_total = 0, mem_available = 0, swap_total = 0, swap_free = 0;
  NetCounters net;
  uint64_t disk_total = 0, disk_used = 0;
  double load1 = 0, load5 = 0, load15 = 0;

  std::string section, cpu_line, mem_block, net_block, df_block, up_line, load_line, proc_line,
      os_block, ip_line, host_line, disk_block, ps_block;
  size_t cursor = 0;
  while (cursor <= output.size()) {
    const size_t end = output.find('\n', cursor);
    std::string line =
        output.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (!line.empty() && line.front() == '#') {
      section = line.substr(1);
    } else if (section == "CPU") {
      cpu_line += line + "\n";
    } else if (section == "MEM") {
      mem_block += line + "\n";
    } else if (section == "NET") {
      net_block += line + "\n";
    } else if (section == "DF") {
      df_block += line + "\n";
    } else if (section == "UP") {
      if (up_line.empty()) up_line = line;
    } else if (section == "LOAD") {
      load_line = line;
    } else if (section == "PROC") {
      proc_line = line;
    } else if (section == "OS") {
      os_block += line + "\n";
    } else if (section == "IP") {
      if (ip_line.empty()) ip_line = line;
    } else if (section == "HOST") {
      if (host_line.empty()) host_line = line;
    } else if (section == "DISK") {
      disk_block += line + "\n";
    } else if (section == "PS") {
      ps_block += line + "\n";
    }
    if (end == std::string::npos) break;
    cursor = end + 1;
  }

  MonitorParser::parse_cpu(cpu_line, &cpu);
  MonitorParser::parse_meminfo(mem_block, &mem_total, &mem_available, &swap_total, &swap_free);
  MonitorParser::parse_netdev(net_block, &net);
  MonitorParser::parse_df(df_block, &disk_total, &disk_used);
  MonitorParser::parse_uptime_text(up_line, sample->uptime, sizeof(sample->uptime));
  MonitorParser::parse_loadavg(load_line, &load1, &load5, &load15);
  MonitorParser::parse_os_release_text(os_block, sample->os_name, sizeof(sample->os_name));
  MonitorParser::parse_ip(ip_line, sample->ip, sizeof(sample->ip));
  if (!host_line.empty() && host_line != "-") {
    std::snprintf(sample->hostname, sizeof(sample->hostname), "%s", host_line.c_str());
  }
  sample->disk_count = static_cast<uint8_t>(
      MonitorParser::parse_disk_table(disk_block, sample->disks, 12));
  sample->process_count = static_cast<uint8_t>(
      MonitorParser::parse_processes(ps_block, sample->processes, 5));
  if (verbose) {
    log_msg("session[%s] sample: cpu=%.0f%% mem=%.0f%% disks=%d procs=%d ip=%s latency=%dms",
            instance_id_.c_str(), sample->cpu_percent, sample->mem_percent, sample->disk_count,
            sample->process_count, sample->ip, sample->latency_ms);
  }

  sample->mem_total = mem_total;
  sample->mem_used = mem_total > mem_available ? mem_total - mem_available : 0;
  sample->swap_total = swap_total;
  sample->swap_used = swap_total > swap_free ? swap_total - swap_free : 0;
  sample->disk_total = disk_total;
  sample->disk_used = disk_used;
  sample->load1 = load1;
  sample->load5 = load5;
  sample->load15 = load15;
  sample->process_total = std::atoi(proc_line.c_str());

  MonitorParser::apply(&monitor_, cpu, net, now_millis(), sample);

  // Fixed-capacity ring: no reallocation, ~1 KB per sample, 240 samples max.
  if (history_.size() < history_.capacity()) {
    history_.push_back(*sample);
  } else {
    history_[history_next_] = *sample;
    history_next_ = (history_next_ + 1) % static_cast<uint32_t>(history_.capacity());
  }
  return true;
}

const HostSample& Session::history_at(size_t index) const {
  if (history_.size() < history_.capacity() || history_.empty()) {
    return history_[std::min(index, history_.size() - 1)];
  }
  return history_[(history_next_ + index) % history_.capacity()];
}

// ---------------------------------------------------------------- App

App& App::instance() {
  static App app;
  return app;
}

bool App::startup(std::string* error) {
  if (!Socket::startup(error)) return false;
  return config_.load(error);
}

void App::shutdown() {
  std::vector<std::shared_ptr<Session>> pending;
  pending.swap(sessions_);
  for (auto& session : pending) {
    std::thread([session = std::move(session)]() mutable {
      session->stop();
      session->wait_for_connect();
    }).detach();
  }
  config_.save();
}

Session* App::find_session(const std::string& server_id) {
  for (auto& session : sessions_) {
    if (session->id() == server_id) return session.get();
  }
  return nullptr;
}

Session* App::find_instance(const std::string& instance_id) {
  for (auto& session : sessions_) {
    if (session->instance_id() == instance_id) return session.get();
  }
  return nullptr;
}

void App::notify(Session* session, bool ok, const std::string& message) {
  HWND target = ui_window_;
  if (!target) return;
  auto* notice = new SessionNotice{session ? session->instance_id() : std::string(), message, ok};
  PostMessageW(target, WM_APP_SESSION, 0, reinterpret_cast<LPARAM>(notice));
}

std::shared_ptr<Session> App::start_session(const std::string& server_id, bool force_new) {
  if (!force_new) {
    if (Session* existing = find_session(server_id)) {
      if (existing->connected() || existing->phase() == Session::Phase::Pending) {
        // Already open or still connecting: hand back the same object.
        for (auto& session : sessions_) {
          if (session.get() == existing) return session;
        }
      }
    }
  }
  Server* server = config_.find_server(server_id);
  if (!server) return nullptr;

  log_msg("app: start_session %s (%s)", server_id.c_str(), server->label().c_str());
  auto session = std::make_shared<Session>(*server, server->id);
  sessions_.push_back(session);
  session->connect_async([this](Session* finished, bool ok, const std::string& message) {
    config_.touch_server(finished->id());
    notify(finished, ok, message);
  });
  return session;
}

void App::close_session(Session* session) {
  if (session) log_msg("app: close_session %s", session->instance_id().c_str());
  for (auto it = sessions_.begin(); it != sessions_.end(); ++it) {
    if (it->get() != session) continue;
    std::shared_ptr<Session> keep = std::move(*it);
    sessions_.erase(it);
    // Never stop or join network workers on the UI thread. The worker owns the
    // final release, after cancellation has made the socket/SSH path unwind.
    std::thread([keep = std::move(keep)]() mutable {
      keep->stop();
      keep->wait_for_connect();
    }).detach();
    return;
  }
}

HostKeyVerifier App::make_host_key_verifier(HWND owner) {
  return [this, owner](const HostKeyInfo& info, bool changed, std::string* error) {
    const KnownHost* known = config_.find_known_host(info.known_host, info.type);
    if (known && known->key_base64 == info.base64) return true;
    const bool mismatch = known != nullptr && known->key_base64 != info.base64;

    HostKeyRequest request;
    request.info = info;
    request.mismatch = mismatch;
    HWND target = owner ? owner : ui_window_;
    int answer = IDCANCEL;
    if (target && GetWindowThreadProcessId(target, nullptr) != GetCurrentThreadId()) {
      SendMessageW(target, WM_APP_HOSTKEY, 0, reinterpret_cast<LPARAM>(&request));
      answer = request.result;
    } else {
      answer = dialogs::show_host_key(target, info, mismatch);
    }
    if (answer != IDOK) {
      if (error) *error = "主机密钥未被接受";
      return false;
    }
    KnownHost entry;
    entry.host = info.known_host;
    entry.algorithm = info.type;
    entry.key_base64 = info.base64;
    config_.remember_host(entry);
    config_.save();
    return true;
  };
}

}  // namespace fsc

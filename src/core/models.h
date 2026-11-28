// Persisted entities: servers, proxies, quick commands, known hosts, samples.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/json.h"

namespace fsc {

struct Proxy {
  enum class Kind { None, Socks4, Socks5, Http };
  std::string id;
  std::string name;
  Kind kind = Kind::Socks5;
  std::string host;
  int port = 1080;
  std::string user;
  std::string password;
  bool remote_dns = true;

  std::string label() const;
  Json to_json() const;
  static Proxy from_json(const Json& json);
  static const char* kind_name(Kind kind);
  static Kind kind_from_name(const std::string& name);
};

struct Server {
  enum class Auth { Password, Key, Agent };
  std::string id;
  std::string name;
  std::string group;
  std::string host;
  int port = 22;
  std::string user;
  Auth auth = Auth::Password;
  std::string password;
  std::string key_path;
  std::string key_passphrase;
  std::string proxy_id;
  // Jump chain: "id1,id2,id3" means id1 -> id2 -> id3 -> this server
  // (empty = direct). Kept as a string so old configs stay readable.
  std::string parent_id;
  std::string encoding = "UTF-8";
  std::string terminal_type = "xterm-256color";
  std::string description;
  // Proxy declared inline by an imported ssh command (ProxyCommand); when set it
  // is created in the config on save. Empty otherwise.
  bool has_inline_proxy = false;
  Proxy inline_proxy;
  int64_t created_at = 0;
  int64_t last_used = 0;

  // Parsed jump chain ("a,b,c" -> {a,b,c}).
  std::vector<std::string> jump_ids() const;
  std::string label() const;
  std::string address() const;
  Json to_json() const;
  static Server from_json(const Json& json);
  static const char* auth_name(Auth auth);
  static Auth auth_from_name(const std::string& name);
};

struct QuickCommand {
  std::string id;
  std::string name;
  std::string command;
  std::string group = "default";
  bool send_enter = true;

  Json to_json() const;
  static QuickCommand from_json(const Json& json);
};

struct KnownHost {
  std::string host;      // "host" or "[host]:port"
  std::string algorithm;  // ssh-ed25519, rsa-sha2-256 ...
  std::string key_base64;

  Json to_json() const;
  static KnownHost from_json(const Json& json);
};

struct DiskEntry {
  char mount[48] = {};
  uint64_t total = 0;
  uint64_t available = 0;
};

struct ProcessEntry {
  char command[40] = {};
  float cpu = 0;
  float mem = 0;
};

struct HostSample {
  int64_t timestamp = 0;
  double cpu_percent = 0;
  double mem_percent = 0;
  double disk_percent = 0;
  double net_rx_kbps = 0;
  double net_tx_kbps = 0;
  uint64_t net_rx_bytes = 0;
  uint64_t net_tx_bytes = 0;
  double load1 = 0;
  double load5 = 0;
  double load15 = 0;
  int process_total = 0;
  uint64_t swap_total = 0;
  uint64_t swap_used = 0;
  uint64_t mem_total = 0;
  uint64_t mem_used = 0;
  uint64_t disk_total = 0;
  uint64_t disk_used = 0;
  char uptime[40] = {};
  char hostname[64] = {};
  char os_name[64] = {};
  char ip[48] = {};
  int latency_ms = -1;          // round trip of the sampling command
  uint8_t disk_count = 0;
  DiskEntry disks[12];          // fixed capacity: no heap churn per sample
  uint8_t process_count = 0;
  ProcessEntry processes[5];
};

std::string generate_id();
int64_t now_millis();
std::string format_bytes(uint64_t bytes);

}  // namespace fsc

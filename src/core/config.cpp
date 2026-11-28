#include <vector>
#include "core/config.h"

#include <algorithm>
#include <cstdlib>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "crypto/base64.h"
#include "crypto/fs_crypto.h"
#include "core/paths.h"
#include "core/secret.h"

namespace fsc {
namespace {

bool read_json(const std::string& path, Json& out) {
  const std::string text = read_text_file(path);
  if (text.empty()) return false;
  return Json::parse(text, out, nullptr);
}

}  // namespace

bool ensure_directory(const std::string& path) {
  if (path.empty()) return false;
  std::string partial;
  partial.reserve(path.size());
  for (size_t i = 0; i <= path.size(); ++i) {
    const bool boundary = i == path.size() || path[i] == '\\' || path[i] == '/';
    if (boundary && !partial.empty() && partial.back() != ':') {
      if (!CreateDirectoryW(wide_from_utf8(partial).c_str(), nullptr) &&
          GetLastError() != ERROR_ALREADY_EXISTS) {
        return false;
      }
    }
    if (i < path.size()) partial.push_back(path[i]);
  }
  return true;
}

bool file_exists(const std::string& path) {
  const DWORD attributes = GetFileAttributesW(wide_from_utf8(path).c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

std::vector<std::string> list_directory(const std::string& path) {
  std::vector<std::string> entries;
  const std::wstring pattern = wide_from_utf8(path) + L"\\*";
  WIN32_FIND_DATAW data;
  HANDLE handle = FindFirstFileW(pattern.c_str(), &data);
  if (handle == INVALID_HANDLE_VALUE) return entries;
  do {
    const std::wstring name = data.cFileName;
    if (name == L"." || name == L"..") continue;
    entries.push_back(utf8_from_wide(name));
  } while (FindNextFileW(handle, &data));
  FindClose(handle);
  std::sort(entries.begin(), entries.end());
  return entries;
}

// ---------------------------------------------------------------- UiSettings

Json UiSettings::to_json() const {
  Json json = Json::object();
  json["font_size"] = font_size;
  json["font_face"] = font_face;
  json["theme"] = theme;
  json["show_monitor"] = show_monitor;
  json["window_x"] = window_x;
  json["window_y"] = window_y;
  json["window_w"] = window_w;
  json["window_h"] = window_h;
  json["splitter_left"] = splitter_left;
  json["splitter_files"] = splitter_files;
  json["monitor_height"] = monitor_height;
  json["download_dir"] = download_dir;
  json["upload_dir"] = upload_dir;
  Json history = Json::array();
  for (const auto& entry : command_history) history.push_back(entry);
  json["command_history"] = history;
  Json tabs = Json::array();
  for (const auto& entry : open_tabs) tabs.push_back(entry);
  json["open_tabs"] = tabs;
  return json;
}

void UiSettings::apply(const Json& json) {
  font_size = static_cast<int>(json["font_size"].as_int(font_size));
  font_face = json["font_face"].as_string(font_face);
  theme = json["theme"].as_string(theme);
  show_monitor = json["show_monitor"].as_bool(show_monitor);
  window_x = static_cast<int>(json["window_x"].as_int(window_x));
  window_y = static_cast<int>(json["window_y"].as_int(window_y));
  window_w = static_cast<int>(json["window_w"].as_int(window_w));
  window_h = static_cast<int>(json["window_h"].as_int(window_h));
  splitter_left = static_cast<int>(json["splitter_left"].as_int(splitter_left));
  splitter_files = static_cast<int>(json["splitter_files"].as_int(splitter_files));
  monitor_height = static_cast<int>(json["monitor_height"].as_int(monitor_height));
  download_dir = json["download_dir"].as_string();
  upload_dir = json["upload_dir"].as_string();
  command_history.clear();
  for (const auto& entry : json["command_history"].elements()) {
    command_history.push_back(entry.as_string());
  }
  open_tabs.clear();
  for (const auto& entry : json["open_tabs"].elements()) open_tabs.push_back(entry.as_string());
}

// ---------------------------------------------------------------- Config

std::string Config::base_dir() const {
  // Default is <exe dir>\data (portable); see core/paths.h for the fallback.
  return base_.empty() ? paths::data_dir() : base_;
}

std::string Config::servers_path() const { return base_dir() + "\\servers.json"; }
std::string Config::settings_path() const { return base_dir() + "\\settings.json"; }
std::string Config::known_hosts_path() const { return base_dir() + "\\known_hosts.json"; }

bool Config::load(std::string* error) {
  ensure_directory(base_dir());

  Json servers;
  if (read_json(servers_path(), servers)) {
    servers_.clear();
    for (const auto& entry : servers["servers"].elements()) {
      Server server = Server::from_json(entry);
      server.password = secrets_.open(server.password);
      server.key_passphrase = secrets_.open(server.key_passphrase);
      servers_.push_back(server);
    }
    proxies_.clear();
    for (const auto& entry : servers["proxies"].elements()) {
      proxies_.push_back(Proxy::from_json(entry));
    }
    quick_commands_.clear();
    for (const auto& entry : servers["quick_commands"].elements()) {
      quick_commands_.push_back(QuickCommand::from_json(entry));
    }
    if (quick_commands_.empty()) {
      QuickCommand sample;
      sample.name = "Sample: disk usage";
      sample.command = "df -h";
      quick_commands_.push_back(sample);
    }
  }

  Json settings;
  if (read_json(settings_path(), settings)) ui_.apply(settings["ui"]);

  Json hosts;
  if (read_json(known_hosts_path(), hosts)) {
    known_hosts_.clear();
    for (const auto& entry : hosts["host_list"].elements()) {
      known_hosts_.push_back(KnownHost::from_json(entry));
    }
  }

  if (ui_.download_dir.empty()) {
    const char* profile = getenv("USERPROFILE");
    ui_.download_dir = std::string(profile ? profile : ".") + "\\Downloads\\fsc";
  }
  if (error) error->clear();
  return true;
}

bool Config::save(std::string* error) const {
  ensure_directory(base_dir());
  Json root = Json::object();
  Json servers = Json::array();
  for (const auto& server : servers_) {
    Json entry = server.to_json();
    entry["password"] = secrets_.seal(server.password);
    entry["key_passphrase"] = secrets_.seal(server.key_passphrase);
    servers.push_back(entry);
  }
  root["servers"] = servers;
  Json proxies = Json::array();
  for (const auto& proxy : proxies_) proxies.push_back(proxy.to_json());
  root["proxies"] = proxies;
  Json commands = Json::array();
  for (const auto& command : quick_commands_) commands.push_back(command.to_json());
  root["quick_commands"] = commands;
  if (!write_text_file(servers_path(), root.dump(2))) {
    if (error) *error = "cannot write " + servers_path();
    return false;
  }

  Json settings = Json::object();
  settings["ui"] = ui_.to_json();
  if (!write_text_file(settings_path(), settings.dump(2))) {
    if (error) *error = "cannot write " + settings_path();
    return false;
  }

  Json hosts = Json::object();
  Json host_list = Json::array();
  for (const auto& host : known_hosts_) host_list.push_back(host.to_json());
  hosts["host_list"] = host_list;
  write_text_file(known_hosts_path(), hosts.dump(2));
  if (error) error->clear();
  return true;
}

Server* Config::find_server(const std::string& id) {
  for (auto& server : servers_) {
    if (server.id == id) return &server;
  }
  return nullptr;
}

const Server* Config::find_server(const std::string& id) const {
  for (const auto& server : servers_) {
    if (server.id == id) return &server;
  }
  return nullptr;
}

Proxy* Config::find_proxy(const std::string& id) {
  for (auto& proxy : proxies_) {
    if (proxy.id == id) return &proxy;
  }
  return nullptr;
}

const Proxy* Config::find_proxy(const std::string& id) const {
  for (const auto& proxy : proxies_) {
    if (proxy.id == id) return &proxy;
  }
  return nullptr;
}

void Config::upsert_server(const Server& server) {
  for (auto& existing : servers_) {
    if (existing.id == server.id) {
      existing = server;
      return;
    }
  }
  servers_.push_back(server);
}

void Config::remove_server(const std::string& id) {
  servers_.erase(std::remove_if(servers_.begin(), servers_.end(),
                                [&](const Server& server) { return server.id == id; }),
                 servers_.end());
}

void Config::touch_server(const std::string& id) {
  if (Server* server = find_server(id)) server->last_used = now_millis();
}

namespace {

bool same_key_family(const std::string& left, const std::string& right) {
  if (left == right) return true;
  // RSA keys are advertised under several names depending on the signature
  // algorithm the client negotiated.
  const bool left_rsa = left == "ssh-rsa" || left.rfind("rsa-sha2-", 0) == 0;
  const bool right_rsa = right == "ssh-rsa" || right.rfind("rsa-sha2-", 0) == 0;
  return left_rsa && right_rsa;
}

}  // namespace

const KnownHost* Config::find_known_host(const std::string& host,
                                         const std::string& algorithm) const {
  for (const auto& entry : known_hosts_) {
    if (entry.host == host && same_key_family(entry.algorithm, algorithm)) return &entry;
  }
  return nullptr;
}

const KnownHost* Config::find_known_host(const std::string& host) const {
  for (const auto& entry : known_hosts_) {
    if (entry.host == host) return &entry;
  }
  return nullptr;
}

void Config::remember_host(const KnownHost& host) {
  for (auto& entry : known_hosts_) {
    if (entry.host == host.host && same_key_family(entry.algorithm, host.algorithm)) {
      entry = host;
      return;
    }
  }
  known_hosts_.push_back(host);
}

std::string Config::detect_finalshell_dir() {
  // Registry: HKCU\Software\finalshell -> install dir
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\finalshell", 0, KEY_READ, &key) ==
      ERROR_SUCCESS) {
    wchar_t buffer[MAX_PATH * 2] = {};
    DWORD size = sizeof(buffer) - sizeof(wchar_t);
    DWORD type = 0;
    if (RegQueryValueExW(key, nullptr, nullptr, &type, reinterpret_cast<LPBYTE>(buffer), &size) ==
            ERROR_SUCCESS &&
        type == REG_SZ) {
      RegCloseKey(key);
      const std::string dir = utf8_from_wide(buffer);
      if (file_exists(dir + "\\conn")) return dir;
    } else {
      RegCloseKey(key);
    }
  }
  for (const char* candidate : {"C:\\Program Files\\FinalShell", "C:\\Program Files (x86)\\FinalShell"}) {
    if (file_exists(std::string(candidate) + "\\conn")) return candidate;
  }
  // FinalShell's own roaming folder — unrelated to fsc's data dir.
  const char* roaming = std::getenv("APPDATA");
  const std::string appdata = std::string(roaming ? roaming : ".") + "\\finalshell";
  if (file_exists(appdata + "\\conn")) return appdata;
  return {};
}

Config::ImportResult Config::import_finalshell(const std::string& install_dir) {
  ImportResult result;
  const std::string conn_dir = install_dir + "\\conn";
  ensure_directory(base_dir());

  // Reuse proxy ids from the FinalShell config when present.
  Json finalshell_config;
  const bool has_config = read_json(install_dir + "\\config.json", finalshell_config);
  if (has_config) {
    for (const auto& entry : finalshell_config["proxy_list"].elements()) {
      Proxy proxy;
      proxy.name = entry["name"].as_string();
      const int type = static_cast<int>(entry["type"].as_int(100));
      proxy.kind = type == 101 ? Proxy::Kind::Http
                               : (type == 102 ? Proxy::Kind::Socks4 : Proxy::Kind::Socks5);
      proxy.host = entry["host"].as_string();
      proxy.port = static_cast<int>(entry["port"].as_int(1080));
      proxy.user = entry["user_name"].as_string();
      proxy.password = entry["password"].as_string();
      proxy.id = "fs-" + entry["id"].as_string();
      if (!proxy.host.empty() && !find_proxy(proxy.id)) proxies_.push_back(proxy);
    }
    for (const auto& entry : finalshell_config["secret_key_list"].elements()) {
      const std::string id = "fs-key-" + entry["id"].as_string();
      const std::string path = base_dir() + "\\keys\\" + id + ".pem";
      const std::string data = entry["key_data"].as_string();
      if (data.empty()) continue;
      std::vector<uint8_t> raw;
      if (!crypto::base64_decode(data, raw)) continue;
      ensure_directory(base_dir() + "\\keys");
      write_text_file(path, std::string(raw.begin(), raw.end()));
    }
    for (const auto& group : finalshell_config["quick_commands"].elements()) {
      for (const auto& entry : group["commands"].elements()) {
        QuickCommand command;
        command.name = entry["name"].as_string();
        command.command = entry["command"].as_string();
        command.group = group["name"].as_string("default");
        if (command.command.empty()) continue;
        quick_commands_.push_back(command);
      }
    }
  }

  // FinalShell's known hosts carry the same raw host key, so a host already
  // trusted there does not prompt again (the algorithm name may differ, the key
  // material is what we compare).
  Json known_hosts_file;
  if (read_json(install_dir + "\\knownhosts.json", known_hosts_file)) {
    for (const auto& entry : known_hosts_file["host_list"].elements()) {
      KnownHost host;
      host.host = entry["host"].as_string();
      host.algorithm = entry["type"].as_string();
      host.key_base64 = entry["key"].as_string();
      if (!host.host.empty() && !host.key_base64.empty()) remember_host(host);
    }
  }

  for (const auto& name : list_directory(conn_dir)) {
    if (name.size() < 20 || name.substr(name.size() - 20) != "_connect_config.json") continue;
    Json config;
    if (!read_json(conn_dir + "\\" + name, config)) {
      ++result.skipped;
      continue;
    }
    Server server;
    server.name = config["name"].as_string();
    server.host = config["host"].as_string();
    server.port = static_cast<int>(config["port"].as_int(22));
    server.user = config["user_name"].as_string("root");
    server.encoding = config["terminal_encoding"].as_string("UTF-8");
    server.description = config["description"].as_string();
    const std::string fs_id = config["id"].as_string();
    server.id = "fs-" + (fs_id.empty() ? generate_id() : fs_id);
    const int auth_type = static_cast<int>(config["authentication_type"].as_int(1));
    const std::string password = config["password"].as_string();
    if (auth_type == 2) {
      server.auth = Server::Auth::Key;
      const std::string key_id = config["secret_key_id"].as_string();
      if (!key_id.empty()) server.key_path = base_dir() + "\\keys\\fs-key-" + key_id + ".pem";
      server.key_passphrase = crypto::decode_password(password);
    } else {
      server.auth = Server::Auth::Password;
      server.password = crypto::decode_password(password);
    }
    const std::string proxy_id = config["proxy_id"].as_string();
    if (!proxy_id.empty() && proxy_id != "0") server.proxy_id = "fs-" + proxy_id;
    server.created_at = config["create_time"].as_int();
    server.last_used = config["access_time"].as_int();
    if (server.host.empty()) {
      ++result.skipped;
      continue;
    }
    if (find_server(server.id)) {
      ++result.skipped;
      continue;
    }
    servers_.push_back(server);
    ++result.imported;
    result.messages.push_back(server.label() + "  " + server.address());
  }
  return result;
}

}  // namespace fsc

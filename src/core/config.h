// Settings repository: JSON files under %APPDATA%\fsc, plus a FinalShell
// importer that reads <install>\conn\*_connect_config.json.
#pragma once

#include <string>
#include <vector>

#include "core/models.h"
#include "core/secret.h"

namespace fsc {

struct UiSettings {
  int font_size = 13;
  std::string font_face = "Consolas";
  std::string theme = "dark";
  bool show_monitor = true;
  int window_x = 100;
  int window_y = 60;
  int window_w = 1280;
  int window_h = 800;
  int splitter_left = 280;
  int splitter_files = 0;  // 0 = file panel hidden
  int monitor_height = 520;
  std::string download_dir;
  std::string upload_dir;
  std::vector<std::string> command_history;
  std::vector<std::string> open_tabs;

  Json to_json() const;
  void apply(const Json& json);
};

class Config {
 public:
  // Loads (creating defaults when absent) from %APPDATA%\fsc.
  bool load(std::string* error = nullptr);
  bool save(std::string* error = nullptr) const;

  std::string base_dir() const;
  std::string servers_path() const;
  std::string settings_path() const;
  std::string known_hosts_path() const;

  std::vector<Server>& servers() { return servers_; }
  const std::vector<Server>& servers() const { return servers_; }
  std::vector<Proxy>& proxies() { return proxies_; }
  const std::vector<Proxy>& proxies() const { return proxies_; }
  std::vector<QuickCommand>& quick_commands() { return quick_commands_; }
  const std::vector<QuickCommand>& quick_commands() const { return quick_commands_; }
  std::vector<KnownHost>& known_hosts() { return known_hosts_; }
  const std::vector<KnownHost>& known_hosts() const { return known_hosts_; }
  UiSettings& ui() { return ui_; }
  const UiSettings& ui() const { return ui_; }

  Server* find_server(const std::string& id);
  const Server* find_server(const std::string& id) const;
  Proxy* find_proxy(const std::string& id);
  const Proxy* find_proxy(const std::string& id) const;

  void upsert_server(const Server& server);
  void remove_server(const std::string& id);
  void touch_server(const std::string& id);

  // Known hosts are keyed by host + key algorithm: a server may present
  // several key types and FinalShell records each one separately.
  const KnownHost* find_known_host(const std::string& host, const std::string& algorithm) const;
  const KnownHost* find_known_host(const std::string& host) const;
  void remember_host(const KnownHost& host);

  // FinalShell interop -----------------------------------------------------
  struct ImportResult {
    int imported = 0;
    int skipped = 0;
    std::vector<std::string> messages;
  };
  // Reads a FinalShell install dir (the one containing conn/ and config.json)
  // and appends every usable connection.
  ImportResult import_finalshell(const std::string& install_dir);

  // Best-effort discovery of a local FinalShell installation.
  static std::string detect_finalshell_dir();

 private:
  std::string base_;
  mutable SecretStore secrets_;
  std::vector<Server> servers_;
  std::vector<Proxy> proxies_;
  std::vector<QuickCommand> quick_commands_;
  std::vector<KnownHost> known_hosts_;
  UiSettings ui_;
};

// Filesystem helpers used by the config layer and the UI.
bool ensure_directory(const std::string& path);
std::vector<std::string> list_directory(const std::string& path);
bool file_exists(const std::string& path);

}  // namespace fsc

#include <string>
#include <vector>
#include "core/models.h"

#include <chrono>
#include <cstdio>
#include <random>

namespace fsc {

std::string generate_id() {
  static std::mt19937_64 rng{std::random_device{}()};
  uint64_t value = rng();
  char buffer[24];
  std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(value));
  return buffer;
}

int64_t now_millis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::string format_bytes(uint64_t bytes) {
  static const char* units[] = {"B", "KB", "MB", "GB", "TB"};
  double value = static_cast<double>(bytes);
  int unit = 0;
  while (value >= 1024.0 && unit < 4) {
    value /= 1024.0;
    ++unit;
  }
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), unit == 0 ? "%.0f %s" : "%.1f %s", value, units[unit]);
  return buffer;
}

// ---------------------------------------------------------------- Proxy

const char* Proxy::kind_name(Kind kind) {
  switch (kind) {
    case Kind::Socks4: return "socks4";
    case Kind::Socks5: return "socks5";
    case Kind::Http: return "http";
    case Kind::None: break;
  }
  return "none";
}

Proxy::Kind Proxy::kind_from_name(const std::string& name) {
  if (name == "socks4") return Kind::Socks4;
  if (name == "http") return Kind::Http;
  if (name == "none") return Kind::None;
  return Kind::Socks5;
}

std::string Proxy::label() const {
  if (!name.empty()) return name;
  return host + ":" + std::to_string(port);
}

Json Proxy::to_json() const {
  Json json = Json::object();
  json["id"] = id;
  json["name"] = name;
  json["type"] = kind_name(kind);
  json["host"] = host;
  json["port"] = port;
  json["user"] = user;
  json["password"] = password;
  json["remote_dns"] = remote_dns;
  return json;
}

Proxy Proxy::from_json(const Json& json) {
  Proxy proxy;
  proxy.id = json["id"].as_string();
  proxy.name = json["name"].as_string();
  proxy.kind = kind_from_name(json["type"].as_string("socks5"));
  proxy.host = json["host"].as_string();
  proxy.port = static_cast<int>(json["port"].as_int(1080));
  proxy.user = json["user"].as_string();
  proxy.password = json["password"].as_string();
  proxy.remote_dns = json["remote_dns"].as_bool(true);
  if (proxy.id.empty()) proxy.id = generate_id();
  return proxy;
}

// ---------------------------------------------------------------- Server

const char* Server::auth_name(Auth auth) {
  switch (auth) {
    case Auth::Password: return "password";
    case Auth::Key: return "key";
    case Auth::Agent: return "agent";
  }
  return "password";
}

Server::Auth Server::auth_from_name(const std::string& name) {
  if (name == "key") return Auth::Key;
  if (name == "agent") return Auth::Agent;
  return Auth::Password;
}

std::string Server::label() const {
  if (!name.empty()) return name;
  if (!host.empty()) return host;
  return "(unnamed)";
}

std::string Server::address() const {
  return user + "@" + host + ":" + std::to_string(port);
}

std::vector<std::string> Server::jump_ids() const {
  std::vector<std::string> ids;
  std::string current;
  for (char ch : parent_id) {
    if (ch == ',' || ch == '>' || ch == ';') {
      if (!current.empty()) ids.push_back(current);
      current.clear();
    } else if (ch != ' ') {
      current.push_back(ch);
    }
  }
  if (!current.empty()) ids.push_back(current);
  return ids;
}

Json Server::to_json() const {
  Json json = Json::object();
  json["id"] = id;
  json["name"] = name;
  json["group"] = group;
  json["host"] = host;
  json["port"] = port;
  json["user"] = user;
  json["auth"] = auth_name(auth);
  json["password"] = password;
  json["key_path"] = key_path;
  json["key_passphrase"] = key_passphrase;
  json["proxy_id"] = proxy_id;
  json["parent_id"] = parent_id;
  json["encoding"] = encoding;
  json["terminal_type"] = terminal_type;
  json["description"] = description;
  if (has_inline_proxy) json["inline_proxy"] = inline_proxy.to_json();
  json["created_at"] = created_at;
  json["last_used"] = last_used;
  return json;
}

Server Server::from_json(const Json& json) {
  Server server;
  server.id = json["id"].as_string();
  server.name = json["name"].as_string();
  server.group = json["group"].as_string();
  server.host = json["host"].as_string();
  server.port = static_cast<int>(json["port"].as_int(22));
  server.user = json["user"].as_string("root");
  server.auth = auth_from_name(json["auth"].as_string("password"));
  server.password = json["password"].as_string();
  server.key_path = json["key_path"].as_string();
  server.key_passphrase = json["key_passphrase"].as_string();
  server.proxy_id = json["proxy_id"].as_string();
  server.parent_id = json["parent_id"].as_string();
  server.encoding = json["encoding"].as_string("UTF-8");
  server.terminal_type = json["terminal_type"].as_string("xterm-256color");
  server.description = json["description"].as_string();
  if (json.has("inline_proxy")) {
    server.has_inline_proxy = true;
    server.inline_proxy = Proxy::from_json(json["inline_proxy"]);
  }
  server.created_at = json["created_at"].as_int();
  server.last_used = json["last_used"].as_int();
  if (server.id.empty()) server.id = generate_id();
  if (server.port <= 0 || server.port > 65535) server.port = 22;
  return server;
}

// ---------------------------------------------------------------- QuickCommand

Json QuickCommand::to_json() const {
  Json json = Json::object();
  json["id"] = id;
  json["name"] = name;
  json["command"] = command;
  json["group"] = group;
  json["send_enter"] = send_enter;
  return json;
}

QuickCommand QuickCommand::from_json(const Json& json) {
  QuickCommand command;
  command.id = json["id"].as_string();
  command.name = json["name"].as_string();
  command.command = json["command"].as_string();
  command.group = json["group"].as_string("default");
  command.send_enter = json["send_enter"].as_bool(true);
  if (command.id.empty()) command.id = generate_id();
  return command;
}

// ---------------------------------------------------------------- KnownHost

Json KnownHost::to_json() const {
  Json json = Json::object();
  json["host"] = host;
  json["type"] = algorithm;
  json["key"] = key_base64;
  return json;
}

KnownHost KnownHost::from_json(const Json& json) {
  KnownHost host;
  host.host = json["host"].as_string();
  host.algorithm = json["type"].as_string();
  host.key_base64 = json["key"].as_string();
  return host;
}

}  // namespace fsc

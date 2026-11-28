#include <vector>
#include "core/ssh_command.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstdlib>

namespace fsc {
namespace {

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return text;
}

bool starts_with(const std::string& text, const char* prefix) {
  return text.rfind(prefix, 0) == 0;
}

std::string trim(const std::string& text) {
  size_t begin = 0;
  size_t end = text.size();
  while (begin < end && (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r' ||
                         text[begin] == '\n')) {
    ++begin;
  }
  while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r' ||
                         text[end - 1] == '\n')) {
    --end;
  }
  return text.substr(begin, end - begin);
}

// Splits respecting double quotes and single quotes; removes the quotes.
std::vector<std::string> split_arguments(const std::string& command) {
  std::vector<std::string> tokens;
  std::string current;
  bool in_single = false;
  bool in_double = false;
  bool has_token = false;
  for (char ch : command) {
    if (ch == '"' && !in_single) {
      in_double = !in_double;
      has_token = true;
      continue;
    }
    if (ch == '\'' && !in_double) {
      in_single = !in_single;
      has_token = true;
      continue;
    }
    if (!in_single && !in_double && (ch == ' ' || ch == '\t')) {
      if (has_token) {
        tokens.push_back(current);
        current.clear();
        has_token = false;
      }
      continue;
    }
    current.push_back(ch);
    has_token = true;
  }
  if (has_token) tokens.push_back(current);
  return tokens;
}

// ProxyCommand="nc -X 5 -x 127.0.0.1:10808 %h %p" -> socks5 127.0.0.1 10808
// The address is the first "-x <host:port>" argument; "-X 4|5" selects the
// SOCKS version, "-H"/http variants are treated as HTTP CONNECT.
bool parse_proxy_command(const std::string& value, Proxy* proxy) {
  const std::string text = lower(value);
  bool socks4 = false;
  // SOCKS version hint, e.g. "nc -X 5" / "nc -X4".
  for (size_t i = 0; i + 2 < text.size(); ++i) {
    if (text[i] == '-' && text[i + 1] == 'x' && (i + 2 >= text.size() || !std::isdigit(
            static_cast<unsigned char>(text[i + 2])))) {
      size_t j = i + 2;
      while (j < text.size() && (text[j] == ' ' || text[j] == '	')) ++j;
      if (j < text.size() && text[j] == '4') socks4 = true;
    }
  }

  // Collect every "-x <token>" and keep the one that looks like host:port.
  std::string address;
  for (size_t i = 0; i + 1 < text.size(); ++i) {
    if (text[i] != '-' || text[i + 1] != 'x') continue;
    size_t start = i + 2;
    if (start < text.size() && std::isdigit(static_cast<unsigned char>(text[start]))) continue;
    while (start < text.size() && (text[start] == ' ' || text[start] == '	')) ++start;
    size_t end = start;
    while (end < text.size() && text[end] != ' ' && text[end] != '	') ++end;
    const std::string candidate = value.substr(start, end - start);
    if (candidate.find(':') != std::string::npos) {
      address = candidate;
      break;
    }
  }
  if (address.empty()) return false;

  const size_t colon = address.find_last_of(':');
  const std::string host = address.substr(0, colon);
  const int port = std::atoi(address.c_str() + colon + 1);
  if (host.empty() || port <= 0) return false;
  proxy->host = host;
  proxy->port = port;
  proxy->kind = socks4 ? Proxy::Kind::Socks4 : Proxy::Kind::Socks5;
  proxy->name = "来自 SSH 命令";
  return true;
}

}  // namespace

SshCommandParse parse_ssh_command(const std::string& command) {
  SshCommandParse result;
  const std::string text = trim(command);
  if (text.empty()) {
    result.error = "命令为空";
    return result;
  }

  std::vector<std::string> tokens = split_arguments(text);
  if (tokens.empty()) {
    result.error = "命令为空";
    return result;
  }

  // Drop a leading ssh / ssh.exe / full path to ssh.
  const std::string first = lower(tokens.front());
  const bool looks_like_ssh = first == "ssh" || first == "ssh.exe" ||
                              (first.size() > 4 && first.compare(first.size() - 4, 4, "ssh") == 0 &&
                               first.find('\\') != std::string::npos);
  if (looks_like_ssh) tokens.erase(tokens.begin());

  std::string user;
  int port = 0;
  std::string identity;
  std::string jump;
  std::string destination;
  Proxy proxy;
  bool have_proxy = false;

  for (size_t i = 0; i < tokens.size(); ++i) {
    const std::string& token = tokens[i];
    auto next = [&](const char* what) -> std::string {
      if (i + 1 >= tokens.size()) {
        result.error = std::string("缺少 ") + what + " 的参数";
        return {};
      }
      return tokens[++i];
    };

    if (token == "--") {
      if (i + 1 < tokens.size()) destination = tokens[++i];
      break;
    }
    if (starts_with(token, "ssh://")) {
      destination = token;  // handled below with the URI form
      continue;
    }
    if (token == "-p") {
      port = std::atoi(next("端口").c_str());
      continue;
    }
    if (token == "-l") {
      user = next("用户名");
      continue;
    }
    if (token == "-i") {
      identity = next("私钥");
      continue;
    }
    if (token == "-J") {
      jump = next("跳板机");
      continue;
    }
    if (token == "-o" || starts_with(token, "-o")) {
      std::string option = token == "-o" ? next("选项") : token.substr(2);
      const size_t equals = option.find('=');
      if (equals != std::string::npos) {
        const std::string key = lower(trim(option.substr(0, equals)));
        const std::string value = trim(option.substr(equals + 1));
        if (key == "proxycommand" || key == "proxyjump") {
          if (key == "proxyjump") {
            jump = value;
          } else if (parse_proxy_command(value, &proxy)) {
            have_proxy = true;
          } else {
            result.warnings.push_back("无法识别的 ProxyCommand：" + value);
          }
        } else if (key == "port") {
          port = std::atoi(value.c_str());
        } else if (key == "user") {
          user = value;
        } else if (key == "identityfile") {
          identity = value;
        } else {
          result.warnings.push_back("已忽略选项 -o " + option);
        }
      }
      continue;
    }
    if (starts_with(token, "-L") || starts_with(token, "-R") || starts_with(token, "-D")) {
      result.warnings.push_back("端口转发参数 " + token + " 暂不支持，已忽略");
      if (token.size() == 2) ++i;  // skip its value
      continue;
    }
    if (token.size() > 1 && token[0] == '-') {
      // Harmless switches (-v -X -A -C -N -T -4 -6 -q -t).
      const char flag = token[1];
      if (flag == 'p' && token.size() > 2) {
        port = std::atoi(token.c_str() + 2);
      } else if (flag == 'l' && token.size() > 2) {
        user = token.substr(2);
      } else if (flag == 'i' && token.size() > 2) {
        identity = token.substr(2);
      } else if (flag != 'v' && flag != 'X' && flag != 'A' && flag != 'C' && flag != 'N' &&
                 flag != 'T' && flag != 'q' && flag != 't' && flag != '4' && flag != '6' &&
                 flag != 'x' && flag != 'Y' && flag != 'a' && flag != 'K' && flag != 'k' &&
                 flag != 's') {
        result.warnings.push_back("已忽略参数 " + token);
      }
      continue;
    }
    destination = token;
  }

  if (destination.empty()) {
    result.error = "没有找到主机，命令里需要一个 user@host";
    return result;
  }

  // URI form: ssh://user@host:port
  if (starts_with(destination, "ssh://")) {
    std::string rest = destination.substr(6);
    const size_t slash = rest.find('/');
    if (slash != std::string::npos) rest = rest.substr(0, slash);
    const size_t at = rest.find('@');
    if (at != std::string::npos) {
      user = rest.substr(0, at);
      rest = rest.substr(at + 1);
    }
    if (!rest.empty() && rest[0] == '[') {  // IPv6 literal
      const size_t close = rest.find(']');
      if (close != std::string::npos) {
        if (close + 2 < rest.size() && rest[close + 1] == ':') {
          port = std::atoi(rest.c_str() + close + 2);
        }
        rest = rest.substr(1, close - 1);
      }
    } else {
      const size_t colon = rest.find_last_of(':');
      if (colon != std::string::npos) {
        port = std::atoi(rest.c_str() + colon + 1);
        rest = rest.substr(0, colon);
      }
    }
    destination = rest;
  } else {
    const size_t at = destination.find('@');
    if (at != std::string::npos) {
      if (user.empty()) user = destination.substr(0, at);
      destination = destination.substr(at + 1);
    }
  }

  if (destination.empty()) {
    result.error = "主机名为空";
    return result;
  }

  Server& server = result.server;
  server.host = destination;
  server.port = port > 0 ? port : 22;
  server.user = user.empty() ? "root" : user;
  server.name = server.host;
  server.id = generate_id();
  server.created_at = now_millis();
  if (!identity.empty()) {
    server.auth = Server::Auth::Key;
    server.key_path = identity;
  }
  if (!jump.empty()) {
    // Store as a description hint; the real jump host is picked in the dialog.
    result.warnings.push_back("跳板机 " + jump + " 需要在对话框里选择对应连接");
    server.description = "跳板机: " + jump;
  }
  if (have_proxy) {
    proxy.id = generate_id();
    server.has_inline_proxy = true;
    server.inline_proxy = proxy;
  }
  if (server.port <= 0 || server.port > 65535) server.port = 22;
  return result;
}

}  // namespace fsc

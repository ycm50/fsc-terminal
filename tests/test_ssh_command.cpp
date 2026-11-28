// Parses representative ssh command lines and checks the resulting Server.
#include <cstdio>
#include <string>

#include "core/ssh_command.h"

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
  if (!condition) {
    std::printf("FAIL: %s\n", message);
    ++failures;
  }
}
}  // namespace

int main() {
  // Plain user@host
  {
    const auto parsed = fsc::parse_ssh_command("ssh root@1.2.3.4");
    expect(parsed.ok(), "simple command parses");
    expect(parsed.server.host == "1.2.3.4", "host");
    expect(parsed.server.user == "root", "user");
    expect(parsed.server.port == 22, "default port");
  }
  // Flags: -p -l -i
  {
    const auto parsed = fsc::parse_ssh_command("ssh -p 2222 -l ubuntu -i /home/me/.ssh/id_ed25519 10.0.0.5");
    expect(parsed.ok(), "flags parse");
    expect(parsed.server.port == 2222, "port flag");
    expect(parsed.server.user == "ubuntu", "user flag");
    expect(parsed.server.auth == fsc::Server::Auth::Key, "identity implies key auth");
    expect(parsed.server.key_path == "/home/me/.ssh/id_ed25519", "key path");
  }
  // URI form
  {
    const auto parsed = fsc::parse_ssh_command("ssh ssh://admin@example.com:2200");
    expect(parsed.ok(), "uri parses");
    expect(parsed.server.host == "example.com", "uri host");
    expect(parsed.server.user == "admin", "uri user");
    expect(parsed.server.port == 2200, "uri port");
  }
  // ProxyCommand -> socks5 proxy in extra
  {
    const auto parsed = fsc::parse_ssh_command(
        "ssh -o ProxyCommand=\"nc -X 5 -x 127.0.0.1:10808 %h %p\" root@10.9.9.9");
    expect(parsed.ok(), "proxycommand parses");
    expect(parsed.server.has_inline_proxy, "proxy captured");
    expect(parsed.server.inline_proxy.host == "127.0.0.1", "proxy host");
    expect(parsed.server.inline_proxy.port == 10808, "proxy port");
    expect(parsed.server.inline_proxy.kind == fsc::Proxy::Kind::Socks5, "proxy kind");
  }
  // -J jump host becomes a warning (needs a saved connection) but keeps the host
  {
    const auto parsed = fsc::parse_ssh_command("ssh -J bastion@jump.example.com root@target");
    expect(parsed.ok(), "jump parses");
    expect(parsed.server.host == "target", "jump keeps destination");
    expect(!parsed.warnings.empty(), "jump warns about selection");
  }
  // Errors
  {
    const auto parsed = fsc::parse_ssh_command("ssh");
    expect(!parsed.ok(), "empty command rejected");
  }
  {
    const auto parsed = fsc::parse_ssh_command("ssh -p 2222");
    expect(!parsed.ok(), "missing host rejected");
  }
  // Unknown flags are warnings, not errors
  {
    const auto parsed = fsc::parse_ssh_command("ssh -Y -A -o StrictHostKeyChecking=no root@host");
    expect(parsed.ok(), "unknown-but-harmless flags accepted");
    expect(parsed.server.host == "host", "host survives flags");
    expect(!parsed.warnings.empty(), "ignored option reported");
  }
  // Quoting with spaces in the key path
  {
    const auto parsed = fsc::parse_ssh_command("ssh -i \"C:\\Users\\me\\.ssh\\my key\" root@h");
    expect(parsed.ok(), "quoted key parses");
    expect(parsed.server.key_path == "C:\\Users\\me\\.ssh\\my key", "quoted key path");
  }

  if (failures == 0) {
    std::printf("test_ssh_command: all checks passed\n");
    return 0;
  }
  std::printf("test_ssh_command: %d failure(s)\n", failures);
  return 1;
}

// Live SSH/SFTP check. Skipped (exit 77) unless FSC_TEST_HOST is set, so the
// suite stays offline by default:
//   set FSC_TEST_HOST=... FSC_TEST_USER=... FSC_TEST_PASS=... [FSC_TEST_PORT=]
//   optional FSC_TEST_PROXY=socks5://127.0.0.1:10808
//   optional FSC_TEST_KEY=<pem> FSC_TEST_KEYPASS=<passphrase> (public key auth)
#include <cstdio>
#include <cstdlib>
#include <string>

#include "core/models.h"
#include "core/sftp.h"
#include "core/ssh.h"
#include "crypto/base64.h"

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
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char* host = std::getenv("FSC_TEST_HOST");
  if (!host || !*host) {
    std::printf("test_ssh: skipped (FSC_TEST_HOST not set)\n");
    return 77;
  }
  const char* user = std::getenv("FSC_TEST_USER");
  const char* password = std::getenv("FSC_TEST_PASS");
  const char* port_text = std::getenv("FSC_TEST_PORT");
  const char* proxy = std::getenv("FSC_TEST_PROXY");

  fsc::ConnectSpec spec;
  spec.host = host;
  spec.port = port_text ? std::atoi(port_text) : 22;
  spec.user = user ? user : "root";
  spec.password = password ? password : "";
  const char* key_path = std::getenv("FSC_TEST_KEY");
  const char* key_pass = std::getenv("FSC_TEST_KEYPASS");
  if (key_path && *key_path) {
    spec.auth = fsc::Server::Auth::Key;
    spec.key_path = key_path;
    spec.key_passphrase = key_pass ? key_pass : "";
  }
  if (proxy && *proxy) {
    const std::string text = proxy;
    const size_t scheme = text.find("://");
    spec.proxy_type = scheme == std::string::npos ? "socks5" : text.substr(0, scheme);
    const size_t colon = text.find_last_of(':');
    if (colon != std::string::npos) {
      spec.proxy_host = text.substr(scheme == std::string::npos ? 0 : scheme + 3,
                                    colon - (scheme == std::string::npos ? 0 : scheme + 3));
      spec.proxy_port = std::atoi(text.c_str() + colon + 1);
    }
  }

  // Optional jump host (single hop) to exercise the ProxyJump path.
  const char* jump_host = std::getenv("FSC_TEST_JUMP_HOST");
  if (jump_host && *jump_host) {
    fsc::Server hop;
    hop.host = jump_host;
    hop.port = std::atoi(std::getenv("FSC_TEST_JUMP_PORT") ? std::getenv("FSC_TEST_JUMP_PORT") : "22");
    hop.user = std::getenv("FSC_TEST_JUMP_USER") ? std::getenv("FSC_TEST_JUMP_USER") : "root";
    const char* jump_key = std::getenv("FSC_TEST_JUMP_KEY");
    if (jump_key && *jump_key) {
      hop.auth = fsc::Server::Auth::Key;
      hop.key_path = jump_key;
      hop.key_passphrase = std::getenv("FSC_TEST_JUMP_KEYPASS") ? std::getenv("FSC_TEST_JUMP_KEYPASS") : "";
    } else {
      hop.password = std::getenv("FSC_TEST_JUMP_PASS") ? std::getenv("FSC_TEST_JUMP_PASS") : "";
    }
    spec.jumps.push_back(fsc::ConnectSpec::JumpHop{hop, nullptr});
    std::printf("test_ssh: via jump host %s@%s:%d\n", hop.user.c_str(), hop.host.c_str(), hop.port);
  }

  std::string error;
  auto session = fsc::SshSession::open(
      spec, [](const fsc::HostKeyInfo& info, bool, std::string*) {
        std::printf("host key %s %s\n", info.type.c_str(), info.fingerprint.c_str());
        return true;
      },
      &error);
  expect(session != nullptr, "ssh connect");
  if (!session) {
    std::printf("test_ssh: %s\n", error.c_str());
    return 1;
  }
  std::printf("test_ssh: connected to %s (%s)\n", spec.label().c_str(),
              session->server_banner().c_str());

  std::string output;
  expect(session->exec("printf hello; uname -s", &output, &error, 10000), "exec command");
  expect(output.rfind("hello", 0) == 0, "exec output");
  std::printf("test_ssh: exec -> %s\n", output.c_str());

  auto sftp = std::make_shared<fsc::SftpClient>();
  expect(sftp->attach(session, &error), "sftp attach");
  std::string home;
  expect(sftp->home(&home, &error), "sftp home");
  std::printf("test_ssh: home -> %s\n", home.c_str());

  std::vector<fsc::RemoteEntry> entries;
  expect(sftp->list(home, entries, &error), "sftp list");
  std::printf("test_ssh: %zu entries in %s\n", entries.size(), home.c_str());

  sftp->detach();
  sftp.reset();
  session->close();
  session.reset();
  if (failures == 0) {
    std::printf("test_ssh: all checks passed\n");
    return 0;
  }
  std::printf("test_ssh: %d failure(s)\n", failures);
  return 1;
}

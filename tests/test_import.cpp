// End-to-end check of the FinalShell importer against a generated fixture
// that uses the real on-disk format (including the encrypted password blob).
#include <cstdio>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/paths.h"
#include "crypto/fs_crypto.h"
#include "crypto/base64.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
  if (!condition) {
    std::printf("FAIL: %s\n", message);
    ++failures;
  }
}

std::string temp_root() {
  char buffer[MAX_PATH];
  GetTempPathA(MAX_PATH, buffer);
  std::string root = std::string(buffer) + "fsc-import-test";
  CreateDirectoryA(root.c_str(), nullptr);
  return root;
}

void write_file(const std::string& path, const std::string& content) {
  FILE* file = fopen(path.c_str(), "wb");
  if (!file) return;
  fwrite(content.data(), 1, content.size(), file);
  fclose(file);
}

}  // namespace

int main() {
  const std::string root = temp_root();
  const std::string install = root + "\\fake-finalshell";
  CreateDirectoryA(install.c_str(), nullptr);
  CreateDirectoryA((install + "\\conn").c_str(), nullptr);

  // config.json with one proxy and one private key, like FinalShell writes.
  const std::string key_pem = "-----BEGIN OPENSSH PRIVATE KEY-----\ntest\n-----END OPENSSH PRIVATE KEY-----\n";
  const std::string key_blob =
      fsc::crypto::base64_encode(reinterpret_cast<const uint8_t*>(key_pem.data()), key_pem.size());
  const std::string config = std::string("{\"proxy_list\":[{\"id\":\"abc123\",\"name\":\"proxy\",") +
      "\"type\":100,\"host\":\"127.0.0.1\",\"port\":10808,\"user_name\":\"\",\"password\":\"\"}]," +
      "\"secret_key_list\":[{\"id\":\"key01\",\"name\":\"pubkey\",\"password\":\"\",\"key_data\":\"" +
      key_blob + "\"}]}";
  write_file(install + "\\config.json", config);

  // One password connection and one key connection.
  const std::string password_blob = fsc::crypto::encode_password("hunter2");
  const std::string password_conn =
      std::string("{\"id\":\"srv0001\",\"name\":\"测试机\",\"host\":\"10.0.0.5\",\"port\":2222,") +
      "\"user_name\":\"root\",\"authentication_type\":1,\"password\":\"" + password_blob +
      "\",\"proxy_id\":\"abc123\",\"terminal_encoding\":\"UTF-8\",\"description\":\"备注\"," +
      "\"create_time\":1700000000000,\"access_time\":1700000000001}";
  write_file(install + "\\conn\\srv0001_connect_config.json", password_conn);

  const std::string key_conn =
      std::string("{\"id\":\"srv0002\",\"name\":\"keybox\",\"host\":\"10.0.0.6\",\"port\":22,") +
      "\"user_name\":\"ubuntu\",\"authentication_type\":2,\"secret_key_id\":\"key01\"," +
      "\"password\":\"" + fsc::crypto::encode_password("pass-phrase") + "\",\"proxy_id\":\"0\"}";
  write_file(install + "\\conn\\srv0002_connect_config.json", key_conn);

  // Isolate the client's own storage (default is <exe dir>\data).
  fsc::paths::set_data_dir(root + "\\appdata\\fsc");

  fsc::Config client;
  expect(client.load(), "client config loads");
  const auto result = client.import_finalshell(install);
  expect(result.imported == 2, "two connections imported");
  expect(result.skipped == 0, "nothing skipped");
  expect(client.servers().size() == 2, "servers stored");

  const fsc::Server* first = nullptr;
  const fsc::Server* second = nullptr;
  for (const auto& server : client.servers()) {
    if (server.name == "测试机") first = &server;
    if (server.name == "keybox") second = &server;
  }
  expect(first != nullptr, "password server present");
  expect(second != nullptr, "key server present");
  if (first) {
    expect(first->password == "hunter2", "password decrypted");
    expect(first->port == 2222, "port imported");
    expect(first->proxy_id == "fs-abc123", "proxy id mapped");
    expect(client.find_proxy("fs-abc123") != nullptr, "proxy imported");
  }
  if (second) {
    expect(second->auth == fsc::Server::Auth::Key, "key auth imported");
    expect(second->key_passphrase == "pass-phrase", "key passphrase decrypted");
    expect(!second->key_path.empty(), "key path materialised");
    expect(fsc::file_exists(second->key_path), "private key written to disk");
    expect(second->proxy_id.empty(), "proxy 0 means direct");
  }

  // The same import must not duplicate entries.
  const auto again = client.import_finalshell(install);
  expect(again.imported == 0, "re-import adds nothing");
  expect(client.servers().size() == 2, "server count stable");

  if (failures == 0) {
    std::printf("test_import: all checks passed\n");
    return 0;
  }
  std::printf("test_import: %d failure(s)\n", failures);
  return 1;
}

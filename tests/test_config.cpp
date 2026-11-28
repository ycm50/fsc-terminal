#include <cstdio>
#include <cstdlib>
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "core/config.h"
#include "core/paths.h"

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
  if (!condition) {
    std::printf("FAIL: %s\n", message);
    ++failures;
  }
}
}  // namespace

namespace {

std::string temp_root() {
  char buffer[MAX_PATH];
  GetTempPathA(MAX_PATH, buffer);
  return std::string(buffer) + "fsc-config-test";
}

// Remove leftover state so every run starts from a clean profile.
void wipe(const std::string& path) {
  WIN32_FIND_DATAA data;
  HANDLE handle = FindFirstFileA((path + "\\*").c_str(), &data);
  if (handle != INVALID_HANDLE_VALUE) {
    do {
      const std::string name = data.cFileName;
      if (name == "." || name == "..") continue;
      const std::string child = path + "\\" + name;
      if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) wipe(child);
      else DeleteFileA(child.c_str());
    } while (FindNextFileA(handle, &data));
    FindClose(handle);
  }
  RemoveDirectoryA(path.c_str());
}

}  // namespace

int main() {
  // Point the data directory at a scratch folder so the test never touches the
  // real install; the default is <exe dir>\data (see core/paths.h).
  const std::string root = temp_root();
  wipe(root);
  CreateDirectoryA(root.c_str(), nullptr);
  fsc::paths::set_data_dir(root);

  fsc::Config config;
  expect(config.load(), "load creates defaults");
  expect(config.servers_path().find("fsc-config-test") != std::string::npos,
         "base dir honours the data directory");

  fsc::Server server;
  server.name = "unit";
  server.host = "127.0.0.1";
  server.port = 2222;
  server.user = "tester";
  server.password = "secret";
  config.upsert_server(server);
  expect(config.save(), "save");
  expect(config.load(), "reload");
  expect(config.servers().size() == 1, "server roundtrip");
  expect(config.servers()[0].password == "secret", "password roundtrip");

  fsc::Proxy proxy;
  proxy.host = "127.0.0.1";
  proxy.port = 10808;
  config.proxies().push_back(proxy);
  expect(config.save(), "save with proxy");
  expect(config.load(), "reload with proxy");
  expect(config.proxies().size() == 1, "proxy roundtrip");
  expect(config.proxies()[0].port == 10808, "proxy port roundtrip");

  if (failures == 0) {
    std::printf("test_config: all checks passed\n");
    return 0;
  }
  std::printf("test_config: %d failure(s)\n", failures);
  return 1;
}

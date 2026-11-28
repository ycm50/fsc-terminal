#include "core/paths.h"

#include <cstdlib>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace fsc::paths {
namespace {

std::string g_override;
std::string g_resolved;
bool g_resolved_ready = false;

std::string narrow(const std::wstring& text) {
  if (text.empty()) return {};
  const int needed = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                         static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<size_t>(needed), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), needed,
                      nullptr, nullptr);
  return out;
}

std::wstring widen(const std::string& text) {
  if (text.empty()) return {};
  const int needed = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                         static_cast<int>(text.size()), nullptr, 0);
  std::wstring out(static_cast<size_t>(needed), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), needed);
  return out;
}

bool directory_writable(const std::string& dir) {
  const std::wstring wide = widen(dir);
  if (wide.empty()) return false;
  const std::wstring probe = wide + L"\\.fsc-write-probe";
  HANDLE file = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  CloseHandle(file);
  return true;
}

void make_directory(const std::string& dir) {
  std::string partial;
  partial.reserve(dir.size());
  for (size_t i = 0; i <= dir.size(); ++i) {
    const bool boundary = i == dir.size() || dir[i] == '\\' || dir[i] == '/';
    if (boundary && !partial.empty() && partial.back() != ':') {
      CreateDirectoryW(widen(partial).c_str(), nullptr);
    }
    if (i < dir.size()) partial.push_back(dir[i]);
  }
}

std::string appdata_fallback() {
  const char* appdata = std::getenv("APPDATA");
  return std::string(appdata ? appdata : ".") + "\\fsc";
}

}  // namespace

std::string exe_dir() {
  wchar_t buffer[MAX_PATH] = {};
  const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
  if (length == 0) return {};
  std::wstring path(buffer, length);
  const size_t slash = path.find_last_of(L"\\/");
  if (slash == std::wstring::npos) return {};
  return narrow(path.substr(0, slash));
}

void set_data_dir(const std::string& dir) {
  g_override = dir;
  g_resolved.clear();
  g_resolved_ready = false;
}

const std::string& data_dir() {
  if (g_resolved_ready) return g_resolved;
  g_resolved_ready = true;

  if (!g_override.empty()) {
    g_resolved = g_override;
    make_directory(g_resolved);
    return g_resolved;
  }

  // Portable first: everything next to the executable.
  const std::string root = exe_dir();
  if (!root.empty() && directory_writable(root)) {
    const std::string candidate = root + "\\data";
    make_directory(candidate);
    if (directory_writable(candidate)) {
      g_resolved = candidate;
      return g_resolved;
    }
  }

  // Read-only install location: keep working via the roaming profile.
  g_resolved = appdata_fallback();
  make_directory(g_resolved);
  return g_resolved;
}

}  // namespace fsc::paths

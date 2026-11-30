// Typed-path handling for the file panels: quotes, separators, "~".
#include <cstdio>
#include <string>

#include "core/path_input.h"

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
  using fsc::normalize_path_input;
  using fsc::resolve_path_input;
  using fsc::strip_path_quotes;

  // ---- quotes -----------------------------------------------------------
  expect(strip_path_quotes("\"C:\\Program Files\"") == "C:\\Program Files",
         "double quotes are stripped");
  expect(strip_path_quotes("'/var/my dir'") == "/var/my dir", "single quotes are stripped");
  expect(strip_path_quotes("  \"/a b\"  ") == "/a b", "outer blanks are trimmed");
  expect(strip_path_quotes("\"/a\" ") == "/a", "quote then blank still works");
  expect(strip_path_quotes("\"unbalanced") == "\"unbalanced", "unbalanced quote is kept");
  expect(strip_path_quotes("") == "", "empty stays empty");
  expect(strip_path_quotes("C:\\a\"b") == "C:\\a\"b", "quote inside the name is kept");

  // ---- local normalisation ---------------------------------------------
  expect(normalize_path_input("\"C:/Program Files/\"", true) == "C:\\Program Files",
         "local: slash to backslash and trailing separator dropped");
  expect(normalize_path_input("C:", true) == "C:\\", "local: bare drive becomes root");
  expect(normalize_path_input("C:\\", true) == "C:\\", "local: drive root kept");
  expect(normalize_path_input("C:\\\\a\\\\\\b", true) == "C:\\a\\b",
         "local: repeated separators collapse");
  expect(normalize_path_input("\\\\server\\share\\dir", true) == "\\\\server\\share\\dir",
         "local: UNC head survives");
  expect(normalize_path_input("", true) == "", "local: empty means default view");

  // ---- remote normalisation --------------------------------------------
  expect(normalize_path_input("\"/var/log/\"", false) == "/var/log",
         "remote: quoted path with trailing slash");
  expect(normalize_path_input("//var///log", false) == "/var/log",
         "remote: repeated slashes collapse");
  expect(normalize_path_input("/", false) == "/", "remote: root stays root");
  expect(normalize_path_input("\"/opt/my app\"", false) == "/opt/my app",
         "remote: blanks inside quotes survive");

  // ---- "~" expansion ----------------------------------------------------
  expect(resolve_path_input("~", false, "/home/root") == "/home/root",
         "remote: ~ expands to the home directory");
  expect(resolve_path_input("~/logs", false, "/home/root") == "/home/root/logs",
         "remote: ~/x expands under home");
  expect(resolve_path_input("\"~/my logs/\"", false, "/home/root") == "/home/root/my logs",
         "remote: quoted ~/x expands too");
  expect(resolve_path_input("~", false, "") == "", "remote: unknown home stays empty");
  expect(resolve_path_input("~", true, "/home/root") == "~", "local: ~ is a file name");

  // ---- local resolve ----------------------------------------------------
  expect(resolve_path_input("  \"A:/Downloads/fsc-terminal/\"  ", true, "") ==
             "A:\\Downloads\\fsc-terminal",
         "local: quoted path is normalised end to end");

  if (failures == 0) {
    std::printf("test_path: all checks passed\n");
    return 0;
  }
  std::printf("test_path: %d failure(s)\n", failures);
  return 1;
}

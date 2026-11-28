#include <cstdio>
#include <string>

#include "core/json.h"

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
  fsc::Json root;
  std::string error;
  const std::string text =
      "{\"name\":\"\\u8521\\u4e91\",\"port\":36971,\"nested\":{\"a\":[1,2,3]},"
      "\"flag\":true,\"empty\":null}";
  expect(fsc::Json::parse(text, root, &error), "parse object");
  expect(root["name"].as_string() == "\xE8\x94\xA1\xE4\xBA\x91", "unicode escape decoded");
  expect(root["port"].as_int() == 36971, "integer roundtrip");
  expect(root["nested"]["a"].size() == 3, "nested array size");
  expect(root["nested"]["a"].at(2).as_int() == 3, "nested array value");
  expect(root["flag"].as_bool(), "bool value");
  expect(root["missing"].is_null(), "missing key yields null");
  expect(root["empty"].is_null(), "explicit null");

  const std::string dumped = root.dump(2);
  fsc::Json reparsed;
  expect(fsc::Json::parse(dumped, reparsed, &error), "re-parse dump");
  expect(reparsed.dump() == root.dump(), "dump is stable");

  fsc::Json bad;
  expect(!fsc::Json::parse("{\"a\":}", bad, &error), "rejects malformed json");

  if (failures == 0) {
    std::printf("test_json: all checks passed\n");
    return 0;
  }
  std::printf("test_json: %d failure(s)\n", failures);
  return 1;
}

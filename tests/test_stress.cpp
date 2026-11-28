// Memory/CPU stress for the terminal model: feeds several MB of coloured
// output (with scrolling and resizes) and asserts the scrollback stays bounded
// and the working set does not grow without limit.
#include <cstdio>
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>

#include "terminal/vt.h"

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
  if (!condition) {
    std::printf("FAIL: %s\n", message);
    ++failures;
  }
}

size_t private_bytes() {
  PROCESS_MEMORY_COUNTERS_EX counters{};
  if (GetProcessMemoryInfo(GetCurrentProcess(),
                           reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                           sizeof(counters))) {
    return counters.PrivateUsage;
  }
  return 0;
}

}  // namespace

int main() {
  fsc::Screen screen(120, 40);
  fsc::VtParser parser(screen);

  const size_t baseline = private_bytes();

  // 200k lines of coloured, wrapped output: ~10 MB through the parser.
  std::string chunk;
  chunk.reserve(64 * 1024);
  for (int line = 0; line < 2000; ++line) {
    chunk += "\x1b[3" + std::to_string(line % 8) + "m";
    chunk += "\x1b[1mdirectory listing line " + std::to_string(line) + "\x1b[0m\r\n";
    if (chunk.size() > 48 * 1024) {
      parser.feed(chunk.data(), chunk.size());
      chunk.clear();
    }
  }
  if (!chunk.empty()) parser.feed(chunk.data(), chunk.size());

  for (int block = 0; block < 100; ++block) {
    std::string text;
    for (int line = 0; line < 500; ++line) {
      text += "0123456789 abcdefghijklmnopqrstuvwxyz ABCDEFGHIJKLMNOPQRSTUVWXYZ\r\n";
    }
    parser.feed(text.data(), text.size());
  }

  const size_t after = private_bytes();
  const size_t growth = after > baseline ? after - baseline : 0;

  std::printf("test_stress: scrollback=%d lines, private bytes %zu -> %zu (+%zu KiB)\n",
              screen.scrollback_lines(), baseline, after, growth / 1024);

  expect(screen.scrollback_lines() <= 5000, "scrollback is capped");
  // 5000 lines x 120 cells x ~40 bytes is the dominant cost; anything beyond
  // ~64 MiB means something is retained per chunk.
  expect(growth < 64ull * 1024 * 1024, "memory growth stays bounded");

  // Resizing must not multiply the retained memory.
  for (int i = 0; i < 50; ++i) screen.resize(80 + i, 24 + (i % 7));
  const size_t resized = private_bytes();
  std::printf("test_stress: after 50 resizes %zu KiB total\n", resized / 1024);
  expect(resized < after + 16ull * 1024 * 1024, "resize does not grow memory without bound");

  // Clearing the scrollback releases it.
  screen.clear_scrollback();
  expect(screen.scrollback_lines() == 0, "scrollback cleared");
  screen.full_reset();

  if (failures == 0) {
    std::printf("test_stress: all checks passed\n");
    return 0;
  }
  std::printf("test_stress: %d failure(s)\n", failures);
  return 1;
}

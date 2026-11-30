// Feeds representative escape sequences through the parser and checks the
// resulting screen state.
#include <cstdio>
#include <string>

#include "terminal/paste.h"
#include "terminal/vt.h"

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
  if (!condition) {
    std::printf("FAIL: %s\n", message);
    ++failures;
  }
}

std::string row_text(const fsc::Screen& screen, int row) {
  std::string out;
  const fsc::Line& line = screen.line_at(screen.scrollback_lines() + row);
  for (const auto& cell : line) {
    if (cell.wide_tail()) continue;
    const uint32_t cp = cell.codepoint;
    if (cp < 0x80) out.push_back(static_cast<char>(cp));
    else out.push_back('?');
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}
}  // namespace

int main() {
  fsc::Screen screen(20, 6);
  fsc::VtParser parser(screen);

  parser.feed("hello", 5);
  expect(row_text(screen, 0) == "hello", "plain text");
  expect(screen.cursor_column() == 5, "cursor after text");

  parser.feed("\r\nworld", 7);
  expect(row_text(screen, 1) == "world", "crlf handling");

  // Cursor addressing + erase.
  parser.feed("\x1b[1;1H\x1b[2J", 10);
  expect(row_text(screen, 0).empty(), "erase display");
  parser.feed("\x1b[1;1Habc", 9);
  expect(row_text(screen, 0) == "abc", "write after erase");

  // Colour attributes.
  parser.feed("\x1b[31;1mred\x1b[0m", 14);
  const fsc::Line& line = screen.line_at(screen.scrollback_lines());
  expect(line[3].attr.fg.index == 1, "sgr red applied");
  expect(line[3].attr.bold(), "sgr bold applied");
  expect(!line[9].attr.bold(), "sgr reset");

  // Scroll region + insert lines.
  screen.full_reset();
  parser.feed("\x1b[2;4r", 6);
  expect(screen.top_margin() == 1 && screen.bottom_margin() == 3, "scroll region set");
  parser.feed("\x1b[r", 3);
  expect(screen.top_margin() == 0 && screen.bottom_margin() == 5, "scroll region reset");

  // Line wrap and scrolling into scrollback.
  screen.full_reset();
  for (int i = 0; i < 30; ++i) parser.feed("x\r\n", 3);
  expect(screen.scrollback_lines() > 0, "scrollback accumulates");

  // Alternate screen.
  screen.full_reset();
  parser.feed("primary", 7);
  parser.feed("\x1b[?1049h", 8);
  expect(screen.alternate_screen(), "alternate screen entered");
  expect(row_text(screen, 0).empty(), "alternate screen blank");
  parser.feed("\x1b[?1049l", 8);
  expect(!screen.alternate_screen(), "alternate screen left");
  expect(row_text(screen, 0) == "primary", "primary content restored");

  // Wide characters occupy two cells.
  screen.full_reset();
  parser.feed("\xe4\xb8\xad\xe6\x96\x87", 6);  // 中文
  expect(screen.cursor_column() == 4, "wide chars consume two cells");

  // Bracketed paste mode flag.
  parser.feed("\x1b[?2004h", 8);
  expect(screen.bracketed_paste(), "bracketed paste on");

  // Clipboard text -> bytes on paste. A plain paste must send one CR per line
  // break, otherwise the remote line discipline runs every line twice.
  expect(fsc::normalize_paste_text("a\r\nb", false) == "a\rb", "paste: CRLF collapses to CR");
  expect(fsc::normalize_paste_text("a\nb", false) == "a\rb", "paste: LF becomes CR");
  expect(fsc::normalize_paste_text("a\rb", false) == "a\rb", "paste: lone CR kept");
  expect(fsc::normalize_paste_text("a\r\n\r\n", false) == "a\r\r",
         "paste: blank line preserved");
  expect(fsc::normalize_paste_text("plain", false) == "plain", "paste: text untouched");
  expect(fsc::normalize_paste_text("", false).empty(), "paste: empty stays empty");
  // Bracketed paste hands the block to the application verbatim, so it keeps LF.
  expect(fsc::normalize_paste_text("a\r\nb", true) == "a\nb",
         "bracketed paste: CRLF collapses to LF");
  expect(fsc::normalize_paste_text("a\rb", true) == "a\nb", "bracketed paste: CR becomes LF");

  if (failures == 0) {
    std::printf("test_vt: all checks passed\n");
    return 0;
  }
  std::printf("test_vt: %d failure(s)\n", failures);
  return 1;
}

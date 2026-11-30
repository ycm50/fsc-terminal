// Clipboard text -> bytes for the remote side.
//
// Separate from TermView so the transformation can be unit tested: what a
// terminal sends on paste decides whether multi-line input runs once or twice.
#pragma once

#include <string>

namespace fsc {

// Converts CR / LF / CRLF in clipboard text to what the shell expects.
//
// Plain paste: a single CR, exactly what pressing Enter sends. Sending CRLF
// would make the remote line discipline treat one pasted line as two Enters.
// Bracketed paste: the block is handed to the application verbatim, so LF
// (what an editor buffers) is correct and CRLF is collapsed to one LF.
inline std::string normalize_paste_text(const std::string& text, bool bracketed) {
  const char line_break = bracketed ? '\n' : '\r';
  std::string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    const char ch = text[i];
    if (ch == '\r') {
      if (i + 1 < text.size() && text[i + 1] == '\n') ++i;  // CRLF -> one break
      out.push_back(line_break);
    } else if (ch == '\n') {
      out.push_back(line_break);
    } else {
      out.push_back(ch);
    }
  }
  return out;
}

}  // namespace fsc

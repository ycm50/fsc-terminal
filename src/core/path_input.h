// Turning what a user typed into a path the panel can navigate to.
//
// Header only and free of UI dependencies so the rules can be unit tested:
// getting "quoted path" handling wrong means "cannot open directory" for a path
// that is perfectly valid on the other side.
#pragma once

#include <string>

namespace fsc {

inline bool path_input_space(char ch) {
  return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

// Removes one wrapping pair of quotes ("..." or '...') and trims blanks.
//
// Only a *matching* pair is stripped, so an unbalanced quote stays in the name
// (a file really may be called "foo). Quotes inside the path are never touched:
// C:\a\'b'c is a legal Windows name.
inline std::string strip_path_quotes(const std::string& text) {
  size_t begin = 0;
  size_t end = text.size();
  while (begin < end && path_input_space(text[begin])) ++begin;
  while (end > begin && path_input_space(text[end - 1])) --end;
  std::string out = text.substr(begin, end - begin);
  while (out.size() >= 2) {
    const char first = out.front();
    const char last = out.back();
    if ((first == '"' && last == '"') || (first == '\'' && last == '\'')) {
      out = out.substr(1, out.size() - 2);
      // A quoted path may carry blanks on the inside of the quotes.
      size_t from = 0;
      size_t to = out.size();
      while (from < to && path_input_space(out[from])) ++from;
      while (to > from && path_input_space(out[to - 1])) --to;
      out = out.substr(from, to - from);
    } else {
      break;
    }
  }
  return out;
}

// Normalises a typed path for one side of the panel.
//
// local = true : forward slashes become backslashes, duplicated separators are
//                collapsed (keeping a UNC head), trailing separators are
//                dropped, and "A:" becomes "A:\".
// local = false: duplicated slashes are collapsed and a trailing slash is
//                dropped, except for the root "/".
//
// An empty result means "the default view" (drive list locally, home remotely).
inline std::string normalize_path_input(const std::string& text, bool local) {
  std::string out = strip_path_quotes(text);
  if (out.empty()) return out;

  if (local) {
    for (char& ch : out) {
      if (ch == '/') ch = '\\';
    }
    std::string collapsed;
    collapsed.reserve(out.size());
    for (size_t i = 0; i < out.size(); ++i) {
      const char ch = out[i];
      // Keep the leading pair of a UNC path (\\server\share); elsewhere a run
      // of separators collapses into one.
      if (ch == '\\' && !collapsed.empty() && collapsed.back() == '\\') {
        if (collapsed.size() != 1) continue;
      }
      collapsed.push_back(ch);
    }
    out.swap(collapsed);
    // Trailing separators only make sense for a drive or share root.
    while (out.size() > 3 && out.back() == '\\') out.pop_back();
    if (out.size() == 2 && out[1] == ':') out.push_back('\\');
    return out;
  }

  std::string collapsed;
  collapsed.reserve(out.size());
  for (char ch : out) {
    if (ch == '/' && !collapsed.empty() && collapsed.back() == '/') continue;
    collapsed.push_back(ch);
  }
  out.swap(collapsed);
  if (out.size() > 1 && out.back() == '/') out.pop_back();
  return out;
}

// Typed value -> path to navigate to. Adds the expansion each side needs:
// on the remote side "~" and "~/x" resolve against the remote home directory,
// which is only known once an SFTP listing has come back.
inline std::string resolve_path_input(const std::string& text, bool local,
                                      const std::string& home) {
  std::string out = strip_path_quotes(text);
  if (out.empty()) return out;
  if (!local) {
    if (out == "~") return home.empty() ? std::string() : normalize_path_input(home, false);
    if (out.rfind("~/", 0) == 0) {
      const std::string tail = normalize_path_input(out.substr(1), false);
      if (home.empty()) return tail;
      const std::string base = normalize_path_input(home, false);
      return base + tail;
    }
  }
  return normalize_path_input(out, local);
}

}  // namespace fsc

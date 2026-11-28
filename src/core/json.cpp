#include <string>
#include "core/json.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace fsc {

const Json Json::kNull;

Json Json::array() {
  Json value;
  value.type_ = Type::Array;
  return value;
}

Json Json::object() {
  Json value;
  value.type_ = Type::Object;
  return value;
}

const Json& Json::operator[](const std::string& key) const {
  for (const auto& item : items_) {
    if (item.first == key) return item.second;
  }
  return kNull;
}

Json& Json::operator[](const std::string& key) {
  if (type_ != Type::Object) {
    type_ = Type::Object;
    elements_.clear();
  }
  for (auto& item : items_) {
    if (item.first == key) return item.second;
  }
  items_.emplace_back(key, Json());
  return items_.back().second;
}

bool Json::has(const std::string& key) const {
  if (type_ != Type::Object) return false;
  for (const auto& item : items_) {
    if (item.first == key) return true;
  }
  return false;
}

void Json::erase(const std::string& key) {
  for (auto it = items_.begin(); it != items_.end(); ++it) {
    if (it->first == key) {
      items_.erase(it);
      return;
    }
  }
}

size_t Json::size() const {
  if (type_ == Type::Array) return elements_.size();
  if (type_ == Type::Object) return items_.size();
  return 0;
}

const Json& Json::at(size_t index) const {
  return index < elements_.size() ? elements_[index] : kNull;
}

void Json::push_back(Json value) {
  if (type_ != Type::Array) {
    type_ = Type::Array;
    items_.clear();
  }
  elements_.push_back(std::move(value));
}

namespace {

void escape_to(std::string& out, const std::string& text) {
  out.push_back('"');
  for (unsigned char ch : text) {
    switch (ch) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      default:
        if (ch < 0x20) {
          char buffer[8];
          std::snprintf(buffer, sizeof(buffer), "\\u%04x", ch);
          out += buffer;
        } else {
          out.push_back(static_cast<char>(ch));
        }
    }
  }
  out.push_back('"');
}

void dump_to(std::string& out, const Json& value, int indent, int depth) {
  const std::string pad = indent > 0 ? std::string(static_cast<size_t>(indent * depth), ' ') : "";
  const std::string pad_inner =
      indent > 0 ? std::string(static_cast<size_t>(indent * (depth + 1)), ' ') : "";
  switch (value.type()) {
    case Json::Type::Null: out += "null"; break;
    case Json::Type::Bool: out += value.as_bool() ? "true" : "false"; break;
    case Json::Type::Number: {
      const double number = value.as_number();
      if (number == std::floor(number) && std::fabs(number) < 1e15) {
        out += std::to_string(static_cast<int64_t>(number));
      } else {
        char buffer[40];
        std::snprintf(buffer, sizeof(buffer), "%.17g", number);
        out += buffer;
      }
      break;
    }
    case Json::Type::String: escape_to(out, value.as_string()); break;
    case Json::Type::Array: {
      if (value.elements().empty()) {
        out += "[]";
        break;
      }
      out += "[";
      bool first = true;
      for (const auto& element : value.elements()) {
        if (!first) out += ",";
        first = false;
        if (indent > 0) {
          out += "\n";
          out += pad_inner;
        }
        dump_to(out, element, indent, depth + 1);
      }
      if (indent > 0) {
        out += "\n";
        out += pad;
      }
      out += "]";
      break;
    }
    case Json::Type::Object: {
      if (value.items().empty()) {
        out += "{}";
        break;
      }
      out += "{";
      bool first = true;
      for (const auto& item : value.items()) {
        if (!first) out += ",";
        first = false;
        if (indent > 0) {
          out += "\n";
          out += pad_inner;
        }
        escape_to(out, item.first);
        out += indent > 0 ? ": " : ":";
        dump_to(out, item.second, indent, depth + 1);
      }
      if (indent > 0) {
        out += "\n";
        out += pad;
      }
      out += "}";
      break;
    }
  }
}

struct Parser {
  const std::string& text;
  size_t pos = 0;
  std::string error;

  explicit Parser(const std::string& source) : text(source) {}

  void skip_ws() {
    while (pos < text.size()) {
      const char ch = text[pos];
      if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') {
        ++pos;
      } else if (ch == '/' && pos + 1 < text.size() && text[pos + 1] == '/') {
        while (pos < text.size() && text[pos] != '\n') ++pos;
      } else {
        break;
      }
    }
  }

  bool fail(const std::string& message) {
    if (error.empty()) {
      error = message + " at offset " + std::to_string(pos);
    }
    return false;
  }

  bool parse_value(Json& out) {
    skip_ws();
    if (pos >= text.size()) return fail("unexpected end of input");
    const char ch = text[pos];
    switch (ch) {
      case '{': return parse_object(out);
      case '[': return parse_array(out);
      case '"': {
        std::string value;
        if (!parse_string(value)) return false;
        out = Json(value);
        return true;
      }
      case 't':
        if (text.compare(pos, 4, "true") == 0) {
          pos += 4;
          out = Json(true);
          return true;
        }
        return fail("invalid literal");
      case 'f':
        if (text.compare(pos, 5, "false") == 0) {
          pos += 5;
          out = Json(false);
          return true;
        }
        return fail("invalid literal");
      case 'n':
        if (text.compare(pos, 4, "null") == 0) {
          pos += 4;
          out = Json();
          return true;
        }
        return fail("invalid literal");
      default: return parse_number(out);
    }
  }

  bool parse_number(Json& out) {
    const size_t start = pos;
    if (pos < text.size() && (text[pos] == '-' || text[pos] == '+')) ++pos;
    while (pos < text.size() && (isdigit(static_cast<unsigned char>(text[pos])) || text[pos] == '.' ||
                                 text[pos] == 'e' || text[pos] == 'E' || text[pos] == '+' ||
                                 text[pos] == '-')) {
      ++pos;
    }
    if (start == pos) return fail("invalid number");
    try {
      out = Json(std::stod(text.substr(start, pos - start)));
    } catch (...) {
      return fail("invalid number");
    }
    return true;
  }

  bool parse_string(std::string& out) {
    if (pos >= text.size() || text[pos] != '"') return fail("expected string");
    ++pos;
    out.clear();
    while (pos < text.size()) {
      const char ch = text[pos++];
      if (ch == '"') return true;
      if (ch != '\\') {
        out.push_back(ch);
        continue;
      }
      if (pos >= text.size()) return fail("bad escape");
      const char esc = text[pos++];
      switch (esc) {
        case '"': out.push_back('"'); break;
        case '\\': out.push_back('\\'); break;
        case '/': out.push_back('/'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        case 'u': {
          if (pos + 4 > text.size()) return fail("bad unicode escape");
          unsigned code = 0;
          for (int i = 0; i < 4; ++i) {
            const char digit = text[pos++];
            code <<= 4;
            if (digit >= '0' && digit <= '9') code |= static_cast<unsigned>(digit - '0');
            else if (digit >= 'a' && digit <= 'f') code |= static_cast<unsigned>(digit - 'a' + 10);
            else if (digit >= 'A' && digit <= 'F') code |= static_cast<unsigned>(digit - 'A' + 10);
            else return fail("bad unicode escape");
          }
          // Surrogate pair support.
          if (code >= 0xD800 && code <= 0xDBFF && pos + 6 <= text.size() && text[pos] == '\\' &&
              text[pos + 1] == 'u') {
            pos += 2;
            unsigned low = 0;
            for (int i = 0; i < 4; ++i) {
              const char digit = text[pos++];
              low <<= 4;
              if (digit >= '0' && digit <= '9') low |= static_cast<unsigned>(digit - '0');
              else if (digit >= 'a' && digit <= 'f') low |= static_cast<unsigned>(digit - 'a' + 10);
              else if (digit >= 'A' && digit <= 'F') low |= static_cast<unsigned>(digit - 'A' + 10);
            }
            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
          }
          if (code < 0x80) {
            out.push_back(static_cast<char>(code));
          } else if (code < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
          } else if (code < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
          } else {
            out.push_back(static_cast<char>(0xF0 | (code >> 18)));
            out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
          }
          break;
        }
        default: return fail("unknown escape");
      }
    }
    return fail("unterminated string");
  }

  bool parse_array(Json& out) {
    ++pos;  // '['
    out = Json::array();
    skip_ws();
    if (pos < text.size() && text[pos] == ']') {
      ++pos;
      return true;
    }
    for (;;) {
      Json element;
      if (!parse_value(element)) return false;
      out.push_back(element);
      skip_ws();
      if (pos >= text.size()) return fail("unterminated array");
      if (text[pos] == ',') {
        ++pos;
        continue;
      }
      if (text[pos] == ']') {
        ++pos;
        return true;
      }
      return fail("expected , or ]");
    }
  }

  bool parse_object(Json& out) {
    ++pos;  // '{'
    out = Json::object();
    skip_ws();
    if (pos < text.size() && text[pos] == '}') {
      ++pos;
      return true;
    }
    for (;;) {
      skip_ws();
      std::string key;
      if (!parse_string(key)) return false;
      skip_ws();
      if (pos >= text.size() || text[pos] != ':') return fail("expected :");
      ++pos;
      Json value;
      if (!parse_value(value)) return false;
      out[key] = value;
      skip_ws();
      if (pos >= text.size()) return fail("unterminated object");
      if (text[pos] == ',') {
        ++pos;
        continue;
      }
      if (text[pos] == '}') {
        ++pos;
        return true;
      }
      return fail("expected , or }");
    }
  }
};

}  // namespace

std::string Json::dump(int indent) const {
  std::string out;
  dump_to(out, *this, indent, 0);
  return out;
}

bool Json::parse(const std::string& text, Json& out, std::string* error) {
  Parser parser(text);
  // FinalShell writes UTF-8 without BOM, but tolerate one if present.
  size_t start = 0;
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
      static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
    start = 3;
  }
  const std::string view = start ? text.substr(start) : text;
  Parser real_parser(view);
  if (!real_parser.parse_value(out)) {
    if (error) *error = real_parser.error;
    return false;
  }
  return true;
}

std::string utf8_from_wide(const std::wstring& wide) {
  if (wide.empty()) return {};
  const int needed = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()),
                                         nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<size_t>(needed), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), out.data(), needed,
                      nullptr, nullptr);
  return out;
}

std::wstring wide_from_utf8(const std::string& text) {
  if (text.empty()) return {};
  const int needed = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                         nullptr, 0);
  std::wstring out(static_cast<size_t>(needed), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), needed);
  return out;
}

std::string read_text_file(const std::string& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) return {};
  std::ostringstream buffer;
  buffer << stream.rdbuf();
  return buffer.str();
}

bool write_text_file(const std::string& path, const std::string& content) {
  std::ofstream stream(path, std::ios::binary | std::ios::trunc);
  if (!stream) return false;
  stream.write(content.data(), static_cast<std::streamsize>(content.size()));
  return stream.good();
}

}  // namespace fsc

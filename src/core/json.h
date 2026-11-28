// Small JSON tree used for config files and the FinalShell importer.
// Hand written to keep the binary dependency free and the round trip stable.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace fsc {

class Json {
 public:
  enum class Type { Null, Bool, Number, String, Array, Object };

  Json() = default;
  Json(bool value) : type_(Type::Bool), bool_(value) {}
  Json(int value) : type_(Type::Number), number_(value) {}
  Json(int64_t value) : type_(Type::Number), number_(static_cast<double>(value)) {}
  Json(double value) : type_(Type::Number), number_(value) {}
  Json(const char* value) : type_(Type::String), string_(value) {}
  Json(std::string value) : type_(Type::String), string_(std::move(value)) {}

  static Json array();
  static Json object();

  Type type() const { return type_; }
  bool is_null() const { return type_ == Type::Null; }
  bool is_bool() const { return type_ == Type::Bool; }
  bool is_number() const { return type_ == Type::Number; }
  bool is_string() const { return type_ == Type::String; }
  bool is_array() const { return type_ == Type::Array; }
  bool is_object() const { return type_ == Type::Object; }

  bool as_bool(bool fallback = false) const {
    return type_ == Type::Bool ? bool_ : fallback;
  }
  double as_number(double fallback = 0) const {
    return type_ == Type::Number ? number_ : fallback;
  }
  int64_t as_int(int64_t fallback = 0) const {
    return type_ == Type::Number ? static_cast<int64_t>(number_) : fallback;
  }
  std::string as_string(const std::string& fallback = {}) const {
    return type_ == Type::String ? string_ : fallback;
  }

  // Object access. operator[] inserts (object semantics).
  const Json& operator[](const std::string& key) const;
  Json& operator[](const std::string& key);
  bool has(const std::string& key) const;
  void erase(const std::string& key);
  const std::vector<std::pair<std::string, Json>>& items() const { return items_; }

  // Array access.
  size_t size() const;
  const Json& at(size_t index) const;
  void push_back(Json value);
  const std::vector<Json>& elements() const { return elements_; }

  std::string dump(int indent = 0) const;

  static bool parse(const std::string& text, Json& out, std::string* error = nullptr);

 private:
  Type type_ = Type::Null;
  bool bool_ = false;
  double number_ = 0;
  std::string string_;
  std::vector<Json> elements_;
  std::vector<std::pair<std::string, Json>> items_;

  static const Json kNull;
};

std::string read_text_file(const std::string& path);
bool write_text_file(const std::string& path, const std::string& content);
std::string utf8_from_wide(const std::wstring& wide);
std::wstring wide_from_utf8(const std::string& text);

}  // namespace fsc

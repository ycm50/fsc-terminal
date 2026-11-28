// Localisation hook.
//
// The shipped UI is Simplified Chinese only, but every user visible string is
// looked up through T("key").  A different language can be supplied at runtime
// (JSON file in %APPDATA%\fsc\lang\<code>.json mapping key -> text) or by
// registering a table in code, without touching the UI sources.
#pragma once

#include <string>
#include <unordered_map>

namespace fsc::i18n {

enum class Lang { ZhCN, EnUS, Custom };

// Look up a translated string. Unknown keys fall back to the key itself and,
// when the active language is not Chinese, to the built-in Chinese text.
const std::wstring& t(const std::string& key);

// Convenience for std::wstring concatenation.
std::wstring tw(const std::string& key);

// Load an external table: {"key": "text", ...}. Returns false when the file is
// missing or malformed (the built-in table stays active).
bool load_table(const std::string& json_path, std::string* error);

// Switch language. Custom uses whatever load_table() installed.
void set_language(Lang lang);
Lang language();

// Human readable names for the settings dialog.
const wchar_t* language_name(Lang lang);

}  // namespace fsc::i18n

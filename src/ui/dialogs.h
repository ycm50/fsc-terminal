// Modal dialogs: connection editor, proxy editor, host key prompt, settings,
// quick commands, import result, about/shortcuts.
#pragma once

#include <string>
#include <vector>

#include "core/win.h"
#include "core/config.h"
#include "core/models.h"
#include "core/ssh.h"

namespace fsc::dialogs {

// Connection editor. Fills `server` in place when the user accepts.
bool edit_server(HWND owner, Server& server, const Config& config);

// Jump chain editor: ordered list of saved connections used as ProxyJump hops.
bool edit_jump_chain(HWND owner, const Config& config, std::vector<std::string>& chain);

// Settings (font size, theme, download dir, language hint).
bool edit_settings(HWND owner, UiSettings& settings);

// Host key prompt; returns IDOK when the user accepts.
int show_host_key(HWND owner, const HostKeyInfo& info, bool mismatch);

// Asks for the login password (used when a saved entry has none).
bool prompt_password(HWND owner, const std::wstring& caption, std::string& password,
                     bool* remember);

// Simple one-line text prompt.
bool prompt_text(HWND owner, const std::wstring& title, const std::wstring& label,
                 std::string& value);

void show_about(HWND owner);
void show_shortcuts(HWND owner);
void show_import_result(HWND owner, const Config::ImportResult& result);

}  // namespace fsc::dialogs

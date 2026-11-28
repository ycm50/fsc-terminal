#include <cstdio>
#include <string>
#include <map>
#include <functional>
#include <vector>
#include <cstdlib>
#include "ui/dialogs.h"

#include <algorithm>
#include <commctrl.h>

#include "core/log.h"
#include "core/ssh_command.h"
#include "i18n/i18n.h"
#include "ui/theme.h"
#include "ui/win32_util.h"

namespace fsc::dialogs {
namespace {

constexpr int kIdFirst = 1000;

struct ModalState {
  bool done = false;
  bool accepted = false;
};

ModalState* state_of(HWND hwnd) {
  return reinterpret_cast<ModalState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
}

// Simple modal loop: runs until the form marks itself finished.
class Form {
 public:
  Form(HWND parent, const std::wstring& title, int width, int height)
      : parent_(parent), width_(ui::scale(width)), height_(ui::scale(height)) {
    state_ = new ModalState();
    static bool registered = ui::register_class(L"FscForm", form_proc, nullptr);
    (void)registered;
    hwnd_ = CreateWindowExW(WS_EX_DLGMODALFRAME, L"FscForm", title.c_str(),
                            WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                            CW_USEDEFAULT, CW_USEDEFAULT, width_, height_, parent, nullptr,
                            GetModuleHandleW(nullptr), nullptr);
    if (!hwnd_) return;
    ui::use_dark_title_bar(hwnd_, ui::is_dark_theme());
    font_ = form_font();
  }

  ~Form() {
    if (hwnd_) DestroyWindow(hwnd_);
    delete state_;
    state_ = nullptr;
  }

  HWND hwnd() const { return hwnd_; }
  bool valid() const { return hwnd_ != nullptr; }

  static HFONT form_font() { return ui::default_font(false); }

  HWND label(const std::wstring& text, int x, int y, int w = 90) {
    HWND control = CreateWindowExW(0, L"STATIC", text.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT,
                                   ui::scale(x), ui::scale(y), ui::scale(w), ui::scale(20), hwnd_,
                                   nullptr, nullptr, nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    return control;
  }

  HWND edit(int id, const std::wstring& value, int x, int y, int w, int h = 22,
            DWORD style = 0) {
    HWND control = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", value.c_str(),
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | style,
                                   ui::scale(x), ui::scale(y), ui::scale(w), ui::scale(h), hwnd_,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdFirst + id)),
                                   nullptr, nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    controls_[id] = control;
    return control;
  }

  HWND combo(int id, int x, int y, int w) {
    HWND control = CreateWindowExW(0, L"COMBOBOX", L"",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST |
                                       WS_VSCROLL,
                                   ui::scale(x), ui::scale(y), ui::scale(w), ui::scale(240), hwnd_,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdFirst + id)),
                                   nullptr, nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    controls_[id] = control;
    return control;
  }

  void combo_add(HWND combo_handle, const std::wstring& text, intptr_t data) {
    const LRESULT index =
        SendMessageW(combo_handle, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
    SendMessageW(combo_handle, CB_SETITEMDATA, index, static_cast<LPARAM>(data));
  }

  HWND button(int id, const std::wstring& text, int x, int y, int w = 80, int h = 28) {
    HWND control = CreateWindowExW(0, L"BUTTON", text.c_str(),
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                   ui::scale(x), ui::scale(y), ui::scale(w), ui::scale(h), hwnd_,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdFirst + id)),
                                   nullptr, nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    controls_[id] = control;
    return control;
  }

  HWND control(int id) const {
    auto it = controls_.find(id);
    return it == controls_.end() ? nullptr : it->second;
  }

  std::wstring text(int id) const {
    HWND handle = control(id);
    if (!handle) return {};
    const int length = GetWindowTextLengthW(handle);
    std::wstring buffer(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(handle, buffer.data(), length + 1);
    buffer.resize(static_cast<size_t>(length));
    return buffer;
  }

  void set_text(int id, const std::wstring& value) {
    if (HWND handle = control(id)) SetWindowTextW(handle, value.c_str());
  }

  // Enter in any field triggers `primary`; Esc cancels.
  void set_default_buttons(int primary, int cancel) {
    primary_id_ = primary;
    cancel_id_ = cancel;
  }

  int run() {
    center();
    ShowWindow(hwnd_, SW_SHOW);
    *state_ = ModalState{};
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state_));
    // Real modality: the owner stops taking input while the dialog is up, so a
    // stray click cannot close the main window underneath us.
    if (parent_) EnableWindow(parent_, FALSE);

    MSG message;
    bool quit = false;
    while (!state_->done && IsWindow(hwnd_)) {
      const BOOL got = GetMessageW(&message, nullptr, 0, 0);
      if (got == 0) {  // WM_QUIT: remember it and finish the dialog first
        log_msg("dialog: WM_QUIT while modal");
        quit = true;
        break;
      }
      if (got == -1) break;
      if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE) {
        log_msg("dialog: escape closes");
        break;
      }
      // Enter / Esc anywhere in the form map to the primary / cancel action,
      // including while the caret is inside a multi-line edit.
      if (message.message == WM_KEYDOWN && message.wParam == VK_RETURN) {
        const bool multiline = message.hwnd &&
                               (GetWindowLongW(message.hwnd, GWL_STYLE) & ES_MULTILINE) != 0;
        if (!multiline) {
          if (primary_id_) SendMessageW(hwnd_, WM_COMMAND, MAKEWPARAM(primary_id_, 0), 0);
          continue;
        }
      }
      if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE && cancel_id_) {
        SendMessageW(hwnd_, WM_COMMAND, MAKEWPARAM(cancel_id_, 0), 0);
        continue;
      }
      if (message.hwnd == hwnd_ && IsDialogMessageW(hwnd_, &message)) continue;
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }

    const bool accepted = state_->accepted;
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    if (parent_) EnableWindow(parent_, TRUE);
    if (quit) PostQuitMessage(0);  // put the quit back for the outer loop
    log_msg("dialog: closed accepted=%d quit=%d", accepted ? 1 : 0, quit ? 1 : 0);
    return accepted ? IDOK : IDCANCEL;
  }

  void finish(bool accepted) {
    if (!state_) return;
    state_->accepted = accepted;
    state_->done = true;
  }

  void center() {
    RECT parent_rect{};
    if (parent_) {
      GetWindowRect(parent_, &parent_rect);
    } else {
      parent_rect.right = GetSystemMetrics(SM_CXSCREEN);
      parent_rect.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    RECT rect{};
    GetWindowRect(hwnd_, &rect);
    const int x =
        parent_rect.left + ((parent_rect.right - parent_rect.left) - (rect.right - rect.left)) / 2;
    const int y =
        parent_rect.top + ((parent_rect.bottom - parent_rect.top) - (rect.bottom - rect.top)) / 2;
    SetWindowPos(hwnd_, HWND_TOP, x, y, 0, 0, SWP_NOSIZE);
  }

  static LRESULT CALLBACK form_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
      case WM_ERASEBKGND: {
        HDC dc = reinterpret_cast<HDC>(wparam);
        RECT rect{};
        GetClientRect(hwnd, &rect);
        ui::fill_rect(dc, rect, ui::palette(ui::is_dark_theme()).background_panel);
        return 1;
      }
      case WM_CTLCOLOREDIT:
      case WM_CTLCOLORLISTBOX: {
        HDC dc = reinterpret_cast<HDC>(wparam);
        const ui::Palette& colors = ui::palette(ui::is_dark_theme());
        SetTextColor(dc, colors.text);
        SetBkColor(dc, colors.background);
        static HBRUSH dark_edit = CreateSolidBrush(ui::palette(true).background);
        static HBRUSH light_edit = CreateSolidBrush(ui::palette(false).background);
        return reinterpret_cast<LRESULT>(ui::is_dark_theme() ? dark_edit : light_edit);
      }
      case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(wparam);
        const ui::Palette& colors = ui::palette(ui::is_dark_theme());
        SetTextColor(dc, colors.text);
        SetBkColor(dc, colors.background_alt);
        static HBRUSH dark_button = CreateSolidBrush(ui::palette(true).background_alt);
        static HBRUSH light_button = CreateSolidBrush(ui::palette(false).background_alt);
        return reinterpret_cast<LRESULT>(ui::is_dark_theme() ? dark_button : light_button);
      }
      case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wparam);
        const ui::Palette& colors = ui::palette(ui::is_dark_theme());
        SetTextColor(dc, colors.text);
        SetBkColor(dc, colors.background_panel);
        // One brush per palette, created once (the palette can switch at runtime).
        static HBRUSH dark_brush = CreateSolidBrush(ui::palette(true).background_panel);
        static HBRUSH light_brush = CreateSolidBrush(ui::palette(false).background_panel);
        return reinterpret_cast<LRESULT>(ui::is_dark_theme() ? dark_brush : light_brush);
      }
      case WM_CLOSE: {
        log_msg("dialog: WM_CLOSE");
        if (auto* state = state_of(hwnd)) state->done = true;
        return 0;
      }
      case WM_DESTROY:
        log_msg("dialog: WM_DESTROY");
        return 0;
      default: break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
  }

  // State carried through the connection dialog.
  Config config_ref;
  std::vector<std::string> jump_chain;

  // Fills the dialog fields from a parsed ssh command.
  void apply_server(const Server& server) {
    if (!server.name.empty()) set_text(1, ui::wide(server.name));
    if (!server.group.empty()) set_text(2, ui::wide(server.group));
    if (!server.host.empty()) set_text(3, ui::wide(server.host));
    set_text(4, std::to_wstring(server.port));
    if (!server.user.empty()) set_text(5, ui::wide(server.user));
    set_text(7, ui::wide(server.password));
    if (!server.key_path.empty()) set_text(8, ui::wide(server.key_path));
    set_text(10, ui::wide(server.key_passphrase));
    if (!server.description.empty()) set_text(15, ui::wide(server.description));
    if (server.auth == Server::Auth::Key) {
      if (HWND combo_handle = control(6)) SendMessageW(combo_handle, CB_SETCURSEL, 1, 0);
    }
  }

  std::map<int, HWND> controls_;
  HWND parent_ = nullptr;
  HWND hwnd_ = nullptr;
  HFONT font_ = nullptr;
  ModalState* state_ = nullptr;
  int primary_id_ = 0;
  int cancel_id_ = 0;
  int width_ = 0;
  int height_ = 0;
};

}  // namespace

// ------------------------------------------------------------------ server

bool edit_server(HWND owner, Server& server, const Config& config) {
  const bool creating = server.id.empty();
  log_msg("dialog: edit_server open (creating=%d)", creating ? 1 : 0);
  Form form(owner, i18n::t(creating ? "conn.title.new" : "conn.title.edit"), 520, 560);
  if (!form.valid()) return false;
  form.config_ref = config;
  form.jump_chain = server.jump_ids();

  // Two-column grid: label 96 px, control fills the rest.
  const int left = 16;
  const int label_width = 96;
  const int control_left = left + label_width + 8;
  const int width = 500;
  const int control_width = width - control_left - 16;
  int y = 14;
  const int row_height = 27;

  auto row = [&](const std::wstring& text, const std::string& value, int id, DWORD style = 0) {
    form.label(text, left, y + 4, label_width);
    form.edit(id, ui::wide(value), control_left, y, control_width, 23, style);
    y += row_height;
  };

  row(i18n::t("conn.name"), server.name, 1);
  row(i18n::t("conn.group"), server.group, 2);
  row(i18n::t("conn.host"), server.host, 3);
  row(i18n::t("conn.port"), std::to_string(server.port), 4);
  row(i18n::t("conn.user"), server.user, 5);

  form.label(i18n::t("conn.auth"), left, y + 4, label_width);
  HWND auth = form.combo(6, control_left, y, control_width);
  form.combo_add(auth, i18n::t("conn.auth.password"), 1);
  form.combo_add(auth, i18n::t("conn.auth.key"), 2);
  form.combo_add(auth, i18n::t("conn.auth.agent"), 3);
  SendMessageW(auth, CB_SETCURSEL,
               server.auth == Server::Auth::Key ? 1 : (server.auth == Server::Auth::Agent ? 2 : 0),
               0);
  y += row_height;

  row(i18n::t("conn.password"), server.password, 7, ES_PASSWORD);

  // key path + browse button share the row
  form.label(i18n::t("conn.key_path"), left, y + 4, label_width);
  form.edit(8, ui::wide(server.key_path), control_left, y, control_width - 36);
  form.button(9, L"…", control_left + control_width - 30, y, 30, 24);
  y += row_height;

  row(i18n::t("conn.key_passphrase"), server.key_passphrase, 10, ES_PASSWORD);

  form.label(i18n::t("conn.proxy"), left, y + 4, label_width);
  HWND proxy = form.combo(11, control_left, y, control_width);
  form.combo_add(proxy, i18n::t("conn.proxy.none"), 0);
  int proxy_index = 0;
  int counter = 0;
  for (const auto& item : config.proxies()) {
    ++counter;
    form.combo_add(proxy, ui::wide(item.label()), counter);
    if (item.id == server.proxy_id) proxy_index = counter;
  }
  SendMessageW(proxy, CB_SETCURSEL, proxy_index, 0);
  y += row_height;

  // jump chain (read only + editor button)
  form.label(i18n::t("conn.parent"), left, y + 4, label_width);
  std::string chain_text;
  for (const auto& hop_id : server.jump_ids()) {
    const Server* hop = config.find_server(hop_id);
    if (!chain_text.empty()) chain_text += " -> ";
    chain_text += hop ? hop->label() : ("?" + hop_id);
  }
  form.edit(12, ui::wide(chain_text.empty() ? std::string("不使用跳板机") : chain_text),
            control_left, y, control_width - 78, 24, ES_READONLY);
  form.button(16, L"编辑链…", control_left + control_width - 72, y, 72, 24);
  y += row_height;

  row(i18n::t("conn.encoding"), server.encoding, 13);
  row(i18n::t("conn.terminal_type"), server.terminal_type, 14);

  form.label(i18n::t("conn.description"), left, y + 4, label_width);
  form.edit(15, ui::wide(server.description), control_left, y, control_width, 48,
            ES_MULTILINE | ES_WANTRETURN);
  y += 52;

  // ---- button bar -----------------------------------------------------
  y += 10;
  form.button(17, L"从 ssh 命令导入…", left, y, 150, 30);
  const int button_right = left + width;
  form.button(22, i18n::t("conn.cancel"), button_right - 96, y, 96, 30);              // 取消
  form.button(21, i18n::t("conn.save"), button_right - 96 - 96, y, 96, 30);            // 保存
  form.button(20, i18n::t("conn.test"), button_right - 96 - 96 - 108, y, 108, 30);     // 测试

  struct Hook {
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
                                 UINT_PTR, DWORD_PTR ref) {
      auto* self = reinterpret_cast<Form*>(ref);
      if (message == WM_COMMAND) {
        const int id = LOWORD(wparam);
        if (id == kIdFirst + 21) {
          if (self->text(3).empty()) {
            ui::warn(hwnd, L"还差一项", L"主机不能为空。");
            SetFocus(self->control(3));
            return 0;
          }
          if (self->text(1).empty()) self->set_text(1, self->text(3));
          if (self->text(5).empty()) self->set_text(5, L"root");
          self->finish(true);
          return 0;
        }
        if (id == kIdFirst + 22) {
          log_msg("dialog: edit_server cancel");
          self->finish(false);
          return 0;
        }
        if (id == kIdFirst + 16) {
          std::vector<std::string> hop_ids = self->jump_chain;
          if (dialogs::edit_jump_chain(hwnd, self->config_ref, hop_ids)) {
            self->jump_chain = hop_ids;
            std::string text;
            for (const auto& hop_id : hop_ids) {
              const Server* hop = self->config_ref.find_server(hop_id);
              if (!text.empty()) text += " -> ";
              text += hop ? hop->label() : hop_id;
            }
            self->set_text(12, text.empty() ? L"不使用跳板机" : ui::wide(text));
          }
          return 0;
        }
        if (id == kIdFirst + 17) {
          std::string command;
          if (dialogs::prompt_text(hwnd, L"粘贴 SSH 命令", L"ssh -p 22 root@1.2.3.4", command)) {
            const SshCommandParse parsed = parse_ssh_command(command);
            if (!parsed.ok()) {
              ui::error_box(hwnd, L"无法解析命令", ui::wide(parsed.error));
            } else {
              self->apply_server(parsed.server);
              if (!parsed.warnings.empty()) {
                std::string text;
                for (const auto& warning : parsed.warnings) text += warning + "\n";
                ui::warn(hwnd, L"命令已解析，部分选项被忽略", ui::wide(text));
              }
            }
          }
          return 0;
        }
        if (id == kIdFirst + 9) {
          // Picking a private key implies public-key auth; switch the combo and
          // tell the user, so they do not have to touch 认证方式 by hand.
          std::wstring path = self->text(8);
          bool ok = ui::pick_file(hwnd, L"选择私钥文件", path,
                                  L"私钥文件\0*.pem;*.key;id_rsa;id_ed25519\0所有文件\0*.*\0", false);
          if (ok) {
            self->set_text(8, path);
            if (HWND combo_auth = self->control(6)) {
              SendMessageW(combo_auth, CB_SETCURSEL, 1, 0);  // 公钥
            }
            log_msg("dialog: key picked, auth switched to publickey");
          }
          return 0;
        }
        if (id == kIdFirst + 20) {
          ConnectSpec spec;
          spec.host = ui::utf8(self->text(3));
          spec.port = std::atoi(ui::utf8(self->text(4)).c_str());
          spec.user = ui::utf8(self->text(5));
          spec.password = ui::utf8(self->text(7));
          std::string error;
          auto session = SshSession::open(
              spec, [](const HostKeyInfo&, bool, std::string*) { return true; }, &error);
          if (session) {
            session->close();
            ui::alert(hwnd, ui::AlertKind::Success, L"连接成功", L"认证通过，服务器可以正常登录。",
                      {L"很好"}, 0, L"回车关闭");
          } else {
            ui::error_box(hwnd, L"连接失败", ui::wide(error));
          }
          return 0;
        }
      }
      return DefSubclassProc(hwnd, message, wparam, lparam);
    }
  };
  SetWindowSubclass(form.hwnd(), Hook::proc, 1, reinterpret_cast<DWORD_PTR>(&form));
  form.set_default_buttons(kIdFirst + 21, kIdFirst + 22);  // Enter=保存 Esc=取消

  if (form.run() != IDOK) {
    log_msg("dialog: edit_server rejected");
    return false;
  }
  log_msg("dialog: edit_server accepted");

  server.name = ui::utf8(form.text(1));
  server.group = ui::utf8(form.text(2));
  server.host = ui::utf8(form.text(3));
  server.port = std::atoi(ui::utf8(form.text(4)).c_str());
  server.user = ui::utf8(form.text(5));
  const int auth_index = static_cast<int>(SendMessageW(form.control(6), CB_GETCURSEL, 0, 0));
  server.auth = auth_index == 1 ? Server::Auth::Key
                                : (auth_index == 2 ? Server::Auth::Agent : Server::Auth::Password);
  server.password = ui::utf8(form.text(7));
  server.key_path = ui::utf8(form.text(8));
  server.key_passphrase = ui::utf8(form.text(10));

  const int selected_proxy = static_cast<int>(SendMessageW(form.control(11), CB_GETCURSEL, 0, 0));
  server.proxy_id.clear();
  if (selected_proxy > 0 && selected_proxy <= static_cast<int>(config.proxies().size())) {
    server.proxy_id = config.proxies()[static_cast<size_t>(selected_proxy - 1)].id;
  }
  server.parent_id.clear();
  for (const auto& hop_id : form.jump_chain) {
    if (hop_id == server.id) continue;
    if (!server.parent_id.empty()) server.parent_id += ",";
    server.parent_id += hop_id;
  }
  server.encoding = ui::utf8(form.text(13));
  server.terminal_type = ui::utf8(form.text(14));
  server.description = ui::utf8(form.text(15));
  if (server.id.empty()) server.id = generate_id();
  if (server.created_at == 0) server.created_at = now_millis();
  if (server.port <= 0 || server.port > 65535) server.port = 22;
  return true;
}

// ---------------------------------------------------------------- settings

bool edit_settings(HWND owner, UiSettings& settings) {
  Form form(owner, i18n::t("settings.title"), 430, 320);
  if (!form.valid()) return false;
  form.label(i18n::t("settings.font_size"), 16, 22, 92);
  form.edit(1, std::to_wstring(settings.font_size), 118, 18, 80);
  form.label(i18n::t("settings.theme"), 16, 56, 92);
  HWND theme = form.combo(2, 118, 52, 180);
  form.combo_add(theme, i18n::t("settings.theme.dark"), 0);
  form.combo_add(theme, i18n::t("settings.theme.light"), 1);
  SendMessageW(theme, CB_SETCURSEL, settings.theme == "light" ? 1 : 0, 0);
  form.label(i18n::t("settings.download_dir"), 16, 92, 92);
  form.edit(3, ui::wide(settings.download_dir), 118, 88, 250);
  form.button(4, L"...", 376, 88, 30, 24);
  form.label(i18n::t("settings.language"), 16, 128, 92);
  form.label(i18n::language_name(i18n::language()), 118, 128, 280);
  form.label(i18n::t("settings.language.hint"), 16, 152, 390);

  form.button(10, i18n::t("common.ok"), 234, 240, 80, 30);
  form.button(11, i18n::t("common.cancel"), 324, 240, 80, 30);

  struct Hook {
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
                                 UINT_PTR, DWORD_PTR ref) {
      auto* self = reinterpret_cast<Form*>(ref);
      if (message == WM_COMMAND) {
        const int id = LOWORD(wparam);
        if (id == kIdFirst + 10) {
          self->finish(true);
          return 0;
        }
        if (id == kIdFirst + 11) {
          self->finish(false);
          return 0;
        }
        if (id == kIdFirst + 4) {
          std::wstring folder = self->text(3);
          if (ui::pick_folder(hwnd, L"选择下载目录", folder)) self->set_text(3, folder);
          return 0;
        }
      }
      return DefSubclassProc(hwnd, message, wparam, lparam);
    }
  };
  SetWindowSubclass(form.hwnd(), Hook::proc, 2, reinterpret_cast<DWORD_PTR>(&form));
  form.set_default_buttons(kIdFirst + 10, kIdFirst + 11);  // Enter=确定 Esc=取消
  if (form.run() != IDOK) return false;
  settings.font_size = std::max(8, std::min(28, std::atoi(ui::utf8(form.text(1)).c_str())));
  settings.theme = SendMessageW(form.control(2), CB_GETCURSEL, 0, 0) == 1 ? "light" : "dark";
  const std::string folder = ui::utf8(form.text(3));
  if (!folder.empty()) settings.download_dir = folder;
  return true;
}

// ---------------------------------------------------------------- host key

int show_host_key(HWND owner, const HostKeyInfo& info, bool mismatch) {
  Form form(owner, i18n::t("hostkey.title"), 540, mismatch ? 260 : 230);
  if (!form.valid()) return IDCANCEL;
  form.label(ui::wide(info.known_host), 16, 16, 480);
  form.label(ui::wide(info.type + "  " + info.fingerprint), 16, 44, 500);
  if (mismatch) form.label(i18n::t("hostkey.changed"), 16, 74, 500);
  form.label(i18n::t("hostkey.body"), 16, mismatch ? 104 : 74, 500);
  form.button(1, i18n::t("hostkey.accept"), 316, 168, 104, 30);
  form.button(2, i18n::t("hostkey.reject"), 430, 168, 90, 30);
  struct Hook {
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
                                 UINT_PTR, DWORD_PTR ref) {
      auto* self = reinterpret_cast<Form*>(ref);
      if (message == WM_COMMAND) {
        const int id = LOWORD(wparam);
        if (id == kIdFirst + 1) {
          self->finish(true);
          return 0;
        }
        if (id == kIdFirst + 2) {
          self->finish(false);
          return 0;
        }
      }
      return DefSubclassProc(hwnd, message, wparam, lparam);
    }
  };
  SetWindowSubclass(form.hwnd(), Hook::proc, 3, reinterpret_cast<DWORD_PTR>(&form));
  form.set_default_buttons(kIdFirst + 1, kIdFirst + 2);  // 接受并保存 / 取消
  return form.run() == IDOK ? IDOK : IDCANCEL;
}

// ------------------------------------------------------------------ prompt

bool prompt_text(HWND owner, const std::wstring& title, const std::wstring& label,
                 std::string& value) {
  Form form(owner, title, 390, 160);
  if (!form.valid()) return false;
  form.label(label, 16, 20, 350);
  form.edit(1, ui::wide(value), 16, 46, 350);
  form.button(2, i18n::t("common.ok"), 196, 96, 80, 30);
  form.button(3, i18n::t("common.cancel"), 286, 96, 80, 30);
  struct Hook {
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
                                 UINT_PTR, DWORD_PTR ref) {
      auto* self = reinterpret_cast<Form*>(ref);
      if (message == WM_COMMAND) {
        const int id = LOWORD(wparam);
        if (id == kIdFirst + 2) {
          self->finish(true);
          return 0;
        }
        if (id == kIdFirst + 3) {
          self->finish(false);
          return 0;
        }
      }
      return DefSubclassProc(hwnd, message, wparam, lparam);
    }
  };
  SetWindowSubclass(form.hwnd(), Hook::proc, 4, reinterpret_cast<DWORD_PTR>(&form));
  form.set_default_buttons(kIdFirst + 2, kIdFirst + 3);  // Enter=确定 Esc=取消
  if (form.run() != IDOK) return false;
  value = ui::utf8(form.text(1));
  return true;
}


// Asks for the login password when the saved entry has none. `remember` reports
// whether the user wants it stored in the encrypted vault.
bool prompt_password(HWND owner, const std::wstring& caption, std::string& password,
                     bool* remember) {
  Form form(owner, i18n::t("conn.password.ask"), 400, 210);
  if (!form.valid()) return false;
  form.label(caption, 16, 16, 360);
  form.edit(1, L"", 16, 44, 360, 24, ES_PASSWORD);
  HWND remember_box = CreateWindowExW(
      0, L"BUTTON", i18n::t("conn.password.remember").c_str(),
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, ui::scale(16), ui::scale(78),
      ui::scale(360), ui::scale(22), form.hwnd(),
      reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdFirst + 4)), nullptr, nullptr);
  SendMessageW(remember_box, WM_SETFONT, reinterpret_cast<WPARAM>(Form::form_font()), TRUE);
  SendMessageW(remember_box, BM_SETCHECK, BST_CHECKED, 0);
  form.button(2, i18n::t("common.ok"), 206, 130, 86, 30);
  form.button(3, i18n::t("common.cancel"), 300, 130, 86, 30);
  struct Hook2 {
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
                                 UINT_PTR, DWORD_PTR ref) {
      auto* self = reinterpret_cast<Form*>(ref);
      if (message == WM_COMMAND) {
        const int id = LOWORD(wparam);
        if (id == kIdFirst + 2) {
          self->finish(true);
          return 0;
        }
        if (id == kIdFirst + 3) {
          self->finish(false);
          return 0;
        }
      }
      return DefSubclassProc(hwnd, message, wparam, lparam);
    }
  };
  SetWindowSubclass(form.hwnd(), Hook2::proc, 5, reinterpret_cast<DWORD_PTR>(&form));
  form.set_default_buttons(kIdFirst + 2, kIdFirst + 3);
  SetFocus(form.control(1));
  if (form.run() != IDOK) return false;
  password = ui::utf8(form.text(1));
  if (remember) *remember = IsDlgButtonChecked(form.hwnd(), kIdFirst + 4) == BST_CHECKED;
  return true;
}
// ------------------------------------------------------------------- misc

// ------------------------------------------------------------ jump chain

namespace {

// Draws an ordered list of saved connections and lets the user build a chain.
struct ChainState {
  Form* form = nullptr;
  const Config* config = nullptr;
  std::vector<std::string>* chain = nullptr;
  int selected = -1;          // row in the "available" list
  std::vector<std::string> available_ids;
  std::function<void()> refresh = nullptr;
};

void chain_refresh(ChainState& state) {
  std::wstring used;
  for (size_t i = 0; i < state.chain->size(); ++i) {
    const Server* hop = state.config->find_server((*state.chain)[i]);
    used += std::to_wstring(i + 1) + L". " + ui::wide(hop ? hop->label() : (*state.chain)[i]);
    used += L"\r\n";
  }
  state.form->set_text(1, used);

  std::wstring available;
  state.available_ids.clear();
  int index = 0;
  for (const auto& server : state.config->servers()) {
    if (std::find(state.chain->begin(), state.chain->end(), server.id) != state.chain->end()) {
      continue;
    }
    char prefix[16];
    std::snprintf(prefix, sizeof(prefix), "%2d. ", ++index);
    available += ui::wide(prefix) + ui::wide(server.label()) + L"   " +
                 ui::wide(server.address()) + L"\r\n";
    state.available_ids.push_back(server.id);
  }
  state.form->set_text(2, available);
  if (state.selected >= static_cast<int>(state.available_ids.size())) state.selected = -1;
}

}  // namespace

bool edit_jump_chain(HWND owner, const Config& config, std::vector<std::string>& chain) {
  Form form(owner, L"跳板机链（自上而下依次跳转）", 480, 430);
  if (!form.valid()) return false;

  form.label(L"已加入的跳板机", 16, 12, 300);
  form.edit(1, L"", 16, 34, 310, 150, ES_MULTILINE | ES_READONLY | WS_VSCROLL);
  form.label(L"可选连接（选中后点「加入链尾」）", 16, 194, 320);
  form.edit(2, L"", 16, 216, 310, 130, ES_MULTILINE | ES_READONLY | WS_VSCROLL);

  form.edit(3, L"", 340, 216, 120, 22);  // index box for the selected row
  form.button(4, L"加入链尾", 340, 248, 120, 28);
  form.button(5, L"移除最后一级", 340, 282, 120, 28);
  form.button(6, L"清空", 340, 316, 120, 28);
  form.button(7, i18n::t("common.ok"), 250, 372, 90, 30);
  form.button(8, i18n::t("common.cancel"), 350, 372, 90, 30);
  form.set_default_buttons(kIdFirst + 7, kIdFirst + 8);

  ChainState state;
  state.form = &form;
  state.config = &config;
  state.chain = &chain;
  state.refresh = [&state]() { chain_refresh(state); };
  state.refresh();

  struct Hook {
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
                                 UINT_PTR, DWORD_PTR ref) {
      auto* state = reinterpret_cast<ChainState*>(ref);
      if (message == WM_COMMAND) {
        const int id = LOWORD(wparam);
        if (id == kIdFirst + 4) {
          const std::string text = ui::utf8(state->form->text(3));
          int index = std::atoi(text.c_str());
          if (index > 0 && index <= static_cast<int>(state->available_ids.size())) {
            state->chain->push_back(state->available_ids[static_cast<size_t>(index - 1)]);
            state->form->set_text(3, L"");
            state->refresh();
          } else {
            ui::warn(hwnd, L"请先在右侧填写序号", L"在「序号」框里填上要加入的连接编号。");
          }
          return 0;
        }
        if (id == kIdFirst + 5) {
          if (!state->chain->empty()) state->chain->pop_back();
          state->refresh();
          return 0;
        }
        if (id == kIdFirst + 6) {
          state->chain->clear();
          state->refresh();
          return 0;
        }
        if (id == kIdFirst + 7) {
          state->form->finish(true);
          return 0;
        }
        if (id == kIdFirst + 8) {
          state->form->finish(false);
          return 0;
        }
      }
      return DefSubclassProc(hwnd, message, wparam, lparam);
    }
  };
  SetWindowSubclass(form.hwnd(), Hook::proc, 5, reinterpret_cast<DWORD_PTR>(&state));
  return form.run() == IDOK;
}

void show_about(HWND owner) {
  ui::alert(owner, ui::AlertKind::Info, i18n::t("menu.help.about"), i18n::t("about.text"),
            {L"知道了"}, 0, L"回车关闭");
}

void show_shortcuts(HWND owner) {
  ui::alert(owner, ui::AlertKind::Info, i18n::t("menu.help.shortcuts"),
            i18n::t("shortcut.text"), {L"知道了"}, 0, L"回车关闭");
}

void show_import_result(HWND owner, const Config::ImportResult& result) {
  wchar_t buffer[512];
  swprintf_s(buffer, i18n::t("settings.import.result").c_str(), result.imported, result.skipped);
  std::wstring text = buffer;
  for (const auto& message : result.messages) {
    text += L"\n";
    text += ui::wide(message);
  }
  ui::alert(owner, ui::AlertKind::Success, i18n::t("settings.import.title"), text,
            {L"知道了"}, 0, L"回车关闭");
}

}  // namespace fsc::dialogs

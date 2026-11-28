// Single-file installer for FSC 终端.
//
// The program payload is embedded as an RCDATA resource, so one EXE both
// installs and ships the app. Deliberately:
//   * no registry writes at all (no Uninstall key, no associations)
//   * no PATH or environment changes
//   * per-user install into %LOCALAPPDATA%\\Programs\\fsc, no UAC
//   * desktop shortcut via IShellLink
//   * /silent and /uninstall switches for scripted use
#include "core/win.h"

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <cstdio>
#include <string>
#include <vector>

#include "i18n/i18n.h"
#include "ui/theme.h"
#include "ui/win32_util.h"

namespace {

namespace ui = fsc::ui;

constexpr wchar_t kAppName[] = L"FSC 终端";
constexpr wchar_t kExeName[] = L"fsc.exe";
constexpr wchar_t kLinkName[] = L"FSC 终端.lnk";
constexpr int kPayloadResource = 1000;

constexpr UINT kMsgProgress = WM_APP + 1;
constexpr UINT kMsgDone = WM_APP + 2;

// ------------------------------------------------------------------ payload
// The build embeds the real fsc.exe as RCDATA 1000.
const void* payload_data(size_t* size) {
  *size = 0;
  HMODULE module = GetModuleHandleW(nullptr);
  HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(kPayloadResource), RT_RCDATA);
  if (!resource) return nullptr;
  HGLOBAL handle = LoadResource(module, resource);
  if (!handle) return nullptr;
  *size = SizeofResource(module, resource);
  return LockResource(handle);
}

// ---------------------------------------------------------------- filesystem
std::wstring known_folder(int id) {
  wchar_t buffer[MAX_PATH] = {};
  if (FAILED(SHGetFolderPathW(nullptr, id, nullptr, 0, buffer))) return L".";
  return buffer;
}

std::wstring local_appdata() { return known_folder(CSIDL_LOCAL_APPDATA); }
std::wstring desktop_dir() { return known_folder(CSIDL_DESKTOPDIRECTORY); }
std::wstring install_dir() { return local_appdata() + L"\\Programs\\fsc"; }

bool ensure_directory(const std::wstring& path) {
  if (path.empty()) return false;
  if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
  const size_t slash = path.find_last_of(L"\\/");
  if (slash != std::wstring::npos && slash > 2) ensure_directory(path.substr(0, slash));
  return CreateDirectoryW(path.c_str(), nullptr) != 0 || GetLastError() == ERROR_ALREADY_EXISTS;
}

bool write_file(const std::wstring& path, const void* data, size_t size, std::wstring* error) {
  FILE* file = _wfopen(path.c_str(), L"wb");
  if (!file) {
    *error = L"无法写入 " + path;
    return false;
  }
  const bool ok = std::fwrite(data, 1, size, file) == size;
  std::fclose(file);
  if (!ok) *error = L"写入不完整：" + path;
  return ok;
}

bool make_shortcut(const std::wstring& link_path, const std::wstring& exe_path,
                   const std::wstring& work_dir, std::wstring* error) {
  IShellLinkW* link = nullptr;
  if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&link)))) {
    *error = L"无法创建快捷方式对象";
    return false;
  }
  link->SetPath(exe_path.c_str());
  link->SetWorkingDirectory(work_dir.c_str());
  link->SetDescription(kAppName);
  link->SetIconLocation(exe_path.c_str(), 0);

  IPersistFile* file = nullptr;
  bool ok = false;
  if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file)))) {
    ok = SUCCEEDED(file->Save(link_path.c_str(), TRUE));
    file->Release();
  }
  link->Release();
  if (!ok) *error = L"无法写入快捷方式 " + link_path;
  return ok;
}

void remove_tree(const std::wstring& path) {
  WIN32_FIND_DATAW data{};
  HANDLE find = FindFirstFileW((path + L"\\*").c_str(), &data);
  if (find != INVALID_HANDLE_VALUE) {
    do {
      const std::wstring name = data.cFileName;
      if (name == L"." || name == L"..") continue;
      const std::wstring child = path + L"\\" + name;
      if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) remove_tree(child);
      else DeleteFileW(child.c_str());
    } while (FindNextFileW(find, &data));
    FindClose(find);
  }
  RemoveDirectoryW(path.c_str());
}

// ------------------------------------------------------------------- worker
struct WorkerContext {
  HWND window = nullptr;
  bool silent = false;
  bool uninstall = false;
  bool desktop_shortcut = true;
  bool remove_config = false;
  // Empty means "use the default" (%LOCALAPPDATA%\Programs\fsc).
  std::wstring target_dir;
  std::wstring error;
  bool ok = false;
};

void post_status(HWND window, const std::wstring& text, int percent) {
  if (!window) return;
  PostMessageW(window, kMsgProgress, static_cast<WPARAM>(percent),
               reinterpret_cast<LPARAM>(new std::wstring(text)));
}

DWORD WINAPI worker(LPVOID parameter) {
  auto* context = static_cast<WorkerContext*>(parameter);

  const std::wstring target_dir =
      context->target_dir.empty() ? install_dir() : context->target_dir;

  if (context->uninstall) {
    post_status(context->window, L"正在删除程序文件…", 25);
    remove_tree(target_dir);
    post_status(context->window, L"正在删除桌面快捷方式…", 70);
    DeleteFileW((desktop_dir() + L"\\" + kLinkName).c_str());
    if (context->remove_config) {
      post_status(context->window, L"正在清理配置…", 90);
      remove_tree(local_appdata() + L"\\fsc");
    }
    post_status(context->window, L"卸载完成", 100);
    context->ok = true;
    PostMessageW(context->window, kMsgDone, 0, 0);
    return 0;
  }

  size_t payload_size = 0;
  const void* payload = payload_data(&payload_size);
  if (!payload || payload_size == 0) {
    context->error = L"安装包缺少内嵌程序数据";
    PostMessageW(context->window, kMsgDone, 0, 0);
    return 0;
  }

  const std::wstring exe_path = target_dir + L"\\" + kExeName;
  post_status(context->window, L"正在创建目录…", 15);
  if (!ensure_directory(target_dir)) {
    context->error = L"无法创建 " + target_dir;
    PostMessageW(context->window, kMsgDone, 0, 0);
    return 0;
  }

  // The program keeps its data in <install dir>\data; create it up front so the
  // first launch never has to (and so an uninstall leaves nothing behind).
  if (!ensure_directory(target_dir + L"\\data")) {
    context->error = L"无法创建数据目录 " + target_dir + L"\\data";
    PostMessageW(context->window, kMsgDone, 0, 0);
    return 0;
  }

  post_status(context->window, L"正在写入程序文件…", 55);
  if (!write_file(exe_path, payload, payload_size, &context->error)) {
    PostMessageW(context->window, kMsgDone, 0, 0);
    return 0;
  }

  if (context->desktop_shortcut) {
    post_status(context->window, L"正在创建桌面快捷方式…", 85);
    if (!make_shortcut(desktop_dir() + L"\\" + kLinkName, exe_path, target_dir,
                       &context->error)) {
      PostMessageW(context->window, kMsgDone, 0, 0);
      return 0;
    }
  }

  // Deliberately nothing else: no registry, no PATH, no services, no scheduled
  // tasks. Uninstalling is just deleting the folder and the shortcut.
  post_status(context->window, L"安装完成", 100);
  context->ok = true;
  PostMessageW(context->window, kMsgDone, 0, 0);
  return 0;
}

// --------------------------------------------------------------------- UI
struct InstallerState {
  HWND window = nullptr;
  HWND install_button = nullptr;
  HWND cancel_button = nullptr;
  HWND shortcut_check = nullptr;
  HWND config_check = nullptr;
  HWND path_edit = nullptr;   // editable install directory
  HWND browse_button = nullptr;
  std::wstring status = L"准备就绪";
  int percent = 0;
  bool busy = false;
  bool finished = false;
  bool uninstall = false;
  WorkerContext worker_context;
};

struct Geometry {
  RECT icon;
  RECT title;
  RECT subtitle;
  RECT path_label;
  RECT path_edit;
  RECT browse;
  RECT bar;
  RECT status;
  RECT footer;
  RECT shortcut;
  RECT install_button;
  RECT cancel_button;
};

// One function decides every rectangle; paint() only draws what it returns, so the
// hand-drawn text and the real child controls cannot drift apart.
Geometry compute_geometry(const RECT& client, bool with_shortcut) {
  Geometry g{};
  const int width = client.right - client.left;
  const int height = client.bottom - client.top;
  const int margin = ui::scale(20);

  g.icon = RECT{margin, ui::scale(18), margin + ui::scale(64), ui::scale(18) + ui::scale(64)};
  const int text_left = g.icon.right + ui::scale(16);
  g.title = RECT{text_left, ui::scale(18), width - margin, ui::scale(44)};
  g.subtitle = RECT{text_left, ui::scale(42), width - margin, ui::scale(64)};

  g.path_label = RECT{margin, ui::scale(84), width - margin, ui::scale(104)};
  const int browse_width = ui::scale(66);
  g.path_edit = RECT{margin, ui::scale(106), width - margin - browse_width - ui::scale(6),
                     ui::scale(106) + ui::scale(26)};
  g.browse = RECT{g.path_edit.right + ui::scale(6), ui::scale(106), width - margin,
                  ui::scale(106) + ui::scale(26)};

  g.bar = RECT{margin, ui::scale(142), width - margin, ui::scale(158)};
  g.status = RECT{margin, ui::scale(162), width - margin, ui::scale(182)};
  g.footer = RECT{margin, ui::scale(182), width - margin, ui::scale(202)};

  const int button_height = ui::scale(30);
  const int button_width = ui::scale(100);
  const int bottom = height - ui::scale(16) - button_height;
  g.cancel_button =
      RECT{width - margin - button_width, bottom, width - margin, bottom + button_height};
  g.install_button = RECT{g.cancel_button.left - ui::scale(10) - button_width, bottom,
                          g.cancel_button.left - ui::scale(10), bottom + button_height};

  g.shortcut = RECT{margin, ui::scale(206), width - margin, ui::scale(206) + ui::scale(24)};
  if (!with_shortcut) g.shortcut = RECT{0, 0, 0, 0};
  return g;
}

void layout(InstallerState& state, const RECT& client) {
  const Geometry g = compute_geometry(client, state.shortcut_check != nullptr);
  if (state.path_edit) {
    MoveWindow(state.path_edit, g.path_edit.left, g.path_edit.top,
               g.path_edit.right - g.path_edit.left, g.path_edit.bottom - g.path_edit.top, TRUE);
  }
  if (state.browse_button) {
    MoveWindow(state.browse_button, g.browse.left, g.browse.top,
               g.browse.right - g.browse.left, g.browse.bottom - g.browse.top, TRUE);
  }
  HWND checkbox = state.shortcut_check ? state.shortcut_check : state.config_check;
  if (checkbox) {
    MoveWindow(checkbox, g.shortcut.left, g.shortcut.top, g.shortcut.right - g.shortcut.left,
               g.shortcut.bottom - g.shortcut.top, TRUE);
  }
  if (state.install_button) {
    MoveWindow(state.install_button, g.install_button.left, g.install_button.top,
               g.install_button.right - g.install_button.left,
               g.install_button.bottom - g.install_button.top, TRUE);
  }
  if (state.cancel_button) {
    MoveWindow(state.cancel_button, g.cancel_button.left, g.cancel_button.top,
               g.cancel_button.right - g.cancel_button.left,
               g.cancel_button.bottom - g.cancel_button.top, TRUE);
  }
}

void paint(HWND window, InstallerState& state, HDC dc) {
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  RECT client{};
  GetClientRect(window, &client);
  ui::fill_rect(dc, client, colors.background_panel);

  const Geometry g = compute_geometry(client, state.shortcut_check != nullptr);

  HICON icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1),
                                             IMAGE_ICON, g.icon.right - g.icon.left,
                                             g.icon.bottom - g.icon.top, LR_DEFAULTCOLOR));
  if (icon) {
    DrawIconEx(dc, g.icon.left, g.icon.top, icon, g.icon.right - g.icon.left,
               g.icon.bottom - g.icon.top, 0, nullptr, DI_NORMAL);
    DestroyIcon(icon);
  }

  ui::draw_text(dc, kAppName, g.title, colors.text, ui::default_font(true),
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);
  ui::draw_text(dc, L"轻量 SSH / SFTP 客户端", g.subtitle, colors.text_dim, ui::small_font(),
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);
  ui::draw_text(dc, state.uninstall ? L"从下列目录卸载" : L"安装到", g.path_label,
                colors.text_dim, ui::small_font(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);

  ui::fill_rect(dc, g.bar, colors.background_alt);
  RECT filled = g.bar;
  filled.right = g.bar.left + (g.bar.right - g.bar.left) * state.percent / 100;
  if (filled.right > g.bar.left) ui::fill_rect(dc, filled, colors.accent);
  ui::frame_rect(dc, g.bar, colors.border);

  ui::draw_text(dc, state.status, g.status, colors.text, ui::small_font(),
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
  ui::draw_text(dc, L"不写注册表，不修改 PATH，不注册服务。", g.footer, colors.text_dim,
                ui::small_font(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
  auto* state = reinterpret_cast<InstallerState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
  if (!state) return DefWindowProcW(window, message, wparam, lparam);

  switch (message) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(window, &ps);
      paint(window, *state, dc);
      EndPaint(window, &ps);
      return 0;
    }
    case WM_CTLCOLORSTATIC: {
      const ui::Palette& colors = ui::palette(ui::is_dark_theme());
      HDC dc = reinterpret_cast<HDC>(wparam);
      SetTextColor(dc, colors.text);
      SetBkColor(dc, colors.background_panel);
      static HBRUSH brush = CreateSolidBrush(ui::palette(true).background_panel);
      return reinterpret_cast<LRESULT>(brush);
    }
    case kMsgProgress: {
      auto* text = reinterpret_cast<std::wstring*>(lparam);
      if (text) {
        state->status = *text;
        delete text;
      }
      state->percent = static_cast<int>(wparam);
      InvalidateRect(window, nullptr, FALSE);
      return 0;
    }
    case kMsgDone: {
      state->busy = false;
      state->finished = true;
      if (state->worker_context.ok) {
        state->status = state->uninstall ? L"卸载完成" : L"安装完成，可以关闭了";
        SetWindowTextW(state->install_button, L"关闭");
        EnableWindow(state->install_button, TRUE);
        if (!state->uninstall) {
          SetWindowTextW(state->cancel_button, L"运行程序");
          EnableWindow(state->cancel_button, TRUE);
        }
      } else {
        state->status = state->worker_context.error.empty() ? L"操作失败"
                                                            : state->worker_context.error;
        SetWindowTextW(state->install_button, L"关闭");
        EnableWindow(state->install_button, TRUE);
      }
      InvalidateRect(window, nullptr, FALSE);
      return 0;
    }
    case WM_COMMAND: {
      const int id = LOWORD(wparam);
      if (id == 4) {  // browse button
        std::wstring current;
        if (state->path_edit) {
          const int length = GetWindowTextLengthW(state->path_edit);
          current.assign(static_cast<size_t>(length), L'\0');
          GetWindowTextW(state->path_edit, current.data(), length + 1);
        }
        bool picked = ui::pick_folder(window, L"选择安装目录", current);
        if (picked && !current.empty() && state->path_edit) {
          SetWindowTextW(state->path_edit, current.c_str());
        }
        return 0;
      }
      if (id == 1) {
        if (state->finished) {
          DestroyWindow(window);
          return 0;
        }
        if (state->busy) return 0;
        state->busy = true;
        state->percent = 0;
        state->status = state->uninstall ? L"正在卸载…" : L"正在安装…";
        EnableWindow(state->install_button, FALSE);
        EnableWindow(state->cancel_button, FALSE);
        if (state->shortcut_check) EnableWindow(state->shortcut_check, FALSE);
        if (state->config_check) EnableWindow(state->config_check, FALSE);
        if (state->path_edit) EnableWindow(state->path_edit, FALSE);
        if (state->browse_button) EnableWindow(state->browse_button, FALSE);
        state->worker_context.window = window;
        state->worker_context.uninstall = state->uninstall;
        state->worker_context.target_dir.clear();
        if (state->path_edit) {
          const int length = GetWindowTextLengthW(state->path_edit);
          std::wstring text(static_cast<size_t>(length), L'\0');
          GetWindowTextW(state->path_edit, text.data(), length + 1);
          // Trim trailing separators so "C:\x\" and "C:\x" behave the same.
          while (!text.empty() && (text.back() == L'\\' || text.back() == L'/')) text.pop_back();
          if (!text.empty()) state->worker_context.target_dir = text;
        }
        state->worker_context.desktop_shortcut =
            !state->shortcut_check ||
            SendMessageW(state->shortcut_check, BM_GETCHECK, 0, 0) == BST_CHECKED;
        state->worker_context.remove_config =
            state->config_check &&
            SendMessageW(state->config_check, BM_GETCHECK, 0, 0) == BST_CHECKED;
        CreateThread(nullptr, 0, worker, &state->worker_context, 0, nullptr);
        InvalidateRect(window, nullptr, FALSE);
        return 0;
      }
      if (id == 2) {
        if (state->finished && state->worker_context.ok && !state->uninstall) {
          const std::wstring dir = state->worker_context.target_dir.empty()
                                       ? install_dir()
                                       : state->worker_context.target_dir;
          const std::wstring exe = dir + L"\\" + kExeName;
          if (!ui::run_program(exe, dir)) {
            ui::error_box(window, L"无法启动", L"程序已安装，但启动失败。请从开始菜单或桌面快捷方式打开。");
            return 0;
          }
        }
        DestroyWindow(window);
        return 0;
      }
      return 0;
    }
    case WM_CLOSE:
      if (state->busy) return 0;
      DestroyWindow(window);
      return 0;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
    default: break;
  }
  return DefWindowProcW(window, message, wparam, lparam);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  ui::enable_dpi_awareness();
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

  bool silent = false;
  bool uninstall = false;
  bool remove_config = false;
  std::wstring silent_dir;
  {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; ++i) {
      const std::wstring arg = argv[i];
      if (arg == L"/silent" || arg == L"--silent") silent = true;
      else if (arg == L"/uninstall" || arg == L"--uninstall") uninstall = true;
      else if (arg == L"/purge" || arg == L"--purge") remove_config = true;
      else if (arg.rfind(L"/dir=", 0) == 0) silent_dir = arg.substr(5);
      else if (arg.rfind(L"--dir=", 0) == 0) silent_dir = arg.substr(6);
    }
    LocalFree(argv);
  }

  if (silent) {
    WorkerContext context;
    context.silent = true;
    context.uninstall = uninstall;
    context.remove_config = remove_config;
    context.desktop_shortcut = true;
    context.target_dir = silent_dir;
    worker(&context);
        return context.ok ? 0 : 1;
  }

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = window_proc;
  wc.hInstance = instance;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
  wc.hIconSm = LoadIconW(instance, MAKEINTRESOURCEW(1));
  wc.lpszClassName = L"FscInstaller";
  RegisterClassExW(&wc);

  InstallerState state;
  state.uninstall = uninstall;
  const int width = ui::scale(600);
  const int height = ui::scale(320);
  RECT work{};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  const int x = work.left + ((work.right - work.left) - width) / 2;
  const int y = work.top + ((work.bottom - work.top) - height) / 2;

  HWND window = CreateWindowExW(0, L"FscInstaller",
                                uninstall ? L"卸载 FSC 终端" : L"安装 FSC 终端",
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, x, y, width, height,
                                nullptr, nullptr, instance, nullptr);
  if (!window) return 1;
  state.window = window;
  SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));

  HFONT font = ui::default_font(false);

  // Editable install directory. Defaults to %LOCALAPPDATA%\Programs\fsc but the
  // user may point it anywhere (the data folder follows the exe).
  const std::wstring default_dir = install_dir();
  state.path_edit = CreateWindowExW(
      WS_EX_CLIENTEDGE, L"EDIT", default_dir.c_str(),
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, window,
      reinterpret_cast<HMENU>(10), instance, nullptr);
  SendMessageW(state.path_edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  state.browse_button = CreateWindowExW(0, L"BUTTON", L"浏览…",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10,
                                        window, reinterpret_cast<HMENU>(4), instance, nullptr);
  SendMessageW(state.browse_button, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);

  HWND check = CreateWindowExW(0, L"BUTTON", L"创建桌面快捷方式",
                               WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, ui::scale(22),
                               ui::scale(182), ui::scale(240), ui::scale(24), window, nullptr,
                               instance, nullptr);
  SendMessageW(check, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  if (uninstall) {
    ShowWindow(check, SW_HIDE);
    state.config_check = CreateWindowExW(0, L"BUTTON", L"同时删除本地连接配置",
                                         WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, ui::scale(22),
                                         ui::scale(182), ui::scale(240), ui::scale(24), window,
                                         nullptr, instance, nullptr);
    SendMessageW(state.config_check, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  } else {
    state.shortcut_check = check;
  }

  state.install_button = CreateWindowExW(
      0, L"BUTTON", uninstall ? L"卸载" : L"安装", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10,
      10, window, reinterpret_cast<HMENU>(1), instance, nullptr);
  state.cancel_button = CreateWindowExW(0, L"BUTTON", L"取消",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10, window,
                                        reinterpret_cast<HMENU>(2), instance, nullptr);
  SendMessageW(state.install_button, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  SendMessageW(state.cancel_button, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);

  RECT client{};
  GetClientRect(window, &client);
  layout(state, client);
  ShowWindow(window, SW_SHOW);
  SetFocus(state.install_button);

  MSG message;
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    if (IsDialogMessageW(window, &message)) continue;
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
    return 0;
}

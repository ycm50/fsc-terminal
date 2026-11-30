#include <algorithm>
#include "ui/win32_util.h"

#include <shellapi.h>

#include <commdlg.h>
#include <shlobj.h>

#include <unordered_map>
#include <vector>

#include "core/json.h"
#include "ui/theme.h"

namespace fsc::ui {
namespace {

int g_dpi = 96;

}  // namespace

void enable_dpi_awareness() {
  if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
    auto set_context = reinterpret_cast<BOOL(WINAPI*)(HANDLE)>(
        GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
    if (set_context && set_context(reinterpret_cast<HANDLE>(-4))) {  // PER_MONITOR_AWARE_V2
      return;
    }
    using SetAwarenessFn = BOOL(WINAPI*)(int);
    if (auto set_awareness = reinterpret_cast<SetAwarenessFn>(
            GetProcAddress(user32, "SetProcessDPIAware"))) {
      set_awareness(1);
    }
  }
}

int dpi() {
  if (g_dpi == 96) {
    HDC dc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(nullptr, dc);
    if (g_dpi <= 0) g_dpi = 96;
  }
  return g_dpi;
}

int scale(int value) { return MulDiv(value, dpi(), 96); }
int unscale(int value) { return MulDiv(value, 96, dpi()); }

void Fonts::create(int ui_size, int mono_size, const std::wstring& mono_face) {
  destroy();
  const int ui_pixels = -MulDiv(ui_size, dpi(), 72);
  const int mono_pixels = -MulDiv(mono_size, dpi(), 72);
  ui = CreateFontW(ui_pixels, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                   OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                   L"Microsoft YaHei UI");
  ui_bold = CreateFontW(ui_pixels, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                        L"Microsoft YaHei UI");
  ui_small = CreateFontW(-MulDiv(ui_size - 2 < 7 ? 7 : ui_size - 2, dpi(), 72), 0, 0, 0, FW_NORMAL,
                         FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                         CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
  const wchar_t* face = mono_face.empty() ? L"Consolas" : mono_face.c_str();
  mono = CreateFontW(mono_pixels, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                     OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                     FIXED_PITCH | FF_MODERN, face);
  mono_bold = CreateFontW(mono_pixels, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                          OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                          FIXED_PITCH | FF_MODERN, face);

  HDC dc = GetDC(nullptr);
  HGDIOBJ previous = SelectObject(dc, mono);
  TEXTMETRICW metrics{};
  GetTextMetricsW(dc, &metrics);
  mono_width = metrics.tmAveCharWidth;
  mono_height = metrics.tmHeight;
  SelectObject(dc, previous);
  ReleaseDC(nullptr, dc);
}

void Fonts::destroy() {
  for (HFONT* font : {&ui, &ui_bold, &ui_small, &mono, &mono_bold}) {
    if (*font) {
      DeleteObject(*font);
      *font = nullptr;
    }
  }
}

bool register_class(const wchar_t* name, WNDPROC proc, HBRUSH background, HCURSOR cursor) {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
  wc.lpfnWndProc = proc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.hCursor = cursor ? cursor : LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = background;
  wc.lpszClassName = name;
  // Windows takes a window's default icon from its class; without these two the
  // title bar, taskbar and Alt+Tab fall back to the generic application icon
  // even though the EXE carries a proper ICON resource.
  wc.hIcon = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                           GetSystemMetrics(SM_CXICON),
                                           GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
  wc.hIconSm = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                             GetSystemMetrics(SM_CXSMICON),
                                             GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
  return RegisterClassExW(&wc) != 0;
}

HFONT default_font(bool bold) {
  static HFONT normal = nullptr;
  static HFONT heavy = nullptr;
  HFONT* slot = bold ? &heavy : &normal;
  if (!*slot) {
    *slot = CreateFontW(-MulDiv(13, dpi(), 72), 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, FALSE,
                        FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
  }
  return *slot;
}

namespace {

// Solid brushes and pens are pooled: painting allocates thousands of them per
// second while scrolling, and each Create/Delete pair is a GDI table entry.
HBRUSH cached_brush(COLORREF color) {
  static std::unordered_map<COLORREF, HBRUSH> cache;
  auto it = cache.find(color);
  if (it != cache.end()) return it->second;
  HBRUSH brush = CreateSolidBrush(color);
  cache.emplace(color, brush);
  return brush;
}

HPEN cached_pen(COLORREF color, int width) {
  static std::unordered_map<uint64_t, HPEN> cache;
  const uint64_t key = (static_cast<uint64_t>(color) << 8) | static_cast<uint64_t>(width);
  auto it = cache.find(key);
  if (it != cache.end()) return it->second;
  HPEN pen = CreatePen(PS_SOLID, width, color);
  cache.emplace(key, pen);
  return pen;
}

}  // namespace

HFONT small_font() {
  static HFONT font = nullptr;
  if (!font) {
    font = CreateFontW(-MulDiv(12, dpi(), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH, L"Microsoft YaHei UI");
  }
  return font;
}

void fill_rect(HDC dc, const RECT& rect, COLORREF color) {
  FillRect(dc, &rect, cached_brush(color));
}

void frame_rect(HDC dc, const RECT& rect, COLORREF color, int thickness) {
  HBRUSH brush = cached_brush(color);
  RECT top{rect.left, rect.top, rect.right, rect.top + thickness};
  RECT bottom{rect.left, rect.bottom - thickness, rect.right, rect.bottom};
  RECT left{rect.left, rect.top, rect.left + thickness, rect.bottom};
  RECT right{rect.right - thickness, rect.top, rect.right, rect.bottom};
  FillRect(dc, &top, brush);
  FillRect(dc, &bottom, brush);
  FillRect(dc, &left, brush);
  FillRect(dc, &right, brush);
}

void draw_text(HDC dc, const std::wstring& text, RECT rect, COLORREF color, HFONT font,
               UINT flags) {
  if (text.empty()) return;
  if (!font) font = default_font(false);
  HGDIOBJ previous = SelectObject(dc, font);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, color);
  DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rect, flags);
  SelectObject(dc, previous);
}

void draw_monospace_run(HDC dc, const std::wstring& text, int x, int y, COLORREF color,
                        HFONT font) {
  if (text.empty()) return;
  if (!font) font = default_font(false);
  HGDIOBJ previous = SelectObject(dc, font);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, color);
  // One TextOutW call for the whole run: no clipping rectangle, no DT_ flags,
  // so the origin is the run's cell origin and glyphs just advance from there.
  TextOutW(dc, x, y, text.c_str(), static_cast<int>(text.size()));
  SelectObject(dc, previous);
}

SIZE measure_text(HDC dc, const std::wstring& text, HFONT font) {
  SIZE size{0, 0};
  if (!font) font = default_font(false);
  HGDIOBJ previous = SelectObject(dc, font);
  GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
  SelectObject(dc, previous);
  return size;
}

void draw_rounded_rect(HDC dc, const RECT& rect, COLORREF color, int radius) {
  HGDIOBJ old_brush = SelectObject(dc, cached_brush(color));
  HGDIOBJ old_pen = SelectObject(dc, cached_pen(color, 1));
  RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
  SelectObject(dc, old_brush);
  SelectObject(dc, old_pen);
}

std::wstring wide(const std::string& utf8_text) { return wide_from_utf8(utf8_text); }
std::string utf8(const std::wstring& text) { return utf8_from_wide(text); }
std::string utf8(const std::wstring& text, int length) {
  return utf8_from_wide(text.substr(0, static_cast<size_t>(length)));
}

bool pick_file(HWND owner, const wchar_t* title, std::wstring& path, const wchar_t* filter,
               bool save) {
  wchar_t buffer[1024] = {};
  if (!path.empty()) wcscpy_s(buffer, path.c_str());
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.hwndOwner = owner;
  dialog.lpstrFilter = filter;
  dialog.lpstrFile = buffer;
  dialog.nMaxFile = 1024;
  dialog.lpstrTitle = title;
  dialog.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
  const BOOL ok = save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
  if (!ok) return false;
  path = buffer;
  return true;
}

bool pick_folder(HWND owner, const wchar_t* title, std::wstring& path) {
  BROWSEINFOW info{};
  info.hwndOwner = owner;
  info.lpszTitle = title;
  info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
  PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&info);
  if (!id) return false;
  wchar_t buffer[MAX_PATH] = {};
  const bool ok = SHGetPathFromIDListW(id, buffer) != FALSE;
  CoTaskMemFree(id);
  if (ok) path = buffer;
  return ok;
}

namespace {

struct AlertState {
  AlertKind kind = AlertKind::Info;
  std::wstring title;
  std::wstring body;
  std::wstring hint;
  std::vector<std::wstring> buttons;
  std::vector<RECT> button_rects;
  int hover = -1;
  int pressed = -1;
  int result = IDCANCEL;
  bool done = false;
  HFONT font = nullptr;
  HFONT font_bold = nullptr;
};

const wchar_t* kAlertClass = L"FscAlertBox";

COLORREF badge_color(AlertKind kind) {
  const Palette& colors = palette(is_dark_theme());
  switch (kind) {
    case AlertKind::Success: return colors.success;
    case AlertKind::Warning: return RGB(214, 160, 60);
    case AlertKind::Error: return colors.danger;
    case AlertKind::Info: break;
  }
  return colors.accent;
}

const wchar_t* badge_text(AlertKind kind) {
  switch (kind) {
    case AlertKind::Success: return L"OK";
    case AlertKind::Warning: return L"!";
    case AlertKind::Error: return L"X";
    case AlertKind::Info: break;
  }
  return L"i";
}

// Vertical bands, bottom-up: [hint] [buttons] [body] [title]. Every band gets
// its own slice so nothing can overlap.
struct AlertGeometry {
  RECT badge;
  RECT title;
  RECT body;
  RECT hint;
  std::vector<RECT> buttons;
};

AlertGeometry alert_geometry(const AlertState& state, HWND hwnd) {
  RECT client{};
  GetClientRect(hwnd, &client);
  const int width = static_cast<int>(client.right);
  const int height = static_cast<int>(client.bottom);

  const int margin = scale(16);
  const int badge_size = scale(34);
  const int button_height = scale(30);
  const int hint_height = scale(20);
  const int button_gap = scale(12);
  const int line_gap = scale(12);

  AlertGeometry geometry;
  geometry.badge = RECT{margin, margin, margin + badge_size, margin + badge_size};

  const int text_left = geometry.badge.right + scale(14);
  const int text_right = width - margin;
  geometry.title = RECT{text_left, margin, text_right, margin + scale(22)};

  // Reserve the hint band only when it will actually be drawn, so a dialog
  // without a hint does not look bottom heavy.
  int bottom = height - margin;
  if (!state.hint.empty()) {
    geometry.hint = RECT{margin, bottom - hint_height, width - margin, bottom};
    bottom -= hint_height + scale(6);
  } else {
    geometry.hint = RECT{0, 0, 0, 0};
  }

  const int button_top = bottom - button_height;
  const int count = std::max<int>(1, static_cast<int>(state.buttons.size()));
  const int button_width = scale(96);
  const int total = count * button_width + (count - 1) * button_gap;
  int button_left = (width - total) / 2;
  for (int i = 0; i < static_cast<int>(state.buttons.size()); ++i) {
    geometry.buttons.push_back(
        RECT{button_left, button_top, button_left + button_width, button_top + button_height});
    button_left += button_width + button_gap;
  }

  const int body_top = geometry.title.bottom + scale(8);
  const int body_bottom = std::max(body_top + scale(18), button_top - line_gap);
  geometry.body = RECT{text_left, body_top, text_right, body_bottom};
  return geometry;
}

void layout_alert(AlertState& state, HWND hwnd) {
  state.button_rects = alert_geometry(state, hwnd).buttons;
}

void paint_alert(AlertState& state, HWND hwnd, HDC dc) {
  const Palette& colors = palette(is_dark_theme());
  RECT client{};
  GetClientRect(hwnd, &client);
  fill_rect(dc, client, colors.background_panel);

  const AlertGeometry geometry = alert_geometry(state, hwnd);

  // Badge: a coloured square with a single glyph, no icon sound anywhere.
  draw_rounded_rect(dc, geometry.badge, badge_color(state.kind), scale(8));
  draw_text(dc, badge_text(state.kind), geometry.badge, RGB(255, 255, 255), state.font_bold,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);

  draw_text(dc, state.title, geometry.title, colors.text, state.font_bold,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

  {
    HRGN clip = CreateRectRgn(geometry.body.left, geometry.body.top, geometry.body.right,
                              geometry.body.bottom);
    SelectClipRgn(dc, clip);
    draw_text(dc, state.body, geometry.body, colors.text, state.font,
              DT_LEFT | DT_TOP | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
    SelectClipRgn(dc, nullptr);
    DeleteObject(clip);
  }

  for (size_t i = 0; i < state.buttons.size() && i < geometry.buttons.size(); ++i) {
    const RECT& rect = geometry.buttons[i];
    const bool primary = i == 0;
    const bool hot = static_cast<int>(i) == state.hover;
    COLORREF fill = primary ? colors.accent : colors.background_alt;
    if (hot) fill = primary ? colors.accent_dim : colors.border;
    draw_rounded_rect(dc, rect, fill, scale(6));
    // Clip to the button so a long label can never bleed into its neighbour.
    HRGN clip = CreateRectRgn(rect.left + 2, rect.top + 2, rect.right - 2, rect.bottom - 2);
    SelectClipRgn(dc, clip);
    draw_text(dc, state.buttons[i], rect, primary ? RGB(255, 255, 255) : colors.text,
              state.font, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectClipRgn(dc, nullptr);
    DeleteObject(clip);
  }

  if (!state.hint.empty()) {
    draw_text(dc, state.hint, geometry.hint, colors.text_dim, state.font,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  }
}

int hit_button(const AlertState& state, int x, int y) {
  for (size_t i = 0; i < state.button_rects.size(); ++i) {
    const RECT& rect = state.button_rects[i];
    if (x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

LRESULT CALLBACK alert_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  auto* state = reinterpret_cast<AlertState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (message) {
    case WM_NCCREATE: {
      auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
      state = static_cast<AlertState*>(create->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
      return TRUE;
    }
    case WM_PAINT: {
      if (!state) break;
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      paint_alert(*state, hwnd, dc);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_MOUSEMOVE: {
      if (!state) break;
      const int hot = hit_button(*state, LOWORD(lparam), HIWORD(lparam));
      if (hot != state->hover) {
        state->hover = hot;
        if (hot >= 0) {
          TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
          TrackMouseEvent(&track);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      if (state) {
        state->hover = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    case WM_LBUTTONDOWN:
      if (state) {
        state->pressed = hit_button(*state, LOWORD(lparam), HIWORD(lparam));
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    case WM_LBUTTONUP:
      if (state) {
        const int hit = hit_button(*state, LOWORD(lparam), HIWORD(lparam));
        if (hit >= 0 && hit == state->pressed) {
          state->result = hit == 0 ? IDOK : IDCANCEL;
          state->done = true;
        }
        state->pressed = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    case WM_ACTIVATE:
      if (LOWORD(wparam) != WA_INACTIVE) SetFocus(hwnd);
      return 0;
    case WM_KEYDOWN:
      if (state) {
        if (wparam == VK_RETURN) {  // Enter always takes the default button
          state->result = IDOK;
          state->done = true;
        } else if (wparam == VK_ESCAPE) {
          state->result = IDCANCEL;
          state->done = true;
        } else if (wparam == VK_TAB) {
          state->hover = (state->hover + 1) % static_cast<int>(state->buttons.size());
          InvalidateRect(hwnd, nullptr, FALSE);
        }
      }
      return 0;
    case WM_CLOSE:
      if (state) {
        state->result = IDCANCEL;
        state->done = true;
      }
      return 0;
    default: break;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

}  // namespace

int alert(HWND owner, AlertKind kind, const std::wstring& title, const std::wstring& body,
          const std::vector<std::wstring>& buttons, int default_index, const std::wstring& hint) {
  AlertState state;
  state.kind = kind;
  state.title = title;
  state.body = body;
  state.buttons = buttons.empty() ? std::vector<std::wstring>{L"确定"} : buttons;
  state.hint = hint;
  state.font = default_font(false);
  state.font_bold = default_font(true);

  register_class(kAlertClass, alert_proc);

  HDC dc = GetDC(owner);
  const SIZE title_size = measure_text(dc, state.title, state.font_bold);
  int body_width = 0;
  int body_height = 0;
  RECT measure{0, 0, scale(420), 0};
  DrawTextW(dc, state.body.c_str(), static_cast<int>(state.body.size()), &measure,
            DT_CALCRECT | DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
  body_width = measure.right;
  body_height = measure.bottom;
  ReleaseDC(owner, dc);

  const int width = std::max(scale(380),
                             std::max(static_cast<int>(title_size.cx) + scale(130),
                                      body_width + scale(130)));
  const bool has_hint = !hint.empty();
  int height = scale(16 + 22 + 8 + 12 + 30 + 16) + body_height;
  if (has_hint) height += scale(20 + 6);

  RECT frame{0, 0, width, height};
  AdjustWindowRectEx(&frame, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
  RECT owner_rect{};
  if (owner) GetWindowRect(owner, &owner_rect);
  else {
    owner_rect.right = GetSystemMetrics(SM_CXSCREEN);
    owner_rect.bottom = GetSystemMetrics(SM_CYSCREEN);
  }
  const int x = owner_rect.left + ((owner_rect.right - owner_rect.left) - (frame.right - frame.left)) / 2;
  const int y = owner_rect.top + ((owner_rect.bottom - owner_rect.top) - (frame.bottom - frame.top)) / 2;

  HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kAlertClass, title.c_str(),
                              WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, x, y,
                              frame.right - frame.left, frame.bottom - frame.top, owner, nullptr,
                              GetModuleHandleW(nullptr), &state);
  if (!hwnd) return IDCANCEL;
  use_dark_title_bar(hwnd, is_dark_theme());

  layout_alert(state, hwnd);
  ShowWindow(hwnd, SW_SHOW);
  SetForegroundWindow(hwnd);
  SetFocus(hwnd);
  if (owner) EnableWindow(owner, FALSE);

  MSG message;
  while (!state.done && IsWindow(hwnd)) {
    const BOOL got = GetMessageW(&message, nullptr, 0, 0);
    if (got == 0) {
      PostQuitMessage(0);
      break;
    }
    if (got == (BOOL)-1) break;
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }

  if (owner) EnableWindow(owner, TRUE);
  DestroyWindow(hwnd);
  if (default_index == 0 && state.result == IDOK) return IDOK;
  return state.result;
}

bool confirm(HWND owner, const std::wstring& text, const std::wstring& title) {
  return alert(owner, AlertKind::Warning, title, text, {L"确定", L"取消"}, 0,
               L"回车确定 · Esc 取消") == IDOK;
}

void notice(HWND owner, const std::wstring& title, const std::wstring& text) {
  alert(owner, AlertKind::Info, title, text, {L"知道了"}, 0, L"回车或 Esc 关闭");
}

void warn(HWND owner, const std::wstring& title, const std::wstring& text) {
  alert(owner, AlertKind::Warning, title, text, {L"知道了"}, 0, L"回车或 Esc 关闭");
}

void error_box(HWND owner, const std::wstring& title, const std::wstring& text) {
  alert(owner, AlertKind::Error, title, text, {L"知道了"}, 0, L"回车或 Esc 关闭");
}

void set_clipboard_text(HWND owner, const std::wstring& text) {
  if (!OpenClipboard(owner)) return;
  EmptyClipboard();
  const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
  HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
  if (memory) {
    void* target = GlobalLock(memory);
    if (target) {
      memcpy(target, text.c_str(), bytes);
      GlobalUnlock(memory);
      SetClipboardData(CF_UNICODETEXT, memory);
    }
  }
  CloseClipboard();
}

std::wstring get_clipboard_text(HWND owner) {
  std::wstring out;
  if (!OpenClipboard(owner)) return out;
  if (HANDLE handle = GetClipboardData(CF_UNICODETEXT)) {
    const wchar_t* text = static_cast<const wchar_t*>(GlobalLock(handle));
    if (text) {
      out = text;
      GlobalUnlock(handle);
    }
  }
  CloseClipboard();
  return out;
}

void use_dark_title_bar(HWND hwnd, bool dark) {
  // DwmSetWindowAttribute(hwnd, 20, &value, sizeof(value)), loaded dynamically
  // so the binary still runs on systems without dwmapi.
  using SetAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
  const BOOL value = dark ? TRUE : FALSE;
  if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {
    if (auto fn = reinterpret_cast<SetAttributeFn>(GetProcAddress(dwm, "DwmSetWindowAttribute"))) {
      fn(hwnd, 20, &value, sizeof(value));  // DWMWA_USE_IMMERSIVE_DARK_MODE
    }
  }
}


bool run_program(const std::wstring& exe, const std::wstring& work_dir) {
  const HINSTANCE result = ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr,
                                        work_dir.empty() ? nullptr : work_dir.c_str(),
                                        SW_SHOWNORMAL);
  return reinterpret_cast<INT_PTR>(result) > 32;
}

}  // namespace fsc::ui

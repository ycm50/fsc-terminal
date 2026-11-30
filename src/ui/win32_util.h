// Small Win32 conveniences: DPI, fonts, painting helpers, common dialogs.
#pragma once

#include <string>
#include <vector>

#include "core/win.h"

namespace fsc::ui {

// Enables per-monitor DPI awareness when available.
void enable_dpi_awareness();
int dpi();
int scale(int value);          // logical -> physical pixels
int unscale(int value);        // physical -> logical pixels

struct Fonts {
  HFONT ui = nullptr;
  HFONT ui_bold = nullptr;
  HFONT ui_small = nullptr;
  HFONT mono = nullptr;
  HFONT mono_bold = nullptr;
  int mono_width = 8;
  int mono_height = 16;

  void create(int ui_size, int mono_size, const std::wstring& mono_face);
  void destroy();
};

// Class registration that fails silently when the class already exists.
bool register_class(const wchar_t* name, WNDPROC proc, HBRUSH background = nullptr,
                    HCURSOR cursor = nullptr);

// Shared UI font (Microsoft YaHei UI, 13 px logical). Created on first use and
// reused by every control that does not pass its own font.
HFONT default_font(bool bold = false);
// Slightly smaller font for secondary lines (connection addresses, hints).
HFONT small_font();

void fill_rect(HDC dc, const RECT& rect, COLORREF color);
void frame_rect(HDC dc, const RECT& rect, COLORREF color, int thickness = 1);
void draw_text(HDC dc, const std::wstring& text, RECT rect, COLORREF color, HFONT font,
               UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
// Monospace run drawing: every glyph is placed with its own advance instead of
// being laid out by DrawText, so a run's text position can never be shifted by
// the surrounding colour/selection groups.
void draw_monospace_run(HDC dc, const std::wstring& text, int x, int y, COLORREF color,
                        HFONT font);
SIZE measure_text(HDC dc, const std::wstring& text, HFONT font);
void draw_rounded_rect(HDC dc, const RECT& rect, COLORREF color, int radius);

std::wstring wide(const std::string& utf8);
std::string utf8(const std::wstring& wide_text);
std::string utf8(const std::wstring& text, int length);

// Common dialogs.
bool pick_file(HWND owner, const wchar_t* title, std::wstring& path, const wchar_t* filter,
               bool save);
bool pick_folder(HWND owner, const wchar_t* title, std::wstring& path);

// Alert kinds drive the badge colour/word; no system sounds are played.
enum class AlertKind { Info, Success, Warning, Error };

// Themed, silent, keyboard driven message box: Enter triggers the default
// (first) button, Esc cancels. Buttons are drawn by us, so no MessageBeep.
int alert(HWND owner, AlertKind kind, const std::wstring& title, const std::wstring& body,
          const std::vector<std::wstring>& buttons, int default_index = 0,
          const std::wstring& hint = L"");
// Two-button convenience wrappers returning IDOK / IDCANCEL.
bool confirm(HWND owner, const std::wstring& text, const std::wstring& title = L"确认");
void notice(HWND owner, const std::wstring& title, const std::wstring& text);

// Launches `exe` with `work_dir` as the working directory. Returns false when
// the shell refuses the launch.
bool run_program(const std::wstring& exe, const std::wstring& work_dir);
void warn(HWND owner, const std::wstring& title, const std::wstring& text);
void error_box(HWND owner, const std::wstring& title, const std::wstring& text);

void set_clipboard_text(HWND owner, const std::wstring& text);
std::wstring get_clipboard_text(HWND owner);

// Sets the window's dark title bar where supported.
void use_dark_title_bar(HWND hwnd, bool dark);

}  // namespace fsc::ui

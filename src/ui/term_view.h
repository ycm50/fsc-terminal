// Terminal widget: renders a Screen and turns input into SSH writes.
#pragma once

#include <string>

#include "core/win.h"

#include "ui/buffer.h"
#include "ui/win32_util.h"

namespace fsc {

class Session;

class TermView {
 public:
  static void register_class();
  static constexpr const wchar_t* kClassName = L"FscTermView";

  TermView(Session* session, HWND parent, int id);
  ~TermView();

  HWND hwnd() const { return hwnd_; }
  void set_font(HFONT font, HFONT bold, int cell_width, int cell_height);
  void focus() const { SetFocus(hwnd_); }

  void invalidate();
  // Called when the session has new output; schedules a repaint and resize check.
  void notify_output();
  void scroll_to_bottom();
  void copy_selection();
  void paste();
  void select_all();
  void clear_screen();
  void find_text(const std::wstring& needle, bool forward);

  // Sends the current selection (or everything) as paste.
  std::wstring selection_text() const;

 private:
  static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
  LRESULT handle(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);

  void paint(HDC dc, const RECT& client);
  void ensure_size();
  int cell_from_point(int x, int y) const;  // packed row*10000 + column
  void scroll_lines(int delta);
  void update_scrollbar();
  void on_key(WPARAM key, LPARAM flags);
  void on_char(wchar_t ch);
  void send_bytes(const std::string& data);
  void copy_to_clipboard();

  Session* session_ = nullptr;
  HWND hwnd_ = nullptr;
  HWND parent_ = nullptr;
  int id_ = 0;
  ui::BackBuffer buffer_;
  HFONT font_ = nullptr;
  HFONT font_bold_ = nullptr;
  int cell_width_ = 8;
  int cell_height_ = 16;

  int scroll_offset_ = 0;  // lines scrolled up from bottom
  bool selecting_ = false;
  int sel_start_row_ = -1;
  int sel_start_col_ = 0;
  int sel_end_row_ = 0;
  int sel_end_col_ = 0;
  bool mouse_down_ = false;

  std::wstring find_needle_;
  int find_row_ = 0;
  int find_col_ = 0;
  bool blink_on_ = true;
  bool repaint_scheduled_ = false;
  UINT_PTR blink_timer_ = 0;
};

}  // namespace fsc

#include "ui/term_view.h"

#include <algorithm>

#include <windowsx.h>

#include "core/log.h"
#include "i18n/i18n.h"
#include "terminal/paste.h"
#include "terminal/vt.h"
#include "ui/app.h"
#include "ui/theme.h"

namespace fsc {
namespace {

constexpr int kScrollbarWidth = 14;
constexpr UINT_PTR kBlinkTimerId = 1;

std::wstring glyph_from_codepoint(uint32_t cp) {
  std::wstring out;
  if (cp == 0) cp = ' ';
  if (cp <= 0xFFFF) {
    out.push_back(static_cast<wchar_t>(cp));
  } else {
    const uint32_t value = cp - 0x10000;
    out.push_back(static_cast<wchar_t>(0xD800 + (value >> 10)));
    out.push_back(static_cast<wchar_t>(0xDC00 + (value & 0x3FF)));
  }
  return out;
}

// Translation table from VK + modifiers to the bytes a shell expects.
const char* key_sequence(int key, bool application_cursor) {
  switch (key) {
    case VK_UP: return application_cursor ? "\x1bOA" : "\x1b[A";
    case VK_DOWN: return application_cursor ? "\x1bOB" : "\x1b[B";
    case VK_RIGHT: return application_cursor ? "\x1bOC" : "\x1b[C";
    case VK_LEFT: return application_cursor ? "\x1bOD" : "\x1b[D";
    case VK_HOME: return "\x1b[H";
    case VK_END: return "\x1b[F";
    case VK_INSERT: return "\x1b[2~";
    case VK_DELETE: return "\x1b[3~";
    case VK_PRIOR: return "\x1b[5~";
    case VK_NEXT: return "\x1b[6~";
    case VK_F1: return "\x1bOP";
    case VK_F2: return "\x1bOQ";
    case VK_F3: return "\x1bOR";
    case VK_F4: return "\x1bOS";
    case VK_F5: return "\x1b[15~";
    case VK_F6: return "\x1b[17~";
    case VK_F7: return "\x1b[18~";
    case VK_F8: return "\x1b[19~";
    case VK_F9: return "\x1b[20~";
    case VK_F10: return "\x1b[21~";
    case VK_F11: return "\x1b[23~";
    case VK_F12: return "\x1b[24~";
    default: return nullptr;
  }
}

// Commands of the terminal's own context menu.
enum ContextCommand {
  kCtxCopy = 1,
  kCtxPaste,
  kCtxSelectAll,
  kCtxClear,
  kCtxReconnect,
};

}  // namespace

void TermView::register_class() { ui::register_class(kClassName, proc); }

TermView::TermView(Session* session, HWND parent, int id)
    : session_(session) {
  register_class();
  hwnd_ = CreateWindowExW(0, kClassName, L"",
                          WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_VSCROLL, 0, 0, 200, 200,
                          parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                          GetModuleHandleW(nullptr), this);
  if (hwnd_) {
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    SetTimer(hwnd_, kBlinkTimerId, 530, nullptr);
  }
}

TermView::~TermView() {
  if (hwnd_) {
    KillTimer(hwnd_, kBlinkTimerId);
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}

void TermView::set_font(HFONT font, HFONT bold, int cell_width, int cell_height) {
  font_ = font;
  font_bold_ = bold;
  cell_width_ = std::max(4, cell_width);
  cell_height_ = std::max(8, cell_height);
  ensure_size();
  invalidate();
}

void TermView::invalidate() {
  if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void TermView::notify_output() {
  if (!hwnd_) return;
  ensure_size();
  // Coalesce bursts: one repaint per 25 ms tick already happens, so only the
  // dirty rows need invalidating.
  if (!repaint_scheduled_) {
    repaint_scheduled_ = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
  }
}

void TermView::scroll_to_bottom() { scroll_offset_ = 0; }

void TermView::ensure_size() {
  if (!hwnd_ || !session_) return;
  RECT client{};
  GetClientRect(hwnd_, &client);
  const int width = std::max(1, static_cast<int>(client.right) - kScrollbarWidth);
  const int height = std::max(1, static_cast<int>(client.bottom));
  if (client.right <= 0 || client.bottom <= 0) return;  // minimised
  const int columns = std::max(20, width / cell_width_);
  const int rows = std::max(5, height / cell_height_);
  if (columns != session_->screen().columns() || rows != session_->screen().rows()) {
    session_->resize(columns, rows);
  }
}

void TermView::update_scrollbar() {
  if (!hwnd_ || !session_) return;
  const Screen& screen = session_->screen();
  const int total = screen.rows() + screen.scrollback_lines();
  SCROLLINFO info{};
  info.cbSize = sizeof(info);
  info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
  info.nMin = 0;
  info.nMax = std::max(1, total - 1);
  info.nPage = static_cast<UINT>(screen.rows());
  info.nPos = std::max(0, total - screen.rows() - scroll_offset_);
  SetScrollInfo(hwnd_, SB_VERT, &info, TRUE);
}

void TermView::scroll_lines(int delta) {
  if (!session_) return;
  const int maximum = session_->screen().scrollback_lines();
  scroll_offset_ = std::max(0, std::min(maximum, scroll_offset_ + delta));
  update_scrollbar();
  invalidate();
}

void TermView::paint(HDC dc, const RECT& client) {
  if (!session_) return;
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  ui::fill_rect(dc, client, colors.background);

  const Screen& screen = session_->screen();
  const int rows = screen.rows();
  const int columns = screen.columns();
  const int scrollback = screen.scrollback_lines();
  const int first_row = scrollback - scroll_offset_;
  const bool dark = ui::is_dark_theme();
  const bool has_selection = sel_start_row_ >= 0;
  const int start_row = has_selection ? std::min(sel_start_row_, sel_end_row_) : -1;
  const int end_row = has_selection ? std::max(sel_start_row_, sel_end_row_) : -1;
  const int start_col = sel_start_row_ <= sel_end_row_ ? sel_start_col_ : sel_end_col_;
  const int end_col = sel_start_row_ <= sel_end_row_ ? sel_end_col_ : sel_start_col_;

  auto cell_selected = [&](int text_row, int column) {
    if (!has_selection) return false;
    if (text_row < start_row || text_row > end_row) return false;
    if (text_row == start_row && column < start_col) return false;
    if (text_row == end_row && column > end_col) return false;
    return true;
  };

  for (int row = 0; row < rows; ++row) {
    const int text_row = first_row + row;
    if (text_row < 0) continue;
    const Line& line = screen.line_at(text_row);
    const int y = row * cell_height_;

    // Selection is a rectangle on the cell grid, painted before any glyph.
    // Contiguous selected cells are merged into one fill to avoid seams.
    int span_begin = -1;
    for (int column = 0; column <= columns; ++column) {
      const bool inside = column < columns && cell_selected(text_row, column);
      if (inside && span_begin < 0) span_begin = column;
      if (!inside && span_begin >= 0) {
        RECT span{span_begin * cell_width_, y, column * cell_width_, y + cell_height_};
        ui::fill_rect(dc, span, colors.selection);
        span_begin = -1;
      }
    }

    // Every glyph is placed at its own cell origin. Laying a whole colour run
    // out with DrawTextW makes the glyph advance accumulate, so splitting the
    // run at a selection boundary used to move the text sideways; anchoring
    // each cell to column * cell_width cannot drift.
    for (int column = 0; column < columns && column < static_cast<int>(line.size()); ++column) {
      const Cell& cell = line[static_cast<size_t>(column)];
      if (cell.wide_tail()) continue;  // covered by the wide glyph before it

      const bool selected = cell_selected(text_row, column);
      COLORREF fg = 0;
      COLORREF bg = 0;
      ui::resolve_colors(cell.attr, dark, &fg, &bg);

      const int cells = cell.wide() ? 2 : 1;
      if (column + cells > columns) continue;
      RECT cell_rect{column * cell_width_, y, (column + cells) * cell_width_, y + cell_height_};

      // A styled background belongs to the cell; the selection fill wins.
      if (!selected && bg != colors.background) ui::fill_rect(dc, cell_rect, bg);
      if (selected) fg = colors.selection_text;

      const std::wstring glyph = glyph_from_codepoint(cell.codepoint);
      ui::draw_monospace_run(dc, glyph, column * cell_width_, y, fg,
                             cell.attr.bold() ? font_bold_ : font_);
      if (cell.attr.underline()) {
        RECT underline{cell_rect.left, cell_rect.bottom - 2, cell_rect.right,
                       cell_rect.bottom - 1};
        ui::fill_rect(dc, underline, fg);
      }
    }
  }

  if (screen.cursor_visible() && scroll_offset_ == 0 && blink_on_ &&
      GetFocus() == hwnd_) {
    const int row = screen.cursor_row();
    const int column = screen.cursor_column();
    RECT caret{column * cell_width_, row * cell_height_, (column + 1) * cell_width_,
               (row + 1) * cell_height_};
    ui::fill_rect(dc, caret, colors.cursor);
    const Line& line = screen.line_at(scrollback + row);
    if (column < static_cast<int>(line.size())) {
      ui::draw_monospace_run(dc, glyph_from_codepoint(line[static_cast<size_t>(column)].codepoint),
                             column * cell_width_, row * cell_height_, colors.background, font_);
    }
  }
}

int TermView::cell_from_point(int x, int y) const {
  if (!session_) return 0;
  const Screen& screen = session_->screen();
  const int row = std::max(0, std::min(screen.rows() - 1, y / cell_height_));
  const int column = std::max(0, std::min(screen.columns() - 1, x / cell_width_));
  return (screen.scrollback_lines() - scroll_offset_ + row) * 10000 + column;
}

std::wstring TermView::selection_text() const {
  if (!session_ || sel_start_row_ < 0) return {};
  return ui::wide(session_->screen().text_range(sel_start_row_, sel_start_col_, sel_end_row_,
                                                sel_end_col_));
}

void TermView::copy_selection() {
  const std::wstring text = selection_text();
  if (!text.empty()) ui::set_clipboard_text(hwnd_, text);
}

void TermView::copy_to_clipboard() { copy_selection(); }

void TermView::paste() {
  const std::wstring text = ui::get_clipboard_text(hwnd_);
  if (text.empty() || !session_) return;
  const bool bracketed = session_->screen().bracketed_paste();
  const std::string data = normalize_paste_text(ui::utf8(text), bracketed);
  if (data.empty()) return;
  if (bracketed) {
    session_->write(std::string("\x1b[200~") + data + "\x1b[201~");
  } else {
    session_->write(data);
  }
}

void TermView::select_all() {
  if (!session_) return;
  const Screen& screen = session_->screen();
  sel_start_row_ = 0;
  sel_start_col_ = 0;
  sel_end_row_ = screen.scrollback_lines() + screen.rows() - 1;
  sel_end_col_ = screen.columns() - 1;
  invalidate();
}

void TermView::clear_screen() {
  if (session_) session_->clear_screen();
  invalidate();
}

// Right clicking outside an existing selection starts a fresh one, so stray
// leftover highlights do not end up on the clipboard.
void TermView::clear_selection() {
  if (sel_start_row_ < 0) return;
  sel_start_row_ = -1;
  sel_end_row_ = 0;
  sel_start_col_ = 0;
  sel_end_col_ = 0;
  invalidate();
}

void TermView::find_text(const std::wstring& needle, bool forward) {
  find_needle_ = needle;
  if (!session_ || needle.empty()) return;
  const Screen& screen = session_->screen();
  const int total = screen.scrollback_lines() + screen.rows();
  const std::wstring wide = needle;
  const int step = forward ? 1 : -1;
  for (int row = find_row_; row >= 0 && row < total; row += step) {
    const Line& line = screen.line_at(row);
    std::wstring text;
    for (const auto& cell : line) {
      if (cell.wide_tail()) continue;
      text += glyph_from_codepoint(cell.codepoint);
    }
    const size_t position = text.find(wide);
    if (position != std::wstring::npos) {
      sel_start_row_ = row;
      sel_start_col_ = static_cast<int>(position);
      sel_end_row_ = row;
      sel_end_col_ = static_cast<int>(position + wide.size());
      find_row_ = row + step;
      scroll_offset_ = std::max(0, screen.scrollback_lines() - row + 2);
      update_scrollbar();
      invalidate();
      return;
    }
  }
  find_row_ = forward ? 0 : total - 1;
}

void TermView::show_context_menu(int x, int y) {
  // A selection made only of blank cells copies as nothing, so "copy" stays
  // greyed out; asking the same function keeps menu and clipboard consistent.
  const bool has_selection = !selection_text().empty();
  const bool has_clipboard = IsClipboardFormatAvailable(CF_UNICODETEXT) != FALSE;

  HMENU menu = CreatePopupMenu();
  AppendMenuW(menu, MF_STRING | (has_selection ? 0 : MF_GRAYED), kCtxCopy,
              (i18n::t("term.copy") + L"\tCtrl+Shift+C").c_str());
  AppendMenuW(menu, MF_STRING | (has_clipboard ? 0 : MF_GRAYED), kCtxPaste,
              (i18n::t("term.paste") + L"\tCtrl+Shift+V").c_str());
  AppendMenuW(menu, MF_STRING, kCtxSelectAll,
              (i18n::t("term.select_all") + L"\tCtrl+Shift+A").c_str());
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kCtxClear,
              (i18n::t("term.clear") + L"\tCtrl+L").c_str());
  AppendMenuW(menu, MF_STRING, kCtxReconnect, i18n::t("term.reconnect").c_str());

  POINT point{x, y};
  ClientToScreen(hwnd_, &point);
  const int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0,
                                     hwnd_, nullptr);
  DestroyMenu(menu);

  switch (command) {
    case kCtxCopy: copy_selection(); break;
    case kCtxPaste: paste(); break;
    case kCtxSelectAll: select_all(); break;
    case kCtxClear: clear_screen(); break;
    case kCtxReconnect:
      // Handled by the frame, which owns the tab and the session lifetime.
      if (HWND frame = GetParent(hwnd_))
        PostMessageW(frame, WM_COMMAND, MAKEWPARAM(kCommandReconnect, 0), 0);
      break;
    default: break;
  }
}

void TermView::send_bytes(const std::string& data) {
  if (session_) session_->write(data);
}

void TermView::on_key(WPARAM key, LPARAM flags) {
  if (!session_) return;
  // Plain printable characters are not logged (they would flood the file while
  // typing); special keys and modifiers are, rate limited to 1 per 100 ms.
  const bool printable = (key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9') ||
                         key == VK_SPACE || key == VK_TAB || key == VK_RETURN ||
                         key == VK_BACK;
  if (!printable) {
    static ULONGLONG last_log = 0;
    const ULONGLONG now = GetTickCount64();
    if (now - last_log > 100) {
      last_log = now;
      log_msg("term: key vk=%lu ctrl=%d shift=%d", static_cast<unsigned long>(key),
              (GetKeyState(VK_CONTROL) & 0x8000) ? 1 : 0,
              (GetKeyState(VK_SHIFT) & 0x8000) ? 1 : 0);
    }
  }
  const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
  const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
  const bool application_cursor = session_->screen().application_cursor_keys();

  if (control && shift && (key == 'C')) {
    copy_selection();
    return;
  }
  if (control && shift && (key == 'V')) {
    paste();
    return;
  }
  if (control && shift && (key == 'A')) {
    select_all();
    return;
  }
  if (control && key == 'L') {
    clear_screen();
    return;
  }

  if (const char* sequence = key_sequence(static_cast<int>(key), application_cursor)) {
    std::string data = sequence;
    if (shift && key >= VK_F1 && key <= VK_F12) {
      // Shift+F1..F12 -> CSI 25~.. style (xterm).
      char buffer[16];
      snprintf(buffer, sizeof(buffer), "\x1b[%d;2~", 11 + static_cast<int>(key - VK_F1) + 1);
      data = buffer;
    }
    send_bytes(data);
    return;
  }

  switch (key) {
    case VK_RETURN: send_bytes("\r"); return;
    case VK_BACK: send_bytes("\x7f"); return;
    case VK_TAB: send_bytes("\t"); return;
    case VK_ESCAPE: send_bytes("\x1b"); return;
    case VK_SPACE: send_bytes(" "); return;
    default: break;
  }
  if (control && key >= 'A' && key <= 'Z') {
    const char value = static_cast<char>(key - 'A' + 1);
    send_bytes(std::string(1, value));
  }
  (void)flags;
}

void TermView::on_char(wchar_t ch) {
  if (!session_) return;
  if (ch == L'\r' || ch == L'\n' || ch == L'\t' || ch == L'\b') return;
  std::wstring text(1, ch);
  send_bytes(ui::utf8(text));
}

LRESULT CALLBACK TermView::proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  TermView* self = reinterpret_cast<TermView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (!self) return DefWindowProcW(hwnd, message, wparam, lparam);
  return self->handle(hwnd, message, wparam, lparam);
}

LRESULT TermView::handle(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  switch (message) {
    case WM_CREATE:
      hwnd_ = hwnd;
      return 0;
    case WM_PAINT: {
      repaint_scheduled_ = false;
      PAINTSTRUCT ps;
      BeginPaint(hwnd, &ps);
      HDC memory = buffer_.begin(hwnd);
      RECT client{};
      GetClientRect(hwnd, &client);
      paint(memory, client);
      buffer_.end(memory);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_PRINTCLIENT: {
      // Lets the terminal be rendered into an arbitrary DC (screenshot tools,
      // print preview) with exactly the same picture as on screen. The double
      // buffered BackBuffer is bypassed because the target DC is not visible.
      HDC dc = reinterpret_cast<HDC>(wparam);
      RECT client{};
      GetClientRect(hwnd, &client);
      paint(dc, client);
      return 0;
    }
    case WM_SIZE:
      ensure_size();
      update_scrollbar();
      invalidate();
      return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
      invalidate();
      return 0;
    case WM_TIMER:
      if (wparam == kBlinkTimerId) {
        blink_on_ = !blink_on_;
        if (scroll_offset_ == 0) invalidate();
      }
      return 0;
    case WM_LBUTTONDOWN: {
      SetFocus(hwnd);
      const int packed = cell_from_point(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
      sel_start_row_ = sel_end_row_ = packed / 10000;
      sel_start_col_ = sel_end_col_ = packed % 10000;
      mouse_down_ = true;
      SetCapture(hwnd);
      invalidate();
      return 0;
    }
    case WM_MOUSEMOVE:
      if (mouse_down_) {
        const int packed = cell_from_point(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        sel_end_row_ = packed / 10000;
        sel_end_col_ = packed % 10000;
        invalidate();
      }
      return 0;
    case WM_LBUTTONUP:
      mouse_down_ = false;
      ReleaseCapture();
      return 0;
    case WM_MOUSEWHEEL: {
      const int delta = GET_WHEEL_DELTA_WPARAM(wparam);
      scroll_lines(delta > 0 ? 3 : -3);
      return 0;
    }
    case WM_RBUTTONDOWN:
      // Handled, so DefWindowProc never synthesises WM_CONTEXTMENU behind our
      // back (that would pop a second menu).
      SetFocus(hwnd);
      return 0;
    case WM_RBUTTONUP: {
      const int x = GET_X_LPARAM(lparam);
      const int y = GET_Y_LPARAM(lparam);
      // Keep an existing selection (that is what the user is about to copy);
      // a right click outside of it starts from a clean slate.
      const int packed = cell_from_point(x, y);
      const int row = packed / 10000;
      const int column = packed % 10000;
      const bool single_line = sel_start_row_ == sel_end_row_;
      const bool inside_selection =
          sel_start_row_ >= 0 && row >= std::min(sel_start_row_, sel_end_row_) &&
          row <= std::max(sel_start_row_, sel_end_row_) &&
          (!single_line || (column >= std::min(sel_start_col_, sel_end_col_) &&
                            column <= std::max(sel_start_col_, sel_end_col_)));
      if (!inside_selection) clear_selection();
      show_context_menu(x, y);
      return 0;
    }
    case WM_KEYDOWN:
      on_key(wparam, lparam);
      return 0;
    case WM_CHAR:
      on_char(static_cast<wchar_t>(wparam));
      return 0;
    case WM_VSCROLL: {
      SCROLLINFO info{};
      info.cbSize = sizeof(info);
      info.fMask = SIF_ALL;
      GetScrollInfo(hwnd, SB_VERT, &info);
      const int rows = session_ ? session_->screen().rows() : 10;
      switch (LOWORD(wparam)) {
        case SB_LINEUP: scroll_lines(1); break;
        case SB_LINEDOWN: scroll_lines(-1); break;
        case SB_PAGEUP: scroll_lines(rows); break;
        case SB_PAGEDOWN: scroll_lines(-rows); break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: {
          const int total = session_ ? session_->screen().rows() +
                                           session_->screen().scrollback_lines()
                                     : 0;
          scroll_offset_ = std::max(0, total - rows - info.nTrackPos);
          update_scrollbar();
          invalidate();
          break;
        }
        default: break;
      }
      return 0;
    }
    default: break;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

}  // namespace fsc

// Screen model: cells, attributes, scrollback, scroll region, alternate buffer.
#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace fsc {

struct Color {
  enum class Kind : uint8_t { Default, Indexed, Rgb };
  Kind kind = Kind::Default;
  uint8_t index = 0;   // 0..255 palette index when kind == Indexed
  uint8_t r = 0, g = 0, b = 0;
  bool operator==(const Color& other) const {
    return kind == other.kind && index == other.index && r == other.r && g == other.g &&
           b == other.b;
  }
};

// Attribute flags are packed into one byte: a 120x40 screen with 5000 lines of
// scrollback holds 680k cells, so every byte here costs ~0.7 MB.
struct Attr {
  Color fg;
  Color bg;
  enum Flags : uint8_t {
    Bold = 1 << 0,
    Dim = 1 << 1,
    Italic = 1 << 2,
    Underline = 1 << 3,
    Blink = 1 << 4,
    Reverse = 1 << 5,
    Strike = 1 << 6,
  };
  uint8_t flags = 0;

  bool has(Flags flag) const { return (flags & flag) != 0; }
  void set(Flags flag, bool on) {
    if (on) flags = static_cast<uint8_t>(flags | flag);
    else flags = static_cast<uint8_t>(flags & ~flag);
  }

  bool bold() const { return has(Bold); }
  bool dim() const { return has(Dim); }
  bool italic() const { return has(Italic); }
  bool underline() const { return has(Underline); }
  bool blink() const { return has(Blink); }
  bool reverse() const { return has(Reverse); }
  bool strike() const { return has(Strike); }

  bool operator==(const Attr& other) const {
    return fg == other.fg && bg == other.bg && flags == other.flags;
  }
};

// 16 bytes exactly: codepoint (4) + attribute (11) + cell flags (1).
struct Cell {
  uint32_t codepoint = ' ';
  Attr attr;
  enum CellFlags : uint8_t {
    Wide = 1 << 0,      // leading half of a wide glyph
    WideTail = 1 << 1,  // trailing half, skipped when rendering or copying
  };
  uint8_t cell_flags = 0;

  bool wide() const { return (cell_flags & Wide) != 0; }
  bool wide_tail() const { return (cell_flags & WideTail) != 0; }
  void set_wide(bool on) {
    cell_flags = on ? static_cast<uint8_t>(cell_flags | Wide)
                    : static_cast<uint8_t>(cell_flags & ~Wide);
  }
  void set_wide_tail(bool on) {
    cell_flags = on ? static_cast<uint8_t>(cell_flags | WideTail)
                    : static_cast<uint8_t>(cell_flags & ~WideTail);
  }
};
static_assert(sizeof(Cell) == 16, "terminal cells must stay 16 bytes");

using Line = std::vector<Cell>;

// Width of a Unicode codepoint in terminal cells (0, 1 or 2).
int codepoint_width(uint32_t codepoint);

class Screen {
 public:
  Screen(int columns = 80, int rows = 24);

  void resize(int columns, int rows);
  int columns() const { return columns_; }
  int rows() const { return rows_; }

  // --- output -----------------------------------------------------------
  void put(uint32_t codepoint);
  void execute(uint8_t control);  // C0 controls
  void linefeed();
  void carriage_return();
  void backspace();
  void tab(int count = 1);
  void back_tab(int count = 1);

  void erase_display(int mode);
  void erase_line(int mode);
  void insert_lines(int count);
  void delete_lines(int count);
  void insert_chars(int count);
  void delete_chars(int count);
  void erase_chars(int count);
  void scroll_up(int count);
  void scroll_down(int count);
  void save_cursor();
  void restore_cursor();
  void set_scroll_region(int top, int bottom);
  void reset_scroll_region();

  void cursor_move(int row, int column);     // 0-based
  void cursor_up(int n), cursor_down(int n), cursor_left(int n), cursor_right(int n);
  void cursor_next_line(int n), cursor_prev_line(int n);
  void cursor_column(int column);            // 0-based
  void cursor_row(int row);                  // 0-based

  void set_attr(const Attr& attr) { attr_ = attr; }
  Attr& attr() { return attr_; }
  void reset_attr();

  void set_mode(int mode, bool enabled);
  bool mode(int mode) const;

  void set_title(const std::string& title);
  const std::string& title() const { return title_; }

  void full_reset();

  // --- state ------------------------------------------------------------
  int cursor_row() const { return cursor_row_; }
  int cursor_column() const { return cursor_column_; }
  bool cursor_visible() const { return cursor_visible_; }
  bool bracketed_paste() const { return bracketed_paste_; }
  bool application_cursor_keys() const { return application_cursor_; }
  bool mouse_tracking() const { return mouse_mode_ != 0; }
  int mouse_mode() const { return mouse_mode_; }
  bool sgr_mouse() const { return sgr_mouse_; }
  bool alternate_screen() const { return alternate_; }

  const Line& line_at(int view_row) const;  // includes scrollback above row 0
  int scrollback_lines() const { return static_cast<int>(scrollback_.size()); }
  void clear_scrollback() { scrollback_.clear(); }

  int top_margin() const { return scroll_top_; }
  int bottom_margin() const { return scroll_bottom_; }

  // Rendering hints.
  void mark_dirty() { dirty_all_ = true; }
  bool take_dirty() {
    const bool value = dirty_all_;
    dirty_all_ = false;
    return value;
  }
  bool line_dirty(int row) const;
  void clear_line_dirty(int row);

  // Text extraction (selection, copy).
  std::string text_range(int start_row, int start_column, int end_row, int end_column) const;

 private:
  void scroll_up_region(int top, int bottom, int count);
  void scroll_down_region(int top, int bottom, int count);
  Line blank_line() const;
  void clamp_cursor();
  void mark_row(int row);
  int resolve_width(uint32_t codepoint) const;

  int columns_ = 80;
  int rows_ = 24;
  std::vector<Line> lines_;
  std::deque<Line> scrollback_;
  size_t scrollback_limit_ = 5000;

  int cursor_row_ = 0;
  int cursor_column_ = 0;
  bool cursor_visible_ = true;
  int saved_row_ = 0;
  int saved_column_ = 0;
  Attr attr_;
  Attr saved_attr_;
  int scroll_top_ = 0;
  int scroll_bottom_ = 0;

  std::vector<bool> tabs_;

  bool alternate_ = false;
  std::vector<Line> saved_primary_;
  int saved_primary_row_ = 0;
  int saved_primary_column_ = 0;

  bool bracketed_paste_ = false;
  bool application_cursor_ = false;
  bool cursor_keys_mode_ = false;
  bool insert_mode_ = false;
  bool newline_mode_ = false;
  bool origin_mode_ = false;
  bool autowrap_ = true;
  bool pending_wrap_ = false;
  int mouse_mode_ = 0;
  bool sgr_mouse_ = false;

  std::string title_;
  std::vector<bool> dirty_rows_;
  bool dirty_all_ = true;
};

}  // namespace fsc

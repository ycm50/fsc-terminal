#include "terminal/screen.h"

#include <algorithm>
#include <cstring>

namespace fsc {

int codepoint_width(uint32_t cp) {
  if (cp == 0) return 0;
  if (cp < 32 || (cp >= 0x7F && cp < 0xA0)) return 0;
  if ((cp >= 0x0300 && cp <= 0x036F) || (cp >= 0x1AB0 && cp <= 0x1AFF) ||
      (cp >= 0x1DC0 && cp <= 0x1DFF) || (cp >= 0x20D0 && cp <= 0x20FF) ||
      (cp >= 0xFE20 && cp <= 0xFE2F)) {
    return 0;  // combining marks
  }
  const bool wide =
      (cp >= 0x1100 && cp <= 0x115F) ||   // Hangul Jamo
      (cp >= 0x2E80 && cp <= 0x303E) ||   // CJK radicals, Kangxi
      (cp >= 0x3041 && cp <= 0x33FF) ||   // Hiragana .. CJK compat
      (cp >= 0x3400 && cp <= 0x4DBF) ||   // CJK ext A
      (cp >= 0x4E00 && cp <= 0x9FFF) ||   // CJK unified
      (cp >= 0xA000 && cp <= 0xA4CF) ||   // Yi
      (cp >= 0xA960 && cp <= 0xA97F) ||
      (cp >= 0xAC00 && cp <= 0xD7A3) ||   // Hangul syllables
      (cp >= 0xF900 && cp <= 0xFAFF) ||   // CJK compat ideographs
      (cp >= 0xFE10 && cp <= 0xFE19) ||
      (cp >= 0xFE30 && cp <= 0xFE6F) ||
      (cp >= 0xFF00 && cp <= 0xFF60) ||   // fullwidth forms
      (cp >= 0xFFE0 && cp <= 0xFFE6) ||
      (cp >= 0x1F300 && cp <= 0x1F64F) ||  // emoji
      (cp >= 0x1F900 && cp <= 0x1F9FF) ||
      (cp >= 0x20000 && cp <= 0x3FFFD);
  return wide ? 2 : 1;
}

Screen::Screen(int columns, int rows) { resize(columns, rows); }

Line Screen::blank_line() const { return Line(static_cast<size_t>(columns_), Cell{' ', Attr{}}); }

void Screen::resize(int columns, int rows) {
  columns = std::max(2, columns);
  rows = std::max(2, rows);

  for (auto& line : lines_) line.resize(static_cast<size_t>(columns), Cell{' ', Attr{}});
  lines_.resize(static_cast<size_t>(rows), blank_line());
  for (auto& line : lines_) {
    if (line.size() < static_cast<size_t>(columns)) line.resize(static_cast<size_t>(columns), Cell{' ', Attr{}});
    else if (line.size() > static_cast<size_t>(columns)) line.resize(static_cast<size_t>(columns));
  }
  for (auto& line : scrollback_) {
    if (line.size() < static_cast<size_t>(columns)) line.resize(static_cast<size_t>(columns), Cell{' ', Attr{}});
    else if (line.size() > static_cast<size_t>(columns)) line.resize(static_cast<size_t>(columns));
  }

  columns_ = columns;
  rows_ = rows;
  while (scrollback_.size() > scrollback_limit_) scrollback_.pop_front();
  scroll_top_ = 0;
  scroll_bottom_ = rows_ - 1;
  tabs_.assign(static_cast<size_t>(columns_), false);
  for (int i = 8; i < columns_; i += 8) tabs_[static_cast<size_t>(i)] = true;
  cursor_row_ = std::min(cursor_row_, rows_ - 1);
  cursor_column_ = std::min(cursor_column_, columns_ - 1);
  dirty_rows_.assign(static_cast<size_t>(rows_), true);
  dirty_all_ = true;
}

bool Screen::line_dirty(int row) const {
  if (row < 0 || row >= static_cast<int>(dirty_rows_.size())) return true;
  return dirty_rows_[static_cast<size_t>(row)] || dirty_all_;
}

void Screen::clear_line_dirty(int row) {
  if (row >= 0 && row < static_cast<int>(dirty_rows_.size())) {
    dirty_rows_[static_cast<size_t>(row)] = false;
  }
}

void Screen::mark_row(int row) {
  if (row >= 0 && row < static_cast<int>(dirty_rows_.size())) {
    dirty_rows_[static_cast<size_t>(row)] = true;
  }
}

void Screen::clamp_cursor() {
  cursor_row_ = std::max(0, std::min(cursor_row_, rows_ - 1));
  cursor_column_ = std::max(0, std::min(cursor_column_, columns_ - 1));
}

int Screen::resolve_width(uint32_t codepoint) const { return codepoint_width(codepoint); }

void Screen::put(uint32_t codepoint) {
  const int width = resolve_width(codepoint);
  if (width == 0) {
    // Combining mark: attach to the previous cell.
    int row = cursor_row_;
    int column = cursor_column_ - 1;
    if (column < 0 && row > 0) {
      --row;
      column = columns_ - 1;
    }
    if (row >= 0 && column >= 0) {
      // Stored as part of the codepoint (single glyph approximation).
      Cell& cell = lines_[static_cast<size_t>(row)][static_cast<size_t>(column)];
      if (cell.codepoint == ' ') cell.codepoint = 0x25CC;  // dotted circle base
      mark_row(row);
    }
    return;
  }

  if (pending_wrap_) {
    pending_wrap_ = false;
    cursor_column_ = 0;
    linefeed();
  }
  if (width == 2 && cursor_column_ == columns_ - 1) {
    if (autowrap_) {
      cursor_column_ = 0;
      linefeed();
    } else {
      cursor_column_ = columns_ - 2;
    }
  }

  Line& line = lines_[static_cast<size_t>(cursor_row_)];
  if (insert_mode_) {
    for (int i = columns_ - 1; i > cursor_column_; --i) {
      line[static_cast<size_t>(i)] = line[static_cast<size_t>(i - width)];
    }
  }
  Cell cell;
  cell.codepoint = codepoint;
  cell.attr = attr_;
  cell.set_wide(width == 2);
  line[static_cast<size_t>(cursor_column_)] = cell;
  if (width == 2) {
    Cell tail;
    tail.codepoint = 0;
    tail.attr = attr_;
    tail.set_wide_tail(true);
    line[static_cast<size_t>(cursor_column_ + 1)] = tail;
  }
  mark_row(cursor_row_);

  cursor_column_ += width;
  if (cursor_column_ >= columns_) {
    cursor_column_ = columns_ - 1;
    pending_wrap_ = autowrap_;
  }
}

void Screen::linefeed() {
  pending_wrap_ = false;
  if (cursor_row_ == scroll_bottom_) {
    scroll_up_region(scroll_top_, scroll_bottom_, 1);
  } else if (cursor_row_ < rows_ - 1) {
    ++cursor_row_;
  }
}

void Screen::carriage_return() {
  cursor_column_ = 0;
  pending_wrap_ = false;
}

void Screen::backspace() {
  pending_wrap_ = false;
  if (cursor_column_ > 0) --cursor_column_;
}

void Screen::tab(int count) {
  for (int i = 0; i < count; ++i) {
    int column = cursor_column_ + 1;
    while (column < columns_ - 1 && !tabs_[static_cast<size_t>(column)]) ++column;
    cursor_column_ = std::min(column, columns_ - 1);
  }
  pending_wrap_ = false;
}

void Screen::back_tab(int count) {
  for (int i = 0; i < count; ++i) {
    int column = cursor_column_ - 1;
    while (column > 0 && !tabs_[static_cast<size_t>(column)]) --column;
    cursor_column_ = std::max(column, 0);
  }
}

void Screen::execute(uint8_t control) {
  switch (control) {
    case 0x07: break;  // bell
    case 0x08: backspace(); break;
    case 0x09: tab(); break;
    case 0x0A:
    case 0x0B:
    case 0x0C:
      linefeed();
      if (newline_mode_) cursor_column_ = 0;
      break;
    case 0x0D: carriage_return(); break;
    case 0x0E:
    case 0x0F: break;  // SO/SI charsets
    default: break;
  }
}

void Screen::scroll_up_region(int top, int bottom, int count) {
  top = std::max(0, top);
  bottom = std::min(rows_ - 1, bottom);
  if (top >= bottom) return;
  count = std::min(count, bottom - top + 1);
  for (int i = 0; i < count; ++i) {
    Line& leaving = lines_[static_cast<size_t>(top)];
    for (int row = top; row < bottom; ++row) {
      // Move, not copy: the moved-from line is reused as the new blank bottom.
      lines_[static_cast<size_t>(row)] = std::move(lines_[static_cast<size_t>(row + 1)]);
    }
    Line& empty = lines_[static_cast<size_t>(bottom)];
    if (top == 0 && !alternate_) {
      scrollback_.push_back(std::move(leaving));
      while (scrollback_.size() > scrollback_limit_) scrollback_.pop_front();
      empty.assign(static_cast<size_t>(columns_), Cell{' ', Attr{}});
    } else {
      empty.assign(static_cast<size_t>(columns_), Cell{' ', Attr{}});
    }
  }
  for (int row = top; row <= bottom; ++row) mark_row(row);
}

void Screen::scroll_down_region(int top, int bottom, int count) {
  top = std::max(0, top);
  bottom = std::min(rows_ - 1, bottom);
  if (top >= bottom) return;
  count = std::min(count, bottom - top + 1);
  for (int i = 0; i < count; ++i) {
    for (int row = bottom; row > top; --row) {
      lines_[static_cast<size_t>(row)] = std::move(lines_[static_cast<size_t>(row - 1)]);
    }
    lines_[static_cast<size_t>(top)].assign(static_cast<size_t>(columns_), Cell{' ', Attr{}});
  }
  for (int row = top; row <= bottom; ++row) mark_row(row);
}

void Screen::scroll_up(int count) {
  scroll_up_region(scroll_top_, scroll_bottom_, count);
  pending_wrap_ = false;
}

void Screen::scroll_down(int count) {
  scroll_down_region(scroll_top_, scroll_bottom_, count);
  pending_wrap_ = false;
}

void Screen::erase_display(int mode) {
  switch (mode) {
    case 0:
      erase_line(0);
      for (int row = cursor_row_ + 1; row < rows_; ++row) {
        lines_[static_cast<size_t>(row)] = blank_line();
        mark_row(row);
      }
      break;
    case 1:
      erase_line(1);
      for (int row = 0; row < cursor_row_; ++row) {
        lines_[static_cast<size_t>(row)] = blank_line();
        mark_row(row);
      }
      break;
    case 2:
    case 3:
      for (int row = 0; row < rows_; ++row) {
        lines_[static_cast<size_t>(row)] = blank_line();
        mark_row(row);
      }
      if (mode == 3) scrollback_.clear();
      break;
    default: break;
  }
  pending_wrap_ = false;
}

void Screen::erase_line(int mode) {
  Line& line = lines_[static_cast<size_t>(cursor_row_)];
  int from = 0;
  int to = columns_ - 1;
  if (mode == 0) from = cursor_column_;
  else if (mode == 1) to = cursor_column_;
  else if (mode != 2) return;
  for (int i = from; i <= to && i < columns_; ++i) line[static_cast<size_t>(i)] = Cell{' ', Attr{}};
  mark_row(cursor_row_);
  pending_wrap_ = false;
}

void Screen::insert_lines(int count) {
  if (cursor_row_ < scroll_top_ || cursor_row_ > scroll_bottom_) return;
  scroll_down_region(cursor_row_, scroll_bottom_, count);
  cursor_column_ = 0;
}

void Screen::delete_lines(int count) {
  if (cursor_row_ < scroll_top_ || cursor_row_ > scroll_bottom_) return;
  scroll_up_region(cursor_row_, scroll_bottom_, count);
}

void Screen::insert_chars(int count) {
  Line& line = lines_[static_cast<size_t>(cursor_row_)];
  count = std::min(count, columns_ - cursor_column_);
  for (int i = columns_ - 1; i >= cursor_column_ + count; --i) {
    line[static_cast<size_t>(i)] = line[static_cast<size_t>(i - count)];
  }
  for (int i = 0; i < count; ++i) line[static_cast<size_t>(cursor_column_ + i)] = Cell{' ', Attr{}};
  mark_row(cursor_row_);
}

void Screen::delete_chars(int count) {
  Line& line = lines_[static_cast<size_t>(cursor_row_)];
  count = std::min(count, columns_ - cursor_column_);
  for (int i = cursor_column_; i < columns_ - count; ++i) {
    line[static_cast<size_t>(i)] = line[static_cast<size_t>(i + count)];
  }
  for (int i = columns_ - count; i < columns_; ++i) line[static_cast<size_t>(i)] = Cell{' ', Attr{}};
  mark_row(cursor_row_);
}

void Screen::erase_chars(int count) {
  Line& line = lines_[static_cast<size_t>(cursor_row_)];
  for (int i = cursor_column_; i < cursor_column_ + count && i < columns_; ++i) {
    line[static_cast<size_t>(i)] = Cell{' ', Attr{}};
  }
  mark_row(cursor_row_);
}

void Screen::save_cursor() {
  saved_row_ = cursor_row_;
  saved_column_ = cursor_column_;
  saved_attr_ = attr_;
}

void Screen::restore_cursor() {
  cursor_row_ = saved_row_;
  cursor_column_ = saved_column_;
  attr_ = saved_attr_;
  clamp_cursor();
}

void Screen::set_scroll_region(int top, int bottom) {
  top = std::max(0, top);
  bottom = std::min(bottom, rows_ - 1);
  if (top >= bottom) return;
  scroll_top_ = top;
  scroll_bottom_ = bottom;
  cursor_move(origin_mode_ ? top : 0, 0);
}

void Screen::reset_scroll_region() {
  scroll_top_ = 0;
  scroll_bottom_ = rows_ - 1;
}

void Screen::cursor_move(int row, int column) {
  cursor_row_ = row + (origin_mode_ ? scroll_top_ : 0);
  cursor_column_ = column;
  clamp_cursor();
  pending_wrap_ = false;
}

void Screen::cursor_up(int n) { cursor_move(std::max(origin_mode_ ? scroll_top_ : 0, cursor_row_ - std::max(1, n)), cursor_column_); }
void Screen::cursor_down(int n) { cursor_move(std::min(scroll_bottom_, cursor_row_ + std::max(1, n)), cursor_column_); }
void Screen::cursor_left(int n) { cursor_column_ = std::max(0, cursor_column_ - std::max(1, n)); pending_wrap_ = false; }
void Screen::cursor_right(int n) { cursor_column_ = std::min(columns_ - 1, cursor_column_ + std::max(1, n)); pending_wrap_ = false; }
void Screen::cursor_next_line(int n) { cursor_down(n); cursor_column_ = 0; }
void Screen::cursor_prev_line(int n) { cursor_up(n); cursor_column_ = 0; }
void Screen::cursor_column(int column) { cursor_column_ = std::max(0, std::min(column, columns_ - 1)); pending_wrap_ = false; }
void Screen::cursor_row(int row) { cursor_row_ = std::max(0, std::min(row, rows_ - 1)); pending_wrap_ = false; }

void Screen::reset_attr() { attr_ = Attr{}; }

void Screen::set_mode(int mode, bool enabled) {
  switch (mode) {
    case 4: insert_mode_ = enabled; break;
    case 6: origin_mode_ = enabled; cursor_move(0, 0); break;
    case 7: autowrap_ = enabled; break;
    case 20: newline_mode_ = enabled; break;
    case 25: cursor_visible_ = enabled; break;
    case 1000: mouse_mode_ = enabled ? 1000 : 0; break;
    case 1002: mouse_mode_ = enabled ? 1002 : 0; break;
    case 1003: mouse_mode_ = enabled ? 1003 : 0; break;
    case 1006: sgr_mouse_ = enabled; break;
    case 2004: bracketed_paste_ = enabled; break;
    case 1049:
      if (enabled && !alternate_) {
        saved_primary_ = lines_;
        saved_primary_row_ = cursor_row_;
        saved_primary_column_ = cursor_column_;
        lines_.assign(static_cast<size_t>(rows_), blank_line());
        alternate_ = true;
      } else if (!enabled && alternate_) {
        lines_ = saved_primary_;
        lines_.resize(static_cast<size_t>(rows_), blank_line());
        cursor_row_ = saved_primary_row_;
        cursor_column_ = saved_primary_column_;
        alternate_ = false;
      }
      dirty_all_ = true;
      break;
    case 47:
    case 1047:
      set_mode(1049, enabled);
      break;
    case 1048:
      if (enabled) save_cursor();
      else restore_cursor();
      break;
    default: break;
  }
}

bool Screen::mode(int which) const {
  switch (which) {
    case 4: return insert_mode_;
    case 6: return origin_mode_;
    case 7: return autowrap_;
    case 25: return cursor_visible_;
    case 2004: return bracketed_paste_;
    default: return false;
  }
}

void Screen::set_title(const std::string& title) { title_ = title; }

void Screen::full_reset() {
  lines_.assign(static_cast<size_t>(rows_), blank_line());
  scrollback_.clear();
  cursor_row_ = 0;
  cursor_column_ = 0;
  cursor_visible_ = true;
  attr_ = Attr{};
  scroll_top_ = 0;
  scroll_bottom_ = rows_ - 1;
  alternate_ = false;
  bracketed_paste_ = false;
  application_cursor_ = false;
  insert_mode_ = false;
  newline_mode_ = false;
  origin_mode_ = false;
  autowrap_ = true;
  pending_wrap_ = false;
  mouse_mode_ = 0;
  sgr_mouse_ = false;
  title_.clear();
  dirty_all_ = true;
}

const Line& Screen::line_at(int view_row) const {
  const int scrollback_size = static_cast<int>(scrollback_.size());
  if (view_row < 0) {
    static const Line empty;
    return empty;
  }
  if (view_row < scrollback_size) {
    return scrollback_[static_cast<size_t>(scrollback_size - 1 - view_row)];
  }
  const int row = view_row - scrollback_size;
  if (row >= static_cast<int>(lines_.size())) {
    static const Line empty;
    return empty;
  }
  return lines_[static_cast<size_t>(row)];
}

std::string Screen::text_range(int start_row, int start_column, int end_row, int end_column) const {
  std::string out;
  if (start_row > end_row || (start_row == end_row && start_column > end_column)) {
    std::swap(start_row, end_row);
    std::swap(start_column, end_column);
  }
  for (int row = start_row; row <= end_row; ++row) {
    const Line& line = line_at(row);
    const int from = row == start_row ? start_column : 0;
    const int to = row == end_row ? end_column : static_cast<int>(line.size()) - 1;
    std::string line_text;
    for (int column = from; column <= to && column < static_cast<int>(line.size()); ++column) {
      if (column < 0) continue;
      const Cell& cell = line[static_cast<size_t>(column)];
      if (cell.wide_tail()) continue;
      const uint32_t cp = cell.codepoint == 0 ? ' ' : cell.codepoint;
      if (cp < 0x80) {
        line_text.push_back(static_cast<char>(cp));
      } else if (cp < 0x800) {
        line_text.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        line_text.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
      } else if (cp < 0x10000) {
        line_text.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        line_text.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        line_text.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
      } else {
        line_text.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        line_text.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        line_text.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        line_text.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
      }
    }
    // Trim trailing blanks.
    while (!line_text.empty() && line_text.back() == ' ') line_text.pop_back();
    out += line_text;
    if (row != end_row) out += "\r\n";
  }
  return out;
}

}  // namespace fsc

#include <vector>
#include "terminal/vt.h"

#include <algorithm>

namespace fsc {

void VtParser::reset() {
  state_ = State::Ground;
  params_.clear();
  current_param_ = -1;
  private_marker_ = false;
  private_char_ = 0;
  intermediate_ = 0;
  osc_buffer_.clear();
  utf8_codepoint_ = 0;
  utf8_needed_ = 0;
}

void VtParser::feed(const char* data, size_t length) {
  for (size_t i = 0; i < length; ++i) utf8_byte(static_cast<uint8_t>(data[i]));
}

void VtParser::utf8_byte(uint8_t byte) {
  if (utf8_needed_ > 0) {
    if ((byte & 0xC0) == 0x80) {
      utf8_codepoint_ = (utf8_codepoint_ << 6) | (byte & 0x3F);
      if (--utf8_needed_ == 0) {
        screen_.put(utf8_codepoint_ >= utf8_min_ ? utf8_codepoint_ : 0xFFFD);
        utf8_codepoint_ = 0;
      }
      return;
    }
    utf8_needed_ = 0;
    utf8_codepoint_ = 0;
    screen_.put(0xFFFD);
  }

  if (byte < 0x80) {
    switch (state_) {
      case State::Ground: ground(byte); break;
      case State::Escape: escape(byte); break;
      case State::Csi: csi(byte); break;
      case State::Osc: osc(byte); break;
      case State::Charset:
        intermediate_ = static_cast<char>(byte);
        state_ = State::Ground;
        break;
      case State::Dcs:
        if (byte == 0x1B) state_ = State::Escape;
        else if (byte == 0x9C) state_ = State::Ground;
        break;
    }
    return;
  }

  if (byte >= 0xC2 && byte <= 0xDF) {
    utf8_codepoint_ = byte & 0x1F;
    utf8_needed_ = 1;
    utf8_min_ = 0x80;
  } else if (byte >= 0xE0 && byte <= 0xEF) {
    utf8_codepoint_ = byte & 0x0F;
    utf8_needed_ = 2;
    utf8_min_ = 0x800;
  } else if (byte >= 0xF0 && byte <= 0xF4) {
    utf8_codepoint_ = byte & 0x07;
    utf8_needed_ = 3;
    utf8_min_ = 0x10000;
  } else {
    utf8_needed_ = 0;
  }
}

void VtParser::ground(uint8_t byte) {
  if (byte == 0x1B) {
    state_ = State::Escape;
    return;
  }
  if (byte < 0x20) {
    screen_.execute(byte);
    return;
  }
  if (byte == 0x7F) return;
  if (byte < 0x80) screen_.put(byte);
}

void VtParser::escape(uint8_t byte) {
  switch (byte) {
    case '[':
      state_ = State::Csi;
      params_.clear();
      current_param_ = -1;
      private_marker_ = false;
      private_char_ = 0;
      intermediate_ = 0;
      return;
    case ']':
      state_ = State::Osc;
      osc_buffer_.clear();
      return;
    case '(':
    case ')':
    case '*':
    case '+':
      state_ = State::Charset;
      return;
    case 'P':
      state_ = State::Dcs;
      return;
    case '7': screen_.save_cursor(); break;
    case '8': screen_.restore_cursor(); break;
    case 'D': screen_.linefeed(); break;
    case 'E':
      screen_.linefeed();
      screen_.carriage_return();
      break;
    case 'M':
      if (screen_.cursor_row() == screen_.top_margin()) screen_.scroll_down(1);
      else screen_.cursor_up(1);
      break;
    case 'H': screen_.tab(); break;
    case 'c': screen_.full_reset(); break;
    default: break;
  }
  state_ = State::Ground;
}

void VtParser::csi(uint8_t byte) {
  if (byte >= '0' && byte <= '9') {
    current_param_ = (current_param_ < 0 ? 0 : current_param_) * 10 + (byte - '0');
    return;
  }
  if (byte == ';' || byte == ':') {
    params_.push_back(current_param_ < 0 ? 0 : current_param_);
    current_param_ = -1;
    return;
  }
  if (byte >= 0x3C && byte <= 0x3F) {
    private_char_ = static_cast<char>(byte);
    private_marker_ = true;
    return;
  }
  if (byte >= 0x20 && byte <= 0x2F) {
    intermediate_ = static_cast<char>(byte);
    return;
  }
  if (byte < 0x20) return;
  if (current_param_ >= 0 || !params_.empty()) {
    params_.push_back(current_param_ < 0 ? 0 : current_param_);
  }
  current_param_ = -1;
  dispatch_csi(static_cast<char>(byte));
  state_ = State::Ground;
}

void VtParser::osc(uint8_t byte) {
  if (byte == 0x07 || byte == 0x9C) {
    if (osc_) osc_(0, osc_buffer_);
    state_ = State::Ground;
    return;
  }
  if (byte == 0x1B) {
    if (osc_) osc_(0, osc_buffer_);
    state_ = State::Escape;
    return;
  }
  if (osc_buffer_.size() < 8192) osc_buffer_.push_back(static_cast<char>(byte));
}

void VtParser::dispatch_csi(char final_char) {
  auto param = [&](size_t index, int fallback) {
    if (index >= params_.size() || params_[index] == 0) return fallback;
    return params_[index];
  };
  auto raw = [&](size_t index, int fallback) {
    if (index >= params_.size()) return fallback;
    return params_[index];
  };

  switch (final_char) {
    case 'A': screen_.cursor_up(param(0, 1)); break;
    case 'B': screen_.cursor_down(param(0, 1)); break;
    case 'C': screen_.cursor_right(param(0, 1)); break;
    case 'D': screen_.cursor_left(param(0, 1)); break;
    case 'E': screen_.cursor_next_line(param(0, 1)); break;
    case 'F': screen_.cursor_prev_line(param(0, 1)); break;
    case 'G':
    case '\x60': screen_.cursor_column(param(0, 1) - 1); break;
    case 'd': screen_.cursor_row(param(0, 1) - 1); break;
    case 'H':
    case 'f': screen_.cursor_move(param(0, 1) - 1, param(1, 1) - 1); break;
    case 'J': screen_.erase_display(raw(0, 0)); break;
    case 'K': screen_.erase_line(raw(0, 0)); break;
    case 'L': screen_.insert_lines(param(0, 1)); break;
    case 'M': screen_.delete_lines(param(0, 1)); break;
    case 'P': screen_.delete_chars(param(0, 1)); break;
    case 'X': screen_.erase_chars(param(0, 1)); break;
    case '\x40': screen_.insert_chars(param(0, 1)); break;
    case 'S': screen_.scroll_up(param(0, 1)); break;
    case 'T': screen_.scroll_down(param(0, 1)); break;
    case 'h':
      for (int value : params_) screen_.set_mode(value, true);
      break;
    case 'l':
      for (int value : params_) screen_.set_mode(value, false);
      break;
    case 'm': sgr(params_); break;
    case 'r': {
      const int top = param(0, 1);
      const int bottom = param(1, screen_.rows());
      screen_.set_scroll_region(top - 1, bottom - 1);
      break;
    }
    case 's': screen_.save_cursor(); break;
    case 'u': screen_.restore_cursor(); break;
    default: break;
  }
}

void VtParser::set_color(const std::vector<int>& params, size_t start, bool foreground) {
  Color color;
  const int mode = start < params.size() ? params[start] : 0;
  if (mode == 5 && start + 1 < params.size()) {
    color.kind = Color::Kind::Indexed;
    color.index = static_cast<uint8_t>(std::clamp(params[start + 1], 0, 255));
  } else if (mode == 2 && start + 3 < params.size()) {
    color.kind = Color::Kind::Rgb;
    color.r = static_cast<uint8_t>(std::clamp(params[start + 1], 0, 255));
    color.g = static_cast<uint8_t>(std::clamp(params[start + 2], 0, 255));
    color.b = static_cast<uint8_t>(std::clamp(params[start + 3], 0, 255));
  } else {
    return;
  }
  Attr attr = screen_.attr();
  if (foreground) attr.fg = color;
  else attr.bg = color;
  screen_.set_attr(attr);
}

void VtParser::sgr(const std::vector<int>& params) {
  if (params.empty()) {
    screen_.reset_attr();
    return;
  }
  Attr attr = screen_.attr();
  for (size_t i = 0; i < params.size(); ++i) {
    const int code = params[i];
    switch (code) {
      case 0: attr = Attr{}; break;
      case 1: attr.set(Attr::Bold, true); break;
      case 2: attr.set(Attr::Dim, true); break;
      case 3: attr.set(Attr::Italic, true); break;
      case 4: attr.set(Attr::Underline, true); break;
      case 5: attr.set(Attr::Blink, true); break;
      case 7: attr.set(Attr::Reverse, true); break;
      case 9: attr.set(Attr::Strike, true); break;
      case 21:
      case 22:
        attr.set(Attr::Bold, false);
        attr.set(Attr::Dim, false);
        break;
      case 23: attr.set(Attr::Italic, false); break;
      case 24: attr.set(Attr::Underline, false); break;
      case 25: attr.set(Attr::Blink, false); break;
      case 27: attr.set(Attr::Reverse, false); break;
      case 29: attr.set(Attr::Strike, false); break;
      case 38: set_color(params, i + 1, true); return;
      case 48: set_color(params, i + 1, false); return;
      case 39: attr.fg = Color{}; break;
      case 49: attr.bg = Color{}; break;
      default:
        if (code >= 30 && code <= 37) {
          attr.fg.kind = Color::Kind::Indexed;
          attr.fg.index = static_cast<uint8_t>(code - 30);
        } else if (code >= 40 && code <= 47) {
          attr.bg.kind = Color::Kind::Indexed;
          attr.bg.index = static_cast<uint8_t>(code - 40);
        } else if (code >= 90 && code <= 97) {
          attr.fg.kind = Color::Kind::Indexed;
          attr.fg.index = static_cast<uint8_t>(code - 90 + 8);
        } else if (code >= 100 && code <= 107) {
          attr.bg.kind = Color::Kind::Indexed;
          attr.bg.index = static_cast<uint8_t>(code - 100 + 8);
        }
        break;
    }
  }
  screen_.set_attr(attr);
}

}  // namespace fsc

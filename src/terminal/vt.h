// VT100/xterm escape sequence parser feeding a Screen.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "terminal/screen.h"

namespace fsc {

class VtParser {
 public:
  explicit VtParser(Screen& screen) : screen_(screen) {}

  void feed(const char* data, size_t length);
  void reset();

  // Callback for OSC sequences (window title, clipboard, ...).
  using OscHandler = std::function<void(int command, const std::string& payload)>;
  void set_osc_handler(OscHandler handler) { osc_ = std::move(handler); }

 private:
  enum class State { Ground, Escape, Csi, Osc, Charset, Dcs };

  void ground(uint8_t byte);
  void escape(uint8_t byte);
  void csi(uint8_t byte);
  void osc(uint8_t byte);
  void dispatch_csi(char final_char);
  void sgr(const std::vector<int>& params);
  void set_color(const std::vector<int>& params, size_t start, bool foreground);
  void utf8_byte(uint8_t byte);

  Screen& screen_;
  State state_ = State::Ground;
  std::vector<int> params_;
  int current_param_ = -1;
  bool private_marker_ = false;
  char private_char_ = 0;
  char intermediate_ = 0;
  std::string osc_buffer_;
  OscHandler osc_;

  uint32_t utf8_codepoint_ = 0;
  int utf8_needed_ = 0;
  uint32_t utf8_min_ = 0;
};

}  // namespace fsc

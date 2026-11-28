// Double buffered painting helper.
#pragma once

#include "core/win.h"

namespace fsc::ui {

class BackBuffer {
 public:
  ~BackBuffer();

  // Prepares a memory DC sized to the window's client area.
  HDC begin(HWND hwnd);
  void end(HDC dc);          // blits back
  void end_rect(HDC dc, const RECT& dirty);

  HDC dc() const { return memory_dc_; }
  int width() const { return width_; }
  int height() const { return height_; }

 private:
  void ensure(int width, int height);

  HDC memory_dc_ = nullptr;
  HBITMAP bitmap_ = nullptr;
  HGDIOBJ old_bitmap_ = nullptr;
  HWND hwnd_ = nullptr;
  int width_ = 0;
  int height_ = 0;
};

}  // namespace fsc::ui

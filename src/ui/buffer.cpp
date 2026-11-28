#include "ui/buffer.h"

namespace fsc::ui {

BackBuffer::~BackBuffer() {
  if (memory_dc_ && old_bitmap_) SelectObject(memory_dc_, old_bitmap_);
  if (bitmap_) DeleteObject(bitmap_);
  if (memory_dc_) DeleteDC(memory_dc_);
}

void BackBuffer::ensure(int width, int height) {
  width = width < 1 ? 1 : width;
  height = height < 1 ? 1 : height;
  if (memory_dc_ && width == width_ && height == height_) return;
  if (memory_dc_ && old_bitmap_) {
    SelectObject(memory_dc_, old_bitmap_);
    old_bitmap_ = nullptr;
  }
  if (bitmap_) {
    DeleteObject(bitmap_);
    bitmap_ = nullptr;
  }
  if (!memory_dc_) memory_dc_ = CreateCompatibleDC(nullptr);
  HDC screen = GetDC(nullptr);
  bitmap_ = CreateCompatibleBitmap(screen, width, height);
  ReleaseDC(nullptr, screen);
  old_bitmap_ = SelectObject(memory_dc_, bitmap_);
  width_ = width;
  height_ = height;
}

HDC BackBuffer::begin(HWND hwnd) {
  hwnd_ = hwnd;
  RECT client{};
  GetClientRect(hwnd, &client);
  ensure(client.right - client.left, client.bottom - client.top);
  return memory_dc_;
}

void BackBuffer::end(HDC dc) {
  RECT client{};
  GetClientRect(hwnd_, &client);
  HDC target = GetDC(hwnd_);
  BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
  ReleaseDC(hwnd_, target);
}

void BackBuffer::end_rect(HDC dc, const RECT& dirty) {
  HDC target = GetDC(hwnd_);
  BitBlt(target, dirty.left, dirty.top, dirty.right - dirty.left, dirty.bottom - dirty.top, dc,
         dirty.left, dirty.top, SRCCOPY);
  ReleaseDC(hwnd_, target);
}

}  // namespace fsc::ui

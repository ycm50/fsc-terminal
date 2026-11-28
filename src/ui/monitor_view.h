// Server monitor: CPU / memory / disk bars plus network and load graphs.
#pragma once

#include <string>
#include <vector>

#include "core/models.h"
#include "core/win.h"

namespace fsc {

class Session;

class MonitorView {
 public:
  static constexpr const wchar_t* kClassName = L"FscMonitorView";
  static void register_class();

  MonitorView(HWND parent, int id, Session* session);
  ~MonitorView();

  HWND hwnd() const { return hwnd_; }
  void set_session(Session* session);
  // Requests a sample from the session (never blocks).
  void refresh();
  // Applies a sample produced by the worker thread.
  void apply_sample(const HostSample& sample);
  void apply_error(const std::string& message);
  const std::string& session_id() const { return session_id_; }

 private:
  static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
  LRESULT handle(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
  void paint(HDC dc, const RECT& client);
  void paint_disk_table(HDC dc, const RECT& rect);
  void paint_process_table(HDC dc, const RECT& rect);
  void paint_rate_row(HDC dc, const RECT& rect);
  int tab_at(int x, int y) const;
  void draw_meter(HDC dc, const RECT& rect, const std::wstring& label, double percent,
                  const std::wstring& detail);
  void draw_graph(HDC dc, const RECT& rect, const std::wstring& title,
                  const std::vector<double>& rx, const std::vector<double>& tx);

  Session* session_ = nullptr;
  std::string session_id_;
  HWND hwnd_ = nullptr;
  HostSample sample_;
  bool has_sample_ = false;
  std::string error_;
  int active_tab_ = 0;  // 0 内存 1 CPU 2 命令
  // Compact history for the graphs: 60 points x 2 series x 3 metrics, floats.
  static constexpr int kPoints = 60;
  float mem_series_[kPoints] = {};
  float cpu_series_[kPoints] = {};
  uint8_t series_head_ = 0;
  uint8_t series_count_ = 0;
  void push_series(const HostSample& sample);
  void paint_compact_meters(HDC dc, const RECT& rect);
  // Geometry computed while painting, reused for hit testing.
  RECT sync_button_ = {0, 0, 0, 0};
  RECT close_button_ = {0, 0, 0, 0};
  int content_height_ = 0;   // virtual height of the scrollable body
  int scroll_ = 0;           // current scroll offset in pixels
  bool close_hot_ = false;
  void scroll_by(int delta_pixels);
  RECT tabs_rect_ = {0, 0, 0, 0};
  int tab_width_ = 0;
  bool sync_hot_ = false;
  ULONGLONG last_request_ = 0;
};

}  // namespace fsc

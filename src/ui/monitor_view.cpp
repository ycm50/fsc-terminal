#include <string>
#include <vector>
#include "ui/monitor_view.h"

#include <algorithm>
#include <cstdio>

#include <windowsx.h>

#include "core/log.h"

#include "i18n/i18n.h"
#include "ui/app.h"
#include "ui/theme.h"
#include "ui/win32_util.h"

namespace fsc {

void MonitorView::register_class() { ui::register_class(kClassName, proc); }

MonitorView::MonitorView(HWND parent, int id, Session* session) : session_(session) {
  register_class();
  hwnd_ = CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 260,
                          200, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                          GetModuleHandleW(nullptr), nullptr);
  if (hwnd_) SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
}

MonitorView::~MonitorView() {
  if (hwnd_) {
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}

void MonitorView::set_session(Session* session) {
  session_ = session;
  session_id_ = session ? session->instance_id() : std::string();
  has_sample_ = false;
  error_.clear();
  scroll_ = 0;
  content_height_ = 0;
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void MonitorView::push_series(const HostSample& sample) {
  mem_series_[series_head_] = static_cast<float>(sample.mem_percent);
  cpu_series_[series_head_] = static_cast<float>(sample.cpu_percent);
  series_head_ = static_cast<uint8_t>((series_head_ + 1) % kPoints);
  if (series_count_ < kPoints) ++series_count_;
}

void MonitorView::apply_sample(const HostSample& sample) {
  sample_ = sample;
  has_sample_ = true;
  error_.clear();
  push_series(sample);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void MonitorView::apply_error(const std::string& message) {
  error_ = message;
  has_sample_ = false;
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void MonitorView::refresh() {
  if (!session_) return;
  // Coalesce: the frame also polls every 2 s, so a click right after a poll
  // should not queue a second SSH round trip.
  const ULONGLONG now = GetTickCount64();
  if (now - last_request_ < 900) return;
  last_request_ = now;
  session_->sample_host_async();  // result arrives through WM_APP_SAMPLE
}

void MonitorView::draw_meter(HDC dc, const RECT& rect, const std::wstring& label, double percent,
                             const std::wstring& detail) {
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  RECT label_rect{rect.left, rect.top, rect.right, rect.top + ui::scale(18)};
  ui::draw_text(dc, label, label_rect, colors.text_dim, nullptr,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);
  RECT value_rect{rect.left, rect.top, rect.right, rect.top + ui::scale(18)};
  wchar_t buffer[32];
  swprintf_s(buffer, L"%.0f%%", percent);
  ui::draw_text(dc, buffer, value_rect, colors.text, nullptr,
                DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

  RECT bar{rect.left, rect.top + ui::scale(20), rect.right, rect.top + ui::scale(30)};
  ui::fill_rect(dc, bar, colors.background_alt);
  RECT filled = bar;
  filled.right = bar.left + static_cast<int>((bar.right - bar.left) * percent / 100.0);
  const COLORREF color = percent > 90 ? colors.danger : (percent > 70 ? RGB(214, 160, 60) : colors.accent);
  if (filled.right > bar.left) ui::fill_rect(dc, filled, color);

  if (!detail.empty()) {
    RECT detail_rect{rect.left, rect.top + ui::scale(32), rect.right, rect.top + ui::scale(48)};
    ui::draw_text(dc, detail, detail_rect, colors.text_dim, nullptr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
  }
}

void MonitorView::draw_graph(HDC dc, const RECT& rect, const std::wstring& title,
                             const std::vector<double>& rx, const std::vector<double>& tx) {
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  RECT title_rect{rect.left, rect.top, rect.right, rect.top + ui::scale(18)};
  ui::draw_text(dc, title, title_rect, colors.text_dim, nullptr,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);

  RECT plot{rect.left, rect.top + ui::scale(20), rect.right, rect.bottom};
  ui::fill_rect(dc, plot, colors.background_alt);
  ui::frame_rect(dc, plot, colors.border);

  if (rx.size() < 2) return;
  double maximum = 1.0;
  for (double value : rx) maximum = std::max(maximum, value);
  for (double value : tx) maximum = std::max(maximum, value);

  auto draw_series = [&](const std::vector<double>& values, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, ui::scale(1) + 1, color);  // deleted below
    HGDIOBJ old = SelectObject(dc, pen);
    const int width = plot.right - plot.left;
    const int height = plot.bottom - plot.top;
    const size_t count = values.size();
    POINT previous{};
    for (size_t i = 0; i < count; ++i) {
      const int x = plot.left + static_cast<int>(width * static_cast<double>(i) /
                                                 static_cast<double>(count - 1));
      const int y = plot.bottom - 2 -
                    static_cast<int>((height - 4) * std::min(1.0, values[i] / maximum));
      if (i == 0) {
        previous = POINT{x, y};
      } else {
        MoveToEx(dc, previous.x, previous.y, nullptr);
        LineTo(dc, x, y);
        previous = POINT{x, y};
      }
    }
    SelectObject(dc, old);
    DeleteObject(pen);
  };
  draw_series(tx, colors.success);
  draw_series(rx, colors.accent);

  wchar_t buffer[64];
  swprintf_s(buffer, L"峰值 %.1f KiB/s", maximum);
  RECT scale_rect{plot.left + ui::scale(4), plot.top + ui::scale(2), plot.right - ui::scale(4),
                  plot.top + ui::scale(18)};
  ui::draw_text(dc, buffer, scale_rect, colors.text_dim, nullptr,
                DT_RIGHT | DT_TOP | DT_SINGLELINE);
}

// The three tabs were merged into one table, so nothing is hit-testable here.
int MonitorView::tab_at(int x, int y) const {
  (void)x;
  (void)y;
  return -1;
}

void MonitorView::paint_rate_row(HDC dc, const RECT& rect) {
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  char rx_text[32];
  char tx_text[32];
  std::snprintf(rx_text, sizeof(rx_text), "%.1f KiB/s", sample_.net_rx_kbps);
  std::snprintf(tx_text, sizeof(tx_text), "%.1f KiB/s", sample_.net_tx_kbps);
  const int cell = (rect.right - rect.left) / 4;
  const wchar_t* labels[4] = {L"↓ 下行", L"↑ 上行", L"延迟", L"IP"};
  std::wstring values[4] = {ui::wide(rx_text), ui::wide(tx_text),
                            ui::wide(sample_.latency_ms >= 0
                                         ? std::to_string(sample_.latency_ms) + " ms"
                                         : "-"),
                            ui::wide(sample_.ip)};
  for (int i = 0; i < 4; ++i) {
    RECT cell_rect{rect.left + i * cell, rect.top, rect.left + (i + 1) * cell, rect.bottom};
    ui::draw_text(dc, labels[i], RECT{cell_rect.left, cell_rect.top, cell_rect.right,
                                      cell_rect.top + rect.bottom - rect.top / 2},
                  colors.text_dim, ui::small_font(), DT_LEFT | DT_TOP | DT_SINGLELINE);
    ui::draw_text(dc, values[i],
                  RECT{cell_rect.left, cell_rect.top + ui::scale(16), cell_rect.right, rect.bottom},
                  colors.text, nullptr, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
  }
}

void MonitorView::paint_disk_table(HDC dc, const RECT& rect) {
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  const int row_height = ui::scale(20);

  // Column geometry: path | used total | available | bar+percent.
  const int percent_width = ui::scale(42);
  const int bar_width = ui::scale(56);
  const int avail_width = ui::scale(96);
  const int used_width = ui::scale(158);
  const int right = static_cast<int>(rect.right) - ui::scale(6);
  const int gap = ui::scale(14);
  const int bar_left = right - percent_width - bar_width;
  // The available column ends one gap before the bar so digits never touch it.
  const int avail_right = bar_left - gap;
  const int avail_left = avail_right - avail_width;
  const int used_left = avail_left - used_width - gap;

  RECT header{rect.left, rect.top, rect.right, rect.top + row_height};
  ui::fill_rect(dc, header, colors.background_alt);
  ui::draw_text(dc, L"路径",
                RECT{header.left + ui::scale(6), header.top, used_left, header.bottom},
                colors.text_dim, ui::small_font(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
  ui::draw_text(dc, L"已用 / 总量",
                RECT{used_left, header.top, avail_left, header.bottom}, colors.text_dim,
                ui::small_font(), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
  ui::draw_text(dc, L"可用", RECT{avail_left, header.top, avail_right, header.bottom},
                colors.text_dim, ui::small_font(), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
  ui::draw_text(dc, L"使用率",
                RECT{bar_left, header.top, right, header.bottom}, colors.text_dim,
                ui::small_font(), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

  int y = header.bottom;
  for (int i = 0; i < sample_.disk_count; ++i) {
    const DiskEntry& disk = sample_.disks[i];
    if (y + row_height > rect.bottom) break;
    RECT row{rect.left, y, rect.right, y + row_height};
    if (i % 2) ui::fill_rect(dc, row, colors.table_alt);
    ui::draw_text(dc, ui::wide(disk.mount),
                  RECT{row.left + ui::scale(6), row.top, used_left, row.bottom}, colors.text,
                  ui::small_font(),
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    const uint64_t used = disk.total > disk.available ? disk.total - disk.available : 0;
    char used_text[64];
    std::snprintf(used_text, sizeof(used_text), "%s / %s",
                  format_bytes(used).c_str(), format_bytes(disk.total).c_str());
    ui::draw_text(dc, ui::wide(used_text),
                  RECT{used_left, row.top, avail_left, row.bottom}, colors.text_dim,
                  ui::small_font(), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    ui::draw_text(dc, ui::wide(format_bytes(disk.available)),
                  RECT{avail_left, row.top, avail_right, row.bottom}, colors.text_dim,
                  ui::small_font(), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    // Occupancy bar + percentage, the thing the user actually wants to see.
    const double percent = disk.total
                               ? 100.0 * static_cast<double>(used) / static_cast<double>(disk.total)
                               : 0.0;
    const COLORREF color = percent > 90 ? colors.danger
                           : percent > 75 ? RGB(214, 160, 60)
                                          : colors.accent;
    RECT bar{bar_left, row.top + ui::scale(6), bar_left + bar_width, row.bottom - ui::scale(6)};
    ui::fill_rect(dc, bar, colors.background_alt);
    RECT filled = bar;
    filled.right = bar.left + static_cast<int>((bar.right - bar.left) * percent / 100.0);
    if (filled.right > bar.left) ui::fill_rect(dc, filled, color);
    wchar_t ratio[16];
    swprintf_s(ratio, L"%.0f%%", percent);
    ui::draw_text(dc, ratio, RECT{bar.right + ui::scale(2), row.top, right, row.bottom}, color,
                  ui::small_font(), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    y += row_height;
  }
  if (sample_.disk_count == 0) {
    ui::draw_text(dc, L"没有可显示的挂载点",
                  RECT{rect.left + ui::scale(6), y, rect.right, y + row_height}, colors.text_dim,
                  ui::small_font(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
  }
}

void MonitorView::paint_process_table(HDC dc, const RECT& rect) {
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  const int row_height = ui::scale(20);

  // Column geometry: command takes the rest, the two numeric columns are fixed.
  const int cpu_width = ui::scale(58);
  const int mem_width = ui::scale(58);
  const int name_right = rect.right - cpu_width - mem_width;

  RECT header{rect.left, rect.top, rect.right, rect.top + row_height};
  ui::fill_rect(dc, header, colors.background_alt);
  ui::draw_text(dc, L"命令",
                RECT{header.left + ui::scale(6), header.top, name_right, header.bottom},
                colors.text_dim, ui::small_font(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
  ui::draw_text(dc, L"CPU",
                RECT{name_right, header.top, name_right + cpu_width, header.bottom},
                colors.text_dim, ui::small_font(), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
  ui::draw_text(dc, L"内存",
                RECT{name_right + cpu_width, header.top, rect.right - ui::scale(6), header.bottom},
                colors.text_dim, ui::small_font(), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

  int y = header.bottom;
  for (int i = 0; i < sample_.process_count; ++i) {
    const ProcessEntry& process = sample_.processes[i];
    if (y + row_height > rect.bottom) break;
    RECT row{rect.left, y, rect.right, y + row_height};
    if (i % 2) ui::fill_rect(dc, row, colors.table_alt);
    ui::draw_text(dc, ui::wide(process.command),
                  RECT{row.left + ui::scale(6), row.top, name_right, row.bottom}, colors.text,
                  ui::small_font(),
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    wchar_t cpu_text[24];
    swprintf_s(cpu_text, L"%.1f%%", process.cpu);
    ui::draw_text(dc, cpu_text, RECT{name_right, row.top, name_right + cpu_width, row.bottom},
                  colors.text_dim, ui::small_font(),
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    wchar_t mem_text[24];
    swprintf_s(mem_text, L"%.1f%%", process.mem);
    ui::draw_text(dc, mem_text,
                  RECT{name_right + cpu_width, row.top, row.right - ui::scale(6), row.bottom},
                  colors.text_dim, ui::small_font(),
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    y += row_height;
  }
  if (sample_.process_count == 0) {
    ui::draw_text(dc, L"暂无进程数据",
                  RECT{rect.left + ui::scale(6), y, rect.right, y + row_height}, colors.text_dim,
                  ui::small_font(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
  }
}

void MonitorView::paint_compact_meters(HDC dc, const RECT& rect) {
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  struct Item {
    const wchar_t* label;
    double percent;
    std::wstring detail;
  };
  const Item items[3] = {
      {i18n::t("monitor.memory").c_str(), sample_.mem_percent,
       ui::wide(format_bytes(sample_.mem_used)) + L" / " + ui::wide(format_bytes(sample_.mem_total))},
      {i18n::t("monitor.swap").c_str(),
       sample_.swap_total ? 100.0 * static_cast<double>(sample_.swap_used) /
                                static_cast<double>(sample_.swap_total)
                          : 0.0,
       sample_.swap_total ? ui::wide(format_bytes(sample_.swap_used)) + L" / " +
                                ui::wide(format_bytes(sample_.swap_total))
                          : std::wstring(L"-")},
      {L"CPU", sample_.cpu_percent, L""}};

  const int width = static_cast<int>(rect.right - rect.left);
  const int row_height = ui::scale(18);
  const int label_width = ui::scale(36);
  const int percent_width = ui::scale(38);
  const int detail_width = width > ui::scale(420) ? ui::scale(160) : 0;
  const int gap = ui::scale(6);

  int y = rect.top;
  for (int i = 0; i < 3; ++i) {
    if (y + row_height > rect.bottom) break;
    const RECT row{rect.left, y, rect.right, y + row_height};

    ui::draw_text(dc, items[i].label,
                  RECT{row.left, row.top, row.left + label_width, row.bottom}, colors.text_dim,
                  ui::small_font(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    wchar_t percent[16];
    swprintf_s(percent, L"%.0f%%", items[i].percent);
    ui::draw_text(dc, percent, RECT{row.right - percent_width, row.top, row.right, row.bottom},
                  colors.text, ui::small_font(), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    int right_edge = row.right - percent_width - gap;
    if (detail_width > 0) {
      ui::draw_text(dc, items[i].detail,
                    RECT{right_edge - detail_width, row.top, right_edge, row.bottom},
                    colors.text_dim, ui::small_font(),
                    DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
      right_edge -= detail_width + gap;
    }

    RECT bar{row.left + label_width + gap, row.top + ui::scale(5), right_edge,
             row.bottom - ui::scale(5)};
    if (bar.right > bar.left + ui::scale(10)) {
      ui::fill_rect(dc, bar, colors.background_alt);
      RECT filled = bar;
      filled.right = bar.left + static_cast<int>((bar.right - bar.left) * items[i].percent / 100.0);
      const COLORREF color = items[i].percent > 90 ? colors.danger
                             : items[i].percent > 70 ? RGB(214, 160, 60)
                                                     : colors.accent;
      if (filled.right > bar.left) ui::fill_rect(dc, filled, color);
    }
    y += row_height;
  }
}

void MonitorView::scroll_by(int delta_pixels) {
  const int max_scroll = std::max(0, content_height_);
  scroll_ = std::max(0, std::min(max_scroll, scroll_ + delta_pixels));
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void MonitorView::paint(HDC dc, const RECT& client) {
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  ui::fill_rect(dc, client, colors.background_panel);
  const int width = static_cast<int>(client.right);
  const int height = static_cast<int>(client.bottom);

  // ---- fixed header ---------------------------------------------------
  const int header_height = ui::scale(32);
  RECT header{0, 0, width, header_height};
  ui::fill_rect(dc, header, colors.background_alt);
  ui::draw_text(dc, has_sample_ ? ui::wide(sample_.hostname) : L"未连接",
                RECT{ui::scale(8), 0, width - ui::scale(120), ui::scale(17)}, colors.text,
                ui::default_font(true), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
  ui::draw_text(dc, has_sample_ ? ui::wide(sample_.os_name) : L"",
                RECT{ui::scale(8), ui::scale(15), width - ui::scale(120), ui::scale(31)},
                colors.text_dim, ui::small_font(),
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

  sync_button_ = RECT{width - ui::scale(104), ui::scale(5), width - ui::scale(36), ui::scale(27)};
  ui::draw_rounded_rect(dc, sync_button_,
                        sync_hot_ ? colors.accent_dim : colors.background_panel, ui::scale(5));
  const int dot = ui::scale(6);
  ui::fill_rect(dc,
                RECT{sync_button_.left + ui::scale(7), sync_button_.top + ui::scale(8),
                     sync_button_.left + ui::scale(7) + dot,
                     sync_button_.top + ui::scale(8) + dot},
                has_sample_ ? colors.success : colors.danger);
  ui::draw_text(dc, L"同步",
                RECT{sync_button_.left + ui::scale(16), sync_button_.top, sync_button_.right,
                     sync_button_.bottom},
                colors.text, ui::small_font(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);

  close_button_ = RECT{width - ui::scale(30), ui::scale(5), width - ui::scale(6), ui::scale(27)};
  ui::draw_rounded_rect(dc, close_button_, close_hot_ ? colors.danger : colors.background_panel,
                        ui::scale(5));
  ui::draw_text(dc, L"×", close_button_, close_hot_ ? RGB(255, 255, 255) : colors.text_dim,
                ui::small_font(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);

  // ---- band layout ----------------------------------------------------
  // Everything is measured first, then the graph absorbs whatever is left, so
  // nothing is ever clipped in half. Scrolling only kicks in for tiny panels.
  const int view_top = header_height;
  const int view_height = std::max(0, height - view_top);
  if (view_height <= 0) return;

  int meters = 0;
  int meta = 0;
  int caption = 0;
  int rates = 0;
  int disks = 0;
  int processes = 0;
  if (has_sample_) {
    meters = ui::scale(56);
    meta = ui::scale(18);
    caption = ui::scale(20);
    rates = ui::scale(40);
    // The table is always fully visible: CPU top 5 plus a header row.
    processes = ui::scale(20) * (sample_.process_count + 1);
    if (sample_.disk_count > 0) disks = ui::scale(20) * (sample_.disk_count + 1);
  }
  const int fixed = meters + meta + caption + rates + disks + processes;
  // Content may be shorter than the viewport: never scroll in that case.
  const int content = fixed;
  content_height_ = content;
  scroll_ = std::max(0, std::min(scroll_, std::max(0, content - view_height)));

  const int saved = SaveDC(dc);
  IntersectClipRect(dc, 0, view_top, width, height);

  int y = view_top - scroll_;
  if (has_sample_) {
    paint_compact_meters(dc, RECT{ui::scale(8), y, width - ui::scale(8), y + meters});
    y += meters;
    wchar_t meta_text[200];
    swprintf_s(meta_text, L"运行 %s   负载 %.2f %.2f %.2f", ui::wide(sample_.uptime).c_str(),
               sample_.load1, sample_.load5, sample_.load15);
    ui::draw_text(dc, meta_text, RECT{ui::scale(8), y, width - ui::scale(8), y + meta},
                  colors.text_dim, ui::small_font(),
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    y += meta;

    // One table, three columns — CPU usage top five, like FinalShell.
    RECT caption_rect{0, y, width, y + caption};
    ui::fill_rect(dc, caption_rect, colors.background);
    ui::draw_text(dc, L"CPU 占用前 5",
                  RECT{ui::scale(8), caption_rect.top, width - ui::scale(8), caption_rect.bottom},
                  colors.text, ui::small_font(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    y += caption;
    paint_process_table(dc, RECT{0, y, width, y + processes});
    y += processes;
  }

  if (has_sample_ && rates > 0) {
    ui::fill_rect(dc, RECT{0, y, width, y + rates}, colors.background_alt);
    paint_rate_row(dc, RECT{ui::scale(8), y + ui::scale(2), width - ui::scale(8), y + rates});
    y += rates;
  }
  if (has_sample_ && disks > 0) {
    paint_disk_table(dc, RECT{0, y, width, y + disks});
    y += disks;
  }

  if (!error_.empty()) {
    ui::draw_text(dc, ui::wide(error_),
                  RECT{ui::scale(8), y, width - ui::scale(8), y + ui::scale(30)}, colors.danger,
                  ui::small_font(), DT_LEFT | DT_TOP | DT_WORDBREAK);
  }

  RestoreDC(dc, saved);

  // Scrollbar hint only when the content really overflows.
  if (content_height_ > view_height) {
    const int track = view_height - ui::scale(4);
    const int thumb = std::max(ui::scale(18), track * view_height / content_height_);
    const int max_scroll = std::max(1, content_height_ - view_height);
    const int offset = track - thumb;
    const int thumb_top = view_top + ui::scale(2) + offset * scroll_ / max_scroll;
    ui::fill_rect(dc, RECT{width - ui::scale(5), view_top + ui::scale(2), width - ui::scale(2),
                           view_top + ui::scale(2) + track},
                  colors.background_alt);
    ui::fill_rect(dc,
                  RECT{width - ui::scale(5), thumb_top, width - ui::scale(2), thumb_top + thumb},
                  colors.border);
  }
}

LRESULT CALLBACK MonitorView::proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  MonitorView* self = reinterpret_cast<MonitorView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (!self) return DefWindowProcW(hwnd, message, wparam, lparam);
  return self->handle(hwnd, message, wparam, lparam);
}

LRESULT MonitorView::handle(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  switch (message) {
    case WM_ERASEBKGND:
      return 1;
    case WM_LBUTTONDOWN: {
      const int x = GET_X_LPARAM(lparam);
      const int y = GET_Y_LPARAM(lparam);
      // 关闭 button
      if (x >= close_button_.left && x < close_button_.right && y >= close_button_.top &&
          y < close_button_.bottom) {
        log_msg("monitor: close clicked");
        if (HWND owner = GetParent(hwnd)) PostMessageW(owner, WM_COMMAND, MAKEWPARAM(4001, 0), 0);
        return 0;
      }
      // 同步 button
      if (x >= sync_button_.left && x < sync_button_.right && y >= sync_button_.top &&
          y < sync_button_.bottom) {
        log_msg("monitor: sync clicked");
        refresh();
        return 0;
      }
      return 0;
    }
    case WM_MOUSEMOVE: {
      const int x = GET_X_LPARAM(lparam);
      const int y = GET_Y_LPARAM(lparam);
      const bool hot_sync = x >= sync_button_.left && x < sync_button_.right &&
                            y >= sync_button_.top && y < sync_button_.bottom;
      const bool hot_close = x >= close_button_.left && x < close_button_.right &&
                             y >= close_button_.top && y < close_button_.bottom;
      if (hot_sync != sync_hot_ || hot_close != close_hot_) {
        sync_hot_ = hot_sync;
        close_hot_ = hot_close;
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&track);
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_MOUSEWHEEL: {
      const int delta = GET_WHEEL_DELTA_WPARAM(wparam);
      scroll_by(delta > 0 ? -ui::scale(36) : ui::scale(36));
      return 0;
    }
    case WM_MOUSELEAVE:
      if (sync_hot_ || close_hot_) {
        sync_hot_ = false;
        close_hot_ = false;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      RECT client{};
      GetClientRect(hwnd, &client);
      paint(dc, client);
      EndPaint(hwnd, &ps);
      return 0;
    }
    default: break;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

}  // namespace fsc

#include <string>
#include <vector>
#include "ui/tree_view.h"

#include <algorithm>
#include <map>

#include <windowsx.h>

#include "core/log.h"
#include "i18n/i18n.h"
#include "ui/app.h"
#include "ui/dialogs.h"
#include "ui/theme.h"
#include "ui/win32_util.h"

namespace fsc {
namespace {

constexpr int kDragThreshold = 4;

}  // namespace

void ServerList::register_class() { ui::register_class(kClassName, proc); }

ServerList::ServerList(HWND parent, int id, App* app) : app_(app), parent_(parent) {
  register_class();
  hwnd_ = CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                          0, 0, 240, 400, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                          GetModuleHandleW(nullptr), nullptr);
  if (hwnd_) SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
  row_height_ = ui::scale(54);  // two text lines + padding, no overlap
  reload();
}

ServerList::~ServerList() {
  if (hwnd_) {
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}

void ServerList::reload() {
  rows_.clear();
  if (!app_) return;
  std::map<std::string, std::vector<const Server*>> groups;
  for (const auto& server : app_->config().servers()) {
    groups[server.group].push_back(&server);
  }
  for (const auto& entry : groups) {
    Row group;
    group.is_group = true;
    group.group = entry.first;
    group.label = entry.first.empty() ? std::string("默认分组") : entry.first;
    const bool collapsed =
        std::find(collapsed_.begin(), collapsed_.end(), entry.first) != collapsed_.end();
    rows_.push_back(group);
    if (collapsed) continue;
    for (const Server* server : entry.second) {
      Row row;
      row.group = entry.first;
      row.server_id = server->id;
      row.label = server->label();
      row.detail = server->user + "@" + server->host + ":" + std::to_string(server->port);
      row.depth = 1;
      if (Session* current = app_->find_session(server->id)) {
        row.online = current->connected() || current->phase() == Session::Phase::Pending;
      } else {
        row.online = false;
      }
      rows_.push_back(row);
    }
  }
  if (rows_.empty()) {
    Row hint;
    hint.label = ui::utf8(i18n::t("tree.empty"));
    hint.is_group = false;
    rows_.push_back(hint);
  }
  InvalidateRect(hwnd_, nullptr, FALSE);
}

std::string ServerList::selected_server_id() const {
  if (selected_ < 0 || selected_ >= static_cast<int>(rows_.size())) return {};
  return rows_[static_cast<size_t>(selected_)].server_id;
}

int ServerList::row_at(int y) const {
  const int top = ui::scale(30);  // header height, same as paint()
  if (y < top) return -1;
  const int index = (y - top + scroll_) / row_height_;
  if (index < 0 || index >= static_cast<int>(rows_.size())) return -1;
  return index;
}

void ServerList::paint(HDC dc, const RECT& client) {
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  ui::fill_rect(dc, client, colors.background_panel);

  // Header.
  RECT header{0, 0, client.right, ui::scale(30)};
  ui::fill_rect(dc, header, colors.background_alt);
  ui::draw_text(dc, i18n::t("tree.title"),
                RECT{ui::scale(10), 0, static_cast<int>(client.right), ui::scale(30)}, colors.text,
                ui::default_font(true), DT_LEFT | DT_VCENTER | DT_SINGLELINE);

  const int available = client.bottom - ui::scale(30);
  const int first = scroll_ / row_height_;
  const int visible = available / row_height_ + 2;
  for (int index = first; index < first + visible && index < static_cast<int>(rows_.size());
       ++index) {
    const Row& row = rows_[static_cast<size_t>(index)];
    const int y = ui::scale(30) + index * row_height_ - scroll_;
    if (y > client.bottom || y + row_height_ < ui::scale(30)) continue;
    RECT row_rect{0, y, client.right, y + row_height_};
    if (index == selected_) ui::fill_rect(dc, row_rect, colors.selection);
    else if (index == hover_) ui::fill_rect(dc, row_rect, colors.background_alt);

    if (row.is_group) {
      RECT text_rect{ui::scale(12), y, static_cast<int>(client.right) - ui::scale(8),
                     y + row_height_};
      ui::draw_text(dc, ui::wide(row.label), text_rect, colors.text_dim, ui::default_font(true),
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
      continue;
    }
    // Status dot.
    const int dot_x = ui::scale(12);
    const int dot_size = ui::scale(6);
    const int dot_y = y + (row_height_ - dot_size) / 2;
    RECT dot{dot_x, dot_y, dot_x + dot_size, dot_y + dot_size};
    ui::fill_rect(dc, dot, row.online ? colors.success : colors.text_dim);

    // Two fixed lines, each with its own height: nothing can overlap.
    const int line_height = row_height_ / 2;
    const int text_left = ui::scale(26);
    const int text_right = static_cast<int>(client.right) - ui::scale(8);
    RECT title{text_left, y + ui::scale(4), text_right, y + ui::scale(4) + line_height};
    ui::draw_text(dc, ui::wide(row.label), title, colors.text, ui::default_font(false),
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    RECT detail{text_left, y + ui::scale(2) + line_height, text_right, y + row_height_ - ui::scale(2)};
    ui::draw_text(dc, ui::wide(row.detail), detail, colors.text_dim, ui::small_font(),
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
  }
  // Bottom toolbar.
  RECT footer{0, client.bottom - ui::scale(32), client.right, client.bottom};
  ui::fill_rect(dc, footer, colors.background_alt);
  ui::draw_text(dc, L"右键连接 · 双击打开", footer, colors.text_dim, nullptr,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

void ServerList::send_command(int command) {
  log_msg("tree: send_command %d selected=%s", command, selected_server_id().c_str());
  if (parent_) SendMessageW(parent_, WM_COMMAND, MAKEWPARAM(command, 0), 0);
}

void ServerList::show_context_menu(int x, int y) {
  const int index = row_at(y);
  if (index >= 0) selected_ = index;
  const bool has_server = !selected_server_id().empty();
  HMENU menu = CreatePopupMenu();
  AppendMenuW(menu, MF_STRING, kCmdConnect, i18n::t("tree.connect").c_str());
  AppendMenuW(menu, MF_STRING, kCmdSftp, i18n::t("tree.sftp").c_str());
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kCmdNew, i18n::t("tree.new").c_str());
  AppendMenuW(menu, MF_STRING | (has_server ? 0 : MF_GRAYED), kCmdEdit,
              i18n::t("tree.edit").c_str());
  AppendMenuW(menu, MF_STRING | (has_server ? 0 : MF_GRAYED), kCmdDuplicate,
              i18n::t("tree.duplicate").c_str());
  AppendMenuW(menu, MF_STRING | (has_server ? 0 : MF_GRAYED), kCmdDelete,
              i18n::t("tree.delete").c_str());
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kCmdImport, i18n::t("menu.file.import").c_str());

  POINT point{x, y};
  ClientToScreen(hwnd_, &point);
  const int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0,
                                     hwnd_, nullptr);
  DestroyMenu(menu);
  if (command) send_command(command);
}

LRESULT CALLBACK ServerList::proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  ServerList* self = reinterpret_cast<ServerList*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (!self) return DefWindowProcW(hwnd, message, wparam, lparam);
  return self->handle(hwnd, message, wparam, lparam);
}

LRESULT ServerList::handle(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  switch (message) {
    case WM_ERASEBKGND: {
      return 1;
    }
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      RECT client{};
      GetClientRect(hwnd, &client);
      paint(dc, client);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_LBUTTONDOWN: {
      SetFocus(hwnd);
      const int index = row_at(GET_Y_LPARAM(lparam));
      log_msg("tree: click y=%d top=%d row_h=%d scroll=%d -> index=%d", GET_Y_LPARAM(lparam),
              ui::scale(30), row_height_, scroll_, index);
      if (index >= 0) {
        Row& row = rows_[static_cast<size_t>(index)];
        if (row.is_group) {
          auto it = std::find(collapsed_.begin(), collapsed_.end(), row.group);
          if (it == collapsed_.end()) collapsed_.push_back(row.group);
          else collapsed_.erase(it);
          reload();
          return 0;
        }
        selected_ = index;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_LBUTTONDBLCLK: {
      const int index = row_at(GET_Y_LPARAM(lparam));
      if (index >= 0) {
        selected_ = index;
        if (!selected_server_id().empty()) send_command(kCmdConnect);
      }
      return 0;
    }
    case WM_MOUSEMOVE: {
      const int index = row_at(GET_Y_LPARAM(lparam));
      if (index >= 0) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&track);
      }
      if (index != hover_) {
        log_msg("tree: hover y=%d -> index=%d", GET_Y_LPARAM(lparam), index);
        hover_ = index;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      hover_ = -1;
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_MOUSEWHEEL: {
      const int delta = GET_WHEEL_DELTA_WPARAM(wparam);
      RECT client{};
      GetClientRect(hwnd, &client);
      const int content = static_cast<int>(rows_.size()) * row_height_;
      const int page = client.bottom - ui::scale(30);
      const int maximum = std::max(0, content - page);
      scroll_ = std::max(0, std::min(maximum, scroll_ - delta / 120 * row_height_));
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_RBUTTONUP:
      show_context_menu(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
      return 0;
    case WM_KEYDOWN: {
      if (wparam == VK_RETURN && !selected_server_id().empty()) send_command(kCmdConnect);
      return 0;
    }
    default: break;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

}  // namespace fsc

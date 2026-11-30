#include <thread>
#include <vector>
#include "ui/file_panel.h"

#include <algorithm>
#include <memory>

#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>

#include "core/log.h"
#include "core/path_input.h"
#include "i18n/i18n.h"
#include "ui/app.h"
#include "ui/dialogs.h"
#include "ui/theme.h"
#include "ui/win32_util.h"

namespace fsc {
namespace {

std::string parent_path(const std::string& path, bool windows) {
  const char separator = windows ? '\\' : '/';
  if (path.empty()) return path;
  std::string trimmed = path;
  while (trimmed.size() > 1 && (trimmed.back() == separator)) trimmed.pop_back();
  const size_t position = trimmed.find_last_of(windows ? "\\/" : "/");
  if (position == std::string::npos) return windows ? trimmed : "/";
  if (position == 0) return std::string(1, separator);
  if (windows && position == 2 && trimmed[1] == ':') return trimmed.substr(0, 3);
  return trimmed.substr(0, position);
}

std::string file_time(int64_t seconds) {
  if (seconds <= 0) return "-";
  const time_t value = static_cast<time_t>(seconds);
  tm parts{};
  if (localtime_s(&parts, &value) != 0) return "-";
  char buffer[32];
  snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d %02d:%02d", parts.tm_year + 1900,
           parts.tm_mon + 1, parts.tm_mday, parts.tm_hour, parts.tm_min);
  return buffer;
}

}  // namespace

void FilePanel::register_class() { ui::register_class(kClassName, proc); }

FilePanel::FilePanel(HWND parent, int id, Session* session, bool local_side)
    : session_(session), local_side_(local_side), parent_(parent) {
  register_class();
  hwnd_ = CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                          0, 0, 400, 300, parent,
                          reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                          GetModuleHandleW(nullptr), nullptr);
  if (hwnd_) {
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    create_path_edit(hwnd_, kPathEditId);
  }
  row_height_ = ui::scale(24);
  layout_path_edit();
  // The local pane starts empty: the user picks a folder, or uploads from the
  // remote pane's context menu (which opens the file picker directly).
}

// The path bar is a real EDIT: paths with blanks, quotes or CJK characters are
// typed or pasted in, which a self drawn bar cannot accept.
void FilePanel::create_path_edit(HWND parent, int id) {
  path_edit_ = CreateWindowExW(
      WS_EX_CLIENTEDGE, L"EDIT", L"",
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, parent,
      reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
  if (!path_edit_) return;
  SendMessageW(path_edit_, WM_SETFONT, reinterpret_cast<WPARAM>(ui::small_font()), TRUE);
  // Enter commits, Esc reverts; both are handled in the subclass procedure so
  // the panel's own key handling never sees them.
  SetWindowSubclass(path_edit_, edit_proc, id, reinterpret_cast<DWORD_PTR>(this));
  // No EM_SETCUEBANNER here: the program carries no Common-Controls 6 manifest,
  // so the placeholder is painted by the subclass procedure instead.
  SetWindowTextW(path_edit_, L"");
  // Hidden until the user clicks an empty spot of the breadcrumb bar.
  ShowWindow(path_edit_, SW_HIDE);
}

// Swaps the breadcrumb bar for the address box. Called when a click lands on
// the blank part of the bar (a click on a crumb still navigates that level).
void FilePanel::begin_edit_path() {
  if (editing_path_ || !path_edit_) return;
  editing_path_ = true;
  hover_crumb_ = -1;
  // Start from the normalised path so a small edit does not have to be retyped.
  const std::wstring text = ui::wide(path_);
  SetWindowTextW(path_edit_, text.c_str());
  layout_path_edit();
  ShowWindow(path_edit_, SW_SHOW);
  SetFocus(path_edit_);
  SendMessageW(path_edit_, EM_SETSEL, 0, -1);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

// Leaves edit mode. commit = false throws the draft away (Esc, focus loss).
void FilePanel::end_edit_path(bool commit) {
  if (!editing_path_) return;
  editing_path_ = false;
  if (path_edit_) ShowWindow(path_edit_, SW_HIDE);
  InvalidateRect(hwnd_, nullptr, FALSE);
  if (commit) commit_path_edit();
}

// Keeps the edit box in step with path_, without stomping on what the user is
// typing right now (that would fight the caret on every repaint).
void FilePanel::sync_path_edit() {
  if (!path_edit_ || !editing_path_) return;
  if (GetFocus() == path_edit_) return;
  std::wstring text = ui::wide(path_);
  if (local_side_ && text.empty()) text = i18n::t("file.this_pc");
  if (!local_side_ && text.empty()) text = L"";
  if (GetWindowTextLengthW(path_edit_) == static_cast<int>(text.size())) {
    std::wstring current(static_cast<size_t>(text.size()) + 1, L'\0');
    GetWindowTextW(path_edit_, current.data(), static_cast<int>(current.size()));
    current.resize(static_cast<size_t>(text.size()));
    if (current == text) return;
  }
  SetWindowTextW(path_edit_, text.c_str());
}

void FilePanel::focus_self() {
  if (hwnd_) SetFocus(hwnd_);
}

void FilePanel::layout_path_edit() {
  if (!path_edit_ || !hwnd_) return;
  RECT client{};
  GetClientRect(hwnd_, &client);
  const int bar_height = ui::scale(kPathBarHeight);
  const int top = ui::scale(28);
  MoveWindow(path_edit_, ui::scale(6), top + ui::scale(3),
             std::max(ui::scale(40), static_cast<int>(client.right) - ui::scale(12)),
             std::max(ui::scale(18), bar_height - ui::scale(6)), TRUE);
}

// Applies whatever is in the edit box: typed paths (quotes included) go through
// resolve_path_input, which also expands "~" on the remote side.
void FilePanel::commit_path_edit() {
  if (!path_edit_) return;
  const int length = GetWindowTextLengthW(path_edit_);
  std::wstring typed(static_cast<size_t>(length) + 1, L'\0');
  GetWindowTextW(path_edit_, typed.data(), length + 1);
  typed.resize(static_cast<size_t>(length));

  if (local_side_ && typed == i18n::t("file.this_pc")) {
    navigate_async("");
    return;
  }
  const std::string path = resolve_path_input(ui::utf8(typed), local_side_, home_);
  log_msg("files[%s]: typed path '%s' -> '%s'", local_side_ ? "local" : "remote",
          ui::utf8(typed).c_str(), path.c_str());
  navigate_async(path);
}

LRESULT CALLBACK FilePanel::edit_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
                                      UINT_PTR id, DWORD_PTR ref) {
  auto* self = reinterpret_cast<FilePanel*>(ref);
  switch (message) {
    case WM_KEYDOWN:
      if (wparam == VK_RETURN) {
        self->end_edit_path(true);
        self->focus_self();
        return 0;
      }
      if (wparam == VK_ESCAPE) {
        self->end_edit_path(false);
        self->focus_self();
        return 0;
      }
      break;
    case WM_CHAR:
      // Enter/Esc also arrive as characters through TranslateMessage; eating
      // them here stops the edit control from beeping.
      if (wparam == VK_RETURN || wparam == VK_ESCAPE) return 0;
      break;
    case WM_SETFOCUS:
      InvalidateRect(hwnd, nullptr, TRUE);
      return DefSubclassProc(hwnd, message, wparam, lparam);
    case WM_PAINT: {
      const LRESULT result = DefSubclassProc(hwnd, message, wparam, lparam);
      // Placeholder while the box is empty and unfocused, so an unused pane
      // still explains what the field is for.
      if (GetWindowTextLengthW(hwnd) == 0 && GetFocus() != hwnd) {
        HDC dc = GetDC(hwnd);
        RECT rect{};
        GetClientRect(hwnd, &rect);
        rect.left += ui::scale(4);
        const ui::Palette& colors = ui::palette(ui::is_dark_theme());
        ui::draw_text(dc, i18n::t("file.path_hint"), rect, colors.text_dim, ui::small_font(),
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        ReleaseDC(hwnd, dc);
      }
      return result;
    }
    case WM_KILLFOCUS:
      // Leaving the box without Enter discards the draft and falls back to the
      // breadcrumb bar: a click on a folder would otherwise navigate twice.
      self->end_edit_path(false);
      break;
    default:
      break;
  }
  return DefSubclassProc(hwnd, message, wparam, lparam);
}

FilePanel::~FilePanel() {
  ++request_;  // cancels an in-flight listing
  if (worker_.joinable()) worker_.join();
  if (hwnd_) {
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}

void FilePanel::set_session(Session* session) {
  session_ = session;
  session_id_ = session ? session->instance_id() : std::string();
  // The home directory belongs to the connection, not to the panel.
  home_.clear();
}

void FilePanel::refresh() {
  entries_.clear();
  entries_.reserve(256);  // avoids repeated reallocation on large directories
  selection_.clear();
  if (local_side_ && path_.empty()) {
    // 此电脑: list the available drives.
    char buffer[512] = {};
    const DWORD length = GetLogicalDriveStringsA(sizeof(buffer) - 1, buffer);
    for (DWORD offset = 0; offset < length;) {
      const std::string root(buffer + offset);
      offset += static_cast<DWORD>(root.size()) + 1;
      if (root.empty()) continue;
      Entry entry;
      entry.name = root.substr(0, 2);
      entry.path = root;
      entry.is_dir = true;
      wchar_t volume[MAX_PATH] = {};
      if (GetVolumeInformationW(wide_from_utf8(root).c_str(), volume, MAX_PATH, nullptr, nullptr,
                                nullptr, nullptr, MAX_PATH) &&
          volume[0] != 0) {
        entry.name += "  " + ui::utf8(volume);
      }
      entries_.push_back(entry);
    }
    sort_entries();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return;
  }
  if (local_side_) {
    for (const auto& name : list_directory(path_)) {
      Entry entry;
      entry.name = name;
      entry.path = path_ + (path_.empty() || path_.back() == '\\' ? "" : "\\") + name;
      const DWORD attributes = GetFileAttributesW(wide_from_utf8(entry.path).c_str());
      if (attributes == INVALID_FILE_ATTRIBUTES) continue;
      entry.is_dir = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
      WIN32_FILE_ATTRIBUTE_DATA data{};
      if (GetFileAttributesExW(wide_from_utf8(entry.path).c_str(), GetFileExInfoStandard, &data)) {
        ULARGE_INTEGER size;
        size.HighPart = data.nFileSizeHigh;
        size.LowPart = data.nFileSizeLow;
        entry.size = size.QuadPart;
        ULARGE_INTEGER stamp;
        stamp.HighPart = data.ftLastWriteTime.dwHighDateTime;
        stamp.LowPart = data.ftLastWriteTime.dwLowDateTime;
        entry.mtime = static_cast<int64_t>(stamp.QuadPart / 10000000ULL - 11644473600ULL);
      }
      entries_.push_back(entry);
    }
  } else if (session_) {
    if (SftpClient* sftp = session_->sftp()) {
      std::vector<RemoteEntry> remote;
      std::string error;
      if (sftp->list(path_.empty() ? "." : path_, remote, &error)) {
        for (const auto& item : remote) {
          Entry entry;
          entry.name = item.name;
          entry.path = item.path;
          entry.is_dir = item.is_dir;
          entry.size = item.size;
          entry.mtime = item.mtime;
          entry.permissions = item.permissions();
          entries_.push_back(entry);
        }
      } else {
        status_ = error;
      }
      if (path_.empty()) {
        std::string home;
        if (sftp->home(&home, &error)) {
          path_ = home;
          return refresh();
        }
      }
    }
  }
  sort_entries();
  sync_path_edit();
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void FilePanel::navigate(const std::string& path) {
  log_msg("files[%s]: navigate '%s'%s", local_side_ ? "local" : "remote", path.c_str(),
          path.empty() && local_side_ ? " (this PC)" : "");
  path_ = path;
  scroll_ = 0;
  entries_.clear();
  selection_.clear();
  sync_path_edit();
  refresh();
}

// Remote listings go through the network: keep the UI responsive by running the
// SFTP round trip on a worker thread and posting the result back.
void FilePanel::navigate_async(const std::string& path) {
  if (local_side_) {
    navigate(path);
    return;
  }
  path_ = path;
  scroll_ = 0;
  entries_.clear();
  selection_.clear();
  status_ = "正在读取…";
  sync_path_edit();
  InvalidateRect(hwnd_, nullptr, FALSE);

  Session* session = session_;
  if (!session) {
    // No connection yet: say so instead of leaving "正在读取…" on screen.
    status_ = ui::utf8(i18n::t("file.no_session"));
    InvalidateRect(hwnd_, nullptr, FALSE);
    return;
  }
  const uint64_t ticket = ++request_;
  busy_ = true;
  if (worker_.joinable()) worker_.join();

  const std::string target = path.empty() ? "." : path;
  worker_ = std::thread([this, session, target, ticket]() {
    std::vector<std::string> names;
    std::vector<char> dirs;
    std::vector<uint64_t> sizes;
    std::vector<int64_t> times;
    std::vector<std::string> perms;
    std::string error;
    std::string resolved = target;
    std::string home;

    SftpClient* sftp = session->sftp();
    if (!sftp) {
      error = "无法建立 SFTP 通道";
    } else {
      // The home directory is needed for "~" expansion as well as for the
      // default view, so take it on every listing once it is not known yet.
      if (home.empty()) {
        std::string probe;
        if (sftp->home(&probe, nullptr) && !probe.empty()) {
          home = probe;
          if (target == ".") resolved = home;
        }
      }
      std::vector<RemoteEntry> remote;
      if (sftp->list(resolved, remote, &error)) {
        for (const auto& item : remote) {
          names.push_back(item.name);
          dirs.push_back(item.is_dir ? 1 : 0);
          sizes.push_back(item.size);
          times.push_back(item.mtime);
          perms.push_back(item.permissions());
        }
      }
    }
    if (request_ != ticket) return;  // a newer navigation superseded this one

    // Marshal the payload to the UI thread.
    auto* payload = new RemoteListing{resolved,  home,       std::move(names), std::move(dirs),
                                      std::move(sizes), std::move(times), std::move(perms), error};
    PostMessageW(hwnd_, kListDone, 0, reinterpret_cast<LPARAM>(payload));
  });
}

void FilePanel::apply_remote(const RemoteListing& listing) {
  entries_.clear();
  selection_.clear();
  status_ = listing.error;
  if (!listing.home.empty()) home_ = listing.home;
  if (listing.error.empty()) {
    path_ = listing.path;
    sync_path_edit();
    entries_.reserve(listing.names.size());
    for (size_t i = 0; i < listing.names.size(); ++i) {
      Entry entry;
      entry.name = listing.names[i];
      entry.path = path_ + (path_.empty() || path_.back() == '/' ? "" : "/") + entry.name;
      entry.is_dir = listing.dirs[i] != 0;
      entry.size = listing.sizes[i];
      entry.mtime = listing.times[i];
      entry.permissions = listing.perms[i];
      entries_.push_back(entry);
    }
    sort_entries();
  }
  scroll_ = 0;
  busy_ = false;
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void FilePanel::sort_entries() {
  std::stable_sort(entries_.begin(), entries_.end(), [](const Entry& left, const Entry& right) {
    if (left.is_dir != right.is_dir) return left.is_dir;
    return _stricmp(left.name.c_str(), right.name.c_str()) < 0;
  });
}

std::vector<std::string> FilePanel::selection() const {
  std::vector<std::string> out;
  for (int index : selection_) {
    if (index >= 0 && index < static_cast<int>(entries_.size())) {
      out.push_back(entries_[static_cast<size_t>(index)].path);
    }
  }
  return out;
}

void FilePanel::build_crumbs(HDC dc) {
  crumbs_.clear();
  const int bar_height = ui::scale(kPathBarHeight);
  const int bar_top = ui::scale(28);
  const int separator_width = ui::scale(16);
  const int padding = ui::scale(8);
  int x = ui::scale(6);

  auto push = [&](const std::string& path, const std::wstring& label, bool is_last) {
    const SIZE text = ui::measure_text(dc, label, ui::small_font());
    RECT rect{x, bar_top + ui::scale(2), x + text.cx + padding * 2,
              bar_top + bar_height - ui::scale(2)};
    crumbs_.push_back(Crumb{rect, path, label});
    x = rect.right;
    if (!is_last) x += separator_width;
  };

  // Root crumb: the drive/volume itself.
  if (local_side_) {
    // Normalise separators to backslashes for splitting.
    std::string normalised = path_;
    for (char& ch : normalised) {
      if (ch == '/') ch = '\\';
    }
    std::vector<std::string> parts;
    std::string current;
    for (char ch : normalised) {
      if (ch == '\\') {
        if (!current.empty()) parts.push_back(current);
        current.clear();
      } else {
        current.push_back(ch);
      }
    }
    if (!current.empty()) parts.push_back(current);

    std::string accumulated;
    if (normalised.size() >= 2 && normalised[1] == ':') {
      // "A:" -> the volume label plus the drive letter; the path stays "A:\".
      const std::string drive = normalised.substr(0, 2);
      accumulated = drive + "\\";
      wchar_t volume[MAX_PATH] = {};
      const std::wstring root = ui::wide(accumulated);
      std::wstring label = ui::wide(drive);
      if (GetVolumeInformationW(root.c_str(), volume, MAX_PATH, nullptr, nullptr, nullptr, nullptr,
                                MAX_PATH) &&
          volume[0] != 0) {
        label = std::wstring(volume) + L" (" + ui::wide(drive) + L")";
      }
      push("", i18n::t("file.this_pc"), false);
      const bool last = parts.size() <= 1;
      push(accumulated, label, last);
    } else {
      push("", i18n::t("file.this_pc"), false);
    }
    for (size_t i = 1; i < parts.size(); ++i) {
      accumulated += parts[i];
      const bool last = i + 1 >= parts.size();
      push(accumulated, ui::wide(parts[i]), last);
      accumulated += "\\";
    }
    if (crumbs_.empty()) push(path_, i18n::t("file.this_pc"), true);
  } else {
    // POSIX: "/" as the machine root, then each component; skip empty segments.
    std::vector<std::string> parts;
    std::string current;
    for (char ch : path_) {
      if (ch == '/') {
        if (!current.empty()) parts.push_back(current);
        current.clear();
      } else {
        current.push_back(ch);
      }
    }
    if (!current.empty()) parts.push_back(current);
    push("/", L"计算机", parts.empty());
    std::string accumulated;
    for (size_t i = 0; i < parts.size(); ++i) {
      accumulated += "/" + parts[i];
      push(accumulated, ui::wide(parts[i]), i + 1 >= parts.size());
    }
    if (parts.empty()) crumbs_.back().path = "/";
  }
}

void FilePanel::paint_crumbs(HDC dc, const RECT& bar) {
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  ui::fill_rect(dc, bar, colors.background);
  if (crumbs_.empty()) {
    ui::draw_text(dc, i18n::t("file.no_folder"),
                  RECT{bar.left + ui::scale(8), bar.top, bar.right, bar.bottom}, colors.text_dim,
                  ui::small_font(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    return;
  }
  for (size_t i = 0; i < crumbs_.size(); ++i) {
    const Crumb& crumb = crumbs_[i];
    const bool last = i + 1 == crumbs_.size();
    const bool hot = static_cast<int>(i) == hover_crumb_;
    if (hot || last) {
      RECT pill = crumb.rect;
      ui::draw_rounded_rect(dc, pill, hot ? colors.border : colors.background_alt, ui::scale(5));
    }
    ui::draw_text(dc, crumb.label, crumb.rect,
                  last || hot ? colors.text : colors.text_dim, ui::small_font(),
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (!last) {
      // Separator chevron, like the Explorer address bar.
      RECT arrow{crumb.rect.right + ui::scale(2), bar.top, crumb.rect.right + ui::scale(14),
                 bar.bottom};
      ui::draw_text(dc, L"›", arrow, colors.text_dim, ui::small_font(),
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
  }
}

int FilePanel::crumb_at(int x, int y) const {
  for (size_t i = 0; i < crumbs_.size(); ++i) {
    const RECT& rect = crumbs_[i].rect;
    if (x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

// True for the whole path bar strip: the blank part of it is the "type a path"
// target, the crumb pills keep their own click behaviour.
bool FilePanel::path_bar_hit(int x, int y) const {
  RECT client{};
  GetClientRect(hwnd_, &client);
  const int top = ui::scale(28);
  const int bottom = top + ui::scale(kPathBarHeight);
  return x >= 0 && y >= top && y < bottom && x < static_cast<int>(client.right);
}

int FilePanel::entry_at(int y) const {
  const int top = ui::scale(28 + kPathBarHeight);  // header + path bar
  const int index = (y - top + scroll_) / row_height_;
  if (y < top) return -1;
  if (index < 0 || index >= static_cast<int>(entries_.size())) return -1;
  return index;
}

void FilePanel::paint(HDC dc, const RECT& client) {
  if (!editing_path_) build_crumbs(dc);
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  ui::fill_rect(dc, client, colors.background_panel);

  RECT header{0, 0, client.right, ui::scale(28)};
  ui::fill_rect(dc, header, colors.background_alt);
  ui::draw_text(dc, i18n::t(local_side_ ? "file.local" : "file.remote"),
                RECT{ui::scale(8), 0, ui::scale(80), ui::scale(28)}, colors.text, nullptr,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);

  RECT path_bar{0, ui::scale(28), client.right, ui::scale(28 + kPathBarHeight)};
  if (editing_path_) {
    // The address box covers this strip and paints itself.
    ui::fill_rect(dc, path_bar, colors.background_alt);
  } else {
    paint_crumbs(dc, path_bar);
  }

  const int top = ui::scale(28 + kPathBarHeight);
  const int row_height = row_height_;
  for (size_t index = 0; index < entries_.size(); ++index) {
    const int y = top + static_cast<int>(index) * row_height - scroll_;
    if (y + row_height < top || y > client.bottom) continue;
    const Entry& entry = entries_[index];
    const bool selected = std::find(selection_.begin(), selection_.end(), static_cast<int>(index)) !=
                          selection_.end();
    RECT row{0, y, client.right, y + row_height};
    if (selected) ui::fill_rect(dc, row, colors.selection);
    else if (static_cast<int>(index) == hover_) ui::fill_rect(dc, row, colors.background_alt);

    RECT name_rect{ui::scale(8), y, client.right - ui::scale(140), y + row_height};
    std::wstring label = ui::wide(entry.name);
    if (entry.is_dir) label = L"[" + label + L"]";
    ui::draw_text(dc, label, name_rect, entry.is_dir ? colors.accent : colors.text, nullptr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (!entry.is_dir) {
      RECT size_rect{client.right - ui::scale(140), y, client.right - ui::scale(70),
                     y + row_height};
      ui::draw_text(dc, ui::wide(format_bytes(entry.size)), size_rect, colors.text_dim, nullptr,
                    DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    RECT time_rect{client.right - ui::scale(70), y, client.right - ui::scale(4), y + row_height};
    ui::draw_text(dc, ui::wide(file_time(entry.mtime)), time_rect, colors.text_dim, nullptr,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
  }

  if (!status_.empty()) {
    RECT status_rect{0, client.bottom - ui::scale(20), client.right, client.bottom};
    ui::fill_rect(dc, status_rect, colors.background_alt);
    ui::draw_text(dc, ui::wide(status_), status_rect, colors.danger, nullptr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
  }
}

void FilePanel::open_selected_from_menu() { open_selected(); }

void FilePanel::open_selected() {
  if (selection_.empty()) return;
  const int index = selection_.front();
  if (index < 0 || index >= static_cast<int>(entries_.size())) return;
  const Entry& entry = entries_[static_cast<size_t>(index)];
  if (entry.is_dir) {
    navigate_async(entry.path);
    return;
  }
  // 双击文件：远程侧先下载到本地再交给系统打开，本地侧直接打开。
  open_file(entry);
}

void FilePanel::open_file(const Entry& entry) {
  if (!session_ && !local_side_) return;
  if (local_side_) {
    ShellExecuteW(nullptr, L"open", wide_from_utf8(entry.path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return;
  }
  // Download to %TEMP% then launch with the default handler.
  SftpClient* sftp = session_ ? session_->sftp() : nullptr;
  if (!sftp) {
    status_ = "无法建立 SFTP 通道";
    InvalidateRect(hwnd_, nullptr, FALSE);
    return;
  }
  char temp[MAX_PATH] = {};
  GetTempPathA(MAX_PATH, temp);
  const std::string folder = std::string(temp) + "fsc-open";
  ensure_directory(folder);
  const std::string target = folder + "\\" + entry.name;
  std::string error;
  if (!sftp->download(entry.path, target, nullptr, &error)) {
    status_ = error;
  } else {
    status_ = "已下载到 " + target;
    ShellExecuteW(nullptr, L"open", wide_from_utf8(target).c_str(), nullptr, nullptr,
                  SW_SHOWNORMAL);
  }
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void FilePanel::copy_selection_paths() {
  std::wstring text;
  for (int index : selection_) {
    if (index < 0 || index >= static_cast<int>(entries_.size())) continue;
    if (!text.empty()) text += L"\r\n";
    text += wide_from_utf8(entries_[static_cast<size_t>(index)].path);
  }
  if (!text.empty()) ui::set_clipboard_text(hwnd_, text);
}

void FilePanel::post(int command) {
  log_msg("files[%s]: post cmd=%d selection=%zu", local_side_ ? "local" : "remote", command,
          selection_.size());
  if (parent_) SendMessageW(parent_, WM_COMMAND, MAKEWPARAM(command, local_side_ ? 1 : 2), 0);
}

void FilePanel::show_context_menu(int x, int y) {
  const int index = entry_at(y);
  if (index >= 0 && std::find(selection_.begin(), selection_.end(), index) == selection_.end()) {
    selection_.assign(1, index);
    InvalidateRect(hwnd_, nullptr, FALSE);
  }
  HMENU menu = CreatePopupMenu();
  const bool has_selection = !selection_.empty();
  const bool is_dir = index >= 0 && entries_[static_cast<size_t>(index)].is_dir;
  AppendMenuW(menu, MF_STRING | (has_selection ? 0 : MF_GRAYED), kCmdOpen,
              is_dir ? L"打开目录" : L"打开（下载后）");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  if (local_side_) {
    AppendMenuW(menu, MF_STRING, kCmdUpload, i18n::t("file.upload").c_str());
  } else {
    AppendMenuW(menu, MF_STRING, kCmdDownload, i18n::t("file.download").c_str());
    // Upload straight from the remote pane: pick local files, no local pane needed.
    AppendMenuW(menu, MF_STRING, kCmdUploadHere, L"上传文件到此处…");
    AppendMenuW(menu, MF_STRING, kCmdUploadFolderHere, L"上传文件夹到此处…");
  }
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  if (local_side_) {
    AppendMenuW(menu, MF_STRING, kCmdChooseFolder, L"选择本地目录…");
  }
  AppendMenuW(menu, MF_STRING, kCmdNewFolder, i18n::t("file.new_folder").c_str());
  AppendMenuW(menu, MF_STRING, kCmdRename, i18n::t("file.rename").c_str());
  AppendMenuW(menu, MF_STRING, kCmdDelete, i18n::t("file.delete").c_str());
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kCmdRefresh, i18n::t("file.refresh").c_str());
  POINT point{x, y};
  ClientToScreen(hwnd_, &point);
  const int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0,
                                     hwnd_, nullptr);
  DestroyMenu(menu);
  if (command) post(command);
}

LRESULT CALLBACK FilePanel::proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  FilePanel* self = reinterpret_cast<FilePanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (!self) return DefWindowProcW(hwnd, message, wparam, lparam);
  return self->handle(hwnd, message, wparam, lparam);
}

LRESULT FilePanel::handle(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  switch (message) {
    case kListDone: {
      std::unique_ptr<RemoteListing> listing(reinterpret_cast<RemoteListing*>(lparam));
      if (listing) apply_remote(*listing);
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_SIZE:
      if (editing_path_) layout_path_edit();
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_CTLCOLOREDIT: {
      // The address box follows the theme like everything else; the default
      // white edit would light up the dark pane.
      const ui::Palette& colors = ui::palette(ui::is_dark_theme());
      HDC dc = reinterpret_cast<HDC>(wparam);
      SetTextColor(dc, colors.text);
      SetBkColor(dc, colors.background);
      // One brush per colour; the theme may flip at runtime, so recreate it
      // when the colour changes instead of caching a single brush forever.
      static HBRUSH brush = nullptr;
      static COLORREF brush_color = 0;
      if (!brush || brush_color != colors.background) {
        if (brush) DeleteObject(brush);
        brush = CreateSolidBrush(colors.background);
        brush_color = colors.background;
      }
      return reinterpret_cast<LRESULT>(brush);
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
      const int crumb = crumb_at(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
      if (crumb >= 0 && crumb < static_cast<int>(crumbs_.size())) {
        // A crumb pill navigates that level, as before.
        const std::string target = crumbs_[static_cast<size_t>(crumb)].path;
        log_msg("files[%s]: crumb jump %s", local_side_ ? "local" : "remote", target.c_str());
        navigate_async(target);
        return 0;
      }
      if (path_bar_hit(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam))) {
        // Blank part of the bar: turn it into an editable address box.
        begin_edit_path();
        return 0;
      }
      const int index = entry_at(GET_Y_LPARAM(lparam));
      const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
      const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
      if (index < 0) {
        if (!control) selection_.clear();
      } else if (control) {
        auto it = std::find(selection_.begin(), selection_.end(), index);
        if (it == selection_.end()) selection_.push_back(index);
        else selection_.erase(it);
        anchor_ = index;
      } else if (shift && anchor_ >= 0) {
        selection_.clear();
        for (int i = std::min(anchor_, index); i <= std::max(anchor_, index); ++i) {
          selection_.push_back(i);
        }
      } else {
        selection_.assign(1, index);
        anchor_ = index;
      }
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_LBUTTONDBLCLK: {
      const int index = entry_at(GET_Y_LPARAM(lparam));
      if (index >= 0) {
        selection_.assign(1, index);
        open_selected();
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (!editing_path_) {
        const int hot_crumb = crumb_at(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        if (hot_crumb != hover_crumb_) {
          hover_crumb_ = hot_crumb;
          InvalidateRect(hwnd, nullptr, FALSE);
        }
      }
      const int index = entry_at(GET_Y_LPARAM(lparam));
      if (index != hover_) {
        hover_ = index;
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&track);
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
      const int content = static_cast<int>(entries_.size()) * row_height_ + ui::scale(52);
      RECT client{};
      GetClientRect(hwnd, &client);
      const int maximum = std::max(0, content - static_cast<int>(client.bottom));
      scroll_ = std::max(0, std::min(maximum, scroll_ - delta / 120 * row_height_ * 3));
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_RBUTTONUP:
      show_context_menu(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
      return 0;
    case WM_KEYDOWN: {
      const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
      if (wparam == VK_RETURN) {
        open_selected();
      } else if (wparam == VK_BACK) {
        navigate_async(parent_path(path_, local_side_));
      } else if (wparam == VK_F5) {
        refresh();
      } else if (wparam == VK_F2) {
        post(kCmdRename);
      } else if (wparam == VK_DELETE) {
        post(kCmdDelete);
      } else if (control && wparam == 'A') {
        selection_.clear();
        for (int i = 0; i < static_cast<int>(entries_.size()); ++i) selection_.push_back(i);
        InvalidateRect(hwnd, nullptr, FALSE);
      } else if (control && wparam == 'C') {
        copy_selection_paths();
      } else if (control && wparam == 'L') {
        // Explorer's habit: Ctrl+L turns the breadcrumb bar into the address box.
        begin_edit_path();
      }
      return 0;
    }
    default: break;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

}  // namespace fsc
#include <string>
#include <memory>
#include <cstdlib>
#include "ui/main_window.h"

#include <algorithm>
#include <cstdio>

#include <commctrl.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <windowsx.h>

#include "core/log.h"
#include "core/monitor.h"
#include "i18n/i18n.h"
#include "ui/app.h"
#include "ui/dialogs.h"
#include "ui/file_panel.h"
#include "ui/monitor_view.h"
#include "ui/term_view.h"
#include "ui/theme.h"
#include "ui/tree_view.h"
#include "ui/win32_util.h"

namespace fsc {
namespace {

constexpr int kIdTree = 100;
constexpr int kIdTabBar = 101;
constexpr int kIdLocalPanel = 110;
constexpr int kIdRemotePanel = 111;
constexpr int kIdMonitor = 120;
constexpr int kTimerPump = 1;
constexpr int kTimerMonitor = 2;
constexpr int kTimerDump = 3;

// Menu ids
enum MenuId {
  kMenuNew = 1001,
  kMenuImport,
  kMenuSettings,
  kMenuQuit,
  kMenuReconnect,
  kMenuDuplicate,
  kMenuCloseTab,
  kMenuCloseAll,
  kMenuClear,
  kMenuMonitor,
  kMenuFiles,
  kMenuQuick,
  kMenuAbout,
  kMenuShortcuts,
  kMenuProxy,
  kMenuQuickBase = 2000,
};

}  // namespace

MainWindow::MainWindow(App* app) : app_(app) {
  font_ui_ = ui::default_font(false);
  font_bold_ = ui::default_font(true);
}

MainWindow::~MainWindow() {
  for (TermView* view : views_) delete view;
  views_.clear();
  if (mono_font_) DeleteObject(mono_font_);
  if (mono_bold_) DeleteObject(mono_bold_);
  if (background_) DeleteObject(background_);
}

bool MainWindow::create() {
  ui::register_class(kClassName, proc, CreateSolidBrush(ui::palette(true).background));
  RECT frame{0, 0, 0, 0};
  AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, TRUE);
  const UiSettings& settings = app_->config().ui();
  hwnd_ = CreateWindowExW(0, kClassName, L"FSC 终端", WS_OVERLAPPEDWINDOW,
                          CW_USEDEFAULT, CW_USEDEFAULT,
                          settings.window_w + (frame.right - frame.left),
                          settings.window_h + (frame.bottom - frame.top), nullptr, nullptr,
                          GetModuleHandleW(nullptr), this);
  if (!hwnd_) return false;
  SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
  // The class already carries the icon; setting it explicitly as well covers
  // shells that ignore CWNDCLASS icons when the window is created maximised.
  {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    HICON large = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                               GetSystemMetrics(SM_CXICON),
                                               GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    HICON small = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                               GetSystemMetrics(SM_CXSMICON),
                                               GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    if (large) SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(large));
    if (small) SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(small));
  }
  ui::use_dark_title_bar(hwnd_, ui::is_dark_theme());

  build_menu();

  tree_ = std::make_unique<ServerList>(hwnd_, kIdTree, app_);
  local_panel_ = std::make_unique<FilePanel>(hwnd_, kIdLocalPanel, nullptr, true);
  remote_panel_ = std::make_unique<FilePanel>(hwnd_, kIdRemotePanel, nullptr, false);
  monitor_ = std::make_unique<MonitorView>(hwnd_, kIdMonitor, nullptr);

  ShowWindow(tree_->hwnd(), SW_SHOW);
  ShowWindow(local_panel_->hwnd(), SW_HIDE);
  ShowWindow(remote_panel_->hwnd(), SW_HIDE);
  ShowWindow(monitor_->hwnd(), SW_HIDE);

  app_->set_ui_window(hwnd_);
  SetTimer(hwnd_, kTimerPump, 25, nullptr);
  SetTimer(hwnd_, kTimerMonitor, 2000, nullptr);
  layout();
  return true;
}

void MainWindow::build_menu() {
  HMENU menubar = CreateMenu();
  HMENU file = CreatePopupMenu();
  AppendMenuW(file, MF_STRING, kMenuNew, i18n::t("menu.file.new").c_str());
  AppendMenuW(file, MF_STRING, kMenuImport, i18n::t("menu.file.import").c_str());
  AppendMenuW(file, MF_STRING, kMenuProxy, L"代理设置…");
  AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(file, MF_STRING, kMenuSettings, i18n::t("menu.file.settings").c_str());
  AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(file, MF_STRING, kMenuQuit, i18n::t("menu.file.exit").c_str());
  AppendMenuW(menubar, MF_POPUP, reinterpret_cast<UINT_PTR>(file), i18n::t("menu.file").c_str());

  HMENU session = CreatePopupMenu();
  AppendMenuW(session, MF_STRING, kMenuReconnect, i18n::t("menu.session.reconnect").c_str());
  AppendMenuW(session, MF_STRING, kMenuDuplicate, i18n::t("menu.session.duplicate").c_str());
  AppendMenuW(session, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(session, MF_STRING, kMenuCloseTab, i18n::t("menu.session.close").c_str());
  AppendMenuW(session, MF_STRING, kMenuCloseAll, i18n::t("menu.session.close_all").c_str());
  AppendMenuW(session, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(session, MF_STRING, kMenuClear, i18n::t("menu.session.clear").c_str());
  AppendMenuW(menubar, MF_POPUP, reinterpret_cast<UINT_PTR>(session),
              i18n::t("menu.session").c_str());

  HMENU host = CreatePopupMenu();
  AppendMenuW(host, MF_STRING, kMenuMonitor, i18n::t("menu.host.monitor").c_str());
  AppendMenuW(host, MF_STRING, kMenuFiles, i18n::t("menu.host.files").c_str());
  HMENU quick = CreatePopupMenu();
  int index = 0;
  for (const auto& command : app_->config().quick_commands()) {
    AppendMenuW(quick, MF_STRING, kMenuQuickBase + index,
                (ui::wide(command.name.empty() ? command.command : command.name)).c_str());
    ++index;
  }
  AppendMenuW(host, MF_POPUP, reinterpret_cast<UINT_PTR>(quick),
              i18n::t("menu.host.commands").c_str());
  AppendMenuW(menubar, MF_POPUP, reinterpret_cast<UINT_PTR>(host), i18n::t("menu.host").c_str());

  HMENU help = CreatePopupMenu();
  AppendMenuW(help, MF_STRING, kMenuShortcuts, i18n::t("menu.help.shortcuts").c_str());
  AppendMenuW(help, MF_STRING, kMenuAbout, i18n::t("menu.help.about").c_str());
  AppendMenuW(menubar, MF_POPUP, reinterpret_cast<UINT_PTR>(help), i18n::t("menu.help").c_str());

  SetMenu(hwnd_, menubar);
}

void MainWindow::show(int command) { ShowWindow(hwnd_, command); }

void MainWindow::connect_on_startup(const std::string& server_id) {
  if (server_id.empty()) return;
  if (!app_->config().find_server(server_id)) return;
  open_server(server_id);
}

RECT MainWindow::content_rect() const {
  RECT client{};
  GetClientRect(hwnd_, &client);
  RECT content = client;
  content.top += ui::scale(tab_height_);
  return content;
}

void MainWindow::layout() {
  // WM_SIZE arrives while CreateWindowExW is still running, before the child
  // controls exist, so everything is guarded.
  if (!hwnd_ || !tree_ || !local_panel_ || !remote_panel_ || !monitor_) return;
  RECT client{};
  GetClientRect(hwnd_, &client);
  const int width = static_cast<int>(client.right);
  const int height = static_cast<int>(client.bottom);
  const int sidebar = ui::scale(app_->config().ui().splitter_left);
  const int strip = ui::scale(tab_height_);

  // Sidebar spans from under the tab strip to the bottom.
  MoveWindow(tree_->hwnd(), 0, strip, sidebar, std::max(0, height - strip), TRUE);

  // Bands are stacked bottom-up: file panes sit on the very bottom, the monitor
  // band above them, and the terminal gets whatever is left. Nothing overlaps.
  const int file_band = files_visible_ ? ui::scale(230) : 0;
  const int monitor_band =
      monitor_visible_ ? std::max(ui::scale(260), ui::scale(app_->config().ui().monitor_height)) : 0;
  const int content_left = sidebar;
  const int content_width = std::max(ui::scale(120), width - sidebar);

  int cursor = height;
  if (files_visible_) {
    const int top = cursor - file_band;
    const int half = content_width / 2;
    MoveWindow(local_panel_->hwnd(), content_left, top, half, file_band, TRUE);
    MoveWindow(remote_panel_->hwnd(), content_left + half, top, content_width - half, file_band,
               TRUE);
    cursor = top;
  }
  if (monitor_visible_) {
    const int top = cursor - monitor_band;
    MoveWindow(monitor_->hwnd(), content_left, top, content_width, monitor_band, TRUE);
    cursor = top;
  }

  const int terminal_height = std::max(ui::scale(80), cursor - strip);
  for (TermView* view : views_) {
    MoveWindow(view->hwnd(), content_left, strip, content_width, terminal_height, TRUE);
  }

  // Record the splitter line (top edge of the lowest visible band) for dragging.
  splitter_y_ = cursor;
  splitter_active_ = (files_visible_ || monitor_visible_) != false;

  InvalidateRect(hwnd_, nullptr, TRUE);
}

Session* MainWindow::active_session() const {
  if (!app_) return nullptr;
  if (active_ < 0 || active_ >= static_cast<int>(view_instances_.size())) return nullptr;
  return app_->find_instance(view_instances_[static_cast<size_t>(active_)]);
}

TermView* MainWindow::active_view() const {
  if (active_ >= 0 && active_ < static_cast<int>(views_.size())) return views_[active_];
  return nullptr;
}

void MainWindow::open_server(const std::string& server_id) { open_server(server_id, false); }

void MainWindow::open_server(const std::string& server_id, bool force_new) {
  log_msg("ui: open_server %s force_new=%d", server_id.c_str(), force_new ? 1 : 0);
  if (server_id.empty() || !app_) return;

  // Focus an existing tab unless a parallel session was requested.
  if (!force_new) {
    if (Session* existing = app_->find_session(server_id)) {
      for (size_t i = 0; i < app_->sessions().size(); ++i) {
        if (app_->sessions()[i].get() == existing && i < views_.size()) {
          activate_tab(i);
          return;
        }
      }
    }
  }

  // Password auth with an empty password can only fail: ask for it first and
  // optionally store it in the vault so the next connect is silent.
  if (Server* server = app_->config().find_server(server_id)) {
    const bool needs_password =
        server->auth == Server::Auth::Password && server->password.empty();
    if (needs_password) {
      std::string password;
      bool remember = false;
      const std::wstring caption = L"请输入 " + ui::wide(server->user + "@" + server->host) +
                                   L" 的登录密码";
      if (!dialogs::prompt_password(hwnd_, caption, password, &remember)) {
        log_msg("ui: password prompt cancelled for %s", server_id.c_str());
        return;
      }
      if (password.empty()) {
        ui::warn(hwnd_, L"密码为空", L"没有填写密码，连接会失败。请重新连接并输入密码。");
        return;
      }
      server->password = password;
      if (remember) app_->config().save();
    }
  }

  auto session = app_->start_session(server_id, force_new);
  if (!session) {
    ui::error_box(hwnd_, L"无法打开连接", L"找不到该连接，可能已被删除。");
    return;
  }

  // The tab is created immediately and shows the connection state; output
  // starts flowing as soon as the worker connects (WM_APP_SESSION).
  if (!mono_font_) apply_fonts();
  TermView* view = new TermView(session.get(), hwnd_, 200 + static_cast<int>(views_.size()));
  view->set_font(mono_font_, mono_bold_, mono_width_, mono_height_);
  views_.push_back(view);
  session->set_view(view);
  view_instances_.push_back(session->instance_id());
  {
    // Number duplicates by counting the tabs already showing this server.
    int same = 0;
    for (const auto& other_id : view_instances_) {
      if (other_id == session->instance_id()) continue;
      const Session* other = app_->find_instance(other_id);
      if (other && other->id() == session->id()) ++same;
    }
    std::wstring label = ui::wide(session->server().label());
    if (same > 0) label += L" (" + std::to_wstring(same + 1) + L")";
    session->set_title(label);
    tabs_.push_back(label);
  }
  for (size_t i = 0; i + 1 < views_.size(); ++i) ShowWindow(views_[i]->hwnd(), SW_HIDE);
  ShowWindow(view->hwnd(), SW_SHOW);
  active_ = static_cast<int>(views_.size()) - 1;
  monitor_->set_session(session.get());
  remote_panel_->set_session(session.get());
  layout();
  if (monitor_visible_) monitor_->refresh();
  RECT rect{};
  GetClientRect(view->hwnd(), &rect);
  session->resize(std::max(20, static_cast<int>(rect.right) / 8),
                  std::max(5, static_cast<int>(rect.bottom) / 16));
  SetFocus(view->hwnd());
  tree_->reload();
}

LRESULT MainWindow::on_session_notice(WPARAM wparam, LPARAM lparam) {
  std::unique_ptr<SessionNotice> notice(reinterpret_cast<SessionNotice*>(lparam));
  if (!notice) return 0;
  log_msg("ui: session notice id=%s ok=%d msg=%s", notice->id.c_str(), notice->ok ? 1 : 0,
          notice->message.c_str());
  if (!notice->ok) {
    if (Session* session = app_ ? app_->find_instance(notice->id) : nullptr) {
      // Drop the dead shell and its buffered output now. The session object stays
      // registered so the user's manual Reconnect command can reuse this tab.
      session->stop();
      session->set_title(ui::wide(session->server().label() + "（已断开）"));
      sync_tab_titles();
    }
    // Show which host failed right under the title; the message itself carries
    // the localised reason plus what was attempted.
    std::wstring detail;
    if (Session* session = app_ ? app_->find_instance(notice->id) : nullptr) {
      const Server& server = session->server();
      detail = ui::wide(server.user + "@" + server.host + ":" + std::to_string(server.port) +
                        " · " + Server::auth_name(server.auth));
    }
    ui::error_box(hwnd_, detail.empty() ? L"连接失败" : L"连接失败  " + detail,
                  ui::wide(notice->message));
  }
  tree_->reload();
  if (TermView* view = active_view()) view->notify_output();
  return 0;
}

LRESULT MainWindow::on_host_key_request(WPARAM wparam, LPARAM lparam) {
  auto* request = reinterpret_cast<App::HostKeyRequest*>(lparam);
  if (!request) return 0;
  request->result = dialogs::show_host_key(hwnd_, request->info, request->mismatch);
  return 0;
}

void MainWindow::activate_tab(size_t index) {
  if (index >= views_.size()) return;
  const ULONGLONG started = GetTickCount64();
  const bool same_session = active_ == static_cast<int>(index);
  active_ = static_cast<int>(index);

  // Show the selected terminal, hide the rest with SW_HIDE only (no repaint of
  // the whole frame: the tab strip is invalidated separately).
  for (size_t i = 0; i < views_.size(); ++i) {
    ShowWindow(views_[i]->hwnd(), i == index ? SW_SHOW : SW_HIDE);
  }
  if (same_session) {
    if (TermView* view = active_view()) view->focus();
    return;
  }

  if (Session* session = active_session()) {
    monitor_->set_session(session);
    remote_panel_->set_session(session);
    // Only list when the file panel is actually visible (SFTP round trip).
    if (files_visible_) remote_panel_->navigate_async("");
  }
  // Move the children, then repaint just the tab strip and the content area.
  layout();
  RECT client{};
  GetClientRect(hwnd_, &client);
  RECT strip{0, 0, client.right, ui::scale(tab_height_)};
  InvalidateRect(hwnd_, &strip, FALSE);
  InvalidateRect(hwnd_, nullptr, FALSE);
  if (TermView* view = active_view()) view->focus();
  log_msg("ui: activate_tab %zu took %llu ms", index,
          static_cast<unsigned long long>(GetTickCount64() - started));
}

void MainWindow::confirm_close_tab(size_t index) {
  if (index >= views_.size() || index >= view_instances_.size()) return;
  Session* session = app_ ? app_->find_instance(view_instances_[index]) : nullptr;
  const std::wstring name = index < tabs_.size() ? tabs_[index] : L"该标签";
  log_msg("ui: confirm_close_tab %zu session=%s", index,
          session ? session->id().c_str() : "none");

  // Step 1: close the connection (with confirmation when it is live).
  if (session && session->connected()) {
    if (!ui::confirm(hwnd_,
                     L"将断开与 “" + name + L"” 的连接，并关闭这个页面。\n正在运行的任务会被中断。",
                     L"关闭连接")) {
      return;
    }
    log_msg("ui: closing connection %s first", session->id().c_str());
    // close_active_tab transfers ownership to the background reaper, which
    // interrupts and releases the connection without blocking this window.
  }

  // Step 2: the page goes away only after the connection is released.
  activate_tab(index);
  close_active_tab();
}

void MainWindow::cycle_tab(int delta) {
  if (views_.size() < 2) return;
  const int count = static_cast<int>(views_.size());
  int next = (active_ + delta) % count;
  if (next < 0) next += count;
  activate_tab(static_cast<size_t>(next));
}

void MainWindow::close_active_tab() {
  log_msg("ui: close_active_tab active=%d views=%zu", active_, views_.size());
  if (!app_ || views_.empty()) return;
  Session* session = active_session();
  TermView* view = active_view();
  if (view) {
    delete view;
    views_.erase(views_.begin() + active_);
  }
  if (!tabs_.empty() && active_ < static_cast<int>(tabs_.size())) {
    tabs_.erase(tabs_.begin() + active_);
  }
  if (active_ < static_cast<int>(view_instances_.size())) {
    view_instances_.erase(view_instances_.begin() + active_);
  }
  if (session) {
    app_->close_session(session);
  }
  if (active_ >= static_cast<int>(views_.size())) active_ = static_cast<int>(views_.size()) - 1;
  if (active_ < 0) active_ = 0;
  if (!views_.empty()) activate_tab(static_cast<size_t>(active_));
  else {
    monitor_->set_session(nullptr);
    remote_panel_->set_session(nullptr);
  }
  layout();
  tree_->reload();
}

void MainWindow::dump_screen_after(int ms) {
  dump_remaining_ms_ = ms;
  SetTimer(hwnd_, kTimerDump, 200, nullptr);
}

void MainWindow::dump_active_screen() {
  // Written to %TEMP%\fsc-screen.txt: a GUI subsystem binary has no usable
  // standard handles when launched from a shortcut.
  std::string text;
  Session* session = active_session();
  if (!session) {
    text = "<no active session>";
  } else {
    const Screen& screen = session->screen();
    char header[192];
    snprintf(header, sizeof(header), "screen %dx%d scrollback=%d connected=%d\n",
             screen.columns(), screen.rows(), screen.scrollback_lines(),
             session->connected() ? 1 : 0);
    text = header + screen.text_range(0, 0, screen.scrollback_lines() + screen.rows() - 1,
                                      screen.columns() - 1);
  }
  char path[MAX_PATH] = {};
  GetTempPathA(MAX_PATH, path);
  write_text_file(std::string(path) + "fsc-screen.txt", text);
}

void MainWindow::paint(HDC dc, const RECT& client) {
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  ui::fill_rect(dc, client, colors.background);
  RECT tab_rect{0, 0, client.right, ui::scale(tab_height_)};
  paint_tabs(dc, tab_rect);
}

RECT MainWindow::tab_close_rect(const RECT& tab) const {
  const int size = ui::scale(14);
  return RECT{tab.right - size - ui::scale(6), tab.top + (tab.bottom - tab.top - size) / 2,
              tab.right - ui::scale(6), tab.top + (tab.bottom - tab.top - size) / 2 + size};
}

void MainWindow::paint_tabs(HDC dc, const RECT& rect) {
  const ui::Palette& colors = ui::palette(ui::is_dark_theme());
  ui::fill_rect(dc, rect, colors.background_alt);
  int x = 0;
  const int padding = ui::scale(12);
  for (size_t i = 0; i < views_.size(); ++i) {
    const std::wstring title = i < tabs_.size() ? tabs_[i] : L"终端";
    const SIZE size = ui::measure_text(dc, title, font_ui_);
    const int width = size.cx + padding * 2 + ui::scale(18);  // room for the close glyph
    RECT tab{x, rect.top, x + width, rect.bottom};
    const bool active_tab = static_cast<int>(i) == active_;
    ui::fill_rect(dc, tab, active_tab ? colors.background : colors.background_alt);
    if (active_tab) {
      RECT accent{tab.left, tab.bottom - ui::scale(2), tab.right, tab.bottom};
      ui::fill_rect(dc, accent, colors.accent);
    }
    RECT text_rect{tab.left + padding, tab.top, tab.right - ui::scale(18), tab.bottom};
    ui::draw_text(dc, title, text_rect, active_tab ? colors.text : colors.text_dim, font_ui_,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Close affordance: hovered tab shows a filled box, others a dim ×.
    const RECT close_rect = tab_close_rect(tab);
    const bool hot = static_cast<int>(i) == hover_close_;
    if (hot) {
      ui::fill_rect(dc, close_rect, colors.danger);
      ui::draw_text(dc, L"×", close_rect, RGB(255, 255, 255), font_ui_,
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } else {
      ui::draw_text(dc, L"×", close_rect, active_tab ? colors.text_dim : colors.border, font_ui_,
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    if (i + 1 < views_.size()) {
      RECT separator{tab.right, tab.top + ui::scale(6), tab.right + 1, tab.bottom - ui::scale(6)};
      ui::fill_rect(dc, separator, colors.border);
    }
    x = tab.right + 1;
  }
  if (views_.empty()) {
    ui::draw_text(dc, L"双击左侧连接以打开终端", RECT{ui::scale(12), rect.top, rect.right,
                                                     rect.bottom},
                  colors.text_dim, font_ui_, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
  }
}

int MainWindow::tab_at(int x, int y) const {
  if (y > ui::scale(tab_height_)) return -1;
  HDC dc = GetDC(hwnd_);
  int cursor = 0;
  const int padding = ui::scale(12);
  int found = -1;
  for (size_t i = 0; i < views_.size(); ++i) {
    const std::wstring title = i < tabs_.size() ? tabs_[i] : L"终端";
    const SIZE size = ui::measure_text(dc, title, font_ui_);
    const int width = size.cx + padding * 2 + ui::scale(18);
    if (x >= cursor && x < cursor + width) {
      found = static_cast<int>(i);
      break;
    }
    cursor += width + 1;
  }
  ReleaseDC(hwnd_, dc);
  return found;
}

int MainWindow::tab_close_at(int x, int y) const {
  const int index = tab_at(x, y);
  if (index < 0) return -1;
  HDC dc = GetDC(hwnd_);
  int cursor = 0;
  const int padding = ui::scale(12);
  RECT close_rect{};
  for (int i = 0; i <= index && i < static_cast<int>(views_.size()); ++i) {
    const std::wstring title =
        static_cast<size_t>(i) < tabs_.size() ? tabs_[static_cast<size_t>(i)] : L"终端";
    const SIZE size = ui::measure_text(dc, title, font_ui_);
    const int width = size.cx + padding * 2 + ui::scale(18);
    RECT tab{cursor, 0, cursor + width, ui::scale(tab_height_)};
    close_rect = tab_close_rect(tab);
    cursor += width + 1;
  }
  ReleaseDC(hwnd_, dc);
  return (x >= close_rect.left && x < close_rect.right && y >= close_rect.top &&
          y < close_rect.bottom)
             ? index
             : -1;
}

void MainWindow::toggle_files() {
  log_msg("ui: toggle_files visible=%d -> %d", files_visible_ ? 1 : 0, files_visible_ ? 0 : 1);
  files_visible_ = !files_visible_;
  ShowWindow(local_panel_->hwnd(), files_visible_ ? SW_SHOW : SW_HIDE);
  ShowWindow(remote_panel_->hwnd(), files_visible_ ? SW_SHOW : SW_HIDE);
  if (files_visible_) {
    local_panel_->refresh();
    remote_panel_->refresh();
  }
  layout();
}

void MainWindow::toggle_monitor() {
  log_msg("ui: toggle_monitor");
  monitor_visible_ = !monitor_visible_;
  ShowWindow(monitor_->hwnd(), monitor_visible_ ? SW_SHOW : SW_HIDE);
  // Only the visible monitor panel polls, and it polls off the UI thread.
  if (monitor_visible_ && active_session()) monitor_->refresh();
  layout();
}

void MainWindow::refresh_monitor() {
  if (monitor_visible_ && active_session()) monitor_->refresh();
}

void MainWindow::command_new_server() {
  log_msg("ui: command_new_server");
  Server server;
  server.user = "root";
  if (dialogs::edit_server(hwnd_, server, app_->config())) {
    persist_inline_proxy(server);
    app_->config().upsert_server(server);
    app_->config().save();
    tree_->reload();
    open_server(server.id);
  }
}

void MainWindow::persist_inline_proxy(Server& server) {
  // A connection imported from an ssh command may carry its own ProxyCommand.
  if (!server.has_inline_proxy) return;
  Proxy proxy = server.inline_proxy;
  if (proxy.id.empty()) proxy.id = generate_id();
  if (!app_->config().find_proxy(proxy.id)) app_->config().proxies().push_back(proxy);
  server.proxy_id = proxy.id;
  server.has_inline_proxy = false;
}

void MainWindow::command_edit_server() {
  const std::string id = tree_->selected_server_id();
  Server* server = app_->config().find_server(id);
  if (!server) return;
  Server copy = *server;
  if (dialogs::edit_server(hwnd_, copy, app_->config())) {
    persist_inline_proxy(copy);
    app_->config().upsert_server(copy);
    app_->config().save();
    tree_->reload();
  }
}

void MainWindow::command_delete_server() {
  const std::string id = tree_->selected_server_id();
  const Server* server = app_->config().find_server(id);
  if (!server) return;
  if (ui::confirm(hwnd_, L"确定要删除连接 “" + ui::wide(server->label()) + L"” 吗？此操作不可撤销。",
                  L"删除连接")) {
    app_->config().remove_server(id);
    app_->config().save();
    tree_->reload();
  }
}

void MainWindow::command_import() {
  const std::string detected = Config::detect_finalshell_dir();
  std::wstring folder = detected.empty() ? std::wstring() : ui::wide(detected);
  if (!ui::pick_folder(hwnd_, i18n::t("settings.import.select").c_str(), folder)) return;
  const Config::ImportResult result = app_->config().import_finalshell(ui::utf8(folder));
  app_->config().save();
  tree_->reload();
  dialogs::show_import_result(hwnd_, result);
}

void MainWindow::command_settings() {
  UiSettings settings = app_->config().ui();
  if (dialogs::edit_settings(hwnd_, settings)) {
    app_->config().ui() = settings;
    app_->config().save();
    apply_fonts();
    layout();
  }
}

void MainWindow::apply_fonts() {
  // The frame owns the mono font; the views only borrow the handle, so it is
  // replaced (and the previous one released) only after every view points at
  // the new one.
  const UiSettings& settings = app_->config().ui();
  HFONT previous = mono_font_;
  HFONT previous_bold = mono_bold_;
  mono_font_ = CreateFontW(-MulDiv(settings.font_size, ui::dpi(), 72), 0, 0, 0, FW_NORMAL, FALSE,
                           FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN,
                           ui::wide(settings.font_face).c_str());
  mono_bold_ = CreateFontW(-MulDiv(settings.font_size, ui::dpi(), 72), 0, 0, 0, FW_BOLD, FALSE,
                           FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN,
                           ui::wide(settings.font_face).c_str());
  HDC dc = GetDC(hwnd_);
  HGDIOBJ previous_object = SelectObject(dc, mono_font_);
  TEXTMETRICW metrics{};
  GetTextMetricsW(dc, &metrics);
  mono_width_ = metrics.tmAveCharWidth;
  mono_height_ = metrics.tmHeight;
  SelectObject(dc, previous_object);
  ReleaseDC(hwnd_, dc);

  for (TermView* view : views_) {
    view->set_font(mono_font_, mono_bold_, mono_width_, mono_height_);
  }
  if (previous) DeleteObject(previous);
  if (previous_bold) DeleteObject(previous_bold);
}

void MainWindow::command_quick_command(int index) {
  const auto& commands = app_->config().quick_commands();
  if (index < 0 || index >= static_cast<int>(commands.size())) return;
  Session* session = active_session();
  if (!session) return;
  std::string text = commands[static_cast<size_t>(index)].command;
  if (commands[static_cast<size_t>(index)].send_enter) text += "\r";
  session->write(text);
}

void MainWindow::command_choose_local_folder() {
  std::wstring folder = ui::wide(local_panel_->path());
  if (!ui::pick_folder(hwnd_, L"选择本地目录", folder)) return;
  local_panel_->navigate(ui::utf8(folder));
}

// Upload picked local files into the current remote directory (no local pane).
void MainWindow::command_upload_here() {
  Session* session = active_session();
  if (!session) return;
  std::string error;
  SftpClient* sftp = session->sftp();
  if (!sftp) {
    ui::error_box(hwnd_, L"文件传输不可用",
                  L"无法建立 SFTP 通道，请确认服务器已开启 SFTP 子系统。");
    return;
  }
  IFileOpenDialog* dialog = nullptr;
  if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&dialog)))) {
    return;
  }
  DWORD options = 0;
  dialog->GetOptions(&options);
  dialog->SetOptions(options | FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM);
  if (SUCCEEDED(dialog->Show(hwnd_))) {
    IShellItemArray* items = nullptr;
    if (SUCCEEDED(dialog->GetResults(&items)) && items) {
      DWORD count = 0;
      items->GetCount(&count);
      const std::string remote_dir =
          remote_panel_->path().empty() ? "." : remote_panel_->path();
      for (DWORD i = 0; i < count; ++i) {
        IShellItem* item = nullptr;
        if (FAILED(items->GetItemAt(i, &item)) || !item) continue;
        PWSTR path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
          const std::string local = ui::utf8(path);
          CoTaskMemFree(path);
          const size_t slash = local.find_last_of("\\/");
          const std::string name = slash == std::string::npos ? local : local.substr(slash + 1);
          if (!sftp->upload_tree(local, remote_dir + "/" + name, nullptr, &error)) {
            ui::error_box(hwnd_, L"上传失败", ui::wide(error));
          }
        }
        item->Release();
      }
      items->Release();
    }
  }
  dialog->Release();
  remote_panel_->navigate_async(remote_panel_->path());
}

void MainWindow::command_upload_folder_here() {
  Session* session = active_session();
  if (!session) return;
  std::wstring folder;
  if (!ui::pick_folder(hwnd_, L"选择要上传的文件夹", folder)) return;
  SftpClient* sftp = session->sftp();
  if (!sftp) {
    ui::error_box(hwnd_, L"文件传输不可用", L"无法建立 SFTP 通道。");
    return;
  }
  std::string error;
  std::wstring name = folder;
  const size_t slash = name.find_last_of(L"\\/");
  if (slash != std::wstring::npos) name = name.substr(slash + 1);
  const std::string remote_dir = remote_panel_->path().empty() ? "." : remote_panel_->path();
  if (!sftp->upload_tree(ui::utf8(folder), remote_dir + "/" + ui::utf8(name), nullptr, &error)) {
    ui::error_box(hwnd_, L"上传失败", ui::wide(error));
  }
  remote_panel_->navigate_async(remote_panel_->path());
}

void MainWindow::command_upload() {
  log_msg("ui: upload");
  Session* session = active_session();
  if (!session) return;
  auto files = local_panel_->selection();
  if (files.empty()) return;
  std::string error;
  SftpClient* sftp = session->sftp();
  if (!sftp) {
    ui::error_box(hwnd_, L"文件传输不可用",
                     L"无法建立 SFTP 通道，请确认服务器已开启 SFTP 子系统。");
    return;
  }
  const std::string remote_dir = remote_panel_->path().empty() ? "." : remote_panel_->path();
  for (const auto& file : files) {
    const std::string name = file.substr(file.find_last_of("\\/") + 1);
    const std::string target = remote_dir + "/" + name;
    if (!sftp->upload_tree(file, target, nullptr, &error)) {
      ui::error_box(hwnd_, L"文件传输失败", ui::wide(error));
    }
  }
  remote_panel_->refresh();
}

void MainWindow::command_download() {
  log_msg("ui: download");
  Session* session = active_session();
  if (!session) return;
  auto files = remote_panel_->selection();
  if (files.empty()) return;
  SftpClient* sftp = session->sftp();
  if (!sftp) {
    ui::error_box(hwnd_, L"文件传输不可用",
                     L"无法建立 SFTP 通道，请确认服务器已开启 SFTP 子系统。");
    return;
  }
  std::string error;
  const std::string local_dir = local_panel_->path();
  for (const auto& file : files) {
    const std::string name = file.substr(file.find_last_of('/') + 1);
    const std::string target = local_dir + "\\" + name;
    if (!sftp->download_tree(file, target, nullptr, &error)) {
      ui::error_box(hwnd_, L"文件传输失败", ui::wide(error));
    }
  }
  local_panel_->refresh();
}

void MainWindow::command_new_folder(bool local_side) {
  std::string name;
  if (!dialogs::prompt_text(hwnd_, i18n::t("file.new_folder"), L"目录名称", name) || name.empty()) {
    return;
  }
  if (local_side) {
    ensure_directory(local_panel_->path() + "\\" + name);
    local_panel_->refresh();
    return;
  }
  Session* session = active_session();
  if (!session) return;
  if (SftpClient* sftp = session->sftp()) {
    std::string error;
    if (!sftp->mkdir(remote_panel_->path() + "/" + name, &error)) {
      ui::error_box(hwnd_, L"操作失败", ui::wide(error));
    }
    remote_panel_->refresh();
  }
}

void MainWindow::command_delete_files(bool local_side) {
  if (local_side) {
    auto files = local_panel_->selection();
    if (files.empty()) return;
    if (!ui::confirm(hwnd_, L"将删除选中的 " + std::to_wstring(files.size()) + L" 项，删除后无法恢复。",
                   L"删除文件")) {
      return;
    }
    for (const auto& file : files) {
      const std::wstring path = ui::wide(file);
      const DWORD attributes = GetFileAttributesW(path.c_str());
      if (attributes == INVALID_FILE_ATTRIBUTES) continue;
      if (attributes & FILE_ATTRIBUTE_DIRECTORY) {
        RemoveDirectoryW(path.c_str());
      } else {
        DeleteFileW(path.c_str());
      }
    }
    local_panel_->refresh();
    return;
  }
  Session* session = active_session();
  if (!session) return;
  auto files = remote_panel_->selection();
  if (files.empty()) return;
  if (!ui::confirm(hwnd_, L"将删除选中的 " + std::to_wstring(files.size()) + L" 项，删除后无法恢复。",
                   L"删除文件")) {
      return;
    }
  if (SftpClient* sftp = session->sftp()) {
    std::string error;
    for (const auto& file : files) {
      if (!sftp->remove(file, true, &error)) {
        ui::error_box(hwnd_, L"操作失败", ui::wide(error));
      }
    }
    remote_panel_->refresh();
  }
}

void MainWindow::command_rename(bool local_side) {
  if (local_side) return;
  Session* session = active_session();
  if (!session) return;
  auto files = remote_panel_->selection();
  if (files.size() != 1) return;
  std::string name = files.front().substr(files.front().find_last_of('/') + 1);
  if (!dialogs::prompt_text(hwnd_, i18n::t("file.rename"), L"新名称", name) || name.empty()) return;
  const std::string directory = files.front().substr(0, files.front().find_last_of('/'));
  if (SftpClient* sftp = session->sftp()) {
    std::string error;
    if (!sftp->rename(files.front(), directory + "/" + name, &error)) {
      ui::error_box(hwnd_, L"操作失败", ui::wide(error));
    }
    remote_panel_->refresh();
  }
}

void MainWindow::command_refresh_files() {
  local_panel_->refresh();
  remote_panel_->refresh();
}

void MainWindow::sync_tab_titles() {
  tabs_.clear();
  for (const auto& session : app_->sessions()) tabs_.push_back(ui::wide(session->server().label()));
  InvalidateRect(hwnd_, nullptr, FALSE);
}

LRESULT CALLBACK MainWindow::proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  MainWindow* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
    self = static_cast<MainWindow*>(create->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    self->hwnd_ = hwnd;
  }
  if (!self) return DefWindowProcW(hwnd, message, wparam, lparam);

  // Global shortcuts handled before any child sees them.
  if (message == WM_KEYDOWN && GetKeyState(VK_CONTROL) & 0x8000) {
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (wparam == VK_TAB) {
      self->cycle_tab(shift ? -1 : 1);
      return 0;
    }
    if (wparam == 'W') {
      self->close_active_tab();
      return 0;
    }
    if (wparam == 'T') {
      self->command_new_server();
      return 0;
    }
  }
  return self->handle(hwnd, message, wparam, lparam);
}

LRESULT MainWindow::handle(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  switch (message) {
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      RECT client{};
      GetClientRect(hwnd, &client);
      paint(dc, client);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_SIZE:
      layout();
      return 0;
    case WM_SETFOCUS: {
      if (TermView* view = active_view()) view->focus();
      return 0;
    }
    case fsc::WM_APP_SESSION:
      return on_session_notice(wparam, lparam);
    case fsc::WM_APP_HOSTKEY:
      return on_host_key_request(wparam, lparam);
    case fsc::WM_APP_SAMPLE: {
      std::unique_ptr<SampleNotice> notice(reinterpret_cast<SampleNotice*>(lparam));
      log_msg("ui: sample notice id=%s ok=%d monitor_id=%s msg=%s",
              notice ? notice->id.c_str() : "?", notice && notice->ok ? 1 : 0,
              monitor_ ? monitor_->session_id().c_str() : "?", 
              notice ? notice->message.c_str() : "");
      if (notice && monitor_ && notice->id == monitor_->session_id()) {
        if (notice->ok) monitor_->apply_sample(notice->sample);
        else monitor_->apply_error(notice->message);
      }
      return 0;
    }
    case WM_TIMER:
      if (wparam == kTimerPump) {
        for (size_t i = 0; i < views_.size() && i < view_instances_.size(); ++i) {
          Session* session = app_->find_instance(view_instances_[i]);
          if (session && session->pump()) views_[i]->notify_output();
        }
      } else if (wparam == kTimerMonitor) {
        // Only poll while the panel is on screen and a session is connected.
        if (monitor_visible_) refresh_monitor();
      } else if (wparam == kTimerDump) {
        dump_remaining_ms_ -= 200;
        if (dump_remaining_ms_ <= 0) {
          KillTimer(hwnd, kTimerDump);
          dump_active_screen();
        }
      }
      return 0;
    case WM_SETCURSOR: {
      if (splitter_hit(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam))) {
        SetCursor(LoadCursorW(nullptr, IDC_SIZENS));
        return TRUE;
      }
      break;
    }
    case WM_LBUTTONDOWN: {
      const int mx = GET_X_LPARAM(lparam);
      const int my = GET_Y_LPARAM(lparam);
      if (splitter_hit(mx, my)) {
        splitter_dragging_ = true;
        splitter_grab_ = my;
        splitter_start_ = monitor_visible_ ? app_->config().ui().monitor_height
                                           : app_->config().ui().splitter_files;
        SetCapture(hwnd);
        return 0;
      }
      const int close_index = tab_close_at(mx, my);
      if (close_index >= 0) {
        confirm_close_tab(static_cast<size_t>(close_index));
        return 0;
      }
      const int tab = tab_at(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
      if (tab >= 0) activate_tab(static_cast<size_t>(tab));
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (splitter_dragging_) {
        const int delta = splitter_grab_ - GET_Y_LPARAM(lparam);
        if (monitor_visible_) {
          const int next = std::max(ui::scale(120), splitter_start_ + delta);
          app_->config().ui().monitor_height = next;
        } else if (files_visible_) {
          const int next = std::max(ui::scale(110), splitter_start_ + delta);
          app_->config().ui().splitter_files = next;
        }
        layout();
        return 0;
      }
      // Track hovering over a close glyph so it highlights.
      if (GET_Y_LPARAM(lparam) <= ui::scale(tab_height_)) {
        const int hot = tab_close_at(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        if (hot != hover_close_) {
          hover_close_ = hot;
          RECT client{};
          GetClientRect(hwnd, &client);
          RECT full{0, 0, static_cast<int>(client.right), ui::scale(tab_height_)};
          InvalidateRect(hwnd, &full, FALSE);
        }
        if (hot >= 0) {
          TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
          TrackMouseEvent(&track);
        }
      } else if (hover_close_ >= 0) {
        hover_close_ = -1;
        RECT full{0, 0, 4000, ui::scale(tab_height_)};
        InvalidateRect(hwnd, &full, FALSE);
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      if (splitter_dragging_) {
        splitter_dragging_ = false;
        ReleaseCapture();
        app_->config().save();
        return 0;
      }
      break;
    }
    case WM_MOUSELEAVE: {
      if (hover_close_ >= 0) {
        hover_close_ = -1;
        RECT full{0, 0, 4000, ui::scale(tab_height_)};
        InvalidateRect(hwnd, &full, FALSE);
      }
      return 0;
    }
    case WM_MBUTTONUP: {
      const int tab = tab_at(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
      if (tab >= 0) {
        activate_tab(static_cast<size_t>(tab));
        close_active_tab();
      }
      return 0;
    }
    case WM_COMMAND: {
      const int id = LOWORD(wparam);
      log_msg("ui: WM_COMMAND id=%d lparam=%ld", id, static_cast<long>(lparam));
      switch (id) {
        case kMenuNew: command_new_server(); return 0;
        case kMenuImport: command_import(); return 0;
        case kMenuSettings: command_settings(); return 0;
        case kMenuQuit: PostMessageW(hwnd, WM_CLOSE, 0, 0); return 0;
        // TermView's context menu forwards its own reconnect id.
        case kMenuReconnect:
        case TermView::kCommandReconnect: {
          if (Session* session = active_session()) {
            const std::string server_id = session->id();
            // Reuse a failed tab/session after its worker is reaped; remove the
            // old entry first so start_session creates a fresh connection.
            close_active_tab();
            open_server(server_id);
          }
          return 0;
        }
        case kMenuCloseTab: close_active_tab(); return 0;
        case kMenuCloseAll:
          while (!views_.empty()) close_active_tab();
          return 0;
        case kMenuClear:
          if (TermView* view = active_view()) view->clear_screen();
          return 0;
        case 4001:  // monitor panel close button
          if (monitor_visible_) toggle_monitor();
          return 0;
        case kMenuMonitor: toggle_monitor(); return 0;
        case kMenuFiles: toggle_files(); return 0;
        case kMenuAbout: dialogs::show_about(hwnd); return 0;
        case kMenuShortcuts: dialogs::show_shortcuts(hwnd); return 0;
        case kMenuProxy: {
          std::string host;
          if (dialogs::prompt_text(hwnd, L"代理", L"输入 socks5 代理地址 host:port", host)) {
            Proxy proxy;
            const size_t colon = host.find(':');
            proxy.host = colon == std::string::npos ? host : host.substr(0, colon);
            proxy.port = colon == std::string::npos ? 1080 : std::atoi(host.c_str() + colon + 1);
            proxy.kind = Proxy::Kind::Socks5;
            app_->config().proxies().push_back(proxy);
            app_->config().save();
          }
          return 0;
        }
        case ServerList::kCmdConnect:
          // A plain "connect" from the tree starts a new tab when that server is
          // already open, so the same host can run several shells at once.
          open_server(tree_->selected_server_id(), true);
          return 0;
        case ServerList::kCmdNew: command_new_server(); return 0;
        case ServerList::kCmdEdit: command_edit_server(); return 0;
        case ServerList::kCmdDelete: command_delete_server(); return 0;
        case ServerList::kCmdImport: command_import(); return 0;
        case ServerList::kCmdSftp:
          open_server(tree_->selected_server_id(), true);
          if (!files_visible_) toggle_files();
          return 0;
        case ServerList::kCmdDuplicate: {
          const std::string id = tree_->selected_server_id();
          if (const Server* server = app_->config().find_server(id)) {
            Server copy = *server;
            copy.id = generate_id();
            copy.name = server->name + " 副本";
            app_->config().upsert_server(copy);
            app_->config().save();
            tree_->reload();
          }
          return 0;
        }
        case FilePanel::kCmdOpen: {
          FilePanel* panel = LOWORD(lparam) == 1 ? local_panel_.get() : remote_panel_.get();
          if (panel) panel->open_selected_from_menu();
          return 0;
        }
        case FilePanel::kCmdUploadHere: command_upload_here(); return 0;
        case FilePanel::kCmdUploadFolderHere: command_upload_folder_here(); return 0;
        case FilePanel::kCmdChooseFolder: command_choose_local_folder(); return 0;
        case FilePanel::kCmdUpload: command_upload(); return 0;
        case FilePanel::kCmdDownload: command_download(); return 0;
        case FilePanel::kCmdRefresh: command_refresh_files(); return 0;
        case FilePanel::kCmdNewFolder: command_new_folder(LOWORD(lparam) == 1); return 0;
        case FilePanel::kCmdDelete: command_delete_files(LOWORD(lparam) == 1); return 0;
        case FilePanel::kCmdRename: command_rename(LOWORD(lparam) == 1); return 0;
        case FilePanel::kCmdParent:
          if (LOWORD(lparam) == 1) local_panel_->navigate(local_panel_->path());
          return 0;
        default:
          if (id >= kMenuQuickBase && id < kMenuQuickBase + 500) {
            command_quick_command(id - kMenuQuickBase);
            return 0;
          }
          break;
      }
      return 0;
    }
    case WM_CLOSE: {
      log_msg("ui: main window WM_CLOSE");
      while (!views_.empty()) close_active_tab();
      DestroyWindow(hwnd);
      return 0;
    }
    case WM_ENABLE:
      log_msg("ui: main window WM_ENABLE %ld", static_cast<long>(wparam));
      return 0;
    case WM_DESTROY:
      log_msg("ui: main window WM_DESTROY");
      app_->shutdown();
      PostQuitMessage(0);
      return 0;
    default: break;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

}  // namespace fsc

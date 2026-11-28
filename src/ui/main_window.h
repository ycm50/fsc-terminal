// Main frame: menu, sidebar, tab strip, terminals, SFTP panel, monitor panel.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "core/win.h"
#include "core/models.h"
#include "ui/win32_util.h"

namespace fsc {

class App;
class Session;
class ServerList;
class TermView;
class FilePanel;
class MonitorView;

class MainWindow {
 public:
  static constexpr const wchar_t* kClassName = L"FscMainWindow";

  MainWindow(App* app);
  ~MainWindow();

  bool create();
  HWND hwnd() const { return hwnd_; }
  void show(int command);
  // Opens the session for a stored connection (used by --connect).
  void connect_on_startup(const std::string& server_id);
  // Diagnostic: after `ms`, write the active screen buffer to stderr.
  void dump_screen_after(int ms);
  void dump_active_screen();
  LRESULT on_session_notice(WPARAM wparam, LPARAM lparam);
  LRESULT on_host_key_request(WPARAM wparam, LPARAM lparam);

 private:
  static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
  LRESULT handle(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);

  void build_menu();
  void layout();
  void paint(HDC dc, const RECT& client);
  void paint_tabs(HDC dc, const RECT& rect);

  void open_server(const std::string& server_id);
  void open_server(const std::string& server_id, bool force_new);
  void close_active_tab();
  void cycle_tab(int delta);
  void confirm_close_tab(size_t index);
  void activate_tab(size_t index);
  void sync_tab_titles();
  void apply_fonts();
  void toggle_files();
  void toggle_monitor();
  void refresh_monitor();

  void command_new_server();
  void command_edit_server();
  void command_delete_server();
  void command_import();
  void command_settings();
  void command_quick_command(int index);
  void command_upload();
  void command_upload_here();
  void command_upload_folder_here();
  void command_choose_local_folder();
  void command_download();
  void command_new_folder(bool local_side);
  void command_delete_files(bool local_side);
  void command_rename(bool local_side);
  void command_refresh_files();
  // Moves an inline ProxyCommand from a parsed ssh command into the proxy list.
  void persist_inline_proxy(Server& server);

  Session* active_session() const;
  TermView* active_view() const;
  int tab_at(int x, int y) const;
  int tab_close_at(int x, int y) const;
  RECT tab_close_rect(const RECT& tab) const;
  RECT content_rect() const;

  App* app_ = nullptr;
  HWND hwnd_ = nullptr;
  std::unique_ptr<ServerList> tree_;
  std::vector<TermView*> views_;
  std::unique_ptr<FilePanel> local_panel_;
  std::unique_ptr<FilePanel> remote_panel_;
  std::unique_ptr<MonitorView> monitor_;
  std::vector<std::wstring> tabs_;
  // Instance id of the session behind each tab (parallel to views_/tabs_).
  std::vector<std::string> view_instances_;
  int active_ = 0;
  int hover_close_ = -1;  // tab index whose × is hovered
  // Splitter between the terminal and the monitor / file bands.
  int splitter_y_ = 0;
  bool splitter_active_ = false;
  bool splitter_dragging_ = false;
  int splitter_grab_ = 0;
  int splitter_start_ = 0;
  bool splitter_hit(int x, int y) const {
    if (!splitter_active_ || splitter_y_ <= 0) return false;
    return y >= splitter_y_ - ui::scale(4) && y <= splitter_y_ + ui::scale(4);
  }
  bool files_visible_ = false;
  bool monitor_visible_ = false;
  HFONT font_ui_ = nullptr;
  HFONT font_bold_ = nullptr;
  int tab_height_ = 30;
  HFONT mono_font_ = nullptr;
  HFONT mono_bold_ = nullptr;
  int mono_width_ = 8;
  int mono_height_ = 16;
  int dump_remaining_ms_ = 0;
  HBRUSH background_ = nullptr;
};

}  // namespace fsc

// Dual pane file manager (local / remote) with drag free transfer buttons.
#pragma once

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "core/sftp.h"
#include "core/win.h"

namespace fsc {

class Session;

class FilePanel {
 public:
  static constexpr const wchar_t* kClassName = L"FscFilePanel";
  static void register_class();

  FilePanel(HWND parent, int id, Session* session, bool local_side);
  ~FilePanel();

  HWND hwnd() const { return hwnd_; }
  void set_session(Session* session);
  void refresh();
  // Starts a listing in the background; the UI thread only renders the result.
  void navigate(const std::string& path);
  void navigate_async(const std::string& path);
  // True while a background listing is in flight.
  bool busy() const { return busy_; }
  const std::string& session_id() const { return session_id_; }
  const std::string& path() const { return path_; }
  std::vector<std::string> selection() const;  // full paths
  void open_selected();
  void open_selected_from_menu();

  static constexpr int kCmdUpload = 3201;
  static constexpr int kCmdDownload = 3202;
  static constexpr int kCmdRefresh = 3203;
  static constexpr int kCmdNewFolder = 3204;
  static constexpr int kCmdDelete = 3205;
  static constexpr int kCmdRename = 3206;
  static constexpr int kCmdParent = 3207;
  static constexpr int kCmdOpen = 3208;
  static constexpr int kCmdEdit = 3209;
  static constexpr int kCmdUploadHere = 3210;
  static constexpr int kCmdUploadFolderHere = 3211;
  static constexpr int kCmdChooseFolder = 3212;

 private:
  // Payload posted from the listing thread to the UI thread.
  struct RemoteListing {
    std::string path;
    std::string home;
    std::vector<std::string> names;
    std::vector<char> dirs;
    std::vector<uint64_t> sizes;
    std::vector<int64_t> times;
    std::vector<std::string> perms;
    std::string error;
  };

  struct Entry {
    std::string name;
    std::string path;
    bool is_dir = false;
    uint64_t size = 0;
    int64_t mtime = 0;
    std::string permissions;
  };

  static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
  LRESULT handle(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
  void paint(HDC dc, const RECT& client);
  // Breadcrumb path bar: one clickable segment per path component. Clicking an
  // empty spot of the bar swaps it for an editable address box.
  struct Crumb {
    RECT rect;
    std::string path;
    std::wstring label;
  };
  void build_crumbs(HDC dc);
  void paint_crumbs(HDC dc, const RECT& bar);
  int crumb_at(int x, int y) const;
  bool path_bar_hit(int x, int y) const;

  void create_path_edit(HWND parent, int id);
  void layout_path_edit();
  void sync_path_edit();
  // Swaps the breadcrumb bar for the address box and back.
  void begin_edit_path();
  void end_edit_path(bool commit);
  void commit_path_edit();
  void focus_self();
  static LRESULT CALLBACK edit_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
                                    UINT_PTR id, DWORD_PTR ref);
  int entry_at(int y) const;
  void open_file(const Entry& entry);
  void copy_selection_paths();
  void show_context_menu(int x, int y);
  void post(int command);

  Session* session_ = nullptr;
  bool local_side_ = true;
  HWND hwnd_ = nullptr;
  HWND parent_ = nullptr;
  std::string path_;
  std::vector<Entry> entries_;
  std::vector<int> selection_;
  int anchor_ = -1;
  int hover_ = -1;
  int scroll_ = 0;
  std::string status_;
  int row_height_ = 24;
  HWND path_edit_ = nullptr;
  bool editing_path_ = false;
  std::vector<Crumb> crumbs_;
  int hover_crumb_ = -1;
  static constexpr int kPathBarHeight = 26;
  static constexpr int kPathEditId = 3301;
  std::string session_id_;
  // Remote home directory, learned from the first listing; used to expand "~".
  std::string home_;
  std::thread worker_;
  std::atomic<bool> busy_{false};
  std::atomic<uint64_t> request_{0};  // latest requested listing
  void apply_remote(const RemoteListing& listing);
  void sort_entries();
  static constexpr UINT kListDone = WM_APP + 20;
};

}  // namespace fsc

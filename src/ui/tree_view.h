// Left sidebar: saved connections grouped by their group name.
#pragma once

#include <string>
#include <vector>

#include "core/win.h"

namespace fsc {

class App;

class ServerList {
 public:
  static constexpr const wchar_t* kClassName = L"FscServerList";
  static void register_class();

  ServerList(HWND parent, int id, App* app);
  ~ServerList();

  HWND hwnd() const { return hwnd_; }
  void reload();
  std::string selected_server_id() const;

  // Commands posted to the parent window.
  static constexpr int kCmdConnect = 3001;
  static constexpr int kCmdNew = 3002;
  static constexpr int kCmdEdit = 3003;
  static constexpr int kCmdDelete = 3004;
  static constexpr int kCmdSftp = 3005;
  static constexpr int kCmdImport = 3006;
  static constexpr int kCmdDuplicate = 3007;
  static constexpr int kCmdChooseKey = 3008;

 private:
  struct Row {
    bool is_group = false;
    std::string group;
    std::string server_id;
    std::string label;
    std::string detail;
    bool online = false;
    int depth = 0;
  };

  static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
  LRESULT handle(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
  void paint(HDC dc, const RECT& client);
  int row_at(int y) const;
  void send_command(int command);
  void show_context_menu(int x, int y);

  App* app_ = nullptr;
  HWND hwnd_ = nullptr;
  HWND parent_ = nullptr;
  std::vector<Row> rows_;
  std::vector<std::string> collapsed_;
  int selected_ = -1;
  int hover_ = -1;
  int scroll_ = 0;
  int row_height_ = 46;
};

}  // namespace fsc

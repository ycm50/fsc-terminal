// Entry point: initialise COM/common controls, load the config, run the frame.
#include "core/win.h"

#include <commctrl.h>
#include <cstdio>
#include <shellapi.h>
#include <objbase.h>

#include "core/log.h"
#include "core/paths.h"
#include "core/socket.h"
#include "i18n/i18n.h"
#include "ui/app.h"
#include "ui/main_window.h"
#include "ui/win32_util.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  fsc::log_init();
  fsc::log_install_crash_handler();
  fsc::log_msg("---- fsc %s start, build %s %s ----", FSC_VERSION, __DATE__, __TIME__);
  fsc::ui::enable_dpi_awareness();
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&controls);

  fsc::App& app = fsc::App::instance();
  std::string error;

  // Headless helpers: --import-finalshell <dir>, --list, --export-key <id>.
  std::string connect_id;
  int dump_seconds = 0;
  std::string data_dir;
  {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring import_dir;
    bool list_only = false;
    bool export_key = false;
    std::string export_id;
    for (int i = 1; i < argc; ++i) {
      const std::wstring arg = argv[i];
      if (arg == L"--import-finalshell" && i + 1 < argc) import_dir = argv[++i];
      else if (arg == L"--list") list_only = true;
      else if (arg == L"--connect" && i + 1 < argc) connect_id = fsc::ui::utf8(argv[++i]);
      else if (arg == L"--data-dir" && i + 1 < argc) data_dir = fsc::ui::utf8(argv[++i]);
      else if (arg == L"--dump-screen" && i + 1 < argc) dump_seconds = _wtoi(argv[++i]);
      else if (arg == L"--export-key" && i + 1 < argc) {
        export_key = true;
        export_id = fsc::ui::utf8(argv[++i]);
      }
    }
    LocalFree(argv);
    if (!data_dir.empty()) fsc::paths::set_data_dir(data_dir);
    if (export_key) {
      if (!app.startup(&error)) return 1;
      for (const auto& server : app.config().servers()) {
        if (!export_id.empty() && server.id != export_id) continue;
        std::printf("%s\t%s\t%s\t%s\t%d\t%s\n", server.id.c_str(), server.host.c_str(),
                    server.user.c_str(), server.key_path.c_str(), server.port,
                    server.key_passphrase.c_str());
      }
      return 0;
    }
    if (!import_dir.empty() || list_only) {
      if (!app.startup(&error)) return 1;
      if (!import_dir.empty()) {
        const auto result = app.config().import_finalshell(fsc::ui::utf8(import_dir));
        app.config().save();
        std::printf("imported %d, skipped %d\n", result.imported, result.skipped);
      }
      for (const auto& server : app.config().servers()) {
        std::printf("%-16s %s\n", server.label().c_str(), server.address().c_str());
      }
      return 0;
    }
  }
  if (!app.startup(&error)) {
    fsc::ui::error_box(nullptr, L"FSC 启动失败", fsc::ui::wide(error));
    return 1;
  }
  if (app.config().ui().theme == "light") {
    fsc::i18n::set_language(fsc::i18n::Lang::ZhCN);
  }

  fsc::MainWindow window(&app);
  if (!window.create()) {
    fsc::ui::error_box(nullptr, L"FSC 启动失败", L"窗口创建失败，请检查系统显示设置。");
    return 1;
  }
  window.show(SW_SHOW);
  // Armed before connecting so the dump still fires if the connection stalls.
  if (dump_seconds > 0) window.dump_screen_after(dump_seconds * 1000);
  if (!connect_id.empty()) window.connect_on_startup(connect_id);

  // The frame installs its own timers (output pump + monitor refresh).

  MSG message;
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
  fsc::log_msg("---- fsc exit ----");
  CoUninitialize();
  return 0;
}

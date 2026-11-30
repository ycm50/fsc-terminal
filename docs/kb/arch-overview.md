# 模块与目录地图：新代码放哪 / 分层与依赖方向（目录结构、源码组织）

一句话：**纯 Win32 自绘界面 + libssh2 阻塞式会话 + 单 UI 线程管所有绘制**。
无 Qt/MFC/任何界面三方库；exe 单文件，运行时只依赖系统 DLL。

## 分层

```
src/main.cpp            入口：命令行、COM/common controls、崩溃处理器
src/ui/                 界面层（只有这层碰 HWND 和 GDI）
  app.cpp               Session / App：连接生命周期、输出泵、采样
  main_window.cpp       框架：标签、band 布局、菜单、命令分发
  term_view.cpp         终端控件：绘制 + 键鼠 + 选区
  tree_view.cpp         连接树
  file_panel.cpp        文件面板（本地/远程）
  monitor_view.cpp      监控面板
  dialogs.cpp           模态对话框
  win32_util.cpp        绘制原语、字体缓存、告警框、DPI、剪贴板
  theme.cpp             Palette（深/浅）
src/core/               与界面无关（可被 ctest 单独链接）
  paths.cpp             数据目录单点决定（便携模式）
  config.cpp            servers/settings/known_hosts + FinalShell 导入
  secret.cpp            DPAPI + AES-256-GCM 保险库
  socket.cpp            TCP + socks5/socks4/http CONNECT
  transport.cpp         SocketTransport / ChannelTransport
  ssh.cpp               SshSession：握手、认证、跳板链、shell、exec
  sftp.cpp              SftpClient
  monitor.cpp           /proc 解析与采样命令拼装
  ssh_command.cpp       `ssh ...` → 连接配置
  json.cpp models.cpp log.cpp
src/terminal/           终端模型
  screen.cpp            16 字节 Cell 的二维格 + 滚动历史
  vt.cpp                VT100/xterm 状态机
src/crypto/             DES/MD5/base64/java.util.Random 克隆/FinalShell codec
src/i18n/               中文文案表 + 外部语言表
src/installer/          独立安装器（内嵌 fsc.exe 作为 RCDATA）
```

## 依赖方向

严格单向：`ui → core → crypto/i18n`。`core` **不得**包含 `ui/` 的头。

唯一例外：`core/ssh.cpp` 用 `i18n::t()` 做认证错误文案，所以测试链接 `ssh.cpp` 时必须同时
链 `i18n.cpp`（见 `issue-test-i18n`）。`ssh.cpp` 里的 UTF-8 转换自己实现，刻意不依赖 `ui`。

## 三个可执行目标

| 目标 | 组成 | 说明 |
| --- | --- | --- |
| `fsc` | main + core + ui + fsc.res | 主程序，静态链接，10.7 MB |
| `fsc-setup` | installer + core 部分 + ui 部分 + 生成的 .rc | 单文件安装器，内嵌 fsc.exe |
| `test_*`（9 个） | 各自需要的 core 源文件 | 控制台程序，ctest 驱动 |

链接系统的库三处都要一致（尤其 `bcrypt`）：主程序、每个测试、安装器。

## 新增代码该放哪（新文件放哪个目录、模块归属）

| 要做的事 | 放哪 |
| --- | --- |
| 新的界面元素 | `src/ui/`，并在 main_window 的 layout() 里分 band |
| 协议/文件/配置逻辑 | `src/core/`，不碰 HWND |
| 终端解析 | `src/terminal/` |
| 文案 | `src/i18n/i18n.cpp` 的键值表 |
| 数据路径 | 一律 `core/paths.h` |

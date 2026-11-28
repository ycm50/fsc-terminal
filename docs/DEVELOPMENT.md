# 开发指南

面向要改这个项目的人。先读 [ARCHITECTURE.md](ARCHITECTURE.md) 了解分层与线程模型。

## 环境

| 项 | 值 |
| --- | --- |
| 编译器 | MSYS2 UCRT64，g++ 16.2（CMake 只支持 MinGW 工具链，MSVC 会拒绝） |
| 构建 | CMake ≥ 3.20 + Ninja |
| 依赖 | `mingw-w64-ucrt-x86_64-libssh2`、`mingw-w64-ucrt-x86_64-openssl`、zlib |

```powershell
$env:PATH = 'A:\msys64\ucrt64\bin;' + $env:PATH
cmake -S . -B build-static -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-static
```

产物：
- `build-static\fsc.exe` —— 主程序，静态链接，10.6 MB，只依赖系统 DLL
- `build-static\fsc-setup.exe` —— 单文件安装器，内嵌上面的 exe，19.8 MB

只构建其中一个：`cmake --build build-static --target fsc` / `--target fsc-setup`。

## 测试

见 [TEST_LIST.md](../TEST_LIST.md)。规则：**只跑改动相关的用例**，除非明确要求全局测试。

```powershell
cd build-static; ctest -R 'test_monitor|test_config' --output-on-failure
```

新增测试 = 在 `tests/` 放一个 `test_xxx.cpp`（`main` 里返回非 0 表示失败），
在 `CMakeLists.txt` 里 `fsc_test(test_xxx <依赖的源文件>)`，然后更新 `TEST_LIST.md`。

## 加一个界面元素

界面全部自绘，没有控件库，套路固定：

1. 在 `MainWindow` 的 `layout()` 里划分 band（从下往上堆叠，**不允许重叠**）
2. `paint()` 里先用 `SaveDC` + `IntersectClipRect` 把自己那块裁出来
3. 命中测试要复用绘制时算出来的矩形（存成成员），不要在两处各算一遍
4. 悬停状态变化只 `InvalidateRect(局部区域)`，不要整窗重绘

踩过的坑：监控面板早期"先预留底部 150px 再画正文"，面板一矮正文高度就是负数，
横条和文字叠在一起。后来改成"先测量所有固定段，剩余空间给图表"，才有现在的样子。

## 加一条文案

**所有面向用户的字符串都必须走 i18n**：

```cpp
table["monitor.memory"] = L"内存";      // src/i18n/i18n.cpp
ui::draw_text(dc, i18n::t("monitor.memory"), ...);
```

要加别的语言，在 `%APPDATA%\fsc\lang\<code>.json` 放一份 `{"key": "text"}` 即可，
不用改代码、不用重新编译。

## 改 SSH / SFTP 相关

- `core/` 里的代码**不得包含 `ui/` 的头**（唯一例外见 ARCHITECTURE 里说的 i18n）。
  原因是测试要把 `core` 单独链接成控制台程序，带上 `win32_util.cpp` 会引入一堆界面符号。
- libssh2 是阻塞 API。任何可能阻塞的调用都不能放在 UI 线程。
- 会话销毁顺序：SFTP 必须 `detach()` 之后才能关掉它借用的会话，否则 libssh2 会断言
  `channel.c:2823`。
- 认证失败文案统一走 `auth_error_text()`，按 `libssh2_session_last_errno()` 的 errno 判定，
  不要直接拼 libssh2 的 message（认证被拒时它经常是空串）。

## 内存规矩

- 新加的"每次采样都更新"的结构必须是 POD + 固定数组，不能有 `std::string`/`std::vector`/`std::map`
- 热点路径（绘制、解析）不分配堆内存
- 队列都有上限，满了丢最旧
- 加完用任务管理器看一眼工作集，超过 30 MB 就要问自己为什么

## 数据目录

**所有运行时数据都走 `core/paths.h`**，不要在别处 `getenv("APPDATA")`：

```cpp
#include "core/paths.h"
const std::string dir = fsc::paths::data_dir();   // <exe dir>\data
```

默认是便携模式：数据跟着 exe 走，整个文件夹拷走即完成迁移。
程序目录不可写时才退回 `%APPDATA%\fsc`。测试用 `paths::set_data_dir()` 指到临时目录，
不要去改环境变量（改了会影响同一进程里的其它路径解析）。

## 图标

`assets/fsc.ico`（7 档尺寸，含 256px PNG 条目）通过 `windres` 编译成 `.rsrc` 节链接进 exe。
Windows 只从 exe 资源节读图标，不会读同目录的 .ico，所以这个链接步骤不能省。
**运行时没有任何绘图代码**。

## 安装器

`src/installer/installer.cpp`（独立 exe，不复用主程序代码）：

- `fsc.exe` 作为 RCDATA 资源 1000 嵌入，构建时由 `build-tools/make_rc.cmake` 生成 .rc
- 安装到 `%LOCALAPPDATA%\Programs\fsc`（per-user，不需要 UAC）
- **不写注册表、不改 PATH、不注册服务**，只建目录 + 写文件 + 建桌面快捷方式
- 卸载：`fsc-setup.exe /uninstall`；连配置一起删：`fsc-setup.exe /uninstall /purge`

改安装器逻辑时注意：`WM_CLOSE` 在安装进行中要直接忽略，否则会留下写了一半的安装目录。

## CI

`.github/workflows/build.yml` 手动触发（`workflow_dispatch`），tag 必填。

- `plan` job 从 `CMakeLists.txt` 的 `set(FSC_ARCHES x86_64 aarch64)` 读架构清单，
  新增目标只改这一行
- 架构 → MSYS2 子系统映射（UCRT64 / CLANGARM64）在 `plan` 里用 `entry()` 函数写一次，
  生成完整 matrix，**不用 `matrix.include` 去补字段**
- 缓存 key 用"架构 + 源码指纹"，不用 `github.sha`（改 README 不该冷启动整个矩阵）
- 用 sccache 不用 ccache：MSYS2 的 ccache 不认 CMake 传的 Windows 风格编译器路径
- 不传 `-j`：Ninja 默认已经是核心数 + 2
- release job `needs` 全部构建，用一条 `gh release create` 同时建 tag 和 release

**workflow 里不放测试/验证步骤。**

### 详细规范查全局知识库

写/改 workflow 前先挂全局库：

```powershell
A:\pyrag\link-kb.ps1 --sqlite github-workflow-guide.sqlite
```

里面收录了 plan/build/release 三段式、runner 标签表、缓存 key 设计、
以及真实踩过的坑（`.gitignore` 的 `build-*/` 吃掉源码目录、arm64 跑在 x64 runner 上等）。
注意：挂载会替换本仓库 `.kb/kb.sqlite` 的链接目标，开发知识库和 workflow 库同一时刻只能挂一个。

## 调试

- 日志：`<exe 目录>\data\fsc.log`（源码树里是 `build-static\data\fsc.log`），逐行 flush，超标自动轮转
- 崩溃：`log_install_crash_handler()` 用 dbghelp 把栈符号化后写进日志
- 界面抓图（不移动鼠标、不注入输入）：
  ```powershell
  # PrintWindow 抓某个子窗口
  & tmpscripts\mon6.ps1
  ```
  探针脚本一律放 `tmpscripts/`（已在 .gitignore），**不要写到项目根目录或 workspace 之外**。

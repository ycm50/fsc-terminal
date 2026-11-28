# FSC 终端（自研 SSH 客户端）

兼容 FinalShell 配置的自制 SSH/SFTP 客户端：C++17 + Win32 自绘界面 + libssh2，无第三方界面库。
界面为简体中文，所有文案走 \`src/i18n\` 的键值表，可在 \`%APPDATA%\fsc\lang\<code>.json\`
放一份键值翻译即可切成别的语言，无需改动界面代码。

## 功能

- **异步连接**：TCP/代理/握手/登录全在工作线程，界面不阻塞，连接中也能继续操作。
- **多标签 SSH 终端**：VT100/xterm 解析（256 色 + 真彩、备用屏、滚动区、bracketed paste、
  鼠标模式标志、宽字符），滚动历史、选区复制、粘贴、查找、Ctrl+滚轮。
- **连接管理**：分组树、密码 / 公钥 / SSH Agent 三种认证、Socks5 / Socks4 / HTTP CONNECT
  代理、跳板机（经已建立的会话做直连转发）。
- **双栏文件管理**：本地 ↔ 远程（SFTP），上传 / 下载 / 递归传输 / 新建目录 / 重命名 /
  删除 / 刷新；远程侧独立会话，不阻塞终端。
- **服务器监控**：CPU、内存、swap、磁盘、网速与负载，2 秒采样并画曲线。
- **快捷命令**：菜单里一键下发到当前终端。
- **FinalShell 互操作**：直接导入 \`<安装目录>\conn\*_connect_config.json\`、代理、私钥与
  快捷命令；口令解密复用其 \`base64(head8 || DES-ECB)\` 方案，写回时也保持同一格式。

## 文档

| 文件 | 内容 |
| --- | --- |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | 分层、线程模型、连接链路、内存策略 |
| [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) | 构建、测试、加界面元素、改 SSH、CI |
| [docs/kb/](docs/kb/) | 开发知识库语料（踩坑记录与约定） |
| [TEST_LIST.md](TEST_LIST.md) | 测试清单（ctest 用例与覆盖范围） |

仓库内还带一份可直接检索的开发知识库 `.kb/kb.sqlite`（28 篇 / 129 块）。
改了 `docs/kb/*.md` 之后要跑 `pwsh -File tools/kb-build.ps1` 重建并一起提交。

## 目录结构

```
src/crypto/    DES、MD5、base64、java.util.Random 克隆、FinalShell 口令编解码
src/core/      JSON、模型、配置存储（DPAPI + AES-256-GCM）、Socket/代理、SSH、SFTP、监控解析
src/terminal/  屏幕模型与 VT 解析器
src/i18n/      中文文案与外部语言表加载
src/ui/        主题、双缓冲、终端控件、连接树、文件面板、监控视图、对话框、主窗口
tests/         ctest 用例（见 TEST_LIST.md）
```

## 直接使用（已编译好的单文件版）

`build-static\fsc.exe` 是单文件、无 DLL 依赖的版本（libssh2 / OpenSSL 已静态链接，只依赖系统
自带的 kernel32/user32），换台机器直接拷过去就能跑，不需要装 MSYS2。

```powershell
# 1. 从现有 FinalShell 安装目录导入连接（口令、私钥、代理、已知主机一起导）
.\build-static\fsc.exe --import-finalshell "A:\finalshell"

# 2. 双击 fsc.exe 打开界面，左侧是连接树：双击即连接，右键有菜单

# 3. 或命令行直接开会话
.\build-static\fsc.exe --connect <连接id>
```

## 界面用法

- **连接树（左）**：双击连接；右键「连接 / 打开 SFTP / 新建 / 编辑 / 复制 / 删除 / 从 FinalShell 导入」。
- **标签栏（顶部）**：每台机器一个标签，中键关闭，Ctrl+Tab 切换。
- **终端（中）**：正常敲命令；选中即复制，Ctrl+Shift+C 复制、Ctrl+Shift+V 粘贴、Ctrl+L 清屏，
  滚轮翻历史，滚到底自动跟随。
- **文件管理（主机 → 文件管理）**：左本地右远程，选中后「上传 →」「← 下载」，支持整目录递归。
- **服务器监控（主机 → 服务器监控）**：CPU / 内存 / 交换 / 磁盘 / 网速 + 负载，2 秒刷新。
- **快捷命令（主机 → 快捷命令）**：一键把命令发到当前终端。

## 安装版（单文件安装包）

`build-static\fsc-setup.exe` 是自带主程序的单文件安装器，双击即可安装：

- **安装目录可选**：界面里可直接编辑或用「浏览…」挑目录，默认 `%LOCALAPPDATA%\Programs\fsc`，**不需要管理员权限**
- 自动创建桌面快捷方式
- **不写注册表、不修改 PATH、不注册服务**
- 卸载：`fsc-setup.exe /uninstall`（加 `/purge` 连配置一起删）

## 构建

需要 MSYS2 UCRT64（g++ / cmake / ninja）与 \`mingw-w64-ucrt-x86_64-libssh2\`、OpenSSL：

```powershell
$env:PATH = 'A:\msys64\ucrt64\bin;' + $env:PATH
cmake -S . -B build-cmake -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-cmake
.\build-cmake\fsc.exe
```

测试见 [TEST_LIST.md](TEST_LIST.md)。

## 命令行

```
fsc.exe                                   # 图形界面
fsc.exe --import-finalshell <安装目录>      # 导入 FinalShell 配置并列出结果
fsc.exe --list                            # 列出已保存的连接
fsc.exe --export-key <连接id>              # 导出私钥路径与口令（调试用）
fsc.exe --connect <连接id>                 # 启动即打开该会话
fsc.exe --connect <id> --dump-screen 10    # 10 秒后把渲染结果写入 %TEMP%\fsc-screen.txt
```

## 配置文件位置

```
%APPDATA%\fsc\servers.json     连接、代理、快捷命令
%APPDATA%\fsc\settings.json    界面设置
%APPDATA%\fsc\known_hosts.json 主机密钥
%APPDATA%\fsc\vault.key        DPAPI 保护的 AES 主密钥
%APPDATA%\fsc\keys\            导入的私钥
```

连接口令以 \`enc:\` 前缀保存（AES-256-GCM，密钥由 Windows DPAPI 按当前用户封存）。

## FinalShell 口令格式（逆向结论）

密文为 \`base64(head[8] || DES-ECB(pkcs5(明文)))\`，DES 密钥由 head 推导：

```
ks  = 3680984568597093857 / new Random(head[5]).nextInt(127)
R   = new Random(ks); R.nextLong() 执行 head[0] 次
n   = R.nextLong(); R1 = new Random(n)
key = md5(be64[head[4], R1.nextLong(), head[7], head[3],
              R1.nextLong(), head[1], R.nextLong(), head[2]])[0:8]
```

head 自带密文，因此该方案只是混淆：拿到配置文件即可还原口令，本项目据此实现导入与
写回，不依赖任何外部工具。

# 架构

一句话：**纯 Win32 自绘界面 + libssh2 阻塞式会话 + 一个 UI 线程管所有绘制**。
没有 Qt、没有 MFC、没有任何界面三方库；exe 单文件，运行时只依赖系统 DLL。

## 分层

```
src/main.cpp            入口：命令行解析、COM/common controls、崩溃处理器
src/ui/                 界面层（只有这一层碰 HWND 和 GDI）
  app.cpp               Session / App：连接生命周期、输出泵、采样
  main_window.cpp       框架：标签栏、布局（band）、菜单、命令分发
  term_view.cpp         终端控件：绘制 + 键鼠 + 选区
  tree_view.cpp         连接树：分组、状态点、右键菜单
  file_panel.cpp        文件面板：本地/远程，SFTP 列表与传输
  monitor_view.cpp      监控面板：指标、进程表、磁盘表
  dialogs.cpp           模态对话框：连接编辑、跳板链、设置、主机密钥
  win32_util.cpp        绘制原语、字体缓存、告警框、DPI、剪贴板
  theme.cpp             Palette（深/浅两套）
src/core/               与界面无关的逻辑（可被 ctest 单独链接）
  config.cpp            servers/settings/known_hosts + FinalShell 导入
  secret.cpp            DPAPI + AES-256-GCM 保险库
  socket.cpp            TCP + socks5/socks4/http CONNECT
  transport.cpp         SocketTransport / ChannelTransport
  ssh.cpp               SshSession：握手、认证、跳板链、shell、exec
  sftp.cpp              SftpClient：列目录、上传下载、属性操作
  monitor.cpp           /proc 解析与采样命令拼装
  ssh_command.cpp       `ssh ...` 命令行 → 连接配置
  json.cpp models.cpp log.cpp
src/terminal/           终端模型（与界面无关）
  screen.cpp            16 字节 Cell 的二维格 + 滚动历史
  vt.cpp                VT100/xterm 状态机
src/crypto/             DES/MD5/base64/java.util.Random 克隆/FinalShell codec
src/i18n/               中文文案表 + 外部语言表
src/installer/          独立安装器（单文件，内嵌 fsc.exe 作为 RCDATA）
```

依赖方向严格单向：`ui → core → crypto/i18n`，`core` 不得反向包含 `ui`。
（唯一例外：`core/ssh.cpp` 用 `i18n::t()` 做认证错误文案，所以测试链接
`ssh.cpp` 时必须同时链 `i18n.cpp`。）

## 线程模型

只有三条线程，且**只有 UI 线程碰 HWND 和 Screen**：

| 线程 | 职责 | 约束 |
| --- | --- | --- |
| UI 线程（主线程） | 所有窗口消息、绘制、Screen 解析消费 | 绝不做阻塞 IO |
| 连接线程（每个 Session 一条，一次性） | TCP/代理/握手/认证/shell 请求 | 完成后 `PostMessage(WM_APP_SESSION)` |
| 驱动线程（每个 shell 一条，常驻） | `libssh2_channel_read` 阻塞读 | 只往有界队列里 `push` |

数据流：

```
驱动线程 read() ──► Session::push_output() ──► ByteQueue(8 MB 上限)
                                                      │
UI 线程 WM_TIMER(pump) ──► Session::pump() ──► VtParser::feed() ──► Screen
                                                      │
                                              TermView::notify_output() → InvalidateRect
```

**为什么这么设计**：libssh2 是阻塞 API，在 UI 线程读会把界面冻住；而在驱动线程直接
解析 VT 会让 Screen 被两个线程访问。中间加一个队列，解析就天然只在 UI 线程发生。

其他跨线程通道：
- `WM_APP_SESSION`（连接结果）、`WM_APP_SAMPLE`（监控采样）、`WM_APP_HOSTKEY`（主机密钥询问，
  用 `SendMessage` 同步等待 UI 回答）
- 文件面板的列表在后台线程完成后 `PostMessage(kListDone)`，UI 线程只负责渲染结果

## 会话与实例

一个"连接"（配置里的 Server）可以被打开多次，每次是一个 **Session 实例**：

- `Session::id()` = server id，用于查配置
- `Session::instance_id()` = `<server_id>#<毫秒时间戳>`，用于标识这一次连接
- **所有按实例区分的地方（标签、终端、监控、文件面板、消息路由）一律用 `instance_id`**

踩过的坑：早期用"第几个 session"当下标去索引 `views_`，但 `sessions_` 里可能残留
刚关闭、驱动线程还没退出的条目，下标对不上，导致第二个标签空白。改成实例 id 后消失。

## 内存策略

目标：常驻 20 MB 级别，不随运行时间增长。

- `Cell` 结构 `static_assert` 压到 16 字节（字符 + 宽字符标志 + 打包的 Attr 字节 + 色索引）
- `HostSample` 全 POD，固定数组：`disks[12]`、`processes[5]`，无 `std::string`/无 `std::map`
- 历史采样用环形缓冲（240 条），曲线用 60 个 `float`，都不扩容
- 输出/输入队列有上限（8 MB / 4 MB），超了丢最旧
- 字体、画刷、画笔都是框架级缓存，重绘时只 SelectObject 不 Create

## 连接链路

```
SshSession::open(ConnectSpec)
  ├─ 无跳板: SocketTransport(socket.connect_with_proxy()) → handshake → auth → OK
  └─ 有跳板: 逐跳 open_over(上一跳的 ChannelTransport)
             libssh2_channel_direct_tcpip_ex(host, port) 得到通道
             → new ChannelTransport(channel) → open_over(...) 递归
```

关键点：`Transport` 抽象掉"底层是 socket 还是 channel"。libssh2 通过
`libssh2_session_callback_set2(LIBSSH2_CALLBACK_SEND/RECV)` 走回调读写，
所以在通道上跑完整 SSH 协议是可行的，跳板链因此可以无限长。

辅助会话：终端用的是 shell 通道；SFTP 和监控另开**独立的 SSH 连接**（`ensure_aux()`），
避免和 shell 抢同一个通道，也避免采样阻塞用户输入。

## 配置与密钥

```
<fsc.exe 所在目录>\data\
  servers.json      连接、代理、快捷命令
  settings.json     界面设置（含 monitor_height / splitter）
  known_hosts.json  主机密钥
  vault.key         DPAPI 封存的 AES-256-GCM 主密钥
  keys\             导入的私钥
  fsc.log           日志（4 MB 轮转）
  lang\             可选的外部语言包
```

数据目录由 `core/paths.cpp` 单点决定：优先 `<exe 目录>\data`（便携），
该目录不可写时才退回 `%APPDATA%\fsc`。`--data-dir <路径>` 可显式覆盖。

口令字段以 `enc:` 前缀保存，内容是 `base64(iv | tag | ciphertext)`；主密钥由
Windows DPAPI 按当前用户封存，换用户/换机器解不开（这是有意的）。

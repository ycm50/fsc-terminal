# 线程模型

## 三条线程

| 线程 | 职责 | 绝对约束 |
| --- | --- | --- |
| UI 线程（主线程） | 所有窗口消息、绘制、VT 解析消费 | 绝不做阻塞 IO |
| 连接线程 | 每个 Session 一条，TCP/代理/握手/认证/shell 请求，完成后退出 | 结果用 `PostMessage(WM_APP_SESSION)` |
| 驱动线程 | 每个 shell 一条，常驻，阻塞 `libssh2_channel_read` | 只往有界队列 push，不碰 Screen |

## 为什么中间要一个队列

libssh2 是阻塞 API：在 UI 线程读会冻界面；在驱动线程直接解析 VT 会让 `Screen` 被两个线程
访问。所以驱动线程只把字节塞进 `ByteQueue`（上限 8 MB），UI 线程的 `WM_TIMER` 泵里
`pump()` 出来喂 `VtParser`，解析天然只在 UI 线程发生。

## 跨线程消息

| 消息 | 方向 | 用途 |
| --- | --- | --- |
| `WM_APP_SESSION` | 连接线程 → UI | 连接成功/失败通知，附带实例 id |
| `WM_APP_SAMPLE` | 采样线程 → UI | 监控数据；UI 侧按 `instance_id` 匹配当前监控的会话 |
| `WM_APP_HOSTKEY` | 连接线程 → UI | 主机密钥询问，用 `SendMessage` 同步等用户回答 |
| `FilePanel::kListDone` | 列表线程 → UI | 目录列表结果，UI 只负责渲染 |

宿主窗口句柄从 `App::instance().ui_window()` 取；窗口还没建好时直接 return，不要缓存。

## 采样节流

监控默认 2 秒一次。点「同步」按钮会立即触发一次，但和定时器做了 900 ms 合并（`last_request_`），
避免刚采完又发一次 SSH 往返。采样日志只在每 15 次或失败时记录，否则日志会被刷屏。

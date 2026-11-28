# SSH 连接链路与跳板机

## 单跳

```
SocketTransport → socket.connect_with_proxy() → libssh2_session_handshake
→ 主机密钥校验 → 认证（密码/公钥/Agent，带回退）→ OK
```

## 跳板链（ProxyJump）

核心是 `Transport` 抽象：底层到底是 socket 还是 libssh2 channel，对上层的 SSH 代码是一样的。

```
for 每一跳:
  SshSession::open_over(上一跳的 ChannelTransport) → 得到跳板会话
  libssh2_channel_direct_tcpip_ex(目标host, 目标port) → 得到通道
  把通道包成 ChannelTransport
最后一跳: open_over(ChannelTransport) → 目标主机
```

通道不是真实 socket，所以必须在 `open_over()` 里装回调：

```cpp
libssh2_session_callback_set2(session, LIBSSH2_CALLBACK_SEND, transport_send_callback);
libssh2_session_callback_set2(session, LIBSSH2_CALLBACK_RECV, transport_recv_callback);
```

这样 libssh2 完全不知道自己在通道上跑，跳板链想多长都行。

## 辅助会话

终端用的是 shell 通道。SFTP 和监控**另开独立 SSH 连接**（`Session::ensure_aux()`），理由：

- 不和 shell 抢同一个通道
- 监控采样是阻塞的 `exec`，放在 shell 通道上会卡住用户输入

`ensure_aux()` 失败时把原因记到 `aux_error_`，SFTP/监控各自显示这个错误。

## SFTP 销毁顺序

SFTP 借用的是辅助会话，销毁时必须先 `SftpClient::detach()` 再关会话，
否则 libssh2 会断言失败（`channel.c:2823`）。

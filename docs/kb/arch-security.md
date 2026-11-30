# 安全模型：凭据保险库、主机密钥、口令（vault.key / DPAPI / AES-GCM）

## 一句话

**没有用户主密码。** 一个 32 字节随机密钥由 DPAPI 按当前 Windows 用户封存，
程序用它做 AES-256-GCM 加解密；换用户或换机器，密钥解不开，口令需要重填。

## 密钥的生命周期（`core/secret.cpp`）

```
首次运行：
  RAND_bytes(32)                → raw key
  CryptProtectData(raw)         → 用当前用户凭据封存
  base64                        → <data>/vault.key
  raw 留在进程内存 key_[32]

之后每次：
  读 vault.key → base64 解码 → CryptUnprotectData → key_
  失败（换用户/换机器/被改动）→ 报 "vault key is corrupt" 或 "has unexpected size"
```

`CRYPTPROTECT_UI_FORBIDDEN`：不弹 DPAPI 自己的界面，失败就失败，由调用方处理。

## 口令字段格式

```
enc: base64( iv[12] | tag[16] | ciphertext )
```

- 算法 `EVP_aes_256_gcm()`，IV 每次 `RAND_bytes` 重新生成
- 加密失败或密钥未就绪时**返回明文**（宁可明文可用也不丢数据）——这是刻意的取舍
- `enc:` 前缀让明文与密文可以共存于同一个 `servers.json`

## 主机密钥校验

`known_hosts` 存 `host:port → 算法 + base64 公钥`。

```
首次连接  → 弹窗显示指纹，确认后写入
指纹变了  → 拒绝连接并提示可能的中间人，需手动删条目
```

回调发生在 libssh2 握手过程中，所以用 `SendMessage(WM_APP_HOSTKEY)` **同步**询问 UI 线程——
必须阻塞到用户作答，不能用 `PostMessage`。

## 认证顺序

`core/ssh.cpp` 按配置首选方式尝试，失败降级：

| 首选 | 降级顺序 |
| --- | --- |
| 公钥 | key → password → agent |
| 密码 | password → key → agent |
| agent | agent → key → password |

全失败时 `auth_error_text()` 把 libssh2 errno 映射成中文，并列出**已尝试**与**服务端允许**的方式。

## 口令不进命令行

`ssh` 命令行解析（`core/ssh_command.cpp`）只提取 host/port/user/密钥路径，
不解析 `sshpass -p` 之类的明文口令，也不写进配置。

## 日志与崩溃报告

`core/log.cpp` 写 `<data>/logs/app.log`，固定条数滚动。
崩溃处理器 dump 寄存器与栈回溯，**不写内存内容**，避免口令进崩溃报告。

## 已知取舍

- 没有自动锁定：程序开着就一直可用
- 进程内存里的明文口令在存活期间一直存在（未做内存加密）
- 密钥未就绪时加密降级为明文存储，安全性让位于可用性
- DPAPI 绑定当前用户：多用户共用一个安装目录时会互相解不开

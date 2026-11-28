# 问题：认证失败弹英文，而且冒号后面什么都没有

## 现象

错误框显示 `authentication failed for root@192.168.1.122:`，原因部分是空的。

## 根因

```cpp
*error = "authentication failed for " + spec.user + "@" + spec.host + ": " +
         last_error_text(session->session_);
```

两个问题：

1. 硬编码英文，没走 i18n
2. `libssh2_session_last_error()` 在认证被拒时**经常返回空串**，所以冒号后面是空的

## 修法

改成按 errno 判定（`libssh2_session_last_errno()` 是可靠的）：

| errno | 含义 | 文案 |
| --- | --- | --- |
| `LIBSSH2_ERROR_AUTHENTICATION_FAILED` | 密码错 / 公钥被拒 | 认证失败：用户名或密码不正确。 |
| `LIBSSH2_ERROR_PUBLICKEY_UNVERIFIED` | 服务器拒绝这把私钥 | 认证失败：服务器拒绝了这把私钥。 |
| `LIBSSH2_ERROR_METHOD_NOT_SUPPORTED` | 不支持该认证方式 | 认证失败：服务器不支持所选的认证方式。 |
| `LIBSSH2_ERROR_SOCKET_TIMEOUT` | 超时 | 认证失败：等待服务器响应超时。 |

并附带上下文：`user@host:port`、已尝试的方法、服务器允许的方法。

## 顺带做的认证回退

原来只试一种方式。现在按 FinalShell 的顺序依次尝试：

| 配置的方式 | 尝试顺序 |
| --- | --- |
| 公钥 | 私钥 → 密码 → SSH Agent |
| 密码 | 密码 → 私钥 → SSH Agent |
| SSH Agent | Agent → 私钥 → 密码 |

空密码/空私钥路径会被跳过。全部失败才报错，并在错误里列出"已尝试"。

## 教训

**不要依赖 libssh2 的错误字符串**，它在很多路径上是空的。用 errno。

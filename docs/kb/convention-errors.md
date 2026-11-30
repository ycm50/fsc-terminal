# 约定：错误处理与提示（弹窗 API / 日志位置 / 不要吞错误）

## 分三类

| 类别 | 例子 | 处理 |
| --- | --- | --- |
| 用户可修复 | 密码错误、目录不存在、端口被占 | 弹窗说明**做什么**，带具体值 |
| 环境异常 | 数据目录不可写、vault.key 损坏 | 说明后果 + 回退行为 |
| 程序内部错 | JSON 解析失败、协议异常 | 记日志，界面给通用提示，不暴露内部细节 |

## 文案要求

1. 说清**发生了什么、用户能做什么**，不要只说「操作失败」
2. 带具体值：「无法创建 C:\x\data」比「无法创建目录」有用
3. 不显示英文原文（libssh2 errno 必须映射，见 `issue-auth-english`）
4. 全部走 `i18n::t()`，见 `convention-i18n`

## 弹窗 API（`ui/win32_util.h`）

**自绘，不要用 MessageBox**——系统弹窗会破坏深色主题，也没有统一的布局保护。

```cpp
// 通用：自定义按钮、默认按钮、底部提示
int alert(HWND owner, AlertKind kind, const std::wstring& title,
          const std::wstring& body, const std::vector<std::wstring>& buttons,
          int default_index = 0, const std::wstring& hint = L"");

bool confirm(HWND owner, const std::wstring& text, const std::wstring& title = L"确认");
void notice(HWND owner, const std::wstring& title, const std::wstring& text);
void warn(HWND owner, const std::wstring& title, const std::wstring& text);
void error_box(HWND owner, const std::wstring& title, const std::wstring& text);
```

行为约定：

- **Enter = 默认按钮，Esc = 取消**，按钮由我们自己画，不响铃
- 文字与按钮的矩形由 `alert_geometry()` 统一算出（见 `issue-alert-duplicate`）

## 日志 API（`core/log.h`）

```cpp
void log_init();                              // 幂等
void log_msg(const char* format, ...);        // printf 风格，带时间戳与线程标记，立即 flush
void log_install_crash_handler();             // 装崩溃处理器
```

落盘位置：**`%APPDATA%\fsc\fsc.log`**，4 MB 滚动。
注意它和配置文件不在一处——数据目录是便携的（`convention-data-dir`），日志仍走 APPDATA。

要点：

| 该做 | 不该做 |
| --- | --- |
| 记录状态变化和失败原因 | 记口令、私钥内容、完整配置 |
| 高频事件每 N 次记一条 | 每 2 秒采样都记，日志被刷满 |
| 失败时记 errno / 返回码 | 只记「失败了」 |

## 错误不要吞

```cpp
// 反例：调用方无从判断
void save() { write_file(path, data); }

// 正例：bool + 错误串
bool save(std::string* error);
```

`core/` 的公开函数基本都遵循 `bool xxx(std::string* error)`。

## 相关

- 文案规范：`convention-i18n`
- 认证错误映射：`issue-auth-english`
- 日志位置与数据目录的区别：`convention-data-dir`
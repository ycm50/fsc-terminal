# 约定：文案必须走 i18n

## 规则

**所有面向用户的字符串**都通过 `i18n::t("key")` 取，不许在界面代码里写死中文字面量。

```cpp
// 文案表：src/i18n/i18n.cpp
table["monitor.memory"] = L"内存";

// 使用处
ui::draw_text(dc, i18n::t("monitor.memory"), rect, ...);
```

## 为什么

产品只发简体中文版，但布局和键值表是分开的：在 `%APPDATA%\fsc\lang\<code>.json` 放一份 `{"key": "text"}` 就能切语言，不用改代码、不用重编译。

## 例外

- 日志（`log_msg`）用英文，便于 grep
- 内部错误字符串（如 `"no ssh session"`）用英文，展示前会被翻译层包一层
- 测试断言用英文

## 键命名

`模块.对象[.子项]`，例如 `conn.auth.password`、`file.upload`、`ssh.auth.failed`、`menu.host.monitor`。

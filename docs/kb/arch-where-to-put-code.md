# 新代码该放哪个目录（模块归属 / 新文件放哪）

## 一表定位

| 你要做的事 | 放哪 | 要动哪里 |
| --- | --- | --- |
| 新的界面元素 | `src/ui/<name>_view.cpp/.h` | 在 `main_window.cpp` 的 `layout()` 里分 band |
| 新的对话框 | `src/ui/dialogs.cpp` | 用 `Form` 的网格布局，别手摆坐标 |
| 协议 / 文件 / 配置逻辑 | `src/core/` | 不碰 HWND，可被 ctest 单独链接 |
| 终端解析 | `src/terminal/` | `vt.cpp` 状态机 + `screen.cpp` 模型 |
| 加解密 | `src/crypto/` | 自实现，不引第三方 |
| 文案 | `src/i18n/i18n.cpp` 的键值表 | 用 `i18n::t("键")` |
| 数据路径 | 一律 `core/paths.h` | 不要自己读 `APPDATA` |
| 安装器逻辑 | `src/installer/installer.cpp` | 独立程序，不复用主程序代码 |

## 目录职责一句话

```
ui/       只有这层碰 HWND 和 GDI
core/     与界面无关，可被测试单独链接
terminal/ 终端模型与解析，也不碰界面
crypto/   自实现的 DES/MD5/base64/java.util.Random
i18n/     文案键值表 + 外部语言表
installer/ 独立 exe
```

## 依赖方向（不能反向）

`ui → core → crypto/i18n`

`core/` 里**不许**出现 `#include "ui/..."`。唯一例外是 `core/ssh.cpp` 用了 `i18n::t()`，
所以测试链接 `ssh.cpp` 时必须同时链 `i18n.cpp`（见 `issue-test-i18n`）。
`ssh.cpp` 需要的 UTF-8 转换自己实现，刻意不依赖 `ui`。

## 新增文件后要做的三件事

1. 加进 `CMakeLists.txt` 的 `FSC_CORE` / `FSC_UI` 列表
2. 如果是界面元素，在 `main_window.cpp` 的 `layout()` 里给它分一段 band（不许重叠）
3. 如果 `core/` 里引用了新东西，检查**主程序 / 9 个测试 / 安装器**三处链接列表是否都要跟着改

## 详细分层图

见 `arch-overview`。

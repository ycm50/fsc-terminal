# 问题：test_ssh 链接失败 undefined reference to fsc::i18n::t

## 现象

```
ssh.cpp:(.text+0xb4e): undefined reference to `fsc::i18n::t(std::string const&)'
```

## 根因

为了让认证错误使用中文文案，`core/ssh.cpp` 引用了 `i18n::t()`，但 `test_ssh` 的源文件列表里没有 `src/i18n/i18n.cpp`。

## 修法

1. `CMakeLists.txt` 里给 `test_ssh` 补上 `src/i18n/i18n.cpp`
2. `i18n.cpp` 里用了 FSC_VERSION 宏（关于文本），而该宏原先只在主程序目标上定义，所以在 `fsc_test()` 函数里统一加：

```cmake
target_compile_definitions(<name> PRIVATE FSC_VERSION="<PROJECT_VERSION>")
```

## 注意

不要图省事把 `ui/win32_util.cpp` 链进测试里——那会带进一堆界面符号。`core/ssh.cpp` 里需要的 UTF-8 转换在文件内部自己实现了（`wide()` / `utf8()`），刻意不依赖 `ui` 层。

## 教训

`core` 层引用了什么，测试就得链什么。**加依赖时先想一遍「这个源文件会被哪些测试链接」**。

# 终端模型与 VT 解析（支持哪些转义序列 / xterm 兼容性 / Cell 布局）

`src/terminal/` 是最底层的子系统：把 SSH 字节流变成可绘制的二维字符格。

## 两个类的分工

| 文件 | 职责 | 边界 |
| --- | --- | --- |
| `screen.h/cpp` | 二维字符格、滚动历史、光标、滚动区、备用屏、选区文本提取 | 不认识转义序列 |
| `vt.h/cpp` | VT100/xterm 状态机，把字节翻译成 Screen 调用 | 不绘制 |

**Screen 是纯数据模型**，测试里可直接构造断言（`tests/test_vt.cpp` 就是这么做的）；
**VtParser 只发指令**，不知道屏幕怎么画。

## Cell 的真实布局

```cpp
struct Cell {
  uint32_t codepoint = ' ';   // 4
  Attr attr;                  // 11：Color fg(4) + Color bg(4) + flags(1) + padding
  uint8_t cell_flags = 0;     // 1：Wide / WideTail
};
static_assert(sizeof(Cell) == 16, "terminal cells must stay 16 bytes");
```

注释里给了量级：120×40 屏 + 5000 行滚屏 = 68 万格，**每多 1 字节就是 0.7 MB**。
改 Cell 之前先看这条 `static_assert`。

`Attr` 的 flags 打包成单字节：Bold / Dim / Italic / Underline / Blink / Reverse / Strike。
颜色用 `Color{Kind, index, r, g, b}`，`Kind` 为 Default / Indexed / Rgb。

## 支持的范围（以 vt.cpp 的 switch 为准）

| 类别 | 序列 |
| --- | --- |
| 光标 | `A B C D E F G H d u`、`s/r`（保存恢复）、`7/8` |
| 擦除 | `J K X`（整屏/到端点/指定字符数） |
| 插入删除 | `L P @`、`S T`（滚动） |
| 滚动区 | `r`（DECSTBM） |
| 属性 | `m`（SGR，含 256 色与真彩） |
| 私有模式 | `?1049` 备用屏、`?47/?1047/?1048`、`?7` 自动换行、`?25` 光标、`?1000/1002/1003` 鼠标、`?1006` SGR 鼠标、`?2004` bracketed paste |
| 其他 | `(` `)` `*` `+`（字符集选择，存了标志）、`[` `]`（OSC，主要用于标题） |

## 已解析但未完全实现的部分

| 能力 | 状态 |
| --- | --- |
| 鼠标上报 | `?1000/1002/1003/1006` 存了 `mouse_mode_` / `sgr_mouse_`，但 TermView **没有实现上报** |
| 应用光标键 `DECCKM` | `application_cursor_keys()` 有实现，TermView 的 `key_sequence()` **已用上**（发 `\x1bOA` 而非 `\x1b[A`） |
| 字符集切换 `( ) * +` | 解析了但只存标志，没做 G0/G1 映射 |
| 六线图形、OSC 8 超链接 | 未实现 |
| 双击选词、URL 识别 | 未实现 |

## 数据流

```
驱动线程 read()
  → ByteQueue（出 8 MB / 入 4 MB 上限，满了丢最旧）
     → UI 线程 WM_TIMER pump()
        → VtParser::feed(bytes)
           → Screen::put / erase_display / scroll_up ...
              → Screen::mark_dirty()
                 → TermView::notify_output() → InvalidateRect
```

**解析只在 UI 线程做**（见 `arch-threads`）。驱动线程只搬字节。

## 渲染提示

`Screen` 有两级脏标记：`mark_dirty()` 置整屏脏，`line_dirty(row)` 按行。
`take_dirty()` 取走并清除全局脏标记。改渲染逻辑时别绕过这套，否则会全屏重绘导致卡顿。

## 改这里的风险点

- `resize()` 时注意别丢备用屏内容（vim 切窗口会触发 resize）
- 滚屏是 `std::deque` 环形结构，`line_at(view_row)` 的负索引就是滚屏历史，别弄反
- 宽字符占两格（`Wide` + `WideTail`），擦除/插入要成对处理，否则留半格
- 组合字符直接覆盖前一格，不新增格子
- `full_reset()` 会把 `alternate_`、`bracketed_paste_`、`mouse_mode_` 等全部复位

## 测试

| 文件 | 覆盖 |
| --- | --- |
| `tests/test_vt.cpp` | 光标、擦除、SGR、滚动区、备用屏、宽字符 |
| `tests/test_stress.cpp` | 大量输出 + 反复 resize，验证内存有界 |

两个都只链 `vt.cpp` + `screen.cpp`，不碰界面（见 CMakeLists 的 `fsc_test(...)` 列表）。

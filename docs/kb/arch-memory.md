# 内存策略

目标：常驻 20 MB 级别，不随运行时间增长。

## Cell 布局

终端一个字符是一个 `Cell`，用 `static_assert` 压到 16 字节：

- 宽字符存储（`wchar_t`）
- 宽字符标志位
- 打包的 `Attr` 单字节（粗体/下划线/反显等位标志）
- 前景/背景色索引

## 固定容量结构

`HostSample` 全部是 POD + 固定数组，**不允许**出现 `std::string`、`std::vector`、`std::map`：

- `char hostname[64]` / `char os_name[64]` / `char ip[48]` / `char uptime[40]`
- `DiskEntry disks[12]`
- `ProcessEntry processes[5]`（名字 40 字节，够放下 `systemd-resolve`）

历史采样是 240 条环形缓冲，曲线是 60 个 `float`，都预分配不扩容。

## 队列上限

- shell 输出队列 8 MB，输入队列 4 MB，满了丢最旧
- `std::stable_sort` 之前先 `reserve(256)`，避免大目录反复重分配

## 绘制不分配

字体、画刷、画笔都是框架级缓存（`apply_fonts()` 时建好），重绘只 `SelectObject`/换色，
不在 `WM_PAINT` 里 Create/Delete GDI 对象。

## 自查

加完功能用任务管理器看工作集；超过 30 MB 就要问自己为什么。

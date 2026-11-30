# 症状 → 文档 索引

按「看到什么」查，比按模块名查快。

## 界面

| 症状 | 原因 | 详见 |
| --- | --- | --- |
| 第二个同名连接的标签是空白的 | 用数组下标关联标签与会话，而非实例 id | issue-tab-blank |
| 监控面板文字和横条叠在一起 | 先预留固定高度再画正文，矮面板时高度算成负数 | issue-monitor-overlap |
| 告警框底部文字重影 | 按钮和提示各算一套坐标 | issue-alert-duplicate |
| 连接对话框控件互相压住 | 固定坐标手摆控件 | issue-dialog-overlap |
| 安装器文字和控件压在一起 | 布局与绘制各算一套坐标，应统一 compute_geometry() | build-installer |
| 标题栏/任务栏没有图标 | .res 没入链接 / windres 缺 -O coff / 窗口类没设 hIcon | issue-icon-not-linked |
| 切换标签卡顿 | 终端重绘未裁剪，或输出泵读错会话 | convention-ui-layout / issue-tab-blank |

## 数据与配置

| 症状 | 原因 | 详见 |
| --- | --- | --- |
| 程序写到了 C:\Users\...\AppData | 旧版本用 %APPDATA%，现在应走 paths::data_dir() | convention-data-dir |
| 换机器后口令解不开 | vault.key 由 DPAPI 按当前用户封存 | convention-data-dir |
| 换了安装目录数据还在老地方 | 数据目录没跟着 exe 走 | build-installer |
| 加密保存后 servers.json 里是乱码 | 正常，口令是 enc:base64(iv|tag|密文) | convention-data-dir |

## 终端与 SSH

| 症状 | 原因 | 详见 |
| --- | --- | --- |
| 界面在连接时冻住 | 阻塞调用跑在 UI 线程，应走工作线程 + PostMessage | arch-threads |
| 认证失败弹英文且冒号后为空 | 硬编码英文，且 libssh2 的错误串常为空，应按 errno | issue-auth-english |
| 跳板机连不上目标 | 通道未包成 ChannelTransport / 未装 SEND-RECV 回调 | arch-ssh |
| 关标签时断言 channel.c:2823 | SFTP 未 detach 就关了借用会话 | arch-ssh |
| 内存一直涨 | 新加的采样结构带了 std::string/vector，或在绘制里分配 | arch-memory |

## 监控

| 症状 | 原因 | 详见 |
| --- | --- | --- |
| 进程表和磁盘表全空、IP 不显示 | 段落解析漏了 IP/HOST/DISK/PS 四个 section | issue-disk-empty |
| 磁盘表一行都没有 | parse_disk_table 按紧凑格式解析，实际是 df -kP 六列 | issue-disk-empty |
| 采样频率把日志刷满 | 每 2 秒记一行，应每 15 次或失败才记 | ui-monitor-panel |

## 构建与 CI

| 症状 | 原因 | 详见 |
| --- | --- | --- |
| 链接报 fsc.exe: Permission denied | 程序还在运行，Windows 不让覆盖 | issue-link-dll |
| test_ssh 报 undefined reference to i18n::t | core 用了 i18n，测试没链 i18n.cpp | issue-test-i18n |
| test_* 报 undefined reference to BCryptGenRandom | 链接 libcrypto 的目标缺 bcrypt（主程序/测试/安装器三处都要） | issue-ci-bcrypt-link |
| CI 报 build-tools missing | .gitignore 的 build-*/ 吃掉了源码目录 | issue-ci-build-tools-missing |
| CI 报 cannot execute binary file | arm64 工具链跑在 x64 runner 上 | issue-ci-arm64-runner |
| CI 报 windres not recognized | 前缀写死；runner 上 MSYS2 在 _temp 下 | issue-ci-msys2-prefix |
| arm64 报 getenv / Rip 不存在 | 缺 <cstdlib>；CONTEXT 字段名随架构变化 | issue-ci-arm64-portability |
| release 报 Permission denied（126） | 多行命令漏续行符，参数变成命令 | issue-ci-release-line-continuation |
| .rsrc 段只有 0x320 字节 | 预编译 .res 没标 EXTERNAL_OBJECT | issue-icon-not-linked |

## 定位口诀

1. 先看**是否只在一个架构/一个目标上失败** —— 是则该处的依赖列表不一致
2. 再看**失败点在第几个编译动作** —— 第一个动作挂是基础设施，编一半挂是代码，编完挂是链接
3. 最后看**是否有第二个同形状的报错** —— 有就说明上一轮只修了一个实例，该扫全

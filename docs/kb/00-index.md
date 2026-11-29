# FSC 终端 开发知识库

这个目录是给 `kb_search` / `kb_rag` 用的开发知识库语料。改了这里的 md 之后必须重跑
`tools\kb-build.ps1` 并把 `.kb/kb.sqlite` 一起提交，否则别人 clone 到的是旧库。

## 文档地图

| 文件 | 回答什么 |
| --- | --- |
| arch-overview.md | 整体分层、线程模型、为什么这么设计 |
| arch-threads.md | 三条线程各自的职责与跨线程通信 |
| arch-memory.md | 内存策略、Cell 布局、环形缓冲、队列上限 |
| arch-ssh.md | SSH 连接链路、跳板机实现、辅助会话 |
| issue-tab-blank.md | 第二个标签空白：下标 vs 实例 id |
| issue-monitor-overlap.md | 监控面板文字重叠：预留高度算成负数 |
| issue-auth-english.md | 认证失败显示英文且原因为空 |
| issue-disk-empty.md | 磁盘表和进程表全空：段落解析漏了四个 section |
| issue-dialog-overlap.md | 连接对话框控件重叠：固定坐标摆放 |
| issue-alert-duplicate.md | 告警框文字重影：布局和绘制各算一套坐标 |
| issue-link-dll.md | 链接失败：Permission denied（进程还开着） |
| issue-test-i18n.md | 测试链接失败：ssh.cpp 用了 i18n 但测试没链 i18n.cpp |
| convention-i18n.md | 文案一律走 i18n 键 |
| convention-temp.md | 临时文件只放 tmpscripts/ |
| convention-test.md | 只跑相关测试、TEST_LIST.md 是权威清单 |
| convention-ui-layout.md | band 布局不许重叠，命中测试复用绘制矩形 |
| ui-monitor-panel.md | 监控面板结构：指标/进程表/速率/磁盘表 |
| ui-file-panel.md | 文件面板：面包屑、右键菜单、快捷键 |
| build-env.md | MSYS2 UCRT64 工具链、静态链接、产物大小 |
| build-installer.md | 单文件安装器：资源嵌入、不写注册表 |
| build-ci.md | GitHub Actions：手动触发、架构矩阵、sccache |
| issue-ci-build-tools-missing.md | CI 报 build-tools 缺失：.gitignore 通配符吃掉了源码目录 |
| issue-ci-arm64-runner.md | arm64 job 报 Exec format error：runner 架构不对 |
| issue-ci-msys2-prefix.md | CI 报 windres not recognized：MSYS2 前缀写死、arm64 缺 binutils |
| issue-ci-arm64-portability.md | arm64 上 clang 报 getenv/Rip 不存在：缺头文件与寄存器字段名 |
| issue-ci-bcrypt-link.md | 测试链接失败：漏链 bcrypt（OpenSSL 3 的 BCryptGenRandom） |
| issue-ci-release-line-continuation.md | release 报 Permission denied：续行符漏写，参数变成命令 |
| issue-icon-not-linked.md | 没有图标：.res 没入链接、windres 缺 -O coff、窗口类没设 hIcon |

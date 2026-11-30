# FSC 终端 开发知识库

给 `kb_search` / `kb_rag` 用的开发语料。改了这里的 md 之后必须重跑
`tools\kb-build.ps1` 并把 `.kb/kb.sqlite` 一起提交，否则别人 clone 到的是旧库。

## 怎么查

| 你的处境 | 先看 |
| --- | --- |
| 有报错/界面不对 | **symptom-index**（按现象找） |
| 要改代码 | arch-* 四篇 + convention-ui-layout |
| 要动构建/CI | build-env → build-installer → build-ci |
| 想知道为什么这么改 | 对应的 issue-* 篇（每篇都有「教训」段） |

## 架构

| 文件 | 回答什么 |
| --- | --- |
| arch-threads.md | 三条线程各自的职责、跨线程消息、为什么中间要队列 |
| arch-memory.md | Cell 布局、固定容量结构、环形缓冲、队列上限 |
| arch-ssh.md | 单跳/跳板链路、Transport 抽象、辅助会话、SFTP 销毁顺序 |
| arch-terminal.md | 终端模型、Cell 16 字节布局、VT 支持的序列、已解析未实现的部分 |
| arch-security.md | 凭据保险库、DPAPI+AES-GCM、主机密钥校验、认证降级顺序 |
| arch-finalshell-import.md | **FinalShell 配置解密**：密钥推导、Java Random 克隆、排查表 |
| arch-overview.md | 模块与目录地图、分层与依赖方向 |
| arch-where-to-put-code.md | **新代码放哪个目录**、模块归属、新增文件要做的事 |

## 界面

| 文件 | 回答什么 |
| --- | --- |
| ui-monitor-panel.md | 面板结构、单表三列、可拖分隔线、滚轮滚动 |
| ui-file-panel.md | 面包屑路径栏、右键菜单、快捷键、异步列表 |
| convention-ui-layout.md | band 布局不许重叠、命中测试复用绘制矩形 |

## 约定

| 文件 | 回答什么 |
| --- | --- |
| convention-i18n.md | 文案一律走 i18n 键（含例外清单） |
| convention-temp.md | 临时文件只放 tmpscripts/ |
| convention-test.md | 只跑相关测试、TEST_LIST.md 是权威清单 |
| convention-data-dir.md | 数据目录 paths::data_dir()、便携模式、--data-dir |
| convention-errors.md | 错误分三类、弹窗 API、日志 API、不要吞错误 |
| convention-verify-ui.md | **怎么验证界面改动**：PrintWindow、几何枚举、不碰鼠标 |

## 构建与发布

| 文件 | 回答什么 |
| --- | --- |
| build-env.md | MSYS2 UCRT64、静态链接、产物大小 |
| build-installer.md | RCDATA 嵌入、compute_geometry 布局、安装目录可选、不写注册表 |
| build-ci.md | 手动触发、架构矩阵、sccache、MSYS2 前缀、release shell 写法 |

## 踩坑记录

每条都对应一次真实故障，末尾有「教训」。

| 文件 | 问题 |
| --- | --- |
| issue-tab-blank.md | 第二个同名连接的标签空白：下标 vs 实例 id |
| issue-monitor-overlap.md | 监控面板文字重叠：预留高度算成负数 |
| issue-alert-duplicate.md | 告警框底部文字重影：布局与绘制各算一套坐标 |
| issue-dialog-overlap.md | 连接对话框控件重叠：固定坐标摆放 |
| issue-auth-english.md | 认证失败弹英文且原因为空：应按 errno 判定 |
| issue-disk-empty.md | 进程表/磁盘表全空：段落解析漏了四个 section |
| issue-icon-not-linked.md | 没有图标：.res 没入链接 + windres 缺 -O coff + 窗口类没设 hIcon |
| issue-link-dll.md | 链接 Permission denied：进程还在跑 |
| issue-test-i18n.md | 测试链接失败：core 用了 i18n 但没链 i18n.cpp |
| issue-ci-build-tools-missing.md | CI 报文件缺失：.gitignore 通配符吃掉源码目录 |
| issue-ci-arm64-runner.md | arm64 报 Exec format error：runner 架构不对 |
| issue-ci-msys2-prefix.md | windres not recognized：前缀写死、arm64 缺 binutils |
| issue-ci-arm64-portability.md | getenv/Rip 不存在：缺 <cstdlib>、CONTEXT 字段名随架构变 |
| issue-ci-bcrypt-link.md | BCryptGenRandom undefined：三类目标都要链 bcrypt |
| issue-ci-release-line-continuation.md | release 报 126：多行命令漏续行符 |

## 反查表

| 文件 | 症状 |
| --- | --- |
| symptom-index.md | 按界面/数据/终端/监控/构建分类的现象索引 |
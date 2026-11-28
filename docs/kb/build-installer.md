# 单文件安装器

## 结构

fsc-setup.exe 是一个独立程序，把 fsc.exe（10.6 MB）作为 RCDATA 资源 1000 嵌在里面。
构建时 build-tools/make_rc.cmake 生成 .rc 模板，windres 编译进资源节。

所以分发时只有一个 exe 文件，没有附带文件。

## 安装行为

| 项 | 值 |
| --- | --- |
| 安装位置 | %LOCALAPPDATA%\Programs\fsc |
| 权限 | per-user，不需要 UAC |
| 桌面快捷方式 | 用 IShellLink 创建，IconLocation 指向 fsc.exe,0 |
| 注册表 | **不写任何键** |
| PATH | **不修改** |
| 服务/计划任务 | 无 |

卸载就是删目录 + 删快捷方式。配置目录 %APPDATA%\fsc 默认保留。

## 命令行开关

| 开关 | 作用 |
| --- | --- |
| /silent | 静默安装（无界面） |
| /uninstall | 卸载 |
| /purge | 卸载时连配置一起删 |

## 界面

深色自绘窗口：图标（从资源加载）+ 产品名 + 目标路径 + 进度条 + 状态行 +
「创建桌面快捷方式」勾选 + 安装/取消按钮。

## 实现注意

安装进行中 WM_CLOSE 必须直接忽略，否则会留下写了一半的安装目录。
文件复制在工作线程里做，通过 PostMessage(WM_APP+1) 更新进度。

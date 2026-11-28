# 约定：临时文件只放 tmpscripts/

## 规则

所有探针脚本、截图、一次性测试程序、测试用的假 APPDATA，**一律放项目下的 `tmpscripts/`**：

- 不放到项目根目录
- 不放到 workspace 之外（特别注意 `~/.dsh` —— 那是 DSH 自己的运行时目录，必须保持干净）

`tmpscripts/` 已写进 `.gitignore`，永不入库。

## 测试用的沙盒 APPDATA

```powershell
Start-Process -FilePath '.\build-static\fsc.exe' -Environment @{APPDATA='A:\Downloads\finalshell\tmpscripts\appdata'}
```

这样测试不会污染真实的 `%APPDATA%\fsc`。

## 为什么强调

被指出过两次往 `~/.dsh` 里写东西。那个目录是 DSH 的 `sessions/`、`profiles/`、`logs/` 所在地，混进项目临时文件会让后续排查和清理都变复杂。

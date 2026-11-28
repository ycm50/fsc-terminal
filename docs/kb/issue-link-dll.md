# 问题：链接时报 fsc.exe: Permission denied

## 现象

```
ld.exe: cannot open output file fsc.exe: Permission denied
```

## 根因

上一次构建出来的 `fsc.exe` 还在运行（或刚被停掉但句柄还没释放），Windows 不允许覆盖正在执行的 exe。

## 处理

构建前先停掉进程：

```powershell
Get-Process fsc -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 600
cmake --build build-static
```

同样的坑也适用于 `fsc-setup.exe`：安装器把 `fsc.exe` 作为资源嵌进去了，所以构建安装器时会先重新链接主程序。

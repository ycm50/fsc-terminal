# 问题：窗口/任务栏没有图标（exe 里其实有 .rsrc 段）

## 现象

`assets/fsc.ico` 存在，`windres` 也跑了，`objdump -h` 能看到 `.rsrc` 段 ——
但标题栏、任务栏、Alt+Tab 全是 Windows 默认的空白应用图标。

## 根因（两个，必须同时修）

### 1. `.res` 没有真正参与链接

CMake 里这样写：

```cmake
add_custom_command(OUTPUT ${FSC_RC} COMMAND ${CMAKE_RC_COMPILER} ... -o ${FSC_RC} ...)
add_executable(app WIN32 src/main.cpp ${FSC_RC})
```

`${FSC_RC}` 是**预编译产物**，CMake 只把它当依赖，不会放进链接命令行。
症状是 EXE 里那个 `.rsrc` 段只有 **0x320 字节**（空的资源目录骨架）。

修法：声明成外部对象，并标记 GENERATED：

```cmake
set_source_files_properties(${FSC_RC} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
```

### 2. windres 默认输出 res 格式，不能直接链接

```
fsc.res: file not recognized: file format not recognized
```

必须加 `-O coff`：

```cmake
COMMAND ${CMAKE_RC_COMPILER} -I assets -O coff -o ${FSC_RC} assets/app.rc
```

`objdump -f x.res` 能看出区别：res 格式会报 `file format not recognized`，
coff 格式会显示 `file format pe-x86-64`。

### 3. 窗口类也要带 hIcon

即使资源正确编进去了，窗口仍可能不显示图标 —— Windows 从**窗口类**取默认图标：

```cpp
wc.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                       GetSystemMetrics(SM_CXICON),
                                       GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
wc.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                         GetSystemMetrics(SM_CXSMICON),
                                         GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
```

再补一次 `WM_SETICON` 兜底（有些外壳在窗口创建时忽略类图标）。

## 怎么验证

```powershell
# 1. 资源段大小：正常应该是几十 KB，不是 0x320
objdump -h app.exe | Select-String 'rsrc'

# 2. 资源能否加载（RT_ICON=3 / RT_GROUP_ICON=14）
$mod = [Win32]::LoadLibraryEx($exe, 0, 2)
[Win32]::EnumResourceNames($mod, 3, $cb, 0)   # 期望 7 个（7 档尺寸）
[Win32]::EnumResourceNames($mod, 14, $cb, 0)  # 期望 1 个

# 3. 窗口有没有设上图标
SendMessage($hwnd, WM_GETICON(0x7F), ICON_BIG(1), 0)    # 非 0 才对
SendMessage($hwnd, WM_GETICON(0x7F), ICON_SMALL(0), 0)
```

## 教训

**「资源文件存在」和「资源被链接进 PE」是两件事，「资源在 PE 里」和「窗口显示它」又是两件。**
三步都要验，只做第一步会以为已经好了。

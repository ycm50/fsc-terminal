# 约定：怎么验证界面改动（截图 / 不碰鼠标 / UI 自动化替代方案）

**绝不移动用户鼠标、绝不合成输入。** 验证靠截图和几何枚举。

## 三种手段

### 1. 截图：PrintWindow

```powershell
$bmp = New-Object System.Drawing.Bitmap($w, $h)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$dc = $g.GetHdc()
[Win32]::PrintWindow($hwnd, $dc, 2)    # 2 = PW_RENDERFULLCONTENT
$g.ReleaseHdc($dc)
$bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
```

`PW_RENDERFULLCONTENT` 才能抓到 DirectComposition/双缓冲的内容，`0` 常常是黑的。

找窗口别按标题找，按**类名 + 进程 id**：

```powershell
[Win32]::EnumWindows({ param($h,$l)
  [Win32]::GetWindowThreadProcessId($h, [ref]$pid)
  if ($pid -eq $target -and [Win32]::ClassName($h) -eq 'FscMainWindow') { $script:hwnd = $h }
  return $true }, 0)
```

### 2. 几何：EnumChildWindows + GetWindowRect

判断「有没有重叠」不要靠眼睛看截图，直接算矩形交集：

```powershell
$rects = @()
[Win32]::EnumChildWindows($parent, { param($h,$l)
  $r = New-Object Win32+RECT
  [Win32]::GetWindowRect($h, [ref]$r)
  $script:rects += ,@([Win32]::ClassName($h), $r)
  return $true }, 0)
# 两两求交，宽度和高度都 > 0 就是重叠
```

### 3. 状态：SendMessage 查，不点击

```powershell
SendMessage($hwnd, WM_GETICON, ICON_BIG, 0)        # 图标设上了吗
SendMessage($edit, WM_GETTEXT, 256, $buf)          # 编辑框内容
SendMessage($check, BM_GETCHECK, 0, 0)             # 勾选框状态
```

要触发一个命令，`PostMessage($hwnd, WM_COMMAND, $id, 0)` 比模拟点击干净。

## 收尾

验证完用 `PostMessage($hwnd, WM_CLOSE, 0, 0)` 关掉，不要 `Stop-Process -Force`——
那样会跳过配置保存，下次启动看到的是旧状态。

## 为什么不用 UI 自动化

- 会移动用户的鼠标、抢焦点，干扰正在做的事
- 时序不稳定，容易误判
- 自绘界面控件的 UIA 树往往是空的，抓不到

## 相关

- 布局本身怎么组织：`convention-ui-layout`
- 临时脚本放哪：`convention-temp`
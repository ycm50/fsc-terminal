# 问题：CI 报 windres.exe is not recognized

## 现象

```
'C:\msys64\ucrt64\bin\windres.exe' is not recognized as an internal or external command
FAILED: fsc.res
```

本机构建一切正常，CI 上第一个编译动作（编图标资源）就挂了。

## 根因（两个，叠在一起）

### 1. setup-msys2 不装在 C:\msys64

它装到 runner 的临时目录：**`D:/a/_temp/msys64`**（x64）或 `C:/a/_temp/msys64`（arm64）。
workflow 里把 `prefix` 写死成 `C:/msys64/ucrt64`，于是 windres 根本不存在于那个路径。

日志里能直接看到 CMake 找到的真实路径：

```
-- Check for working CXX compiler: D:/a/_temp/msys64/ucrt64/bin/c++.exe
```

### 2. arm64 的 clang 工具链没有 windres

`mingw-w64-clang-aarch64-gcc` 不依赖 binutils，所以 `clangarm64/bin/windres.exe` 不存在。
x64 那边因为有 `mingw-w64-ucrt-x86_64-binutils` 才碰巧有。

## 修法

**不要写死前缀**，用 action 在 msys2 shell 里导出的 `$MINGW_PREFIX`：

```yaml
run: |
  prefix="$MINGW_PREFIX"
  cxx="$prefix/bin/g++.exe"
  [ -x "$cxx" ] || cxx="$prefix/bin/clang++.exe"
  cmake -S . -B build -G Ninja \
        -DCMAKE_CXX_COMPILER="$cxx" \
        -DMINGW_PREFIX="$prefix" \
        -DCMAKE_RC_COMPILER="$prefix/bin/windres.exe"
```

arm64 显式装 binutils：

```yaml
install: >-
  mingw-w64-${{ matrix.pkg }}-libssh2
  mingw-w64-${{ matrix.pkg }}-binutils
```

CMake 侧再兜一层：找不到 windres（或 `llvm-windres`）时只警告并跳过图标资源，
而不是让整个 configure 失败。

## 教训

**CI 里的工具链路径一律从环境拿，不要写死。**
本地 `A:\msys64` 装法和 GitHub runner 完全不是一回事。
另外「同一个包名在不同三架构前缀下内容不同」——clang 前缀没有 binutils。

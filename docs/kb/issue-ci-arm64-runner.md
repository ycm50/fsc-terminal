# 问题：arm64 job 报 cannot execute binary file: Exec format error

## 现象

```
clangarm64/bin/xmlcatalog.exe: cannot execute binary file: Exec format error
/clangarm64/bin/cmake: cannot execute binary file: Exec format error
##[error]Process completed with exit code 126.
```

装在 x64 runner 上，MSYS2 的 CLANGARM64 包是 aarch64 二进制，装完执行不了。

## 根因

workflow 里所有 cell 都写死 `runs-on: windows-2022`（x64）。
arm64 的包不是「跨编译工具链」，而是**原生 aarch64 程序**，必须跑在 arm64 机器上。

## 修法

arm64 cell 用 arm64 runner。GitHub 对公开仓库免费提供 `windows-11-arm`：

```yaml
jobs:
  windows:
    runs-on: ${{ matrix.runner }}    # 由 plan 给出，不要写死
```

并且让 plan 输出 runner 字段：

```
x86_64  -> runner: windows-2022
aarch64 -> runner: windows-11-arm
```

## 教训

**架构矩阵不只是「换工具链前缀」，还可能要换 runner 标签。**
凡是「装上就能跑」的原生二进制（编译器、cmake、ninja），都得跑在对应架构的机器上。

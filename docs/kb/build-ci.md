# GitHub Actions

## 触发

只有 workflow_dispatch（手动）。tag 必填，arches 选择所有/x86_64/aarch64。
concurrency 的 cancel-in-progress 必须是 false：手动发布不能被「再点一次 Run」掐断。

## plan job

唯一真相来源是 CMakeLists.txt：

```cmake
set(FSC_ARCHES x86_64 aarch64)
```

- 用 tr -d '\r' 去掉 Windows checkout 留下的 CR，否则带锚点的 sed 匹配不上
- 架构到 MSYS2 子系统的映射用 entry() 函数写一次，生成完整 matrix
- **不要用 matrix.include 去补字段**：include 的合并规则依赖是否与已有取值冲突，
  很容易写出多出或缺失的组合
- 源码指纹用 git ls-tree + sha256sum，**不用 github.sha**（改 README 不该冷启动整个矩阵）

## windows job

- msys2/setup-msys2@v2，msystem 按架构选 UCRT64 或 CLANGARM64
- 装 gcc、cmake、ninja、openssl、zlib、libssh2、sccache
- **用 sccache 不用 ccache**：MSYS2 的 ccache 不认 CMake 传的 Windows 风格编译器路径
- SCCACHE_DIR 必须是 Windows 路径（C:/sccache），MSYS 的 /c/ 形式它不认
- **不要传 -j**：Ninja 默认核心数+2 已经吃满

## release job

- needs 全部构建 job，只有全部成功才跑
- 用一条 gh release create 同时建 tag 和 release（--target $GITHUB_SHA）
- 「无则建，有则覆盖」：已有 release 就 delete --cleanup-tag，
  只有孤儿 tag 就删 tag，再重建。比「逐资产覆盖 + 强推 tag」更不容易留下半成品状态

## 产物范围

**release 只放安装包**，不放裸 `fsc.exe`。安装包里已经嵌了主程序，
同时发裸二进制只会让人跑一个未安装的副本（数据目录、快捷方式都不对）。

## release 用的 shell 写法

- 多行命令不要靠续行符（行尾 `\` 看不见，少写一个就把下一行参数当命令执行，exit 126）
- 参数超过三个就收进数组：`assets=(...); gh release create "$TAG" "${assets[@]}"`
- 每个 `run` 块开头 `set -euo pipefail`
- glob 展开前 `shopt -s nullglob`，展开后校验非空
- 矩阵产物文件名必须带维度后缀，否则 `merge-multiple: true` 会互相覆盖

## 禁止

## runner 标签

| 架构 | runs-on | 说明 |
| --- | --- | --- |
| x86_64 | windows-2022 | x64 host，UCRT64 的包同为 x64 |
| aarch64 | windows-11-arm | **必须换 runner**：CLANGARM64 的包是原生 aarch64 程序 |

runner 由 plan job 输出到 matrix 的 `runner` 字段，job 里写 `runs-on: ${{ matrix.runner }}`。
写死 `windows-2022` 会让 arm64 job 全部挂在 Exec format error。

## MSYS2 前缀不要写死

`msys2/setup-msys2` 把 MSYS2 装在 runner 临时目录（`D:/a/_temp/msys64`），
**不是** `C:\msys64`。前缀一律取 action 导出的环境变量：

```yaml
run: |
  prefix="$MINGW_PREFIX"
  cmake -DCMAKE_RC_COMPILER="$prefix/bin/windres.exe" ...
```

arm64 的 clang 前缀没有 binutils（也就没有 windres），要显式装：

```yaml
install: >-
  mingw-w64-${{ matrix.pkg }}-libssh2
  mingw-w64-${{ matrix.pkg }}-binutils
```

## 常见坑

- `.gitignore` 的 `build-*/` 会连带忽略 `build-tools/`（源码目录），CI 上文件不存在
- 写死 `C:/msys64`：runner 上工具链在 `D:/a/_temp/msys64`，windres 报 not recognized
- arm64 的 clang 前缀不带 binutils，windres 需单独安装
- 忽略规则加完要 `git clone . tmp` 验证一遍，别只在本地看 `git status`

## 禁止

workflow 里不放测试/验证步骤。

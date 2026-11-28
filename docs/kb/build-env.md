# 构建环境

## 工具链

| 项 | 值 |
| --- | --- |
| 编译器 | MSYS2 UCRT64 g++ 16.2 |
| 构建 | CMake 3.20+ 与 Ninja |
| 依赖 | libssh2、OpenSSL、zlib（全部静态链接） |

CMake 只支持 MinGW 工具链；MSVC 会拒绝（代码里用了 GCC 风格的初始化与 static_assert 布局）。

## 命令

```powershell
$env:PATH = 'A:\msys64\ucrt64\bin;' + $env:PATH
cmake -S . -B build-static -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-static
```

## 静态链接

CMakeLists 里显式指定 libssh2.a / libssl.a / libcrypto.a / libz.a / libbcrypt.a，
链接选项加 -static -static-libgcc -static-libstdc++。

结果：fsc.exe 10.6 MB，只依赖系统 DLL（kernel32、user32、gdi32、ws2_32、ole32、shell32、
comctl32、comdlg32、crypt32、dbghelp 与 UCRT），无第三方 DLL。

验证方式：把 PATH 清成只剩 System32 再跑。

## 产物

| 文件 | 大小 | 说明 |
| --- | --- | --- |
| build-static/fsc.exe | 10.6 MB | 主程序 |
| build-static/fsc-setup.exe | 19.8 MB | 单文件安装器（内嵌上面的 exe） |

## MINGW_PREFIX

OpenSSL 用 find_package 找，需要知道 MSYS2 根目录。本地可以显式传 -DMINGW_PREFIX，
CI 里用环境变量（CMakeLists 里有 ENV{MINGW_PREFIX} 回退）。

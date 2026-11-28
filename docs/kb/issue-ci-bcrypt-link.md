# 问题：测试链接失败 undefined reference to BCryptGenRandom

## 现象

```
libcrypto.a(libdefault-lib-rand_win.obj):(.text+0x35):
  undefined reference to `BCryptGenRandom'
FAILED: test_config.exe / test_import.exe / test_ssh.exe
```

主程序 `fsc.exe` 链接正常，测试和安装器 `fsc-setup.exe` 挂在链接阶段。

## 根因

OpenSSL 3+ 在 Windows 上改用 `BCryptGenRandom` 生成随机数，不再用 `CryptGenRandom`。
主程序 CMake 里显式找了并链了 bcrypt：

```cmake
find_library(BCRYPT_LIB NAMES libbcrypt.a bcrypt HINTS ${MINGW_PREFIX}/lib)
if(BCRYPT_LIB)
  target_link_libraries(fsc PRIVATE ${BCRYPT_LIB})
endif()
```

但 `fsc_test()` 和 `fsc-setup` 的 `target_link_libraries` 都只写了 `ws2_32 crypt32`，漏了 bcrypt。

## 第二个隐患：find_library 的 if 分支

主程序原来写的是：

```cmake
find_library(BCRYPT_LIB NAMES libbcrypt.a bcrypt HINTS ${MINGW_PREFIX}/lib)
if(BCRYPT_LIB)
  target_link_libraries(fsc PRIVATE ${BCRYPT_LIB})
endif()
```

`bcrypt` 是 Windows 系统导入库，MinGW 下一定有，用 `find_library` 去探测只会带来
「探测失败就静默跳过」的风险（`MINGW_PREFIX` 没设对时正是这样）。

## 修法

**全部目标统一无条件链接**，不要探测：

```cmake
# 主程序
target_link_libraries(fsc PRIVATE bcrypt)

# 测试
target_link_libraries(${name} PRIVATE ${LIBSSH2_LIBRARY} ${SSL_STATIC} ${CRYPTO_STATIC}
                                        ${ZLIB_STATIC} ws2_32 crypt32 bcrypt)

# 安装器
target_link_libraries(fsc-setup PRIVATE ... ws2_32 ... dbghelp bcrypt)
```

## 教训

**主程序链了什么系统库，测试和安装器链接同一批源文件时也要链同样的库。**
凡是「链接 libcrypto.a 的可执行目标」都要带 bcrypt —— 项目里一共三个（主程序、9 个测试、安装器）。
这类问题本地可能因为缓存或不同 OpenSSL 版本而看不出来，CI 换机器就暴露。

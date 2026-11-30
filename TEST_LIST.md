# 测试列表

全部测试都是控制台程序，用 ctest 驱动。新增/修改功能时只跑相关测试，参照本表。

| 序号 | 用例 | 覆盖内容 | 是否需要网络 |
| --- | --- | --- | --- |
| 1 | test_crypto | DES 已知向量、MD5、base64、java.util.Random 与 OpenJDK 对照、FinalShell 口令加解密往返与真实 blob | 否 |
| 2 | test_json | JSON 解析/序列化、Unicode 转义、非法输入拒绝、dump 稳定 | 否 |
| 3 | test_vt | VT100/xterm 解析：光标、擦除、SGR 颜色、滚动区、备用屏、宽字符、bracketed paste | 否 |
| 4 | test_config | 配置读写、DPAPI+AES-GCM 口令封存、目录创建、服务端/代理往返 | 否 |
| 5 | test_monitor | /proc/stat、meminfo、net/dev、df（GNU 与 busybox）、uptime、loadavg、os-release、速率计算 | 否 |
| 6 | test_import | FinalShell 导入：口令/私钥两种认证、代理映射、私钥落盘、重复导入不产生重复项 | 否 |
| 7 | test_ssh | 真实 SSH + SFTP 冒烟（未设置 FSC_TEST_HOST 时跳过），支持口令/公钥/代理 | 是 |
| 8 | test_stress | 终端模型压力：20 万行彩色输出 + 100 次滚屏 + 50 次 resize，滚动历史有上限、内存增长有界 | 否 |
| 9 | test_path | 文件面板手输路径：引号剥离（成对/落单/单引号）、分隔符归一化（本地反斜杠、UNC、裸盘符、远端根）、`~` 展开 | 否 |

## 运行

```powershell
$env:PATH = 'A:\msys64\ucrt64\bin;' + $env:PATH
cmake -S . -B build-cmake -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-cmake
cd build-cmake; ctest --output-on-failure
```

真实连接冒烟（可选）：

```powershell
$env:FSC_TEST_HOST='1.2.3.4'; $env:FSC_TEST_PORT='22'; $env:FSC_TEST_USER='root'
$env:FSC_TEST_PASS='...'            # 口令认证
# 或
$env:FSC_TEST_KEY='C:\path\id'; $env:FSC_TEST_KEYPASS='...'   # 公钥认证
$env:FSC_TEST_PROXY='socks5://127.0.0.1:10808'                # 可选代理
.\build-cmake\test_ssh.exe
```
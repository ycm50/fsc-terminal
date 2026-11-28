# 约定：数据目录与便携性

## 规则

运行时数据一律通过 `core/paths.h` 取，**不要在别处 `getenv("APPDATA")`**：

```cpp
#include "core/paths.h"
const std::string dir = fsc::paths::data_dir();
```

## 解析顺序

1. `paths::set_data_dir()` 设过的覆盖值（测试与 `--data-dir` 用）
2. `<fsc.exe 所在目录>\data` —— 便携模式，默认走这条
3. `%APPDATA%\fsc` —— 只在程序目录不可写时回落（探针文件写不进去）

## 目录内容

```
data\
  servers.json      连接、代理、快捷命令
  settings.json     界面设置
  known_hosts.json  主机密钥
  vault.key         DPAPI 封存的 AES-256-GCM 主密钥
  keys\             导入的私钥
  fsc.log           日志，4 MB 轮转
```

## 为什么改成便携

原来是 `%APPDATA%\fsc`，和程序分处两地，迁移/备份要记得两个地方。
改成 exe 旁边的 `data` 后，整个文件夹拷走就是完整迁移；安装器也会预先建好这个目录。

## 测试怎么办

测试不能改环境变量（同一进程里其它路径解析会跟着变），用 `paths::set_data_dir()`：

```cpp
const std::string root = temp_root();
fsc::paths::set_data_dir(root);
```

这个调用要在第一次 `data_dir()` 之前完成，因为它带缓存。

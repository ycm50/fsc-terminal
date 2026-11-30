# 约定：测试纪律

## 只跑相关测试

改了什么就跑什么，除非明确要求全局测试：

```powershell
cd build-static; ctest -R 'test_monitor|test_config' --output-on-failure
```

## TEST_LIST.md 是权威清单

项目根目录的 `TEST_LIST.md` 记录所有用例及其覆盖范围，它本身要入库。
全局测试时按这个清单跑；新增用例要同时更新它。

## 新增测试

1. 在 `tests/` 放一个 `test_xxx.cpp`，`main` 返回非 0 表示失败
2. 在 `CMakeLists.txt` 里 `fsc_test(test_xxx <依赖的源文件>)`
3. 更新 `TEST_LIST.md`

## 每个测试的定位

| 用例 | 覆盖 |
| --- | --- |
| test_crypto | DES/MD5/base64/java.util.Random 克隆/FinalShell 口令往返 |
| test_json | JSON 解析与序列化、非法输入拒绝 |
| test_vt | VT100/xterm 解析：光标、擦除、SGR、滚动区、备用屏、宽字符 |
| test_config | 配置读写、DPAPI+AES-GCM、往返 |
| test_monitor | /proc 解析、df（GNU 与 busybox）、速率计算 |
| test_import | FinalShell 导入全流程 |
| test_ssh | 真实 SSH/SFTP 冒烟（无环境变量时 skip 77） |
| test_ssh_command | ssh 命令行解析 |
| test_stress | 终端模型压力：20 万行输出、内存有界 |
| test_path | 文件面板手输路径：引号、分隔符归一化、`~` 展开 |
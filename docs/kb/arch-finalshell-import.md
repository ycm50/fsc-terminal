# FinalShell 配置解密（逆向）

实现在 `src/crypto/fs_crypto.cpp`。这是整个项目唯一需要**自己实现 DES 和 Java 随机数**的地方。

## 密文布局

```
base64( head[8] || DES-ECB( PKCS5(plaintext) ) )
```

- `head[0..8]` 是 8 字节**明文**头部：既存密钥推导参数，也存随机跳过数
- 之后是单 DES（不是 3DES）ECB 密文，PKCS5 填充
- `looks_encoded()` 的判定：长度 ≥ 22、base64 可解、解码后 ≥ 16 字节且是 8 的倍数

## 密钥推导 `derive_key(head, key)`

```cpp
constexpr int64_t kDividend = 3680984568597093857LL;

divisor = JavaRandom(head[5]).next_int(127);   // head 按 byte → signed
seed    = kDividend / divisor;                 // divisor 为 0 时按 1

outer = JavaRandom(seed);
skip head[0] 次 outer.next_long();
inner_seed = outer.next_long();
inner = JavaRandom(inner_seed);

payload[64] = be64 依次写入这 8 个值：
  head[4], inner.next_long(), head[7], head[3],
  inner.next_long(), head[1], outer.next_long(), head[2]

key[8] = md5(payload)[0..7]
```

四个容易错的点：

1. **`head[5]` 当 1 字节整数**，而且按 `signed_byte()` 转换（≥128 变负数），不是当无符号
2. `head[0]` 是**跳过次数**，不是直接当 seed
3. 8 个 64 位值**交错**了 head 字节与两个 Random 的输出，顺序是固定的 4/7/3/1/2 交错
4. `be64` 是**大端**写 8 字节；MD5 取**前 8 字节**，不是取低 64 位

`java.util.Random` 完整克隆在 `src/crypto/jrandom.cpp`（48 位线性同余）。
用 C 的 `rand()` 或 `std::mt19937` 复刻不了——序列完全不同。

## 加密（反向，用于写回 FinalShell 格式）

`encode_password()`：随机生成 8 字节 head → 同一个 `derive_key()` → 
DES-ECB 加密 PKCS5 填充后的明文 → 拼回 head → base64。

注意 `head` 是**随机的**，所以同一口令每次加密结果都不同——这正常，不要据此判定不一致。

## 导入流程

```
%APPDATA%\finalshell\config.json
  → 解析 JSON
     → 每条 connection 的 password / private_key_passphrase 用 decode_password()
        → 转成本项目 Server 模型
           → SecretStore::seal() 重新加密（AES-256-GCM，见 arch-security）
              → 写入 <data>/servers.json
```

入口：`core/config.cpp` 的 `import_finalshell()`，UI 上是「文件 → 导入 FinalShell 配置」。

## 排查表

| 现象 | 检查 |
| --- | --- |
| 解出乱码 | `head[5]` 取错位；或没做 signed 转换 |
| 用 3DES 解不开 | 是单 DES |
| 用 `rand()`/`mt19937` 复刻 | 序列不同，必须用 `jrandom.cpp` |
| MD5 取错字节 | 取前 8 字节，payload 是大端拼接 |
| 同一口令密文不同 | 正常，head 是随机的 |

## 验证

拿 7 个真实配置全量跑通，每条都能解出可读的 host/port/user/口令。
`tests/test_crypto.cpp` 固化了若干样本作为回归——改这里的逻辑必须让它们继续过。

## 相关

- 迁移后存哪：`convention-data-dir`
- 本项目口令怎么加密：`arch-security`
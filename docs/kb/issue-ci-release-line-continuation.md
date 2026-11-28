# 问题：release 步骤报 dist/SHA256SUMS: Permission denied（exit 126）

## 现象

```
release v1.0.0 exists -> delete it and its tag, then recreate
/home/runner/work/_temp/xxx.sh: line 19: dist/SHA256SUMS: Permission denied
Error: Process completed with exit code 126
```

但 release 本身已经建出来了，还带了两个安装包 —— 说明 `gh release create` 成功了，
错误发生在那之后的**下一行**。

## 根因

`gh release create` 的续行链里，**最后一行少了行尾反斜杠**：

```bash
gh release create "$TAG" \
  --title "..." \
  --target "$GITHUB_SHA" \
  --generate-notes \
  dist/fsc-setup-windows-*.exe
  dist/SHA256SUMS          # ← 少了行尾 \，这里变成了独立命令
```

于是 shell 把 `dist/SHA256SUMS` 当命令执行 → 没有执行权限 → 126。
而且因为它被当成**命令名**，shell 去 PATH 里找，报的是 Permission denied 而不是 not found。

## 为什么容易漏

多行命令的续行符在编辑器里几乎看不见（行尾一个 `\`）。
增删参数时很容易只改中间几行，把最后一个参数变成孤立的命令。

## 修法

1. 补上续行符
2. 更稳的做法：**把参数收集到一个数组，再一次性传**，彻底避免续行：

```bash
args=(--title "$TAG" --target "$GITHUB_SHA" --generate-notes)
args+=(release/*.exe release/SHA256SUMS-*)
gh release create "$TAG" "${args[@]}"
```

3. 发布前先收集并校验文件存在，把错误暴露在参数展开之前：

```bash
shopt -s nullglob
for f in dist/fsc-setup-*.exe dist/SHA256SUMS-*; do cp "$f" release/; done
if [ -z "$(ls -A release)" ]; then echo '::error::no assets'; exit 1; fi
```

## 连带发现的第二个问题

两个架构都写 `> SHA256SUMS`，`download-artifact` 用 `merge-multiple: true` 摊平后
会互相覆盖，最后只剩一个。改成带架构后缀：`SHA256SUMS-<suffix>`。

## 速查

| 症状 | 原因 |
| --- | --- |
| `line N: xxx: Permission denied`（126） | 多行命令漏续行符 |
| 产物只剩一个校验和 | `merge-multiple` 摊平同名文件 |
| 报错但产物已生成 | 错误在主命令之后的孤立语句 |

## 教训

**多行 shell 命令的行尾反斜杠是隐形依赖。** 参数超过三个就改用数组。
另外「报错但产物已经生成」通常意味着错误在后续语句，不要以为主命令失败了。

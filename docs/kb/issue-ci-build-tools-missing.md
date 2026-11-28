# 问题：CI 报 build-tools/installer.rc.in missing

## 现象

```
ninja: error: 'D:/a/fsc-terminal/fsc-terminal/build-tools/installer.rc.in',
  needed by 'installer_generated.rc', missing and no known rule to make it
```

本机构建完全正常，推到 GitHub 后两个 Windows job 都挂在 Configure and build。

## 根因

`.gitignore` 里写了 `build-*/`，本意是忽略构建输出目录。但 `*` 也匹配 `tools`，
于是**源码目录 `build-tools/` 被一起忽略了**，从没进过仓库。

```gitignore
build-*/        # ← 同时命中 build-static/、build-cmake/、build-tools/
```

## 修法

构建输出目录显式列出，不要用通配符：

```gitignore
/build/
/build-static/
/build-cmake/
/build-ci/
/build-verify/
```

验证：`git ls-files build-tools` 应该能看到两个文件；
或者 clone 一份到临时目录，确认 `build-tools/` 和 `assets/` 都在。

## 教训

**`.gitignore` 里的通配符要检查边界**。忽略规则只在本地生效时感觉不到问题，
一推到 CI 就变成「文件不存在」。加完忽略规则后跑一次 `git clone . tmp && ls tmp` 验证。

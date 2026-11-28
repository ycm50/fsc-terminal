# 问题：arm64 上 clang 报 getenv / Rip 不存在

## 现象

```
src/core/ssh.cpp:305:31: error: no member named 'getenv' in namespace 'std'
src/core/log.cpp:59:33: error: no member named 'Rip' in '_CONTEXT'
src/core/log.cpp:61:36: error: no member named 'Rbp' in '_CONTEXT'
src/core/log.cpp:63:36: error: no member named 'Rsp' in '_CONTEXT'
```

x64 (gcc) 编译通过，arm64 (clang) 挂掉。

## 根因

### 1. 缺少显式头文件，靠 gcc 的间接包含蒙混过关

`std::getenv` 需要 `<cstdlib>`。gcc 的某条包含链碰巧把 cstdlib 带进来了，
clang + libc++ 的包含链不同，直接报错。

修法：补 `#include <cstdlib>`。**不要依赖间接包含**——它在别的编译器/标准库下会失效。

### 2. CONTEXT 的寄存器字段名因架构而异

| 架构 | PC | 帧指针 | 栈指针 | 机器类型 |
| --- | --- | --- | --- | --- |
| x64 | `Rip` | `Rbp` | `Rsp` | `IMAGE_FILE_MACHINE_AMD64` |
| ARM64 | `Pc` | `Fp` | `Sp` | `IMAGE_FILE_MACHINE_ARM64` |
| x86 | `Eip` | `Ebp` | `Esp` | `IMAGE_FILE_MACHINE_I386` |

而且 `StackWalk64` 的机器类型参数也必须跟着换，否则运行期直接返回失败、栈回溯是空的。

```cpp
#if defined(_M_ARM64) || defined(__aarch64__)
  const DWORD machine = IMAGE_FILE_MACHINE_ARM64;
  frame.AddrPC.Offset = context.Pc;
  frame.AddrFrame.Offset = context.Fp;
  frame.AddrStack.Offset = context.Sp;
#elif defined(_M_IX86) || defined(__i386__)
  const DWORD machine = IMAGE_FILE_MACHINE_I386;
  ...
#else
  const DWORD machine = IMAGE_FILE_MACHINE_AMD64;
  frame.AddrPC.Offset = context.Rip;
  ...
#endif
```

## 教训

**多架构构建会把「靠间接包含」和「写死架构常量」这两类问题全部暴露出来。**
只在 x64 上验证过的代码，加一个 arm64 矩阵就能找出来。

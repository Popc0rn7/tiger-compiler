# Frame、Level、Formal 可视化说明

本文档通过可视化图表展示 Frame、Level、Formal 等数据结构的关系和使用场景。

## 1. 简单函数的 Frame 结构

```
函数: function add(a: int, b: int): int = a + b

┌─────────────────────────────────────────┐
│         Frame (add_frame)               │
├─────────────────────────────────────────┤
│ name_: "add"                            │
│ outgo_size_: 8                          │
│ offset_: 0                              │
│ formals_: [                             │
│   Access(a) -> RDI 寄存器              │
│   Access(b) -> RSI 寄存器              │
│ ]                                       │
└─────────────────────────────────────────┘

Level: Level(add_frame, parent_main)
```

## 2. 带局部变量的 Frame 结构

```
函数: function foo(): int = 
  let var x := 1; var y := 2 in x + y end

栈帧布局 (从高地址到低地址):

高地址
  ┌─────────────────────┐
  │   返回地址           │  [RBP + 8]
  ├─────────────────────┤
  │   保存的 RBP         │  [RBP]
  ├─────────────────────┤
  │   y = 2             │  [RBP - 8]   <- offset = -8
  ├─────────────────────┤
  │   x = 1             │  [RBP - 16]  <- offset = -16
  ├─────────────────────┤
  │   传出参数区域       │  [RBP - 24]  <- outgo_size = 8
  └─────────────────────┘
低地址 (RSP)

Frame:
  - offset_: -24  (下一个局部变量的偏移)
  - formals_: []  (无参数)
```

## 3. 嵌套函数的 Level 链

```
代码:
function outer(x: int): int = 
  let
    var y := 10
    function inner(z: int): int = 
      x + y + z
  in
    inner(5)
  end

Level 链结构:

┌─────────────────────────────────────┐
│  Level(inner)                      │
│  ├─ frame_: inner_frame            │
│  │   ├─ name_: "inner"             │
│  │   ├─ formals_: [z]              │
│  │   └─ offset_: -8 (局部变量)     │
│  └─ parent_: ────────────────────┐ │
└─────────────────────────────────────┘ │
                                       │
                                       ▼
                          ┌─────────────────────────────┐
                          │  Level(outer)               │
                          │  ├─ frame_: outer_frame    │
                          │  │   ├─ name_: "outer"     │
                          │  │   ├─ formals_: [x]     │
                          │  │   └─ offset_: -16 (y)   │
                          │  └─ parent_: ────────────┐ │
                          └──────────────────────────┘ │
                                                        │
                                                        ▼
                                       ┌─────────────────────────────┐
                                       │  Level(main)                 │
                                       │  ├─ frame_: main_frame       │
                                       │  └─ parent_: nullptr         │
                                       └─────────────────────────────┘

变量访问路径:
  inner 中访问 x:
    Access(level=outer_level, access=x_in_outer_frame)
    → 沿着 Level 链向上查找
    → 在 outer_frame 中找到 x

  inner 中访问 y:
    Access(level=outer_level, access=y_in_outer_frame)
    → 在 outer_frame 的 offset=-16 处找到 y
```

## 4. 参数传递 (x64 调用约定)

```
函数: function foo(a, b, c, d, e, f, g, h: int): int = ...

参数传递方式:

寄存器传递 (前 6 个参数):
┌──────┬──────┬─────────────────┐
│ 参数 │ 位置 │   寄存器        │
├──────┼──────┼─────────────────┤
│  a   │  0   │   RDI           │
│  b   │  1   │   RSI           │
│  c   │  2   │   RDX           │
│  d   │  3   │   RCX           │
│  e   │  4   │   R8            │
│  f   │  5   │   R9            │
└──────┴──────┴─────────────────┘

栈传递 (剩余参数):
┌──────┬──────┬─────────────────┐
│ 参数 │ 位置 │   栈位置        │
├──────┼──────┼─────────────────┤
│  g   │  6   │   [RSP + 8]     │  <- 第一个栈参数
│  h   │  7   │   [RSP + 16]    │  <- 第二个栈参数
└──────┴──────┴─────────────────┘

Frame::formals_ 列表:
  [Access(a→RDI), Access(b→RSI), Access(c→RDX), 
   Access(d→RCX), Access(e→R8), Access(f→R9),
   Access(g→栈), Access(h→栈)]
```

## 5. Access 数据结构层次

```
变量访问的层次结构:

┌─────────────────────────────────────────┐
│      tr::Access (翻译层)                │
│  ┌──────────────────────────────────┐  │
│  │ level_: tr::Level*               │  │  ──┐
│  │   └─> Level(outer)                │  │    │
│  │                                   │  │    │
│  │ access_: frame::Access*           │  │    │  ──┐
│  │   └─> InFrameAccess               │  │    │    │
│  └──────────────────────────────────┘  │    │    │
└─────────────────────────────────────────┘    │    │
                                              │    │
                                              │    │
┌─────────────────────────────────────────┐  │    │
│      frame::Access (框架层)             │  │    │
│  ┌──────────────────────────────────┐  │  │    │
│  │ ToLLVMVal(): llvm::Value*       │  │  │    │
│  └──────────────────────────────────┘  │  │    │
└─────────────────────────────────────────┘  │    │
                                              │    │
┌─────────────────────────────────────────┐  │    │
│      InFrameAccess (x64 实现)          │◄─┘    │
│  ┌──────────────────────────────────┐  │       │
│  │ offset: -16                      │  │       │
│  │ parent_frame: outer_frame        │  │       │
│  │                                  │  │       │
│  │ ToLLVMVal() 生成:                │  │       │
│  │   [RBP - 16]                     │  │       │
│  └──────────────────────────────────┘  │       │
└─────────────────────────────────────────┘       │
                                                 │
使用流程:                                         │
  1. 查找变量 → tr::Access                        │
  2. 检查 level_ → 确定在哪个函数中              │
  3. 使用 access_ → 获取 LLVM 值                 │
  4. InFrameAccess::ToLLVMVal() → 生成地址       │
```

## 6. 闭包实现机制

```
代码:
function make_counter(start: int) = 
  let
    var count := start
    function next(): int = 
      (count := count + 1; count)
  in
    next
  end

闭包的数据结构:

┌─────────────────────────────────────────────┐
│  返回的函数对象 (闭包)                      │
├─────────────────────────────────────────────┤
│  function pointer: next                     │
│  ┌───────────────────────────────────────┐  │
│  │ Level(next)                           │  │
│  │ ├─ frame_: next_frame                │  │
│  │ └─ parent_: ───────────────────────┐ │  │
│  └─────────────────────────────────────┘ │  │
│                                            │  │
│  捕获的环境:                                │  │
│  ┌───────────────────────────────────────┐ │  │
│  │ Level(make_counter)                   │ │  │
│  │ ├─ frame_: make_counter_frame        │ │  │
│  │ │   ├─ formals_: [start]            │ │  │
│  │ │   └─ locals_: [count]             │ │  │
│  │ │       └─ Access(count)             │ │  │
│  │ │           ├─ level: make_counter   │ │  │
│  │ │           └─ access: offset=-8    │ │  │
│  │ └─ parent_: Level(main)              │ │  │
│  └───────────────────────────────────────┘ │  │
└─────────────────────────────────────────────┘

调用闭包时:
  1. 调用 next()
  2. next 访问 count
  3. 通过 Level 链找到 make_counter_level
  4. 在 make_counter_frame 的 offset=-8 处访问 count
```

## 7. 递归函数的 Frame 复用

```
函数: function factorial(n: int): int = 
  if n = 0 then 1 else n * factorial(n - 1)

调用栈 (递归调用时):

┌─────────────────────────┐
│ factorial(3)            │  <- 当前 Frame
│ ├─ n = 3                │
│ └─ 调用 factorial(2)    │
│                         │
├─────────────────────────┤
│ factorial(2)            │  <- 新的 Frame
│ ├─ n = 2                │
│ └─ 调用 factorial(1)    │
│                         │
├─────────────────────────┤
│ factorial(1)            │  <- 新的 Frame
│ ├─ n = 1                │
│ └─ 调用 factorial(0)    │
│                         │
├─────────────────────────┤
│ factorial(0)            │  <- 新的 Frame
│ └─ 返回 1               │
└─────────────────────────┘

每个调用都有独立的 Frame，但共享相同的 Level
```

## 8. 完整示例：复杂嵌套

```
代码:
function level1(x: int): int = 
  let
    var y := 1
    function level2(z: int): int = 
      let
        var w := 2
        function level3(u: int): int = 
          x + y + z + w + u
      in
        level3(3)
      end
  in
    level2(2)
  end

内存布局和访问:

┌─────────────────────────────────────────┐
│  level1_frame (RBP_level1)               │
│  ├─ x: [RBP_level1 - 8]                 │
│  └─ y: [RBP_level1 - 16]                │
└─────────────────────────────────────────┘
         ▲
         │ parent_
         │
┌─────────────────────────────────────────┐
│  level2_frame (RBP_level2)              │
│  ├─ z: [RBP_level2 - 8]                 │
│  └─ w: [RBP_level2 - 16]                │
└─────────────────────────────────────────┘
         ▲
         │ parent_
         │
┌─────────────────────────────────────────┐
│  level3_frame (RBP_level3)              │
│  └─ u: [RBP_level3 - 8]                 │
└─────────────────────────────────────────┘

level3 中访问变量:
  x: Access(level=level1_level, access=x_in_level1_frame)
     → 通过 Level 链访问 level1_frame[RBP_level1 - 8]
  
  y: Access(level=level1_level, access=y_in_level1_frame)
     → 通过 Level 链访问 level1_frame[RBP_level1 - 16]
  
  z: Access(level=level2_level, access=z_in_level2_frame)
     → 通过 Level 链访问 level2_frame[RBP_level2 - 8]
  
  w: Access(level=level2_level, access=w_in_level2_frame)
     → 通过 Level 链访问 level2_frame[RBP_level2 - 16]
  
  u: Access(level=level3_level, access=u_in_level3_frame)
     → 直接访问 level3_frame[RBP_level3 - 8]
```

## 9. 关键操作流程

### 创建函数 Frame

```
1. 函数定义
   ↓
2. 创建 Frame
   ├─ 设置 name_
   ├─ 初始化 offset_ = 0
   ├─ 初始化 outgo_size_ = 8
   └─ 创建 formals_ 列表
       ↓
3. 为每个参数创建 Access
   ├─ 前 6 个: InRegAccess (寄存器)
   └─ 其余: InFrameAccess (栈)
       ↓
4. 创建 Level
   ├─ frame_ = 新创建的 Frame
   └─ parent_ = 当前 Level
```

### 访问变量

```
1. 查找变量 (在 venv 中)
   ↓
2. 获取 VarEntry
   ├─ access_: tr::Access*
   └─ ty_: type::Ty*
       ↓
3. 从 tr::Access 获取信息
   ├─ level_: 变量所在的 Level
   └─ access_: frame::Access*
       ↓
4. 生成 LLVM 代码
   └─ access_->ToLLVMVal(frame_ptr)
       → 返回 llvm::Value* (变量地址)
```

### 分配局部变量

```
1. 遇到变量声明
   ↓
2. 调用 Frame::AllocLocal(escape)
   ├─ 创建 InFrameAccess(offset_, this)
   ├─ offset_ += WordSize() (通常是 8)
   └─ 返回 Access
       ↓
3. 创建 tr::Access
   ├─ level_ = 当前 Level
   └─ access_ = AllocLocal 返回的 Access
       ↓
4. 添加到 venv
   └─ VarEntry(access, ty)
```

## 10. 总结对比表

| 概念 | 作用 | 生命周期 | 关键字段 |
|------|------|----------|----------|
| **Frame** | 管理函数栈帧 | 函数调用期间 | `name_`, `formals_`, `offset_` |
| **Level** | 实现静态作用域 | 函数定义期间 | `frame_`, `parent_` |
| **Formal** | 表示函数参数 | Frame 生命周期内 | `Access` 对象列表 |
| **Access** | 封装变量位置 | 变量生命周期内 | `level_`, `access_` |
| **InFrameAccess** | 栈帧内变量访问 | Access 生命周期内 | `offset`, `parent_frame` |




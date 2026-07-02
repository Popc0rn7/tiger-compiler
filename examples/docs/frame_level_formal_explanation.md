# Frame、Level、Formal 数据结构详解

本文档详细解释 Tiger 编译器中 Frame、Level、Formal、Access 等关键数据结构的意义和作用。

## 目录

1. [Frame（活动记录/栈帧）](#frame活动记录栈帧)
2. [Level（函数层级）](#level函数层级)
3. [Formal（形式参数）](#formal形式参数)
4. [Access（变量访问）](#access变量访问)
5. [数据结构关系图](#数据结构关系图)
6. [实际应用示例](#实际应用示例)

---

## Frame（活动记录/栈帧）

### 定义

`Frame` 表示一个函数的**活动记录（Activation Record）**或**栈帧（Stack Frame）**。它是函数调用时在栈上分配的内存区域，用于存储：
- 函数参数（formals）
- 局部变量（locals）
- 返回地址
- 保存的寄存器
- 其他运行时信息

### 数据结构

```cpp
class Frame {
public:
  int outgo_size_;           // 传出参数区域大小
  int offset_;               // 当前局部变量偏移量
  temp::Label *name_;       // 函数标签/名称
  std::list<frame::Access *> *formals_;  // 形式参数列表
};
```

### 关键字段说明

- **`outgo_size_`**: 传出参数区域的大小（用于函数调用时传递参数）
- **`offset_`**: 当前局部变量在栈帧中的偏移量（从栈底向上增长）
- **`name_`**: 函数的标签/名称（如 `tigermain`, `foo`）
- **`formals_`**: 形式参数列表，每个参数对应一个 `Access` 对象

### 主要方法

- **`AllocLocal(bool escape)`**: 为局部变量分配空间
  - `escape = true`: 变量可能逃逸（被嵌套函数访问），必须分配在栈帧中
  - `escape = false`: 变量不逃逸，理论上可以优化（但当前实现都分配在栈帧中）

### 栈帧布局示例（x64）

```
高地址
+------------------+
|   返回地址        |  <- 调用者保存
+------------------+
|   保存的 RBP      |  <- 调用者保存
+------------------+
|   局部变量 n      |  <- offset = -8
+------------------+
|   局部变量 m      |  <- offset = -16
+------------------+
|   传出参数区域    |  <- outgo_size_
+------------------+
低地址 (RSP)
```

---

## Level（函数层级）

### 定义

`Level` 表示函数的**嵌套层级**，用于实现**静态作用域（Static Scoping）**和**闭包（Closure）**。

### 数据结构

```cpp
class Level {
public:
  Level(frame::Frame *frame, Level *parent) 
    : frame_(frame), parent_(parent) {}
  
private:
  frame::Frame *frame_;  // 当前函数的栈帧
  Level *parent_;         // 父级函数（外层函数）的 Level
};
```

### 关键概念

- **`frame_`**: 当前函数对应的 `Frame` 对象
- **`parent_`**: 指向外层函数的 `Level`，形成链表结构

### Level 链表示例

考虑以下嵌套函数：

```tiger
function outer() = 
  let
    var x := 10
    function inner() = 
      let
        var y := 20
      in
        x + y  (* inner 访问 outer 的变量 x *)
      end
  in
    inner()
  end
```

对应的 Level 链：

```
Level(inner) -> frame: inner_frame
              -> parent: Level(outer) -> frame: outer_frame
                                          -> parent: nullptr (main)
```

### 作用

1. **静态作用域**: 通过 `parent_` 指针可以访问外层函数的变量
2. **闭包实现**: 记录外层函数的环境，使得内层函数可以访问外层变量
3. **变量查找**: 在变量环境中查找时，可以沿着 Level 链向上查找

---

## Formal（形式参数）

### 定义

`Formal` 表示函数的**形式参数**，是函数定义时声明的参数。

### 在 Frame 中的表示

`Frame::formals_` 是一个 `std::list<frame::Access *>`，每个元素对应一个形式参数。

### 参数传递方式

在 x64 架构中，参数传递遵循调用约定（Calling Convention）：

1. **前 6 个参数**: 通过寄存器传递（RDI, RSI, RDX, RCX, R8, R9）
2. **剩余参数**: 通过栈传递（在传出参数区域）

### 示例

```tiger
function foo(a: int, b: int, c: int, d: int, e: int, f: int, g: int) = 
  (* a, b, c, d, e, f 通过寄存器传递 *)
  (* g 通过栈传递 *)
  a + b + c + d + e + f + g
end
```

对应的 `formals_` 列表：
- `formals_[0]`: 参数 `a` 的 Access（寄存器 RDI）
- `formals_[1]`: 参数 `b` 的 Access（寄存器 RSI）
- ...
- `formals_[6]`: 参数 `g` 的 Access（栈帧中的位置）

---

## Access（变量访问）

### 定义

`Access` 表示如何访问一个变量，它封装了变量的存储位置信息。

### 数据结构层次

```
tr::Access (翻译层)
  ├── level_: tr::Level*      // 变量所在的函数层级
  └── access_: frame::Access* // 具体的访问方式

frame::Access (框架层，抽象基类)
  └── ToLLVMVal(): 转换为 LLVM 值

InFrameAccess (x64 实现)
  ├── offset: int              // 在栈帧中的偏移量
  └── parent_frame: Frame*     // 所属的栈帧
```

### Access 类型

#### 1. InFrameAccess（栈帧内访问）

变量存储在栈帧中，通过偏移量访问。

```cpp
class InFrameAccess : public Access {
public:
  int offset;                    // 相对于栈帧的偏移量
  frame::Frame *parent_frame;    // 所属的栈帧
};
```

**示例**:
- 局部变量 `x` 存储在 `offset = -8` 的位置
- 通过 `[RBP - 8]` 访问

#### 2. InRegAccess（寄存器访问，已废弃）

变量存储在寄存器中（当前实现中已废弃，所有变量都在栈帧中）。

### tr::Access 的作用

`tr::Access` 是翻译层（translate）的抽象，它包含：
- **`level_`**: 变量所在的函数层级（用于访问外层变量）
- **`access_`**: 具体的访问方式（InFrameAccess 等）

### 访问外层变量

当内层函数访问外层函数的变量时：

```tiger
function outer() = 
  let
    var x := 10
    function inner() = 
      x  (* 访问外层变量 *)
  in
    inner()
  end
```

`inner` 中的变量 `x` 的 `Access`:
- `level_`: 指向 `outer` 的 Level
- `access_`: 指向 `x` 在 `outer` 栈帧中的 `InFrameAccess`

---

## 数据结构关系图

```
┌─────────────────────────────────────────────────────────┐
│                    tr::Level                             │
│  ┌──────────────┐      ┌──────────────┐                │
│  │ frame_       │──────│ Frame        │                │
│  │ parent_      │      │ ├─ name_     │                │
│  └──────────────┘      │ ├─ formals_  │──┐             │
└─────────────────────────│ ├─ offset_   │  │             │
                          │ └─ outgo_size│  │             │
                          └──────────────┘  │             │
                                            │             │
                          ┌─────────────────┘             │
                          │                               │
                          ▼                               │
              ┌───────────────────────┐                   │
              │  frame::Access*       │                   │
              │  (formals_ 的元素)     │                   │
              └───────────────────────┘                   │
                          │                               │
                          ▼                               │
              ┌───────────────────────┐                   │
              │  InFrameAccess        │                   │
              │  ├─ offset: int       │                   │
              │  └─ parent_frame     │                   │
              └───────────────────────┘                   │
                                                          │
┌─────────────────────────────────────────────────────────┐
│                    tr::Access                           │
│  ┌──────────────┐      ┌──────────────┐               │
│  │ level_       │──────│ tr::Level    │               │
│  │ access_      │──────│ frame::Access│               │
│  └──────────────┘      └──────────────┘               │
└─────────────────────────────────────────────────────────┘
```

---

## 实际应用示例

### 示例 1: 简单函数

```tiger
function add(a: int, b: int): int = 
  a + b
end
```

**Frame 创建过程**:
1. 创建 `Frame`，`name_ = "add"`
2. 为参数 `a`, `b` 创建 `Access` 对象，添加到 `formals_`
3. 参数通过寄存器传递（RDI, RSI）

**Level 创建**:
- `Level(add_frame, parent_main_level)`

### 示例 2: 嵌套函数与闭包

```tiger
function outer(x: int): int = 
  let
    var y := 10
    function inner(z: int): int = 
      x + y + z  (* 访问外层变量 x, y *)
  in
    inner(5)
  end
```

**Level 链**:
```
Level(inner)
  ├─ frame_: inner_frame
  └─ parent_: Level(outer)
                ├─ frame_: outer_frame
                └─ parent_: Level(main)
```

**变量访问**:
- `inner` 中的 `x`: `Access(level=outer_level, access=x_in_outer_frame)`
- `inner` 中的 `y`: `Access(level=outer_level, access=y_in_outer_frame)`
- `inner` 中的 `z`: `Access(level=inner_level, access=z_in_inner_frame)`

### 示例 3: 局部变量分配

```tiger
function foo(): int = 
  let
    var a := 1
    var b := 2
    var c := 3
  in
    a + b + c
  end
```

**AllocLocal 调用**:
1. `AllocLocal(true)` → 为 `a` 分配，`offset = -8`
2. `AllocLocal(true)` → 为 `b` 分配，`offset = -16`
3. `AllocLocal(true)` → 为 `c` 分配，`offset = -24`

**栈帧布局**:
```
[RBP - 8]   <- a
[RBP - 16]  <- b
[RBP - 24]  <- c
```

---

## 关键概念总结

### 1. Frame（栈帧）
- **作用**: 管理函数的活动记录
- **包含**: 参数、局部变量、返回地址等
- **生命周期**: 函数调用时创建，返回时销毁

### 2. Level（函数层级）
- **作用**: 实现静态作用域和闭包
- **结构**: 链表结构，通过 `parent_` 链接
- **用途**: 访问外层函数的变量

### 3. Formal（形式参数）
- **作用**: 表示函数参数
- **存储**: 在 `Frame::formals_` 中
- **传递**: 通过寄存器或栈传递

### 4. Access（变量访问）
- **作用**: 封装变量的存储位置
- **层次**: `tr::Access` (翻译层) → `frame::Access` (框架层)
- **类型**: `InFrameAccess` (栈帧内), `InRegAccess` (寄存器，已废弃)

### 5. 数据流

```
函数定义
  ↓
创建 Frame (分配参数空间)
  ↓
创建 Level (链接到父级)
  ↓
翻译函数体
  ↓
为局部变量调用 AllocLocal
  ↓
生成 LLVM IR (使用 Access 访问变量)
```

---

## 注意事项

1. **Escape 分析**: `AllocLocal(escape)` 中的 `escape` 参数表示变量是否可能被嵌套函数访问
2. **调用约定**: x64 架构使用 System V ABI，前 6 个参数通过寄存器传递
3. **栈增长方向**: 栈向下增长（高地址 → 低地址），所以偏移量为负
4. **静态作用域**: 通过 Level 链实现，内层函数可以访问外层变量
5. **闭包实现**: Level 记录了外层函数的环境，使得闭包可以正确访问外层变量




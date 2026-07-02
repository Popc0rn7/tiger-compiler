# ToLLVMVal 参数详解

本文档详细解释 `Access::ToLLVMVal(llvm::Value *frame_addr_ptr)` 函数中参数 `frame_addr_ptr` 的含义和使用方式。

## 函数签名

```cpp
class Access {
public:
  virtual llvm::Value *ToLLVMVal(llvm::Value *frame_addr_ptr) const = 0;
};
```

## 参数含义

### `frame_addr_ptr` 是什么？

`frame_addr_ptr` 是一个 **LLVM Value**，表示**当前栈帧的基址指针（Frame Pointer）**。

在 x64 架构中，这通常对应 **RBP（Base Pointer）寄存器**的值。

### 为什么需要这个参数？

`ToLLVMVal` 需要知道**当前栈帧的基址**，才能计算变量的实际地址。

### 地址计算方式

对于 `InFrameAccess`，变量的地址计算公式为：

```
变量地址 = frame_addr_ptr + offset
```

其中：
- `frame_addr_ptr`: 栈帧基址（RBP 的值）
- `offset`: 变量在栈帧中的偏移量（通常是负数）

## 实际使用场景

### 场景 1: 访问当前函数的局部变量

```tiger
function foo(): int = 
  let
    var x := 10  (* offset = -8 *)
    var y := 20  (* offset = -16 *)
  in
    x + y
  end
```

**调用过程**:

```cpp
// 1. 获取当前函数的 Level
tr::Level *current_level = ...;

// 2. 获取 frame pointer (RBP)
llvm::Value *frame_ptr = /* 获取 RBP 的值 */;

// 3. 调用 ToLLVMVal
llvm::Value *x_addr = x_access->ToLLVMVal(frame_ptr);
// 生成: x_addr = frame_ptr + (-8) = RBP - 8

llvm::Value *y_addr = y_access->ToLLVMVal(frame_ptr);
// 生成: y_addr = frame_ptr + (-16) = RBP - 16
```

### 场景 2: 访问外层函数的变量（静态作用域）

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

**调用过程**:

```cpp
// inner 函数中访问 outer 的变量 x

// 1. 获取变量 x 的 Access
tr::Access *x_access = ...;  // level_ = outer_level, offset = -8

// 2. 需要获取 outer 函数的 frame pointer
//    但是 inner 函数执行时，outer 的 frame 还在栈上
//    需要通过静态链（Static Link）访问

// 3. 获取 outer 的 frame pointer
llvm::Value *outer_frame_ptr = /* 通过静态链获取 */;

// 4. 调用 ToLLVMVal
llvm::Value *x_addr = x_access->ToLLVMVal(outer_frame_ptr);
// 生成: x_addr = outer_frame_ptr + (-8)
```

## 如何获取 frame_addr_ptr？

### 方法 1: 当前函数的 Frame Pointer

对于当前函数的变量，`frame_addr_ptr` 就是当前函数的 RBP。

**在 LLVM IR 中获取 RBP 的方式**:

```cpp
// 方式 1: 使用内联汇编读取 RBP
llvm::Value *frame_ptr = ir_builder->CreateCall(
    llvm::InlineAsm::get(
        llvm::FunctionType::get(ir_builder->getInt64Ty(), {}, false),
        "movq %rbp, $0",  // 将 RBP 的值移动到输出寄存器
        "=r",             // 输出约束：任意通用寄存器
        true),            // 有副作用
    {});

// 方式 2: 如果 Frame 类有 GetFramePointer() 方法
// (注意：当前代码中可能还没有实现，需要添加)
llvm::Value *frame_ptr = frame->GetFramePointer();
```

**注意**: `frame_addr_ptr` 的类型是 `llvm::Value*`，表示一个 **i64 类型的值**（RBP 寄存器的值），不是指针类型。

### 方法 2: 外层函数的 Frame Pointer（静态链）

对于外层函数的变量，需要通过**静态链（Static Link）**访问。

静态链的实现方式：

1. **第一个参数作为静态链**:
   - 每个函数的第一参数是静态链指针
   - 指向外层函数的 frame pointer

2. **获取方式**:
```cpp
// 获取当前函数的第一个 formal（静态链）
frame::Access *static_link = frame->Formals()->front();

// 通过静态链获取外层 frame pointer
llvm::Value *outer_frame_ptr = static_link->ToLLVMVal(current_frame_ptr);
```

## InFrameAccess::ToLLVMVal 实现示例

```cpp
llvm::Value *InFrameAccess::ToLLVMVal(llvm::Value *frame_addr_ptr) const {
  // frame_addr_ptr: 栈帧基址（RBP 的值，类型为 i64）
  // offset: 变量偏移量（负数，如 -8, -16）
  
  // 方法 1: 使用 GEP (GetElementPtr)
  // 1. 将 frame_addr_ptr (i64) 转换为指针类型
  llvm::Type *ptr_type = ir_builder->getPtrTy();
  llvm::Value *base_ptr = ir_builder->CreateIntToPtr(
      frame_addr_ptr, ptr_type);
  
  // 2. 创建偏移量常量（offset 是负数）
  llvm::Value *offset_val = llvm::ConstantInt::get(
      ir_builder->getInt64Ty(), offset);
  
  // 3. 使用 GEP 计算变量地址: base_ptr + offset
  llvm::Value *var_addr = ir_builder->CreateGEP(
      ir_builder->getInt8Ty(),  // 以字节为单位
      base_ptr,
      offset_val);
  
  // 4. 返回变量地址（指针）
  return var_addr;
  
  // 方法 2: 使用算术运算（等价方法）
  // llvm::Value *offset_val = llvm::ConstantInt::get(
  //     ir_builder->getInt64Ty(), offset);
  // llvm::Value *addr_val = ir_builder->CreateAdd(frame_addr_ptr, offset_val);
  // llvm::Value *var_addr = ir_builder->CreateIntToPtr(addr_val, ptr_type);
  // return var_addr;
}
```

**关键点**:
1. `frame_addr_ptr` 是 **i64 类型**的值（RBP 的值），不是指针
2. 需要先转换为指针类型才能使用 GEP
3. `offset` 是负数，所以 `base_ptr + offset` 实际上是向下移动（向低地址）
4. 返回的是变量的**地址**（指针），不是值

## 完整调用流程示例

### 示例：访问嵌套函数的外层变量

```tiger
function outer(x: int): int = 
  let
    var y := 10
    function inner(z: int): int = 
      x + y  (* 访问 outer 的 x 和 y *)
  in
    inner(5)
  end
```

**Translate 过程**:

```cpp
// 1. 在 inner 函数中，访问变量 x
tr::Access *x_access = ...;
// x_access->level_ = outer_level
// x_access->access_ = InFrameAccess(offset=-8, parent_frame=outer_frame)

// 2. 获取 outer 的 frame pointer（通过静态链）
frame::Access *static_link = inner_level->frame_->Formals()->front();
llvm::Value *outer_frame_ptr = static_link->ToLLVMVal(inner_frame_ptr);
// outer_frame_ptr 现在指向 outer 函数的 RBP

// 3. 调用 x_access->ToLLVMVal
llvm::Value *x_addr = x_access->access_->ToLLVMVal(outer_frame_ptr);
// 生成: x_addr = outer_frame_ptr + (-8)
//      = [outer 的 RBP] - 8

// 4. 加载 x 的值
llvm::Value *x_val = ir_builder->CreateLoad(
    ir_builder->getInt32Ty(), x_addr);
```

## 关键点总结

### 1. frame_addr_ptr 的含义

- **类型**: `llvm::Value*` (LLVM IR 中的值)
- **值**: 栈帧基址（Frame Pointer，通常是 RBP）
- **用途**: 作为基址，加上 offset 计算变量地址

### 2. 当前函数 vs 外层函数

| 场景 | frame_addr_ptr 的来源 |
|------|---------------------|
| **当前函数的变量** | 当前函数的 RBP（直接获取） |
| **外层函数的变量** | 通过静态链获取外层函数的 RBP |

### 3. 静态链机制

- **目的**: 实现静态作用域，访问外层函数变量
- **实现**: 每个函数的第一参数是静态链指针
- **使用**: 通过静态链可以访问所有外层函数的 frame

### 4. 地址计算

```
变量地址 = frame_addr_ptr + offset

其中:
  - frame_addr_ptr: 栈帧基址（RBP）
  - offset: 变量偏移量（负数，如 -8, -16, -24...）
```

## 常见错误

### 错误 1: 使用错误的 frame pointer

```cpp
// ❌ 错误：使用当前函数的 frame pointer 访问外层变量
llvm::Value *x_addr = outer_var_access->ToLLVMVal(current_frame_ptr);

// ✅ 正确：使用外层函数的 frame pointer
llvm::Value *outer_frame_ptr = get_outer_frame_ptr_via_static_link();
llvm::Value *x_addr = outer_var_access->ToLLVMVal(outer_frame_ptr);
```

### 错误 2: 混淆 frame pointer 和 frame address

```cpp
// frame_addr_ptr 是 frame pointer 的值（i64），不是指针本身
// 需要转换为指针类型才能使用

// ❌ 错误：直接使用
llvm::Value *addr = frame_addr_ptr + offset;

// ✅ 正确：先转换为指针
llvm::Value *base_ptr = ir_builder->CreateIntToPtr(frame_addr_ptr, ptr_type);
llvm::Value *addr = ir_builder->CreateGEP(base_ptr, offset);
```

## 可视化示例

```
栈帧布局:

高地址
  ┌─────────────────────┐
  │   返回地址           │  [RBP + 8]
  ├─────────────────────┤
  │   保存的 RBP         │  [RBP]  ← frame_addr_ptr 指向这里
  ├─────────────────────┤
  │   y = 10            │  [RBP - 8]   ← offset = -8
  ├─────────────────────┤
  │   x = 5             │  [RBP - 16]  ← offset = -16
  └─────────────────────┘
低地址 (RSP)

ToLLVMVal 调用:
  InFrameAccess(offset=-8)->ToLLVMVal(RBP)
  → 返回 [RBP - 8] 的地址
  → 可以加载/存储变量 y
```

## 相关代码位置

- **函数定义**: `src/tiger/frame/frame.h:74`
- **x64 实现**: `src/tiger/frame/x64frame.cc:89` (需要实现 `InFrameAccess::ToLLVMVal`)
- **调用位置**: `src/tiger/translate/translate.cc:172-173`

## 实际代码中的问题

在 `translate.cc:172-173` 中，代码调用了 `frame_->GetFramePointer()`，但 `Frame` 类可能还没有这个方法。

**解决方案**:

1. **添加 GetFramePointer() 方法到 Frame 类**:
```cpp
// 在 frame.h 中添加
class Frame {
  // ...
  virtual llvm::Value *GetFramePointer() const = 0;
};

// 在 x64frame.cc 中实现
llvm::Value *X64Frame::GetFramePointer() const {
  // 读取 RBP 寄存器
  return ir_builder->CreateCall(
      llvm::InlineAsm::get(
          llvm::FunctionType::get(ir_builder->getInt64Ty(), {}, false),
          "movq %rbp, $0", "=r", true),
      {});
}
```

2. **或者直接在调用处获取**:
```cpp
// 在 translate.cc 中
llvm::Value *frame_ptr = ir_builder->CreateCall(
    llvm::InlineAsm::get(
        llvm::FunctionType::get(ir_builder->getInt64Ty(), {}, false),
        "movq %rbp, $0", "=r", true),
    {});
llvm::Value *val_ptr = frame_access->ToLLVMVal(frame_ptr);
```


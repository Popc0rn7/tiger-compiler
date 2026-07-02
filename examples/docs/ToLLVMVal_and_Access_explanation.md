# ToLLVMVal 和 Access 详解

本文档详细解释 `ToLLVMVal` 函数的作用、参数含义，以及 `Access` 的概念。

## 目录

1. [Access 是什么](#access-是什么)
2. [ToLLVMVal 函数详解](#tollvmval-函数详解)
3. [参数 frame_addr_ptr 详解](#参数-frame_addr_ptr-详解)
4. [InFrameAccess 实现](#inframeaccess-实现)
5. [使用示例](#使用示例)

---

## Access 是什么

### 定义

`Access` 是一个**抽象类**，表示**如何访问一个变量**。它封装了变量的存储位置信息。

### 层次结构

```
┌─────────────────────────────────────────┐
│      tr::Access (翻译层)                │
│  ┌──────────────────────────────────┐  │
│  │ level_: tr::Level*               │  │  ← 变量在哪个函数层级
│  │ access_: frame::Access*          │  │  ← 如何访问这个变量
│  └──────────────────────────────────┘  │
└─────────────────────────────────────────┘
              │
              ▼
┌─────────────────────────────────────────┐
│      frame::Access (框架层，抽象基类)   │
│  ┌──────────────────────────────────┐  │
│  │ ToLLVMVal(frame_addr_ptr)       │  │  ← 虚函数
│  └──────────────────────────────────┘  │
└─────────────────────────────────────────┘
              │
              ▼
┌─────────────────────────────────────────┐
│      InFrameAccess (x64 实现)          │
│  ┌──────────────────────────────────┐  │
│  │ offset: int                      │  │  ← 在栈帧中的偏移量
│  │ parent_frame: Frame*             │  │  ← 所属的栈帧
│  │                                  │  │
│  │ ToLLVMVal() 实现:                │  │
│  │   返回 [frame_addr_ptr + offset] │  │
│  └──────────────────────────────────┘  │
└─────────────────────────────────────────┘
```

### Access 的作用

**Access 回答两个问题**：
1. **变量在哪里？** → `level_` 告诉你在哪个函数层级
2. **如何访问？** → `access_` 告诉你具体的访问方式（偏移量等）

### Access 的类型

#### 1. InFrameAccess（栈帧内访问）

变量存储在栈帧中，通过偏移量访问。

```cpp
class InFrameAccess : public Access {
public:
  int offset;                    // 偏移量（负数，如 -8, -16）
  frame::Frame *parent_frame;    // 所属的栈帧
  
  llvm::Value *ToLLVMVal(llvm::Value *frame_addr_ptr) const override;
};
```

**示例**：
- 局部变量 `x` → `InFrameAccess(offset=-8, parent_frame=current_frame)`
- 参数 `a` → `InFrameAccess(offset=16, parent_frame=current_frame)`（在 RBP 上方）

#### 2. InRegAccess（寄存器访问，已废弃）

变量存储在寄存器中（当前实现中已废弃）。

---

## ToLLVMVal 函数详解

### 函数签名

```cpp
class Access {
public:
  virtual llvm::Value *ToLLVMVal(llvm::Value *frame_addr_ptr) const = 0;
};
```

### 函数作用

**`ToLLVMVal` 的作用**：根据给定的 frame pointer，计算并返回变量的**地址**（LLVM Value）。

### 输入输出

- **输入**：`frame_addr_ptr` - 栈帧基址（RBP 的值，i64 类型）
- **输出**：`llvm::Value*` - 变量的地址（指针类型）

### 工作原理

```
ToLLVMVal(frame_addr_ptr)
  ↓
计算: frame_addr_ptr + offset
  ↓
返回: 变量地址（指针）
```

---

## 参数 frame_addr_ptr 详解

### 参数含义

`frame_addr_ptr` 是一个 **LLVM Value**，表示**栈帧基址（Frame Pointer）**的值。

### 类型

- **LLVM 类型**：`i64`（64 位整数）
- **实际值**：RBP（Base Pointer）寄存器的值

### 为什么需要这个参数？

`ToLLVMVal` 需要知道**当前栈帧的基址**，才能计算变量的实际地址。

### 地址计算公式

```
变量地址 = frame_addr_ptr + offset

其中：
  - frame_addr_ptr: 栈帧基址（RBP 的值）
  - offset: 变量在栈帧中的偏移量（负数，如 -8, -16）
```

### 获取方式

#### 方式 1: 当前函数的 RBP

```cpp
// 通过内联汇编读取 RBP
llvm::Value *frame_ptr = ir_builder->CreateCall(
    llvm::InlineAsm::get(
        llvm::FunctionType::get(ir_builder->getInt64Ty(), {}, false),
        "movq %rbp, $0", "=r", true),
    {});
```

#### 方式 2: 外层函数的 RBP（通过静态链）

```cpp
// 通过静态链获取外层函数的 frame pointer
frame::Access *static_link = level->GetFrame()->Formals()->front();
llvm::Value *outer_frame_ptr_addr = static_link->ToLLVMVal(current_frame_ptr);
llvm::Value *outer_frame_ptr = ir_builder->CreateLoad(
    ir_builder->getInt64Ty(), 
    ir_builder->CreateIntToPtr(outer_frame_ptr_addr, i64_ptr_type));
```

---

## InFrameAccess 实现

### 实现示例

```cpp
llvm::Value *InFrameAccess::ToLLVMVal(llvm::Value *frame_addr_ptr) const {
  // frame_addr_ptr: i64 类型，RBP 的值
  // offset: int 类型，变量偏移量（负数）
  
  // 1. 将 frame_addr_ptr (i64) 转换为指针类型
  llvm::Type *ptr_type = ir_builder->getPtrTy();
  llvm::Value *base_ptr = ir_builder->CreateIntToPtr(
      frame_addr_ptr, ptr_type);
  
  // 2. 创建偏移量常量
  llvm::Value *offset_val = llvm::ConstantInt::get(
      ir_builder->getInt64Ty(), offset);
  
  // 3. 使用 GEP 计算变量地址: base_ptr + offset
  llvm::Value *var_addr = ir_builder->CreateGEP(
      ir_builder->getInt8Ty(),  // 以字节为单位
      base_ptr,
      offset_val);
  
  // 4. 返回变量地址（指针）
  return var_addr;
}
```

### 关键步骤

1. **IntToPtr**: 将 i64 值转换为指针类型
2. **创建偏移量**: 将 offset 转换为 LLVM 常量
3. **GEP (GetElementPtr)**: 计算 `base_ptr + offset`
4. **返回地址**: 返回变量的地址（指针）

### 生成的 LLVM IR

```llvm
; 假设 frame_addr_ptr = RBP = 0x7fff0000, offset = -8

%base_ptr = inttoptr i64 %rbp to i8*
%var_addr = getelementptr i8, i8* %base_ptr, i64 -8

; var_addr 现在指向 [RBP - 8] 的地址
```

---

## 使用示例

### 示例 1: 访问当前函数的局部变量

```tiger
function foo(): int = 
  let
    var x := 10  (* offset = -8 *)
  in
    x
  end
```

**代码流程**：

```cpp
// 1. 获取变量的 Access
tr::Access *x_access = ...;  // level_ = foo_level, access_ = InFrameAccess(offset=-8)

// 2. 获取当前函数的 RBP
llvm::Value *rbp = get_register_value("rbp");

// 3. 调用 ToLLVMVal 获取变量地址
llvm::Value *x_addr = x_access->access_->ToLLVMVal(rbp);
// 生成: x_addr = [RBP - 8]

// 4. 加载变量的值
llvm::Value *x_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), x_addr);
```

### 示例 2: 访问外层函数的变量

```tiger
function outer(x: int): int = 
  let
    function inner(): int = 
      x  (* 访问外层变量 x *)
  in
    inner()
  end
```

**代码流程**：

```cpp
// 1. 获取变量 x 的 Access
tr::Access *x_access = ...;  // level_ = outer_level, access_ = InFrameAccess(offset=-8)

// 2. 获取 outer 函数的 RBP（通过静态链）
llvm::Value *current_rbp = get_register_value("rbp");
frame::Access *static_link = inner_level->GetFrame()->Formals()->front();
llvm::Value *outer_rbp_addr = static_link->ToLLVMVal(current_rbp);
llvm::Value *outer_rbp = ir_builder->CreateLoad(
    ir_builder->getInt64Ty(),
    ir_builder->CreateIntToPtr(outer_rbp_addr, i64_ptr_type));

// 3. 使用 outer 的 RBP 调用 ToLLVMVal
llvm::Value *x_addr = x_access->access_->ToLLVMVal(outer_rbp);
// 生成: x_addr = [outer_RBP - 8]

// 4. 加载变量的值
llvm::Value *x_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), x_addr);
```

### 示例 3: 访问静态链（formal[0]）

```cpp
// 获取静态链的地址
frame::Access *static_link = level->GetFrame()->Formals()->front();
llvm::Value *static_link_addr = static_link->ToLLVMVal(current_rbp);
// static_link_addr 指向存储外层 frame pointer 的位置

// 转换为指针并 Load
llvm::Value *static_link_ptr = ir_builder->CreateIntToPtr(
    static_link_addr, 
    llvm::Type::getInt64PtrTy(ir_builder->getContext()));
llvm::Value *outer_rbp = ir_builder->CreateLoad(
    ir_builder->getInt64Ty(), static_link_ptr);
```

---

## 关键概念总结

### 1. Access 的层次

| 层次 | 类型 | 作用 |
|------|------|------|
| **翻译层** | `tr::Access` | 包含 level 和 access，用于变量查找 |
| **框架层** | `frame::Access` | 抽象基类，定义访问接口 |
| **实现层** | `InFrameAccess` | 具体实现，包含 offset 信息 |

### 2. ToLLVMVal 的作用

- **输入**：frame pointer（i64 值）
- **输出**：变量地址（指针）
- **计算**：`地址 = frame_pointer + offset`

### 3. frame_addr_ptr 的含义

- **类型**：`llvm::Value*`（i64 类型）
- **值**：RBP 寄存器的值
- **用途**：作为基址计算变量地址

### 4. 使用流程

```
1. 获取变量的 Access
   ↓
2. 获取 frame pointer（当前函数或通过静态链）
   ↓
3. 调用 ToLLVMVal(frame_pointer) → 得到变量地址
   ↓
4. Load/Store 变量值
```

---

## 常见问题

### Q1: ToLLVMVal 返回的是地址还是值？

**A**: 返回的是**地址**（指针），不是值。需要调用 `CreateLoad` 才能获取值。

### Q2: frame_addr_ptr 是指针还是值？

**A**: 是**值**（i64 类型），表示 RBP 的值。在 `ToLLVMVal` 内部会转换为指针。

### Q3: offset 为什么是负数？

**A**: 因为栈向下增长（高地址 → 低地址），局部变量在 RBP 下方，所以偏移量为负。

### Q4: Access 和 Access 的区别？

**A**: 
- `tr::Access`: 翻译层的抽象，包含 level 信息
- `frame::Access`: 框架层的抽象，只包含访问方式
- `InFrameAccess`: 具体实现，包含 offset

### Q5: 为什么需要两个 Access？

**A**: 
- `tr::Access`: 用于变量查找（知道在哪个函数）
- `frame::Access`: 用于地址计算（知道如何访问）

---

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
  → 计算: RBP + (-8)
  → 返回: [RBP - 8] 的地址
  → 可以 Load/Store 变量 y
```

---

## 相关代码位置

- **Access 定义**: `src/tiger/frame/frame.h:72-76`
- **InFrameAccess 定义**: `src/tiger/frame/x64frame.cc:80-90`
- **tr::Access 定义**: `src/tiger/translate/translate.h:34-41`
- **使用位置**: `src/tiger/translate/translate.cc:175, 181`



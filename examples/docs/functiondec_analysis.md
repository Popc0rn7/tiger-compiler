# FunctionDec 参考代码分析

本文档详细分析参考代码中 `FunctionDec::Translate` 的每一步实现及其意义。

## 参考代码整体结构

参考代码实现了函数定义的翻译，包括：
1. 函数类型和LLVM函数创建
2. 栈帧管理（framesize_global, sp）
3. 参数处理和存储
4. 静态链管理
5. 函数体翻译
6. 返回值处理

## 详细步骤分析

### 步骤1: 保存函数和类型到FunEntry
```cpp
funEntry->func_ = func;
funEntry->func_type_ = func_type;
```
**意义**: 
- 将创建的LLVM函数对象和函数类型保存到环境条目中
- 这样后续调用时可以获取函数对象进行调用

### 步骤2: 创建framesize_global全局变量
```cpp
funEntry->level_->frame_->framesize_global = new llvm::GlobalVariable(
    *ir_module, llvm::Type::getInt64Ty(ir_builder->getContext()), false, 
    llvm::GlobalValue::ExternalLinkage,
    llvm::ConstantInt::get(ir_builder->getInt64Ty(), arg_num * 8), 
    funName + "_framesize_global");
```
**意义**: 
- 创建一个全局变量来存储栈帧大小
- 初始值设为参数数量 * 8（每个参数8字节）
- 后续会根据实际局部变量分配更新这个值
- 用于运行时计算栈指针位置

### 步骤3: 创建函数入口基本块
```cpp
llvm::BasicBlock *entry_bb = llvm::BasicBlock::Create(
    ir_builder->getContext(), funName, func);
ir_builder->SetInsertPoint(entry_bb);
```
**意义**: 
- 为函数创建入口基本块（entry basic block）
- 所有函数入口代码都会插入到这个基本块中
- 这是函数执行的起始点

### 步骤4: 处理前两个特殊参数
```cpp
auto arg_it = func->arg_begin();
llvm::Value *parent_sp = &*arg_it;  // 第一个参数：父函数的栈指针
++arg_it;
llvm::Value *static_link = &*arg_it;  // 第二个参数：静态链
++arg_it;
```
**意义**: 
- **parent_sp**: 父函数的栈指针，用于计算当前函数的栈帧位置
- **static_link**: 静态链指针，用于访问外层函数的变量（实现闭包）
- 这两个是Tiger编译器的调用约定，所有函数都会接收这两个参数

### 步骤5: 计算并设置当前函数的栈指针
```cpp
llvm::Value *framesize = ir_builder->CreateLoad(
    ir_builder->getInt64Ty(), 
    funEntry->level_->frame_->framesize_global, 
    funName + "_local_framesize");
llvm::Value *function_sp = ir_builder->CreateSub(
    parent_sp, framesize, funName + "_sp");
funEntry->level_->frame_->sp = function_sp;
```
**意义**: 
- 加载栈帧大小
- **关键计算**: `function_sp = parent_sp - framesize`
- 由于栈是向下增长的（从高地址到低地址），所以用减法
- 保存function_sp到frame中，供后续变量访问使用

### 步骤6: 存储静态链到栈帧
```cpp
llvm::Value *framesize2 = ir_builder->CreateLoad(...);
llvm::Value *static_link_offset = ir_builder->CreateAdd(
    framesize2, ir_builder->getInt64(8));
llvm::Value *static_link_addr = ir_builder->CreateAdd(
    function_sp, static_link_offset);
llvm::Value *static_link_ptr = ir_builder->CreateIntToPtr(...);
ir_builder->CreateStore(static_link, static_link_ptr);
```
**意义**: 
- 将静态链参数存储到当前栈帧中
- 存储位置：`framesize + 8`
- 这样当函数需要访问外层变量时，可以从这个位置读取静态链
- 静态链是嵌套函数访问外层变量的机制

### 步骤7: 存储函数参数到栈帧
```cpp
uint64_t offset_int = 16;
while (arg_it != func->arg_end()) {
    llvm::Value *framesize_ = ir_builder->CreateLoad(...);
    llvm::Value *offset = ir_builder->CreateAdd(
        framesize_, ir_builder->getInt64(offset_int));
    llvm::Value *addr = ir_builder->CreateAdd(function_sp, offset);
    llvm::Value *ptr = ir_builder->CreateIntToPtr(addr, ...);
    ir_builder->CreateStore(&*arg_it, ptr);
    arg_it++;
    offset_int += 8;
}
```
**意义**: 
- 将函数参数从寄存器/调用约定位置存储到栈帧中
- 每个参数占8字节（64位系统）
- 起始偏移16（跳过framesize和static_link）
- 这样变量访问时可以从栈帧中读取参数值

### 步骤8: 翻译函数体
```cpp
auto ret = fun->body_->Translate(venv, tenv, funEntry->level_, errormsg);
```
**意义**: 
- 递归翻译函数体表达式
- 使用函数的level（不是父level），因为函数体中的变量应该在函数作用域中

### 步骤9: 处理返回值
```cpp
llvm::Value *result_val = ret ? ret->val_ : nullptr;
// 处理bool类型扩展
if (result_val && result_val->getType() == llvm::Type::getInt1Ty(...)) {
    result_val = ir_builder->CreateZExt(result_val, ...);
}
// 处理指针类型返回值
if (ret_val && ret_val->getType()->isPointerTy() && ...) {
    ret_val = ir_builder->CreateLoad(...);
}
ir_builder->CreateRet(ret_val);
```
**意义**: 
- 获取函数体的返回值
- **bool扩展**: LLVM中bool是1位，但可能需要扩展为32位
- **指针解引用**: 如果返回指针但不是结构体，需要加载其值
- 创建返回指令

### 步骤10: 恢复基本块和更新framesize
```cpp
ir_builder->SetInsertPoint(current_bb);
funEntry->level_->frame_->framesize_global->setInitializer(
    llvm::ConstantInt::get(..., getActualFramesize(...) + 32));
```
**意义**: 
- 恢复之前保存的基本块，继续翻译后续代码
- 更新framesize_global为实际计算出的栈帧大小
- `getActualFramesize`计算实际栈帧大小（包括所有局部变量）
- +32是额外预留空间

## 栈帧布局示例

```
高地址 (parent_sp)
  +---------------------------+
  |  父函数栈帧               |
  +---------------------------+
  |  参数n                    |  <- offset_int
  +---------------------------+
  |  ...                      |
  +---------------------------+
  |  参数1                    |  <- offset_int - (n-1)*8
  +---------------------------+
  |  静态链 (static_link)     |  <- framesize + 8
  +---------------------------+
  |  局部变量区域             |
  +---------------------------+
低地址 (function_sp = parent_sp - framesize)
```

## 关键设计要点

1. **调用约定**: 
   - 所有函数接收两个隐式参数：parent_sp和static_link
   - 然后是实际的函数参数

2. **栈帧计算**: 
   - 使用全局变量存储栈帧大小，支持运行时计算
   - 栈指针通过 `parent_sp - framesize` 计算

3. **参数存储**: 
   - 所有参数都存储到栈帧中，便于统一访问
   - 使用偏移量计算位置

4. **静态链**: 
   - 实现嵌套函数访问外层变量的机制
   - 存储在栈帧固定位置

## 整合到当前代码的改动

1. **扩展Frame类**: 添加`framesize_global_`和`sp_`字段
2. **完善FunEntry**: 保存`func_`和`func_type_`
3. **参数处理**: 正确处理parent_sp和static_link
4. **返回值处理**: 处理不同类型返回值（void, bool, pointer等）
5. **基本块管理**: 保存和恢复基本块

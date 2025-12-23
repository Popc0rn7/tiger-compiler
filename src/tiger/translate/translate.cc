#include <llvm/Support/FileSystem.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Type.h>
#include <llvm/IR/Value.h>

#include "tiger/translate/translate.h"
#include "tiger/absyn/absyn.h"
#include "tiger/env/env.h"
#include "tiger/errormsg/errormsg.h"

#include <vector>
#include <iostream>

extern frame::RegManager *reg_manager;
extern llvm::IRBuilder<> *ir_builder;
extern llvm::Module *ir_module;

// 灵活的日志函数，支持格式化参数
template<typename... Args>
void TIGER_LOG(const char* node, const char* format, Args... args) {
  // std::cerr << "[" << node << "]: ";
  // if constexpr (sizeof...(args) == 0) {
  //   // 没有额外参数，直接输出 format
  //   std::cerr << format;
  // } else {
  //   // 有额外参数，使用格式化输出
  //   char buffer[512];
  //   snprintf(buffer, sizeof(buffer), format, args...);
  //   std::cerr << buffer;
  // }
  // std::cerr << "\n";
}

namespace tr {
// 用于跟踪当前循环的退出基本块（用于 break 语句）
static llvm::BasicBlock *current_loop_exit_bb = nullptr;

llvm::Value* LoadRValue(tr::ValAndTy *val_ty) {
  if (!val_ty) return nullptr;
  llvm::Value *val = val_ty->val_;

  // 如果返回的是左值，则需要加载实际值
  if (val_ty->is_left_ && val && val->getType()->isPointerTy()) {
    type::Ty *actual_ty = val_ty->ty_->ActualTy();
    if (actual_ty->IsSameType(type::IntTy::Instance())) {
      return ir_builder->CreateLoad(ir_builder->getInt32Ty(), val);
    } else {
      llvm::Value *loaded_val = ir_builder->CreateLoad(ir_builder->getInt64Ty(), val);
      return ir_builder->CreateIntToPtr(loaded_val, ir_builder->getPtrTy());
    }
  }
  return val;
};

llvm::Value* val_to_cond(llvm::Value *val) {
  // 将条件值转换为 i1 类型用于分支
  if (val->getType() == ir_builder->getInt32Ty()) {
    // i32 类型：与 0 比较，非零为 true
    return ir_builder->CreateICmpNE(val, ir_builder->getInt32(0));
  } else if (val->getType() == ir_builder->getInt64Ty()) {
    // i64 类型：与 0 比较，非零为 true
    return ir_builder->CreateICmpNE(val, ir_builder->getInt64(0));
  } else if (val->getType()->isPointerTy()) {
    // 指针类型：与 null 比较
    return ir_builder->CreateICmpNE(
        ir_builder->CreatePtrToInt(val, ir_builder->getInt64Ty()),
        ir_builder->getInt64(0));
  }
  return val;  // 如果已经是 i1 类型，直接返回
}

// The actual value is initialized in ProgTr::Translate.
std::array<llvm::Function *, INTRINSICSCNT> TigerIntrinsics{};

void ProgTr::OutputIR(std::string_view filename) {
  std::string llvmfile = std::string(filename) + ".ll";
  std::error_code ec;
  llvm::raw_fd_ostream out(llvmfile, ec, llvm::sys::fs::OpenFlags::OF_Text);
  ir_module->print(out, nullptr);
}

void ProgTr::Translate() {
  FillBaseVEnv();
  FillBaseTEnv();

  llvm::FunctionType *alloc_record_func_type = llvm::FunctionType::get(
      ir_builder->getInt64Ty(), {ir_builder->getInt32Ty()}, false);
  TigerIntrinsics[ALLOC_RECORD] = llvm::Function::Create(alloc_record_func_type,
                                        llvm::Function::ExternalLinkage,
                                        "alloc_record", ir_module);

  llvm::FunctionType *init_array_func_type = llvm::FunctionType::get(
      ir_builder->getInt64Ty(),
      {ir_builder->getInt32Ty(), ir_builder->getInt64Ty()}, false);
  TigerIntrinsics[INIT_ARRAY] = llvm::Function::Create(init_array_func_type,
                                      llvm::Function::ExternalLinkage,
                                      "init_array", ir_module);

  llvm::Type *stringType = type::StringTy::Instance()->GetLLVMType();
  llvm::FunctionType *string_equal_func_type = llvm::FunctionType::get(
      ir_builder->getInt1Ty(), {stringType, stringType}, false);
  TigerIntrinsics[STRING_EQUAL] = llvm::Function::Create(string_equal_func_type,
                                        llvm::Function::ExternalLinkage,
                                        "string_equal", ir_module);

  llvm::FunctionType *allocai_type = llvm::FunctionType::get(
      ir_builder->getPtrTy(),
      {ir_builder->getInt64Ty(), ir_builder->getInt64Ty()}, false);
  TigerIntrinsics[TIGER_ALLOCAI] =
      llvm::Function::Create(allocai_type, llvm::Function::ExternalLinkage,
                             "tiger.allocai", ir_module);

  llvm::FunctionType *read_sp_type =
      llvm::FunctionType::get(ir_builder->getInt64Ty(), {}, false);
  TigerIntrinsics[TIGER_READSP] = llvm::Function::Create(
      read_sp_type, llvm::Function::ExternalLinkage, "tiger.readsp", ir_module);

  llvm::FunctionType *tigermain_func_type = llvm::FunctionType::get(
      ir_builder->getInt32Ty(),
      {ir_builder->getInt64Ty(), ir_builder->getInt64Ty()}, false);
  llvm::Function *llvm_func = llvm::Function::Create(
      tigermain_func_type, llvm::Function::ExternalLinkage, "tigermain",
      ir_module);

  llvm::BasicBlock *main_bb = llvm::BasicBlock::Create(ir_builder->getContext(),
                                                       "tigermain", llvm_func);
  ir_builder->SetInsertPoint(main_bb);

  tr::ValAndTy *main_val_ty = absyn_tree_->Translate(
      venv_.get(), tenv_.get(), main_level_.get(), errormsg_);
  ir_builder->CreateRet(ir_builder->getInt32(0));
}

} // namespace tr

namespace absyn {

tr::ValAndTy *AbsynTree::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                   tr::Level *level,
                                   err::ErrorMsg *errormsg) const {
  TIGER_LOG("AbsynTree", "Translate");
  if (!root_ || !venv || !tenv || !level)
    throw std::invalid_argument("NULL pointer argument");
  return root_->Translate(venv, tenv, level, errormsg);
}

void TypeDec::Translate(env::VEnvPtr venv, env::TEnvPtr tenv, tr::Level *level,
                        err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("TypeDec", "Translate");

  // 第一遍：为所有类型名称创建NameTy占位符，支持递归定义
  for (auto type : types_->GetList()) {
    // 创建NameTy占位符，ty_设为nullptr表示递归引用
    type::NameTy *placeholder = new type::NameTy(type->name_, nullptr);
    tenv->Enter(type->name_, placeholder);
  }

  // 第二遍：翻译实际的类型定义，更新占位符
  for (auto type : types_->GetList()) {
    type::Ty *actual_ty = type->ty_->Translate(tenv, errormsg)->ActualTy();
    if (actual_ty) {
      type::NameTy *placeholder = static_cast<type::NameTy *>(tenv->Look(type->name_));
      placeholder->ty_ = actual_ty;
    }
  }
}

void FunctionDec::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                            tr::Level *level, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("FunctionDec", "Translate");
  // 保存当前基本块，用于后续恢复
  llvm::BasicBlock *current_bb = ir_builder->GetInsertBlock();

  // ========== 第一轮：声明所有函数（在同一作用域中，支持相互递归） ==========
  TIGER_LOG("FunctionDec", "First pass: declaring %lu functions", functions_->GetList().size());
  for (auto function : functions_->GetList()) {
    std::string funName = function->name_->Name();
    TIGER_LOG("FunctionDec", "Declaring function: %s", funName.c_str());

    // 1. 创建函数类型和参数类型列表
    type::TyList *formal_tys = function->params_->MakeFormalTyList(tenv, errormsg);
    type::Ty *result_ty = function->result_ ? tenv->Look(function->result_) : type::VoidTy::Instance();
    
    // 2. 构建LLVM函数类型（包含static_link参数）
    std::vector<llvm::Type *> formals_tys;
    formals_tys.push_back(ir_builder->getInt64Ty());  // static_link (第一个参数)
    for (auto param : function->params_->GetList()) {
      type::Ty *param_ty = tenv->Look(param->typ_);
      formals_tys.push_back(param_ty->GetLLVMType());
    }

    llvm::FunctionType *func_type = llvm::FunctionType::get(
        result_ty->GetLLVMType(), formals_tys, false);
    // Tiger 定义的函数使用 InternalLinkage（Internal，只在本模块可见）
    llvm::Function *func = llvm::Function::Create(
        func_type, llvm::Function::InternalLinkage, funName, ir_module);

    // 3. 创建新Level和Frame
    std::list<bool> escaped_formals;
    escaped_formals.push_back(true);  // static_link (第一个参数)
    for (auto param : function->params_->GetList()) {
      escaped_formals.push_back(param->escape_);  // 函数参数都标记为逃逸
    }
    tr::Level *func_level = new tr::Level(
        frame::NewFrame(temp::LabelFactory::NamedLabel(funName), escaped_formals), 
        level);

    // 4. 创建FunEntry并添加到venv（所有函数在同一作用域中可见）
    auto funcEntry = new env::FunEntry(func_level, formal_tys, result_ty, func_type, func);
    funcEntry->func_ = func;
    funcEntry->func_type_ = func_type;
    TIGER_LOG("FunctionDec", "Declaring function '%s' with type %p", funName.c_str(), func_type);
    venv->Enter(function->name_, funcEntry);
  }

  // ========== 第二轮：处理每个函数体（每个函数体有自己的作用域用于参数） ==========
  TIGER_LOG("FunctionDec", "Second pass: processing %lu function bodies", functions_->GetList().size());
  for (auto function : functions_->GetList()) {
    std::string funName = function->name_->Name();
    TIGER_LOG("FunctionDec", "Processing body for function: %s", funName.c_str());
    
    // 从venv中获取已创建的FunEntry
    env::EnvEntry *entry = venv->Look(function->name_);
    auto funcEntry = static_cast<env::FunEntry *>(entry);
    llvm::Function *func = funcEntry->func_;
    tr::Level *func_level = funcEntry->level_;
    type::Ty *result_ty = funcEntry->result_;

    // 为函数体创建新的作用域（用于参数）
    tenv->BeginScope();
    venv->BeginScope();

    // 5. 创建函数入口基本块
    llvm::BasicBlock *entry_bb = llvm::BasicBlock::Create(
        ir_builder->getContext(), funName, func);
    ir_builder->SetInsertPoint(entry_bb);
    TIGER_LOG("FunctionDec", "Set insert point to entry_bb of '%s'", funName.c_str());

    // 6. 处理函数参数（第一个参数是static_link）

    // 7. 处理函数参数（第一个参数是static_link）
    size_t current_offset = 8;
    auto param_it = function->params_->GetList().begin();
    auto arg_it = func->arg_begin();
    auto frame_access_it = func_level->frame()->Formals()->begin();
    
    // 7. 使用 tiger.allocai 分配栈空间并存储静态链
    // TigerInstSelectPass 里 frame_size 的计算是简单把 allocai 的 size 参数求和：
    //   frame_size += size_v;
    // 而我们这里的 offset 往往从 8 开始（与 frame/Formals 的布局一致），
    // 如果 size 全是 8，则最大 offset 会落在 frame_size 边界上，导致越界写到返回地址附近并崩溃。
    // 因此把静态链这一槽的 size 扩大 8 字节，用来“垫高” frame_size，保证 (max_offset + 8) <= frame_size。
    llvm::Value *static_link = &*arg_it;
    llvm::Value *static_link_ptr = ir_builder->CreateCall(
        tr::TigerIntrinsics[tr::TIGER_ALLOCAI],
        {ir_builder->getInt64(16), ir_builder->getInt64(current_offset)});
    ir_builder->CreateStore(static_link, static_link_ptr);

    // 跳过 static_link（第一个元素）
    ++arg_it;
    ++frame_access_it;
    current_offset += 8;

    // 8. 处理函数参数：创建参数变量并存储到栈中
    TIGER_LOG("FunctionDec", "Processing parameters for function '%s'", funName.c_str());
    while (arg_it != func->arg_end()) {
      // 先创建 VarEntry，使用 frame 中对应的 Access
      type::Ty *param_ty = tenv->Look((*param_it)->typ_);
      venv->Enter((*param_it)->name_, new env::VarEntry(
          new tr::Access(func_level, *frame_access_it),
          param_ty));
      
      // 然后分配栈空间并存储参数值
      llvm::Value *param_ptr = ir_builder->CreateCall(
          tr::TigerIntrinsics[tr::TIGER_ALLOCAI],
          {ir_builder->getInt64(8), ir_builder->getInt64(current_offset)});
      llvm::Value *param_val = &*arg_it;
      ir_builder->CreateStore(param_val, param_ptr);
      
      TIGER_LOG("FunctionDec", "Processed param[%s] for '%s'", (*param_it)->name_->Name().c_str(), funName.c_str());
      
      ++param_it;
      ++arg_it;
      ++frame_access_it;
      current_offset += 8;
    }

    // 8.5 关键修复：避免“locals 与 formals 的 offset 重叠”导致静态链/参数被覆盖
    //
    // 在当前 frame 实现里：
    // - formals 的 offset 从 8 开始递增（见 frame::NewFrame）
    // - locals 的 offset_ 从 0 开始递增（见 X64Frame::AllocLocal）
    // 这会导致当函数体里声明多个局部变量时：
    //   local #2 的 offset=8 会覆盖 static_link（formal #1）
    //   local #3 的 offset=16 会覆盖第一个参数（formal #2）
    // 从而在访问外层变量（解 static link）时发生段错误（qsort/queens/merge 等）。
    //
    // workaround：在翻译函数体之前，先“预占”若干个 local 槽位，把 offset_ 推到 formals 区域之后。
    // 需要推到 (formals_cnt + 1) * word_size，保证第一个 local 不会落在最后一个 formal 上。
    const int word_size = reg_manager->WordSize();
    const int formals_cnt = static_cast<int>(func_level->frame()->Formals()->size());
    for (int i = 0; i < formals_cnt + 1; i++) {
      (void)func_level->frame()->AllocLocal(true);
    }

    // 9. 翻译函数体
    TIGER_LOG("FunctionDec", "Translating body of function '%s'", funName.c_str());
    tr::ValAndTy *ret_val_ty = function->body_->Translate(venv, tenv, func_level, errormsg);
    TIGER_LOG("FunctionDec", "Finished translating body of function '%s'", funName.c_str());

    // 10. 处理返回值
    llvm::Value *result_val = ret_val_ty ? ret_val_ty->val_ : nullptr;
    
    if (result_ty->IsSameType(type::VoidTy::Instance())) {
      TIGER_LOG("FunctionDec", "Void function, returning void");
      // void函数，直接返回
      ir_builder->CreateRetVoid();
    } else {
      TIGER_LOG("FunctionDec", "Non-void function, returning value");
      // 非void函数，处理返回值
      if (result_val && result_val->getType() == llvm::Type::getInt1Ty(ir_builder->getContext())) {
        // 将bool类型扩展为int32
        result_val = ir_builder->CreateZExt(
            result_val, llvm::Type::getInt32Ty(ir_builder->getContext()));
      }
      
      llvm::Value *ret_val = result_val;
      // [右值]处理返回值
      ret_val = LoadRValue(ret_val_ty);

      ir_builder->CreateRet(ret_val);
    }

    tenv->EndScope();
    venv->EndScope();

    ir_builder->SetInsertPoint(current_bb);
  }
}

void VarDec::Translate(env::VEnvPtr venv, env::TEnvPtr tenv, tr::Level *level,
                       err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("VarDec", "Translate");
  // 1. 分配局部变量的 Access
  frame::Access *frame_access = level->frame()->AllocLocal(escape_);
  tr::Access *var_access = new tr::Access(level, frame_access);

  // 重要：TigerInstSelectPass 只根据 tiger.allocai 的 size 求和来决定函数栈帧大小。
  // 但局部变量（AllocLocal）并不会自动生成 allocai，因此可能出现“我们用 readsp+offset 写局部变量，
  // 但 pass 没给这个函数 sub 足够的 rsp 空间”，进而越界写到返回地址附近导致崩溃（bsearch/qsort 等）。
  //
  // 这里插入一个“占位”的 allocai（不使用返回值），只为了把 frame_size 增加一个 word。
  // offset 取 0 即可（不影响语义），size 固定 8（word size）。
  (void)ir_builder->CreateCall(tr::TigerIntrinsics[tr::TIGER_ALLOCAI],
                               {ir_builder->getInt64(8), ir_builder->getInt64(0)});
  
  // 2. 确定变量类型
  type::Ty *val_ty = nullptr;
  tr::ValAndTy *init_val_ty = init_->Translate(venv, tenv, level, errormsg);
  llvm::Value *init_val = init_val_ty->val_;
  if (typ_) {
    // 有类型声明：从类型环境查找
    val_ty = tenv->Look(typ_);
  } else {
    // 无类型声明：从初始化表达式推断类型
    val_ty = init_val_ty->ty_->ActualTy();
  }
  
  // 3. 获取变量的存储地址
  llvm::Value *rbp = ir_builder->CreateCall(tr::TigerIntrinsics[tr::TIGER_READSP], {});
  llvm::Value *var_addr = frame_access->ToLLVMVal(rbp);
  
  // 4. [右值]根据类型处理初始化值：IntTy 且是指针时需要加载值，其他类型直接存储指针
  init_val = LoadRValue(init_val_ty);
  ir_builder->CreateStore(init_val, var_addr);
  venv->Enter(var_, new env::VarEntry(var_access, val_ty));
}

type::Ty *NameTy::Translate(env::TEnvPtr tenv, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("NameTy", "Translate");
  type::Ty *ty = tenv->Look(name_);
  if (!ty) {
    return nullptr;
  }
  return ty;
}

type::Ty *RecordTy::Translate(env::TEnvPtr tenv,
                              err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("RecordTy", "Translate");
  type::FieldList *type_field_list = new type::FieldList();
  for (auto field : record_->GetList()) {
    type::Ty *field_type = tenv->Look(field->typ_);
    if (!field_type) {
      return nullptr;
    } else {
      type_field_list->Append(new type::Field{field->name_, field_type});
    }
  }
  return new type::RecordTy(type_field_list);
}

type::Ty *ArrayTy::Translate(env::TEnvPtr tenv, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("ArrayTy", "Translate");
  type::Ty *ty = tenv->Look(array_);
  if (!ty) {
    return nullptr;
  }
  return new type::ArrayTy(ty);
}

tr::ValAndTy *SimpleVar::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                   tr::Level *level,
                                   err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("SimpleVar", "Translate");
  env::EnvEntry *entry = venv->Look(sym_);

  auto var_entry = static_cast<env::VarEntry *>(entry);
  auto access_level = var_entry->access_->level_;
  auto frame_access = var_entry->access_->access_;

  // 获取当前函数的栈指针
  llvm::Value *cur_rbp = ir_builder->CreateCall(tr::TigerIntrinsics[tr::TIGER_READSP], {});

  // level up
  while (access_level != level) {
    // get rbp from static link
    frame::Access *static_link = level->frame()->Formals()->front();
    llvm::Value *static_link_addr = static_link->ToLLVMVal(cur_rbp);
    llvm::Value *static_link_ptr = ir_builder->CreateIntToPtr(static_link_addr, ir_builder->getPtrTy());
    cur_rbp = ir_builder->CreateLoad(ir_builder->getInt64Ty(), static_link_ptr);
    // level up
    level = level->parent();
  }

  // look up variable
  llvm::Value *var_addr = frame_access->ToLLVMVal(cur_rbp);
  llvm::Value *var_ptr = ir_builder->CreateIntToPtr(var_addr, ir_builder->getPtrTy());

  // return pointer to variable
  return new tr::ValAndTy(var_ptr, var_entry->ty_->ActualTy(), true);
}

tr::ValAndTy *FieldVar::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                  tr::Level *level,
                                  err::ErrorMsg *errormsg) const {
  tr::ValAndTy *var_val_ty = var_->Translate(venv, tenv, level, errormsg);
  
  type::RecordTy *record_ty = static_cast<type::RecordTy *>(var_val_ty->ty_->ActualTy());
  llvm::Value *record_ptr = var_val_ty->val_;
  record_ptr = ir_builder->CreateLoad(ir_builder->getPtrTy(), record_ptr);
  llvm::Value *field_ptr = record_ptr;

  // look up field
  auto fields = record_ty->fields_->GetList();
  int i = 0;
  for (auto field : fields) {
    if (field->name_ == sym_) {
      llvm::Value *offset = ir_builder->getInt64(i);
      llvm::Value *result_ptr = ir_builder->CreateGEP(ir_builder->getInt64Ty(), field_ptr, offset);
      return new tr::ValAndTy(result_ptr, field->ty_->ActualTy(), true);
    }
    i++;
  }
  return nullptr;
}

tr::ValAndTy *SubscriptVar::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                      tr::Level *level,
                                      err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("SubscriptVar", "Translate");
  // 1. 获取数组变量的值（指针）
  tr::ValAndTy *var_val_ty = var_->Translate(venv, tenv, level, errormsg);
  type::ArrayTy *array_ty = static_cast<type::ArrayTy *>(var_val_ty->ty_->ActualTy());
  llvm::Value *array_addr = var_val_ty->val_;
  llvm::Value *array_ptr = ir_builder->CreateLoad(ir_builder->getPtrTy(), array_addr);
  
  // 2. 获取下标值（整数索引）
  tr::ValAndTy *subscript_val_ty = subscript_->Translate(venv, tenv, level, errormsg);
  llvm::Value *index_val = subscript_val_ty->val_;
  index_val = LoadRValue(subscript_val_ty);
  index_val = ir_builder->CreateIntCast(index_val, ir_builder->getInt64Ty(), true);

  // 3. 获取数组元素类型
  llvm::Type *element_llvm_type = ir_builder->getInt64Ty();

  // 4. 计算元素地址：array_ptr + index * 8 (since all elements are stored as i64)
  llvm::Value *element_ptr = ir_builder->CreateGEP(
      ir_builder->getInt64Ty(),
      array_ptr,
      index_val
  );

  // 5. 根据数组元素的类型决定返回什么
  type::Ty *element_ty = array_ty->ty_->ActualTy();
  llvm::Value *result_val = element_ptr;

  return new tr::ValAndTy(element_ptr, element_ty, true);
}

tr::ValAndTy *VarExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("VarExp", "Translate");
  return var_->Translate(venv, tenv, level, errormsg);
}

tr::ValAndTy *NilExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("NilExp", "Translate");
  llvm::Value *nil_val = ir_builder->getInt64(0);
  return new tr::ValAndTy(nil_val, type::NilTy::Instance(), false);
}

tr::ValAndTy *IntExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("IntExp", "Translate");
  llvm::Value *int_val = ir_builder->getInt32(val_);
  return new tr::ValAndTy(int_val, type::IntTy::Instance(), false);
}

tr::ValAndTy *StringExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                   tr::Level *level,
                                   err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("StringExp", "Translate");
  llvm::Value *string_ptr = type::StringTy::CreateGlobalStringStructPtr(str_);
  return new tr::ValAndTy(string_ptr, type::StringTy::Instance(), false);
}

tr::ValAndTy *CallExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                 tr::Level *level,
                                 err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("CallExp", "Translate");
  env::EnvEntry *entry = venv->Look(func_);
  auto fun_entry = static_cast<env::FunEntry *>(entry);
  type::Ty *result_ty = fun_entry->result_;
  llvm::Function *func = fun_entry->func_;

  // 1. add static_link parameter
  std::vector<llvm::Value *> args;
  if (func->getLinkage() != llvm::Function::ExternalLinkage) {
    // 获取当前 level 和被调用函数的父 level
    tr::Level *current_level = level;
    tr::Level *callee_parent_level = fun_entry->level_->parent();
    
    // 从当前的栈指针开始
    llvm::Value *static_link = ir_builder->CreateCall(tr::TigerIntrinsics[tr::TIGER_READSP], {});
    
    // 遍历 parent level，直到找到匹配的 level
    while (current_level != callee_parent_level) {
      // 获取当前 level 的 static_link 地址
      frame::Access *static_link_access = current_level->frame()->Formals()->front();
      llvm::Value *static_link_addr = static_link_access->ToLLVMVal(static_link);
      llvm::Value *static_link_ptr = ir_builder->CreateIntToPtr(static_link_addr, ir_builder->getPtrTy());
      // 从地址加载 static_link 值（i64）
      static_link = ir_builder->CreateLoad(ir_builder->getInt64Ty(), static_link_ptr);
      // 向上移动到父级 level
      current_level = current_level->parent();
    }
    
    args.push_back(static_link);
  }
  
  // 2. 添加函数参数
  for (auto arg : args_->GetList()) {
    tr::ValAndTy *arg_val_ty = arg->Translate(venv, tenv, level, errormsg);
    llvm::Value *arg_val = arg_val_ty->val_;
    arg_val = LoadRValue(arg_val_ty);
    args.push_back(arg_val);
  }
  
  // 3. 调用函数
  llvm::Value *call_ret = ir_builder->CreateCall(func, args);
  
  TIGER_LOG("CallExp", "Function returned: %s", func_->Name().c_str());
  // 4. 处理返回值
  if (result_ty->IsSameType(type::VoidTy::Instance())) {
    return new tr::ValAndTy(nullptr, type::VoidTy::Instance(), false);
  }
  return new tr::ValAndTy(call_ret, result_ty->ActualTy(), false);
}

tr::ValAndTy *OpExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                               tr::Level *level,
                               err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("OpExp", "Translate");
  // 先翻译 left（所有操作都需要）
  tr::ValAndTy *left_val_ty = left_->Translate(venv, tenv, level, errormsg);
  llvm::Value *left_val = LoadRValue(left_val_ty);
  
  // Fixme: 对于 AND 和 OR，需要短路求值，特殊处理
  if (oper_ == absyn::AND_OP || oper_ == absyn::OR_OP) {
    // 获取当前函数和基本块
    llvm::Function *current_func = ir_builder->GetInsertBlock()->getParent();
    llvm::BasicBlock *current_bb = ir_builder->GetInsertBlock();

    llvm::Value *left_cond = tr::val_to_cond(left_val);
    
    // 创建基本块
    llvm::BasicBlock *right_bb = llvm::BasicBlock::Create(
        ir_builder->getContext(), "op_right", current_func);
    llvm::BasicBlock *result_bb = llvm::BasicBlock::Create(
        ir_builder->getContext(), "op_result", current_func);
    
    if (oper_ == absyn::AND_OP) {
      // AND: 如果 left 是 false，直接跳到 result_bb（返回 false/0）
      //      如果 left 是 true，跳到 right_bb（计算 right）
      ir_builder->CreateCondBr(left_cond, right_bb, result_bb);

      // right_bb: 计算 right 的值
      ir_builder->SetInsertPoint(right_bb);
      tr::ValAndTy *right_val_ty = right_->Translate(venv, tenv, level, errormsg);
      llvm::Value *right_val = right_val_ty->val_;
      right_val = LoadRValue(right_val_ty);
      // 将 right 的值转换为 i32
      if (right_val->getType() == ir_builder->getInt1Ty()) {
        right_val = ir_builder->CreateZExt(right_val, ir_builder->getInt32Ty());
      } else if (right_val->getType() != ir_builder->getInt32Ty()) {
        // 如果不是 i32，转换为 i32（用于 phi 节点）
        right_val = ir_builder->CreateIntCast(right_val, ir_builder->getInt32Ty(), true);
      }
      llvm::BasicBlock *end_right = ir_builder->GetInsertBlock();
      ir_builder->CreateBr(result_bb);
      
      // result_bb: 使用 phi 节点合并两个路径的值
      ir_builder->SetInsertPoint(result_bb);
      llvm::PHINode *phi = ir_builder->CreatePHI(ir_builder->getInt32Ty(), 2, "and_result");
      phi->addIncoming(ir_builder->getInt32(0), current_bb);  // left 是 false，返回 0
      phi->addIncoming(right_val, end_right);                  // left 是 true，返回 right 的值
      
      return new tr::ValAndTy(phi, type::IntTy::Instance(), false);
      
    } else if (oper_ == absyn::OR_OP) {
      // OR: 如果 left 是 true，直接跳到 result_bb（返回 true/1）
      //     如果 left 是 false，跳到 right_bb（计算 right）
      ir_builder->CreateCondBr(left_cond, result_bb, right_bb);

      // right_bb: 计算 right 的值
      ir_builder->SetInsertPoint(right_bb);
      tr::ValAndTy *right_val_ty = right_->Translate(venv, tenv, level, errormsg);
      llvm::Value *right_val = right_val_ty->val_;
      right_val = LoadRValue(right_val_ty);
      // 将 right 的值转换为 i32
      if (right_val->getType() == ir_builder->getInt1Ty()) {
        right_val = ir_builder->CreateZExt(right_val, ir_builder->getInt32Ty());
      } else if (right_val->getType() != ir_builder->getInt32Ty()) {
        right_val = ir_builder->CreateIntCast(right_val, ir_builder->getInt32Ty(), true);
      }
      llvm::BasicBlock *end_right = ir_builder->GetInsertBlock();
      ir_builder->CreateBr(result_bb);
      
      // result_bb: 使用 phi 节点合并两个路径的值
      ir_builder->SetInsertPoint(result_bb);
      llvm::PHINode *phi = ir_builder->CreatePHI(ir_builder->getInt32Ty(), 2, "or_result");
      // 将 left 的值转换为 i32
      llvm::Value *left_i32 = left_val;
      if (left_val->getType() == ir_builder->getInt1Ty()) {
        left_i32 = ir_builder->CreateZExt(left_val, ir_builder->getInt32Ty());
      } else if (left_val->getType() != ir_builder->getInt32Ty()) {
        left_i32 = ir_builder->CreateIntCast(left_val, ir_builder->getInt32Ty(), true);
      }
      // 如果 left 是 true，返回 1（非零值），否则返回 right 的值
      llvm::Value *left_true = ir_builder->getInt32(1);
      phi->addIncoming(left_true, current_bb);  // left 是 true，返回 1
      phi->addIncoming(right_val, end_right);     // left 是 false，返回 right 的值
      
      return new tr::ValAndTy(phi, type::IntTy::Instance(), false);
    }
  }
  
  // 其他操作：需要翻译 right
  tr::ValAndTy *right_val_ty = right_->Translate(venv, tenv, level, errormsg);
  llvm::Value *right_val = LoadRValue(right_val_ty);

  // 确保 left_val 和 right_val 的类型一致
  if (left_val->getType() != right_val->getType()) {
    if (left_val->getType() != ir_builder->getInt64Ty()) {
      if (left_val->getType()->isIntegerTy()) {
        left_val = ir_builder->CreateIntCast(left_val, ir_builder->getInt64Ty(), true);
      } else if (left_val->getType()->isPointerTy()) {
        left_val = ir_builder->CreatePtrToInt(left_val, ir_builder->getInt64Ty());
      }
    }
    if (right_val->getType() != ir_builder->getInt64Ty()) {
      if (right_val->getType()->isIntegerTy()) {
        right_val = ir_builder->CreateIntCast(right_val, ir_builder->getInt64Ty(), true);
      } else if (right_val->getType()->isPointerTy()) {
        right_val = ir_builder->CreatePtrToInt(right_val, ir_builder->getInt64Ty());
      }
    }
  }

  switch (oper_) {
    case absyn::PLUS_OP:
      return new tr::ValAndTy(ir_builder->CreateAdd(left_val, right_val), type::IntTy::Instance(), false);
    case absyn::MINUS_OP:
      return new tr::ValAndTy(ir_builder->CreateSub(left_val, right_val), type::IntTy::Instance(), false);
    case absyn::TIMES_OP:
      return new tr::ValAndTy(ir_builder->CreateMul(left_val, right_val), type::IntTy::Instance(), false);
    case absyn::DIVIDE_OP:
      return new tr::ValAndTy(ir_builder->CreateSDiv(left_val, right_val), type::IntTy::Instance(), false);
    case absyn::NEQ_OP:
      return new tr::ValAndTy(ir_builder->CreateICmpNE(left_val, right_val), type::IntTy::Instance(), false);
    case absyn::LT_OP:
      return new tr::ValAndTy(ir_builder->CreateICmpSLT(left_val, right_val), type::IntTy::Instance(), false);
    case absyn::LE_OP:
      return new tr::ValAndTy(ir_builder->CreateICmpSLE(left_val, right_val), type::IntTy::Instance(), false);
    case absyn::GT_OP:
      return new tr::ValAndTy(ir_builder->CreateICmpSGT(left_val, right_val), type::IntTy::Instance(), false);
    case absyn::GE_OP:
      return new tr::ValAndTy(ir_builder->CreateICmpSGE(left_val, right_val), type::IntTy::Instance(), false);
    case absyn::EQ_OP:
      if (right_val_ty->ty_->IsSameType(type::NilTy::Instance())) {
        // 处理 nil 的比较：统一转换为 i64 进行比较
        if (left_val->getType() != ir_builder->getInt64Ty()) {
          if (left_val->getType()->isIntegerTy()) {
            left_val = ir_builder->CreateIntCast(left_val, ir_builder->getInt64Ty(), true);
          } else if (left_val->getType()->isPointerTy()) {
            left_val = ir_builder->CreatePtrToInt(left_val, ir_builder->getInt64Ty());
          }
        }
        return new tr::ValAndTy(ir_builder->CreateICmpEQ(left_val, ir_builder->getInt64(0)), type::IntTy::Instance(), false);
      } else if (left_val_ty->ty_->IsSameType(type::StringTy::Instance()) && right_val_ty->ty_->IsSameType(type::StringTy::Instance())) {
        return new tr::ValAndTy(ir_builder->CreateCall(tr::TigerIntrinsics[tr::STRING_EQUAL], {left_val, right_val}), type::IntTy::Instance(), false);
      } else {
        return new tr::ValAndTy(ir_builder->CreateICmpEQ(left_val, right_val), type::IntTy::Instance(), false);
      }
    default:
      return nullptr;
  }
}

tr::ValAndTy *RecordExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                   tr::Level *level,
                                   err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("RecordExp", "Translate");
  type::Ty *ty = tenv->Look(typ_);
  type::RecordTy *record_ty = static_cast<type::RecordTy *>(ty->ActualTy());

  llvm::Value *record_size = ir_builder->getInt32(8 * record_ty->fields_->GetList().size());
  llvm::Value *record_address = ir_builder->CreateCall(tr::TigerIntrinsics[tr::ALLOC_RECORD], {record_size});
  llvm::Value *record_ptr = ir_builder->CreateIntToPtr(record_address, ir_builder->getPtrTy());

  std::vector<std::pair<llvm::Value *, llvm::Type *>> field_val_tys;
  size_t i = 0;
  for (auto efield : fields_->GetList()) {
    tr::ValAndTy *efield_val_ty = efield->exp_->Translate(venv, tenv, level, errormsg);
    llvm::Value* efield_val = efield_val_ty->val_;
    field_val_tys.push_back({efield_val_ty->val_, efield_val_ty->ty_->GetLLVMType()});

    efield_val = LoadRValue(efield_val_ty);

    // 使用字节偏移访问字段，每个字段 8 字节对齐
    llvm::Value *field_offset = ir_builder->getInt64(8 * i);
    llvm::Value* field_ptr = ir_builder->CreateGEP(ir_builder->getInt8Ty(), record_ptr, field_offset);

    ir_builder->CreateStore(efield_val, field_ptr);
    i++;
  }
  return new tr::ValAndTy(record_ptr, record_ty, false);
}

tr::ValAndTy *SeqExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("SeqExp", "Translate");
  tr::ValAndTy *last_val_ty = nullptr;
  for (auto exp : seq_->GetList()) {
    last_val_ty = exp->Translate(venv, tenv, level, errormsg);
  }
  return last_val_ty;
}

tr::ValAndTy *AssignExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                   tr::Level *level,
                                   err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("AssignExp", "Translate");
  tr::ValAndTy *var_val_ty = var_->Translate(venv, tenv, level, errormsg);
  tr::ValAndTy *exp_val_ty = exp_->Translate(venv, tenv, level, errormsg);

  llvm::Value *var_val = var_val_ty->val_;
  llvm::Value *exp_val = LoadRValue(exp_val_ty);
  type::Ty *var_ty = var_val_ty->ty_->ActualTy();

  if (var_val->getType()->isPointerTy()) {
    if (!var_ty->IsSameType(type::IntTy::Instance())) {

      if (exp_val->getType() != ir_builder->getInt64Ty()) {
        if (exp_val->getType()->isIntegerTy()) {
          exp_val = ir_builder->CreateIntCast(exp_val, ir_builder->getInt64Ty(), true);
        } else {
          exp_val = ir_builder->CreatePtrToInt(exp_val, ir_builder->getInt64Ty());
        }
      }
    }
  }

  ir_builder->CreateStore(exp_val, var_val);
  return new tr::ValAndTy(nullptr, type::VoidTy::Instance(), false);
}

tr::ValAndTy *IfExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                               tr::Level *level,
                               err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("IfExp", "Translate");
  llvm::Function *current_func = ir_builder->GetInsertBlock()->getParent();
  // 1. 创建基本块
  llvm::BasicBlock *test_bb = llvm::BasicBlock::Create(
      ir_builder->getContext(), "if_test", current_func);
  llvm::BasicBlock *then_bb = llvm::BasicBlock::Create(
      ir_builder->getContext(), "if_then", current_func);
  llvm::BasicBlock *next_bb = llvm::BasicBlock::Create(
      ir_builder->getContext(), "if_next", current_func);
  
  ir_builder->CreateBr(test_bb);
  ir_builder->SetInsertPoint(test_bb);
  // 2. 翻译条件表达式
  tr::ValAndTy *test_val_ty = test_->Translate(venv, tenv, level, errormsg);
  llvm::Value *test_val = LoadRValue(test_val_ty);
  
  llvm::Value *test_cond = tr::val_to_cond(test_val);
  
  if (elsee_) {
    llvm::BasicBlock *else_bb = llvm::BasicBlock::Create(
      ir_builder->getContext(), "if_else", current_func);
    // 根据条件分支
    ir_builder->CreateCondBr(test_cond, then_bb, else_bb);
    
    // 翻译 then 分支
    ir_builder->SetInsertPoint(then_bb);
    tr::ValAndTy *then_val_ty = then_->Translate(venv, tenv, level, errormsg);
    llvm::Value *then_val = then_val_ty ? LoadRValue(then_val_ty) : nullptr;
    llvm::BasicBlock *then_end = ir_builder->GetInsertBlock();
    // 检查 then 分支是否以终止指令结束（如 break 会跳转到循环退出）
    if (!then_end->getTerminator()) {
      ir_builder->CreateBr(next_bb);
    }
    
    // 翻译 else 分支
    ir_builder->SetInsertPoint(else_bb);
    tr::ValAndTy *else_val_ty = elsee_->Translate(venv, tenv, level, errormsg);
    llvm::Value *else_val = else_val_ty ? LoadRValue(else_val_ty) : nullptr;
    llvm::BasicBlock *else_end = ir_builder->GetInsertBlock();
    // 检查 else 分支是否以终止指令结束
    if (!else_end->getTerminator()) {
      ir_builder->CreateBr(next_bb);
    }
    
    // 合并基本块：使用 phi 节点合并两个分支的值
    ir_builder->SetInsertPoint(next_bb);
    if (then_val && else_val) {
      // 根据 Tiger 类型把 then/else 统一到正确的 LLVM 类型：
      // - int: i32
      // - 其它（record/array/string/nil 等）：ptr
      auto coerce_to_result_ty = [&](llvm::Value *v, type::Ty *ty) -> llvm::Value * {
        if (!v) return nullptr;
        ty = ty ? ty->ActualTy() : nullptr;
        if (ty && ty->IsSameType(type::IntTy::Instance())) {
          if (v->getType() == ir_builder->getInt32Ty()) return v;
          if (v->getType() == ir_builder->getInt1Ty())
            return ir_builder->CreateZExt(v, ir_builder->getInt32Ty());
          if (v->getType() == ir_builder->getInt64Ty())
            return ir_builder->CreateTrunc(v, ir_builder->getInt32Ty());
          if (v->getType()->isPointerTy()) {
            llvm::Value *as_i64 = ir_builder->CreatePtrToInt(v, ir_builder->getInt64Ty());
            return ir_builder->CreateTrunc(as_i64, ir_builder->getInt32Ty());
          }
          return v;
        }

        // void：不应该进到这里（then_val/else_val 都不为空）
        if (ty && ty->IsSameType(type::VoidTy::Instance())) return nullptr;

        // 指针类结果：统一成 ptr（nil 会以 0 表示，inttoptr 后就是 null）
        llvm::Type *ptr_ty = ir_builder->getPtrTy();
        if (v->getType() == ptr_ty || v->getType()->isPointerTy()) return v;
        if (v->getType() == ir_builder->getInt64Ty()) return ir_builder->CreateIntToPtr(v, ptr_ty);
        if (v->getType() == ir_builder->getInt32Ty()) {
          llvm::Value *z = ir_builder->CreateZExt(v, ir_builder->getInt64Ty());
          return ir_builder->CreateIntToPtr(z, ptr_ty);
        }
        if (v->getType() == ir_builder->getInt1Ty()) {
          llvm::Value *z = ir_builder->CreateZExt(v, ir_builder->getInt64Ty());
          return ir_builder->CreateIntToPtr(z, ptr_ty);
        }
        return v;
      };

      type::Ty *result_ty = then_val_ty ? then_val_ty->ty_->ActualTy() : nullptr;
      then_val = coerce_to_result_ty(then_val, result_ty);
      else_val = coerce_to_result_ty(else_val, result_ty);

      // 现在两个值的类型应该相同（或至少都能作为 phi 的 incoming）
      llvm::Type *phi_type = then_val->getType();
      llvm::PHINode *phi = ir_builder->CreatePHI(phi_type, 2, "if_result");
      phi->addIncoming(then_val, then_end);
      phi->addIncoming(else_val, else_end);
      return new tr::ValAndTy(phi, then_val_ty->ty_->ActualTy(), false);
    } else {
      // 没有返回值（void）
      return new tr::ValAndTy(nullptr, type::VoidTy::Instance(), false);
    }
  } else {
    // 没有 else 分支
    // 根据条件分支
    ir_builder->CreateCondBr(test_cond, then_bb, next_bb);
    
    // 翻译 then 分支
    ir_builder->SetInsertPoint(then_bb);
    tr::ValAndTy *then_val_ty = then_->Translate(venv, tenv, level, errormsg);
    llvm::BasicBlock *then_end = ir_builder->GetInsertBlock();
    // 检查 then 分支是否以终止指令结束（如 break 会跳转到循环退出）
    if (!then_end->getTerminator()) {
      ir_builder->CreateBr(next_bb);
    }
    
    ir_builder->SetInsertPoint(next_bb);
    return new tr::ValAndTy(nullptr, type::VoidTy::Instance(), false);
  }
}

tr::ValAndTy *WhileExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                  tr::Level *level,
                                  err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("WhileExp", "Translate");
  llvm::Function *current_func = ir_builder->GetInsertBlock()->getParent();
  
  // 1. 创建基本块：loop_bb (循环条件检查), body_bb (循环体), next_bb (循环后)
  llvm::BasicBlock *test_bb = llvm::BasicBlock::Create(
      ir_builder->getContext(), "while_test", current_func);
  llvm::BasicBlock *body_bb = llvm::BasicBlock::Create(
      ir_builder->getContext(), "while_body", current_func);
  llvm::BasicBlock *next_bb = llvm::BasicBlock::Create(
      ir_builder->getContext(), "while_next", current_func);
  
  // 保存旧的循环退出基本块，设置新的
  llvm::BasicBlock *old_loop_exit = tr::current_loop_exit_bb;
  tr::current_loop_exit_bb = next_bb;
  
  // 2. 跳转到循环条件检查
  ir_builder->CreateBr(test_bb);
  
  // 3. 循环条件检查
  ir_builder->SetInsertPoint(test_bb);
  tr::ValAndTy *test_val_ty = test_->Translate(venv, tenv, level, errormsg);
  llvm::Value *test_val = LoadRValue(test_val_ty);
  llvm::Value *test_cond = tr::val_to_cond(test_val);
  
  // 4. 根据条件分支：true -> body_bb, false -> next_bb
  ir_builder->CreateCondBr(test_cond, body_bb, next_bb);
  
  // 循环体
  ir_builder->SetInsertPoint(body_bb);
  tr::ValAndTy *body_val_ty = body_->Translate(venv, tenv, level, errormsg);
  
  // 检查循环体是否以终止指令结束（如 break 会跳转到循环退出）
  llvm::BasicBlock *body_end = ir_builder->GetInsertBlock();
  if (!body_end->getTerminator()) {
    // 循环体执行完后，跳回循环条件检查
    ir_builder->CreateBr(test_bb);
  }
  
  // 循环后
  ir_builder->SetInsertPoint(next_bb);
  // 恢复旧的循环退出基本块
  tr::current_loop_exit_bb = old_loop_exit;
  // while 表达式返回 void
  return new tr::ValAndTy(nullptr, type::VoidTy::Instance(), false);
}

tr::ValAndTy *ForExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  llvm::BasicBlock *current_bb = ir_builder->GetInsertBlock();
  if (!current_bb) {
    return new tr::ValAndTy(nullptr, type::VoidTy::Instance(), false);
  }
  llvm::Function *current_func = current_bb->getParent();
  
  // 1. 翻译下界和上界表达式
  tr::ValAndTy *lo_val_ty = lo_->Translate(venv, tenv, level, errormsg);
  tr::ValAndTy *hi_val_ty = hi_->Translate(venv, tenv, level, errormsg);
  llvm::Value *lo_val = LoadRValue(lo_val_ty);
  llvm::Value *hi_val = LoadRValue(hi_val_ty);
  
  // 2. 为循环变量分配存储空间
  frame::Access *var_access = level->frame()->AllocLocal(escape_);
  tr::Access *loop_var_access = new tr::Access(level, var_access);

  // 同 VarDec：为循环变量预留一个 word 的栈帧空间，避免 pass 计算 frame_size 不足导致越界写。
  (void)ir_builder->CreateCall(tr::TigerIntrinsics[tr::TIGER_ALLOCAI],
                               {ir_builder->getInt64(8), ir_builder->getInt64(0)});
  llvm::Value *rbp = ir_builder->CreateCall(tr::TigerIntrinsics[tr::TIGER_READSP], {});
  llvm::Value *var_addr = var_access->ToLLVMVal(rbp);
  
  // 3. 初始化循环变量为下界
  ir_builder->CreateStore(lo_val, var_addr);
  
  // 4. 创建基本块：test_bb (循环条件检查), body_bb (循环体), next_bb (循环后)
  llvm::BasicBlock *test_bb = llvm::BasicBlock::Create(
      ir_builder->getContext(), "for_test", current_func);
  llvm::BasicBlock *body_bb = llvm::BasicBlock::Create(
      ir_builder->getContext(), "for_body", current_func);
  llvm::BasicBlock *next_bb = llvm::BasicBlock::Create(
      ir_builder->getContext(), "for_next", current_func);
  
  // 保存旧的循环退出基本块，设置新的
  llvm::BasicBlock *old_loop_exit = tr::current_loop_exit_bb;
  tr::current_loop_exit_bb = next_bb;
  
  // 5. 将循环变量添加到环境（只读）
  venv->BeginScope();
  venv->Enter(var_, new env::VarEntry(loop_var_access, type::IntTy::Instance(), true));
  
  // 6. 跳转到循环条件检查
  ir_builder->CreateBr(test_bb);
  
  // 7. 循环条件检查：var <= hi
  ir_builder->SetInsertPoint(test_bb);
  llvm::Value *var_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), var_addr);
  llvm::Value *test_cond = ir_builder->CreateICmpSLE(var_val, hi_val);
  
  // 8. 根据条件分支：true -> body_bb, false -> next_bb
  ir_builder->CreateCondBr(test_cond, body_bb, next_bb);
  
  // 9. 循环体
  ir_builder->SetInsertPoint(body_bb);
  tr::ValAndTy *body_val_ty = body_->Translate(venv, tenv, level, errormsg);
  
  // 10. 创建递增块
  llvm::BasicBlock *increment_bb = llvm::BasicBlock::Create(
      ir_builder->getContext(), "for_increment", current_func);

  // 11. 处理循环体结束后的跳转：如果当前块没有终止指令，则跳转到递增块
  llvm::BasicBlock *body_end = ir_builder->GetInsertBlock();
  if (!body_end->getTerminator()) {
    ir_builder->CreateBr(increment_bb);
  }

  // 12. 在递增块中：递增循环变量并跳回测试块
  ir_builder->SetInsertPoint(increment_bb);
  llvm::Value *var_val_current = ir_builder->CreateLoad(ir_builder->getInt32Ty(), var_addr);
  llvm::Value *var_val_inc = ir_builder->CreateAdd(var_val_current, ir_builder->getInt32(1));
  ir_builder->CreateStore(var_val_inc, var_addr);
  ir_builder->CreateBr(test_bb);
  
  // 13. 循环后
  ir_builder->SetInsertPoint(next_bb);
  venv->EndScope();
  // 恢复旧的循环退出基本块
  tr::current_loop_exit_bb = old_loop_exit;
  
  // for 表达式返回 void
  return new tr::ValAndTy(nullptr, type::VoidTy::Instance(), false);
}

tr::ValAndTy *BreakExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                  tr::Level *level,
                                  err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("BreakExp", "Translate");
  if (tr::current_loop_exit_bb) {
    // 跳转到当前循环的退出基本块
    ir_builder->CreateBr(tr::current_loop_exit_bb);
  }
  return new tr::ValAndTy(nullptr, type::VoidTy::Instance(), false);
}

tr::ValAndTy *LetExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("LetExp", "Translate");
  venv->BeginScope();
  tenv->BeginScope();

  for (auto dec : decs_->GetList()) {
      dec->Translate(venv, tenv, level, errormsg);
  }
  tr::ValAndTy *body_val_ty = body_->Translate(venv, tenv, level, errormsg);

  venv->EndScope();
  tenv->EndScope();

  return body_val_ty;
}

tr::ValAndTy *ArrayExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                  tr::Level *level,
                                  err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("ArrayExp", "Translate");
  type::Ty *ty = tenv->Look(typ_);
  type::ArrayTy *array_ty = static_cast<type::ArrayTy *>(ty->ActualTy());

  tr::ValAndTy *size_val_ty = size_->Translate(venv, tenv, level, errormsg);
  llvm::Value *size_val = LoadRValue(size_val_ty);
  
  tr::ValAndTy *init_val_ty = init_->Translate(venv, tenv, level, errormsg);
  llvm::Value *init_val = LoadRValue(init_val_ty);

  if (init_val->getType() != ir_builder->getInt64Ty()) {
    if (init_val->getType()->isIntegerTy()) {
      init_val = ir_builder->CreateIntCast(init_val, ir_builder->getInt64Ty(), true);
    } else {
      init_val = ir_builder->CreatePtrToInt(init_val, ir_builder->getInt64Ty());
    }
  }

  // init_array(int size, long init) -> (i32, i64)
  llvm::Value *array_address = ir_builder->CreateCall(tr::TigerIntrinsics[tr::INIT_ARRAY], {size_val, init_val});
  llvm::Value *array_ptr = ir_builder->CreateIntToPtr(array_address, ir_builder->getPtrTy());

  return new tr::ValAndTy(array_ptr, array_ty, false);
}

tr::ValAndTy *VoidExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                 tr::Level *level,
                                 err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("VoidExp", "Translate");
  return new tr::ValAndTy(nullptr, type::VoidTy::Instance(), false);
}

} // namespace absyn

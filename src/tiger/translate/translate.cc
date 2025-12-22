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

#define IS_INT_PTR_TYPE(val_ty) (val_ty->val_ && val_ty->val_->getType()->isPointerTy() && typeid(*val_ty->ty_->ActualTy()) == typeid(type::IntTy))
llvm::Value* LoadIfAddr(tr::ValAndTy *val_ty) {
  llvm::Value *val = val_ty->val_;
  // 如果返回的是指针类型，说明它是一个存储地址
  if (val->getType()->isPointerTy()) {
      // 根据 Tiger 类型决定加载 32 位整数还是 64 位指针/整数
      if (val_ty->ty_->ActualTy()->IsSameType(type::IntTy::Instance())) {
          return ir_builder->CreateLoad(ir_builder->getInt32Ty(), val);
      } else {
          // 对于 Record, Array, Nil 统一加载为 64 位值
          return ir_builder->CreateLoad(ir_builder->getInt64Ty(), val);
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
    
    // 7. 使用tiger.allocai分配栈空间并存储静态链
    llvm::Value *static_link = &*arg_it;
    llvm::Value *static_link_ptr = ir_builder->CreateCall(
        tr::TigerIntrinsics[tr::TIGER_ALLOCAI],
        {ir_builder->getInt64(8), ir_builder->getInt64(current_offset)});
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
      if (ret_val_ty && IS_INT_PTR_TYPE(ret_val_ty)) {
        ret_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), ret_val);
      }
      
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
  
  // 2. 确定变量类型
  type::Ty *val_ty = nullptr;
  tr::ValAndTy *init_val_ty = init_->Translate(venv, tenv, level, errormsg);
  auto init_val = init_val_ty->val_;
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
  
  // 4. 根据类型处理初始化值：IntTy 且是指针时需要加载值，其他类型直接存储指针
  if (init_val_ty && IS_INT_PTR_TYPE(init_val_ty)) {
    init_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), init_val);
  }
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
  return new tr::ValAndTy(var_ptr, var_entry->ty_->ActualTy());
}

tr::ValAndTy *FieldVar::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                  tr::Level *level,
                                  err::ErrorMsg *errormsg) const {
  tr::ValAndTy *var_val_ty = var_->Translate(venv, tenv, level, errormsg);
  
  type::RecordTy *record_ty = static_cast<type::RecordTy *>(var_val_ty->ty_->ActualTy());
  llvm::Value *record_ptr = var_val_ty->val_;

  // 如果是数组访问的结果，val_ 已经是记录的指针，不需要额外加载
  // 如果是直接的记录变量，val_ 是指向记录指针的指针，需要加载
  if (typeid(*var_) != typeid(SubscriptVar) && record_ptr->getType() == ir_builder->getPtrTy()) {
    record_ptr = ir_builder->CreateLoad(ir_builder->getPtrTy(), record_ptr);
  }
  llvm::Value *field_ptr = record_ptr;

  // look up field
  auto fields = record_ty->fields_->GetList();
  int i = 0;
  for (auto field : fields) {
    if (field->name_ == sym_) {
      llvm::Value *offset = ir_builder->getInt64(i);
      llvm::Value *result_ptr = ir_builder->CreateGEP(ir_builder->getInt64Ty(), field_ptr, offset);
      return new tr::ValAndTy(result_ptr, field->ty_->ActualTy());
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
  if (subscript_val_ty && IS_INT_PTR_TYPE(subscript_val_ty)) {
    index_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), index_val);
  }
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

  if (!element_ty->IsSameType(type::IntTy::Instance())) {
    llvm::Value *element_i64 = ir_builder->CreateLoad(ir_builder->getInt64Ty(), element_ptr);
    result_val = ir_builder->CreateIntToPtr(element_i64, ir_builder->getPtrTy());
  }

  return new tr::ValAndTy(result_val, element_ty);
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
  return new tr::ValAndTy(nil_val, type::NilTy::Instance());
}

tr::ValAndTy *IntExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("IntExp", "Translate");
  llvm::Value *int_val = ir_builder->getInt32(val_);
  return new tr::ValAndTy(int_val, type::IntTy::Instance());
}

tr::ValAndTy *StringExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                   tr::Level *level,
                                   err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("StringExp", "Translate");
  llvm::Value *string_ptr = type::StringTy::CreateGlobalStringStructPtr(str_);
  return new tr::ValAndTy(string_ptr, type::StringTy::Instance());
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
    if (arg_val_ty && IS_INT_PTR_TYPE(arg_val_ty)) {
      arg_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), arg_val);
    }
    args.push_back(arg_val);
  }
  
  // 3. 调用函数
  llvm::Value *call_ret = ir_builder->CreateCall(func, args);
  
  TIGER_LOG("CallExp", "Function returned: %s", func_->Name().c_str());
  // 4. 处理返回值
  if (result_ty->IsSameType(type::VoidTy::Instance())) {
    return new tr::ValAndTy(nullptr, type::VoidTy::Instance());
  }
  return new tr::ValAndTy(call_ret, result_ty->ActualTy());
}

tr::ValAndTy *OpExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                               tr::Level *level,
                               err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("OpExp", "Translate");
  // 先翻译 left（所有操作都需要）
  tr::ValAndTy *left_val_ty = left_->Translate(venv, tenv, level, errormsg);
  llvm::Value *left_val = left_val_ty->val_;
  
  // 处理 left 的值（如果是指针，需要加载）
  if (left_val_ty && IS_INT_PTR_TYPE(left_val_ty)) {
    left_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), left_val);
  }
  
  // 对于 AND 和 OR，需要短路求值，特殊处理
  if (oper_ == absyn::AND_OP || oper_ == absyn::OR_OP) {
    // 获取当前函数和基本块
    llvm::Function *current_func = ir_builder->GetInsertBlock()->getParent();
    llvm::BasicBlock *current_bb = ir_builder->GetInsertBlock();
    
    // 将 left_val 转换为 i1 类型用于条件分支（如果是 i32，需要与 0 比较）
    llvm::Value *left_cond = left_val;
    // 临时禁用AND/OR中的比较
    left_cond = ir_builder->getInt1(true);
    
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
      if (right_val_ty && IS_INT_PTR_TYPE(right_val_ty)) {
    right_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), right_val);
  }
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
      
      return new tr::ValAndTy(phi, type::IntTy::Instance());
      
    } else if (oper_ == absyn::OR_OP) {
      // OR: 如果 left 是 true，直接跳到 result_bb（返回 true/1）
      //     如果 left 是 false，跳到 right_bb（计算 right）
      ir_builder->CreateCondBr(left_cond, result_bb, right_bb);

      // right_bb: 计算 right 的值
      ir_builder->SetInsertPoint(right_bb);
      tr::ValAndTy *right_val_ty = right_->Translate(venv, tenv, level, errormsg);
      llvm::Value *right_val = right_val_ty->val_;
      if (right_val_ty && IS_INT_PTR_TYPE(right_val_ty)) {
    right_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), right_val);
  }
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
      
      return new tr::ValAndTy(phi, type::IntTy::Instance());
    }
  }
  
  // 其他操作：需要翻译 right
  tr::ValAndTy *right_val_ty = right_->Translate(venv, tenv, level, errormsg);
  llvm::Value *right_val = right_val_ty->val_;
  if (right_val_ty && IS_INT_PTR_TYPE(right_val_ty)) {
    right_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), right_val);
  }

  // 确保 left_val 和 right_val 的类型一致（对于算术和比较操作）
  if (left_val->getType() != right_val->getType()) {
    // 统一为 i32 类型（Tiger 的整数类型）
    if (left_val->getType() != ir_builder->getInt32Ty()) {
      if (left_val->getType()->isIntegerTy()) {
        left_val = ir_builder->CreateIntCast(left_val, ir_builder->getInt32Ty(), true);
      } else if (left_val->getType()->isPointerTy()) {
        // 指针类型：转换为整数后比较（不应该出现在算术运算中）
        left_val = ir_builder->CreatePtrToInt(left_val, ir_builder->getInt32Ty());
      }
    }
    if (right_val->getType() != ir_builder->getInt32Ty()) {
      if (right_val->getType()->isIntegerTy()) {
        right_val = ir_builder->CreateIntCast(right_val, ir_builder->getInt32Ty(), true);
      } else if (right_val->getType()->isPointerTy()) {
        // 指针类型：转换为整数后比较（不应该出现在算术运算中）
        right_val = ir_builder->CreatePtrToInt(right_val, ir_builder->getInt32Ty());
      }
    }
  }

  switch (oper_) {
    case absyn::PLUS_OP:
      return new tr::ValAndTy(ir_builder->CreateAdd(left_val, right_val), type::IntTy::Instance());
    case absyn::MINUS_OP:
      return new tr::ValAndTy(ir_builder->CreateSub(left_val, right_val), type::IntTy::Instance());
    case absyn::TIMES_OP:
      return new tr::ValAndTy(ir_builder->CreateMul(left_val, right_val), type::IntTy::Instance());
    case absyn::DIVIDE_OP:
      return new tr::ValAndTy(ir_builder->CreateSDiv(left_val, right_val), type::IntTy::Instance());
    case absyn::NEQ_OP:
      return new tr::ValAndTy(ir_builder->CreateICmpNE(left_val, right_val), type::IntTy::Instance());
    case absyn::LT_OP:
      return new tr::ValAndTy(ir_builder->CreateICmpSLT(left_val, right_val), type::IntTy::Instance());
    case absyn::LE_OP:
      return new tr::ValAndTy(ir_builder->CreateICmpSLE(left_val, right_val), type::IntTy::Instance());
    case absyn::GT_OP:
      return new tr::ValAndTy(ir_builder->CreateICmpSGT(left_val, right_val), type::IntTy::Instance());
    case absyn::GE_OP:
      return new tr::ValAndTy(ir_builder->CreateICmpSGE(left_val, right_val), type::IntTy::Instance());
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
        return new tr::ValAndTy(ir_builder->CreateICmpEQ(left_val, ir_builder->getInt64(0)), type::IntTy::Instance());
      } else if (left_val_ty->ty_->IsSameType(type::StringTy::Instance()) && right_val_ty->ty_->IsSameType(type::StringTy::Instance())) {
        return new tr::ValAndTy(ir_builder->CreateCall(tr::TigerIntrinsics[tr::STRING_EQUAL], {left_val, right_val}), type::IntTy::Instance());
      } else {
        return new tr::ValAndTy(ir_builder->CreateICmpEQ(left_val, right_val), type::IntTy::Instance());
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

  llvm::Value *record_size = ir_builder->getInt64(8 * record_ty->fields_->GetList().size());
  llvm::Value *record_size_32 = ir_builder->CreateIntCast(record_size, ir_builder->getInt32Ty(), false);
  llvm::Value *record_address = ir_builder->CreateCall(tr::TigerIntrinsics[tr::ALLOC_RECORD], {record_size_32});
  llvm::Value *record_ptr = ir_builder->CreateIntToPtr(record_address, ir_builder->getPtrTy());

  std::vector<std::pair<llvm::Value *, llvm::Type *>> field_val_tys;
  size_t i = 0;
  for (auto efield : fields_->GetList()) {
    tr::ValAndTy *efield_val_ty = efield->exp_->Translate(venv, tenv, level, errormsg);
    llvm::Value* efield_val = efield_val_ty->val_;
    field_val_tys.push_back({efield_val_ty->val_, efield_val_ty->ty_->GetLLVMType()});

    if (efield_val_ty && IS_INT_PTR_TYPE(efield_val_ty)) {
      efield_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), efield_val);
    }

    // 使用字节偏移访问字段，每个字段 8 字节对齐
    llvm::Value *field_offset = ir_builder->getInt64(8 * i);
    llvm::Value* field_ptr = ir_builder->CreateGEP(ir_builder->getInt8Ty(), record_ptr, field_offset);

    ir_builder->CreateStore(efield_val, field_ptr);
    i++;
  }

  return new tr::ValAndTy(record_ptr, record_ty);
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
  llvm::Value *exp_val = LoadIfAddr(exp_val_ty);

  if (typeid(*var_) == typeid(SubscriptVar)) {
    // 赋值给数组元素：需要将 exp_val 转换为 i64
    // 如果 exp_val 是指针类型，使用 ptrtoint；如果是整数类型，使用 zext
    if (exp_val->getType() != ir_builder->getInt64Ty()) {
      if (exp_val->getType()->isIntegerTy()) {
        exp_val = ir_builder->CreateIntCast(exp_val, ir_builder->getInt64Ty(), true);
      } else {
        exp_val = ir_builder->CreatePtrToInt(exp_val, ir_builder->getInt64Ty());
      }
    }
  }

  ir_builder->CreateStore(exp_val, var_val);
  return new tr::ValAndTy(nullptr, type::VoidTy::Instance());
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
  llvm::Value *test_val = test_val_ty->val_;
  
  // 如果条件值是指针类型（IntTy 的指针），需要加载值
  if (test_val_ty && IS_INT_PTR_TYPE(test_val_ty)) {
    test_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), test_val);
  }
  
  llvm::Value *test_cond = tr::val_to_cond(test_val);
  
  if (elsee_) {
    llvm::BasicBlock *else_bb = llvm::BasicBlock::Create(
      ir_builder->getContext(), "if_else", current_func);
    // 根据条件分支
    ir_builder->CreateCondBr(test_cond, then_bb, else_bb);
    
    // 翻译 then 分支
    ir_builder->SetInsertPoint(then_bb);
    tr::ValAndTy *then_val_ty = then_->Translate(venv, tenv, level, errormsg);
    llvm::Value *then_val = then_val_ty ? then_val_ty->val_ : nullptr;
    if (then_val_ty && IS_INT_PTR_TYPE(then_val_ty)) {
      then_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), then_val);
    }
    llvm::BasicBlock *then_end = ir_builder->GetInsertBlock();
    // 检查 then 分支是否以终止指令结束（如 break 会跳转到循环退出）
    if (!then_end->getTerminator()) {
      ir_builder->CreateBr(next_bb);
    }
    
    // 翻译 else 分支
    ir_builder->SetInsertPoint(else_bb);
    tr::ValAndTy *else_val_ty = elsee_->Translate(venv, tenv, level, errormsg);
    llvm::Value *else_val = else_val_ty ? else_val_ty->val_ : nullptr;
    if (else_val_ty && IS_INT_PTR_TYPE(else_val_ty)) {
      else_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), else_val);
    }
    llvm::BasicBlock *else_end = ir_builder->GetInsertBlock();
    // 检查 else 分支是否以终止指令结束
    if (!else_end->getTerminator()) {
      ir_builder->CreateBr(next_bb);
    }
    
    // 合并基本块：使用 phi 节点合并两个分支的值
    ir_builder->SetInsertPoint(next_bb);
    if (then_val && else_val) {
      // 确定返回类型
      type::Ty *result_ty = then_val_ty ? then_val_ty->ty_->ActualTy() : type::VoidTy::Instance();
      
      // 确保两个值的类型相同：统一类型
      llvm::Type *then_type = then_val->getType();
      llvm::Type *else_type = else_val->getType();

      if (then_type != else_type) {
        // 如果 then_val 需要加载（实际值是指针且 Tiger 类型是 IntTy）
        then_val = LoadIfAddr(then_val_ty);
        then_type = then_val->getType();
        
        // 如果 else_val 需要加载（实际值是指针且 Tiger 类型是 IntTy）
        then_val = LoadIfAddr(else_val_ty);
        else_type = else_val->getType();
      }
      
      // 现在两个值的类型应该相同了
      llvm::Type *phi_type = then_val->getType();
      llvm::PHINode *phi = ir_builder->CreatePHI(phi_type, 2, "if_result");
      phi->addIncoming(then_val, then_end);
      phi->addIncoming(else_val, else_end);
      return new tr::ValAndTy(phi, result_ty);
    } else {
      // 没有返回值（void）
      return new tr::ValAndTy(nullptr, type::VoidTy::Instance());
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
    return new tr::ValAndTy(nullptr, type::VoidTy::Instance());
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
  llvm::Value *test_val = test_val_ty->val_;
  if (test_val_ty && IS_INT_PTR_TYPE(test_val_ty)) {
    test_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), test_val);
  }
  llvm::Value *test_cond = tr::val_to_cond(test_val);
  
  // 4. 根据条件分支：true -> body_bb, false -> next_bb
  ir_builder->CreateCondBr(test_cond, body_bb, next_bb);
  
  // 循环体
  ir_builder->SetInsertPoint(body_bb);
  tr::ValAndTy *body_val_ty = body_->Translate(venv, tenv, level, errormsg);
  // 循环体执行完后，跳回循环条件检查
  ir_builder->CreateBr(test_bb);
  
  // 循环后
  ir_builder->SetInsertPoint(next_bb);
  // 恢复旧的循环退出基本块
  tr::current_loop_exit_bb = old_loop_exit;
  // while 表达式返回 void
  return new tr::ValAndTy(nullptr, type::VoidTy::Instance());
}

tr::ValAndTy *ForExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  llvm::BasicBlock *current_bb = ir_builder->GetInsertBlock();
  if (!current_bb) {
    return new tr::ValAndTy(nullptr, type::VoidTy::Instance());
  }
  llvm::Function *current_func = current_bb->getParent();
  
  // 1. 翻译下界和上界表达式
  tr::ValAndTy *lo_val_ty = lo_->Translate(venv, tenv, level, errormsg);
  tr::ValAndTy *hi_val_ty = hi_->Translate(venv, tenv, level, errormsg);
  llvm::Value *lo_val = lo_val_ty->val_;
  llvm::Value *hi_val = hi_val_ty->val_;
  
  // 如果是指针类型，需要加载值
  if (lo_val_ty && IS_INT_PTR_TYPE(lo_val_ty)) {
    lo_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), lo_val);
  }
  if (hi_val_ty && IS_INT_PTR_TYPE(hi_val_ty)) {
    hi_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), hi_val);
  }
  
  // 2. 为循环变量分配存储空间
  frame::Access *var_access = level->frame()->AllocLocal(escape_);
  tr::Access *loop_var_access = new tr::Access(level, var_access);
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
  
  // 10. 递增循环变量：var := var + 1
  // 需要重新加载循环变量的当前值（因为 var_val 是在 test_bb 中定义的）
  llvm::Value *var_val_current = ir_builder->CreateLoad(ir_builder->getInt32Ty(), var_addr);
  llvm::Value *var_val_inc = ir_builder->CreateAdd(var_val_current, ir_builder->getInt32(1));
  ir_builder->CreateStore(var_val_inc, var_addr);
  
  // 11. 循环体执行完后，跳回循环条件检查
  ir_builder->CreateBr(test_bb);
  
  // 12. 循环后
  ir_builder->SetInsertPoint(next_bb);
  venv->EndScope();
  // 恢复旧的循环退出基本块
  tr::current_loop_exit_bb = old_loop_exit;
  
  // for 表达式返回 void
  return new tr::ValAndTy(nullptr, type::VoidTy::Instance());
}

tr::ValAndTy *BreakExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                  tr::Level *level,
                                  err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("BreakExp", "Translate");
  // 如果当前不在循环中，current_loop_exit_bb 为 nullptr
  // 这种情况下应该报错，但用户说忽略 type checking，所以这里简化处理
  if (tr::current_loop_exit_bb != nullptr) {
    // 跳转到当前循环的退出基本块
    ir_builder->CreateBr(tr::current_loop_exit_bb);
  }
  return new tr::ValAndTy(nullptr, type::VoidTy::Instance());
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
  llvm::Value *size_val = size_val_ty->val_;
  if (size_val_ty && IS_INT_PTR_TYPE(size_val_ty)) {
    size_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), size_val);
  }
  
  tr::ValAndTy *init_val_ty = init_->Translate(venv, tenv, level, errormsg);
  llvm::Value *init_val = init_val_ty->val_;
  if (init_val_ty && IS_INT_PTR_TYPE(init_val_ty)) {
    init_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), init_val);
  }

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
  return new tr::ValAndTy(array_ptr, array_ty);
}

tr::ValAndTy *VoidExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                 tr::Level *level,
                                 err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  TIGER_LOG("VoidExp", "Translate");
  return new tr::ValAndTy(nullptr, type::VoidTy::Instance());
}

} // namespace absyn

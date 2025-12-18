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

#define TIGER_LOG(node,msg) std::cerr << "[" << node << "]: " << msg << "\n";

namespace tr {

#define IS_INT_PTR_TYPE(ty) (ty->GetLLVMType()->isPointerTy() && ty->GetLLVMType()->getPointerElementType()->isIntegerTy())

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
  if (!root_ || !venv || !tenv || !level)
    throw std::invalid_argument("NULL pointer argument");
  return root_->Translate(venv, tenv, level, errormsg);
}

void TypeDec::Translate(env::VEnvPtr venv, env::TEnvPtr tenv, tr::Level *level,
                        err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  for (auto type : types_->GetList()) {
    type::Ty *ty = type->ty_->Translate(tenv, errormsg);
    tenv->Enter(type->name_, ty);
  }
  // Fixme: 实现递归定义处理
}

void FunctionDec::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                            tr::Level *level, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  // 保存当前基本块，用于后续恢复
  llvm::BasicBlock *current_bb = ir_builder->GetInsertBlock();

  for (auto function : functions_->GetList()) {
    tenv->BeginScope();
    venv->BeginScope();

    std::string funName = function->name_->Name();

    // 1. 创建函数类型和参数类型列表
    type::TyList *formal_tys = function->params_->MakeFormalTyList(tenv, errormsg);
    type::Ty *result_ty = function->result_ ? tenv->Look(function->result_) : type::VoidTy::Instance();
    
    // 2. 构建LLVM函数类型（只需要static_link参数）
    std::vector<llvm::Type *> formals_tys;
    formals_tys.push_back(ir_builder->getInt64Ty());  // static_link (唯一参数)
    for (auto param : function->params_->GetList()) {
      formals_tys.push_back(param->ty_->GetLLVMType());
    }

    llvm::FunctionType *func_type = llvm::FunctionType::get(
        result_ty->GetLLVMType(), formals_tys, false);
    // Tiger 定义的函数使用 InternalLinkage（private，只在本模块可见）
    llvm::Function *func = llvm::Function::Create(
        func_type, llvm::Function::InternalLinkage, funName, ir_module);

    // 3. 创建新Level和Frame
    std::list<bool> escaped_formals;
    escaped_formals.push_back(true);  // static_link (第一个参数)
    for (auto param : function->params_->GetList()) {
      escaped_formals.push_back(true);  // 函数参数都标记为逃逸
    }
    tr::Level *func_level = new tr::Level(
        frame::NewFrame(temp::LabelFactory::NamedLabel(funName), escaped_formals), 
        level);

    // 4. 创建FunEntry并保存func和func_type
    auto funcEntry = new env::FunEntry(func_level, formal_tys, result_ty, func_type, func);
    funcEntry->func_ = func;
    funcEntry->func_type_ = func_type;
    venv->Enter(function->name_, funcEntry);

    // 5. 创建函数入口基本块
    llvm::BasicBlock *entry_bb = llvm::BasicBlock::Create(
        ir_builder->getContext(), funName, func);
    ir_builder->SetInsertPoint(entry_bb);

    // 6. 处理函数参数（第一个参数是static_link）
    current_offset = 0;
    auto param_it = function->params_->GetList().begin();
    auto arg_it = func->arg_begin();
    auto frame_access_it = func_level->frame_->Formals()->begin();
    
    // 7. 使用tiger.allocai分配栈空间并存储静态链
    llvm::Value *static_link = &*arg_it;
    llvm::Value *static_link_ptr = ir_builder->CreateCall(
        TigerIntrinsics[TIGER_ALLOCAI],
        {ir_builder->getInt64(8), ir_builder->getInt64(current_offset)});
    ir_builder->CreateStore(static_link, static_link_ptr);

    // 跳过 static_link（第一个元素）
    ++arg_it;
    ++frame_access_it;
    ++param_it;
    current_offset += 8;

    while (arg_it != func->arg_end()) {
      // 先创建 VarEntry，使用 frame 中对应的 Access
      venv->Enter((*param_it)->name_, new env::VarEntry(
          new tr::Access(func_level, *frame_access_it),
          (*param_it)->ty_->Translate(tenv, errormsg)));
      
      // 然后分配栈空间并存储参数值
      llvm::Value *param_ptr = ir_builder->CreateCall(
          TigerIntrinsics[TIGER_ALLOCAI],
          {ir_builder->getInt64(8), ir_builder->getInt64(current_offset)});
      llvm::Value *param_val = &*llvm_param_it;
      ir_builder->CreateStore(param_val, param_ptr);
      
      ++param_it;
      ++llvm_param_it;
      ++frame_access_it;
      current_offset += 8;
    }

    // 9. 翻译函数体
    tr::ValAndTy *ret_val_ty = function->body_->Translate(venv, tenv, func_level, errormsg);

    // 10. 处理返回值
    llvm::Value *result_val = ret_val_ty ? ret_val_ty->val_ : nullptr;
    
    if (result_ty->IsSameType(type::VoidTy::Instance())) {
      // void函数，直接返回
      ir_builder->CreateRetVoid();
    } else {
      // 非void函数，处理返回值
      if (result_val && result_val->getType() == llvm::Type::getInt1Ty(ir_builder->getContext())) {
        // 将bool类型扩展为int32
        result_val = ir_builder->CreateZExt(
            result_val, llvm::Type::getInt32Ty(ir_builder->getContext()));
      }
      
      llvm::Value *ret_val = result_val;
      if (IS_INT_PTR_TYPE(result_ty)) {
        // 如果返回值是指针但不是结构体，需要加载其值
        ret_val = ir_builder->CreateLoad(
            ret_val->getType()->getPointerElementType(), ret_val);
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
  // 1. 分配局部变量的 Access
  frame::Access *frame_access = level->frame_->AllocLocal(escape_);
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
  llvm::Value *rbp = ir_builder->CreateCall(TigerIntrinsics[TIGER_READSP], {});
  llvm::Value *var_addr = frame_access->ToLLVMVal(rbp);
  
  // 4. 根据类型处理初始化值：IntTy 且是指针时需要加载值，其他类型直接存储指针
  if (IS_INT_PTR_TYPE(val_ty)) {
    init_val = ir_builder->CreateLoad(init_val->getType()->getPointerElementType(), init_val);
  }
  ir_builder->CreateStore(init_val, var_addr);
  venv->Enter(var_, new env::VarEntry(var_access, val_ty));
}

type::Ty *NameTy::Translate(env::TEnvPtr tenv, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  type::Ty *ty = tenv->Look(name_);
  if (!ty) {
    return nullptr;
  }
  return ty;
}

type::Ty *RecordTy::Translate(env::TEnvPtr tenv,
                              err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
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
  env::EnvEntry *entry = venv->Look(sym_);

  auto var_entry = static_cast<env::VarEntry *>(entry);
  auto access_level = var_entry->access_->level_;
  auto frame_access = var_entry->access_->access_;

  // level up
  llvm::Value *cur_rbp = ir_builder->CreateCall(TigerIntrinsics[TIGER_READSP], {});
  while (access_level != level) {
    // get rbp from static link
    frame::Access *static_link = level->frame_->Formals()->front();
    llvm::Value *static_link_addr = static_link->ToLLVMVal(cur_rbp);
    llvm::Value *static_link_ptr = ir_builder->CreateIntToPtr(static_link_addr, ir_builder->getPtrTy());
    cur_rbp = ir_builder->CreateLoad(ir_builder->getInt64Ty(), static_link_ptr);
    // level up
    level = level->parent_;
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
  /* TODO: Put your lab5 code here */
  tr::ValAndTy *var_val_ty = var_->Translate(venv, tenv, level, errormsg);
  type::RecordTy *record_ty = static_cast<type::RecordTy *>(var_val_ty->ty_->ActualTy());
  llvm::Value *record_addr = var_val_ty->val_;
  llvm::Value *record_ptr = ir_builder->CreateIntToPtr(record_addr, ir_builder->getPtrTy());
  llvm::Value *field_ptr = ir_builder->CreateLoad(record_ty->GetLLVMType()->getPointerElementType(), record_ptr);

  // look up field
  auto fields = record_ty->fields_->GetList();
  for (int i = 0; i < fields.size(); i++) {
    if (fields[i]->name_ == sym_) {
      llvm::Value *result_ptr = ir_builder->CreateStructGEP(record_ty->GetLLVMType()->getPointerElementType(), field_ptr, i);
      return new tr::ValAndTy(result_ptr, fields[i]->ty_);
    }
  }

  TIGER_LOG("FieldVar", "field %s not found", sym_->Name().data());
  return nullptr;
}

tr::ValAndTy *SubscriptVar::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                      tr::Level *level,
                                      err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  // 1. 获取数组变量的值（指针）
  tr::ValAndTy *var_val_ty = var_->Translate(venv, tenv, level, errormsg);
  type::ArrayTy *array_ty = static_cast<type::ArrayTy *>(var_val_ty->ty_->ActualTy());
  llvm::Value *array_ptr = var_val_ty->val_;
  
  // 2. 获取下标值（整数索引）
  tr::ValAndTy *subscript_val_ty = subscript_->Translate(venv, tenv, level, errormsg);
  llvm::Value *index_val = subscript_val_ty->val_;
  if (index_val->getType()->isPointerTy()) {
    index_val = ir_builder->CreateLoad(ir_builder->getInt32Ty(), index_val);
  }
  
  // 3. 获取数组元素类型
  llvm::Type *element_llvm_type = array_ptr->getType()->getPointerElementType();
  
  // 4. 计算元素地址：array_ptr + index * element_size
  llvm::Value *element_ptr = ir_builder->CreateGEP(
      element_llvm_type,
      array_ptr,
      index_val
  );
  
  return new tr::ValAndTy(element_ptr, array_ty->ty_->ActualTy());
}

tr::ValAndTy *VarExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  return var_->Translate(venv, tenv, level, errormsg);
}

tr::ValAndTy *NilExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  llvm::Value *nil_val = ir_builder->getInt64(0);
  return new tr::ValAndTy(nil_val, type::NilTy::Instance());
}

tr::ValAndTy *IntExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  llvm::Value *int_val = ir_builder->getInt32(val_);
  return new tr::ValAndTy(int_val, type::IntTy::Instance());
}

tr::ValAndTy *StringExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                   tr::Level *level,
                                   err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  // Fixme: 如何创建字符串
  llvm::Value *string_ptr = type::StringTy::CreateGlobalStringStructPtr(str_);
  return new tr::ValAndTy(string_ptr, type::StringTy::Instance());
}

tr::ValAndTy *CallExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                 tr::Level *level,
                                 err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  env::EnvEntry *entry = venv->Look(func_);
  auto fun_entry = static_cast<env::FunEntry *>(entry);
  type::Ty *result_ty = fun_entry->result_;
  llvm::Function *func = fun_entry->func_;

  // 1. add static_link parameter
  std::vector<llvm::Value *> args;
  if (fun_entry->level_ != nullptr) {
    llvm::Value *static_link = ir_builder->CreateCall(TigerIntrinsics[TIGER_READSP], {});
    args.push_back(static_link);
  }
  
  // 2. 添加函数参数
  for (auto arg : args_->GetList()) {
    tr::ValAndTy *arg_val_ty = arg->Translate(venv, tenv, level, errormsg);
    llvm::Value *arg_val = arg_val_ty->val_;
    // 对于 IntTy，如果是指针需要加载值
    if (IS_INT_PTR_TYPE(arg_val_ty->ty_)) {
      arg_val = ir_builder->CreateLoad(
          arg_val->getType()->getPointerElementType(), arg_val);
    }
    args.push_back(arg_val);
  }
  
  // 3. 调用函数
  llvm::Value *call_ret = ir_builder->CreateCall(func, args);
  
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
  // 先翻译 left（所有操作都需要）
  tr::ValAndTy *left_val_ty = left_->Translate(venv, tenv, level, errormsg);
  llvm::Value *left_val = left_val_ty->val_;
  
  // 处理 left 的值（如果是指针，需要加载）
  if (left_val->getType()->isPointerTy()) {
    left_val = ir_builder->CreateLoad(left_val->getType()->getPointerElementType(), left_val);
  }
  
  // 对于 AND 和 OR，需要短路求值，特殊处理
  if (oper_ == absyn::AND_OP || oper_ == absyn::OR_OP) {
    // 获取当前函数和基本块
    llvm::Function *current_func = ir_builder->GetInsertBlock()->getParent();
    llvm::BasicBlock *current_bb = ir_builder->GetInsertBlock();
    
    // 将 left_val 转换为 i1 类型用于条件分支（如果是 i32，需要与 0 比较）
    llvm::Value *left_cond = left_val;
    if (left_val->getType() == ir_builder->getInt32Ty()) {
      // i32 类型：与 0 比较，非零为 true
      left_cond = ir_builder->CreateICmpNE(left_val, ir_builder->getInt32(0));
    } else if (left_val->getType()->isPointerTy()) {
      // 指针类型：与 null 比较
      left_cond = ir_builder->CreateICmpNE(
          ir_builder->CreatePtrToInt(left_val, ir_builder->getInt64Ty()),
          ir_builder->getInt64(0));
    }
    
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
      if (right_val->getType()->isPointerTy()) {
        right_val = ir_builder->CreateLoad(
            right_val->getType()->getPointerElementType(), right_val);
      }
      // 将 right 的值转换为 i32
      if (right_val->getType() == ir_builder->getInt1Ty()) {
        right_val = ir_builder->CreateZExt(right_val, ir_builder->getInt32Ty());
      } else if (right_val->getType() != ir_builder->getInt32Ty()) {
        // 如果不是 i32，转换为 i32（用于 phi 节点）
        right_val = ir_builder->CreateIntCast(right_val, ir_builder->getInt32Ty(), true);
      }
      ir_builder->CreateBr(result_bb);
      
      // result_bb: 使用 phi 节点合并两个路径的值
      ir_builder->SetInsertPoint(result_bb);
      llvm::PHINode *phi = ir_builder->CreatePHI(ir_builder->getInt32Ty(), 2, "and_result");
      phi->addIncoming(ir_builder->getInt32(0), current_bb);  // left 是 false，返回 0
      phi->addIncoming(right_val, right_bb);                  // left 是 true，返回 right 的值
      
      return new tr::ValAndTy(phi, type::IntTy::Instance());
      
    } else if (oper_ == absyn::OR_OP) {
      // OR: 如果 left 是 true，直接跳到 result_bb（返回 true/1）
      //     如果 left 是 false，跳到 right_bb（计算 right）
      ir_builder->CreateCondBr(left_cond, result_bb, right_bb);
      
      // right_bb: 计算 right 的值
      ir_builder->SetInsertPoint(right_bb);
      tr::ValAndTy *right_val_ty = right_->Translate(venv, tenv, level, errormsg);
      llvm::Value *right_val = right_val_ty->val_;
      if (right_val->getType()->isPointerTy()) {
        right_val = ir_builder->CreateLoad(
            right_val->getType()->getPointerElementType(), right_val);
      }
      // 将 right 的值转换为 i32
      if (right_val->getType() == ir_builder->getInt1Ty()) {
        right_val = ir_builder->CreateZExt(right_val, ir_builder->getInt32Ty());
      } else if (right_val->getType() != ir_builder->getInt32Ty()) {
        right_val = ir_builder->CreateIntCast(right_val, ir_builder->getInt32Ty(), true);
      }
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
      phi->addIncoming(right_val, right_bb);     // left 是 false，返回 right 的值
      
      return new tr::ValAndTy(phi, type::IntTy::Instance());
    }
  }
  
  // 其他操作：需要翻译 right
  tr::ValAndTy *right_val_ty = right_->Translate(venv, tenv, level, errormsg);
  llvm::Value *right_val = right_val_ty->val_;
  if (right_val->getType()->isPointerTy()) {
    right_val = ir_builder->CreateLoad(right_val->getType()->getPointerElementType(), right_val);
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
      return new tr::ValAndTy(ir_builder->CreateICmpLT(left_val, right_val), type::IntTy::Instance());
    case absyn::LE_OP:
      return new tr::ValAndTy(ir_builder->CreateICmpLE(left_val, right_val), type::IntTy::Instance());
    case absyn::GT_OP:
      return new tr::ValAndTy(ir_builder->CreateICmpGT(left_val, right_val), type::IntTy::Instance());
    case absyn::GE_OP:
      return new tr::ValAndTy(ir_builder->CreateICmpGE(left_val, right_val), type::IntTy::Instance());
    case absyn::EQ_OP:
      if (left_val_ty->ty_->IsSameType(type::NilTy::Instance()) || right_val_ty->ty_->IsSameType(type::NilTy::Instance())) {
        // Fixme: 如何处理 nil 的比较
        return new tr::ValAndTy(ir_builder->CreateICmpEQ(left_val, right_val), type::IntTy::Instance());
      } else if (left_val_ty->ty_->IsSameType(type::StringTy::Instance()) && right_val_ty->ty_->IsSameType(type::StringTy::Instance())) {
        return new tr::ValAndTy(ir_builder->CreateCall(TigerIntrinsics[STRING_EQUAL], {left_val, right_val}), type::IntTy::Instance());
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
  type::Ty *ty = tenv->Look(typ_);
  type::RecordTy *record_ty = static_cast<type::RecordTy *>(ty);

  llvm::Value *record_size = llvm::ConstantInt::get(ir_builder->getInt32Ty(), 8 * record_ty->fields_->GetList().size());
  llvm::Value *record_address = ir_builder->CreateCall(TigerIntrinsics[ALLOC_RECORD], {record_size});
  llvm::Value *record_ptr = ir_builder->CreateIntToPtr(record_addr, ir_builder->getPtrTy());

  std::vector<std::pair<llvm::Value *, llvm::Type *>> field_val_tys;
  for (size_t i = 0; i < fields_->GetList().size(); i++) {
    auto efield = fields_->GetList()[i];
    tr::ValAndTy *efield_val_ty = efield->exp_->Translate(venv, tenv, level, errormsg);
    llvm::Value* efield_val = efield_val_ty->val_;
    field_val_tys.push_back({efield_val_ty->val_, efield_val_ty->ty_->GetLLVMType()});

    if (efield_val->getType()->isPointerTy()) {
      efield_val = ir_builder->CreateLoad(efield_val->getType()->getPointerElementType(), efield_val);
    }

    llvm::Value* field_ptr = ir_builder->CreateStructGEP(record_ty->GetLLVMType()->getPointerElementType(), record_ptr, i);

    ir_builder->CreateStore(efield_val, field_ptr);
  }

  llvm::Value* sp = ir_builder->CreateCall(TigerIntrinsics[TIGER_READSP], {});
  // Fixme: How to locate stack offset
  llvm::Value* offset = llvm::ConstantInt::get(ir_builder->getInt32Ty(), level->frame_->offset_);
  llvm::Value* record_sp = ir_builder->CreateAdd(sp, offset);
  ir_builder->CreateStore(record_sp, ir_builder->CreateStructGEP(record_ty->GetLLVMType()->getPointerElementType(), record_ptr, 0));
  return new tr::ValAndTy(record_ptr, record_ty);
}

tr::ValAndTy *SeqExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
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
  tr::ValAndTy *var_val_ty = var_->Translate(venv, tenv, level, errormsg);
  tr::ValAndTy *exp_val_ty = exp_->Translate(venv, tenv, level, errormsg);

  llvm::Value *var_val = var_val_ty->val_;
  llvm::Value *exp_val = exp_val_ty->val_;
  if (exp_val->getType()->isPointerTy()) {
    exp_val = ir_builder->CreateLoad(exp_val->getType()->getPointerElementType(), exp_val);
  }

  ir_builder->CreateStore(exp_val, var_val);
  return new tr::ValAndTy(nullptr, type::VoidTy::Instance());
}

tr::ValAndTy *IfExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                               tr::Level *level,
                               err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
}

tr::ValAndTy *WhileExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                  tr::Level *level,
                                  err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
}

tr::ValAndTy *ForExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
}

tr::ValAndTy *BreakExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                  tr::Level *level,
                                  err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  return new tr::ValAndTy(nullptr, type::VoidTy::Instance());
}

tr::ValAndTy *LetExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                tr::Level *level,
                                err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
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
  type::Ty *ty = tenv->Look(typ_);
  type::ArrayTy *array_ty = static_cast<type::ArrayTy *>(ty);

  tr::ValAndTy *size_val_ty = size_->Translate(venv, tenv, level, errormsg);
  llvm::Value *size_val_ptr = size_val_ty->val_;
  llvm::Value *size_val = nullptr;
  if (size_val_ptr->getType()->isPointerTy()) {
    size_val = ir_builder->CreateLoad(ir_builder->getInt64Ty(), size_val_ptr);
  }

  tr::ValAndTy *init_val_ty = init_->Translate(venv, tenv, level, errormsg);
  llvm::Value *init_val_ptr = init_val_ty->val_;
  llvm::Value *init_val = nullptr;
  if (init_val_ptr->getType()->isPointerTy()) {
    init_val = ir_builder->CreateLoad(init_val_ptr->getType()->getPointerElementType(), init_val_ptr);
  }

  llvm::Value *array_address = ir_builder->CreateCall(TigerIntrinsics[INIT_ARRAY], {size_value, init_val});
  llvm::Value *array_ptr = ir_builder->CreateIntToPtr(array_address, ir_builder->getPtrTy());
  return new tr::ValAndTy(array_ptr, array_ty);
}

tr::ValAndTy *VoidExp::Translate(env::VEnvPtr venv, env::TEnvPtr tenv,
                                 tr::Level *level,
                                 err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab5 code here */
  return new tr::ValAndTy(nullptr, type::VoidTy::Instance());
}

} // namespace absyn

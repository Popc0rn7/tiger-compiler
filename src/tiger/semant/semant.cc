#include "tiger/semant/semant.h"
#include "tiger/absyn/absyn.h"

namespace absyn {

void AbsynTree::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                           err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  root_->SemAnalyze(venv, tenv, 0, errormsg);
}

type::Ty *SimpleVar::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                                int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  env::EnvEntry *entry = venv->Look(sym_);
  if (entry && typeid(*entry) == typeid(env::VarEntry)) {
      return (static_cast<env::VarEntry *>(entry))->ty_->ActualTy();
  } else {
      errormsg->Error(loc_, "undefined variable %s", sym_->Name().data());
  }
  return type::IntTy::Instance();
}

type::Ty *FieldVar::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                               int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  type::Ty *ty = var_->SemAnalyze(venv, tenv, labelcount, errormsg);
  if (!ty) {
    errormsg->Error(loc_, "undefined variable");
    return type::IntTy::Instance();
  }
  type::Ty *var_ty = ty->ActualTy();
  if (typeid(*var_ty) != typeid(type::RecordTy)) {
    errormsg->Error(loc_, "record type required");
    return type::IntTy::Instance();
  }

  std::list<type::Field *> fields = static_cast<type::RecordTy *>(var_ty)->fields_->GetList();
  for (type::Field *field : fields) {
    if (field->name_ == sym_) {
      return field->ty_;
    }
  }
  
  errormsg->Error(loc_, "undefined field %s", sym_->Name().data());
  return type::IntTy::Instance();
}

type::Ty *SubscriptVar::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                                   int labelcount,
                                   err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  type::Ty *ty = var_->SemAnalyze(venv, tenv, labelcount, errormsg);
  if (!ty) {
    errormsg->Error(loc_, "undefined variable");
    return type::IntTy::Instance();
  }
  type::Ty *var_ty = ty->ActualTy();
  if (typeid(*var_ty) != typeid(type::ArrayTy)) {
    errormsg->Error(loc_, "array type required");
    return type::IntTy::Instance();
  }

  type::Ty *exp_ty = subscript_->SemAnalyze(venv, tenv, labelcount, errormsg);
  if (typeid(*exp_ty) != typeid(type::IntTy)) {
    errormsg->Error(loc_, "integer required");
  }

  return static_cast<type::ArrayTy *>(var_ty)->ty_;
}

type::Ty *VarExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                             int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  type::Ty *ty = var_->SemAnalyze(venv, tenv, labelcount, errormsg);
  return ty;
}

type::Ty *NilExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                             int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  return type::NilTy::Instance();
}

type::Ty *IntExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                             int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  return type::IntTy::Instance();
}

type::Ty *StringExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                                int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  return type::StringTy::Instance();
}

type::Ty *CallExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                              int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  env::EnvEntry *func_entry = venv->Look(func_);
  if (!func_entry || typeid(*func_entry) != typeid(env::FunEntry)) {
    errormsg->Error(loc_, "undefined function %s", func_->Name().data());
    return type::VoidTy::Instance();
  }

  std::list<Exp *> args_list = args_->GetList();
  std::list<type::Ty *> formal_list = static_cast<env::FunEntry *>(func_entry)->formals_->GetList();
  if (args_list.size() != formal_list.size()) {
    errormsg->Error(loc_, "number of arguments mismatch");
    return type::VoidTy::Instance();
  }
  auto arg_it = args_list.begin();
  auto formal_it = formal_list.begin();
  for (; arg_it != args_list.end(); arg_it++, formal_it++) {
    type::Ty *arg_ty = (*arg_it)->SemAnalyze(venv, tenv, labelcount, errormsg);
    if (!arg_ty) {
      errormsg->Error((*arg_it)->loc_, "undefined variable");
      return type::VoidTy::Instance();
    }

    type::Ty *formal_ty = (*formal_it)->ActualTy();
    if (typeid(*arg_ty) != typeid(*formal_ty)) {
      errormsg->Error((*arg_it)->loc_, "para type mismatch");
    }
  }
  return static_cast<env::FunEntry *>(func_entry)->result_;
}

type::Ty *OpExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                            int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  // Fixme
  type::Ty *left_ty = left_->SemAnalyze(venv, tenv, labelcount, errormsg)->ActualTy();
  type::Ty *right_ty=right_->SemAnalyze(venv, tenv, labelcount, errormsg)->ActualTy();

  if (oper_ == absyn::PLUS_OP || oper_ == absyn::MINUS_OP || oper_ == absyn::TIMES_OP || oper_ == absyn::DIVIDE_OP) {
      
    if (typeid(*left_ty) != typeid(type::IntTy)) {
    errormsg->Error(left_->loc_,"integer required");
    }
    if (typeid(*right_ty) != typeid(type::IntTy)) {
    errormsg->Error(right_->loc_,"integer required");
    }
    return type::IntTy::Instance();
  }
  else {
    if (typeid(*left_ty) != typeid(*right_ty)) {
      errormsg->Error(loc_, "incompatible types");
      return type::IntTy::Instance();
    }
    return left_ty;
  }
}

type::Ty *RecordExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                                int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  type::Ty *ty = tenv->Look(typ_);
  if (!ty) {
    errormsg->Error(loc_, "type %s not defined", typ_->Name().data());
    return type::VoidTy::Instance();
  }
  
  return static_cast<type::RecordTy *>(ty)->ActualTy();
}

type::Ty *SeqExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                             int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  type::Ty *lastTy = nullptr;
  std::list<Exp *> exp_list = seq_->GetList();

  for (Exp *exp : exp_list) {
    lastTy = exp->SemAnalyze(venv, tenv, labelcount, errormsg);
  }
  if (!lastTy) {
    errormsg->Error(loc_, "empty sequence");
  }
  return lastTy;
}

type::Ty *AssignExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                                int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  type::Ty *var_ty = var_->SemAnalyze(venv, tenv, labelcount, errormsg);
  type::Ty *exp_ty = exp_->SemAnalyze(venv, tenv, labelcount, errormsg);
  if (!var_ty || !exp_ty) {
    errormsg->Error(var_->loc_, "undefined variable");
  }
  if (typeid(*var_ty) != typeid(*exp_ty)) {
    errormsg->Error(var_->loc_, "incompatible types");
  }

  return type::VoidTy::Instance();
}

type::Ty *IfExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                            int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  type::Ty *test_ty = test_->SemAnalyze(venv, tenv, labelcount, errormsg);
  if (typeid(*test_ty) != typeid(type::IntTy)) {
    errormsg->Error(test_->loc_, "integer required");
  }

  type::Ty *then_ty = then_->SemAnalyze(venv, tenv, labelcount, errormsg);
  if (elsee_) {
    type::Ty *elsee_ty = elsee_->SemAnalyze(venv, tenv, labelcount, errormsg);
    if (typeid(*elsee_ty) != typeid(*then_ty)) {
      errormsg->Error(elsee_->loc_, "incompatible types");
    }
  }

  return then_ty;
}

type::Ty *WhileExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                               int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  type::Ty *test_ty = test_->SemAnalyze(venv, tenv, labelcount, errormsg);
  if (typeid(*test_ty) != typeid(type::IntTy)) {
    errormsg->Error(test_->loc_, "integer required");
  }

  type::Ty *body_ty = body_->SemAnalyze(venv, tenv, labelcount, errormsg);
  if (typeid(*body_ty) != typeid(type::VoidTy)) {
    errormsg->Error(body_->loc_, "while body must produce no value");
  }

  return type::VoidTy::Instance();
}

type::Ty *ForExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                             int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  type::Ty *lo_ty = lo_->SemAnalyze(venv, tenv, labelcount, errormsg);
  type::Ty *hi_ty = hi_->SemAnalyze(venv, tenv, labelcount, errormsg);
  if (typeid(*lo_ty) != typeid(type::IntTy)) {
    errormsg->Error(lo_->loc_, "integer required");
  }
  if (typeid(*hi_ty) != typeid(type::IntTy)) {
    errormsg->Error(hi_->loc_, "integer required");
  }
  
  venv->BeginScope();
  venv->Enter(var_, new env::VarEntry(type::IntTy::Instance(), true));
  type::Ty *body_ty = body_->SemAnalyze(venv, tenv, labelcount + 1, errormsg);
  if (typeid(*body_ty) != typeid(type::VoidTy)) {
    errormsg->Error(body_->loc_, "void type required");
  }
  venv->EndScope();

  return type::VoidTy::Instance();
}

type::Ty *BreakExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                               int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  if (labelcount == 0) {
    errormsg->Error(loc_, "break statement not in loop");
  }
  return type::VoidTy::Instance();
}

type::Ty *LetExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                             int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  venv->BeginScope();
  tenv->BeginScope();
  for (Dec *dec : decs_->GetList())
      dec->SemAnalyze(venv, tenv, labelcount, errormsg);

  type::Ty *result;
  if (!body_) 
      result = type::VoidTy::Instance();
  else 
      result = body_->SemAnalyze(venv, tenv, labelcount, errormsg);
 
  tenv->EndScope();
  venv->EndScope();
  return result;
}

type::Ty *ArrayExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                               int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  type::Ty *ty = tenv->Look(typ_);
  if (!ty) {
    errormsg->Error(loc_, "type %s not defined", typ_->Name().data());
    return type::VoidTy::Instance();
  }
  type::Ty *actual_ty = ty->ActualTy();
  if (typeid(*actual_ty) != typeid(type::ArrayTy)) {
    errormsg->Error(loc_, "array type required");
    return type::VoidTy::Instance();
  }

  type::Ty *size_ty = size_->SemAnalyze(venv, tenv, labelcount, errormsg);
  type::Ty *init_ty = init_->SemAnalyze(venv, tenv, labelcount, errormsg);

  if (typeid(*size_ty) != typeid(type::IntTy)) {
    errormsg->Error(size_->loc_, "integer required");
  }
  type::ArrayTy *array_ty = static_cast<type::ArrayTy *>(actual_ty);
  if (typeid(*init_ty) != typeid(*(array_ty->ty_))) {
    errormsg->Error(init_->loc_, "type mismatch");
  }
  return array_ty;
}

type::Ty *VoidExp::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                              int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  return type::VoidTy::Instance();
}

void FunctionDec::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv,
                             int labelcount, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  std::list<FunDec *> function_list = functions_->GetList();
  // declare func first to avoid recursive definition
  for (FunDec *function : function_list) {
    env::EnvEntry *name_entry = venv->Look(function->name_);
    if (name_entry && typeid(*name_entry) == typeid(env::FunEntry)) {
      errormsg->Error(function->loc_, "function %s already defined", function->name_->Name().data());
      continue;
    }
    
    absyn::FieldList *params = function->params_;
    type::TyList *formals = params->MakeFormalTyList(tenv, errormsg);

    type::Ty *result_ty = function->result_ ? tenv->Look(function->result_) : type::VoidTy::Instance();
    venv->Enter(function->name_, new env::FunEntry(formals, result_ty));
  }

  for (FunDec *function : function_list) {
    env::EnvEntry *name_entry = venv->Look(function->name_);
    if (!name_entry || typeid(*name_entry) != typeid(env::FunEntry)) {
      continue;
    }

    venv->BeginScope();

    absyn::FieldList *params = function->params_;
    std::list<type::Ty *> formal_list = static_cast<env::FunEntry *>(name_entry)->formals_->GetList();
    std::list<absyn::Field *> param_list = params->GetList();
    if (formal_list.size() != param_list.size()) {
      errormsg->Error(function->loc_, "number of parameters mismatch");
      venv->EndScope();
      continue;
    }
    auto formal_it = formal_list.begin();
    auto param_it = param_list.begin();
    for (; formal_it != formal_list.end(); formal_it++, param_it++) {
      venv->Enter((*param_it)->name_, new env::VarEntry((*formal_it)->ActualTy()));
    }

    type::Ty *result_ty = function->body_->SemAnalyze(venv, tenv, labelcount, errormsg);
    type::Ty *expected_result = static_cast<env::FunEntry *>(name_entry)->result_;
    if (typeid(*result_ty) != typeid(*expected_result)) {
      errormsg->Error(function->loc_, "incompatible return type");
    }
    venv->EndScope();
  }
}

void VarDec::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv, int labelcount,
                        err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  type::Ty *init_ty = init_->SemAnalyze(venv, tenv, labelcount, errormsg);
  type::Ty *ty = tenv->Look(typ_);

  if (ty && typeid(*ty) != typeid(init_ty)) {
    errormsg->Error(loc_, "incompatible variable type");
  }

  venv->Enter(var_, new env::VarEntry(init_ty));
}

void TypeDec::SemAnalyze(env::VEnvPtr venv, env::TEnvPtr tenv, int labelcount,
                         err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  // Fixme: recursive type definition
  std::list<NameAndTy *> name_and_ty_list_ = types_->GetList();
  for (NameAndTy *name_and_ty : name_and_ty_list_) {
    type::Ty *ty = name_and_ty->ty_->SemAnalyze(tenv, errormsg);
    tenv->Enter(name_and_ty->name_, ty);
  }
}

type::Ty *NameTy::SemAnalyze(env::TEnvPtr tenv, err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  type::Ty *ty = tenv->Look(name_);
  if (!ty) {
    errormsg->Error(loc_, "type %s not defined", name_->Name().data());
    return type::IntTy::Instance();
  }
  return new type::NameTy(name_, ty);
}

type::Ty *RecordTy::SemAnalyze(env::TEnvPtr tenv,
                               err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  std::list<Field *> field_list = record_->GetList();
  // transfer to type
  type::FieldList *type_field_list = new type::FieldList();
  for (Field *field : field_list) {
    type::Ty *field_type = tenv->Look(field->typ_);
    if (!field_type) {
      errormsg->Error(field->loc_, "type %s not defined", field->typ_->Name().data());
    } else {
      type_field_list->Append(new type::Field{field->name_, field_type});
    }
  }
  return new type::RecordTy(type_field_list);
}

type::Ty *ArrayTy::SemAnalyze(env::TEnvPtr tenv,
                              err::ErrorMsg *errormsg) const {
  /* TODO: Put your lab4 code here */
  type::Ty *ty = tenv->Look(array_);
  if (!ty) {
    errormsg->Error(loc_, "type %s not defined", array_->Name().data());
    return new type::ArrayTy{type::IntTy::Instance()};
  }
  return new type::ArrayTy{ty->ActualTy()};
}

} // namespace absyn

namespace sem {

void ProgSem::SemAnalyze() {
  FillBaseVEnv();
  FillBaseTEnv();
  absyn_tree_->SemAnalyze(venv_.get(), tenv_.get(), &errormsg_);
}

} // namespace sem

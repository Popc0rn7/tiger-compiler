#include <iostream>

#include "slp.h"

int max(int a, int b) { return a > b ? a : b; }

namespace absyn {
int absyn::CompoundStm::MaxArgs() const {
  return max(stm1->MaxArgs(), stm2->MaxArgs());
}

Table *absyn::CompoundStm::Interp(Table *t) const {
  Table *t1 = stm1->Interp(t);
  return stm2->Interp(t1);
}

int absyn::AssignStm::MaxArgs() const {
  return exp->MaxArgs();
}

Table *absyn::AssignStm::Interp(Table *t) const {
  IntAndTable *it = exp->Interp(t);
  return it->t->Update(id, it->i);
}

int absyn::PrintStm::MaxArgs() const {
  return max(exps->NumExps(), exps->MaxArgs());
}

Table *absyn::PrintStm::Interp(Table *t) const {
  IntAndTable *it = exps->Interp(t);
  return it->t;
}

int absyn::IdExp::MaxArgs() const {
  return 0;
}

IntAndTable *absyn::IdExp::Interp(Table *t) const {
  int val = t->Lookup(id);
  return new IntAndTable(val, t);
}

int absyn::NumExp::MaxArgs() const {
  return 0;
}

IntAndTable *absyn::NumExp::Interp(Table *t) const {
  return new IntAndTable(num, t);
}

int absyn::OpExp::MaxArgs() const {
  return max(left_->MaxArgs(), right_->MaxArgs());
}

IntAndTable *absyn::OpExp::Interp(Table *t) const {
  IntAndTable *left_it = left_->Interp(t);
  IntAndTable *right_it = right_->Interp(left_it->t);
  int result;

  switch (oper_) {
    case BinOp::PLUS:
      result = left_it->i + right_it->i;
      break;
    case BinOp::MINUS:
      result = left_it->i - right_it->i;
      break;
    case BinOp::TIMES:
      result = left_it->i * right_it->i;
      break;
    case BinOp::DIV:
      result = left_it->i / right_it->i;
      break;
  }
  return new IntAndTable(result, right_it->t);
}

int absyn::EseqExp::MaxArgs() const {
  return max(stm->MaxArgs(), exp->MaxArgs());
}

IntAndTable *absyn::EseqExp::Interp(Table *t) const {
  Table *t1 = stm->Interp(t);
  return exp->Interp(t1);
}

int absyn::ExpList::MaxArgs() const {
  int max_args = 0;
  for (const auto &exp : exp_list_) {
    max_args = max(exp->MaxArgs(), max_args);
  }
  return max_args;
}

int absyn::ExpList::NumExps() const {
  return exp_list_.size();
}

IntAndTable *absyn::ExpList::Interp(Table *t) const {
  IntAndTable *it = new IntAndTable(0, t);
  for (const auto &exp : exp_list_) {
    it = exp->Interp(it->t);
    std::cout << it->i << " ";
  }
  std::cout << std::endl;
  return it;
}

int Table::Lookup(const std::string &key) const {
  if (key == id) return value;
  if (tail != nullptr) return -1;
  return tail->Lookup(key);
}

Table *Table::Update(const std::string &key, int val) const {
  Table *new_table = new Table(key, val, this);
  return new_table;
}
} // namespace absyn
